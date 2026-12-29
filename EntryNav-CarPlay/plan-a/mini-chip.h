/* Bridge to an already initialized 19F7 libBMWiAP instance. The owner
 * serializes access. No key material, direct I2C operations or fallback. */
#ifndef MINI_CHIP_H
#define MINI_CHIP_H
#include <errno.h>
#include <stdint.h>
#include <string.h>
struct mini_chip {
    int (*device)(uint8_t *);
    int (*firmware)(uint8_t *);
    int (*protocol)(uint8_t *,uint8_t *);
    int (*length)(uint16_t *);
    int (*read_certificate)(uint8_t *,int,int,int *);
};
struct mini_chip_info {uint8_t device,firmware,major,minor;uint16_t length;};
/* Diagnostic only. No certificate reads or readiness decisions. */
static inline int mini_chip_versions(const struct mini_chip *chip,struct mini_chip_info *info){
    if(!info)return EINVAL;
    *info=(struct mini_chip_info){0};
    if(!chip || !chip->device || !chip->firmware || !chip->protocol)return ENODEV;
    struct mini_chip_info v={0};
    if(chip->device(&v.device) || chip->firmware(&v.firmware) ||
       chip->protocol(&v.major,&v.minor))return EIO;
    if(!v.major)return ENODATA;
    *info=v;
    return 0;
}
static inline int mini_chip_info(const struct mini_chip *chip,struct mini_chip_info *info){
    if(!info)return EINVAL;
    *info=(struct mini_chip_info){0};
    if(!chip || !chip->length)return ENODEV;
    struct mini_chip_info v;
    int status=mini_chip_versions(chip,&v);
    if(status)return status;
    if(chip->length(&v.length))return EIO;
    if(!v.length)return ENODATA;
    *info=v;
    return 0;
}
/* Read two independent snapshots, never infer MFi approval from version bytes. */
static inline int mini_chip_stable_versions(const struct mini_chip *chip,struct mini_chip_info *info){
    if(!info)return EINVAL;
    *info=(struct mini_chip_info){0};
    struct mini_chip_info first,second;
    int rc=mini_chip_versions(chip,&first);
    if(rc)return rc;
    rc=mini_chip_versions(chip,&second);
    if(rc)return rc;
    if(first.device!=second.device || first.firmware!=second.firmware ||
       first.major!=second.major || first.minor!=second.minor)return EAGAIN;
    *info=first;
    return 0;
}
/* The original function copies whole 128-byte pages, even at the tail.
 * Read into private page storage and publish only the declared length. */
static inline int mini_chip_certificate(void *ctx,uint8_t *out,unsigned *size){
    const struct mini_chip *chip=ctx;
    if(!size)return EINVAL;
    unsigned cap=*size; *size=0;
    if(!out || !chip || !chip->length || !chip->read_certificate)return ENODEV;
    uint16_t n=0;
    if(chip->length(&n))return EIO;
    if(!n || n>15*128 || n>cap)return EMSGSIZE;
    uint8_t bytes[15*128]={0};
    int used=0,rounded=((int)n+127)/128*128;
    if(chip->read_certificate(bytes,0,rounded,&used) || used!=rounded)return EIO;
    uint16_t confirmed=0;
    if(chip->length(&confirmed))return EIO;
    if(confirmed!=n)return ESTALE;
    memcpy(out,bytes,n);
    *size=n;
    return 0;
}
#endif
