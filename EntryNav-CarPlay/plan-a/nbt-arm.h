/* SPDX-License-Identifier: GPL-3.0-only */
#include "nbt-rtsp.h"
#include <ifaddrs.h>
#include "nbt-start.h"
#include "media-auth-lab.h"
/* Only compiled for the isolated dummy_hcd guest. The iAP2 peer lives in
   memory. The TCP connection uses the guest's separate USB NCM interfaces. */
#ifdef MINI_NBT_CHIP
#include <sys/wait.h>
#include <sys/prctl.h>
#include <grp.h>
static pid_t lab_child;
static int lab_channel;
static void nbt_lab_destination(struct sockaddr_in6 *dst){
    int pair[2];
    CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
    lab_child=fork();
    CHECK(lab_child>=0);
    if(!lab_child){
        if(dup2(pair[1],0)<0 || close_range(3,~0U,0) ||
           setgroups(0,NULL) || setgid(65534) || setuid(65534) ||
           prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))_exit(126);
        execl("/chip-probe","chip-probe",(char *)NULL);
        _exit(127);
    }
    close(pair[1]);
    lab_channel=pair[0];
    struct timeval timeout={6,0};
    CHECK(!setsockopt(lab_channel,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout));
    CHECK(send(lab_channel,&dst->sin6_addr,16,MSG_NOSIGNAL)==16);
    uint8_t b[512];
    ssize_t got=recv(lab_channel,b,sizeof b,MSG_TRUNC);
    CHECK(got>0 && (size_t)got<=sizeof b);
    unsigned size=(unsigned)got;
