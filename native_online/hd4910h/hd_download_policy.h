#ifndef HD_DOWNLOAD_POLICY_H
#define HD_DOWNLOAD_POLICY_H
#include <stdint.h>
enum { HD_AUTO=0, HD_DUAL=1, HD_SINGLE=2, HD_TRIPLE=3 };
typedef struct {
    unsigned mode, width, slow, weak, single_kib, cooldown_error;
    unsigned dual_kib, healthy, triple_retry;
    unsigned cache_seen_full, last_cache_kib;
    uint32_t triple_retry_start;
    uint32_t cooldown_start, cooldown_ms;
} HdPolicy;
static inline void hd_policy_set(HdPolicy *p,unsigned mode){
    p->mode=mode;p->width=mode==HD_TRIPLE?3:mode==HD_DUAL?2:1;
    p->slow=p->weak=p->healthy=0;p->cache_seen_full=0;
    /* Manual mode may override speed backoff, never transport error backoff. */
    if(!p->cooldown_error)p->cooldown_ms=0;
}
static inline int hd_policy_backoff(HdPolicy *p,uint32_t now){
    if(p->cooldown_ms&&(uint32_t)(now-p->cooldown_start)>=p->cooldown_ms)p->cooldown_ms=0;
    return p->cooldown_ms!=0;
}
static inline unsigned hd_policy_poll(HdPolicy *p,uint32_t now,int buffering,unsigned target,unsigned single_sample,int available){
    if(single_sample){p->single_kib=p->single_kib?(p->single_kib*3u+single_sample)/4u:single_sample;
        if(target&&single_sample<target){if(p->slow<3)p->slow++;}else p->slow=0;}
    if(!available||p->mode==HD_SINGLE)return 1;
    if(hd_policy_backoff(p,now)){
        if(p->cooldown_error||!buffering)return 1;
        p->cooldown_ms=0; /* starvation permits a new speed trial immediately */
    }
    if(p->mode==HD_DUAL||p->mode==HD_TRIPLE)return 2;
    if(p->width==1&&(buffering||p->slow>=2)){p->width=2;p->weak=0;p->slow=0;}
    return p->width;
}
static inline void hd_policy_batch(HdPolicy *p,uint32_t now,unsigned speed,unsigned target,int complete,int failed,int denied,int buffering){
    if(denied){p->width=1;p->weak=0;return;}
    if(failed){p->width=1;p->weak=p->slow=0;p->cooldown_start=now;p->cooldown_ms=10000;p->cooldown_error=1;return;}
    if(!complete||p->mode!=HD_AUTO||p->width!=2)return;
    /* Compare against a smoothed single-request baseline. Never treat a
       cancelled batch, one slow batch or actual starvation as a reason to quit. */
    if(!buffering&&p->single_kib&&target&&speed<target&&(uint64_t)speed*100u<(uint64_t)p->single_kib*115u){
        if(++p->weak>=3){p->width=1;p->weak=p->slow=0;p->cooldown_start=now;p->cooldown_ms=15000;p->cooldown_error=0;}
    }else p->weak=0;
}
/* Native pipeline only. Cache thresholds are KiB; the 8 MiB target is
 * contiguous validated bytes, not decoder queues or in-flight requests. */
#define HD_PIPE_MAX 3u
#define HD_CACHE_FULL 8192u
#define HD_CACHE_LOW 6144u
#define HD_CACHE_CRITICAL 3072u
static inline void hd_pipe_mode(HdPolicy *p,unsigned mode,unsigned cache,unsigned target){
    hd_policy_set(p,mode);p->triple_retry=0;
    if(mode!=HD_AUTO)return;
    p->last_cache_kib=cache;
    /* Preserve learned transport rates when cycling back from manual modes. */
    if(target&&p->single_kib&&p->single_kib<target){
        p->width=2;
        if(cache<HD_CACHE_LOW&&p->dual_kib&&p->dual_kib<target)p->width=3;
    }
    p->cache_seen_full=cache>=HD_CACHE_FULL;
}
static inline void hd_pipe_seek(HdPolicy *p){
    p->cache_seen_full=0;p->last_cache_kib=0;p->slow=p->weak=0;
}
static inline void hd_pipe_fault(HdPolicy *p,uint32_t now){
    /* Keep the intended width. A single transient fault gets a short cap,
       not a permanent demotion to single; fatal/denied requests stop upstream. */
    p->cooldown_start=now;p->cooldown_ms=1500;p->cooldown_error=1;
    p->slow=p->weak=0;
}
static inline unsigned hd_pipe_width(HdPolicy *p,uint32_t now,int buffering,unsigned target){
    (void)target;
    if(p->mode==HD_SINGLE)return 1;
    if(p->mode==HD_AUTO&&buffering)p->width=3;
    unsigned width=p->mode==HD_DUAL?2:p->mode==HD_TRIPLE?3:p->width;
    if(hd_policy_backoff(p,now))return width>1?width-1:1;
    return width;
}
static inline void hd_pipe_cache(HdPolicy *p,uint32_t now,unsigned cache,unsigned target,int buffering){
    if(p->mode!=HD_AUTO)return;
    unsigned previous=p->last_cache_kib;p->last_cache_kib=cache;
    if(hd_policy_backoff(p,now))return;
    if(buffering){p->width=3;return;}
    if(cache>=HD_CACHE_FULL){
        p->cache_seen_full=1;p->slow=p->weak=0;p->triple_retry=0;
        if(p->width==3)p->width=(target&&p->single_kib>=target)?1:2;
        else if(p->width==2&&target&&p->single_kib>=target)p->width=1;
        return;
    }
    /* Initial zero read-ahead can simply mean that the demuxer is filling
       its own queues. Do not punish a fast single connection for that. */
    if(p->cache_seen_full&&cache<HD_CACHE_LOW&&cache<previous){
        if(cache<HD_CACHE_CRITICAL||(p->width==2&&!p->triple_retry)){p->width=3;p->triple_retry=0;}
        else if(p->width==1)p->width=2;
    }
}
static inline void hd_pipe_sample(HdPolicy *p,uint32_t now,unsigned width,unsigned duty,unsigned speed,unsigned target,int buffering){
    if(p->mode!=HD_AUTO||!target||duty<75||width!=p->width||hd_policy_backoff(p,now))return;
    if(p->triple_retry&&(uint32_t)(now-p->triple_retry_start)>=20000u)p->triple_retry=0;
    if(width==1)p->single_kib=p->single_kib?(p->single_kib*3u+speed)/4u:speed;
    if(width==2)p->dual_kib=p->dual_kib?(p->dual_kib*3u+speed)/4u:speed;
    if(buffering){p->width=3;return;}
    if(width<3){
        p->slow=speed<target?p->slow+1:0;
        if(speed<target&&p->last_cache_kib<HD_CACHE_LOW&&(p->cache_seen_full||p->slow>=2)&&!(width==2&&p->triple_retry)){
            p->width=width+1;p->slow=p->weak=0;
        }
    }else{
        /* Only abandon a recovery trial if sustained full-duty triple is
           materially worse than measured dual AND below the target. */
        int weak=p->dual_kib&&speed<target&&(uint64_t)speed*100u<(uint64_t)p->dual_kib*90u;
        p->weak=weak?p->weak+1:0;
        if(p->weak>=3){p->width=2;p->weak=p->slow=0;p->triple_retry=1;p->triple_retry_start=now;}
    }
}
#endif
