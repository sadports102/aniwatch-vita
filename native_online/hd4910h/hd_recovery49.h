/* Bounded per-block retry bookkeeping; owned exclusively by the network worker. */
#ifndef AW_HD_RECOVERY49_H
#define AW_HD_RECOVERY49_H
#include <stdint.h>
#include <string.h>
#define AW49NET_REQUEST_SECONDS 25L
#define AW49NET_DEMAND_MS 85000u
#define AW49NET_RETRY_DELAY_MS 500u
#define AW49NET_ATTEMPTS 3u
#define AW49NET_RETRY_SLOTS 32u
typedef struct { uint64_t pos; unsigned failures; } Aw49NetEntry;
typedef struct { Aw49NetEntry entries[AW49NET_RETRY_SLOTS]; uint32_t last_failure; int cooling; } Aw49NetRecovery;
static void aw49net_reset(Aw49NetRecovery *r){memset(r,0,sizeof *r);}
static unsigned aw49net_fail(Aw49NetRecovery *r,uint64_t pos,uint32_t now){
    Aw49NetEntry *empty=NULL;
    r->last_failure=now;r->cooling=1;
    for(unsigned i=0;i<AW49NET_RETRY_SLOTS;i++){
        Aw49NetEntry *e=&r->entries[i];
        if(e->failures&&e->pos==pos)return ++e->failures;
        if(!e->failures&&!empty)empty=e;
    }
    if(!empty)return AW49NET_ATTEMPTS;
    empty->pos=pos;empty->failures=1;return 1;
}
static void aw49net_success(Aw49NetRecovery *r,uint64_t pos){
    for(unsigned i=0;i<AW49NET_RETRY_SLOTS;i++)if(r->entries[i].failures&&r->entries[i].pos==pos){r->entries[i].failures=0;break;}
}
static int aw49net_ready(Aw49NetRecovery *r,uint32_t now){
    if(r->cooling&&(uint32_t)(now-r->last_failure)>=AW49NET_RETRY_DELAY_MS)r->cooling=0;
    return !r->cooling;
}
#endif
