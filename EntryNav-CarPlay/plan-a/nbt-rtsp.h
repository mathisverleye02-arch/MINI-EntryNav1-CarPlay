/* Modified for the EntryNav 1 research lab, 2026-12-29. See NOTICE.md at repository root. */
/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * Extracted from JayJay3071/nbt-android-auto src/carplay/cp_airplay.c
 * 084faf411e867854510af1c3a069171594f2019a. Isolated ARM lab only.
 * License in ../linux/COPYING.
 */
#include <errno.h>
#include <sys/socket.h>
#include <strings.h>
#include <stdlib.h>
#include <poll.h>
#include <time.h>
#include <stdint.h>
struct request {
    char method[16], path[128], protocol[16];
    unsigned cseq;
    int has_cseq;
    const unsigned char* body;
    unsigned body_n;
};

static int rtsp_number(const char *p,unsigned limit,unsigned *out){
    while(*p==' ' || *p=='\t')p++;
    if(*p<'0' || *p>'9')return -1;
    unsigned n=0;
    do{
        unsigned digit=(unsigned)(*p++-'0');
        if(n>(limit-digit)/10)return -1;
        n=n*10+digit;
    }while(*p>='0' && *p<='9');
    while(*p==' ' || *p=='\t')p++;
    if(*p)return -1;
    *out=n;
    return 0;
}
/* one whole request at the start of buf: its length, 0 = not complete yet, -1 = garbage */
static int parse_sized(const unsigned char* buf, unsigned n, struct request* r,unsigned *required)
{
    *required=0;
    const char* end = 0;
    unsigned i, head, clen = 0;
    char line[512];
    for (i = 0; i + 3 < n; ++i)
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            end = (const char*)buf + i;
            break;
        }
    if (!end)
        return n > 16384 ? -1 : 0;
    head = (unsigned)(end - (const char*)buf) + 4;
    if(head>16384 || memchr(buf,0,head))return -1;
    int has_length=0;
    memset(r, 0, sizeof(*r));
    {
        const char* p = (const char*)buf;
        while (p < end) {
            const char* e = p;
            unsigned k;
            while (e < end && *e != '\r')
                ++e;
            k = (unsigned)(e-p);
            if(k>=sizeof line || e[1]!='\n' || memchr(p,'\n',k))return -1;
            memcpy(line, p, k);
            line[k] = 0;
            if (p == (const char*)buf) {
                char extra;
                if (sscanf(line, "%15s %127s %15s %c", r->method, r->path, r->protocol,&extra)!=3)
                    return -1;
            } else if (!strncasecmp(line, "content-length:", 15)){
                if(has_length++ || rtsp_number(line+15,4*1024*1024,&clen))return -1;
            }
            else if (!strncasecmp(line, "cseq:", 5)) {
                if(r->has_cseq || rtsp_number(line+5,0xffffffffu,&r->cseq))return -1;
                r->has_cseq = 1;
            }else if(!strncasecmp(line,"transfer-encoding:",18) || !strchr(line,':'))return -1;
            p = e + 2;
        }
    }
    if (!r->method[0] || clen > 4 * 1024 * 1024)
        return -1;
    *required=head+clen;
    if (n < head + clen)
        return 0;
    r->body = buf + head;
    r->body_n = clen;
    return (int)(head + clen);
}
static inline int parse_request(const unsigned char *buf,unsigned n,struct request *r){
    unsigned required;
    return parse_sized(buf,n,r,&required);
}

struct response {
    int status;
    const char* type;
    unsigned char* body;   /* malloc'ed or 0 */
    unsigned body_n;
};

