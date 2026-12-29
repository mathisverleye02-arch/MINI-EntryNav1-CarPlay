/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#include "carplay-receiver.h"
#include "iap2-io.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#ifdef MINI_RUNTIME_TEST
#include <gnu/libc-version.h>
#include <stdlib.h>
enum { LOOP=1, VIDEO_COUNT=2, AUDIO_COUNT=1 };
#include "carplay-video-lab.h"
/* Exercise the exact media adapter under MINI libc without the separate
   x264/OpenH264 stack. Samples below test framing only, not decoding. */
static void check_media_adapter(void){
    const int sizes[]={6};
    assert(fixture_init(sizes));
    struct mini_receiver *r=&fixture_receiver;
    struct cp_attempt a=fixture_attempt;
    unsigned char sample[]={0,0,0,2,0x65,1};
    assert(!fixture_command('+',1) && !fixture_commands);
    uint8_t *frame=fixture_convert(sample,sizeof sample,1);
    assert(frame && frame[3]==1 && frame[4]==0x65);
    assert(fixture_command('+',1) && fixture_command('=',5));
    int16_t input[1920]={11,-13},mic[320]={17},packet[2240]={0};
    assert(!mini_pcm(r,a,MINI_STEREO,false,input,1920,fixture_audio,packet));
    assert(mini_pcm(r,a,MINI_MIC,false,mic,320,fixture_audio,packet)==EACCES);
    assert(!mini_pcm(r,a,MINI_MIC,true,mic,320,fixture_audio,packet));
    assert(!memcmp(packet,input,sizeof input) && !memcmp(packet+1920,mic,sizeof mic));
    assert(!fixture_convert(sample,5,1) && !fixture_command('-',0));
    sample[4]=0x41;
    assert(!fixture_convert(sample,6,1));
    sample[4]=0x65;
    assert(fixture_convert(sample,6,1) && fixture_command('-',0) && fixture_command('b',0));
    assert(fixture_commands==4 && fixture_releases==2 && fixture_finish());
    assert(!fixture_command('+',1) && !fixture_convert(sample,6,1));
    assert(mini_pcm(r,a,MINI_STEREO,false,input,1920,fixture_audio,packet)==ENOTCONN);
    puts("PASS MINI runtime media adapter: PCM, dial, keyframe recovery, stop");
}
static void check_runtime(void){
    _Static_assert(sizeof(time_t)==4 && sizeof(struct timespec)==8,"expected MINI time ABI");
    const char *version=gnu_get_libc_version();
    assert(!strcmp(version,"2.15"));
    int64_t start=mini_clock_ms();
    assert(start>=0 && poll(NULL,0,20)==0);
    int64_t elapsed=mini_clock_ms()-start;
    assert(elapsed>=19);
    printf("RUNTIME glibc=%s time_bits=32 monotonic_wait_ms=%lld\n",version,(long long)elapsed);
}
#endif

