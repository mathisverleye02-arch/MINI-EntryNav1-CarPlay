/* Synthetic media over the guest's private NCM cable. A dedicated EtherType
   separates the stream from control recovery traffic. Not an Apple format. */
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <sys/socket.h>
#include <poll.h>
#include <stdatomic.h>

enum { MEDIA_CHUNK=1440, MEDIA_TYPE=0x88b6, LEAD_US=SYNC_FPS==30?100000:220000 };
/* Bounded storage, independent of the duration of a run. A slot can only
   be reused after its consumer publishes completion. */
enum { MEDIA_SLOTS=64 };
struct media_stream {
    int tx,rx;
    uint8_t **source;
    int *sizes;
    uint8_t *video[MEDIA_SLOTS];
    int16_t pcm[MEDIA_SLOTS][1920];
    int64_t arrival[AUDIO_COUNT+VIDEO_COUNT];
    int64_t sent[AUDIO_COUNT+VIDEO_COUNT];
    atomic_int audio_ready,video_ready,audio_used,video_used,failed;
    unsigned fragments,video_bytes;
};
static struct media_stream stream;
static int media_enabled;
static int media_socket(unsigned id){
    int fd=socket(AF_PACKET,SOCK_RAW,htons(MEDIA_TYPE));
    struct sockaddr_ll addr={.sll_family=AF_PACKET,.sll_protocol=htons(MEDIA_TYPE),.sll_ifindex=id};
    if(fd<0 || bind(fd,(void*)&addr,sizeof addr))return -1;
    return fd;
}
static int media_open(uint8_t **data,int *sizes){
    FILE *f=NULL;
    for(int i=0;i<500 && !f;i++){
        f=fopen("/run/ncm.link","r");
        if(!f)usleep(20000);
    }
    unsigned h,g;
    if(!f || fscanf(f,"%u %u",&h,&g)!=2 || h==g || !h || !g)return 0;
    fclose(f);
    stream.tx=media_socket(h);
    stream.rx=media_socket(g);
    stream.source=data;
    stream.sizes=sizes;
    int largest=0;
    for(int i=0;i<LOOP;i++)if(sizes[i]>largest)largest=sizes[i];
    if(!largest)return 0;
    memset(stream.pcm,0x55,sizeof stream.pcm);
    for(int i=0;i<MEDIA_SLOTS;i++){
        stream.video[i]=malloc(largest);
        if(!stream.video[i])return 0;
        memset(stream.video[i],0x55,largest);
    }
    int buffer=1024*1024;
    if(setsockopt(stream.rx,SOL_SOCKET,SO_RCVBUF,&buffer,sizeof buffer))return 0;
    printf("MEDIA NCM host=%u device=%u buffer_ms=%d\n",h,g,LEAD_US/1000);
    return stream.tx>=0 && stream.rx>=0;
}
static int media_send(char kind,unsigned seq,const void *src,unsigned len){
    uint8_t tx[24+MEDIA_CHUNK]={255,255,255,255,255,255,2,0,0,0,0,1,0x88,0xb6};
    tx[14]=kind;
    memcpy(tx+16,&seq,4);
    for(unsigned off=0;off<len;off+=MEDIA_CHUNK){
        unsigned n=len-off>MEDIA_CHUNK?MEDIA_CHUNK:len-off;
        memcpy(tx+20,&off,4);
        memcpy(tx+24,(const uint8_t*)src+off,n);
        unsigned size=n+24;
        if(size<60){memset(tx+size,0,60-size);size=60;}
        if(!off)stream.sent[(kind=='A'?0:AUDIO_COUNT)+seq]=ticks()-origin;
        if(send(stream.tx,tx,size,0)!=(ssize_t)size)return 0;
    }
    return 1;
}
static int media_receive(char kind,unsigned seq,void *dst,unsigned len){
    uint8_t tx[24]={255,255,255,255,255,255,2,0,0,0,0,1,0x88,0xb6};
    tx[14]=kind;
    memcpy(tx+16,&seq,4);
    for(unsigned off=0;off<len;off+=MEDIA_CHUNK){
        uint8_t rx[1600];
        unsigned n=len-off>MEDIA_CHUNK?MEDIA_CHUNK:len-off;
        struct pollfd p={stream.rx,POLLIN,0};
        if(poll(&p,1,1500)!=1)return 0;
        ssize_t got=recv(stream.rx,rx,sizeof rx,0);
        memcpy(tx+20,&off,4);
        if(got!=(ssize_t)(n+24<60?60:n+24) || memcmp(tx,rx,24))return 0;
        memcpy((uint8_t*)dst+off,rx+24,n);
        stream.fragments++;
    }
    stream.arrival[(kind=='A'?0:AUDIO_COUNT)+seq]=ticks()-origin;
    return 1;
}
static void media_pcm(int a,int16_t *pcm){
    for(int k=0;k<1920;k++){
        int16_t sample=stereo[a%BLOCKS][k];
        pcm[k]=a%PER_FRAME<5?sample:sample/5;
    }
}
/* Keep the sender independent of USB completion. Limit the queued work
   to four 20 ms groups, including the group currently being received. */
