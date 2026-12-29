/* Synthetic ACM traffic only, separate from the future iAP2 adapter.
 * A new '@' discards a partial line. Expiry is absolute, not per byte. */
struct lab_reader {
    char buf[32];
    size_t used;
    uint64_t deadline;
    unsigned rejected;
};
static int lab_line(char *out,uint32_t id,uint32_t channel){
    return snprintf(out,32,"@LAB:%08x:%08x\n",id,channel);
}
static void lab_send(int fd,const char *p,size_t n){
    uint64_t until=now_ms()+1000;
    while(n){
        struct pollfd f={fd,POLLOUT,0};
        CHECK(now_ms()<until && poll(&f,1,1000)==1);
        ssize_t wrote=write(fd,p,n);
        if(wrote<0 && (errno==EAGAIN || errno==EINTR))continue;
        CHECK(wrote>0);
        n-=wrote;
        p+=wrote;
    }
}
enum lab_result { INCOMPLETE, EXPIRED, RECEIVED, CHANNEL_CLOSED };
static enum lab_result lab_read(int fd,struct lab_reader *r,uint32_t id,uint32_t channel){
    char expected[32];
    size_t len=lab_line(expected,id,channel);
    for(int i=0;i<128;i++){
        uint64_t now=now_ms();
        if(r->used && now>=r->deadline){
            r->used=0;
            return EXPIRED;
        }
        char c;
        ssize_t n=read(fd,&c,1);
        if(n<0 && errno==EINTR)continue;
        if(n<0 && errno==EAGAIN)return INCOMPLETE;
        if(n<=0){r->used=0;return CHANNEL_CLOSED;}
        if(c=='@'){
            r->used=0;
            r->deadline=now+120;
        }else if(!r->used)continue;
        r->buf[r->used++]=c;
        if(c=='\n' || r->used==sizeof r->buf){
            int valid=r->used==len && !memcmp(r->buf,expected,len);
            r->used=0;
            if(valid)return RECEIVED;
            r->rejected++;
        }
    }
    return INCOMPLETE;
}
/* Isolated state tests: no test identification result is used on the link. */
static void check_callbacks(struct session copy){
    uint32_t id=copy.id,old=copy.channel;
    CHECK(control_event(&copy,id,old,IDENTIFICATION_DONE));
    CHECK(!can_request_carplay(&copy,id,old));
    CHECK(control_event(&copy,id,old,CHANNEL_LOST));
    CHECK(copy.network && !copy.identified && !copy.authenticated);
    CHECK(!control_event(&copy,id,old,AUTH_DONE));
    CHECK(!control_event(&copy,id,copy.channel,AUTH_DONE));
    CHECK(control_event(&copy,id,copy.channel,CHANNEL_OPEN));
    CHECK(!control_event(&copy,id,old,IDENTIFICATION_DONE));
    CHECK(!control_event(&copy,id,old,CHANNEL_LOST));
    CHECK(!can_request_carplay(&copy,id,copy.channel));
}
/* Send both the expired and current replies over ACM, in that order. */
static void check_retry(struct session *s,int mini,int phone){
    uint32_t id=s->id,ch=s->channel;
    uint64_t start=now_ms();
    uint32_t first=begin_probe(s,start,60);
    CHECK(first && message(mini,phone,first,'?')==first);
    CHECK(!retry_probe(s,id,ch,first,start+59,500));
    while(now_ms()<start+60)usleep(1000);
    CHECK(!probe_reply(s,id,ch,first,now_ms()));
    uint32_t second=retry_probe(s,id,ch,first,now_ms(),500);
    CHECK(second && second!=first && message(mini,phone,second,'?')==second);
    struct session failed=*s;
    CHECK(!retry_probe(&failed,id,ch,second,failed.reply_by,500));
    uint64_t end=failed.reply_by;
    CHECK(!probe_expired(&failed,id,ch,first,end));
    CHECK(!probe_expired(&failed,id-1,ch,second,end));
    CHECK(!probe_expired(&failed,id,ch-1,second,end));
    CHECK(!probe_expired(&failed,id,ch,second,end-1));
    CHECK(failed.control && failed.reply_by==end);
    CHECK(probe_expired(&failed,id,ch,second,end) && !failed.control && failed.network);
    CHECK(!probe_expired(&failed,id,ch,second,end));
    printf("TIMER_GUARD stale=3 early=1 exact=1 duplicate=1 network_up\n");
    CHECK(!probe_reply(s,id,ch,message(phone,mini,first,'!'),now_ms()));
    CHECK(probe_reply(s,id,ch,message(phone,mini,second,'!'),now_ms()));
    CHECK(!probe_reply(s,id,ch,second,now_ms()));
    CHECK(s->control && s->network && !can_request_carplay(s,id,ch));
    printf("AV_CONTROL retry=%u expired=%u duplicate_rejected channel=%u\n",second,first,ch);
}
static void pump_pair(int a,int b,unsigned seq){
    transfer(a,b,seq*2,512);
    transfer(b,a,seq*2+1,512);
    if(getenv("MINI_USB_AV"))usleep(6000);
}
/* Give the serial exchange its own time budget after NCM verification.
   Never accept the fresh prefix until both stale messages were rejected. */
