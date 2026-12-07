/* Native experiment only. A single multi owner handles BOTH urgent reads and
 * lookahead. No foreground easy transfers once this worker is running.
 * All bytes are staged and validated before publication. */
#ifndef HD_PIPELINE_H
#define HD_PIPELINE_H
#define HD_LANES HD_PIPE_MAX
#include "hd_recovery49.h"
typedef struct { PbJob job; uint64_t pos; size_t count; unsigned active; } HdLane;
static int hd_inflight(HdLane *lanes,uint64_t pos){
    for(unsigned i=0;i<HD_LANES;i++)if(lanes[i].active&&lanes[i].pos==pos)return 1;
    return 0;
}
static unsigned hd_lane_count(HdLane *lanes){unsigned count=0;for(unsigned i=0;i<HD_LANES;i++)count+=lanes[i].active;return count;}
/* Called under io_lock. Reserve cache capacity for already running jobs;
 * a demand is allowed to use a normal victim, but speculation is not. */
static int hd_next_block(HdLane *lanes,uint64_t *pos){
    unsigned d=atomic_load(&demand_block);
    uint64_t want=d?(uint64_t)(d-1)*CACHE:UINT64_MAX;
    if(want<total&&!peek_block(want)&&!hd_inflight(lanes,want)){*pos=want;return 1;}
    if(!cursor_end||sequential_reads<3||cursor_end>=total)return 0;
    uint64_t cur=(cursor_end-1)-(cursor_end-1)%CACHE;
    /* A distant metadata read or seek is serviced first, without speculating
     * around a stale playback cursor. */
    if(want<total&&(want<cur||want-cur>AHEAD_BLOCKS*CACHE))return 0;
    uint64_t low=cur>=HISTORY_BLOCKS*CACHE?cur-HISTORY_BLOCKS*CACHE:0;
    uint64_t high=cur+AHEAD_BLOCKS*CACHE;
    unsigned slots=0,reserved=0;
    for(int i=1;i<=MEDIA_SLOTS;i++)if(!blocks[i].n||blocks[i].base<low||blocks[i].base>high)slots++;
    for(unsigned i=0;i<HD_LANES;i++)if(lanes[i].active&&lanes[i].pos&&!is_tail(lanes[i].pos))reserved++;
    if(slots<=reserved)return 0;
    for(unsigned i=1;i<=AHEAD_BLOCKS;i++){
        uint64_t p=cur+(uint64_t)i*CACHE;
        if(p>=total||is_tail(p))break;
        if(!peek_block(p)&&!hd_inflight(lanes,p)){*pos=p;return 1;}
    }
    return 0;
}
static int hd_publish_block(uint64_t pos,const unsigned char *data,size_t n){
    int stored=0;pthread_mutex_lock(&io_lock);
    unsigned d=atomic_load(&demand_block);int urgent=d&&pos==(uint64_t)(d-1)*CACHE;
    uint64_t cur=cursor_end?(cursor_end-1)-(cursor_end-1)%CACHE:0;
    CacheSlot *b=NULL;
    if(!atomic_load(&prefetch_stop)&&!atomic_load(&seek_quiesce)&&!peek_block(pos)){
        if(urgent)b=choose_block(pos);
        else if(pos>cur&&pos-cur<=AHEAD_BLOCKS*CACHE&&!is_tail(pos))b=ahead_victim(cur);
        if(b){memcpy(b->data,data,n);b->base=pos;b->n=n;b->age=++cache_clock;b->prefetched=!urgent;stored=1;
            if(!urgent)ahead_fetches++;
            logmsg("PIPE stored block=%llu bytes=%u urgent=%d",(unsigned long long)pos,(unsigned)n,urgent);}
    }
    pthread_mutex_unlock(&io_lock);return stored;
}
static void hd_remove_lane(HdLane *l,int cancel){
    if(!l->active)return;
    if(cancel){transferred+=l->job.received;unvalidated_bytes+=l->job.received;ahead_cancelled++;}
    curl_multi_remove_handle(play_multi,l->job.easy);curl_easy_cleanup(l->job.easy);
    l->job.easy=NULL;l->active=0;
}
static int hd_add_lane(HdLane *l,unsigned index,uint64_t pos){
    if(pos>=total)return 0;
    if(!pb_setup(&l->job,url,CA_PATH,pos))return 0;
    l->pos=pos;l->count=(size_t)(total-pos<CACHE?total-pos:CACHE);
    l->job.dest=ahead_stage+index*CACHE;
    snprintf(l->job.range,sizeof l->job.range,"%llu-%llu",(unsigned long long)pos,(unsigned long long)(pos+l->count-1));
    if(curl_easy_setopt(l->job.easy,CURLOPT_RANGE,l->job.range)!=CURLE_OK||
       curl_easy_setopt(l->job.easy,CURLOPT_TIMEOUT,AW49NET_REQUEST_SECONDS)!=CURLE_OK||
       curl_multi_add_handle(play_multi,l->job.easy)!=CURLM_OK){curl_easy_cleanup(l->job.easy);l->job.easy=NULL;return 0;}
    l->active=1;requests++;logmsg("PIPE start lane=%u block=%llu",index,(unsigned long long)pos);return 1;
}
static int hd_lane_valid(HdLane *l,long status){
    PbJob *j=&l->job;
    return j->result==CURLE_OK&&status==206&&j->range_ok&&!j->encoded&&j->received==l->count&&j->begin==l->pos&&j->end==l->pos+l->count-1&&j->total==total;
}
/* The oldest missing demand gets a lane even if all lanes contain unrelated
 * work. Normally it is already in flight and neither transfer is interrupted. */
