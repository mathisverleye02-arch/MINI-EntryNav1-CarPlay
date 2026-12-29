/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#include "carplay-wired.h"
#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>

static int calls;
static int version;
static enum mini_chip_status inspect(void *ctx,int *major){
    *major=version;
    return *(enum mini_chip_status *)ctx;
}
static int simulate(const struct iap2_io *io,const struct iap2_carplay *cfg,int mode){
    assert(mode==IAP2_WIRED && !cfg->wireless);
    struct mini_wired *w=io->ctx;
    struct mini_receiver *r=&w->receiver;
    struct cp_attempt a=r->attempt;
    unsigned char b;
    calls++;
    assert(!mini_active(r,a) && !mini_request(r,r->last));
    if(calls==1)return 0; /* A successful return is not a live event. */
    if(calls==2){
        assert(io->read(io->ctx,&b,1,1000)==0 && !r->pending);
        assert(io->read(io->ctx,&b,1,1000)==-1);
        assert(!mini_result(r,a,CP_VERIFIED,r->last));
        return ETIMEDOUT;
    }
    assert(io->read(io->ctx,&b,1,100)==1 && b==17);
    assert(mini_result(r,a,CP_IDENTIFIED,r->last) && !mini_request(r,r->last));
    if(calls==3){
        assert(mini_result(r,a,CP_DENIED,r->last));
        assert(io->write(io->ctx,&b,1)==-1);
        return EACCES;
    }
    assert(mini_result(r,a,CP_VERIFIED,r->last) && mini_request(r,r->last));
    assert(mini_result(r,a,CP_STARTED,r->last) && mini_active(r,a));
    assert(io->write(io->ctx,&b,1)==0);
    return 0;
}
int main(void){
    struct mini_wired w={0};
    struct session s={0};
    struct iap2_carplay cfg={.address="::1",.port=7000,.mac="02:00:00:00:00:01",
                              .public_key="fixture-only",.source_version="lab"};
    enum mini_chip_status status=CHIP_UNKNOWN;
    int f[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,f) && !fcntl(f[0],F_SETFL,O_NONBLOCK));
    assert(begin_session(&s) && request_change(&s,s.id,0) && finish_change(&s,s.id,1));
    assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
    s.network=true;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==ENOSYS);
    w.run=simulate;w.inspect=inspect;w.ctx=&status;
    cfg.wireless=1;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==EINVAL);
    cfg.wireless=0;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==ENODEV);
    status=CHIP_UNAVAILABLE;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==ENODEV);
    status=CHIP_UNSUPPORTED;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==ENOTSUP);
    status=CHIP_READY;
    assert(mini_wired_run(&w,&s,f[0],&cfg,100)==EPROTO && !calls);
    version=1; /* Arbitrary test value, not a hardware compatibility claim. */
    int expected[]={0,ETIMEDOUT,EACCES,0};
    for(int i=0;i<4;i++){
        if(i)assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
        unsigned char b=17;
        if(i>=2)assert(write(f[1],&b,1)==1);
        assert(mini_wired_run(&w,&s,f[0],&cfg,i==1?5:500)==expected[i]);
        assert(!s.control && s.network && !s.authenticated && !w.receiver.pending);
        assert(!mini_io_live(&w.transport) && !projection_live(&w.receiver.projection,&s));
        if(i==3)assert(read(f[1],&b,1)==1 && b==17);
    }
    assert(calls==4);
    close(f[0]);close(f[1]);
    puts("PASS wired adapter: provider absent, unknown, unavailable, unsupported, invalid version, timeout, denied, start and disconnect");
    return 0;
}
