/* SPDX-License-Identifier: GPL-3.0-only
 * Borrow a nonblocking serial descriptor on the session owner thread.
 * Rebind after reopen. Never replay a partial write on a new channel. */
#ifndef MINI_IAP2_IO_H
#define MINI_IAP2_IO_H
#include "upstream/cp.h"
#include "iap2-session.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

struct mini_io {
    const struct session *session;
    uint32_t id, channel;
    int fd;
    struct iap2_io ops;
};

static inline int64_t mini_clock_ms(void){
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static inline int mini_io_live(const struct mini_io *io){
    const struct session *s=io->session;
    return io->fd>=0 && s && transport_ready(s) && s->control &&
        s->id==io->id && s->channel==io->channel;
}
static inline int mini_transfer(struct mini_io *io,unsigned char *dst,
                                const unsigned char *src,unsigned n,unsigned ms){
    if(!io || !mini_io_live(io) || !n || n>INT_MAX || (!src && !dst))return -1;
    int64_t start=mini_clock_ms();
    if(start<0)return -1;
    struct pollfd p={.fd=io->fd,.events=src?POLLOUT:POLLIN};
    unsigned done=0;
    for(int first=1;;first=0){
        int64_t now=mini_clock_ms(),left=start+ms-now;
        if(now<start || !mini_io_live(io))break;
        if(left<=0 && !first){
            if(!src)return 0;
            break;
        }
        int rc=poll(&p,1,left>INT_MAX?INT_MAX:left>0?(int)left:0);
        if(rc<0 && errno==EINTR)continue;
        if(rc<0 || (p.revents&(POLLHUP|POLLERR|POLLNVAL)))break;
        if(!rc)continue;
        ssize_t got=src?write(io->fd,src+done,n-done):read(io->fd,dst,n);
        if(got<0 && (errno==EINTR || errno==EAGAIN))continue;
        if(got<=0)break;
        if(!src)return (int)got;
        done+=(unsigned)got;
        if(done==n)return 0;
    }
    io->fd=-1;
    return -1;
}
static inline int mini_io_read(void *ctx,unsigned char *b,unsigned n,unsigned ms){
    return b?mini_transfer(ctx,b,NULL,n,ms):-1;
}
static inline int mini_io_write(void *ctx,const unsigned char *b,unsigned n){
    return b?mini_transfer(ctx,NULL,b,n,1000):-1;
}
static inline bool mini_io_bind(struct mini_io *io,const struct session *s,int fd){
    *io=(struct mini_io){.fd=-1};
    if(!s || !s->control || !transport_ready(s))return false;
    int flags=fcntl(fd,F_GETFL);
    if(flags<0 || !(flags&O_NONBLOCK))return false;
    *io=(struct mini_io){s,s->id,s->channel,fd,{mini_io_write,mini_io_read,io}};
    return true;
}
#endif