static int hd_pick_cancel(HdLane *lanes,unsigned width){
    unsigned d=atomic_load(&demand_block);uint64_t want=d?(uint64_t)(d-1)*CACHE:UINT64_MAX;
    unsigned count=hd_lane_count(lanes);
    int missing=0;
    if(want<total){pthread_mutex_lock(&io_lock);missing=!peek_block(want);pthread_mutex_unlock(&io_lock);}
    if(count<=width&&(!missing||hd_inflight(lanes,want)||count<width))return -1;
    int victim=-1;
    for(unsigned i=0;i<HD_LANES;i++)if(lanes[i].active&&lanes[i].pos!=want){
        if(victim<0||lanes[i].pos>lanes[victim].pos)victim=(int)i;
    }
    return victim;
}
/* Same contiguous-cache definition as the overlay. Called by network owner. */
static unsigned hd_pipe_cache_kib(void){
    pthread_mutex_lock(&io_lock);
    uint64_t start=cursor_end,end=start;
    for(unsigned i=0;i<CACHE_SLOTS&&end<total;i++){
        CacheSlot *b=peek_block(end-end%CACHE);
        if(!b||b->base+b->n<=end)break;
        end=b->base+b->n;
    }
    pthread_mutex_unlock(&io_lock);
    return (unsigned)((end-start)/1024u);
}
static int hd_pipeline_worker(void){
    HdLane lanes[HD_LANES]={0};uint32_t sample_tick=SDL_GetTicks();unsigned sample_bytes=0,sample_width=0,sample_jobs=0,dual_ms=0,triple_ms=0,single_ms=0;
    Aw49NetRecovery recovery={0};
    uint32_t last_tick=sample_tick, cache_tick=sample_tick;unsigned generation=atomic_load(&hd_generation);
    logmsg("PIPE worker entered max=3; foreground demand queued; recovery49 active timeout=%ld attempts=%u demand_ms=%u",AW49NET_REQUEST_SECONDS,AW49NET_ATTEMPTS,AW49NET_DEMAND_MS);
    while(!atomic_load(&prefetch_stop)&&!atomic_load(&hd_pipeline_failed)){
        uint32_t now=SDL_GetTicks(),dt=now-last_tick;
        unsigned prior_active=hd_lane_count(lanes);
        if(prior_active)network_seconds+=(double)dt/1000.0;
        if(prior_active==1)single_ms+=dt;
        if(prior_active==2)dual_ms+=dt;
        if(prior_active==3)triple_ms+=dt;
        last_tick=now;
        unsigned gen=atomic_load(&hd_generation);
        if(gen!=generation||atomic_load(&seek_quiesce)){
            generation=gen;aw49net_reset(&recovery);hd_pipe_seek(&hd_policy);cache_tick=now;
            for(unsigned i=0;i<HD_LANES;i++)hd_remove_lane(&lanes[i],1);
            atomic_store(&hd_active_jobs,0);sample_bytes=sample_jobs=sample_width=dual_ms=triple_ms=single_ms=0;sample_tick=now;atomic_store(&hd_dual_duty,0);atomic_store(&hd_triple_duty,0);
            sceKernelDelayThread(10000);continue;
        }
        unsigned mode=atomic_load(&hd_mode);
        if(mode!=hd_policy.mode){hd_pipe_mode(&hd_policy,mode,hd_pipe_cache_kib(),hd_target_kib);logmsg("HD mode applied=%u",mode);sample_bytes=sample_jobs=sample_width=dual_ms=triple_ms=single_ms=0;sample_tick=now;}
        if((uint32_t)(now-cache_tick)>=1000u){
            unsigned before=hd_policy.width,kib=hd_pipe_cache_kib();
            hd_pipe_cache(&hd_policy,now,kib,hd_target_kib,atomic_load(&hd_buffering));
            if(before!=hd_policy.width)logmsg("HD cache policy %u->%u cache_KiB=%u",before,hd_policy.width,kib);
            cache_tick=now;
        }
        if((uint32_t)(now-sample_tick)>=5000u){
            unsigned elapsed=(uint32_t)(now-sample_tick);
            unsigned duty=(unsigned)((uint64_t)dual_ms*100u/elapsed), triple=(unsigned)((uint64_t)triple_ms*100u/elapsed), single=(unsigned)((uint64_t)single_ms*100u/elapsed);
            atomic_store(&hd_dual_duty,duty>100?100:duty);atomic_store(&hd_triple_duty,triple>100?100:triple);
            unsigned speed=(unsigned)((uint64_t)sample_bytes*1000u/1024u/elapsed);
            if(sample_jobs){atomic_store(&last_get_kib,speed);if(speed>atomic_load(&hd_peak_kib))atomic_store(&hd_peak_kib,speed);atomic_store(&hd_last_jobs,sample_width);}
            unsigned policy_duty=hd_policy.width==3?triple:hd_policy.width==2?duty:single;
            hd_pipe_sample(&hd_policy,now,hd_policy.width,policy_duty,speed,hd_target_kib,atomic_load(&hd_buffering));
            logmsg("PIPE window jobs=%u max_active=%u dual_pct=%u triple_pct=%u KiB/s=%u",sample_jobs,sample_width,duty,triple,speed);
            sample_tick=now;sample_bytes=sample_jobs=sample_width=dual_ms=triple_ms=single_ms=0;
        }
        unsigned width=hd_pipe_width(&hd_policy,now,atomic_load(&hd_buffering),hd_target_kib);
        parallel_width=width;atomic_store(&hd_effective_width,width);
        int victim;
        /* Let validated in-flight work finish on adaptive downshift;
           urgent misses can still preempt an unrelated lane. */
        unsigned cancel_width=width;
        if(mode==HD_AUTO&&hd_lane_count(lanes)>width)cancel_width=hd_lane_count(lanes);
        while((victim=hd_pick_cancel(lanes,cancel_width))>=0)hd_remove_lane(&lanes[victim],1);
        for(unsigned i=0;aw49net_ready(&recovery,now)&&i<HD_LANES&&hd_lane_count(lanes)<width&&!atomic_load(&hd_pipeline_failed);i++)if(!lanes[i].active){
            uint64_t pos=0;pthread_mutex_lock(&io_lock);int ready=hd_next_block(lanes,&pos);pthread_mutex_unlock(&io_lock);
            if(!ready)break;
            if(!hd_add_lane(&lanes[i],i,pos)){logmsg("PIPE setup failed");atomic_store(&hd_pipeline_failed,1);break;}
        }
        unsigned active=hd_lane_count(lanes);atomic_store(&hd_active_jobs,active);
        if(active>sample_width)sample_width=active;
        if(!active){sceKernelDelayThread(10000);continue;}
        int running=0;
        if(curl_multi_perform(play_multi,&running)!=CURLM_OK){atomic_store(&hd_pipeline_failed,1);break;}
        int left=0;CURLMsg *msg;int fault=0;
        while((msg=curl_multi_info_read(play_multi,&left))!=NULL){
            if(msg->msg!=CURLMSG_DONE)continue;
            for(unsigned i=0;i<HD_LANES;i++)if(lanes[i].active&&lanes[i].job.easy==msg->easy_handle){
                HdLane *l=&lanes[i];PbJob *j=&l->job;j->result=msg->data.result;
                long status=0,conn=0;curl_easy_getinfo(j->easy,CURLINFO_RESPONSE_CODE,&status);curl_easy_getinfo(j->easy,CURLINFO_NUM_CONNECTS,&conn);
                if(conn>0)new_connections+=(unsigned)conn;
                transferred+=j->received;int valid=hd_lane_valid(l,status);
                logmsg("PIPE done lane=%u block=%llu curl=%d HTTP=%ld bytes=%u valid=%d",i,(unsigned long long)l->pos,(int)j->result,status,(unsigned)j->received,valid);
                if(valid){int stored=hd_publish_block(l->pos,j->dest,j->received);if(stored){atomic_fetch_add(&hd_valid_kib,(unsigned)(j->received/1024u));sample_bytes+=(unsigned)j->received;sample_jobs++;parallel_blocks++;if(active==2)atomic_fetch_add(&hd_two_batches,1);if(active==3)atomic_fetch_add(&hd_triple_completions,1);}else discarded_ahead_bytes+=j->received;
                    aw49net_success(&recovery,l->pos);}
                else {unvalidated_bytes+=j->received;ahead_failed++;fault=1;
                    if(status==401||status==403||status==429||status==503){atomic_store(&parallel_denied,1);atomic_store(&hd_pipeline_failed,1);}
                    else if(!retryable(j->result,status)||(status==206&&(!j->range_ok||j->encoded||j->begin!=l->pos||j->end!=l->pos+l->count-1||j->total!=total))){atomic_store(&hd_pipeline_failed,1);}
                    else {
                        unsigned failed=aw49net_fail(&recovery,l->pos,SDL_GetTicks());
                        logmsg("PIPE recovery block=%llu failed_attempt=%u max=%u bytes=%u",(unsigned long long)l->pos,failed,AW49NET_ATTEMPTS,(unsigned)j->received);
                        if(failed>=AW49NET_ATTEMPTS)atomic_store(&hd_pipeline_failed,1);
                        else retries++;
                    }
                    hd_pipe_fault(&hd_policy,now);logmsg("HD transient policy width=%u cooldown_ms=%u",hd_policy.width,hd_policy.cooldown_ms);
                }
                hd_remove_lane(l,0);break;
            }
            if(atomic_load(&hd_pipeline_failed))break;
        }
        if(fault){
            /* Preserve healthy sibling transfers on transient failures. The failed
               lane was removed; the normal scheduler retries the entire block. */
            sample_bytes=sample_jobs=sample_width=dual_ms=triple_ms=single_ms=0;sample_tick=now;
            if(atomic_load(&hd_pipeline_failed))break;
        }
        /* Refill immediately following any completion rather than waiting for
         * the slower sibling. Only wait if every live lane is still busy. */
        atomic_store(&hd_active_jobs,hd_lane_count(lanes));
        if(hd_lane_count(lanes)==active){int ready=0;if(curl_multi_wait(play_multi,NULL,0,50,&ready)!=CURLM_OK){atomic_store(&hd_pipeline_failed,1);break;}if(!ready)parallel_idle();}
    }
    for(unsigned i=0;i<HD_LANES;i++)hd_remove_lane(&lanes[i],1);
    atomic_store(&hd_active_jobs,0);logmsg("PIPE worker exited failed=%d",atomic_load(&hd_pipeline_failed));return 0;
}
#endif
