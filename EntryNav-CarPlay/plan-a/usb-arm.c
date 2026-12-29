/* PID 1 in an isolated ARM guest. Never run this program on the host. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <termios.h>
#include <time.h>
#include "iap2-session.h"
#ifndef SYNC_ROUNDS
#define SYNC_ROUNDS 1
#endif

#define CHECK(x) do {if(!(x)){printf("FAIL line %d %s: %s\n",__LINE__,#x,strerror(errno));if(getpid()==1)reboot(RB_POWER_OFF);exit(1);}}while(0)
static void put(const char *file,const char *s){
    int fd=open(file,O_WRONLY);
    CHECK(fd>=0);
    CHECK(write(fd,s,strlen(s))==(ssize_t)strlen(s));
    CHECK(!close(fd));
}
static void modules(void){
    FILE *f=fopen("/usb-order","r");
    CHECK(f);
    char path[128];
    while(fscanf(f,"%120s",path+6)==1){
        memcpy(path,"/mods/",6);
        int fd=open(path,O_RDONLY);
        CHECK(fd>=0);
        printf("LOAD %s ",path+6);
        CHECK(!syscall(SYS_finit_module,fd,"",0) || errno==EEXIST);
        puts("OK");
        close(fd);
    }
    fclose(f);
}
static unsigned host(void){
    DIR *d=opendir("/sys/class/net");
    CHECK(d);
    struct dirent *e;
    unsigned idx=0;
    while((e=readdir(d))){
        char path[360],dest[512];
        snprintf(path,sizeof path,"/sys/class/net/%s/device/driver",e->d_name);
        ssize_t n=readlink(path,dest,sizeof dest-1);
        if(n<0)continue;
        dest[n]=0;
        if(strstr(dest,"/cdc_ncm")){
            idx=if_nametoindex(e->d_name);
            break;
        }
    }
    closedir(d);
    return idx;
}
static int endpoint(unsigned id){
    int fd=socket(AF_PACKET,SOCK_RAW,htons(0x88b5));
    CHECK(fd>=0);
    struct ifreq r={0};
    CHECK(if_indextoname(id,r.ifr_name));
    CHECK(!ioctl(fd,SIOCGIFFLAGS,&r));
    r.ifr_flags|=IFF_UP;
    CHECK(!ioctl(fd,SIOCSIFFLAGS,&r));
    struct sockaddr_ll addr={.sll_family=AF_PACKET,.sll_protocol=htons(0x88b5),.sll_ifindex=id};
    CHECK(!bind(fd,(void*)&addr,sizeof addr));
    printf("LINK %s index=%u\n",r.ifr_name,id);
    return fd;
}
static unsigned devices(const char *path){
    DIR *d=opendir(path);
    CHECK(d);
    struct dirent *e;
    unsigned n=0;
    while((e=readdir(d))){
        if(e->d_name[0]=='.')continue;
        printf("DEVICE %s/%s\n",path,e->d_name);
        n++;
    }
    closedir(d);
    return n;
}
static int carrier(unsigned id){
    char name[IF_NAMESIZE],path[80],v=0;
    CHECK(if_indextoname(id,name));
    snprintf(path,sizeof path,"/sys/class/net/%s/carrier",name);
    int fd=open(path,O_RDONLY);
    CHECK(fd>=0);
    CHECK(read(fd,&v,1)==1);
    close(fd);
    return v=='1';
}
static void transfer(int from,int to,unsigned tag,size_t length){
    unsigned char tx[1514],rx[2048];
    CHECK(length>=60 && length<=sizeof tx);
    memset(tx,255,6);
    memset(tx+6,0,6);
    tx[6]=2;tx[11]=tag;tx[12]=0x88;tx[13]=0xb5;
    for(unsigned i=14;i<sizeof tx;i++)tx[i]=(i*17+tag)%256;
    CHECK(send(from,tx,length,0)==(ssize_t)length);
    struct pollfd p={.fd=to,.events=POLLIN};
    int ready=poll(&p,1,2500);
    if(!ready){printf("NCM timeout tag=%u size=%zu\n",tag,length);errno=ETIMEDOUT;}
    CHECK(ready==1);
    ssize_t n=recv(to,rx,sizeof rx,0);
    CHECK(n==(ssize_t)length && !memcmp(tx,rx,length));
}
static uint64_t now_ms(void){
    struct timespec t;
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
    return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static void wait_acm(int present){
    for(int i=0;i<150;i++){
        if((access("/dev/ttyACM0",F_OK)==0)==present)return;
        usleep(10000);
    }
    CHECK(0);
}
static int serial(const char *path){
    /* A devtmpfs node can appear before the ACM port is ready to open. */
    int fd=-1;
    for(unsigned attempt=0;attempt<100;attempt++){
        fd=open(path,O_RDWR|O_NONBLOCK|O_NOCTTY);
        if(fd>=0 || (errno!=ENXIO && errno!=ENODEV && errno!=ENOENT && errno!=EINTR))break;
        usleep(10000);
    }
    CHECK(fd>=0);
    struct termios mode;
    CHECK(!tcgetattr(fd,&mode));
    cfmakeraw(&mode);
    CHECK(!tcsetattr(fd,TCSANOW,&mode));
    return fd;
}
/* Local test messages only. The ACM endpoints stand in for a future transport. */
static uint32_t message(int from,int to,uint32_t id,char event){
    unsigned char tx[8]={'L','A','B',event},rx[8];
    memcpy(tx+4,&id,4);
    CHECK(write(from,tx,3)==3);
    CHECK(write(from,tx+3,5)==5);
    size_t off=0;
    while(off<sizeof rx){
        struct pollfd p={.fd=to,.events=POLLIN};
        CHECK(poll(&p,1,1000)==1);
        ssize_t n=read(to,rx+off,sizeof rx-off);
        CHECK(n>0);
        off+=n;
    }
    CHECK(!memcmp(tx,rx,sizeof rx));
    uint32_t received;
    memcpy(&received,rx+4,4);
    return received;
}
#include "usb-control-lab.h"
static void unplug(int mini,int phone){
    close(mini);
    close(phone);
    put("UDC","\n");
    wait_acm(0);
    for(int i=0;i<100 && host();i++)usleep(10000);
    CHECK(!host());
}
#include "usb-lab-stream.h"
#include "carplay-lab.h"
#include "dial-live.h"
#include "map-state.h"
static int64_t map_us(void){
    struct timespec t;
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
    return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}