/* Buffer belongs to one TCP connection. The body is valid until consume. */
struct rtsp_stream {
    unsigned used,required;
    unsigned char *large;
    unsigned char bytes[16384];
};
/* Close or abandon a connection, including a partially received body. */
static inline void rtsp_reset(struct rtsp_stream *s){
    free(s->large);
    s->large=NULL;
    s->used=s->required=0;
}
static inline int rtsp_next(struct rtsp_stream *s,struct request *q){
    if(s->used<s->required)return 0;
    unsigned required;
    int n=parse_sized(s->large?s->large:s->bytes,s->used,q,&required);
    if(!n && !required && s->used==sizeof s->bytes)return -1;
    if(!n && required>sizeof s->bytes){
        /* The complete header was validated. Only allocate the announced
           length and never read bytes from the next message into this block. */
        if(s->large)return -1;
        s->large=malloc(required);
        if(!s->large)return -1;
        memcpy(s->large,s->bytes,s->used);
    }
    s->required=required;
    return n;
}
static inline int rtsp_consume(struct rtsp_stream *s,unsigned n){
    if(!n || n>s->used || n!=s->required)return -1;
    if(s->large){
        if(s->used!=n)return -1;
        rtsp_reset(s);
        return 0;
    }
    if(s->used>sizeof s->bytes)return -1;
    s->required=0;
    s->used-=n;
    memmove(s->bytes,s->bytes+n,s->used);
    return 0;
}
static inline int64_t rtsp_ms(void){
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
/* On failure close the TCP connection. Never reinterpret late bytes as
   the start of another message. The absolute budget survives short reads. */
static inline int rtsp_fail(struct rtsp_stream *s,struct request *q,int error){
    rtsp_reset(s);
    memset(q,0,sizeof *q);
    errno=error;
    return -1;
}
static inline int rtsp_read_timed(int fd,struct rtsp_stream *s,struct request *q,
                                  int idle_ms,int total_ms){
    if(fd<0 || idle_ms<=0 || total_ms<=0)return rtsp_fail(s,q,EINVAL);
    int64_t start=rtsp_ms();
    if(start<0)return rtsp_fail(s,q,EIO);
    const int64_t end=start+total_ms;
    int64_t idle=start+idle_ms;
    for(;;){
        int64_t now=rtsp_ms();
        if(now<start)return rtsp_fail(s,q,EIO);
        if(now>=end || now>=idle)return rtsp_fail(s,q,ETIMEDOUT);
        int n=rtsp_next(s,q);
        if(n<0)return rtsp_fail(s,q,EPROTO);
        if(n)return n;
        struct pollfd event={.fd=fd,.events=POLLIN};
        now=rtsp_ms();
        if(now<start)return rtsp_fail(s,q,EIO);
        int64_t left=(idle<end?idle:end)-now;
        if(left<=0)return rtsp_fail(s,q,ETIMEDOUT);
        int ready=poll(&event,1,(int)left);
        if(ready<0 && errno==EINTR)continue;
        if(ready<0)return rtsp_fail(s,q,errno);
        if(!ready)return rtsp_fail(s,q,ETIMEDOUT);
        unsigned char *data=s->large?s->large:s->bytes;
        unsigned cap=s->large?s->required:sizeof s->bytes;
        ssize_t got=recv(fd,data+s->used,cap-s->used,MSG_DONTWAIT);
        if(got<0 && (errno==EINTR || errno==EAGAIN || errno==EWOULDBLOCK))continue;
        if(got<0)return rtsp_fail(s,q,errno);
        if(!got){
            if(s->used)return rtsp_fail(s,q,ECONNRESET);
            rtsp_reset(s);
            memset(q,0,sizeof *q);
            return 0;
        }
        now=rtsp_ms();
        if(now<start)return rtsp_fail(s,q,EIO);
        if(now>=idle || now>=end)return rtsp_fail(s,q,ETIMEDOUT);
        idle=now+idle_ms;
        s->used+=(unsigned)got;
    }
}
static inline int rtsp_read(int fd,struct rtsp_stream *s,struct request *q){
    return rtsp_read_timed(fd,s,q,3000,15000);
}

static unsigned char* build_response(const struct request* q, const struct response* a, unsigned* n)
{
    char head[512];
    int k = snprintf(head, sizeof(head), "%s %d %s\r\n", q->protocol, a->status,
                     a->status == 200   ? "OK"
                     : a->status == 400 ? "Bad Request"
                     : a->status == 403 ? "Forbidden"
                     : a->status == 404 ? "Not Found"
                                        : "Internal Server Error");
    unsigned char* out;
    if (a->type)
        k += snprintf(head + k, sizeof(head) - k, "Content-Type: %s\r\n", a->type);
    if (a->status == 200 && !strcmp(q->method,"OPTIONS"))
        k += snprintf(head + k, sizeof(head) - k, "Public: OPTIONS, GET\r\n");
    if (q->has_cseq)
        k += snprintf(head + k, sizeof(head) - k, "CSeq: %u\r\n", q->cseq);
    k += snprintf(head + k, sizeof(head) - k, "Content-Length: %u\r\n\r\n", a->body_n);
    out = (unsigned char*)malloc((unsigned)k + a->body_n);
    if (!out)
        return 0;
    memcpy(out, head, (unsigned)k);
    if (a->body_n)
        memcpy(out + k, a->body, a->body_n);
    *n = (unsigned)k + a->body_n;
    return out;
}

/* Isolated receiver without an AirPlay authentication backend. */
static struct response lab_rtsp_dispatch(const struct request *q){
    if(!q->has_cseq || strcmp(q->protocol,"RTSP/1.0"))
        return (struct response){.status=400};
    if(!strcmp(q->method,"OPTIONS") && !strcmp(q->path,"*") && !q->body_n)
        return (struct response){.status=200};
    if((!strcmp(q->method,"GET") && !strcmp(q->path,"/info")) ||
       !strcmp(q->method,"SETUP") || !strcmp(q->method,"RECORD"))
        return (struct response){.status=403};
    return (struct response){.status=404};
}