static int resume_exchange(int mini,int phone,uint32_t id,uint32_t old,
                           uint32_t channel,int omit_tail){
    struct lab_reader reader={0};
    char before[32],after[32];
    size_t len=lab_line(before,id,old);
    lab_send(phone,before+9,len-9);
    lab_send(phone,before,len);
    lab_line(before,id-1,channel);
    lab_send(phone,before,len);
    lab_line(after,id,channel);
    lab_send(phone,after,5);
    int prefix=0;
    uint64_t deadline=now_ms()+500;
    while(now_ms()<deadline){
        enum lab_result result=lab_read(mini,&reader,id,channel);
        if(result==RECEIVED)return prefix && reader.rejected==2;
        if(result!=INCOMPLETE)return 0;
        if(!prefix && reader.rejected==2 && reader.used==5){
            CHECK(!memcmp(reader.buf,after,5));
            prefix=1;
            if(!omit_tail)lab_send(phone,after+5,len-5);
        }
        struct pollfd input={mini,POLLIN,0};
        int ready=poll(&input,1,10);
        if(ready<0 && errno!=EINTR)return 0;
    }
    return 0;
}
static void recover_control(struct session *s,int *mini,int *phone,int a,int b,
                            unsigned h,unsigned g,int close_acm){
    struct lab_reader reader={0};
    uint32_t id=s->id,old=s->channel;
    char before[32];
    lab_line(before,id,old);
    check_callbacks(*s);
    uint32_t probe=0;
    if(close_acm!=2)lab_send(*phone,before,9);
    else {
        probe=begin_probe(s,now_ms(),120);
        CHECK(probe && message(*mini,*phone,probe,'?')==probe);
        CHECK(!begin_probe(s,now_ms(),120));
    }
    uint64_t start=now_ms();
    unsigned pending=0;
    uint32_t second=0;
    for(;;){
        enum lab_result result=lab_read(*mini,&reader,id,old);
        if(result==EXPIRED)break;
        if(probe && now_ms()>=s->reply_by){
            if(!second){
                second=retry_probe(s,id,old,probe,now_ms(),120);
                CHECK(second && message(*mini,*phone,second,'?')==second);
            }else{
                CHECK(!retry_probe(s,id,old,second,now_ms(),120));
                CHECK(probe_expired(s,id,old,second,now_ms()));
                break;
            }
        }
        CHECK(result==INCOMPLETE && now_ms()-start<1500);
        pump_pair(a,b,pending++);
    }
    /* A scheduler pause may exhaust the deadline inside the first read.
       Keep the actual pending count, including zero. The mandatory 32
       verified network round trips below still run while control is down. */
    CHECK(!reader.used);
    if(!probe)CHECK(control_event(s,id,old,CHANNEL_LOST));
    CHECK(!s->control && s->network && !can_request_carplay(s,id,old));
    uint64_t lost=now_ms();
    CHECK(schedule_reopen(s,id,s->channel,lost));
    uint64_t retry_at=s->reopen_after_ms;
    CHECK(!reopen_control(s,id,s->channel,retry_at-1));
    CHECK(!control_event(s,id,s->channel,CHANNEL_OPEN));
    struct session stable=*s;
    struct session detached=*s;
    stop_session(&detached,id);
    CHECK(begin_session(&detached) && request_change(&detached,detached.id,lost));
    CHECK(finish_change(&detached,detached.id,lost));
    CHECK(!reopen_control(&detached,id,s->channel,retry_at));
    CHECK(!detached.control && !detached.network && !detached.reopen_after_ms);
    CHECK(reopen_control(&stable,id,stable.channel,retry_at));
    CHECK(control_event(&stable,id,stable.channel,CHANNEL_LOST));
    CHECK(schedule_reopen(&stable,id,stable.channel,retry_at+3000));
    CHECK(stable.reopen_after_ms==retry_at+3120);
    if(close_acm==1){
        close(*mini);
        close(*phone);
    }
    for(unsigned i=0;i<32;i++){
        if(getenv("MINI_MAP_DIAL")){
            /* Verify both directions without an extra sleep per round trip.
               The minimum reconnect delay is still enforced below. */
            transfer(a,b,i*2,512);
            transfer(b,a,i*2+1,512);
        }else pump_pair(a,b,i);
    }
    for(unsigned i=0;now_ms()<retry_at;i++){
        pump_pair(a,b,i);
        usleep(3000);
    }
    CHECK(host()==h && carrier(h) && carrier(g));
    if(close_acm==1){
        *phone=serial("/dev/ttyACM0");
        *mini=serial("/dev/ttyGS0");
    }
    int omit=close_acm==1 && !getenv("MINI_USB_AV");
    int received=resume_exchange(*mini,*phone,id,old,s->channel,omit);
    if(omit)CHECK(!received);
    if(!received){
        CHECK(!s->control && s->network && host()==h && carrier(h) && carrier(g));
        pump_pair(a,b,33);
        close(*mini);
        close(*phone);
        usleep(30000);
        *phone=serial("/dev/ttyACM0");
        *mini=serial("/dev/ttyGS0");
        CHECK(resume_exchange(*mini,*phone,id,old,s->channel,0));
        printf("AV_CONTROL resume_retry=1 injected=%d channel=%u\n",omit,s->channel);
    }
    CHECK(!s->control);
    CHECK(!reopen_control(s,id,old,now_ms()));
    CHECK(reopen_control(s,id,s->channel,now_ms()));
    printf("AV_CONTROL reopened=%u wait_ms=%llu\n",s->channel,(unsigned long long)(retry_at-lost));
    uint32_t fresh=begin_probe(s,now_ms(),500);
    CHECK(fresh && message(*mini,*phone,fresh,'?')==fresh);
    CHECK(!probe_reply(s,id,old,fresh,now_ms()));
    if(probe)CHECK(!probe_reply(s,id,s->channel,message(*phone,*mini,probe,'!'),now_ms()));
    if(second){
        CHECK(!probe_reply(s,id,s->channel,message(*phone,*mini,second,'!'),now_ms()));
        CHECK(s->reply_by && s->control && s->network);
        printf("AV_CONTROL double_timeout=%u,%u late_rejected=2 channel=%u\n",probe,second,s->channel);
    }
    CHECK(probe_reply(s,id,s->channel,message(*phone,*mini,fresh,'!'),now_ms()));
    CHECK(!probe_reply(s,id,s->channel,fresh,now_ms()));
    CHECK(!control_event(s,id,old,AUTH_DONE));
    CHECK(message(*mini,*phone,id,'R')==id);
    CHECK(s->control && s->network && !s->identified && !s->authenticated);
    CHECK(!can_request_carplay(s,id,s->channel));
    CHECK(host()==h && carrier(h) && carrier(g));
    printf("RECOVERY mode=%s session=%u channel=%u pending_pairs=%u offline_pairs=32 stale=2 recovery_ms=%llu NCM_unchanged\n",
           close_acm==2?"silent":close_acm?"reopen":"partial",id,s->channel,pending,(unsigned long long)(now_ms()-lost));
}
