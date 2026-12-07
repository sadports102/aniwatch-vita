/* Bounded parallel benchmark, independent of the playback downloader.
 * All stages transfer 12 identical 1 MiB ranges in batches of width 1..4.
 * Only valid complete 206 responses count. No retries or alternate access.
 * Caller supplies a public or explicitly authorised test endpoint. */
#ifndef PARALLEL_BENCH_H
#define PARALLEL_BENCH_H
#include <curl/curl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#define PB_BLOCK (1024u*1024u)
#define PB_JOBS 12u
#define PB_MAX 4u
typedef struct {
    CURL *easy;
    uint64_t begin,end,total;
    size_t received;
    int range_ok, encoded, done;
    CURLcode result;
    unsigned char first[8];
    unsigned char *dest; /* optional full-block staging for playback */
    char range[64];
} PbJob;
static size_t pb_body(char *p,size_t s,size_t n,void *u){
    PbJob *j=u; if(s && n>SIZE_MAX/s)return 0; size_t k=s*n;
    if(k>PB_BLOCK-j->received)return 0;
    if(j->received<sizeof j->first){size_t z=sizeof j->first-j->received;if(z>k)z=k;memcpy(j->first+j->received,p,z);}
    if(j->dest)memcpy(j->dest+j->received,p,k);
    j->received+=k;return k;
}
static size_t pb_header(char *p,size_t s,size_t n,void *u){
    PbJob *j=u; if(s && n>SIZE_MAX/s)return 0; size_t k=s*n;char line[256];
    if(k>=sizeof line)return k;
    memcpy(line,p,k);line[k]=0;
    if(!strncasecmp(line,"HTTP/",5)){j->range_ok=0;j->encoded=0;}
    if(!strncasecmp(line,"Content-Range:",14)){
        unsigned long long a,b,t;int used=0;
        j->range_ok=sscanf(line+14," bytes %llu-%llu/%llu%n",&a,&b,&t,&used)==3;
        if(j->range_ok){const char *tail=line+14+used;while(*tail==' '||*tail=='\t'||*tail=='\r'||*tail=='\n')tail++;j->range_ok=!*tail;j->begin=a;j->end=b;j->total=t;}
    }
    if(!strncasecmp(line,"Content-Encoding:",17)){
        char *v=line+17;while(*v==' '||*v=='\t')v++;j->encoded=strncasecmp(v,"identity",8)!=0 || (v[8]!='\r'&&v[8]!='\n'&&v[8]!=' '&&v[8]!='\t'&&v[8]!=0);
    }
    return k;
}
static int pb_setup(PbJob *j,const char *url,const char *ca,uint64_t offset){
    memset(j,0,sizeof *j);j->easy=curl_easy_init();if(!j->easy)return 0;
    snprintf(j->range,sizeof j->range,"%llu-%llu",(unsigned long long)offset,(unsigned long long)(offset+PB_BLOCK-1));
#define PB_SET(opt,val) do {if(curl_easy_setopt(j->easy,opt,val)!=CURLE_OK)goto fail;}while(0)
    PB_SET(CURLOPT_URL,url);PB_SET(CURLOPT_RANGE,j->range);
    PB_SET(CURLOPT_PROTOCOLS_STR,"https");PB_SET(CURLOPT_FOLLOWLOCATION,0L);
    PB_SET(CURLOPT_PROXY,"");PB_SET(CURLOPT_HTTP_VERSION,(long)CURL_HTTP_VERSION_1_1);
    PB_SET(CURLOPT_SSL_VERIFYPEER,1L);PB_SET(CURLOPT_SSL_VERIFYHOST,2L);PB_SET(CURLOPT_CAINFO,ca);
    PB_SET(CURLOPT_CONNECTTIMEOUT,8L);PB_SET(CURLOPT_TIMEOUT,45L);PB_SET(CURLOPT_NOSIGNAL,1L);
    PB_SET(CURLOPT_BUFFERSIZE,262144L);PB_SET(CURLOPT_ACCEPT_ENCODING,"identity");PB_SET(CURLOPT_HTTP_CONTENT_DECODING,0L);
    PB_SET(CURLOPT_WRITEFUNCTION,pb_body);PB_SET(CURLOPT_WRITEDATA,j);
    PB_SET(CURLOPT_HEADERFUNCTION,pb_header);PB_SET(CURLOPT_HEADERDATA,j);
#undef PB_SET
    return 1;
fail:curl_easy_cleanup(j->easy);j->easy=NULL;return 0;
}
static int pb_valid(const PbJob *j,uint64_t offset,uint64_t size,long status){
    return j->done && j->result==CURLE_OK && status==206 && j->range_ok && !j->encoded && j->received==PB_BLOCK && j->begin==offset && j->end==offset+PB_BLOCK-1 && j->total>j->end && (!size||j->total==size);
}
/* Probe once before benchmark. No redirects; no retries on denials. */
static int pb_probe(const char *url,const char *ca,uint64_t *size){
    PbJob j;if(!pb_setup(&j,url,ca,0))return 0;
    j.result=curl_easy_perform(j.easy);j.done=1;long status=0;curl_easy_getinfo(j.easy,CURLINFO_RESPONSE_CODE,&status);
    int ok=pb_valid(&j,0,0,status)&&j.total>=(PB_JOBS+1u)*(uint64_t)PB_BLOCK&&!memcmp(j.first+4,"ftyp",4);
    logmsg("PAR probe curl=%d HTTP=%ld bytes=%u result=%s",(int)j.result,status,(unsigned)j.received,ok?"PASS":"FAIL");
    if(ok)*size=j.total;
    curl_easy_cleanup(j.easy);return ok;
}
/* Multi handle persists across batches so connection reuse is available.
 * Stop immediately if a response is rejected; never escalate after a failure. */