static void *send_media(void *unused){
    (void)unused;
    int v=0;
    if(SYNC_FPS==30 && setpriority(PRIO_PROCESS,0,-4))goto fail;
    for(int a=0;a<AUDIO_COUNT;a++){
        until(origin-LEAD_US+20000LL*a);
        int64_t limit=ticks()+3000000;
        while(a-atomic_load(&stream.audio_ready)>=4){
            if(atomic_load(&stream.failed) || ticks()>limit)goto fail;
            usleep(1000);
        }
        int16_t pcm[1920];
        media_pcm(a,pcm);
        if(!media_send('A',a,pcm,sizeof pcm))goto fail;
        while(v<VIDEO_COUNT && v*50<(a+1)*SYNC_FPS){
            int j=v%LOOP;
            if(!media_send('V',v,stream.source[j],stream.sizes[j]))goto fail;
            v++;
        }
    }
    return NULL;
fail:
    fprintf(stderr,"MEDIA failed sending video=%d\n",v);
    atomic_store(&stream.failed,1);
    return NULL;
}
static int wait_media(atomic_int *counter,int i);
static void *receive_media(void *unused){
    (void)unused;
    int v=0;
    if(SYNC_FPS==30 && setpriority(PRIO_PROCESS,0,-5))goto fail;
    for(int a=0;a<AUDIO_COUNT;a++){
        int16_t pcm[1920];
        int16_t *audio_slot=stream.pcm[a%MEDIA_SLOTS];
        if(a>=MEDIA_SLOTS && !wait_media(&stream.audio_used,a-MEDIA_SLOTS))goto fail;
        if(!media_receive('A',a,audio_slot,sizeof pcm))goto fail;
        media_pcm(a,pcm);
        if(memcmp(pcm,audio_slot,sizeof pcm))goto fail;
        atomic_store(&stream.audio_ready,a+1);
        while(v<VIDEO_COUNT && v*50<(a+1)*SYNC_FPS){
            int j=v%LOOP;
            unsigned n=stream.sizes[j];
            uint8_t *slot=stream.video[v%MEDIA_SLOTS];
            if(v>=MEDIA_SLOTS && !wait_media(&stream.video_used,v-MEDIA_SLOTS))goto fail;
            if(!media_receive('V',v,slot,n) || memcmp(stream.source[j],slot,n))goto fail;
            stream.video_bytes+=n;
            v++;
            atomic_store(&stream.video_ready,v);
        }
    }
    return NULL;
fail:
    fprintf(stderr,"MEDIA failed audio=%d video=%d\n",atomic_load(&stream.audio_ready),v);
    atomic_store(&stream.failed,1);
    return NULL;
}
static int wait_media(atomic_int *counter,int i){
    int64_t deadline=ticks()+3000000;
    while(atomic_load(counter)<=i){
        if(atomic_load(&stream.failed) || ticks()>deadline)return 0;
        usleep(1000);
    }
    return 1;
}
static int media_close(void){
    if(atomic_load(&stream.failed) || atomic_load(&stream.video_ready)!=VIDEO_COUNT ||
       atomic_load(&stream.audio_ready)!=AUDIO_COUNT)return 0;
    if(atomic_load(&stream.audio_used)!=AUDIO_COUNT || atomic_load(&stream.video_used)!=VIDEO_COUNT)return 0;
    printf("MEDIA verified video=%d bytes=%u audio=%d bytes=%zu fragments=%u\n",
           VIDEO_COUNT,stream.video_bytes,AUDIO_COUNT,AUDIO_COUNT*sizeof stream.pcm[0],stream.fragments);
    for(int i=0;i<MEDIA_SLOTS;i++)free(stream.video[i]);
    close(stream.tx);close(stream.rx);
    return send_all(stream.sent,sizeof stream.sent) && send_all(stream.arrival,sizeof stream.arrival);
}
