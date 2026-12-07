#ifndef CONTINUOUS_BENCH_H
#define CONTINUOUS_BENCH_H
#include <curl/curl.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct {
    uint64_t bytes;
    unsigned char prefix[8];
    size_t prefix_n;
    long status;
    int bad_prefix, bad_encoding, open_range, range_valid;
    uint64_t range_total;
    char retry_after[96];
    void (*progress)(void *,uint64_t);
    void *progress_ctx;
} ContinuousSink;
typedef struct {
    ContinuousSink sink;
    CURLcode code;
    long status, version, connections;
    double elapsed, first_byte, connect, tls;
    int ok, window_complete;
} ContinuousResult;

static size_t cb_header(char *p,size_t s,size_t n,void *u){
    ContinuousSink *b=u;size_t k=s*n;
    char line[256];
    if(k>=5 && !strncasecmp(p,"HTTP/",5)){
        b->status=0;b->range_valid=0;b->range_total=0;b->bytes=0;b->prefix_n=0;b->bad_prefix=0;b->bad_encoding=0;b->retry_after[0]=0;
        size_t len=k<sizeof line-1?k:sizeof line-1;
        memcpy(line,p,len);line[len]=0;
        char *space=strchr(line,' ');if(space)sscanf(space,"%ld",&b->status);
    } else if(k<sizeof line){
        memcpy(line,p,k);line[k]=0;
        if(!strncasecmp(line,"Content-Range:",14)){
            uint64_t first,last,total;char extra;
            b->range_valid=sscanf(line+14," bytes %" SCNu64 "-%" SCNu64 "/%" SCNu64 " %c",&first,&last,&total,&extra)==3 && first==0 && total>0 && last==total-1;
            b->range_total=b->range_valid?total:0;
        }
        if(!strncasecmp(line,"Retry-After:",12)){
            char *v=line+12;while(*v==' '||*v=='\t')v++;
            v[strcspn(v,"\r\n")]=0;
            size_t len=strlen(v);if(len>=sizeof b->retry_after)len=sizeof b->retry_after-1;
            memcpy(b->retry_after,v,len);b->retry_after[len]=0;
        }
        if(!strncasecmp(line,"Content-Encoding:",17)){
            char *v=line+17;while(*v==' '||*v=='\t')v++;
            v[strcspn(v,"\r\n")]=0;
            if(*v&&strcasecmp(v,"identity"))b->bad_encoding=1;
        }
    }
    return k;
}
static size_t cb_body(char *p,size_t s,size_t n,void *u){
    ContinuousSink *b=u;size_t k=s*n;
    if(b->status>=300&&b->status<400)return k; /* redirect body is not media */
    if(b->bad_encoding || (b->open_range ? (b->status!=206||!b->range_valid) : b->status!=200))return 0;
    if(b->open_range && (b->bytes>b->range_total || k>b->range_total-b->bytes))return 0;
    size_t take=sizeof b->prefix-b->prefix_n;if(take>k)take=k;
    memcpy(b->prefix+b->prefix_n,p,take);b->prefix_n+=take;
    if(b->prefix_n==sizeof b->prefix && memcmp(b->prefix+4,"ftyp",4)){
        b->bad_prefix=1;return 0;
    }
    b->bytes+=k;return k;
}
static int cb_progress(void *u,curl_off_t dt,curl_off_t dn,curl_off_t ut,curl_off_t un){
    (void)dt;(void)dn;(void)ut;(void)un;
    ContinuousSink *b=u;if(b->progress)b->progress(b->progress_ctx,b->bytes);return 0;
}
/* c must be freshly configured by request_for(), with verified HTTPS, no Range,
   identity encoding. No retry, no media storage, no overlapping requests. */
static ContinuousResult cb_run(CURL *c,long window_ms,int open_range,void (*progress)(void *,uint64_t),void *ctx){
    ContinuousResult r={0};r.sink.open_range=open_range;r.sink.progress=progress;r.sink.progress_ctx=ctx;
    if(!c||window_ms<=0){r.code=CURLE_FAILED_INIT;return r;}
    curl_easy_setopt(c,CURLOPT_HTTPGET,1L);
    curl_easy_setopt(c,CURLOPT_RANGE,open_range?"0-":NULL);
    curl_easy_setopt(c,CURLOPT_TIMEOUT_MS,window_ms);
    curl_easy_setopt(c,CURLOPT_FAILONERROR,1L);
    curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,cb_header);
    curl_easy_setopt(c,CURLOPT_HEADERDATA,&r.sink);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,cb_body);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&r.sink);
    curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,cb_progress);
    curl_easy_setopt(c,CURLOPT_XFERINFODATA,&r.sink);
    r.code=curl_easy_perform(c);
    curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.status);
    curl_easy_getinfo(c,CURLINFO_HTTP_VERSION,&r.version);
    curl_easy_getinfo(c,CURLINFO_NUM_CONNECTS,&r.connections);
    curl_easy_getinfo(c,CURLINFO_TOTAL_TIME,&r.elapsed);
    curl_easy_getinfo(c,CURLINFO_STARTTRANSFER_TIME,&r.first_byte);
    curl_easy_getinfo(c,CURLINFO_CONNECT_TIME,&r.connect);
    curl_easy_getinfo(c,CURLINFO_APPCONNECT_TIME,&r.tls);
    /* A timeout at our measurement deadline is expected; an early timeout is not. */
    r.window_complete=r.code==CURLE_OPERATION_TIMEDOUT && r.elapsed*1000.0>=window_ms-100.0;
    r.ok=(open_range?(r.status==206 && r.sink.range_valid && (r.window_complete || r.sink.bytes==r.sink.range_total)):r.status==200) && r.sink.prefix_n==8 && !r.sink.bad_prefix && !r.sink.bad_encoding &&
         r.sink.bytes>=8 && (r.code==CURLE_OK||r.window_complete);
    /* Remove stack pointers before returning; no request is repeated. */
    curl_easy_reset(c);
    r.sink.progress=NULL;r.sink.progress_ctx=NULL;
    return r;
}
#endif
