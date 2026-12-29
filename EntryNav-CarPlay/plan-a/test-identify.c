#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <assert.h>
#include "mini-identify.h"
struct queue {uint8_t data[256];unsigned used,pos,answers;};
static int enqueue(void *ctx,const unsigned char *p,unsigned n){
    struct queue *q=ctx;
    assert(q->used+n<=sizeof q->data);
    memcpy(q->data+q->used,p,n);q->used+=n;return 0;
}
static int read_one(void *ctx,unsigned char *p,unsigned n,unsigned ms){
    struct queue *q=ctx;
    (void)ms;
    if(!n || q->pos>=q->used)return 0;
    *p=q->data[q->pos++];return 1;
}
static int reply(void *ctx,const unsigned char *b,unsigned n){
    struct queue *q=ctx;
    assert(!iap_check(b,9) && iap_u16(b+2)==n);
    if(!q->answers++)assert(n>16 && !iap_check(b+9,n-9) && iap_u16(b+13)==0x1d01);
    else assert(n==9);
    return 0;
}
static int delayed_byte(void *ctx,unsigned char *p,unsigned n,unsigned ms){
    (void)ctx;
    assert(n==1 && ms>0);
    struct timespec delay={0,75000000};
    nanosleep(&delay,NULL);
    *p=1;
    return 1;
}
int main(void){
    struct iap2_io slow={NULL,delayed_byte,NULL};
    uint8_t last;
    assert(iap_exact(&slow,&last,1,mini_clock_ms()+40)==ETIMEDOUT);
    puts("PASS iAP2 late final byte ignored");
    uint8_t out[512];unsigned n=sizeof out;
    assert(!mini_profile(out,&n));
    for(unsigned i=0;i<n;i++){
        unsigned cap=i;
        assert(mini_profile(out,&cap)==ENOSPC && !cap);
    }
    const int expected[]={0,EACCES,ETIMEDOUT,EPROTO,EPROTO};
    for(unsigned scenario=0;scenario<5;scenario++){
        struct queue q={0};
        struct iap2_io tx={enqueue,NULL,&q},rx={reply,read_one,&q};
        struct iap_link l={41,255,10,4096};
        uint8_t request[]={64,64,0,6,29,0};
        assert(!iap_send(&tx,64,0,41,10,request,6));
        request[5]=scenario==1?3:2;
        if(scenario==3){request[4]=170;request[5]=0;}
        assert(!iap_send(&tx,64,1,42,10,request,6));
        if(!scenario || scenario==4){
            request[4]=170;request[5]=0;
            uint8_t cert[]={64,64,0,7,170,0,1};
            assert(!iap_send(&tx,64,2,42,10,scenario==4?cert:request,scenario==4?7:6));
        }
        struct mini_phone_probe probe;
        assert(mini_identify_report(&rx,&l,&probe)==expected[scenario]);
        assert(probe.accepted==(scenario!=1 && scenario!=3));
        assert(probe.requested==(!scenario) && (scenario?probe.delay==-1:probe.delay>=0));
        assert(q.answers==((!scenario || scenario==4)?3u:2u));
    }
    puts("PASS simulated identification");
}