static int accept_test(void *ctx,struct cp_attempt a){
    *(struct cp_attempt *)ctx=a;
    return 0;
}
static int unavailable(void *ctx,struct cp_attempt a){
    (void)ctx;(void)a;
    return ENODEV;
}
static int sent(void *ctx,const char *line,unsigned n){
    assert(n==strlen(ctx) && !memcmp(ctx,line,n));
    return 0;
}
static int pcm_sink(void *ctx,enum mini_audio_flow flow,const int16_t *pcm,unsigned n){
    assert(ctx==pcm && flow==MINI_MIC && n==320);
    return 0;
}
static void check_io(struct session *s){
    int f[2];
    struct mini_io io;
    unsigned char data[16]={0};
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,f));
    assert(!mini_io_bind(&io,s,f[0]));
    assert(!fcntl(f[0],F_SETFL,O_NONBLOCK));
    assert(mini_io_bind(&io,s,f[0]));
    assert(io.ops.read(io.ops.ctx,data,sizeof data,2)==0);
    assert(io.ops.write(io.ops.ctx,(const unsigned char *)"test",4)==0);
    assert(read(f[1],data,4)==4 && !memcmp(data,"test",4));
    assert(write(f[1],"123",3)==3 && io.ops.read(io.ops.ctx,data,2,100)==2);
    assert(io.ops.read(io.ops.ctx,data,2,0)==1 && data[0]=='3');
    close(f[1]);
    assert(io.ops.read(io.ops.ctx,data,1,1)==-1 && !mini_io_live(&io));
    close(f[0]);
}
int main(void){
#ifdef MINI_RUNTIME_TEST
    check_runtime();
    check_media_adapter();
#endif
    struct session s={0};
    struct mini_receiver r={0};
    struct cp_attempt a,old;
    assert(begin_session(&s) && request_change(&s,s.id,0) && finish_change(&s,s.id,1));
    assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
    assert(!mini_begin(&r,&s,1,500,accept_test,&a));
    s.network=true;
    check_io(&s);
    assert(!mini_begin(&r,&s,1,500,NULL,NULL) && !s.authenticated);
    assert(!mini_begin(&r,&s,1,500,unavailable,NULL) && !s.control && s.network);
    assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
    assert(mini_begin(&r,&s,2,500,accept_test,&old));
    assert(mini_result(&r,old,CP_IDENTIFIED,3) && !mini_request(&r,4));
    assert(!mini_result(&r,old,CP_VERIFIED,502) && !s.control && !s.authenticated);
    for(unsigned i=0;i<100;i++){
        uint64_t t=1000+i*100;
        assert(control_event(&s,s.id,s.channel,CHANNEL_OPEN));
        assert(mini_begin(&r,&s,t,50,accept_test,&a));
        assert(!mini_result(&r,old,CP_VERIFIED,t+1));
        assert(!mini_result(&r,a,CP_STARTED,t+1));
        assert(mini_result(&r,a,i%2?CP_IDENTIFIED:CP_VERIFIED,t+2));
        assert(!mini_request(&r,t+3));
        if(i%5==0){
            assert(mini_result(&r,a,CP_DENIED,t+4));
        }else{
            assert(mini_result(&r,a,i%2?CP_VERIFIED:CP_IDENTIFIED,t+4));
            assert(mini_request(&r,t+5) && !mini_request(&r,t+6));
            assert(!mini_result(&r,old,CP_STARTED,t+7));
            assert(mini_result(&r,a,CP_STARTED,t+8));
            assert(!mini_result(&r,a,CP_STARTED,t+9));
            assert(mini_tick(&r,t+55) && mini_active(&r,a));
            int16_t mic[320]={0};
            assert(mini_pcm(&r,a,MINI_MIC,false,mic,320,pcm_sink,mic)==EACCES);
            assert(mini_pcm(&r,old,MINI_MIC,true,mic,320,pcm_sink,mic)==ENOTCONN);
            assert(mini_pcm(&r,a,MINI_MIC,true,mic,319,pcm_sink,mic)==EINVAL);
            assert(!mini_pcm(&r,a,MINI_MIC,true,mic,320,pcm_sink,mic));
            unsigned char sample[]={0,0,0,2,0x65,1},out[6];
            unsigned n=9;
            assert(mini_frame(&r,old,sample,6,out,6,&n)==ENOTCONN && !n);
            assert(mini_dial(&r,a,MINI_ROTATE,1,sent,NULL)==ENOTCONN);
            assert(!mini_frame(&r,a,sample,6,out,6,&n) && n==6 && out[3]==1);
            assert(!mini_dial(&r,a,MINI_ROTATE,1,sent,"R 65536 1\n"));
            assert(!mini_dial(&r,a,MINI_SELECT,1,sent,"K 23 1\n"));
            assert(!mini_dial(&r,a,MINI_BACK,0,sent,"K 4 0\n"));
            assert(mini_frame(&r,a,sample,5,out,6,&n)==EINVAL && !n);
            sample[4]=0x41;
            assert(mini_frame(&r,a,sample,6,out,6,&n)==EAGAIN && !n);
            if(i%2)assert(mini_result(&r,a,CP_ENDED,t+56));
            else{
                assert(control_event(&s,s.id,s.channel,CHANNEL_LOST));
                assert(!mini_tick(&r,t+56));
            }
        }
        assert(!s.authenticated && !s.control && s.network && !mini_active(&r,a));
        old=a;
    }
    puts("PASS offline receiver: 100 cycles, 80 test starts, 20 denials, timeout, stale callbacks, video, dial and stream I/O");
    return 0;
}
