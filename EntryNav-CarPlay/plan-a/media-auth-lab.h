/* SPDX-License-Identifier: GPL-3.0-only
 * Closed in-memory scripted peer. No USB, credentials or signing hardware. */
#ifndef MINI_MEDIA_AUTH_LAB_H
#define MINI_MEDIA_AUTH_LAB_H
#include "iap2-auth.h"
struct media_script { uint8_t bytes[512]; unsigned size,off,answers; };
static int media_enqueue(void *ctx,const unsigned char *data,unsigned n){
    struct media_script *p=ctx;
    if(n>sizeof p->bytes-p->size)return -1;
    memcpy(p->bytes+p->size,data,n);p->size+=n;
    return 0;
}
static int media_take(void *ctx,unsigned char *data,unsigned n,unsigned timeout){
    struct media_script *p=ctx;
    (void)timeout;
    if(n>p->size-p->off)return -1;
    memcpy(data,p->bytes+p->off,n);p->off+=n;
    return (int)n;
}
static int media_answer(void *ctx,const unsigned char *data,unsigned n){
    struct media_script *p=ctx;
    const unsigned replies[]={0x1d01,0,0xaa01,0xaa03,0};
    if(p->answers>=5 || n<9 || iap_check(data,9) || iap_u16(data+2)!=n)return -1;
    unsigned expected=replies[p->answers++];
    if(!expected)return n==9?0:-1;
    return n>=16 && !iap_check(data+9,n-9) && iap_u16(data+13)==expected?0:-1;
}
static int media_dummy(void *ctx,uint8_t *out,unsigned *len){
    (void)ctx;
    if(!*len)return EMSGSIZE;
    out[0]=42;*len=1;
    return 0;
}
static int media_dummy_reply(void *ctx,const uint8_t *data,unsigned size,uint8_t *out,unsigned *len){
    if(size!=4 || memcmp(data,"test",4))return EPROTO;
    return media_dummy(ctx,out,len);
}
static inline int media_auth_exchange(struct mini_receiver *r,struct cp_attempt a,bool accept,
                                      struct iap_link *result){
    struct media_script script={0};
    const struct iap2_io tx={media_enqueue,NULL,&script},io={media_answer,media_take,&script};
    const struct mini_mfi m={NULL,media_dummy,media_dummy,media_dummy_reply,4};
    struct iap_link link={1,0,IAP_CONTROL,IAP_LIMIT};
    unsigned ids[]={0x1d00,0x1d02,0xaa00,0xaa02,accept?0xaa05:0xaa04};
    unsigned ack[]={1,2,2,3,4};
    for(unsigned i=0;i<5;i++){
        uint8_t b[]={64,64,0,6,0,0,0,8,0,0,'t','e','s','t'};
        iap_put(b+4,ids[i]);
        if(i==3)b[3]=14;
        if(iap_send(&tx,0x40,i+1,ack[i],IAP_CONTROL,b,b[3]))return 0;
    }
    int rc=iap_authenticate(&io,&link,&m,r,a);
    int ok=rc==(accept?0:EACCES) && script.off==script.size &&
           script.answers==(accept?5u:4u) && r->s->authenticated==accept &&
           !mini_active(r,a);
    if(result)*result=ok && accept?link:(struct iap_link){0};
    return ok;
}
static inline int media_auth_trial(struct mini_receiver *r,struct cp_attempt a,bool accept){
    return media_auth_exchange(r,a,accept,NULL);
}
#endif
