/* Playback-only batches. One multi owner; up to four complete 1 MiB ranges.
 * The caller owns the staging buffers and publishes only validated responses.
 * Never retries a rejected range or follows redirects. */
#ifndef PARALLEL_PLAY_H
#define PARALLEL_PLAY_H
#include "parallel_bench.h"
typedef struct { unsigned completed,failed,cancelled,attempted; uint64_t received,valid_bytes; uint32_t elapsed; int denied; unsigned connections; } PpResult;
typedef void (*PpPublish)(uint64_t,const unsigned char *,size_t,void *);
/* Return 0 to keep waiting, 1 to end batch after completed jobs, 2 for stop.
 * Callback runs outside curl callbacks. */
typedef int (*PpStop)(const uint64_t *,const int *,const size_t *,unsigned,void *);
static PpResult pp_batch(CURLM *m,const char *url,const char *ca,uint64_t total,
    const uint64_t *positions,unsigned count,unsigned char *stage,PpPublish publish,PpStop stop,void *ctx){
    PpResult r={0}; PbJob jobs[PB_MAX]={0};int added[PB_MAX]={0},done[PB_MAX]={0};
    uint32_t start=parallel_now_ms();int running=0,halt=0;
    if(!m||!stage||!count||count>PB_MAX){r.failed=1;return r;}
    for(unsigned i=0;i<count;i++){
        if(positions[i]>=total||total-positions[i]<PB_BLOCK||!pb_setup(&jobs[i],url,ca,positions[i])){r.failed++;halt=1;break;}
        jobs[i].dest=stage+i*PB_BLOCK;
        if(curl_easy_setopt(jobs[i].easy,CURLOPT_TIMEOUT,15L)!=CURLE_OK){r.failed++;halt=1;break;}
        if(curl_multi_add_handle(m,jobs[i].easy)!=CURLM_OK){r.failed++;halt=1;break;}
        added[i]=1;r.attempted++;
    }
    if(!halt&&curl_multi_perform(m,&running)!=CURLM_OK){r.failed++;halt=1;}
    while(!halt){
#ifdef ANIWATCH_NATIVE_EXPERIMENT
        atomic_store(&hd_active_jobs,(unsigned)running);
#endif
        int remaining=0;CURLMsg *msg;
        while((msg=curl_multi_info_read(m,&remaining))!=NULL){
            if(msg->msg!=CURLMSG_DONE)continue;
            for(unsigned i=0;i<count;i++)if(jobs[i].easy==msg->easy_handle){
                PbJob *j=&jobs[i];done[i]=j->done=1;j->result=msg->data.result;long status=0,conn=0;
                curl_easy_getinfo(j->easy,CURLINFO_RESPONSE_CODE,&status);
                curl_easy_getinfo(j->easy,CURLINFO_NUM_CONNECTS,&conn);
                if(conn>0)r.connections+=(unsigned)conn;
                int valid=pb_valid(j,positions[i],total,status);
                logmsg("PLAYPAR block=%llu curl=%d HTTP=%ld bytes=%u valid=%d",(unsigned long long)positions[i],(int)j->result,status,(unsigned)j->received,valid);
                if(valid){r.completed++;r.valid_bytes+=j->received;publish(positions[i],j->dest,j->received,ctx);}
                else {r.failed++;if(status==401||status==403||status==429||status==503)r.denied=1;halt=1;}
                break;
            }
        }
        if(halt||!running)break;
        size_t received[PB_MAX]={0};
        for(unsigned i=0;i<count;i++)received[i]=jobs[i].received;
        if(stop&&stop(positions,done,received,count,ctx))break;
        int ready=0;if(curl_multi_wait(m,NULL,0,100,&ready)!=CURLM_OK){r.failed++;break;}
        if(!ready)parallel_idle();
        if(curl_multi_perform(m,&running)!=CURLM_OK){r.failed++;break;}
    }
    for(unsigned i=0;i<count;i++){
        r.received+=jobs[i].received;
        if(added[i]){if(!done[i])r.cancelled++;curl_multi_remove_handle(m,jobs[i].easy);}
        if(jobs[i].easy)curl_easy_cleanup(jobs[i].easy);
    }
    r.elapsed=parallel_now_ms()-start;return r;
}
/* Preserve the calibrated maximum; reduce active concurrency when at
 * least 3 MiB is contiguous ahead of the decoder read cursor. */
static inline unsigned pp_buffer_width(unsigned calibrated,uint64_t buffered){
    return buffered>=3u*PB_BLOCK&&calibrated>2?2:calibrated;
}
/* Compare complete uncancelled batches only. Stop escalation if gain <10%. */
static unsigned pp_next_width(unsigned width,unsigned count,PpResult r,double speed,double *prior,int *locked){
    if(r.failed||r.denied){*locked=1;return 1;}
    if(*locked||r.cancelled||r.completed!=count||count!=width||!r.elapsed)return width;
    if(*prior>0&&speed<*prior*1.10){*locked=1;return width>1?width-1:1;}
    *prior=speed;
    if(width>=PB_MAX){*locked=1;return PB_MAX;}
    return width+1;
}
#endif
