/* Private lab framing only. No Apple packet fields or authentication.
   The reader belongs to one channel and is discarded on disconnect. */
enum { LAB_MAX=24, LAB_HEADER=12 };
struct lab_stream {
    uint8_t bytes[LAB_HEADER+LAB_MAX+1], next;
    unsigned used, bad_size, damaged, stale, wrong_sequence, accepted, expired;
    uint64_t started;
    uint8_t last[LAB_HEADER+LAB_MAX+1];
    unsigned last_size, duplicates, conflicts;
    uint32_t session, channel;
    int bound;
};
/* Lab limit for a partial record. Receiving another byte never extends it. */
static int lab_expire(struct lab_stream *r,uint64_t now){
    if(!r->used || now<r->started || now-r->started<120)return 0;
    r->used=0;
    r->expired++;
    return 1;
}
static uint8_t lab_sum(const uint8_t *p,unsigned n){
    uint8_t sum=0;
    while(n--)sum+=*p++;
    return sum;
}
static unsigned lab_encode(uint8_t *p,uint32_t id,uint32_t channel,uint8_t seq,
                           const uint8_t *body,unsigned n){
    CHECK(n && n<=LAB_MAX);
    p[0]=0xa5;p[1]=0x5a;p[2]=n;p[3]=seq;
    for(unsigned i=0;i<4;i++){
        p[4+i]=id>>(8*i);
        p[8+i]=channel>>(8*i);
    }
    memcpy(p+LAB_HEADER,body,n);
    p[LAB_HEADER+n]=(uint8_t)(0-lab_sum(p,LAB_HEADER+n));
    return LAB_HEADER+n+1;
}
static uint32_t lab_u32(const uint8_t *p){
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
/* Preserve a partial prefix across reads. Scan again after invalid length
   or checksum so that a damaged record cannot consume the next prefix. */
static void lab_feed(struct lab_stream *r,const struct session *s,uint8_t byte,uint64_t now,
                     void (*deliver)(uint8_t,const uint8_t *,unsigned)){
    if(!s->control || !s->network || s->phase!=MINI_DEVICE){
        r->used=0;r->last_size=0;r->next=0;r->bound=0;
        return;
    }
    if(!r->bound || r->session!=s->id || r->channel!=s->channel){
        if(r->bound){r->used=0;r->last_size=0;r->next=0;}
        r->session=s->id;r->channel=s->channel;r->bound=1;
    }
    uint8_t *p=r->bytes;
    lab_expire(r,now);
    if(!r->used)r->started=now;
    CHECK(r->used<sizeof r->bytes);
    p[r->used++]=byte;
    while(r->used){
        unsigned discard=1;
        if(p[0]==0xa5 && (r->used==1 || p[1]==0x5a)){
            if(r->used<3)return;
            unsigned len=p[2],size=LAB_HEADER+len+1;
            if(!len || len>LAB_MAX)r->bad_size++;
            else if(r->used<size)return;
            else if(lab_sum(p,size))r->damaged++;
            else{
                discard=size;
                if(!s->control || lab_u32(p+4)!=s->id || lab_u32(p+8)!=s->channel)r->stale++;
                else if(r->last_size && p[3]==(uint8_t)(r->next-1)){
                    if(size==r->last_size && !memcmp(r->last,p,size))r->duplicates++;
                    else r->conflicts++;
                }
                else if(p[3]!=r->next)r->wrong_sequence++;
                else{
                    deliver(p[3],p+LAB_HEADER,len);
                    memcpy(r->last,p,size);
                    r->last_size=size;
                    r->accepted++;
                    r->next++;
                }
            }
        }
        r->used-=discard;
        memmove(p,p+discard,r->used);
        if(r->used)r->started=now;
    }
}
static const uint8_t lab_body[]={0,0xff,0xa5,0x5a,0,10,13};
static void lab_verify_body(uint8_t seq,const uint8_t *p,unsigned n){
    CHECK((seq==255 || seq==0) && n==sizeof lab_body && !memcmp(p,lab_body,n));
}
static void check_data_scope(const struct session *s){
    uint8_t frame[LAB_HEADER+LAB_MAX+1];
    unsigned size=lab_encode(frame,s->id,s->channel,0,lab_body,sizeof lab_body);
    for(unsigned change=0;change<3;change++){
        struct session earlier=*s;
        if(change==0)earlier.channel--;
        if(change==1)earlier.id--;
        if(change==2)earlier.control=0;
        for(unsigned cut=1;cut<size;cut++){
            struct lab_stream r={.next=1};
            for(unsigned j=0;j<cut;j++)lab_feed(&r,&earlier,frame[j],0,lab_verify_body);
            for(unsigned j=cut;j<size;j++)lab_feed(&r,s,frame[j],1,lab_verify_body);
            CHECK(!r.accepted && !r.last_size);
            for(unsigned j=0;j<size;j++)lab_feed(&r,s,frame[j],2,lab_verify_body);
            CHECK(r.accepted==1 && !r.used && r.last_size==size && r.next==1);
        }
    }
    printf("LAB_CUTS boundaries=%u transitions=3 fresh=%u\n",size-1,3*(size-1));
    puts("LAB_DATA_SCOPE channel=1 session=1 inactive=1 fresh=3");
}
/* Private ACK on the reverse ACM path. The delivery counter disambiguates
   an old ACK carrying the same eight-bit number after wraparound. */
static int lab_ack_matches(const struct session *s,const uint8_t *p,unsigned n,
                           uint8_t seq,uint32_t delivery){
    return s->control && n==LAB_HEADER+6 && p[0]==0xa5 && p[1]==0x5a && p[2]==5 &&
           p[3]==seq && lab_u32(p+4)==s->id && lab_u32(p+8)==s->channel &&
           p[12]=='A' && lab_u32(p+13)==delivery && lab_sum(p,n)==0;
}
struct ack_reader {
    uint8_t buf[LAB_HEADER+6];
    unsigned used,invalid,confirmed,duplicates,resync;
    uint32_t session,channel,delivery;
    uint8_t seq;
    int bound;
    uint64_t started;
    unsigned expired;
};
static int expire_ack(struct ack_reader *a,uint64_t now){
    if(!a->used || now<a->started || now-a->started<120)return 0;
    a->used=0;
    a->expired++;
    return 1;
}
/* Do not assume one ACM read equals one ACK. Keep incomplete headers
   and search again after a truncated or damaged prefix. */
static void ack_byte(struct ack_reader *a,const struct session *s,uint8_t byte,
                     uint8_t seq,uint32_t expected,uint64_t now){
    if(!s->control || !s->network || s->phase!=MINI_DEVICE){
        *a=(struct ack_reader){0};
        return;
    }
    if(!a->bound || a->session!=s->id || a->channel!=s->channel ||
       a->delivery!=expected || a->seq!=seq){
        *a=(struct ack_reader){.session=s->id,.channel=s->channel,
                               .delivery=expected,.seq=seq,.bound=1};
    }
    expire_ack(a,now);
    if(!a->used)a->started=now;
    CHECK(a->used<sizeof a->buf);
    a->buf[a->used++]=byte;
    while(a->used){
        if(a->buf[0]==0xa5 && (a->used<2 || a->buf[1]==0x5a) &&
           (a->used<3 || a->buf[2]==5)){
            if(a->used<sizeof a->buf)return;
            if(lab_ack_matches(s,a->buf,a->used,seq,expected)){
                if(a->confirmed)a->duplicates++;
                else a->confirmed++;
                a->used=0;
                return;
            }
            a->invalid++;
            if(!lab_sum(a->buf,a->used)){a->used=0;return;}
        }
        a->resync++;
        a->used--;
        memmove(a->buf,a->buf+1,a->used);
        if(a->used)a->started=now;
    }
}
static void check_return_path(const struct session *s,int mini,int phone,const struct lab_stream *r){
    uint8_t seq=r->last[3],tx[160],rx[64];
    /* Simulate one preceding full cycle of the local sequence space. */
    uint32_t expected=256+r->accepted;
    struct ack_reader reader={0};
    unsigned bytes=0;
    for(unsigned i=0;i<7;i++){
        uint32_t delivery=i==2?expected-256:expected;
        uint8_t body[5]={'A',delivery,delivery>>8,delivery>>16,delivery>>24};
        unsigned size=lab_encode(tx+bytes,s->id-(i==0),s->channel-(i==1),
                                 i==3?(uint8_t)(seq-1):seq,body,sizeof body);
        bytes+=size;
        if(i==4){
            tx[bytes-1]^=1;
            /* A truncated header before the next complete ACK. */
            memcpy(tx+bytes,tx,4);
            bytes+=4;
        }
    }
    /* A valid ACK split across the timeout must never finish the request.
       Test the deadline separately from the corrupt-prefix recovery. */
    const uint8_t *valid=tx+bytes-sizeof reader.buf;
    /* A seven-byte prefix need not contain the channel or delivery id yet.
       Never splice it onto a tail belonging to a later request. */
    for(unsigned change=0;change<3;change++){
        struct session earlier=*s;
        uint32_t previous=expected;
        if(change==0)earlier.channel--;
        if(change==1)earlier.id--;
        if(change==2)previous-=256;
        struct ack_reader mixed={0};
        for(unsigned j=0;j<7;j++)ack_byte(&mixed,&earlier,valid[j],seq,previous,0);
        CHECK(mixed.used==7);
        for(unsigned j=7;j<sizeof mixed.buf;j++)ack_byte(&mixed,s,valid[j],seq,expected,1);
        CHECK(!mixed.confirmed);
        for(unsigned j=0;j<sizeof mixed.buf;j++)ack_byte(&mixed,s,valid[j],seq,expected,2);
        CHECK(mixed.confirmed==1 && !mixed.duplicates && !mixed.used);
    }
    puts("LAB_ACK_SCOPE channel=1 session=1 delivery=1 fresh=3");
    struct ack_reader delayed={0};
    for(unsigned part=0;part<3;part++){
        unsigned off=part==1?7:0;
        unsigned n=part==0?7:sizeof reader.buf-off;
        lab_send(mini,(const char*)valid+off,n);
        uint64_t limit=now_ms()+1000;
        for(unsigned used=0;used<n;){
            CHECK(now_ms()<limit);
            ssize_t got=read(phone,rx,n-used);
            if(got<0 && (errno==EAGAIN || errno==EINTR)){usleep(1000);continue;}
            CHECK(got>0);
            uint64_t stamp=now_ms();
            for(ssize_t i=0;i<got;i++)ack_byte(&delayed,s,rx[i],seq,expected,stamp);
            used+=got;
        }
        if(!part){
            CHECK(delayed.used==7 && !delayed.confirmed);
            struct ack_reader edge=delayed;
            ack_byte(&edge,s,valid[7],seq,expected,edge.started+119);
            CHECK(edge.used==8 && expire_ack(&edge,delayed.started+120));
            while(now_ms()-delayed.started<120)usleep(2000);
        }
        if(part==1)CHECK(!delayed.confirmed && !delayed.used && delayed.expired==1);
    }
    CHECK(delayed.confirmed==1 && !delayed.used && delayed.expired==1 && s->network);
    puts("LAB_ACK_TIMER expired=1 tail_ignored=1 retry_confirmed=1");
    unsigned used=0,ends[]={5*sizeof reader.buf+4+7,bytes};
    for(unsigned part=0;part<2;part++){
        unsigned end=ends[part];
        lab_send(mini,(const char*)tx+used,end-used);
        uint64_t limit=now_ms()+1000;
        while(used<end){
            CHECK(now_ms()<limit);
            ssize_t got=read(phone,rx,sizeof rx);
            if(got<0 && (errno==EAGAIN || errno==EINTR)){usleep(1000);continue;}
            CHECK(got>0 && (unsigned)got<=end-used);
            uint64_t stamp=now_ms();
            for(ssize_t i=0;i<got;i++)ack_byte(&reader,s,rx[i],seq,expected,stamp);
            used+=got;
        }
        if(!part)CHECK(!reader.confirmed && reader.used==11);
    }
    CHECK(!reader.used && reader.confirmed==1 && reader.duplicates==1 &&
          reader.invalid==6 && reader.resync==sizeof reader.buf+4);
    puts("LAB_ACK_STREAM partial=1 resync=1 split=1 joined=1");
    puts("LAB_RETURN rejected=5 confirmed=1 duplicate_ignored=1");
}
static void check_stream(const struct session *s,int mini,int phone){
    check_data_scope(s);
    uint8_t data[256],buf[64];
    unsigned frame=lab_encode(data,s->id,s->channel,255,lab_body,sizeof lab_body);
    unsigned n=frame;
    data[n++]=0x77;data[n++]=0xa5;data[n++]=0x5a;data[n++]=255;
    n+=lab_encode(data+n,s->id,s->channel,255,lab_body,sizeof lab_body);
    data[n-1]^=1;
    n+=lab_encode(data+n,s->id,s->channel-1,255,lab_body,sizeof lab_body);
    const uint8_t seq[]={0,255,255,0};
    for(unsigned i=0;i<sizeof seq;i++)
        n+=lab_encode(data+n,s->id,s->channel,seq[i],lab_body,sizeof lab_body);
    struct lab_stream r={.next=255};
    uint64_t limit=now_ms()+1500;
    unsigned offset=0;
    /* Expire a prefix on the live link, deliver its late tail, then a
       retransmission split across two reads and the following record. */
    unsigned ends[]={5,frame,4+4*frame+5,n};
    for(unsigned pass=0;pass<4;pass++){
        unsigned end=ends[pass];
        lab_send(phone,(const char*)data+offset,end-offset);
        while(offset<end){
            CHECK(now_ms()<limit);
            ssize_t got=read(mini,buf,sizeof buf);
            if(got<0 && (errno==EAGAIN || errno==EINTR)){usleep(1000);continue;}
            CHECK(got>0 && (unsigned)got<=end-offset);
            uint64_t received=now_ms();
            for(ssize_t i=0;i<got;i++)lab_feed(&r,s,buf[i],received,lab_verify_body);
            offset+=got;
        }
        if(!pass){
            CHECK(!r.accepted && r.used==5);
            struct lab_stream test=r;
            lab_feed(&test,s,data[5],r.started+119,lab_verify_body);
            CHECK(test.used==6 && lab_expire(&test,r.started+120));
            while(now_ms()-r.started<120)usleep(2000);
            CHECK(lab_expire(&r,now_ms()) && !lab_expire(&r,now_ms()));
        }
        if(pass==1)CHECK(!r.accepted && !r.used && r.next==255);
        if(pass==2)CHECK(!r.accepted && r.used==5);
    }
    CHECK(!r.used && r.next==1 && r.accepted==2 && r.wrong_sequence==1 && r.duplicates==1);
    CHECK(r.damaged==1 && r.bad_size>=1 && r.stale==1 && s->control && s->network);
    CHECK(r.expired==1);
    /* Withhold the ACK for sequence zero. A different body with the same
       number must never earn an ACK. Only the exact retry is acknowledged. */
    uint8_t changed[sizeof lab_body];
    memcpy(changed,lab_body,sizeof changed);
    changed[0]^=1;
    uint64_t retry_at=now_ms()+60;
    for(unsigned retry=0;retry<2;retry++){
        if(retry)while(now_ms()<retry_at)usleep(2000);
        unsigned size=lab_encode(data,s->id,s->channel,0,retry?lab_body:changed,sizeof lab_body);
        lab_send(phone,(const char*)data,size);
        for(unsigned used=0;used<size;){
            CHECK(now_ms()<limit);
            ssize_t got=read(mini,buf,size-used);
            if(got<0 && (errno==EAGAIN || errno==EINTR)){usleep(1000);continue;}
            CHECK(got>0);
            uint64_t received=now_ms();
            for(ssize_t i=0;i<got;i++)lab_feed(&r,s,buf[i],received,lab_verify_body);
            used+=got;
        }
        CHECK(!r.used && r.accepted==2 && r.next==1 && r.conflicts==1 && r.duplicates==1+retry);
        if(r.duplicates==2)check_return_path(s,mini,phone,&r);
    }
    printf("LAB_ACK missed=1 conflict_rejected=1 retry_ack=1 redelivered=0\n");
    printf("LAB_STREAM accepted=2 wrap=255-0 damaged=1 stale=1 sequence_rejected=1 split=ok expired=1 tail_rejected=1\n");
}
