/* SPDX-License-Identifier: GPL-3.0-only
 * One synchronous owner. The platform owns the initialized chip and the
 * authorized identity/response service. No bus access or signing here. */
#ifndef MINI_CHIP_WIRED_H
#define MINI_CHIP_WIRED_H
#include "mini-chip.h"
#include "carplay-wired.h"

struct mini_chip_port {
    const struct mini_chip *chip;
    void *owner;
    enum mini_chip_status (*supports)(void *,const struct mini_chip_info *);
    int (*identity)(void *,uint8_t *,unsigned *);
    int (*respond)(void *,const uint8_t *,unsigned,uint8_t *,unsigned *);
    unsigned challenge_size;
    int (*after_auth)(void *,const struct iap2_io *,struct iap_link *,const struct iap2_carplay *);
};
struct mini_chip_run {
    const struct mini_chip_port *port;
    struct mini_chip_info version;
    struct mini_receiver *receiver;
    struct cp_attempt attempt;
};
static inline enum mini_chip_status chip_inspect(void *arg,int *major){
    struct mini_chip_run *run=arg;
    const struct mini_chip_port *p=run->port;
    *major=0;
    if(mini_chip_stable_versions(p->chip,&run->version))return CHIP_UNAVAILABLE;
    enum mini_chip_status status=p->supports(p->owner,&run->version);
    if(status==CHIP_READY)*major=run->version.major;
    return status;
}
static inline int chip_same(struct mini_chip_run *run){
    struct mini_chip_info v;
    int rc=mini_chip_versions(run->port->chip,&v);
    if(rc)return rc;
    return v.device==run->version.device && v.firmware==run->version.firmware &&
        v.major==run->version.major && v.minor==run->version.minor ? 0 : ESTALE;
}
static inline int chip_identity(void *arg,uint8_t *data,unsigned *n){
    struct mini_chip_run *run=arg;
    run->attempt=run->receiver->attempt;
    const struct mini_chip_port *p=run->port;
    return p->identity(p->owner,data,n);
}
static inline int chip_cert(void *arg,uint8_t *data,unsigned *n){
    struct mini_chip_run *run=arg;
    int rc=chip_same(run);
    if(rc){*n=0;return rc;}
    struct mini_chip chip=*run->port->chip;
    rc=mini_chip_certificate(&chip,data,n);
    if(!rc)rc=chip_same(run);
    if(rc)*n=0;
    return rc;
}
static inline int chip_response(void *arg,const uint8_t *in,unsigned size,uint8_t *out,unsigned *n){
    struct mini_chip_run *run=arg;
    int rc=chip_same(run);
    if(rc){*n=0;return rc;}
    rc=run->port->respond(run->port->owner,in,size,out,n);
    if(!rc)rc=chip_same(run);
    if(rc)*n=0;
    return rc;
}
static inline int chip_accepted(void *arg,const struct iap2_io *io,struct iap_link *l,
                                const struct iap2_carplay *cfg){
    struct mini_chip_run *run=arg;
    int rc=chip_same(run);
    if(rc)return rc;
    if(!mini_current(run->receiver,run->attempt) ||
       !mini_tick(run->receiver,mini_clock_ms()))return ECANCELED;
    return run->port->after_auth(run->port->owner,io,l,cfg);
}
static inline int mini_chip_wired_run(struct mini_wired *w,const struct mini_chip_port *p,
        struct session *s,int fd,const struct iap2_carplay *cfg,uint32_t timeout){
    if(!w || !p)return EINVAL;
    if(w->receiver.pending || w->run || w->mfi || w->ctx || w->inspect || w->after_auth)return EBUSY;
    if(!p->chip || !p->chip->length || !p->chip->read_certificate ||
       !p->supports || !p->identity || !p->respond || !p->after_auth)return ENOSYS;
    struct mini_chip_run run={.port=p,.receiver=&w->receiver};
    const struct mini_mfi m={&run,chip_identity,chip_cert,chip_response,p->challenge_size};
    w->ctx=&run;w->mfi=&m;w->inspect=chip_inspect;w->after_auth=chip_accepted;
    int rc=mini_wired_run(w,s,fd,cfg,timeout);
    w->ctx=NULL;w->mfi=NULL;w->inspect=NULL;w->after_auth=NULL;
    return rc;
}
#endif
