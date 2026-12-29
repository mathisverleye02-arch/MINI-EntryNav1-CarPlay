/* Limited lookahead: decode in order on one worker. Copy before the next
   decoder call since OpenH264 owns its output buffers. */
#include <semaphore.h>
enum { AHEAD=4 };
struct decoded_picture {
#ifdef MAP_CURVES
    uint8_t yuv[W*H*3/2];
#endif
    uint8_t rgb[W*H*4];
    Span dirty[BANDS];
    int pixels;
    int64_t cost;
};
static struct decoded_picture pictures[AHEAD];
/* One permit per slot. Wake the other thread immediately when ownership
   changes, without polling every 1 or 6 ms. Keep a bounded failure path. */
static sem_t free_slot,ready_slot;
static atomic_int decoder_failed;
static int take_slot(sem_t *slots){
    if(!sem_trywait(slots))return 1;
    struct timespec limit;
    if(clock_gettime(CLOCK_REALTIME,&limit))return 0;
    limit.tv_sec+=4;
    while(sem_timedwait(slots,&limit)){
        if(errno!=EINTR)return 0;
    }
    return 1;
}
static ISVCDecoder *worker_decoder;
#ifdef MAP_CURVES
static sem_t decoded_slot;
static int64_t decode_cpu[VIDEO_COUNT],copy_wall[VIDEO_COUNT],
               colour_wall[VIDEO_COUNT],colour_cpu[VIDEO_COUNT];
static pthread_t colour_worker;
/* With four vCPUs the display core can convert part of the next frame
   while waiting for presentation. Each worker writes disjoint pairs of rows. */
