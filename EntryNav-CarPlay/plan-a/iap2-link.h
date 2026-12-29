/* Modified for the EntryNav 1 research lab, 2026-12-29. See NOTICE.md at repository root. */
/* SPDX-License-Identifier: GPL-3.0-only
 * Accessory-side link establishment on a dedicated iAP2 byte stream.
 * Never pass a raw usbmux endpoint. No authentication state is set here. */
#ifndef MINI_IAP2_LINK_H
#define MINI_IAP2_LINK_H
#include "iap2-io.h"
#include <string.h>
enum { IAP_LIMIT=4096, IAP_CONTROL=10 };
static const uint8_t iap_detect[]={0xff,0x55,2,0,0xee,0x10};
struct iap_link { uint8_t tx,rx,control; unsigned limit; };
static inline unsigned iap_u16(const uint8_t *p){return 256u*p[0]+p[1];}
static inline void iap_put(uint8_t *p,unsigned n){p[0]=n>>8;p[1]=n;}
static inline uint8_t iap_check(const uint8_t *p,unsigned n){
    uint8_t c=0;
    while(n--)c-=*p++;
    return c;
}
static inline int iap_send(const struct iap2_io *io,uint8_t flags,uint8_t seq,
                           uint8_t ack,uint8_t session,const uint8_t *body,unsigned n){
    /* Wired branch of link_packet, Valentin Radu (C) 2026, GPL-3.0-only.
       JayJay3071/nbt-android-auto 084faf411e867854510af1c3a069171594f2019a
       src/carplay/cp_iap2.c. Use the ARM transport and explicit ack. */
    uint8_t b[IAP_LIMIT];
    if(n>IAP_LIMIT-10 || (n && !body))return EINVAL;
    unsigned size=n?n+10:9;
    b[0]=0xff;
    b[1]=0x5a;
    iap_put(b+2,size);
    b[4]=flags;b[5]=seq;b[6]=ack;b[7]=session;
    b[8]=iap_check(b,8);
    if(n){memcpy(b+9,body,n);b[size-1]=iap_check(body,n);}
    return io->write(io->ctx,b,size)?EIO:0;
}
static inline int iap_exact(const struct iap2_io *io,uint8_t *b,unsigned n,int64_t end){
    while(n){
        int64_t now=mini_clock_ms();
        if(now<0 || now>=end)return ETIMEDOUT;
        int got=io->read(io->ctx,b,n,(unsigned)(end-now));
        if(got<0 || (unsigned)got>n)return EIO;
        int64_t after=mini_clock_ms();
        if(!got || after<now || after>=end)return ETIMEDOUT;
        b+=got;n-=(unsigned)got;
    }
    return 0;
}
static inline int iap_packet(const struct iap2_io *io,uint8_t b[IAP_LIMIT],int64_t end){
    int rc=iap_exact(io,b,9,end);
    if(rc)return rc;
    unsigned size=iap_u16(b+2);
    if(b[0]!=255 || b[1]!=0x5a || iap_check(b,9) || size<9 || size==10 || size>IAP_LIMIT)return EPROTO;
    if(size==9)return 0;
    rc=iap_exact(io,b+9,size-9,end);
    if(rc)return rc;
    return iap_check(b+9,size-9)?EBADMSG:0;
}
static inline int iap_open_link(const struct iap2_io *io,uint8_t seq,unsigned ms,struct iap_link *link){
    /* Offer control v2 only. Do not advertise file transfer or EA support. */
    const uint8_t offer[]={1,1,16,0,1,244,0,100,3,1,IAP_CONTROL,0,2};
    uint8_t b[IAP_LIMIT];
    if(!link)return EINVAL;
    *link=(struct iap_link){0};
    int64_t start=mini_clock_ms(),end=start+ms;
    if(!ms || start<0 || !io || !io->read || !io->write)return EINVAL;
    if(io->write(io->ctx,iap_detect,sizeof iap_detect))return EIO;
    int rc=iap_exact(io,b,sizeof iap_detect,end);
    if(rc)return rc;
    if(memcmp(b,iap_detect,sizeof iap_detect))return EPROTO;
    rc=iap_send(io,0x80,seq,0,0,offer,sizeof offer);
    if(rc)return rc;
    rc=iap_packet(io,b,end);
    if(rc)return rc;
    unsigned size=iap_u16(b+2);
    if(b[4]!=0xc0 || b[6]!=seq || b[7] || size!=sizeof offer+10 ||
       b[9]!=1 || !b[10] || iap_u16(b+11)<32 || memcmp(b+19,offer+10,3))return EPROTO;
    rc=iap_send(io,0x40,seq,b[5],0,NULL,0);
    if(rc)return rc;
    unsigned limit=iap_u16(b+11);
    *link=(struct iap_link){seq,b[5],IAP_CONTROL,limit>IAP_LIMIT?IAP_LIMIT:limit};
    return 0;
}
#endif
