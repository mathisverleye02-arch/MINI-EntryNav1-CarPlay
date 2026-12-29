/* SPDX-License-Identifier: GPL-3.0-only
 * Local x264 fixture only. No device handle or network provider. */
#include "carplay-receiver.h"
#include "media-auth-lab.h"
#include <pthread.h>
static pthread_mutex_t fixture_lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned fixture_view,fixture_commands,fixture_releases;
static struct session fixture_session;
static struct mini_receiver fixture_receiver;
static struct cp_attempt fixture_attempt;
static unsigned char *fixture_buffer;
static unsigned fixture_capacity,fixture_count;
static unsigned fixture_blocks[2];
/* The lab phone consumes receiver output. The USB-side view is only an oracle. */
static int fixture_line(void *ctx,const char *line,unsigned n){
    (void)ctx;
    unsigned zoom=fixture_view&3,forward=fixture_view&4;
    if(n!=strlen(line))return EINVAL;
    if(!strcmp(line,"R 65536 1\n")){if(zoom<3)zoom++;}
    else if(!strcmp(line,"R 65536 -1\n")){if(zoom)zoom--;}
    else if(!strcmp(line,"K 23 1\n")){if(!zoom)zoom=1;forward^=4;}
    else if(!strcmp(line,"K 4 1\n"))zoom=0;
    else if(!strcmp(line,"K 23 0\n") || !strcmp(line,"K 4 0\n")){
        fixture_releases++;
        return 0;
    }else return EINVAL;
    fixture_view=zoom?(forward|zoom):0;
    fixture_commands++;
    return 0;
}
static int fixture_command(uint8_t key,unsigned expected){
    enum mini_event event=key=='='?MINI_SELECT:key=='b'?MINI_BACK:MINI_ROTATE;
    pthread_mutex_lock(&fixture_lock);
    int rc=mini_dial(&fixture_receiver,fixture_attempt,event,key=='-'?-1:1,fixture_line,NULL);
    if(!rc && event!=MINI_ROTATE)
        rc=mini_dial(&fixture_receiver,fixture_attempt,event,0,fixture_line,NULL);
    pthread_mutex_unlock(&fixture_lock);
    return !rc && fixture_view==expected;
}
static int fixture_audio(void *ctx,enum mini_audio_flow flow,const int16_t *src,unsigned n){
    int16_t *dst=ctx;
    memcpy(dst+(flow==MINI_MIC?1920:0),src,n*sizeof(*src));
    fixture_blocks[flow]++;
    return 0;
}
static int fixture_begin(void *unused,struct cp_attempt a){
    (void)unused;
    fixture_attempt=a;
    return 0;
}
static int fixture_init(const int *sizes){
    struct session *s=&fixture_session;
    struct mini_receiver *r=&fixture_receiver;
    for(int i=0;i<LOOP;i++)
        if((unsigned)sizes[i]>fixture_capacity)fixture_capacity=sizes[i];
    fixture_buffer=malloc(fixture_capacity);
    if(!fixture_buffer || !begin_session(s) || !request_change(s,s->id,0) ||
       !finish_change(s,s->id,1) || !control_event(s,s->id,s->channel,CHANNEL_OPEN))return 0;
    s->network=true;
    if(!mini_begin(r,s,mini_clock_ms(),2000,fixture_begin,NULL))return 0;
    struct cp_attempt rejected=fixture_attempt;
    unsigned n=1;
    if(!media_auth_trial(r,rejected,false) || !s->network ||
       mini_frame(r,rejected,NULL,0,NULL,0,&n)!=ENOTCONN || n ||
       mini_pcm(r,rejected,MINI_STEREO,false,NULL,0,NULL,NULL)!=ENOTCONN ||
       mini_dial(r,rejected,MINI_SELECT,1,fixture_line,NULL)!=ENOTCONN ||
       !control_event(s,s->id,s->channel,CHANNEL_OPEN))return 0;
    return mini_begin(r,s,mini_clock_ms(),2000,fixture_begin,NULL) &&
        !mini_result(r,rejected,CP_VERIFIED,r->last) && !s->authenticated &&
        !mini_request(r,r->last) && media_auth_trial(r,fixture_attempt,true) &&
        mini_request(r,mini_clock_ms()) && mini_result(r,fixture_attempt,CP_STARTED,mini_clock_ms());
}
/* Warm-up runs on the display thread before handing off to the decoder. */
static uint8_t *fixture_convert(uint8_t *avcc,unsigned size,int measured){
    unsigned n=0;
    pthread_mutex_lock(&fixture_lock);
    int rc=mini_frame(&fixture_receiver,fixture_attempt,avcc,size,fixture_buffer,
                      fixture_capacity,&n);
    pthread_mutex_unlock(&fixture_lock);
    if(rc || n!=size)return NULL;
    if(measured)fixture_count++;
    return fixture_buffer;
}
static int fixture_finish(void){
    free(fixture_buffer);
    fixture_buffer=NULL;
    fixture_capacity=0;
    printf("MEDIA receiver_dial=%u releases=%u rejected_media=3 stale_auth=1\n",
           fixture_commands,fixture_releases);
    if(fixture_blocks[0]!=AUDIO_COUNT || fixture_blocks[1]!=AUDIO_COUNT)return 0;
    printf("MEDIA fixture_stereo=%u fixture_mic=%u\n",fixture_blocks[0],fixture_blocks[1]);
    if(fixture_count!=VIDEO_COUNT || !mini_result(&fixture_receiver,fixture_attempt,CP_ENDED,mini_clock_ms())
       || mini_active(&fixture_receiver,fixture_attempt))return 0;
    printf("MEDIA fixture_avcc=%u stopped=1 simulated_auth=1\n",fixture_count);
    return 1;
}