static int pb_stage(const char *url,const char *ca,uint64_t size,unsigned width,double *speed){
    if(width<1||width>PB_MAX)return 0;
    CURLM *m=curl_multi_init();if(!m)return 0;
    if(curl_multi_setopt(m,CURLMOPT_MAX_TOTAL_CONNECTIONS,(long)width)!=CURLM_OK || curl_multi_setopt(m,CURLMOPT_MAX_HOST_CONNECTIONS,(long)width)!=CURLM_OK){curl_multi_cleanup(m);return 0;}
    uint32_t start=parallel_now_ms();unsigned validated=0;int ok=1;
    for(unsigned base=0;base<PB_JOBS && ok;base+=width){
        PbJob jobs[PB_MAX]={0};int added[PB_MAX]={0};unsigned count=PB_JOBS-base;if(count>width)count=width;
        for(unsigned i=0;i<count;i++){
            if(!pb_setup(&jobs[i],url,ca,(uint64_t)(1+base+i)*PB_BLOCK)||curl_multi_add_handle(m,jobs[i].easy)!=CURLM_OK){ok=0;break;}
            added[i]=1;
        }
        int running=0;
        if(ok && curl_multi_perform(m,&running)!=CURLM_OK)ok=0;
        while(ok){
            int remaining=0;CURLMsg *msg;
            while((msg=curl_multi_info_read(m,&remaining))!=NULL){
                if(msg->msg!=CURLMSG_DONE)continue;
                for(unsigned i=0;i<count;i++)if(jobs[i].easy==msg->easy_handle){
                    PbJob *j=&jobs[i];j->done=1;j->result=msg->data.result;long status=0;double secs=0;curl_easy_getinfo(j->easy,CURLINFO_RESPONSE_CODE,&status);curl_easy_getinfo(j->easy,CURLINFO_TOTAL_TIME,&secs);
                    int valid=pb_valid(j,(uint64_t)(1+base+i)*PB_BLOCK,size,status);
                    logmsg("PAR job width=%u block=%u curl=%d HTTP=%ld bytes=%u ms=%.0f valid=%d",width,1+base+i,(int)j->result,status,(unsigned)j->received,secs*1000,valid);
                    if(valid)validated++;else ok=0;break;
                }
            }
            if(!ok||!running)break;
            int ready=0;if(curl_multi_wait(m,NULL,0,100,&ready)!=CURLM_OK){ok=0;break;}
            if(!ready)parallel_idle();
            if(curl_multi_perform(m,&running)!=CURLM_OK){ok=0;break;}
        }
        for(unsigned i=0;i<count;i++){if(!jobs[i].done)ok=0;if(added[i])curl_multi_remove_handle(m,jobs[i].easy);if(jobs[i].easy)curl_easy_cleanup(jobs[i].easy);}
    }
    uint32_t elapsed=parallel_now_ms()-start;curl_multi_cleanup(m);
    *speed=elapsed?((double)validated*1024.0*1000.0/elapsed):0;
    ok=ok&&validated==PB_JOBS&&elapsed>0;
    logmsg("PAR stage width=%u valid_blocks=%u/%u wall_ms=%u combined_KiB/s=%.1f result=%s",width,validated,PB_JOBS,elapsed,*speed,ok?"PASS":"FAIL");
    return ok;
}
#endif