#else
static int nbt_lab_ready(void *arg,struct cp_attempt a){
    *(struct cp_attempt *)arg=a;
    return 0;
}
static void nbt_lab_destination(struct mini_receiver *r,struct session *s,
                                struct sockaddr_in6 *dst){
    char host[INET6_ADDRSTRLEN];
    CHECK(inet_ntop(AF_INET6,&dst->sin6_addr,host,sizeof host));
    struct iap2_carplay cfg={.address=host,.port=ntohs(dst->sin6_port),
        .mac="02:00:00:00:00:01",.source_version="lab",
        .public_key="0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"};
    struct cp_attempt a;
    CHECK(begin_nbt_host(s,s->id) && control_event(s,s->id,s->channel,CHANNEL_OPEN));
    CHECK(mini_begin(r,s,mini_clock_ms(),2000,nbt_lab_ready,&a));
    struct media_script msg={0};
    struct iap2_io io={media_enqueue,NULL,&msg};
    struct iap_link l={0};
    CHECK(nbt_start(r,a,&io,&l,&cfg)==EACCES && !msg.size);
    CHECK(media_auth_exchange(r,a,true,&l));
    CHECK(!nbt_start(r,a,&io,&l,&cfg));
    CHECK(nbt_start(r,a,&io,&l,&cfg)==EALREADY && !mini_active(r,a));
    const uint8_t *b=msg.bytes;
    unsigned size=msg.size;
#endif
    CHECK(size>=40 && iap_u16(b+2)==size && !iap_check(b,9) && b[7]==IAP_CONTROL &&
          !iap_check(b+9,size-9) && iap_u16(b+13)==0x4301);
    unsigned len=iap_u16(b+19);
    CHECK(len>=6 && len<=4+INET6_ADDRSTRLEN && iap_u16(b+15)==len+4 &&
          19+len+8<size && !b[19+len-1] && !iap_u16(b+17) && !iap_u16(b+21));
    const uint8_t *port=b+19+len;
    CHECK(iap_u16(port)==8 && iap_u16(port+2)==2);
    struct in6_addr address;
    CHECK(inet_pton(AF_INET6,(const char*)b+23,&address)==1 &&
          !memcmp(&address,&dst->sin6_addr,sizeof address) && iap_u16(port+6)==ntohs(dst->sin6_port));
    dst->sin6_addr=address;
    dst->sin6_port=htons(iap_u16(port+6));
    puts("NBT_HOST 4301=1 endpoint=decoded simulated_auth=1 projection=0");
}
static struct sockaddr_in6 local6(unsigned id){
    char name[IF_NAMESIZE];
    CHECK(if_indextoname(id,name));
    for(int i=0;i<60;i++){
        struct ifaddrs *list;
        CHECK(!getifaddrs(&list));
        for(struct ifaddrs *a=list;a;a=a->ifa_next){
            if(!a->ifa_addr || a->ifa_addr->sa_family!=AF_INET6 || strcmp(name,a->ifa_name))continue;
            struct sockaddr_in6 addr=*(struct sockaddr_in6*)a->ifa_addr;
            if(!IN6_IS_ADDR_LINKLOCAL(&addr.sin6_addr))continue;
            freeifaddrs(list);
            addr.sin6_scope_id=id;
            return addr;
        }
        freeifaddrs(list);
        usleep(100000);
    }
    CHECK(0);
    abort();
}
static int tcp6(struct sockaddr_in6 addr){
    int fd=socket(AF_INET6,SOCK_STREAM,0);
    CHECK(fd>=0);
    struct timeval t={4,0};
    CHECK(!setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t));
    CHECK(!setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t));
    CHECK(!bind(fd,(void*)&addr,sizeof addr));
    return fd;
}
static unsigned long rx_count(unsigned id){
    char name[IF_NAMESIZE],path[128];
    CHECK(if_indextoname(id,name));
    snprintf(path,sizeof path,"/sys/class/net/%s/statistics/rx_packets",name);
    FILE *f=fopen(path,"r");
    unsigned long n;
    CHECK(f && fscanf(f,"%lu",&n)==1);
    fclose(f);
    return n;
}
static void nbt_test(void){
#ifndef MINI_NBT_CHIP
    struct session s={0};
    struct mini_receiver receiver={0};
#endif
    CHECK(!symlink("/cfg/usb_gadget/test/functions/ncm.lab","configs/c.1/ncm.lab"));
    for(int round=1;round<=2;round++){
#ifndef MINI_NBT_CHIP
        CHECK(begin_session(&s) && !begin_nbt_host(&s,s.id));
#endif
        put("idProduct","0x0105");
        put("UDC","dummy_udc.0");
        wait_acm(1);
        unsigned h=0;
        for(int i=0;i<100 && !h;i++){usleep(30000);h=host();}
        FILE *f=fopen("functions/ncm.lab/ifname","r");
        char name[16];
        CHECK(f && fscanf(f,"%15s",name)==1);
        fclose(f);
        unsigned g=if_nametoindex(name);
        CHECK(h && g && h!=g);
        int a=endpoint(h),b=endpoint(g);
        usleep(2500000);
        transfer(a,b,1,512);
        transfer(b,a,2,1514);
        puts("NBT MINI=host phone=device NCM bidirectional");
        struct sockaddr_in6 dst=local6(h),src=local6(g);
        dst.sin6_port=htons(7000);
        int server=tcp6(dst),client=tcp6(src);
        CHECK(!listen(server,1));
#ifdef MINI_NBT_CHIP
        nbt_lab_destination(&dst);
#else
        s.network=true;
        nbt_lab_destination(&receiver,&s,&dst);
#endif
        dst.sin6_scope_id=g;
        unsigned long hr=rx_count(h),gr=rx_count(g);
        CHECK(!connect(client,(void*)&dst,sizeof dst));
        int peer=accept(server,NULL,NULL);
        CHECK(peer>=0);
        const char req[]="GET /info RTSP/1.0\r\nCSeq: 37\r\n\r\n";
        unsigned char buf[512];
        struct request q;
        const char options[]="OPTIONS * RTSP/1.0\r\nCSeq: 35\r\n\r\n"
            "SETUP /stream RTSP/1.0\r\nCSeq: 36\r\nContent-Length: 4\r\n\r\ntest";
        unsigned total=sizeof options-1,offset=0;
        CHECK(send(client,options,total,0)==(ssize_t)total);
        struct rtsp_stream stream={0};
        struct timeval read_timeout={3,0};
        CHECK(!setsockopt(peer,SOL_SOCKET,SO_RCVTIMEO,&read_timeout,sizeof read_timeout));
        for(unsigned seq=35;seq<=36;seq++){
            int used=rtsp_read(peer,&stream,&q);
            CHECK(used>0 && q.cseq==seq);
            offset+=(unsigned)used;
            struct response a0=lab_rtsp_dispatch(&q);
            unsigned len=0;
            unsigned char *reply=build_response(&q,&a0,&len);
            char received[256];
            CHECK(reply && len<sizeof received && send(peer,reply,len,0)==(ssize_t)len);
            free(reply);
            CHECK(recv(client,received,len,MSG_WAITALL)==(ssize_t)len);
            received[len]=0;
            if(seq==35){
                CHECK(strstr(received,"200 OK\r\n") && strstr(received,"CSeq: 35\r\n") &&
                      strstr(received,"Public: OPTIONS, GET\r\n"));
            }else{
                CHECK(q.body_n==4 && !memcmp(q.body,"test",4) &&
                      strstr(received,"403 Forbidden\r\n") && strstr(received,"CSeq: 36\r\n"));
            }
            CHECK(!rtsp_consume(&stream,(unsigned)used));
        }
        CHECK(offset==total);
        puts("RTSP_OPTIONS_PASS options=200 setup=403 pipelined=2");
        CHECK(send(client,req,8,0)==8);
        CHECK(recv(peer,stream.bytes,8,MSG_WAITALL)==8);
        stream.used=8;
        CHECK(!rtsp_next(&stream,&q));
        CHECK(send(client,req+8,sizeof req-9,0)==sizeof req-9);
        CHECK(rtsp_read(peer,&stream,&q)==sizeof req-1);
        CHECK(q.has_cseq && q.cseq==37 && !strcmp(q.path,"/info") && !strcmp(q.method,"GET"));
        struct response res=lab_rtsp_dispatch(&q);
        unsigned n;
        unsigned char *out=build_response(&q,&res,&n);
        CHECK(out && n<sizeof buf && send(peer,out,n,0)==(ssize_t)n);
        free(out);
        CHECK(recv(client,buf,n,MSG_WAITALL)==(ssize_t)n);
        buf[n]=0;
        CHECK(strstr((char*)buf,"403 Forbidden\r\n") && strstr((char*)buf,"CSeq: 37\r\n"));
        CHECK(rx_count(h)>=hr+3 && rx_count(g)>=gr+2);
        CHECK(!rtsp_consume(&stream,sizeof req-1));
        const char head[]="SETUP /big RTSP/1.0\r\nCSeq: 38\r\nContent-Length: 24576\r\n\r\n";
        CHECK(send(client,head,sizeof head-1,0)==sizeof head-1);
        for(unsigned i=0;i<48;i++){
            memset(buf,(int)i,sizeof buf);
            CHECK(send(client,buf,sizeof buf,0)==sizeof buf);
        }
        int big=rtsp_read(peer,&stream,&q);
        CHECK(big==(int)sizeof head-1+24576 && q.body_n==24576 && q.cseq==38 && stream.large);
        for(unsigned i=0;i<q.body_n;i++)CHECK(q.body[i]==i/512);
        struct response denied=lab_rtsp_dispatch(&q);
        CHECK(denied.status==403);
        out=build_response(&q,&denied,&n);
        CHECK(out && n<sizeof buf && send(peer,out,n,0)==(ssize_t)n);
        free(out);
        CHECK(recv(client,buf,n,MSG_WAITALL)==(ssize_t)n);
        buf[n]=0;
        CHECK(strstr((char*)buf,"403 Forbidden\r\n") && strstr((char*)buf,"CSeq: 38\r\n"));
        CHECK(!rtsp_consume(&stream,(unsigned)big) && !stream.large);
        puts("RTSP_LARGE_PASS body=24576 setup=403 released=1");
        CHECK(send(client,req,8,0)==8 && !shutdown(client,SHUT_WR));
        CHECK(rtsp_read(peer,&stream,&q)==-1 && !stream.used);
        puts("RTSP_DROP_PASS partial=discarded");
        close(peer);close(client);
        client=tcp6(src);
        CHECK(!connect(client,(void*)&dst,sizeof dst));
        peer=accept(server,NULL,NULL);
        CHECK(peer>=0 && send(client,head,sizeof head-1,0)==sizeof head-1);
        CHECK(rtsp_read_timed(peer,&stream,&q,120,1000)==-1 && errno==ETIMEDOUT);
        CHECK(!stream.large && !stream.used && !q.body);
        close(peer);close(client);
        client=tcp6(src);
        CHECK(!connect(client,(void*)&dst,sizeof dst));
        peer=accept(server,NULL,NULL);
        const char retry[]="OPTIONS * RTSP/1.0\r\nCSeq: 39\r\n\r\n";
        CHECK(peer>=0 && send(client,retry,sizeof retry-1,0)==sizeof retry-1);
        CHECK(rtsp_read(peer,&stream,&q)==(int)sizeof retry-1 && q.cseq==39);
        struct response fresh=lab_rtsp_dispatch(&q);
        CHECK(fresh.status==200);
        out=build_response(&q,&fresh,&n);
        CHECK(out && n<sizeof buf && send(peer,out,n,0)==(ssize_t)n);
        free(out);
        CHECK(recv(client,buf,n,MSG_WAITALL)==(ssize_t)n);
        buf[n]=0;
        CHECK(strstr((char*)buf,"200 OK\r\n") && strstr((char*)buf,"CSeq: 39\r\n"));
        CHECK(!rtsp_consume(&stream,sizeof retry-1));
        puts("RTSP_IDLE_PASS timeout=1 released=1 reconnect=200 same_usb=1");
        close(peer);close(server);close(client);close(a);close(b);
#ifdef MINI_NBT_CHIP
        CHECK(send(lab_channel,"403",3,MSG_NOSIGNAL)==3);
        int status=-1;
        CHECK(waitpid(lab_child,&status,0)==lab_child && WIFEXITED(status) && WEXITSTATUS(status)==0);
        CHECK(recv(lab_channel,buf,sizeof buf,0)==0);
        close(lab_channel);
#else
        mini_cancel(&receiver);
        stop_session(&s,s.id);
        CHECK(!mini_current(&receiver,receiver.attempt) && !s.network);
#endif
        put("UDC","\n");
        wait_acm(0);
        printf("NBT round=%d USB NCM IPv6 TCP 7000 RTSP /info 403 expected (no MFi)\n",round);
    }
    puts("NBT_ARM_PASS");
    reboot(RB_POWER_OFF);
}
