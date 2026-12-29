/* Interactive lab channel. UART input is local to this isolated QEMU guest. */
static uint8_t received_key;
static void receive_key(uint8_t seq,const uint8_t *body,unsigned n){
    (void)seq;
    CHECK(n==1 && body[0] && strchr("+-=bvsm",body[0]));
    received_key=body[0];
}
static void dial_read(int fd,uint8_t *buf,unsigned n){
    uint64_t limit=now_ms()+1000;
    while(n){
        struct pollfd p={fd,POLLIN,0};
        CHECK(now_ms()<limit && poll(&p,1,1000)==1);
        ssize_t got=read(fd,buf,n);
        if(got<0 && (errno==EINTR || errno==EAGAIN))continue;
        CHECK(got>0);
        buf+=got;n-=got;
    }
}
/* One interactive USB session per guest. Keep the receiver across channel
   recovery, but never across a new USB session. */
struct dial_link {
    struct lab_stream receiver;
    uint32_t count;
    uint8_t previous[32];
    uint8_t first[32];
    unsigned previous_len;
    int late,drop;
};
static void dial_command(struct dial_link *link,struct session *s,int *mini,int *phone,
                         int a,int b,unsigned h,unsigned g,uint8_t key){
        struct lab_stream receiver=link->receiver;
        uint32_t count=link->count;
        uint8_t *previous=link->previous;
        unsigned previous_len=link->previous_len;
        int late=link->late,drop=link->drop;
        if(key=='?'){
            CHECK(previous_len);
            link->late=1;
            puts("DIAL_LATE");
            return;
        }
        if(key=='!' || key=='%'){
            link->drop=key=='%'?2:1;
            puts("DIAL_DROP");
            return;
        }
        if(key=='~'){
            uint32_t old=s->channel;
            recover_control(s,mini,phone,a,b,h,g,1);
            CHECK(s->channel!=old && link_state(s)==LINK_IDENTIFY);
            printf("DIAL_RESUME %u %u\n",s->id,s->channel);
            return;
        }
        CHECK(key && strchr("+-=bvsm",key) && link_state(s)==LINK_IDENTIFY);
        uint8_t seq=receiver.bound && receiver.channel==s->channel?receiver.next:0;
        uint8_t tx[40],rx[40];
        unsigned n=lab_encode(tx,s->id,s->channel,seq,&key,1);
        struct ack_reader ack={0};
        unsigned before=receiver.accepted,duplicates=receiver.duplicates;
        CHECK(count<UINT32_MAX);
        count++;
        received_key=0;
        int retries=0;
        for(int attempt=0;attempt<2;attempt++){
            lab_send(*mini,(char*)tx,n);
            dial_read(*phone,rx,n);
            for(unsigned i=0;i<n;i++)lab_feed(&receiver,s,rx[i],now_ms(),receive_key);
            CHECK(receiver.accepted==before+1 && received_key==key);
            uint32_t delivery=receiver.accepted;
            uint8_t body[5]={'A',delivery,delivery>>8,delivery>>16,delivery>>24};
            uint8_t reply[32];
            unsigned len=lab_encode(reply,s->id,s->channel,receiver.last[3],body,sizeof body);
            if(count==1)memcpy(link->first,reply,len);
            if(late && !attempt){
                /* Exercise an old ACK with the same 8-bit sequence number
                   after a full cycle, while the channel is still unchanged. */
                int wrap=count==257 && seq==0 && lab_u32(link->first+8)==s->channel;
                lab_send(*phone,(const char*)(wrap?link->first:previous),previous_len);
                if(wrap)puts("DIAL_WRAP_REPLAY");
            }
            if(attempt>=drop)lab_send(*phone,(char*)reply,len);
            /* A stale or fragmented ACK never extends the current deadline. */
            /* Local dial only. Keep the final wait and partial-frame expiry
               at 120 ms, but repeat the same token once after 65 ms. */
            uint64_t deadline=now_ms()+(attempt?120:65);
            while(!ack.confirmed){
                uint64_t now=now_ms();
                if(now>=deadline)break;
                struct pollfd ready={*mini,POLLIN,0};
                int rc=poll(&ready,1,(int)(deadline-now));
                if(!rc)break;
                if(rc<0 && errno==EINTR)continue;
                CHECK(rc==1 && (ready.revents&POLLIN));
                ssize_t got=read(*mini,rx,sizeof rx);
                if(got<0 && (errno==EAGAIN || errno==EINTR))continue;
                CHECK(got>0);
                for(ssize_t i=0;i<got;i++)ack_byte(&ack,s,rx[i],seq,count,now_ms());
            }
            memcpy(previous,reply,len);
            previous_len=len;
            if(ack.confirmed)break;
            retries++;
        }
        /* Never apply an unconfirmed action. Retire this delivery number,
           re-open ACM, and leave the last confirmed viewport intact. */
        if(!ack.confirmed){
            CHECK(retries==2 && receiver.duplicates==duplicates+1);
            uint32_t old=s->channel;
            link->receiver=receiver;
            link->count=count;
            link->previous_len=previous_len;
            link->late=link->drop=0;
            received_key=0;
            recover_control(s,mini,phone,a,b,h,g,1);
            CHECK(s->channel!=old && link_state(s)==LINK_IDENTIFY && s->network);
            printf("DIAL_CANCEL %u %u %u %c\n",s->id,s->channel,count,key);
            return;
        }
        CHECK(ack.confirmed==1 && receiver.duplicates==duplicates+(unsigned)retries);
        if(late){
            CHECK(ack.invalid && retries==drop);
            puts("DIAL_OLD_REJECTED");
            link->late=0;
        }
        printf("DIAL_OK %u %u %u %c %d\n",s->id,s->channel,count,received_key,retries);
        link->drop=0;
        link->receiver=receiver;
        link->count=count;
        link->previous_len=previous_len;
}
static void live_dial(struct session *s,int *mini,int *phone,int a,int b,unsigned h,unsigned g){
    int uart=serial("/dev/ttyAMA0");
    struct dial_link link={0};
    printf("DIAL_READY %u %u\n",s->id,s->channel);
    for(;;){
        struct pollfd p={uart,POLLIN,0};
        int rc=poll(&p,1,-1);
        if(rc<0 && errno==EINTR)continue;
        CHECK(rc==1);
        uint8_t key;
        CHECK(read(uart,&key,1)==1);
        if(key=='q')break;
        dial_command(&link,s,mini,phone,a,b,h,g,key);
    }
    close(uart);
}
