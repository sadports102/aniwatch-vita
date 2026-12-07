/* One bounded HTTPS byte-range, streamed through one 1 MiB scratch block.
 * Only complete blocks from an exact, identity-encoded 206 with a matching
 * Content-Length (or valid chunked framing) are delivered. No redirects or retries in this helper.
 * An interrupted response retains previously delivered full blocks. */
#ifndef SEQUENTIAL_RANGE_H
#define SEQUENTIAL_RANGE_H
#include <curl/curl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#define SQ_BLOCK (1024u*1024u)
typedef int (*SqPublish)(uint64_t,const unsigned char*,size_t,void*);
typedef int (*SqStop)(uint64_t,uint64_t,void*);
typedef struct { uint64_t pos,total; size_t count,received,delivered,used;
    unsigned char *scratch; SqPublish publish; SqStop stop; void *ctx;
    long status; int ranges,lengths,encoded,ready,cancelled,chunked,reject; } SqJob;
typedef struct { size_t received,delivered; long status,connections; CURLcode code;
    double seconds,first; int ok,cancelled,denied,reject; } SqResult;
static size_t sq_header(char *p,size_t s,size_t n,void *u){
    SqJob *j=u; if(s&&n>SIZE_MAX/s)return 0; size_t k=s*n; char l[256];
    /* Long unrelated headers (e.g. Set-Cookie) are not media metadata. */
    if(k>=sizeof l){
        if(!strncasecmp(p,"HTTP/",5)||!strncasecmp(p,"Content-Range:",14)||
           !strncasecmp(p,"Content-Length:",15)||!strncasecmp(p,"Content-Encoding:",17)||
           !strncasecmp(p,"Transfer-Encoding:",18)){j->reject=1;return 0;}
        return k;
    }
    memcpy(l,p,k);l[k]=0;
    if(!strncasecmp(l,"HTTP/",5)){
        if(j->received)return 0;
        j->status=0;j->ranges=j->lengths=j->encoded=j->ready=j->chunked=j->reject=0;
        (void)sscanf(l,"HTTP/%*s %ld",&j->status);
    }else if(!strncasecmp(l,"Content-Range:",14)){
        unsigned long long a,b,t; char extra;
        if(j->ranges || sscanf(l+14," bytes %llu-%llu/%llu %c",&a,&b,&t,&extra)!=3 ||
            a!=j->pos||b!=j->pos+j->count-1||t!=j->total){j->reject=2;return 0;}
        j->ranges=1;
    }else if(!strncasecmp(l,"Content-Length:",15)){
        unsigned long long len;char extra;
        if(j->lengths||sscanf(l+15," %llu %c",&len,&extra)!=1){j->reject=3;return 0;}
        j->lengths=(len==j->count)?1:-1;
    }else if(!strncasecmp(l,"Content-Encoding:",17)){
        char enc[32],extra;
        if(sscanf(l+17," %31s %c",enc,&extra)!=1||strcasecmp(enc,"identity"))j->encoded=1;
    }else if(!strncasecmp(l,"Transfer-Encoding:",18)){
        char enc[32],extra;
        if(j->chunked||sscanf(l+18," %31s %c",enc,&extra)!=1||strcasecmp(enc,"chunked"))j->encoded=1;
        else j->chunked=1;
    }
    else if(!strcmp(l,"\r\n")||!strcmp(l,"\n")){
        j->ready=j->status==206&&j->ranges==1&&((j->lengths==1&&!j->chunked)||(j->lengths==0&&j->chunked))&&!j->encoded;
        if(!j->ready)j->reject=4;
    }
    return k;
}
static size_t sq_body(char *p,size_t s,size_t n,void *u){
    SqJob *j=u;if(s&&n>SIZE_MAX/s)return 0;size_t k=s*n;
    if(!j->ready||k>j->count-j->received){if(!j->reject)j->reject=5;return 0;}
    size_t off=0;
    while(off<k){
        size_t target=j->count-j->delivered;if(target>SQ_BLOCK)target=SQ_BLOCK;
        size_t take=target-j->used;if(take>k-off)take=k-off;
        memcpy(j->scratch+j->used,p+off,take);j->used+=take;j->received+=take;off+=take;
        if(j->used==target){
            if(!j->publish(j->pos+j->delivered,j->scratch,target,j->ctx)){j->cancelled=1;return 0;}
            j->delivered+=target;j->used=0;
        }
    }
    return k;
}
static int sq_progress(void *u,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d){
    (void)a;(void)b;(void)c;(void)d;SqJob *j=u;
    if(j->stop&&j->stop(j->pos,j->pos+j->count,j->ctx)){j->cancelled=1;return 1;}return 0;
}
/* easy handle already configured for verified HTTPS; reused by the owner. */
static SqResult sq_fetch(CURL *easy,uint64_t pos,size_t count,uint64_t total,unsigned char *scratch,
        SqPublish publish,SqStop stop,void *ctx,long timeout){
    SqResult r={.code=CURLE_FAILED_INIT};
    if(!easy||!scratch||!publish||!count||pos>=total||count>total-pos)return r;
    SqJob j={.pos=pos,.total=total,.count=count,.scratch=scratch,.publish=publish,.stop=stop,.ctx=ctx};
    char range[80];snprintf(range,sizeof range,"%llu-%llu",(unsigned long long)pos,(unsigned long long)(pos+count-1));
#define SQ_SET(o,v) do{r.code=curl_easy_setopt(easy,o,v);if(r.code!=CURLE_OK)return r;}while(0)
    SQ_SET(CURLOPT_RANGE,range);SQ_SET(CURLOPT_FOLLOWLOCATION,0L);SQ_SET(CURLOPT_TIMEOUT,timeout);
    SQ_SET(CURLOPT_HEADERFUNCTION,sq_header);SQ_SET(CURLOPT_HEADERDATA,&j);
    SQ_SET(CURLOPT_WRITEFUNCTION,sq_body);SQ_SET(CURLOPT_WRITEDATA,&j);
    SQ_SET(CURLOPT_NOPROGRESS,0L);SQ_SET(CURLOPT_XFERINFOFUNCTION,sq_progress);SQ_SET(CURLOPT_XFERINFODATA,&j);
#undef SQ_SET
    r.code=curl_easy_perform(easy);
    curl_easy_getinfo(easy,CURLINFO_RESPONSE_CODE,&r.status);
    curl_easy_getinfo(easy,CURLINFO_NUM_CONNECTS,&r.connections);
    curl_easy_getinfo(easy,CURLINFO_TOTAL_TIME,&r.seconds);
    curl_easy_getinfo(easy,CURLINFO_STARTTRANSFER_TIME,&r.first);
    r.received=j.received;r.delivered=j.delivered;r.cancelled=j.cancelled;r.reject=j.reject;
    r.denied=r.status==401||r.status==403||r.status==429||r.status==503;
    r.ok=r.code==CURLE_OK&&r.status==206&&j.ready&&j.delivered==count&&j.received==count;
    return r;
}
#endif
