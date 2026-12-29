/* Receiver-side integration boundary. No Apple wire protocol here. */
#ifndef MINI_CARPLAY_LINK_H
#define MINI_CARPLAY_LINK_H
#include "iap2-session.h"
enum link_state { LINK_USB, LINK_CONTROL, LINK_NETWORK, LINK_IDENTIFY,
                  LINK_AUTH, LINK_REQUESTABLE };
static inline enum link_state link_state(const struct session *s){
    if(!transport_ready(s))return LINK_USB;
    if(!s->control)return LINK_CONTROL;
    if(!s->network)return LINK_NETWORK;
    if(!s->identified)return LINK_IDENTIFY;
    if(!s->authenticated)return LINK_AUTH;
    return LINK_REQUESTABLE;
}
/* Bind asynchronous callbacks to one request, including same-channel restarts. */
struct projection { uint32_t id,channel,token; bool requested,active; };
static inline bool projection_valid(const struct projection *p,const struct session *s){
    return p->requested && can_request_carplay(s,p->id,p->channel);
}
static inline bool projection_request(struct projection *p,const struct session *s){
    if(projection_valid(p,s) || link_state(s)!=LINK_REQUESTABLE || p->token==UINT32_MAX)return false;
    *p=(struct projection){.id=s->id,.channel=s->channel,.token=p->token+1,.requested=true};
    return true;
}
static inline bool projection_started(struct projection *p,const struct session *s,
                                      uint32_t id,uint32_t channel,uint32_t token){
    if(!projection_valid(p,s) || p->active || p->id!=id || p->channel!=channel || p->token!=token)return false;
    p->active=true;
    return true;
}
static inline bool projection_live(const struct projection *p,const struct session *s){
    return p->active && projection_valid(p,s);
}
static inline void projection_stop(struct projection *p){
    *p=(struct projection){.token=p->token};
}
#endif
