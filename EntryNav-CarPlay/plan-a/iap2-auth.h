/* SPDX-License-Identifier: GPL-3.0-only
 * One negotiated control channel. Provider supplies platform identification
 * parameters and delegates signing to its own authorized accessory hardware.
 * No private keys, fallback certificates or synthetic provider in this file. */
#ifndef MINI_IAP2_AUTH_H
#define MINI_IAP2_AUTH_H
#include "iap2-link.h"
#include "carplay-receiver.h"
struct mini_mfi {
    void *ctx;
    int (*identity)(void *,uint8_t *,unsigned *);
    int (*certificate)(void *,uint8_t *,unsigned *);
    int (*respond)(void *,const uint8_t *,unsigned,uint8_t *,unsigned *);
    unsigned challenge_size;
};
enum mini_step { ASK_ID, ACCEPT_ID, ASK_CERT, ASK_RESPONSE, ACCEPT_AUTH, FINISHED };
static inline int iap_authenticate(const struct iap2_io *io,struct iap_link *l,
                                   const struct mini_mfi *m,struct mini_receiver *r,
                                   struct cp_attempt a){
    if(!m || !m->identity || !m->certificate || !m->respond || !m->challenge_size ||
       m->challenge_size>IAP_LIMIT-20)return ENOSYS;
    if(!io || !io->read || !io->write || !l || !r || !mini_current(r,a) || !r->deadline || r->deadline>INT64_MAX ||
       link_state(r->s)!=LINK_IDENTIFY || r->s->authenticated ||
       l->limit<32 || l->limit>IAP_LIMIT || l->control!=IAP_CONTROL)return EINVAL;
    uint8_t b[IAP_LIMIT],reply[IAP_LIMIT];
    enum mini_step step=ASK_ID;
    int rc=0;
    while(step!=FINISHED){
        rc=iap_packet(io,b,(int64_t)r->deadline);
        if(rc)break;
        if(!mini_current(r,a) || !mini_tick(r,mini_clock_ms())){rc=ECANCELED;break;}
        rc=EPROTO;
        unsigned size=iap_u16(b+2);
        if(size>l->limit){rc=EMSGSIZE;break;}
        if(b[4]!=0x40 || b[6]!=l->tx)break;
        if(size==9 && !b[7])continue;
        if(b[7]!=l->control || b[5]!=(uint8_t)(l->rx+1) || size<16 ||
           iap_u16(b+9)!=0x4040 || iap_u16(b+11)!=size-10)break;
        l->rx=b[5];
        unsigned msg=iap_u16(b+13),n=size-16;
        if(msg==0x1d03 || msg==0xaa04){rc=EACCES;break;}
        if(step!=ASK_RESPONSE && n)break;
        unsigned prefix=step==ASK_ID?6:10,cap=l->limit-10-prefix,used=cap;
        if(step==ACCEPT_ID || step==ACCEPT_AUTH){
            if(msg!=(step==ACCEPT_ID?0x1d02:0xaa05))break;
            rc=iap_send(io,0x40,l->tx,l->rx,0,NULL,0);
            if(rc)break;
            if(!mini_result(r,a,step==ACCEPT_ID?CP_IDENTIFIED:CP_VERIFIED,mini_clock_ms())){
                rc=ECANCELED;break;
            }
            step=step==ACCEPT_ID?ASK_CERT:FINISHED;
            continue;
        }
        /* Never reuse certificate bytes for a provider's next response. */
        memset(reply+prefix,0,cap);
        if(step==ASK_ID && msg==0x1d00)
            rc=m->identity(m->ctx,reply+prefix,&used);
        else if(step==ASK_CERT && msg==0xaa00)
            rc=m->certificate(m->ctx,reply+prefix,&used);
        else if(step==ASK_RESPONSE && msg==0xaa02 && n==4+m->challenge_size &&
                iap_u16(b+15)==n && !iap_u16(b+17))
            rc=m->respond(m->ctx,b+19,n-4,reply+prefix,&used);
        else break;
        if(rc)break;
        if(!used || used>cap){rc=EMSGSIZE;break;}
        if(!mini_current(r,a) || !mini_tick(r,mini_clock_ms())){rc=ECANCELED;break;}
        iap_put(reply,0x4040);iap_put(reply+2,used+prefix);iap_put(reply+4,msg+1);
        if(prefix==10){iap_put(reply+6,used+4);iap_put(reply+8,0);}
        rc=iap_send(io,0x40,++l->tx,l->rx,l->control,reply,used+prefix);
        if(rc)break;
        step=step==ASK_ID?ACCEPT_ID:step==ASK_CERT?ASK_RESPONSE:ACCEPT_AUTH;
    }
    if(rc && mini_current(r,a))mini_cancel(r);
    return rc;
}
#endif
