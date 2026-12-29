/* SPDX-License-Identifier: GPL-3.0-only */
#include <sys/socket.h>
#include <sys/wait.h>
#include <signal.h>
#include <stdlib.h>
static const char *image;
static int arm_bridge(service_client_t stream){
    int fd[2];
    if(socketpair(AF_UNIX,SOCK_STREAM,0,fd))return 1;
    pid_t pid=fork();
    if(pid<0)return 1;
    if(!pid){
        close(fd[0]);
        dup2(fd[1],0);dup2(fd[1],1);close(fd[1]);
        setenv("LD_LIBRARY_PATH","../root/usr/lib/x86_64-linux-gnu",1);
        execl("../root/usr/bin/qemu-system-arm","qemu-system-arm","-machine","virt,highmem=off",
          "-cpu","cortex-a15","-m","384M","-nodefaults","-nic","none","-display","none",
          "-monitor","none","-serial","stdio","-no-reboot","-sandbox",
          "on,obsolete=deny,elevateprivileges=deny,spawn=deny,resourcecontrol=deny",
          "-kernel","../vmlinuz","-initrd",image,"-append",
          "console=ttyAMA0 rdinit=/init loglevel=5 panic=1",(char*)NULL);
        perror("qemu-system-arm");_exit(127);
    }
    close(fd[1]);
    signal(SIGPIPE,SIG_IGN);
    FILE *rx=fdopen(fd[0],"r");
    int tx=dup(fd[0]),ok=0,cert=0;
    char line[256],data[4098];
    if(rx && tx>=0)while(fgets(line,sizeof line,rx)){
        unsigned n,ms;
        uint32_t count=0;
        if(sscanf(line,"W %u",&n)==1){
            if(!n || n>4096 || fread(data,1,n,rx)!=n ||
               service_send(stream,data,n,&count)!=SERVICE_E_SUCCESS || count!=n ||
               write(tx,"+",1)!=1)break;
        }else if(sscanf(line,"R %u %u",&n,&ms)==2){
            if(!n || n>4096 || !ms || ms>15000)break;
            service_error_t r=service_receive_with_timeout(stream,data+2,n,&count,ms);
            if((r!=SERVICE_E_SUCCESS && r!=SERVICE_E_TIMEOUT) || count>n)break;
            data[0]=count>>8;data[1]=count;
            if(write(tx,data,count+2)!=(ssize_t)count+2)break;
        }else{
            fputs(line,stdout);
            if(!strcmp(line,"iAP2 ontvangen aa00\n"))cert=1;
            if(!strncmp(line,"END ",4)){ok=cert && !strcmp(line,"END 0\n");break;}
        }
    }
    if(rx)fclose(rx);
    close(tx);
    kill(pid,SIGTERM);
    waitpid(pid,NULL,0);
    return !ok;
}
