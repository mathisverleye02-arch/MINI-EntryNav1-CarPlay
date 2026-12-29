/* Identification probe for the actual lab receiver, no OEM identity or credentials. */
#ifndef MINI_IDENTIFY_H
#define MINI_IDENTIFY_H
#include <stdio.h>
#include "iap2-link.h"
struct id_bytes {uint8_t *p; unsigned used,cap;};
static inline int id_field(struct id_bytes *b,unsigned id,const void *data,unsigned len){
    if(b->used>b->cap || b->cap-b->used<4 || len>b->cap-b->used-4 || len>65531)return 0;
    uint8_t *p=b->p+b->used;
    iap_put(p,len+4);iap_put(p+2,id);
    if(len)memcpy(p+4,data,len);
    b->used+=len+4;
    return 1;
}
static inline int mini_profile(uint8_t *out,unsigned *size){
    struct id_bytes b={out,0,*size};
    uint8_t transport[48],zero[2]={0},id[2]={0,1};
    struct id_bytes usb={transport,0,sizeof transport};
    *size=0;
    if(!id_field(&usb,0,id,2) || !id_field(&usb,1,"iAP2",5) || !id_field(&usb,2,NULL,0))return ENOSPC;
    /* Local prototype serial, never a vehicle or production accessory ID. */
#ifdef MINI_MAC
    const char *transport_name="Mac USB";
#else
    const char *transport_name="WSL USB";
#endif
    const char *names[]={"MINI EntryNav Lab","EntryNav 1 19F7 test","Plan A Lab","PLAN-A-LAB-0001","0.1",transport_name};
    for(unsigned i=0;i<6;i++)
        if(names[i] && !id_field(&b,i,names[i],strlen(names[i])+1))return ENOSPC;
    if(!id_field(&b,6,NULL,0) || !id_field(&b,7,NULL,0) ||
       !id_field(&b,8,zero,1) || !id_field(&b,9,zero,2) ||
       !id_field(&b,12,"nl",3) || !id_field(&b,13,"nl",3) ||
       !id_field(&b,16,transport,usb.used))return ENOSPC;
    *size=b.used;
    return 0;
}
struct mini_phone_probe { int accepted,requested; int64_t delay; };
static inline int mini_identify_report(const struct iap2_io *io,struct iap_link *l,
                                       struct mini_phone_probe *probe){
    *probe=(struct mini_phone_probe){.delay=-1};
    int64_t accepted_at=0;
    uint8_t packet[IAP_LIMIT],reply[512];
    int64_t end=mini_clock_ms()+6500;
    int sent=0,accepted=0;
    for(unsigned k=0;k<12;k++){
        int rc=iap_packet(io,packet,end);
        if(rc)return rc;
        unsigned n=iap_u16(packet+2);
        if(n>l->limit)return EMSGSIZE;
        if(packet[4]!=0x40 || packet[6]!=l->tx)return EPROTO;
        if(n==9 && !packet[7])continue;
        if(n<16 || packet[7]!=l->control || packet[5]!=(uint8_t)(l->rx+1) ||
           iap_u16(packet+9)!=0x4040 || iap_u16(packet+11)!=n-10)return EPROTO;
        l->rx=packet[5];
        unsigned msg=iap_u16(packet+13);
        printf("iAP2 ontvangen %04x\n",msg);
        if(msg==0x1d00 && !sent && n==16){
            unsigned size=sizeof reply-6;
            if(mini_profile(reply+6,&size) || size+16>l->limit)return EMSGSIZE;
            iap_put(reply,0x4040);iap_put(reply+2,6+size);iap_put(reply+4,0x1d01);
            rc=iap_send(io,0x40,++l->tx,l->rx,l->control,reply,6+size);
            if(rc)return rc;
            puts("1d01 testprofiel verstuurd");
            sent=1;
            continue;
        }
        rc=iap_send(io,0x40,l->tx,l->rx,0,NULL,0);
        if(rc)return rc;
        if(msg==0x1d02 && sent && !accepted && n==16){
            accepted=1;
            probe->accepted=1;
            accepted_at=mini_clock_ms();
            puts("Testprofiel geaccepteerd");
            continue;
        }
        if(msg==0x1d03 && sent){
            for(unsigned pos=15;pos<n-1;){
                if(n-1-pos<4)return EPROTO;
                unsigned len=iap_u16(packet+pos);
                if(len<4 || len>n-1-pos)return EPROTO;
                printf("Afgewezen veld %04x\n",iap_u16(packet+pos+2));
                pos+=len;
            }
            return EACCES;
        }
        if(msg==0xaa00 && n==16 && accepted){
            int64_t now=mini_clock_ms();
            probe->requested=1;
            if(accepted_at>=0 && now>=accepted_at)probe->delay=now-accepted_at;
            puts("Certificaat gevraagd. Geen MFi-provider aangesloten.");
            return 0;
        }
        return EPROTO;
    }
    return ETIMEDOUT;
}
static inline int mini_identify(const struct iap2_io *io,struct iap_link *l){
    struct mini_phone_probe probe;
    return mini_identify_report(io,l,&probe);
}
#endif
