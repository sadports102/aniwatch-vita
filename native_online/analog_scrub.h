#ifndef AW_ANALOG_SCRUB_H
#define AW_ANALOG_SCRUB_H
#include <stdint.h>
/* UI only: never calls AvPlayer, network or cache. One commit on neutral. */
typedef struct {
    uint64_t target;
    uint32_t last_tick;
    int active, armed;
} AwAnalogScrub;
static void aw_analog_cancel(AwAnalogScrub *s){s->active=0;s->armed=0;}
static int aw_analog_update(AwAnalogScrub *s,int lx,uint32_t tick,
                            uint64_t position,uint64_t duration,int ready){
    int x=lx-128, a=x<0?-x:x;
    if(!ready||!duration){aw_analog_cancel(s);return 0;}
    if(a<=35){
        int commit=s->active;
        s->active=0;s->armed=1;
        return commit;
    }
    if(!s->active){
        if(!s->armed||a<=50)return 0;
        s->active=1;s->last_tick=tick;
        s->target=position;
    }
    uint32_t dt=tick-s->last_tick;s->last_tick=tick;
    if(dt>100)dt=100; /* no huge jumps after a stalled UI frame */
    uint64_t cap=duration>1000?duration-1000:0;
    if(s->target>cap)s->target=cap;
    /* Same quadratic 10–120x acceleration as the local player. */
    if(a>50){
        double k=(a-50)/78.0;
        uint64_t step=(uint64_t)((10.0+110.0*k*k)*dt);
        if(x<0)s->target=step>s->target?0:s->target-step;
        else s->target=step>cap-s->target?cap:s->target+step;
    }
    return 0;
}
#endif