static int split_colour;
static pthread_t colour_assist;
static sem_t assist_start,assist_done;
static struct decoded_picture *assist_picture;
static int64_t assist_cpu;
enum { SPLIT_ROW=192 };
static void map_rows(struct decoded_picture *dst,int begin,int end){
    for(int y=begin;y<end;y+=2){
        map_rgb(dst->rgb+4*y*W,dst->yuv+y*W,dst->yuv+W*H+y*W/4,
                dst->yuv+W*H*5/4+y*W/4,0,W,W,4*W);
    }
}
static void *assist_colour(void *unused){
    (void)unused;
    for(;;){
        /* Expired pictures need no conversion. An idle assistant must
           survive catch-up, even if it takes longer than one slot timeout. */
        if(!take_slot(&assist_start)){
            if(errno==ETIMEDOUT && !atomic_load(&decoder_failed))continue;
            break;
        }
        if(!assist_picture)return NULL;
        int64_t cpu=thread_us();
        map_rows(assist_picture,0,SPLIT_ROW);
        assist_cpu=thread_us()-cpu;
        if(sem_post(&assist_done))break;
    }
    atomic_store(&decoder_failed,1);
    sem_post(&assist_done);
    return NULL;
}
static void *colour_media(void *unused){
    (void)unused;
    if(setpriority(PRIO_PROCESS,0,-3))goto fail;
    for(int i=0;i<VIDEO_COUNT;i++){
        if(!take_slot(&decoded_slot) || atomic_load(&decoder_failed))goto fail;
        struct decoded_picture *dst=&pictures[i%AHEAD];
        uint8_t *planes[]={dst->yuv,dst->yuv+W*H,dst->yuv+W*H*5/4};
        SSysMEMBuffer info={0};
        info.iStride[0]=W;info.iStride[1]=W/2;
        if(ticks()>=origin+(int64_t)i*1000000/SYNC_FPS+PERIOD){
            dst->pixels=0;
            memset(dst->dirty,0,sizeof dst->dirty);
        }else{
            int64_t start=ticks(),cpu=thread_us();
            dst->pixels=changed_bands(planes,&info,dst->dirty,0);
            if(split_colour){
                assist_picture=dst;
                if(sem_post(&assist_start))goto fail;
                map_rows(dst,SPLIT_ROW,H);
                if(!take_slot(&assist_done) || atomic_load(&decoder_failed))goto fail;
            }else paint_updates(dst->rgb,4*W,planes,&info,dst->dirty);
            colour_cpu[i]=thread_us()-cpu+(split_colour?assist_cpu:0);
            colour_wall[i]=ticks()-start;
        }
        if(sem_post(&ready_slot))goto fail;
    }
    if(split_colour){
        assist_picture=NULL;
        if(sem_post(&assist_start))goto fail;
    }
    return NULL;
fail:
    fprintf(stderr,"MEDIA failed colour errno=%d video_ready=%d\n",errno,atomic_load(&stream.video_ready));
    atomic_store(&decoder_failed,1);
    sem_post(&ready_slot);
    return NULL;
}
#endif
static void *decode_media(void *unused){
    (void)unused;
    if(SYNC_FPS==30 && setpriority(PRIO_PROCESS,0,-3))goto fail;
    for(int i=0;i<VIDEO_COUNT;i++){
        if(!take_slot(&free_slot))goto fail;
        if(!wait_media(&stream.video_ready,i))goto fail;
        struct decoded_picture *dst=&pictures[i%AHEAD];
        uint8_t *plane[3]={0};
        SBufferInfo info={0};
#ifdef MAP_CURVES
        int64_t cpu=thread_us();
#endif
        int64_t begin=ticks();
        uint8_t *input=stream.video[i%MEDIA_SLOTS];
#ifdef MINI_RECEIVER_TEST
        input=fixture_convert(input,stream.sizes[i%LOOP],1);
        if(!input)goto fail;
#endif
        int rc=(*worker_decoder)->DecodeFrameNoDelay(worker_decoder,input,
                     stream.sizes[i%LOOP],plane,&info);
        dst->cost=ticks()-begin;
#ifdef MAP_CURVES
        decode_cpu[i]=thread_us()-cpu;
#endif
        atomic_store(&stream.video_used,i+1);
        SSysMEMBuffer *b=&info.UsrData.sSystemBuffer;
        if(rc!=dsErrorFree || info.iBufferStatus!=1 || b->iWidth!=W ||
           b->iHeight!=H || b->iFormat!=videoFormatI420)goto fail;
        if(!plane[0] || !plane[1] || !plane[2] || b->iStride[0]<W || b->iStride[1]<W/2)goto fail;
        for(int j=0;j<LOOP;j++)
            if((plane[0][460*b->iStride[0]+40+STEP/2+STEP*j]>180)!=(j==i%LOOP))goto fail;
#ifdef MAP_CURVES
        /* Still decode references. The colour worker uses the same monotonic
           deadline and never reads the slot after expiry. */
        int64_t start=ticks();
        if(start<origin+(int64_t)i*1000000/SYNC_FPS+PERIOD){
            uint8_t *next=dst->yuv;
            for(int y=0;y<H;y++,next+=W)
                memcpy(next,plane[0]+y*b->iStride[0],W);
            for(int p=1;p<3;p++)
                for(int y=0;y<H/2;y++,next+=W/2)
                    memcpy(next,plane[p]+y*b->iStride[1],W/2);
            copy_wall[i]=ticks()-start;
        }
        if(sem_post(&decoded_slot))goto fail;
#else
        /* Warm-up has populated the comparison buffer and shown the last
           frame of the loop. The worker now owns all comparisons. */
        /* Still decode every H.264 reference. For an already expired
           presentation, leave previous[] at the last prepared picture.
           The next live delta then includes all intervening changes. */
        if(SYNC_FPS==30 && ticks()>=origin+(int64_t)i*1000000/SYNC_FPS+PERIOD){
            dst->pixels=0;
            memset(dst->dirty,0,sizeof dst->dirty);
        }else{
            dst->pixels=changed_bands(plane,b,dst->dirty,0);
            paint_updates(dst->rgb,4*W,plane,b,dst->dirty);
        }
        if(sem_post(&ready_slot))goto fail;
#endif
    }
    return NULL;
fail:
    fprintf(stderr,"MEDIA failed decoder errno=%d video_used=%d ready=%d\n",errno,
            atomic_load(&stream.video_used),atomic_load(&stream.video_ready));
    atomic_store(&decoder_failed,1);
#ifdef MAP_CURVES
    sem_post(&decoded_slot);
#endif
    sem_post(&ready_slot);
    return NULL;
}
