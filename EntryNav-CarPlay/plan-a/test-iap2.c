/* SPDX-License-Identifier: GPL-3.0-only
 * Scripted peer, dummy bytes only. No signing implementation. */
#define _POSIX_C_SOURCE 200809L
#include "carplay-wired.h"
#include "nbt-start.h"
#include "media-auth-lab.h"
#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>
#ifdef ARM_START_TEST
#include <sys/reboot.h>
#endif
static int scenario,completed,requests,inspections;
static enum mini_chip_status inspect(void *ctx,int *major){
    inspections++;(void)ctx;*major=1;return CHIP_READY;
}
static int identity(void *ctx,uint8_t *out,unsigned *n){
    (void)ctx;assert(*n>=6);
    memcpy(out,"\0\6\0\0X\0",6);*n=6;return 0;
}
static int certificate(void *ctx,uint8_t *out,unsigned *n){
    (void)ctx;assert(*n>=1);
    if(scenario==5)return ENODEV;
    *out=42;*n=1;return 0;
}
static int respond(void *ctx,const uint8_t *p,unsigned len,uint8_t *out,unsigned *n){
    (void)ctx;assert(len==4 && !memcmp(p,"test",4) && *n>=1);
    requests++;
    if(scenario==11)((struct mini_receiver*)ctx)->deadline=1;
    if(scenario==12)mini_cancel(ctx);
    assert(out[0]==0);
    if(scenario==6)return EIO;
    if(scenario==9){*n=0;return 0;}
    if(scenario==10){(*n)++;return 0;}
    *out=17;*n=1;return 0;
}
static int done(void *ctx,const struct iap2_io *io,struct iap_link *l,const struct iap2_carplay *cfg){
    struct mini_wired *w=ctx;
    assert(io && cfg && l->tx==4 && l->rx==3 && link_state(w->receiver.s)==LINK_REQUESTABLE);
    assert(!projection_live(&w->receiver.projection,w->receiver.s));
    struct cp_attempt a=w->receiver.attempt,old=a;
    old.serial--;
    assert(nbt_start(&w->receiver,old,io,l,cfg)==EACCES);
    struct iap_link small=*l;
    small.limit=32;
    assert(nbt_start(&w->receiver,a,io,&small,cfg)==EMSGSIZE);
    assert(!nbt_start(&w->receiver,a,io,l,cfg));
    assert(nbt_start(&w->receiver,a,io,l,cfg)==EALREADY);
    assert(!projection_live(&w->receiver.projection,w->receiver.s));
    completed++;return 0;
}
static int push(void *ctx,const unsigned char *b,unsigned n){
    return write(*(int*)ctx,b,n)==(ssize_t)n?0:-1;
}
static void run(int which,int expected){
    scenario=which;
    int fd[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    assert(!fcntl(fd[0],F_SETFL,O_NONBLOCK));
    struct iap2_io peer={.write=push,.ctx=&fd[1]};
    struct session s={.phase=MINI_DEVICE,.id=1,.channel=1,.control=true,.network=true};
    struct mini_mfi m={NULL,identity,certificate,respond,4};
    struct mini_wired w={.inspect=inspect,.mfi=&m,.after_auth=done};
    w.ctx=&w;
    m.ctx=&w.receiver;
    struct iap2_carplay cfg={.address="fe80::1",.port=7000,.mac="02:00:00:00:00:01",
        .public_key="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",.source_version="test"};
    if(!which){
        m.respond=NULL;
        assert(mini_wired_run(&w,&s,fd[0],&cfg,200)==ENOSYS);
        assert(!inspections && !requests && !s.authenticated && !w.receiver.pending && s.control);
        m.respond=respond;
    }
    assert(!push(&fd[1],iap_detect,6));
    uint8_t sync[]={1,1,16,0,1,244,0,100,3,1,10,0,2};
    if(which==13){sync[2]=0;sync[3]=32;}
    assert(!iap_send(&peer,0xc0,254,which==1?2:1,0,sync,sizeof sync));
    unsigned ids[]={0x1d00,0x1d02,0xaa00,0xaa02,0xaa05},acks[]={1,2,2,3,4};
    if(which==2)ids[0]=0xaa05;
    if(which==3)ids[1]=0x1d03;
    if(which==4)ids[4]=0xaa04;
    for(unsigned i=0;i<5;i++){
        uint8_t body[40]={64,64,0,6,0,0,0,8,0,0,'t','e','s','t'};
        iap_put(body+4,ids[i]);
        if(i==3)body[3]=14;
        if(which==13 && i==3)body[3]=30;
        if(which==7 && i==3)body[7]=7;
        assert(!iap_send(&peer,0x40,255+i,acks[i],which==8?9:10,body,body[3]));
    }
    assert(mini_wired_run(&w,&s,fd[0],&cfg,200)==expected);
    assert(!s.authenticated && !s.control && s.network);
    if(!which){
        struct session peer_s={.id=2,.channel=1,.phase=MINI_DEVICE,.control=true};
        struct mini_io reader;
        assert(!fcntl(fd[1],F_SETFL,O_NONBLOCK) && mini_io_bind(&reader,&peer_s,fd[1]));
        uint8_t b[IAP_LIMIT];
        int64_t end=mini_clock_ms()+200;
        assert(!iap_exact(&reader.ops,b,6,end) && !memcmp(b,iap_detect,6));
        unsigned replies[]={0,0,0x1d01,0,0xaa01,0xaa03,0,0x4301};
        for(unsigned j=0;j<8;j++){
            assert(!iap_packet(&reader.ops,b,end));
            if(replies[j])assert(iap_u16(b+13)==replies[j] && b[7]==10);
            else assert(b[4]==(j?0x40:0x80));
        }
        assert(b[5]==5 && b[6]==3 && iap_u16(b+11)==iap_u16(b+2)-10);
        assert(iap_u16(b+15)==16 && !iap_u16(b+17) && iap_u16(b+19)==12 && !iap_u16(b+21));
        assert(!memcmp(b+23,"fe80::1",8));
        assert(iap_u16(b+31)==8 && iap_u16(b+33)==2 && !iap_u16(b+35) && iap_u16(b+37)==7000);
        assert(iap_u16(b+41)==3 && !memcmp(b+43,cfg.mac,18));
        assert(iap_u16(b+63)==4 && !memcmp(b+65,cfg.public_key,65));
        assert(iap_u16(b+132)==5 && !memcmp(b+134,cfg.source_version,5));
        puts("PASS NBT 4301 wired fields after simulated AA05, stale attempt rejected");
    }
    close(fd[0]);close(fd[1]);
}
struct source {const uint8_t *p;unsigned n;};
static int one(void *ctx,uint8_t *out,unsigned n,unsigned timeout){
    struct source *s=ctx;(void)timeout;
    if(!s->n || !n)return 0;
    *out=*s->p++;s->n--;return 1;
}
static int media_ready(void *ctx,struct cp_attempt a){
    *(struct cp_attempt *)ctx=a;
    return 0;
}
static void check_media_auth(void){
    struct session s={.phase=MINI_DEVICE,.id=1,.channel=1,.control=true,.network=true};
    struct mini_receiver r={0};
    struct cp_attempt a;
    assert(mini_begin(&r,&s,mini_clock_ms(),1000,media_ready,&a));
    assert(media_auth_trial(&r,a,false) && !r.pending && s.network);
    struct cp_attempt old=a;
    assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
    assert(mini_begin(&r,&s,mini_clock_ms(),1000,media_ready,&a));
    assert(!mini_result(&r,old,CP_VERIFIED,r.last) && !s.authenticated);
    assert(media_auth_trial(&r,a,true) && mini_request(&r,mini_clock_ms()));
    assert(!mini_active(&r,a));
    mini_cancel(&r);
    puts("PASS simulated media auth: denied, late result ignored, retry, no automatic projection");
}
int main(void){
#ifdef ARM_START_TEST
    if(getpid()!=1)return 2;
    setbuf(stdout,NULL);
#endif
    run(0,0);run(1,EPROTO);run(2,EPROTO);run(3,EACCES);run(4,EACCES);
    run(5,ENODEV);run(6,EIO);run(7,EPROTO);run(8,EPROTO);
    run(9,EMSGSIZE);run(10,EMSGSIZE);
    assert(completed==1 && requests==5);
    run(11,ECANCELED);run(12,ECANCELED);run(13,EMSGSIZE);
    assert(completed==1 && requests==7);
    check_media_auth();
    uint8_t frame[]={255,90,0,11,64,1,0,10,0,7,249},out[IAP_LIMIT];
    frame[8]=iap_check(frame,8);
    for(unsigned i=0;i<=sizeof frame;i++){
        struct source src={frame,i};
        struct iap2_io io={.read=one,.ctx=&src};
        assert(iap_packet(&io,out,mini_clock_ms()+200)==(i==sizeof frame?0:ETIMEDOUT));
    }
    for(unsigned i=0;i<sizeof frame;i++){
        struct source src={frame,sizeof frame};
        struct iap2_io io={.read=one,.ctx=&src};
        frame[i]^=1;
        assert(iap_packet(&io,out,mini_clock_ms()+200)!=0);
        frame[i]^=1;
    }
    puts("PASS iAP2: 14 exchanges including late reply, disconnect and negotiated limit, 11 cuts, 11 corruptions. No physical authentication.");
#ifdef ARM_START_TEST
    puts("START_ARM_PASS");
    reboot(RB_POWER_OFF);
#endif
}
