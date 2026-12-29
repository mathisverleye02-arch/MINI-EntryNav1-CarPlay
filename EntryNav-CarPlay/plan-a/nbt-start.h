/* Modified for the EntryNav 1 research lab, 2026-12-29. See NOTICE.md at repository root. */
/* SPDX-License-Identifier: GPL-3.0-only
 * Wired carplay_start adapted from Valentin Radu (C) 2026
 * JayJay3071/nbt-android-auto 084faf411e867854510af1c3a069171594f2019a
 * src/carplay/cp_iap2.c. Linux ARM, bounded fields and session guard. */
#ifndef MINI_NBT_START_H
#define MINI_NBT_START_H
#include "carplay-wired.h"
#include "mini-identify.h"
#include <arpa/inet.h>
static inline int nbt_start(struct mini_receiver *r,struct cp_attempt attempt,
        const struct iap2_io *io,struct iap_link *l,const struct iap2_carplay *cp){
    if(!r || !mini_current(r,attempt) || link_state(r->s)!=LINK_REQUESTABLE ||
       !r->s->authenticated || !mini_tick(r,mini_clock_ms()))return EACCES;
    struct in6_addr ip;
    if(!io || !io->write || !l || !l->control || !cp || cp->wireless ||
       !cp->address || inet_pton(AF_INET6,cp->address,&ip)!=1 || !IN6_IS_ADDR_LINKLOCAL(&ip) ||
       !cp->port || cp->port>65535 || !cp->mac || strlen(cp->mac)!=17 ||
       !cp->public_key || strlen(cp->public_key)!=64 ||
       strspn(cp->public_key,"0123456789abcdefABCDEF")!=64 ||
       !cp->source_version || !*cp->source_version)return EINVAL;
    for(unsigned i=0;i<17;i++)
        if(i%3==2 ? cp->mac[i]!=':' : !strchr("0123456789abcdefABCDEF",cp->mac[i]))return EINVAL;
    uint8_t msg[518],group[64],port[4]={0,0};
    struct id_bytes b={msg+6,0,512},g={group,0,sizeof group};
    iap_put(port+2,cp->port);
    size_t ver=strnlen(cp->source_version,256);
    if(ver==256 || !id_field(&g,0,cp->address,strlen(cp->address)+1) ||
       !id_field(&b,0,group,g.used) || !id_field(&b,2,port,4) ||
       !id_field(&b,3,cp->mac,18) || !id_field(&b,4,cp->public_key,65) ||
       !id_field(&b,5,cp->source_version,ver+1) || b.used+16>l->limit)return EMSGSIZE;
    iap_put(msg,0x4040);iap_put(msg+2,b.used+6);iap_put(msg+4,0x4301);
    if(r->projection.requested)return EALREADY;
    if(!mini_request(r,mini_clock_ms()))return EACCES;
    int rc=iap_send(io,0x40,(uint8_t)(l->tx+1),l->rx,l->control,msg,b.used+6);
    if(!rc)l->tx++;
    else mini_cancel(r); /* Partial writes must never be replayed. */
    return rc; /* Sending this request does not establish projection. */
}
#endif