static void map_input(struct dial_link *link,struct session *s,int *mini,int *phone,
                      int a,int b,unsigned h,unsigned g,int port,int state,uint8_t *view){
    uint8_t key;
    ssize_t n=read(port,&key,1);
    if(n<0 && (errno==EAGAIN || errno==EINTR))return;
    if(!n)return;
    CHECK(n==1);
    if(key=='0')return;
    CHECK(key && strchr("+-=b!?",key));
    int64_t read_us=map_us();
    dial_command(link,s,mini,phone,a,b,h,g,key);
    if(key=='!' || key=='?' || !received_key)return;
    unsigned zoom=*view&3,forward=*view&4;
    switch(received_key){
    case '+':if(zoom<3)zoom++;break;
    case '-':if(zoom)zoom--;break;
    case '=':if(!zoom)zoom=1;forward^=4;break;
    case 'b':zoom=0;break;
    default:CHECK(0);
    }
    *view=zoom?(forward|zoom):0;
    struct map_command update={{read_us,map_us(),link->count,*view},received_key,{0}};
    CHECK(write(state,&update,sizeof update)==(ssize_t)sizeof update);
    printf("LAB_MAP count=%u channel=%u key=%c view=%u\n",link->count,s->channel,received_key,*view);
}
static void av_run(struct session *s,int *mini,int *phone,int a,int b,unsigned h,unsigned g){
    int port=-1,state=-1;
    uint8_t view=0;
    struct dial_link link={0};
    if(getenv("MINI_MAP_DIAL")){
        port=open("/dev/vport0p2",O_RDONLY|O_NONBLOCK);
        state=open("/run/map.view",O_CREAT|O_EXCL|O_WRONLY|O_APPEND,0600);
        CHECK(port>=0 && state>=0);
    }
    if(getenv("MINI_USB_MEDIA")){
        /* This file only advertises the lab NCM interfaces to the synthetic
           player. It must never be treated as permission to start CarPlay. */
        CHECK(link_state(s)==LINK_IDENTIFY && !can_request_carplay(s,s->id,s->channel));
        FILE *linkfile=fopen("/run/ncm.tmp","w");
        CHECK(linkfile && fprintf(linkfile,"%u %u\n",h,g)>0);
        CHECK(!fclose(linkfile) && !rename("/run/ncm.tmp","/run/ncm.link"));
    }
    FILE *stamp=NULL;
    for(int i=0;i<3000 && !stamp;i++){
        stamp=fopen("/run/av.start","r");
        if(!stamp)usleep(50000);
    }
    unsigned long long origin;
    CHECK(stamp && fscanf(stamp,"%llu",&origin)==1);
    fclose(stamp);
    origin/=1000;
    unsigned seq=0,probes=0;
    int streaming=getenv("MINI_USB_MEDIA")!=NULL;
    uint64_t next_pair=0;
    uint64_t next_probe=origin;
    for(int step=0;step<=6*SYNC_ROUNDS;step++){
        uint64_t target=origin+30000*(step/6)+(step==6*SYNC_ROUNDS?0:3000+4500*(step%6));
        while(now_ms()<target){
            if(port>=0)map_input(&link,s,mini,phone,a,b,h,g,port,state,&view);
            if(!streaming || now_ms()>=next_pair){
                pump_pair(a,b,seq++);
                next_pair=now_ms()+200;
            }
            if(streaming && probes<30*SYNC_ROUNDS && now_ms()>=next_probe){
                uint32_t token=begin_probe(s,now_ms(),500);
                CHECK(token && message(*mini,*phone,token,'?')==token);
                CHECK(!probe_reply(s,s->id,s->channel,token-1,now_ms()));
                CHECK(probe_reply(s,s->id,s->channel,message(*phone,*mini,token,'!'),now_ms()));
                CHECK(!can_request_carplay(s,s->id,s->channel));
                next_probe+=1000;
                probes++;
                if(probes%30==10)check_stream(s,*mini,*phone);
                if(probes%30==2 || probes%30==16)check_retry(s,*mini,*phone);
            }
            if(port<0)usleep(35000);
            else{
                /* Wake immediately on a dial event, including queued retries.
                   Preserve the periodic liveness and recovery schedule. */
                struct pollfd input={port,POLLIN,0};
                uint64_t now=now_ms();
                if(now<target){
                    int rc=poll(&input,1,target-now<35?(int)(target-now):35);
                    CHECK(rc>=0 || errno==EINTR);
                    if(rc>0 && !(input.revents&POLLIN))usleep(1000);
                }
            }
        }
        if(step==6*SYNC_ROUNDS)break;
        uint64_t begin=now_ms()-origin;
        uint32_t old=s->channel;
        recover_control(s,mini,phone,a,b,h,g,step%3);
        if(streaming)check_dial(s,*mini,*phone,old);
        printf("AV_EVENT %d %llu %llu\n",step,(unsigned long long)begin,
               (unsigned long long)(now_ms()-origin));
    }
    if(port>=0){close(port);close(state);}
    printf("AV_NCM pairs=%u\n",seq);
    if(getenv("MINI_USB_MEDIA")){
        printf("AV_CONTROL replies=%u old_rejected=%u\n",probes,probes);
        CHECK(probes==30*SYNC_ROUNDS);
    }
}
#ifdef MINI_NBT
#include "nbt-arm.h"
#endif
int main(void){
    int combined=getpid()!=1;
    if(combined){
        char cmd[2048];
        FILE *f=fopen("/proc/cmdline","r");
        if(getppid()!=1 || !getenv("MINI_USB_AV") || !f || !fgets(cmd,sizeof cmd,f)
           || !strstr(cmd,"rdinit=/menu-init mini_ram_lab=1") || !strstr(cmd,"MINI_USB_AV=1"))return 2;
        fclose(f);
    }
    setbuf(stdout,NULL);
    struct utsname u;
    CHECK(!uname(&u));
    printf("KERNEL %s %s\n",u.release,u.machine);
    if(!combined){
        CHECK(!mount("sysfs","/sys","sysfs",0,NULL));
        CHECK(!mount("proc","/proc","proc",0,NULL));
        CHECK(!mount("devtmpfs","/dev","devtmpfs",0,NULL));
    }
    modules();
    CHECK(devices("/sys/class/udc")==1);
    printf("ROLE_SWITCH_DEVICES %u\n",devices("/sys/class/usb_role"));
    CHECK(!mount("configfs","/cfg","configfs",0,NULL));
    CHECK(!mkdir("/cfg/usb_gadget/test",0755));
    CHECK(!chdir("/cfg/usb_gadget/test"));
    put("idVendor","0x1d6b");
    CHECK(!mkdir("functions/acm.lab",0755));
    CHECK(!mkdir("functions/ncm.lab",0755));
    CHECK(!mkdir("configs/c.1",0755));
    CHECK(!symlink("/cfg/usb_gadget/test/functions/acm.lab","configs/c.1/acm.lab"));
#ifdef MINI_NBT
    nbt_test();
    return 0;
#endif
    struct session s={0};
    struct session clock_test={0};
    CHECK(begin_session(&clock_test));
    CHECK(!request_change(&clock_test,clock_test.id,UINT64_MAX-2999));
    CHECK(request_change(&clock_test,clock_test.id,100));
    CHECK(!finish_change(&clock_test,clock_test.id,99) && clock_test.phase==OFFLINE);
    puts("LAB_ROLE overflow=1 reversed_clock=1");
    CHECK(begin_session(&s) && request_change(&s,s.id,100));
    CHECK(!finish_change(&s,s.id,3100) && s.phase==OFFLINE);
    puts("SIM timeout rejected");
    int interactive=!combined && getenv("MINI_DIAL");
    for(int round=-1;round<((combined||interactive)?1:2);round++){
        CHECK(!host());
        CHECK(begin_session(&s));
        uint32_t id=s.id;
        put("idProduct","0x0105");
        put("UDC","dummy_udc.0");
        wait_acm(1);
        int mini=serial("/dev/ttyACM0"),phone=serial("/dev/ttyGS0");
        CHECK(!host() && !can_request_carplay(&s,id,s.channel));
        CHECK(message(mini,phone,id,'Q')==id);
        uint64_t start=now_ms();
        CHECK(request_change(&s,id,start));
        CHECK(!request_change(&s,id,now_ms()));
        printf("SIM session=%u MINI=host phone=device ACM only\n",id);
        if(round<0){
            unplug(mini,phone);
            stop_session(&s,id);
            CHECK(!finish_change(&s,id,now_ms()) && s.phase==OFFLINE);
            puts("SIM cable lost during switch, late completion rejected");
            continue;
        }
        CHECK(message(phone,mini,id,'A')==id);
        unplug(mini,phone);
        /* dummy_hcd is fixed. Re-enumerate with the other profile and
           move each simulated peer to the opposite end of the cable. */
        put("idProduct","0x0104");
        CHECK(!symlink("/cfg/usb_gadget/test/functions/ncm.lab","configs/c.1/ncm.lab"));
        put("UDC","dummy_udc.0");
        wait_acm(1);
        phone=serial("/dev/ttyACM0");
        mini=serial("/dev/ttyGS0");
        CHECK(finish_change(&s,id,now_ms()));
        CHECK(message(phone,mini,id,'C')==id && message(mini,phone,id,'R')==id);
        CHECK(control_event(&s,id,s.channel,CHANNEL_OPEN));
        uint64_t control_ms=now_ms()-start;
        stop_session(&s,message(phone,mini,id-1,'X'));
        CHECK(s.phase==MINI_DEVICE && s.control && !s.network);
        printf("SIM session=%u MINI=device phone=host ACM reversed, stale close ignored\n",id);
        unsigned h=0;
        for(int i=0;i<100 && !h;i++){usleep(30000);h=host();}
        CHECK(h);
        FILE *f=fopen("functions/ncm.lab/ifname","r");
        char name[16];
        CHECK(f && fscanf(f,"%15s",name)==1);
        fclose(f);
        unsigned g=if_nametoindex(name);
        CHECK(g && g!=h);
        int a=endpoint(h),b=endpoint(g);
        for(int i=0;i<200 && (!carrier(h)||!carrier(g));i++)usleep(10000);
        CHECK(carrier(h) && carrier(g));
        const unsigned sizes[]={60,512,1024,1514};
        for(int i=0;i<64;i++){
            transfer(a,b,round*128+2*i,sizes[i%4]);
            transfer(b,a,round*128+2*i+1,sizes[i%4]);
            if(i==0){
                s.network=true;
                printf("SIM session=%u control_ms=%llu first_NCM_roundtrip_ms=%llu\n",
                       id,(unsigned long long)control_ms,(unsigned long long)(now_ms()-start));
            }
            if(!combined && !interactive && (i==16 || i==40)){
                recover_control(&s,&mini,&phone,a,b,h,g,i==40);
                CHECK(message(phone,mini,id,'P')==id);
            }
        }
        printf("NCM round=%d host->device=64 device->host=64 sizes=60,512,1024,1514 verified\n",round+1);
        check_projection(s);
        if(!interactive && !combined)check_iap_transport(s,mini,phone);
        CHECK(link_state(&s)==LINK_IDENTIFY);
        if(interactive)live_dial(&s,&mini,&phone,a,b,h,g);
        else if(combined)av_run(&s,&mini,&phone,a,b,h,g);
        else{
            check_retry(&s,mini,phone);
            check_stream(&s,mini,phone);
            unsigned first=s.channel;
            for(int j=0;j<3;j++)
                recover_control(&s,&mini,&phone,a,b,h,g,2);
            CHECK(s.channel==first+3 && s.control && s.losses==3 && s.network);
            check_dial(&s,mini,phone,first);
            printf("BURST recovered=3 session=%u network=up\n",s.id);
        }
        CHECK(message(mini,phone,id,'T')==id);
        CHECK(!can_request_carplay(&s,id,s.channel));
        puts("SIM control+NCM OK, iAP2 identification and MFi absent, CarPlay blocked");
        close(a);close(b);
        unplug(mini,phone);
        stop_session(&s,id);
        CHECK(s.phase==OFFLINE && !s.control && !s.network);
        CHECK(!unlink("configs/c.1/ncm.lab"));
        puts("DISCONNECTED");
    }
    /* One serial write so other guest diagnostics cannot split the line ending. */
    static const char success[]="\nUSB_ARM_PASS\n";
    CHECK(write(STDOUT_FILENO,success,sizeof success-1)==(ssize_t)sizeof success-1);
    if(!combined)reboot(RB_POWER_OFF);
    return 0;
}
