/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "nbt-rtsp.h"
static void write_all(int fd,const void *data,unsigned len){
    const unsigned char *p=data;
    while(len){
        ssize_t n=write(fd,p,len);
        assert(n>0);
        p+=n;len-=(unsigned)n;
    }
}
static void large_case(unsigned size,unsigned actual){
    struct rtsp_stream s={0};
    struct request q;
    int pair[2],status;
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    char header[128];
    int h=snprintf(header,sizeof header,"SETUP /big RTSP/1.0\r\nCSeq: 13\r\nContent-Length: %u\r\n\r\n",size);
    const char next[]="OPTIONS * RTSP/1.0\r\nCSeq: 14\r\n\r\n";
    pid_t writer=fork();
    assert(writer>=0);
    if(!writer){
        close(pair[0]);
        write_all(pair[1],header,(unsigned)h);
        unsigned char block[4093];
        for(unsigned pos=0;pos<actual;){
            unsigned n=actual-pos<sizeof block?actual-pos:sizeof block;
            for(unsigned j=0;j<n;j++)block[j]=(unsigned char)(pos+j);
            write_all(pair[1],block,n);
            pos+=n;
        }
        if(size==actual)write_all(pair[1],next,sizeof next-1);
        close(pair[1]);_exit(0);
    }
    close(pair[1]);
    int n=rtsp_read(pair[0],&s,&q);
    if(size==actual){
        assert(n==h+(int)size && q.body_n==size && q.cseq==13);
        assert(!!s.large==((unsigned)n>sizeof s.bytes));
        for(unsigned i=0;i<size;i++)assert(q.body[i]==(unsigned char)i);
        assert(rtsp_consume(&s,(unsigned)n-1)==-1);
        assert(!rtsp_consume(&s,(unsigned)n) && !s.large);
        n=rtsp_read(pair[0],&s,&q);
        assert(n==(int)sizeof next-1 && q.cseq==14 && lab_rtsp_dispatch(&q).status==200);
        assert(!rtsp_consume(&s,(unsigned)n));
        assert(!rtsp_read(pair[0],&s,&q));
    }else assert(n<0);
    assert(!s.large && !s.used && !s.required);
    close(pair[0]);
    assert(waitpid(writer,&status,0)==writer && WIFEXITED(status) && !WEXITSTATUS(status));
}
static void slow_case(int expires){
    const char request[]="OPTIONS * RTSP/1.0\r\nCSeq: 49\r\n\r\n";
    int pair[2],status;
    struct rtsp_stream s={0};
    struct request q={0};
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    pid_t writer=fork();
    assert(writer>=0);
    if(!writer){
        close(pair[0]);
        for(unsigned i=0;i<sizeof request-1;i+=4){
            unsigned left=sizeof request-1-i;
            write_all(pair[1],request+i,left<4?left:4);
            struct timespec delay={0,40000000};
            nanosleep(&delay,NULL);
        }
        close(pair[1]);_exit(0);
    }
    close(pair[1]);
    int64_t start=rtsp_ms();
    int got=rtsp_read_timed(pair[0],&s,&q,250,expires?150:2000);
    int err=errno;
    long long elapsed=(long long)(rtsp_ms()-start);
    if(expires){
        assert(got==-1 && err==ETIMEDOUT && !s.used && !s.large && !q.body);
    }else{
        assert(got==(int)sizeof request-1 && q.cseq==49);
        assert(!rtsp_consume(&s,(unsigned)got));
    }
    /* Leave late bytes on the old connection, never hand them to a new parser. */
    assert(waitpid(writer,&status,0)==writer && WIFEXITED(status) && !WEXITSTATUS(status));
    close(pair[0]);
    printf("PASS RTSP paced total_limit=%d elapsed_ms=%lld outcome=%s\n",
           expires?150:2000,elapsed,expires?"timeout":"complete");
}
static void idle_case(void){
    int pair[2];
    struct rtsp_stream s={0};
    struct request q={0};
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    const char data[]="SETUP /big RTSP/1.0\r\nCSeq: 13\r\nContent-Length: 65536\r\n\r\npartial";
    write_all(pair[1],data,sizeof data-1);
    assert(rtsp_read_timed(pair[0],&s,&q,70,2000)==-1 && errno==ETIMEDOUT);
    assert(!s.used && !s.required && !s.large && !q.body && !q.has_cseq);
    close(pair[0]);close(pair[1]);
    puts("PASS RTSP idle: incomplete 64 KiB released");
}
int main(void){
    slow_case(1);
    idle_case();
    slow_case(0);
    large_case(16000,16000);
    large_case(16384,16384);
    large_case(65536,65536);
    large_case(4194304,4194304);
    large_case(4194305,0);
    large_case(65536,32768);
    large_case(4194304,4194303);
    puts("PASS RTSP large: 4 MiB, over limit rejected, 2 partial bodies released, next request intact");
    static const char req[]="SETUP /stream RTSP/1.0\r\nCSeq: 9\r\nContent-Length: 4\r\n\r\na\0bc";
    struct rtsp_stream s={0};
    struct request q;
    for(unsigned i=1;i<sizeof req-1;i++){
        int fd[2];
        assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
        assert(write(fd[0],req,i)==(ssize_t)i);
        close(fd[0]);
        assert(rtsp_read(fd[1],&s,&q)==-1 && !s.used);
        close(fd[1]);
    }
    const char *invalid[]={"CSeq: 1\r\nCSeq: 2","CSeq: +1","CSeq: 4294967296",
        "Content-Length: -1","Content-Length: 5x","Content-Length: 0\r\nContent-Length: 0",
        "Transfer-Encoding: chunked"};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++){
        int n=snprintf((char*)s.bytes,sizeof s.bytes,"OPTIONS * RTSP/1.0\r\n%s\r\n\r\n",invalid[i]);
        assert(n>0 && parse_request(s.bytes,(unsigned)n,&q)<0);
    }
    int fd[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fd));
    assert(write(fd[0],req,sizeof req-1)==sizeof req-1);
    close(fd[0]);
    assert(rtsp_read(fd[1],&s,&q)==sizeof req-1 && q.body_n==4 && !memcmp(q.body,"a\0bc",4));
    struct response a=lab_rtsp_dispatch(&q);
    unsigned n=0;
    unsigned char *reply=build_response(&q,&a,&n);
    assert(a.status==403 && reply && n>12);
    free(reply);
    assert(!rtsp_consume(&s,sizeof req-1) && rtsp_read(fd[1],&s,&q)==0);
    close(fd[1]);
    printf("PASS RTSP: %zu cuts, 7 invalid headers, clean reconnect and binary body\n",sizeof req-2);
}
