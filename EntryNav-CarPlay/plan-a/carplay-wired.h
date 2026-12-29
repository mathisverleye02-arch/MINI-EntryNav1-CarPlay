/* SPDX-License-Identifier: GPL-3.0-only
 * Adapter for a separately supplied, authorized wired backend. No probe on
 * startup. No credentials, version assumptions or test success defaults. */
#ifndef MINI_CARPLAY_WIRED_H
#define MINI_CARPLAY_WIRED_H
#include "carplay-receiver.h"
#include "iap2-io.h"
#include "iap2-auth.h"

enum mini_chip_status { CHIP_UNKNOWN, CHIP_UNAVAILABLE, CHIP_UNSUPPORTED, CHIP_READY };
struct mini_wired {
    struct mini_receiver receiver;
    struct mini_io transport;
    enum mini_chip_status chip;
    int major;
    /* Supplied by platform integration, not inferred from chip presence.
       Readiness means the provider supports this version and can serve
       authentication requests. Only a separate peer result verifies them. */
    enum mini_chip_status (*inspect)(void *ctx,int *major);
    void *ctx;
    int (*run)(const struct iap2_io *,const struct iap2_carplay *,int);
    const struct mini_mfi *mfi;
    int (*after_auth)(void *,const struct iap2_io *,struct iap_link *,const struct iap2_carplay *);
};
static inline bool mini_wired_tick(struct mini_wired *w){
    int64_t now=mini_clock_ms();
    if(now<0 || !mini_io_live(&w->transport)){
        mini_cancel(&w->receiver);
        return false;
    }
    return mini_tick(&w->receiver,(uint64_t)now);
}
static inline int mini_wired_read(void *ctx,unsigned char *buf,unsigned n,unsigned ms){
    struct mini_wired *w=ctx;
    if(!mini_wired_tick(w))return -1;
    const struct mini_receiver *r=&w->receiver;
    if(r->deadline && r->deadline-r->last<ms)ms=(unsigned)(r->deadline-r->last);
    int rc=mini_io_read(&w->transport,buf,n,ms);
    if(rc<0){mini_cancel(&w->receiver);return -1;}
    /* A poll that exhausts the session deadline is a timeout. The tick
       still closes the expired session. Preserve real disconnect errors. */
    if(!rc && r->deadline && mini_io_live(&w->transport)){
        int64_t now=mini_clock_ms();
        if(now>=0 && (uint64_t)now>=r->deadline){
            mini_cancel(&w->receiver);
            return 0;
        }
    }
    return mini_wired_tick(w)?rc:-1;
}
static inline int mini_wired_write(void *ctx,const unsigned char *buf,unsigned n){
    struct mini_wired *w=ctx;
    if(!mini_wired_tick(w))return -1;
    const struct mini_receiver *r=&w->receiver;
    unsigned ms=1000;
    if(r->deadline && r->deadline-r->last<ms)ms=(unsigned)(r->deadline-r->last);
    if(!buf || mini_transfer(&w->transport,NULL,buf,n,ms)){
        mini_cancel(&w->receiver);
        return -1;
    }
    return mini_wired_tick(w)?0:-1;
}
static inline int mini_wired_prepare(void *ctx,struct cp_attempt a){
    struct mini_wired *w=ctx;
    return w->chip==CHIP_READY && w->major>0 && mini_io_live(&w->transport) &&
           a.id==w->transport.id && a.channel==w->transport.channel?0:ENODEV;
}
/* Blocking on one owner thread. The backend must dispatch its live events
 * to mini_result/mini_request and call mini_tick during idle periods.
 * iap2_run returns after disconnect. Its return code cannot start a session. */
static inline int mini_wired_run(struct mini_wired *w,struct session *s,int fd,
                                 const struct iap2_carplay *config,uint32_t timeout){
    if(w->receiver.pending)return EBUSY;
    w->transport.fd=-1;
    w->chip=CHIP_UNKNOWN;
    w->major=0;
    if(!config || config->wireless || !timeout || !config->address || !*config->address ||
       !config->port || config->port>65535 || !config->mac || !*config->mac ||
       !config->public_key || !*config->public_key ||
       !config->source_version || !*config->source_version)return EINVAL;
    if(!s || link_state(s)!=LINK_IDENTIFY || s->authenticated)return ENOTCONN;
    if(!w->inspect || (!w->run && !w->mfi) || (w->run && w->mfi))return ENOSYS;
    if(w->mfi && (!w->mfi->identity || !w->mfi->certificate || !w->mfi->respond ||
                  !w->mfi->challenge_size || w->mfi->challenge_size>IAP_LIMIT-20))return ENOSYS;
    w->chip=w->inspect(w->ctx,&w->major);
    if(w->chip!=CHIP_READY)return w->chip==CHIP_UNSUPPORTED?ENOTSUP:ENODEV;
    if(w->major<=0){w->chip=CHIP_UNKNOWN;return EPROTO;}
    if(!mini_io_bind(&w->transport,s,fd))return EBADF;
    int64_t now=mini_clock_ms();
    if(now<0 || !mini_begin(&w->receiver,s,(uint64_t)now,timeout,mini_wired_prepare,w)){
        w->transport.fd=-1;
        return EIO;
    }
    const struct iap2_io ops={mini_wired_write,mini_wired_read,w};
    int rc;
    if(w->mfi){
        struct iap_link link;
        rc=iap_open_link(&ops,(uint8_t)w->receiver.attempt.serial,timeout,&link);
        if(!rc)rc=iap_authenticate(&ops,&link,w->mfi,&w->receiver,w->receiver.attempt);
        if(!rc)rc=w->after_auth?w->after_auth(w->ctx,&ops,&link,config):ENOSYS;
    }else rc=w->run(&ops,config,IAP2_WIRED);
    mini_cancel(&w->receiver);
    w->transport.fd=-1;
    return rc;
}
#endif
