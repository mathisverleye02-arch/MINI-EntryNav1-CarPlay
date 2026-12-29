/* SPDX-License-Identifier: GPL-3.0-only
 * One owner thread. Provider callbacks must be marshalled onto that thread.
 * No Apple packets, credentials, signing or device access in this adapter. */
#ifndef MINI_CARPLAY_RECEIVER_H
#define MINI_CARPLAY_RECEIVER_H
#include "carplay-link.h"
#include "entrynav.h"
#include <errno.h>

struct cp_attempt { uint32_t id,channel,serial; };
enum cp_result { CP_IDENTIFIED, CP_VERIFIED, CP_DENIED, CP_STARTED, CP_ENDED };
struct mini_receiver {
    struct session *s;
    struct projection projection;
    struct cp_attempt attempt;
    uint64_t deadline, last;
    bool pending, need_key;
};
/* The provider reports verified only after the peer accepts authentication.
 * A local chip version or certificate alone never activates a session. */
typedef int (*mini_start_provider)(void *,struct cp_attempt);
static inline bool mini_current(const struct mini_receiver *r,struct cp_attempt a){
    return r->pending && r->s && transport_ready(r->s) && r->s->control &&
        r->s->network && a.id==r->s->id && a.channel==r->s->channel &&
        a.id==r->attempt.id && a.channel==r->attempt.channel && a.serial==r->attempt.serial;
}
static inline void mini_cancel(struct mini_receiver *r){
    projection_stop(&r->projection);
    if(r->pending && r->s && r->s->control)
        control_event(r->s,r->attempt.id,r->attempt.channel,CHANNEL_LOST);
    r->pending=false;
    r->deadline=0;
    r->need_key=true;
}
static inline bool mini_tick(struct mini_receiver *r,uint64_t now){
    if(!mini_current(r,r->attempt) || now<r->last ||
       (r->deadline && now>=r->deadline)){
        mini_cancel(r);
        return false;
    }
    r->last=now;
    return true;
}
static inline bool mini_begin(struct mini_receiver *r,struct session *s,
                              uint64_t now,uint32_t timeout,mini_start_provider start,void *ctx){
    if(!start || !s || r->pending || !timeout || now>UINT64_MAX-timeout ||
       r->attempt.serial==UINT32_MAX || link_state(s)!=LINK_IDENTIFY || s->authenticated)return false;
    r->s=s;
    r->attempt=(struct cp_attempt){s->id,s->channel,r->attempt.serial+1};
    r->deadline=now+timeout;
    r->last=now;
    r->pending=r->need_key=true;
    if(start(ctx,r->attempt)){mini_cancel(r);return false;}
    return true;
}
static inline bool mini_result(struct mini_receiver *r,struct cp_attempt a,
                               enum cp_result result,uint64_t now){
    if(!mini_current(r,a) || !mini_tick(r,now))return false;
    struct session *s=r->s;
    switch(result){
    case CP_IDENTIFIED:return control_event(s,a.id,a.channel,IDENTIFICATION_DONE);
    case CP_VERIFIED:
        /* Identification and verification can arrive in either order. */
        return control_event(s,a.id,a.channel,AUTH_DONE);
    case CP_STARTED:
        if(!projection_started(&r->projection,s,a.id,a.channel,r->projection.token))return false;
        r->deadline=0;
        return true;
    case CP_DENIED:case CP_ENDED:mini_cancel(r);return true;
    }
    return false;
}
static inline bool mini_request(struct mini_receiver *r,uint64_t now){
    return mini_tick(r,now) && projection_request(&r->projection,r->s);
}
static inline bool mini_active(const struct mini_receiver *r,struct cp_attempt a){
    return mini_current(r,a) && projection_live(&r->projection,r->s);
}
static inline int mini_frame(struct mini_receiver *r,struct cp_attempt a,
                             const unsigned char *sample,unsigned n,unsigned char *out,
                             unsigned capacity,unsigned *written){
    if(!written)return EINVAL;
    *written=0;
    if(!mini_active(r,a))return ENOTCONN;
    int key=0;
    int rc=mini_video(sample,n,out,capacity,written,&key);
    if(rc){r->need_key=true;return rc;}
    if(r->need_key && !key){*written=0;return EAGAIN;}
    r->need_key=false;
    return 0;
}
static inline int mini_dial(struct mini_receiver *r,struct cp_attempt a,
                            enum mini_event event,int value,mini_line_sink send,void *ctx){
    if(!mini_active(r,a) || r->need_key)return ENOTCONN;
    return mini_input(event,value,send,ctx);
}
/* Interleaved 16-bit lab PCM, one 20 ms period. The source retains ownership.
 * The microphone is opt-in and only open while the active session requests it. */
enum mini_audio_flow { MINI_STEREO, MINI_MIC };
typedef int (*mini_pcm_sink)(void *,enum mini_audio_flow,const int16_t *,unsigned);
static inline int mini_pcm(struct mini_receiver *r,struct cp_attempt a,
                           enum mini_audio_flow flow,bool mic_requested,
                           const int16_t *pcm,unsigned samples,mini_pcm_sink sink,void *ctx){
    if(!mini_active(r,a))return ENOTCONN;
    if(!pcm || !sink)return EINVAL;
    if(flow==MINI_MIC && !mic_requested)return EACCES;
    if(!((flow==MINI_STEREO && samples==1920) || (flow==MINI_MIC && samples==320)))return EINVAL;
    return sink(ctx,flow,pcm,samples);
}
#endif
