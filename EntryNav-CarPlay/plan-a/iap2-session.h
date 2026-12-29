/* Transport-independent preparation only. No Apple wire format or MFi implementation. */
#ifndef MINI_IAP2_SESSION_H
#define MINI_IAP2_SESSION_H
#include <stdint.h>
#include <stdbool.h>

enum phase { OFFLINE, MINI_HOST, SWITCH_PENDING, MINI_DEVICE, MINI_NBT_HOST };
struct session {
    uint32_t id;
    uint32_t channel;
    uint32_t probe;
    uint64_t reply_by;
    bool retried;
    enum phase phase;
    uint64_t deadline_ms;
    uint64_t reopen_after_ms;
    uint64_t last_loss_ms;
    unsigned losses;
    bool control, network, identified, authenticated;
};

static inline void stop_session(struct session *s,uint32_t id){
    if(id==s->id)*s=(struct session){.id=id};
}
static inline bool begin_session(struct session *s){
    if(s->phase!=OFFLINE || s->id==UINT32_MAX)return false;
    *s=(struct session){.id=s->id+1,.phase=MINI_HOST};
    return true;
}
/* The initial host phase alone cannot carry a session. A separate transport
   owner reports an established host-side NCM link; no role switch is implied. */
static inline bool begin_nbt_host(struct session *s,uint32_t id){
    if(!id || s->id!=id || s->phase!=MINI_HOST || !s->network ||
       s->channel || s->control || s->identified || s->authenticated)return false;
    s->phase=MINI_NBT_HOST;
    s->channel=1;
    return true;
}
static inline bool transport_ready(const struct session *s){
    return s->phase==MINI_DEVICE || (s->phase==MINI_NBT_HOST && s->network);
}
static inline bool request_change(struct session *s,uint32_t id,uint64_t now){
    if(s->id!=id || s->phase!=MINI_HOST || now>UINT64_MAX-3000)return false;
    s->phase=SWITCH_PENDING;
    s->deadline_ms=now+3000;
    return true;
}
static inline bool finish_change(struct session *s,uint32_t id,uint64_t now){
    if(s->id!=id || s->phase!=SWITCH_PENDING)return false;
    if(now<s->deadline_ms-3000 || now>=s->deadline_ms){stop_session(s,id);return false;}
    s->phase=MINI_DEVICE;
    s->channel=1;
    s->deadline_ms=0;
    return true;
}
/* A control interruption invalidates pending identification and authentication
   callbacks, but leaves the independent NCM interface and USB session intact. */
enum control_event { CHANNEL_OPEN, CHANNEL_LOST, IDENTIFICATION_DONE, AUTH_DONE,
                     IDENTIFICATION_FAILED, AUTH_FAILED };
static inline bool control_event(struct session *s,uint32_t id,uint32_t channel,
                                 enum control_event event){
    if((!transport_ready(s) && !(s->phase==MINI_NBT_HOST && event==CHANNEL_LOST)) ||
       s->id!=id || s->channel!=channel)return false;
    switch(event){
    case CHANNEL_LOST:
        if(channel==UINT32_MAX){stop_session(s,id);return true;}
        s->channel++;
        s->reply_by=0;
        s->reopen_after_ms=0;
        s->control=s->identified=s->authenticated=false;
        return true;
    case CHANNEL_OPEN:
        if(s->control || s->reopen_after_ms)return false;
        s->control=true;
        return true;
    case IDENTIFICATION_DONE:
        if(!s->control || s->identified)return false;
        s->identified=true;
        return true;
    case AUTH_DONE:
        if(!s->control || s->authenticated)return false;
        s->authenticated=true;
        return true;
    case IDENTIFICATION_FAILED:
    case AUTH_FAILED:
        /* Invalidate both outstanding results before another attempt. */
        if(!s->control)return false;
        return control_event(s,id,channel,CHANNEL_LOST);
    }
    return false;
}
/* Lab timing policy. Back off when faults cluster on one USB connection.
   The network stays up while the control transport is waiting. */
static inline bool schedule_reopen(struct session *s,uint32_t id,uint32_t channel,uint64_t now){
    if(s->id!=id || s->channel!=channel || !transport_ready(s) || s->control ||
       s->reopen_after_ms || now<s->last_loss_ms || now>UINT64_MAX-480)return false;
    if(now-s->last_loss_ms>=3000)s->losses=0;
    if(s->losses<3)s->losses++;
    s->last_loss_ms=now;
    s->reopen_after_ms=now+(120u<<(s->losses-1));
    return true;
}
static inline bool reopen_control(struct session *s,uint32_t id,uint32_t channel,uint64_t now){
    if(s->id!=id || s->channel!=channel || !s->reopen_after_ms ||
       now<s->reopen_after_ms || !transport_ready(s) || s->control)return false;
    s->reopen_after_ms=0;
    return control_event(s,id,channel,CHANNEL_OPEN);
}
/* Local liveness policy for use above a transport, not Apple packet fields. */
static inline uint32_t begin_probe(struct session *s,uint64_t now,uint32_t timeout){
    if(!s->control || s->reply_by || !timeout || s->probe==UINT32_MAX ||
       now>UINT64_MAX-timeout)return 0;
    s->reply_by=now+timeout;
    s->retried=false;
    return ++s->probe;
}
/* Allow one retry on the same live channel. Retire the expired token first.
   A second timeout goes through probe_expired and closes the channel. */
static inline uint32_t retry_probe(struct session *s,uint32_t id,uint32_t channel,
                                   uint32_t token,uint64_t now,uint32_t timeout){
    if(s->id!=id || s->channel!=channel || s->probe!=token || !s->control ||
       !s->reply_by || now<s->reply_by || s->retried || !timeout ||
       now>UINT64_MAX-timeout || token==UINT32_MAX)return 0;
    s->retried=true;
    s->reply_by=now+timeout;
    return ++s->probe;
}
static inline bool probe_reply(struct session *s,uint32_t id,uint32_t channel,
                               uint32_t probe,uint64_t now){
    if(s->id!=id || s->channel!=channel || s->probe!=probe || !s->control ||
       !s->reply_by || now>=s->reply_by)return false;
    s->reply_by=0;
    return true;
}
/* A delayed timer belongs to the exact request that armed it. */
static inline bool probe_expired(struct session *s,uint32_t id,uint32_t channel,
                                 uint32_t token,uint64_t now){
    if(s->id!=id || s->channel!=channel || s->probe!=token || !s->control ||
       !s->reply_by || now<s->reply_by)return false;
    return control_event(s,id,channel,CHANNEL_LOST);
}
static inline bool can_request_carplay(const struct session *s,uint32_t id,uint32_t channel){
    return s->id==id && s->channel==channel && transport_ready(s) && s->network && s->control &&
           s->identified && s->authenticated;
}
#endif
