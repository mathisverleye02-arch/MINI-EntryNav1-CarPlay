/* Isolated test of the future adapter. No result from this copy reaches USB. */
#include "carplay-link.h"
#include "iap2-io.h"
#include "iap2-link.h"
/* Exercise the exact iap2_io callback ABI on both virtual ACM endpoints.
   The test pattern is arbitrary binary data, never a protocol transcript. */
static void check_iap_transport(struct session copy,int mini,int phone){
    struct mini_io m,p;
    CHECK(mini_io_bind(&m,&copy,mini) && mini_io_bind(&p,&copy,phone));
    uint8_t src[513],dst[513];
    for(unsigned i=0;i<sizeof src;i++)src[i]=(uint8_t)(i*17);
    for(int dir=0;dir<2;dir++){
        struct iap2_io *tx=dir?&m.ops:&p.ops,*rx=dir?&p.ops:&m.ops;
        CHECK(rx->read(rx->ctx,dst,1,1)==0);
        CHECK(tx->write(tx->ctx,src,1)==0);
        CHECK(tx->write(tx->ctx,src+1,sizeof src-1)==0);
        for(unsigned pos=0;pos<sizeof src;){
            unsigned left=sizeof src-pos;
            int n=rx->read(rx->ctx,dst+pos,left>31?31:left,500);
            CHECK(n>0 && (unsigned)n<=left);
            pos+=(unsigned)n;
        }
        CHECK(memcmp(src,dst,sizeof src)==0);
    }
    CHECK(control_event(&copy,copy.id,copy.channel,CHANNEL_LOST));
    CHECK(control_event(&copy,copy.id,copy.channel,CHANNEL_OPEN));
    CHECK(m.ops.write(m.ops.ctx,src,1)==-1 && p.ops.read(p.ops.ctx,dst,1,0)==-1);
    CHECK(mini_io_bind(&m,&copy,mini) && m.ops.read(m.ops.ctx,dst,1,0)==0);
    /* Preload the peer's two replies, then verify every accessory message. */
    const uint8_t params[]={1,3,16,0,1,244,0,100,3,1,10,0,2};
    CHECK(mini_io_bind(&p,&copy,phone));
    CHECK(!p.ops.write(p.ops.ctx,iap_detect,sizeof iap_detect));
    CHECK(!iap_send(&p.ops,0xc0,88,41,0,params,sizeof params));
    struct iap_link link;
    CHECK(!iap_open_link(&m.ops,41,1000,&link) && link.rx==88 && link.tx==41);
    uint8_t packet[IAP_LIMIT];
    int64_t end=mini_clock_ms()+1000;
    CHECK(!iap_exact(&p.ops,packet,6,end) && !memcmp(packet,iap_detect,6));
    CHECK(!iap_packet(&p.ops,packet,end) && packet[4]==0x80 && packet[5]==41);
    CHECK(!iap_packet(&p.ops,packet,end) && packet[4]==0x40 && packet[6]==88);
    CHECK(!copy.identified && !copy.authenticated);
    puts("LAB_IAP2 detect=1 syn=1 synack=1 ack=1 control=10 simulated_peer=1");
    puts("LAB_IAP_IO bytes=1026 stale=2 rebound=1");
}
static void check_projection(struct session copy){
    uint32_t id=copy.id,ch=copy.channel;
    struct projection p={0};
    CHECK(link_state(&copy)==LINK_IDENTIFY && !projection_request(&p,&copy));
    CHECK(control_event(&copy,id,ch,IDENTIFICATION_DONE));
    CHECK(link_state(&copy)==LINK_AUTH && !projection_request(&p,&copy));
    CHECK(control_event(&copy,id,ch,AUTH_FAILED));
    CHECK(link_state(&copy)==LINK_CONTROL && copy.network);
    CHECK(!control_event(&copy,id,ch,AUTH_DONE));
    CHECK(control_event(&copy,id,++ch,CHANNEL_OPEN));
    CHECK(control_event(&copy,id,ch,AUTH_DONE));
    CHECK(!projection_request(&p,&copy));
    CHECK(control_event(&copy,id,ch,IDENTIFICATION_FAILED));
    CHECK(!control_event(&copy,id,ch,IDENTIFICATION_DONE));
    CHECK(control_event(&copy,id,++ch,CHANNEL_OPEN));
    CHECK(control_event(&copy,id,ch,IDENTIFICATION_DONE));
    CHECK(control_event(&copy,id,ch,AUTH_DONE));
    CHECK(projection_request(&p,&copy) && !projection_request(&p,&copy));
    uint32_t token=p.token;
    CHECK(!projection_live(&p,&copy) && !projection_started(&p,&copy,id,ch-1,token));
    projection_stop(&p);
    CHECK(projection_request(&p,&copy) && !projection_started(&p,&copy,id,ch,token));
    CHECK(projection_started(&p,&copy,id,ch,p.token) && projection_live(&p,&copy));
    CHECK(control_event(&copy,id,ch,CHANNEL_LOST));
    CHECK(!projection_live(&p,&copy) && !projection_request(&p,&copy));
    projection_stop(&p);
    CHECK(!projection_started(&p,&copy,id,ch,p.token));
    puts("LAB_PROJECTION failed=2 stale=4 start=1 stopped=1 copy_only");
}

/* Synthetic MINI dial -> virtual phone. Never send these frames to a device. */
static unsigned dial_count;
static const char dial_keys[]="+-=b";
static void dial_received(uint8_t seq,const uint8_t *body,unsigned n){
    CHECK(seq==dial_count && seq<sizeof dial_keys-1 && n==1 && body[0]==dial_keys[seq]);
    dial_count++;
}
static void check_dial(const struct session *s,int mini,int phone,uint32_t old){
    CHECK(s->channel!=old && link_state(s)==LINK_IDENTIFY);
    struct lab_stream r={0};
    uint8_t data[128],buf[32];
    unsigned n=0,offset=0;
    dial_count=0;
    for(int j=-1;j<4;j++){
        unsigned i=j<0?0:(unsigned)j;
        n+=lab_encode(data+n,s->id,j<0?old:s->channel,i,(const uint8_t*)dial_keys+i,1);
        if(j==2)n+=lab_encode(data+n,s->id,s->channel,i,(const uint8_t*)dial_keys+i,1);
    }
    lab_send(mini,(const char*)data,n);
    uint64_t limit=now_ms()+1000;
    while(offset<n){
        CHECK(now_ms()<limit);
        ssize_t got=read(phone,buf,sizeof buf);
        if(got<0 && (errno==EAGAIN || errno==EINTR)){usleep(1000);continue;}
        CHECK(got>0 && (unsigned)got<=n-offset);
        uint64_t now=now_ms();
        for(ssize_t i=0;i<got;i++)lab_feed(&r,s,buf[i],now,dial_received);
        offset+=got;
    }
    CHECK(dial_count==4 && r.stale==1 && r.duplicates==1 && !r.used);
    puts("LAB_DIAL delivered=4 stale=1 duplicate=1");
}
