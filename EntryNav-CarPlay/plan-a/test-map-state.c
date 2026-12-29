/* Offline reader test for the map queue. Build with cc -std=c11 -Wall -Wextra -Werror. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <fcntl.h>
#include "map-state.h"

int main(void){
    FILE *file=tmpfile();
    assert(file);
    char name[64];
    snprintf(name,sizeof name,"/proc/self/fd/%d",fileno(file));
    int reader=open(name,O_RDONLY);
    assert(reader>=0);
    struct map_state current={0};
    uint8_t key;
    assert(map_next(reader,&current,&key) && !current.count && !key);
    /* No frames presented during the burst. Cross both an 8-bit counter
       boundary and a file page, then drain exactly one command per frame. */
    const unsigned views[]={1,2,6,5,0};
    for(unsigned i=1;i<=520;i++){
        struct map_command action={{i*1000,i*1000+500,i,views[(i-1)%5]},"++=-b"[(i-1)%5],{0}};
        assert(write(fileno(file),&action,sizeof action)==(ssize_t)sizeof action);
    }
    for(unsigned i=1;i<=520;i++){
        assert(map_next(reader,&current,&key) && key=="++=-b"[(i-1)%5]);
        assert(current.count==i && current.view==views[(i-1)%5]);
    }
    assert(map_next(reader,&current,&key) && !key && current.count==520);
    struct map_command after={{900000,900001,522,7},'=',{0}};
    assert(write(fileno(file),&after,sizeof after)==(ssize_t)sizeof after);
    assert(map_next(reader,&current,&key) && key=='=' && current.count==522);
    assert(write(fileno(file),&after,sizeof after)==(ssize_t)sizeof after);
    assert(!map_next(reader,&current,&key) && !key);
    after.state.count++;
    after.key='?';
    assert(write(fileno(file),&after,sizeof after)==(ssize_t)sizeof after);
    assert(!map_next(reader,&current,&key) && !key && current.count==522);
    close(reader);
    fclose(file);
    puts("520 opdrachten in volgorde, hervatting na lege wachtrij en weigering van duplicaat geslaagd.");
}
