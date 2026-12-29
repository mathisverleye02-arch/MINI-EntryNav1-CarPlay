/* Only shared between the two processes of the isolated ARM test guest. */
#ifndef MINI_MAP_STATE_H
#define MINI_MAP_STATE_H
#include <stdint.h>
struct map_state {
    int64_t read_us,confirmed_us;
    uint32_t count,view;
};
/* The key travels in the guest queue only. Keep the host trace ABI unchanged. */
struct map_command { struct map_state state; uint8_t key; uint8_t reserved[7]; };
/* The producer appends one complete record per confirmed command in tmpfs.
   The reader advances only on a frame it will actually display. */
#include <unistd.h>
static inline int map_next(int fd,struct map_state *current,uint8_t *key){
    struct map_command record;
    *key=0;
    ssize_t n=read(fd,&record,sizeof record);
    if(!n)return 1;
    if(n!=(ssize_t)sizeof record)return 0;
    struct map_state next=record.state;
    if(record.key!='+' && record.key!='-' && record.key!='=' && record.key!='b')return 0;
    if(next.count<=current->count || next.view>7 ||
       next.view==4 || next.read_us>next.confirmed_us)return 0;
    *current=next;
    *key=record.key;
    return 1;
}
#endif
