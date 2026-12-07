#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/ctrl.h>
#include <psp2/avplayer.h>
#include <psp2/audioout.h>
#include <psp2/sysmodule.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <SDL2/SDL.h>
#include <curl/curl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <limits.h>
#include <zlib.h>
#include <stdarg.h>
#include <malloc.h>
#include <errno.h>
#include "native_online.h"
#include "analog_scrub.h"
#include "online_marks.h"
#include "resume_seek.h"
static atomic_int online_volume;
#include "test_overlay.h"
#include "sequential_range.h"
#include "mp4_info.h"
#include "continuous_bench.h"
#include "bench_options.h"
#define BENCH_OPTIONS_FILE "ux0:data/aniwatch/system/direct_mp4_bench_options.txt"
#define CA_SRC "app0:stream_ca.pem"
#define CA_PATH "ux0:data/aniwatch/system/direct_mp4_ca.pem"
#define CA_BYTES 21598u
static char curl_error[CURL_ERROR_SIZE];

#define CACHE (1024u*1024u)
#define REQUEST_TIMEOUT_S 45L
#define STARTUP_TIMEOUT_MS 120000u
#define STALL_TIMEOUT_MS 90000u
#define CONTROL_TIMEOUT_MS 95000u
#define SEEK_TIMEOUT_MS 60000u
#define MAX_RANGE_ATTEMPTS 2
#define LOG "ux0:data/aniwatch/logs/catalogue_test.log"
#define LOCAL_NATIVE_FILE "ux0:data/aniwatch/system/direct_mp4_local_native.txt"
#define LOCAL_CALLBACK_FILE "ux0:data/aniwatch/system/direct_mp4_local_callback.txt"
#define LOCAL_MP4_DEFAULT "ux0:data/aniwatch/direct_mp4_local.mp4"
static char local_path[1024]=LOCAL_MP4_DEFAULT;
#define TRACE_FILE "ux0:data/aniwatch/system/direct_mp4_trace.txt"
#define URL_FILE "ux0:data/aniwatch/system/direct_mp4_url.txt"
#define DUAL_PLAY_FILE "ux0:data/aniwatch/system/direct_mp4_dual_play.txt"
#define ADAPTIVE_FILE "ux0:data/aniwatch/system/direct_mp4_adaptive.txt"
#define PARALLEL_PLAY_FILE "ux0:data/aniwatch/system/direct_mp4_parallel_play.txt"
#define PARALLEL_URL "https://uploads.video-commander.com/sample/BigBuckBunny.mp4"
#define LEGACY_FILE "ux0:data/aniwatch/system/direct_mp4_legacy.txt"
#define LONG_BENCH_FILE "ux0:data/aniwatch/system/direct_mp4_longbench.txt"
#define SYNC_FILE "ux0:data/aniwatch/system/direct_mp4_sync.txt"
#define NATIVE_BENCH_FILE "ux0:data/aniwatch/system/direct_mp4_native_bench.txt"
#define OPEN_RANGE_BENCH_FILE "ux0:data/aniwatch/system/direct_mp4_open_range_bench.txt"
#define CONTINUOUS_BENCH_FILE "ux0:data/aniwatch/system/direct_mp4_continuous_bench.txt"
#define BENCH_FILE "ux0:data/aniwatch/system/direct_mp4_benchmark.txt"
#define DEFAULT_URL "https://docs.evostream.com/sample_content/assets/sintel1m720p.mp4"
static pthread_mutex_t io_lock=PTHREAD_MUTEX_INITIALIZER, log_lock=PTHREAD_MUTEX_INITIALIZER;
/* Network ownership and cache access are separate. A background transfer
   never holds io_lock. Demand reads acquire net_lock before io_lock. */
static pthread_mutex_t net_lock=PTHREAD_MUTEX_INITIALIZER, reader_lock=PTHREAD_MUTEX_INITIALIZER;
static atomic_int prefetch_stop, seek_quiesce;
static atomic_uint demand_block;
static SceUID prefetch_tid=-1;
static int seq_enabled;
static unsigned seq_requests,seq_blocks,seq_cancelled,seq_failed;
static int speculative; /* exclusively under net_lock */
static uint64_t speculative_base;
static unsigned ahead_fetches,ahead_hits,ahead_cancelled,ahead_failed;
static char url[4096];
static CURL *http;
static long requested_http_version=CURL_HTTP_VERSION_NONE;
/* Keep the first block, eleven rolling media blocks and up to three tail blocks.
   Foreground reads remain synchronous; optional read-ahead uses separate staging. */
static int parallel_play,parallel_locked,dual_play,adaptive_play;
static unsigned parallel_width,parallel_batches,parallel_blocks;
static double parallel_prior;
static atomic_int parallel_denied;
static CURLM *play_multi;

#define MEDIA_SLOTS 11
#define AHEAD_BLOCKS 6u
#define HISTORY_BLOCKS 4u
#define TAIL_SLOTS 3
#define CACHE_SLOTS (1+MEDIA_SLOTS+TAIL_SLOTS)
typedef struct { uint8_t data[CACHE]; uint64_t base, age; size_t n; int prefetched; } CacheSlot;
static CacheSlot *blocks;
static SceUID cache_mem=-1;
static uint64_t cache_clock, tail_base=UINT64_MAX;
static uint64_t cursor_end;
static unsigned seek_read_budget; /* io_lock */
static unsigned sequential_reads;
static uint8_t *ahead_stage;
static uint64_t ahead_retry_after; /* failed/cancelled position, reset on demand progress */
static unsigned cache_hits, cache_misses, tail_hits, tail_fetches;
static void reset_cache(void) {
    for(int i=0;i<CACHE_SLOTS;i++){blocks[i].n=0;blocks[i].prefetched=0;}
    cursor_end=0;sequential_reads=0;ahead_retry_after=UINT64_MAX;seek_read_budget=0;
    cache_clock=0;tail_base=UINT64_MAX;tail_hits=tail_fetches=0;
}
static int is_tail(uint64_t start) {
    return tail_base!=UINT64_MAX && start>=tail_base &&
           (start-tail_base)/CACHE<TAIL_SLOTS;
}
static CacheSlot *find_block(uint64_t pos) {
    uint64_t start=pos-pos%CACHE;
    for(int i=0;i<CACHE_SLOTS;i++){
        CacheSlot *b=&blocks[i];
        if(b->n && b->base==start && pos-start<b->n){
            b->age=++cache_clock;cache_hits++;
            if(is_tail(start))tail_hits++;
            if(b->prefetched){ahead_hits++;b->prefetched=0;}
            return b;
        }
    }
    cache_misses++;return NULL;
}
static CacheSlot *choose_block(uint64_t start) {
    if(!start)return &blocks[0];
    if(is_tail(start))return &blocks[1+MEDIA_SLOTS+(start-tail_base)/CACHE];
    CacheSlot *oldest=&blocks[1];
    for(int i=1;i<=MEDIA_SLOTS;i++){
        if(!blocks[i].n)return &blocks[i];
        if(blocks[i].age<oldest->age)oldest=&blocks[i];
    }
    return oldest;
}
/* These helpers are called only under io_lock. Speculation may use an
   empty slot or an old slot outside the history/current/forward
   window. It must not evict the pinned header or tail. */
static CacheSlot *peek_block(uint64_t start){
    for(int i=0;i<CACHE_SLOTS;i++)if(blocks[i].n&&blocks[i].base==start)return &blocks[i];
    return NULL;
}
static CacheSlot *ahead_victim(uint64_t current){
    CacheSlot *old=NULL;
    uint64_t low=current>=HISTORY_BLOCKS*CACHE?current-HISTORY_BLOCKS*CACHE:0;
    uint64_t high=current+AHEAD_BLOCKS*CACHE;
    for(int i=1;i<=MEDIA_SLOTS;i++){
        CacheSlot *b=&blocks[i];
        if(!b->n)return b;
        if(b->base<low||b->base>high){if(!old||b->age<old->age)old=b;}
    }
    return old;
}
static void note_read(uint64_t begin,uint64_t end){
    if(end<=begin||is_tail(begin))return;
    if(sequential_reads && end>cursor_end && begin>=cursor_end-(cursor_end<65536u?cursor_end:65536u) && begin<=cursor_end+131072u){if(sequential_reads<100)sequential_reads++;}
    else sequential_reads=1;
    if(end/CACHE!=cursor_end/CACHE)ahead_retry_after=UINT64_MAX;
    cursor_end=end;
}
static int ahead_candidate(uint64_t size,uint64_t *target){
    if(sequential_reads<3||!cursor_end||cursor_end>=size)return 0;
    uint64_t current=(cursor_end-1)-(cursor_end-1)%CACHE;
    if(is_tail(current)||!ahead_victim(current))return 0;
    for(unsigned i=1;i<=AHEAD_BLOCKS;i++){
        uint64_t next=current+(uint64_t)i*CACHE;
        if(next>=size||is_tail(next))return 0;
        if(!peek_block(next)){
            if(next==ahead_retry_after)return 0;
            *target=next;return 1;
        }
    }
    return 0;
}
/* SDL owns the decoded video texture. */
static SDL_Texture *held_texture;
static int held_w, held_h;
static unsigned previous_buttons;
static uint64_t total;
static unsigned requests, reads, size_calls;
static atomic_int decoded_video, decoded_audio;
static atomic_uint event3_count, event5_count, event1_count;
static atomic_uint audio_errors;
static atomic_uint last_get_kib;
/* Serialize a user seek against audio frame use. Normal streaming stays unchanged. */
static pthread_mutex_t audio_seek_lock=PTHREAD_MUTEX_INITIALIZER;
/* A control request closes the gate BEFORE trying the mutex. This prevents
   the high priority audio worker from immediately reacquiring the mutex. */
static atomic_int control_gate;
/* Continue consuming audio at normal cadence during a seek, but output silence
   until a target video frame is received. No new decoder worker. */
static atomic_int seek_muted;
static atomic_uint seek_audio_trace;
static uint8_t silent_pcm[65472u*4u] __attribute__((aligned(64)));
/* Audio worker owns the port; main may drain it only under audio_seek_lock. */
static int control_audio_port=-1;
static int context_tag;
/* Mode 0: HTTPS, 1: native file, 2: file via replacement callbacks. */
static int local_mode, full_trace;
static SceUID local_fd=-1;
static atomic_uint trace_calls, short_reads, alloc_failures;
static const char *mode_name(void){return local_mode==1?"LOCAL_NATIVE":local_mode==2?"LOCAL_CALLBACK":"HTTPS";}
static uint64_t transferred,unvalidated_bytes,discarded_ahead_bytes;
static unsigned retries, new_connections;
static double network_seconds;
static SceAvPlayerHandle player;
static atomic_int running, paused, audio_frames;
static void logmsg(const char *fmt, ...) {
    pthread_mutex_lock(&log_lock);
    FILE *f=fopen(LOG,"a");
    if(f){va_list ap;va_start(ap,fmt);vfprintf(f,fmt,ap);va_end(ap);fputc('\n',f);fclose(f);}
    pthread_mutex_unlock(&log_lock);
}
static int prepare_ca(void) {
    FILE *in=fopen(CA_SRC,"rb");
    if(!in){logmsg("CA: cannot open packaged bundle, errno=%d",errno);return -1;}
    FILE *out=fopen(CA_PATH,"wb");
    if(!out){logmsg("CA: cannot create test CA file, errno=%d",errno);fclose(in);return -1;}
    char buf[1024]; size_t n,total_bytes=0; int ok=1;
    while((n=fread(buf,1,sizeof buf,in))>0){
        if(fwrite(buf,1,n,out)!=n){ok=0;break;}
        total_bytes+=n;
    }
    if(ferror(in))ok=0;
    fclose(in);if(fclose(out)!=0)ok=0;
    if(!ok || total_bytes!=CA_BYTES){logmsg("CA: copy failed, bytes=%u expected=%u",(unsigned)total_bytes,CA_BYTES);remove(CA_PATH);return -1;}
    FILE *check=fopen(CA_PATH,"rb");
    if(!check){logmsg("CA: cannot reopen copied bundle, errno=%d",errno);return -1;}
    fclose(check);
    logmsg("CA: copied and reopened %u bytes (16 roots)",(unsigned)total_bytes);
    return 0;
}
static const char *http_name(long v){
    switch(v){case CURL_HTTP_VERSION_1_0:return "HTTP/1.0";case CURL_HTTP_VERSION_1_1:return "HTTP/1.1";case CURL_HTTP_VERSION_2_0:return "HTTP/2";default:return "other/unknown";}
}
static int ahead_progress(void *p,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d){
    (void)p;(void)c;(void)d;
    if(atomic_load(&prefetch_stop)||atomic_load(&seek_quiesce))return 1;
    unsigned demand=atomic_load(&demand_block);
    /* Pause alone need not throw away a valid block. On an unrelated
       urgent miss yield early, but finish a transfer that is >=75% complete. */
    if(demand && (uint64_t)(demand-1)!=speculative_base/CACHE)
        return a<=0 || b<a-a/4;
    return 0;
}
static CURL *request_for(const char *target) {
    if(!http)http=curl_easy_init();
    CURL *c=http; if(!c)return NULL;
    curl_easy_reset(c);
    curl_easy_setopt(c,CURLOPT_URL,target);
    curl_easy_setopt(c,CURLOPT_HTTP_VERSION,requested_http_version);
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,5L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,speculative?15L:REQUEST_TIMEOUT_S);
    if(speculative){curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,ahead_progress);}
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    /* Reuse the easy handle and its connection cache. Larger receive buffer
       is a libcurl hint, not a promise of increased network throughput. */
    curl_easy_setopt(c,CURLOPT_BUFFERSIZE,262144L);
    curl_easy_setopt(c,CURLOPT_TCP_NODELAY,1L);
    curl_easy_setopt(c,CURLOPT_TCP_KEEPALIVE,1L);
    curl_easy_setopt(c,CURLOPT_LOW_SPEED_LIMIT,1024L);
    curl_easy_setopt(c,CURLOPT_LOW_SPEED_TIME,15L);
    curl_easy_setopt(c,CURLOPT_PROXY,"");
    curl_error[0]=0;
    curl_easy_setopt(c,CURLOPT_ERRORBUFFER,curl_error);
    curl_easy_setopt(c,CURLOPT_CAINFO,CA_PATH);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(c,CURLOPT_PROTOCOLS,(long)CURLPROTO_HTTPS);
    curl_easy_setopt(c,CURLOPT_REDIR_PROTOCOLS,(long)CURLPROTO_HTTPS);
    curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,1L);
    curl_easy_setopt(c,CURLOPT_MAXREDIRS,3L);
    curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"identity");
    curl_easy_setopt(c,CURLOPT_HTTP_CONTENT_DECODING,0L);
    return c;
}
static CURL *request(void) { return request_for(url); }
typedef struct {size_t n, cap; uint8_t *p; uint64_t start,end,size; int range_ok;} Buffer;
static size_t receive(char *p,size_t s,size_t n,void *u) {
    Buffer *b=u; size_t k=s*n;
    if(k>b->cap-b->n)return 0;
    memcpy(b->p+b->n,p,k);b->n+=k;return k;
}
static size_t header(char *p,size_t s,size_t n,void *u) {
    Buffer *b=u; size_t k=s*n; char line[160];
    if(k<sizeof line){memcpy(line,p,k);line[k]=0;
        unsigned long long a,z,t;
        if(!strncasecmp(line,"HTTP/",5)) b->range_ok=0;
        if(!strncasecmp(line,"Content-Range:",14) && sscanf(line+14," bytes %llu-%llu/%llu",&a,&z,&t)==3){b->start=a;b->end=z;b->size=t;b->range_ok=1;}}
    return k;
}
/* A retry starts the entire block again. Never publish partial bytes to the
   cache, retry HTTP denials, or relax the range/size/HTTPS checks. */
static int retryable(CURLcode rc,long status) {
    if(status!=0 && status!=206) return 0;
    return rc==CURLE_OPERATION_TIMEDOUT || rc==CURLE_PARTIAL_FILE ||
           rc==CURLE_RECV_ERROR || rc==CURLE_SEND_ERROR ||
           rc==CURLE_COULDNT_CONNECT || rc==CURLE_GOT_NOTHING;
}
static int fetch_range(uint64_t pos,size_t count,uint8_t *dest,int is_probe,uint64_t *size_out,size_t *n_out) {
    char range[80];
    snprintf(range,sizeof range,"%llu-%llu",(unsigned long long)pos,(unsigned long long)(pos+count-1));
    for(int attempt=1;attempt<=MAX_RANGE_ATTEMPTS;attempt++) {
        CURL *c=request();if(!c)return -1;
        Buffer b={.cap=count,.p=dest};long status=0,connections=0,version=0;
        double elapsed=0,connect=0,tls=0,first=0;
        curl_easy_setopt(c,CURLOPT_RANGE,range);
        curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);
        curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
        curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,header);
        curl_easy_setopt(c,CURLOPT_HEADERDATA,&b);
        CURLcode rc=curl_easy_perform(c);
        curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
        curl_easy_getinfo(c,CURLINFO_TOTAL_TIME,&elapsed);
        curl_easy_getinfo(c,CURLINFO_CONNECT_TIME,&connect);
        curl_easy_getinfo(c,CURLINFO_APPCONNECT_TIME,&tls);
        curl_easy_getinfo(c,CURLINFO_STARTTRANSFER_TIME,&first);
        curl_easy_getinfo(c,CURLINFO_NUM_CONNECTS,&connections);
        curl_easy_getinfo(c,CURLINFO_HTTP_VERSION,&version);
        requests++;transferred+=b.n;network_seconds+=elapsed;
        if(connections>0)new_connections+=(unsigned)connections;
        double speed=elapsed>0?(double)b.n/1024.0/elapsed:0.0;
        logmsg("%s %s attempt=%d curl=%d (%s) HTTP=%ld bytes=%u ms=%.0f KiB/s=%.1f",is_probe?"PROBE":speculative?"AHEAD GET":"GET",range,attempt,(int)rc,curl_easy_strerror(rc),status,(unsigned)b.n,elapsed*1000,speed);
        logmsg("NET connect_ms=%.0f tls_ms=%.0f first_byte_ms=%.0f new_connections=%ld http_version=%ld negotiated=%s",connect*1000,tls*1000,first*1000,connections,version,http_name(version));
        size_t expected=count;
        if(is_probe && b.size<count)expected=(size_t)b.size;
        int valid=rc==CURLE_OK && status==206 && b.range_ok && expected>0 &&
            b.start==pos && b.end==pos+expected-1 && b.n==expected &&
            b.size>b.end && (is_probe || b.size==total);
        if(valid){
            atomic_store(&last_get_kib,(unsigned)(speed>999999?999999:speed));
            *size_out=b.size;*n_out=b.n;return 0;
        }
        unvalidated_bytes+=b.n;
        if(!speculative && attempt<MAX_RANGE_ATTEMPTS && retryable(rc,status)){
            /* Do not retry a known malformed 206 response. */
            if(status==206 && (!b.range_ok || !expected || b.start!=pos ||
               b.end!=pos+expected-1 || b.size<=b.end || (!is_probe&&b.size!=total))) {
                logmsg("Retry suppressed: invalid Content-Range");return -1;
            }
            retries++;logmsg("Transient transfer error; retrying complete block once");
            sceKernelDelayThread(500000);continue;
        }
        logmsg("Range rejected: header=%d start=%llu end=%llu size=%llu expected=%u",b.range_ok,(unsigned long long)b.start,(unsigned long long)b.end,(unsigned long long)b.size,(unsigned)expected);
        return -1;
    }
    return -1;
}
/* Probe the first range, rather than relying on HEAD support. */
static int probe(void) {
    reset_cache();total=0;
    CacheSlot *slot=&blocks[0];uint64_t size=0;size_t n=0;
    if(fetch_range(0,CACHE,slot->data,1,&size,&n)<0){
        logmsg("PROBE FAIL: complete valid 206 required; no playback attempted");return -1;
    }
    if(n<8 || memcmp(slot->data+4,"ftyp",4)) {logmsg("PROBE FAIL: no leading MP4 ftyp box");return -1;}
    total=size;slot->base=0;slot->n=n;slot->age=++cache_clock;
    logmsg("PROBE PASS: HTTPS verified, MP4 header and byte range valid; total=%llu",(unsigned long long)total);return 0;
}
/* Only inspect top-level MP4 box headers already present in pinned block.
   No speculative scanning or extra requests. Large mdat before moov is a
   hint that the parser will need remote metadata reads before decoding. */
static uint32_t be32(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static void log_mp4_layout(void){
    CacheSlot *b=&blocks[0];uint64_t off=0;
    for(unsigned i=0;i<32 && off<=b->n && b->n-off>=8;i++){
        const uint8_t *p=b->data+(size_t)off;uint64_t n=be32(p);size_t hdr=8;
        if(n==1){if(b->n-off<16)break;n=((uint64_t)be32(p+8)<<32)|be32(p+12);hdr=16;}
        else if(n==0)n=total-off;
        if(n<hdr||off>total||n>total-off){logmsg("MP4 layout: incomplete or invalid box header");break;}
        if(!memcmp(p+4,"moov",4)){logmsg("MP4 layout: moov offset=%llu size=%llu",(unsigned long long)off,(unsigned long long)n);return;}
        if(!memcmp(p+4,"mdat",4)){
            uint64_t next=off+n,base=next-next%CACHE;
            if(next<total && base>0 && total-base<=(uint64_t)TAIL_SLOTS*CACHE){
                tail_base=base;
                logmsg("Tail cache reserved from %llu to EOF",(unsigned long long)base);
            }
            logmsg("MP4 layout: mdat offset=%llu size=%llu; next box=%llu (moov not seen yet)",(unsigned long long)off,(unsigned long long)n,(unsigned long long)next);return;
        }
        off+=n;
    }
    logmsg("MP4 layout: moov/mdat not located in first block");
}
static int open_remote(void *p,const char *name) {
    (void)p;(void)name;
    pthread_mutex_lock(&io_lock);int ok=total>0;pthread_mutex_unlock(&io_lock);
    logmsg("Open callback: %s",ok?"ready":"not ready");return ok?0:-1;
}
static int close_remote(void *p){(void)p;logmsg("Close callback");return 0;}
static uint64_t size_remote(void *p){(void)p;pthread_mutex_lock(&io_lock);uint64_t n=total;if(++size_calls<=8)logmsg("Size callback: %llu",(unsigned long long)n);pthread_mutex_unlock(&io_lock);return n;}
static CacheSlot *fill_cache(uint64_t pos) {
    pos-=pos%CACHE;
    if(pos>=total) return NULL;
    CacheSlot *slot=choose_block(pos);
    size_t count=(total-pos<CACHE)?(size_t)(total-pos):CACHE;
    uint64_t size=0;size_t n=0;slot->n=0;
    if(is_tail(pos))logmsg("TAIL fetch begin block=%llu",(unsigned long long)pos);
    if(fetch_range(pos,count,slot->data,0,&size,&n)<0)return NULL;
    slot->base=pos;slot->n=n;slot->age=++cache_clock;slot->prefetched=0;
    if(is_tail(pos)){tail_fetches++;logmsg("TAIL fetch done bytes=%u",(unsigned)n);}
    return slot;
}
static unsigned warm_cache(unsigned probe_speed,int sync_mode){
    /* Conservative speed-based startup buffer; sync fallback retains 3 MiB.
       Coalesce two contiguous startup blocks (validated as a single range). */
    unsigned target=sync_mode?3:(probe_speed<200?6:3);
    uint8_t *warm_stage=sync_mode?NULL:malloc(2u*CACHE);
    unsigned warmed=1;
    logmsg("Startup buffer target=%u MiB probe_KiB/s=%u",target,probe_speed);
    for(unsigned i=1;i<target && (uint64_t)i*CACHE<total;){
        uint64_t pos=(uint64_t)i*CACHE;
        if(is_tail(pos))break;
        if(warm_stage && i+1<target && total-pos>=2u*CACHE && !is_tail(pos+CACHE)){
            uint64_t size=0;size_t got=0;
            if(fetch_range(pos,2u*CACHE,warm_stage,0,&size,&got)<0){free(warm_stage);logmsg("Prebuffer batch failed at block=%u",i);return 0;}
            for(unsigned j=0;j<2;j++){
                CacheSlot *b=choose_block(pos+j*CACHE);
                memcpy(b->data,warm_stage+j*CACHE,CACHE);b->base=pos+j*CACHE;
                b->n=CACHE;b->age=++cache_clock;b->prefetched=0;
            }
            warmed+=2;i+=2;
        }else{
            if(!fill_cache(pos)){free(warm_stage);logmsg("Prebuffer failed at block=%u",i);return 0;}
            warmed++;i++;
        }
    }
    free(warm_stage);
    return warmed;
}
static uint32_t parallel_now_ms(void){return SDL_GetTicks();}
static void parallel_idle(void){sceKernelDelayThread(10000);}
#include "parallel_play.h"
/* Only called with net_lock owned; cache mutex is acquired briefly. */
static void publish_ahead(uint64_t pos,const unsigned char *data,size_t got,void *ctx){
    (void)ctx;pthread_mutex_lock(&io_lock);
    uint64_t current=cursor_end?(cursor_end-1)-(cursor_end-1)%CACHE:0;
    CacheSlot *victim=ahead_victim(current);
    if(!atomic_load(&prefetch_stop)&&pos>current&&pos-current<=AHEAD_BLOCKS*CACHE&&!peek_block(pos)&&victim){
        memcpy(victim->data,data,got);victim->base=pos;victim->n=got;victim->age=++cache_clock;victim->prefetched=1;ahead_fetches++;
        logmsg("PLAYPAR stored block=%llu bytes=%u",(unsigned long long)pos,(unsigned)got);
    }else{discarded_ahead_bytes+=got;ahead_cancelled++;}
    pthread_mutex_unlock(&io_lock);
}
/* A matching foreground read can consume its validated block without
   waiting for net_lock. Do not cancel its siblings just because it arrived.
   For a genuinely unrelated miss, give almost-complete jobs a short grace
   interval, then release network ownership for the demand. */
typedef struct { unsigned demand; uint32_t since; } PpGrace;
static int parallel_stop(const uint64_t *positions,const int *done,const size_t *received,unsigned count,void *ctx){
    PpGrace *g=ctx;
    if(atomic_load(&prefetch_stop)||atomic_load(&seek_quiesce))return 2;
    unsigned demand=atomic_load(&demand_block);
    if(!demand){g->demand=0;return 0;}
    for(unsigned i=0;i<count;i++)if(positions[i]/CACHE+1==demand){g->demand=0;return 0;}
    int almost=0;
    for(unsigned i=0;i<count;i++)if(!done[i]&&received[i]>=CACHE*3u/4u)almost=1;
    if(!almost)return 1;
    uint32_t now=parallel_now_ms();
    if(g->demand!=demand){g->demand=demand;g->since=now;}
    return (uint32_t)(now-g->since)>=750u;
}
/* Select only missing full blocks in the current protected forward window.
   Do not start a batch if only one block is available. */
static unsigned parallel_candidates(uint64_t *positions,unsigned width){
    if(!cursor_end)return 0;
    uint64_t current=(cursor_end-1)-(cursor_end-1)%CACHE;
    unsigned count=0,slots=0;
    /* Once calibrated, use the measured peak width only when contiguous
       read-ahead is low. Otherwise keep at most two transfers active. */
    if(adaptive_play&&parallel_locked){
        uint64_t end=cursor_end;
        for(unsigned i=0;i<CACHE_SLOTS&&end<total;i++){
            CacheSlot *b=peek_block(end-end%CACHE);
            if(!b||b->base+b->n<=end)break;
            end=b->base+b->n;
        }
        width=pp_buffer_width(width,end-cursor_end);
    }
    uint64_t low=current>=HISTORY_BLOCKS*CACHE?current-HISTORY_BLOCKS*CACHE:0;
    uint64_t high=current+AHEAD_BLOCKS*CACHE;
    for(int i=1;i<=MEDIA_SLOTS;i++)if(!blocks[i].n||blocks[i].base<low||blocks[i].base>high)slots++;
    for(unsigned i=1;i<=AHEAD_BLOCKS&&count<width&&count<slots;i++){
        uint64_t pos=current+(uint64_t)i*CACHE;
        if(pos>=total||total-pos<CACHE||is_tail(pos))break;
        if(!peek_block(pos))positions[count++]=pos;
    }
    return count;
}
static unsigned dual_next_width(PpResult r){return (r.failed||r.denied)?1u:2u;}
static void run_parallel_batch(const uint64_t *positions,unsigned count){
    unsigned width=parallel_width;
    PpGrace grace={0};
    PpResult r=pp_batch(play_multi,url,CA_PATH,total,positions,count,ahead_stage,publish_ahead,parallel_stop,&grace);
    requests+=r.attempted;transferred+=r.received;unvalidated_bytes+=r.received-r.valid_bytes;
    network_seconds+=(double)r.elapsed/1000.0;new_connections+=r.connections;
    ahead_failed+=r.failed;ahead_cancelled+=r.cancelled;parallel_batches++;parallel_blocks+=r.completed;
    double speed=r.elapsed?(double)r.valid_bytes*1000.0/1024.0/r.elapsed:0.0;
    if(r.completed)atomic_store(&last_get_kib,(unsigned)speed);
    if(r.denied){atomic_store(&parallel_denied,1);logmsg("PLAYPAR server denied transfer; stopping test, no retry");}
    parallel_width=dual_play?dual_next_width(r):pp_next_width(width,count,r,speed,&parallel_prior,&parallel_locked);
    logmsg("PLAYPAR batch width=%u jobs=%u valid=%u cancelled=%u failed=%u wall_ms=%u combined_KiB/s=%.1f next_width=%u",width,count,r.completed,r.cancelled,r.failed,r.elapsed,speed,parallel_width);
}
/* Select a contiguous run only when the cache has room. Do not cross a
   cached block, tail metadata or the existing six-block forward window. */
static unsigned seq_candidates(uint64_t pos){
    uint64_t current=(cursor_end-1)-(cursor_end-1)%CACHE;
    uint64_t low=current>=HISTORY_BLOCKS*CACHE?current-HISTORY_BLOCKS*CACHE:0;
    uint64_t high=current+AHEAD_BLOCKS*CACHE;
    unsigned slots=0,count=0;
    for(int i=1;i<=MEDIA_SLOTS;i++)if(!blocks[i].n||blocks[i].base<low||blocks[i].base>high)slots++;
    while(count<4&&count<slots){uint64_t next=pos+(uint64_t)count*CACHE;
        if(next>high||next>=total||total-next<CACHE||is_tail(next)||peek_block(next))break;
        count++;
    }
    return count;
}
static int seq_publish(uint64_t pos,const unsigned char *data,size_t got,void *ctx){
    (void)ctx;int ok=0;pthread_mutex_lock(&io_lock);
    uint64_t current=cursor_end?(cursor_end-1)-(cursor_end-1)%CACHE:0;
    CacheSlot *victim=ahead_victim(current);
    if(!atomic_load(&prefetch_stop)&&!peek_block(pos)&&victim&&pos>current&&pos-current<=AHEAD_BLOCKS*CACHE){
        memcpy(victim->data,data,got);victim->base=pos;victim->n=got;victim->age=++cache_clock;victim->prefetched=1;
        ahead_fetches++;seq_blocks++;ok=1;logmsg("SEQ stored block=%llu bytes=%u",(unsigned long long)pos,(unsigned)got);
    }
    pthread_mutex_unlock(&io_lock);return ok;
}
static int seq_stop(uint64_t start,uint64_t end,void *ctx){
    (void)ctx;if(atomic_load(&prefetch_stop)||atomic_load(&seek_quiesce))return 1;
    unsigned d=atomic_load(&demand_block);if(!d)return 0;
    uint64_t wanted=(uint64_t)(d-1)*CACHE;
    return wanted<start||wanted>=end;
}
static void run_seq_range(uint64_t pos,unsigned count){
    /* request() configures the same TLS, CA, single connection and buffer
       options used by the proven path; no extra connections are opened. */
    CURL *c=request();SqResult r=sq_fetch(c,pos,(size_t)count*CACHE,total,ahead_stage,seq_publish,seq_stop,NULL,45L);
    seq_requests++;requests++;transferred+=r.received;unvalidated_bytes+=r.received-r.delivered;
    network_seconds+=r.seconds;if(r.connections>0)new_connections+=(unsigned)r.connections;
    double speed=r.seconds>0?(double)r.delivered/1024.0/r.seconds:0;
    if(r.delivered)atomic_store(&last_get_kib,(unsigned)speed);
    if(r.denied){atomic_store(&parallel_denied,1);seq_failed++;logmsg("SEQ server denied request; stopping without retry");}
    else if(r.cancelled){seq_cancelled++;ahead_cancelled++;}
    else if(!r.ok){seq_failed++;ahead_failed++;seq_enabled=0;logmsg("SEQ disabled for session after failed transfer; retaining complete blocks");}
    logmsg("SEQ range start=%llu blocks=%u curl=%d HTTP=%ld received=%u delivered=%u ms=%.0f first_byte_ms=%.0f useful_KiB/s=%.1f result=%s",(unsigned long long)pos,count,(int)r.code,r.status,(unsigned)r.received,(unsigned)r.delivered,r.seconds*1000,r.first*1000,speed,r.ok?"PASS":r.cancelled?"CANCEL":"FAIL");
}
/* One native Vita worker; all network ownership remains serialised.
   Parallel public playback uses a bounded multi batch within that worker. */
static int ahead_worker(SceSize n,void *p){
    (void)n;(void)p;logmsg("AHEAD worker entered");
    while(!atomic_load(&prefetch_stop)){
        if(atomic_load(&parallel_denied)||atomic_load(&control_gate)||atomic_load(&seek_muted)||atomic_load(&demand_block)||pthread_mutex_trylock(&net_lock)!=0){sceKernelDelayThread(20000);continue;}
        pthread_mutex_lock(&io_lock);
        uint64_t pos=0;
        int ready=!atomic_load(&prefetch_stop)&&!atomic_load(&seek_quiesce)&&!atomic_load(&control_gate)&&!atomic_load(&seek_muted)&&!atomic_load(&demand_block)&&ahead_candidate(total,&pos);
        size_t count=ready?(size_t)((total-pos<CACHE)?total-pos:CACHE):0;
        uint64_t targets[PB_MAX];unsigned jobs=ready&&parallel_width>1?parallel_candidates(targets,parallel_width):0;
        unsigned seq_jobs=ready&&seq_enabled?seq_candidates(pos):0;
        pthread_mutex_unlock(&io_lock);
        if(seq_jobs>1){run_seq_range(pos,seq_jobs);pthread_mutex_unlock(&net_lock);sceKernelDelayThread(20000);continue;}
        if(jobs>1){run_parallel_batch(targets,jobs);pthread_mutex_unlock(&net_lock);sceKernelDelayThread(20000);continue;}
        if(!ready){pthread_mutex_unlock(&net_lock);sceKernelDelayThread(20000);continue;}
        speculative=1;speculative_base=pos;
        uint64_t size=0;size_t got=0;
        logmsg("AHEAD fetch begin block=%llu",(unsigned long long)pos);
        int rc=fetch_range(pos,count,ahead_stage,0,&size,&got);
        speculative=0;
        pthread_mutex_lock(&io_lock);
        /* Publish validated data even when paused or a control is pending.
           Never evict protected history to publish an obsolete speculation. */
        uint64_t current=cursor_end?(cursor_end-1)-(cursor_end-1)%CACHE:0;
        CacheSlot *victim=ahead_victim(current);
        if(rc==0&&!atomic_load(&prefetch_stop)&&
           pos>current&&pos-current<=AHEAD_BLOCKS*CACHE&&!peek_block(pos)&&victim){
            memcpy(victim->data,ahead_stage,got);victim->base=pos;victim->n=got;
            victim->age=++cache_clock;victim->prefetched=1;ahead_fetches++;
            logmsg("AHEAD stored block=%llu bytes=%u",(unsigned long long)pos,(unsigned)got);
        }else{
            if(rc<0&&!ahead_progress(NULL,0,0,0,0))ahead_failed++;else ahead_cancelled++;
            if(rc==0)discarded_ahead_bytes+=got;
            ahead_retry_after=atomic_load(&seek_quiesce)?UINT64_MAX:pos;
            logmsg("AHEAD not stored block=%llu rc=%d",(unsigned long long)pos,rc);
        }
        pthread_mutex_unlock(&io_lock);pthread_mutex_unlock(&net_lock);
        sceKernelDelayThread(20000);
    }
    logmsg("AHEAD worker exited");return 0;
}
static void start_ahead(void){
    FILE *f=fopen(SYNC_FILE,"r");if(f){fclose(f);logmsg("AHEAD disabled by sync config");return;}
    if(parallel_play){play_multi=curl_multi_init();
        if(play_multi&&(curl_multi_setopt(play_multi,CURLMOPT_MAX_TOTAL_CONNECTIONS,(long)(dual_play?2:PB_MAX))!=CURLM_OK||
           curl_multi_setopt(play_multi,CURLMOPT_MAX_HOST_CONNECTIONS,(long)(dual_play?2:PB_MAX))!=CURLM_OK)){
            curl_multi_cleanup(play_multi);play_multi=NULL;
        }
        ahead_stage=play_multi?malloc((dual_play?2u:PB_MAX)*CACHE):NULL;
        if(!ahead_stage){if(play_multi)curl_multi_cleanup(play_multi);play_multi=NULL;parallel_width=1;logmsg("PLAYPAR allocation failed; single request fallback");}}
    if(!ahead_stage)ahead_stage=malloc(CACHE);
    if(!ahead_stage){logmsg("AHEAD allocation failed; sync fallback");return;}
    atomic_store(&prefetch_stop,0);
    prefetch_tid=sceKernelCreateThread("st_ahead",ahead_worker,0x10000100,0x40000,0,0,NULL);
    if(prefetch_tid>=0&&sceKernelStartThread(prefetch_tid,0,NULL)<0){sceKernelDeleteThread(prefetch_tid);prefetch_tid=-1;}
    if(prefetch_tid<0){free(ahead_stage);ahead_stage=NULL;if(play_multi){curl_multi_cleanup(play_multi);play_multi=NULL;}logmsg("AHEAD thread failed; sync fallback");return;}
    logmsg("AHEAD native thread=%d stack=256 KiB staging=%u MiB",prefetch_tid,play_multi?(dual_play?2u:PB_MAX):1u);
}
static void stop_ahead(void){
    atomic_store(&prefetch_stop,1);
    if(prefetch_tid>=0){sceKernelWaitThreadEnd(prefetch_tid,NULL,NULL);sceKernelDeleteThread(prefetch_tid);prefetch_tid=-1;}
    free(ahead_stage);ahead_stage=NULL;
    if(play_multi){curl_multi_cleanup(play_multi);play_multi=NULL;}
}
static int read_remote(void *p,uint8_t *out,uint64_t pos,uint32_t len) {
    (void)p;pthread_mutex_lock(&reader_lock);pthread_mutex_lock(&io_lock);uint32_t done=0;
    uint64_t begin=pos;unsigned call=++reads;
    int trace=seek_read_budget>0;if(trace){seek_read_budget--;logmsg("SEEK READ #%u pos=%llu len=%u",call,(unsigned long long)pos,(unsigned)len);}
    if(call<=20)logmsg("Read #%u pos=%llu len=%u",call,(unsigned long long)pos,(unsigned)len);
    if(len && !out){pthread_mutex_unlock(&io_lock);pthread_mutex_unlock(&reader_lock);return -1;}
    while(done<len && pos<total){
        CacheSlot *slot=find_block(pos);
        if(!slot){
            uint64_t block=pos/CACHE;
            atomic_store(&demand_block,block<UINT32_MAX-1?(unsigned)block+1:UINT32_MAX);
            pthread_mutex_unlock(&io_lock);
            /* Wait for either the actual cached block or network ownership.
               Never hold io_lock while waiting for net_lock. The worker can
               publish a validated block and keep its other jobs in flight. */
            for(;;){
                if(pthread_mutex_trylock(&net_lock)==0){
                    pthread_mutex_lock(&io_lock);
                    if(peek_block(pos-pos%CACHE))slot=find_block(pos);
                    if(!slot&&!atomic_load(&parallel_denied))slot=fill_cache(pos);
                    atomic_store(&demand_block,0);
                    pthread_mutex_unlock(&net_lock);
                    break;
                }
                pthread_mutex_lock(&io_lock);
                if(peek_block(pos-pos%CACHE))slot=find_block(pos);
                if(slot){atomic_store(&demand_block,0);break;}
                pthread_mutex_unlock(&io_lock);
                sceKernelDelayThread(5000);
            }
        }
        if(!slot)break;
        size_t off=(size_t)(pos-slot->base),n=slot->n-off;if(n>len-done)n=len-done;
        memcpy(out+done,slot->data+off,n);done+=n;pos+=n;
    }
    if(done)note_read(begin,pos);
    int result=done?(int)done:(pos>=total||len==0?0:-1);
    if(trace)logmsg("SEEK READ #%u result=%d end=%llu",call,result,(unsigned long long)pos);
    if(call<=20||result<0)logmsg("Read #%u copied=%u return=%d",call,(unsigned)done,result);
    if(call==1 && done>=8)logmsg("First bytes: %02x %02x %02x %02x %02x %02x %02x %02x",out[0],out[1],out[2],out[3],out[4],out[5],out[6],out[7]);
    pthread_mutex_unlock(&io_lock);pthread_mutex_unlock(&reader_lock);return result;
}
/* Same replacement API as HTTPS, with a synchronous local file backend.
   No cache, network or prefetch. Keep a single FD and serialize offset+read. */
static int read_local(void *p,uint8_t *out,uint64_t pos,uint32_t len){
    (void)p;pthread_mutex_lock(&reader_lock);
    reads++;
    int result=-1;uint32_t done=0;
    if(!len || pos>=total){result=0;goto end;}
    if(!out || len>INT_MAX || local_fd<0)goto end;
    uint64_t available=total-pos;
    uint32_t need=available<len?(uint32_t)available:len;
    SceOff at=sceIoLseek(local_fd,(SceOff)pos,SCE_SEEK_SET);
    if(at<0 || (uint64_t)at!=pos){logmsg("LOCAL seek failed pos=%llu rc=%lld",(unsigned long long)pos,(long long)at);goto end;}
    while(done<need){
        SceSSize n=sceIoRead(local_fd,out+done,need-done);
        if(n<=0 || (uint32_t)n>need-done){logmsg("LOCAL read incomplete pos=%llu rc=%d",(unsigned long long)(pos+done),(int)n);break;}
        done+=(uint32_t)n;
    }
    result=done?(int)done:-1;
end:
    pthread_mutex_unlock(&reader_lock);return result;
}
/* Match offsets, lengths, return values and bytes across the two custom
   backends. Log all startup reads; full playback tracing is opt-in. */
static int read_diagnostic(void *p,uint8_t *out,uint64_t pos,uint32_t len){
    unsigned call=atomic_fetch_add(&trace_calls,1)+1;
    int trace=full_trace||!atomic_load(&decoded_video);
    if(trace)logmsg("IO BEGIN #%u mode=%s pos=%llu len=%u",call,mode_name(),(unsigned long long)pos,(unsigned)len);
    int rc=local_mode==2?read_local(p,out,pos,len):read_remote(p,out,pos,len);
    uint64_t remaining=pos<total?total-pos:0;
    uint32_t expected=remaining<len?(uint32_t)remaining:len;
    int bad=rc<0||(uint32_t)rc!=expected;
    if(bad)atomic_fetch_add(&short_reads,1);
    if(trace||bad){
        unsigned long crc=0;
        if(out&&rc>0&&(uint32_t)rc<=len)crc=crc32(0,out,(unsigned)rc);
        logmsg("IO END #%u mode=%s pos=%llu len=%u expected=%u rc=%d crc32=%08lx %s",call,mode_name(),(unsigned long long)pos,(unsigned)len,(unsigned)expected,rc,crc,bad?"SHORT_OR_ERROR":"OK");
    }
    return rc;
}
static void event_remote(void *p,int32_t event,int32_t source,void *data){
    (void)p;(void)data;
    unsigned count=0;
    if(event==1)atomic_fetch_add(&event1_count,1);
    if(event==3)count=atomic_fetch_add(&event3_count,1)+1;
    else if(event==5)count=atomic_fetch_add(&event5_count,1)+1;
    if(count>8 && count%50!=0)return;
    logmsg("Player event=%08x source=%d count=%u",(unsigned)event,(int)source,count);
}
static void *alloc_mem(void *a,uint32_t align,uint32_t size){(void)a;void *p=memalign(align<16?16:align,size);if(!p){atomic_fetch_add(&alloc_failures,1);logmsg("Alloc failed size=%u align=%u",(unsigned)size,(unsigned)align);}return p;}
static void free_mem(void *a,void *p){(void)a;free(p);}
static void *alloc_frame(void *a,uint32_t align,uint32_t size){
    (void)a;(void)align;void *p=NULL;
    SceUID id=sceKernelAllocMemBlock("st_frame",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,(size+0x3ffff)&~0x3ffffu,NULL);
    if(id<0)id=sceKernelAllocMemBlock("st_frame",SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,(size+0xfffff)&~0xfffffu,NULL);
    if(id<0){atomic_fetch_add(&alloc_failures,1);logmsg("Frame alloc failed size=%u error=%08x",(unsigned)size,(unsigned)id);return NULL;}
    if(sceKernelGetMemBlockBase(id,&p)<0){atomic_fetch_add(&alloc_failures,1);logmsg("Frame base lookup failed size=%u",(unsigned)size);sceKernelFreeMemBlock(id);return NULL;}return p;
}
static void free_frame(void *a,void *p){(void)a;if(p){SceUID id=sceKernelFindMemBlockByAddr(p,0);if(id>=0)sceKernelFreeMemBlock(id);}}
static int audio_thread(SceSize n,void *p){
    (void)n;(void)p;int port=-1, old_rate=0, old_ch=0, old_samples=0, applied_volume=-1;
    while(atomic_load(&running)){
        if(atomic_load(&control_gate)||atomic_load(&paused)){sceKernelDelayThread(4000);continue;}
        pthread_mutex_lock(&audio_seek_lock);
        if(atomic_load(&control_gate)||atomic_load(&paused)||!atomic_load(&running)){
            pthread_mutex_unlock(&audio_seek_lock);sceKernelDelayThread(4000);continue;
        }
        SceAvPlayerFrameInfo f={0};
        if(atomic_load(&paused)||!sceAvPlayerGetAudioData(player,&f)||!f.pData){pthread_mutex_unlock(&audio_seek_lock);sceKernelDelayThread(4000);continue;}
        if(atomic_fetch_add(&decoded_audio,1)==0)logmsg("First decoded audio rate=%u channels=%u size=%u",(unsigned)f.details.audio.sampleRate,(unsigned)f.details.audio.channelCount,(unsigned)f.details.audio.size);
        int ch=f.details.audio.channelCount,rate=f.details.audio.sampleRate;
        if(ch<1||ch>2||(rate!=48000&&rate!=44100)){
            if(atomic_fetch_add(&audio_errors,1)<3)logmsg("Unsupported audio: rate=%d channels=%d",rate,ch);
            pthread_mutex_unlock(&audio_seek_lock);sceKernelDelayThread(4000);continue;
        }
        int samples=f.details.audio.size/(2*ch);
        if(samples<64||samples>65472){if(atomic_fetch_add(&audio_errors,1)<3)logmsg("Invalid audio grain=%d",samples);pthread_mutex_unlock(&audio_seek_lock);continue;}
        if(port>=0&&(rate!=old_rate||ch!=old_ch||samples!=old_samples)){
            sceAudioOutReleasePort(port);port=-1;control_audio_port=-1;
        }
        if(port<0){
            port=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,samples,rate,ch==1?SCE_AUDIO_OUT_MODE_MONO:SCE_AUDIO_OUT_MODE_STEREO);
            if(port<0){if(atomic_fetch_add(&audio_errors,1)<3)logmsg("Audio open failed=%08x rate=%d samples=%d",(unsigned)port,rate,samples);pthread_mutex_unlock(&audio_seek_lock);sceKernelDelayThread(10000);continue;}
            old_rate=rate;old_ch=ch;old_samples=samples;control_audio_port=port;applied_volume=-1;
            logmsg("Audio port=%d samples=%d rate=%d channels=%d",port,samples,rate,ch);
        }
        int vol=atomic_load(&online_volume);
        if(vol!=applied_volume){int v[2]={32768*vol/10,32768*vol/10};
            sceAudioOutSetVolume(port,SCE_AUDIO_VOLUME_FLAG_L_CH|SCE_AUDIO_VOLUME_FLAG_R_CH,v);applied_volume=vol;}
        int muted=atomic_load(&seek_muted);
        if(muted && atomic_fetch_add(&seek_audio_trace,1)<8)
            logmsg("Seek audio muted pts=%llu",(unsigned long long)f.timeStamp);
        int ar=sceAudioOutOutput(port,muted?silent_pcm:f.pData);
        if(ar>=0){if(!muted)atomic_fetch_add(&audio_frames,1);}
        else {if(atomic_fetch_add(&audio_errors,1)<3)logmsg("Audio output failed=%08x",(unsigned)ar);sceKernelDelayThread(4000);}
        pthread_mutex_unlock(&audio_seek_lock);
    }
    pthread_mutex_lock(&audio_seek_lock);
    if(port>=0)sceAudioOutReleasePort(port);
    control_audio_port=-1;
    pthread_mutex_unlock(&audio_seek_lock);
    return 0;
}
/* One local Vita path per marker; old empty markers retain the default. */
static int load_local_path(FILE *f) {
    char line[sizeof local_path];
    size_t n=0;
    int c;
    while((c=fgetc(f))!=EOF && c!='\n') {
        if(n>=sizeof line-1 || c==0)return -1;
        line[n++]=(char)c;
    }
    if(ferror(f))return -1;
    if(c=='\n' && (fgetc(f)!=EOF || ferror(f)))return -1;
    if(n && line[n-1]=='\r')n--;
    line[n]=0;
    if(!n){snprintf(local_path,sizeof local_path,"%s",LOCAL_MP4_DEFAULT);return 0;}
    /* Support Windows-edited UTF-8 files with a BOM and spaces in names. */
    const char *path=line;
    if(n>=3 && (unsigned char)line[0]==0xef && (unsigned char)line[1]==0xbb && (unsigned char)line[2]==0xbf)path+=3;
    if(strncmp(path,"ux0:",4)&&strncmp(path,"uma0:",5)&&strncmp(path,"imc0:",5)&&strncmp(path,"ur0:",4))return -1;
    const char *colon=strchr(path,':');
    if(!colon || !colon[1] || (colon[1]=='/' && !colon[2]))return -1;
    for(const unsigned char *q=(const unsigned char*)path;*q;q++)if(*q<32 || *q==127)return -1;
    snprintf(local_path,sizeof local_path,"%s",path);
    return 0;
}
static int load_url_path(const char *path,int use_default) {
    FILE *f=fopen(path,"r");
    if(!f){if(!use_default)return -1;snprintf(url,sizeof url,"%s",DEFAULT_URL);logmsg("Using public software-test MP4");return 0;}
    int ok=fgets(url,sizeof url,f)!=NULL;int extra=fgetc(f);fclose(f);
    if(!ok || extra!=EOF || strlen(url)>=sizeof url-1)return -1;
    url[strcspn(url,"\r\n")]=0;
    if(strncmp(url,"https://",8)||strlen(url)<=8||strpbrk(url," \t"))return -1;
    logmsg("Using custom HTTPS URL (not logged)");return 0;
}
/* Separate opt-in benchmark, before AvPlayer loads. 6 MiB per protocol at
   most (plus bounded transient retries); no parallel requests or URL logging.
   Each protocol starts on a fresh connection. Compare warm 1 and 4 MiB GETs. */
static int benchmark(SDL_Renderer *ren){
    if(load_url_path(BENCH_FILE,0)<0){logmsg("BENCH invalid config; expected one HTTPS URL");return 0;}
    uint8_t *buf=malloc(4u*CACHE);if(!buf){logmsg("BENCH allocation failed");return 0;}
    const long modes[]={CURL_HTTP_VERSION_1_1,CURL_HTTP_VERSION_2TLS};
    const char *names[]={"HTTP1.1","HTTP2TLS"};
    int passed=0;
    for(int i=0;i<2;i++){
        if(http){curl_easy_cleanup(http);http=NULL;}
        requested_http_version=modes[i];
        total=0;requests=retries=new_connections=0;transferred=0;network_seconds=0;
        SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
        SDL_SetRenderDrawColor(ren,240,245,250,255);
        debug_text(ren,24,200,3,"AUTHORIZED MEDIA SPEED TEST");
        debug_text(ren,24,240,2,names[i]);SDL_RenderPresent(ren);
        logmsg("BENCH start requested=%s",names[i]);
        uint64_t size=0;size_t n=0;
        if(fetch_range(0,CACHE,buf,1,&size,&n)<0 || n!=CACHE || size<6u*CACHE || memcmp(buf+4,"ftyp",4)){
            logmsg("BENCH skipped: valid range-capable MP4 of at least 6 MiB required");continue;
        }
        total=size;
        double before=network_seconds;unsigned retries_before=retries;
        if(fetch_range(CACHE,CACHE,buf,0,&size,&n)<0){logmsg("BENCH warm 1 MiB failed");continue;}
        double elapsed=network_seconds-before;
        logmsg("BENCH warm_1MiB effective_KiB/s=%.1f retries=%u",elapsed>0?1024.0/elapsed:0.0,retries-retries_before);
        before=network_seconds;retries_before=retries;
        if(fetch_range(2u*CACHE,4u*CACHE,buf,0,&size,&n)<0){logmsg("BENCH warm 4 MiB failed");continue;}
        elapsed=network_seconds-before;
        logmsg("BENCH warm_4MiB effective_KiB/s=%.1f retries=%u",elapsed>0?4096.0/elapsed:0.0,retries-retries_before);
        logmsg("BENCH result requested=%s validated_bytes=%u received_bytes=%llu",names[i],6u*CACHE,(unsigned long long)(transferred));
        passed++;
    }
    free(buf);requested_http_version=CURL_HTTP_VERSION_NONE;
    logmsg("BENCH completed=%d/2; actual negotiated version in NET lines",passed);
    return passed==2;
}
/* Standalone continuous GET: one cold connection, no Range, no AvPlayer. */
typedef struct {SDL_Renderer *ren;Uint32 start,last;uint64_t last_bytes;unsigned seconds;} ContinuousDisplay;
static void continuous_display(void *ctx,uint64_t bytes){
    ContinuousDisplay *d=ctx;Uint32 now=SDL_GetTicks(),delta=now-d->last;
    if(delta<1000)return;
    double speed=bytes>=d->last_bytes?(double)(bytes-d->last_bytes)*1000.0/1024.0/delta:0;
    double avg=(double)bytes*1000.0/1024.0/(now-d->start);
    char line[96];
    SDL_Event event;while(SDL_PollEvent(&event)){}
    SDL_SetRenderDrawColor(d->ren,0,0,0,255);SDL_RenderClear(d->ren);
    SDL_SetRenderDrawColor(d->ren,240,245,250,255);
    debug_text(d->ren,24,160,3,"CONTINUOUS HTTP DOWNLOAD");
    snprintf(line,sizeof line,"TIME: %u / %u S   DATA: %.2f MIB",(unsigned)((now-d->start)/1000),d->seconds,(double)bytes/1048576.0);
    debug_text(d->ren,24,215,2,line);
    snprintf(line,sizeof line,"LIVE: %.1f KIB/S   AVG: %.1f KIB/S",speed,avg);
    debug_text(d->ren,24,250,2,line);SDL_RenderPresent(d->ren);
    d->last=now;d->last_bytes=bytes;
}
static int continuous_benchmark(SDL_Renderer *ren,int open_range){
    if(load_url_path(open_range?OPEN_RANGE_BENCH_FILE:CONTINUOUS_BENCH_FILE,0)<0){
        logmsg("CONT BENCH invalid config; expected one HTTPS URL");return 0;
    }
    unsigned seconds,kib;
    if(!bench_options_load(BENCH_OPTIONS_FILE,&seconds,&kib)){logmsg("BENCH options invalid; expected 30 or 60, then curl buffer KiB");return 0;}
    requested_http_version=CURL_HTTP_VERSION_1_1;
    CURL *c=request();if(!c){logmsg("CONT BENCH curl init failed");return 0;}
    CURLcode opt=curl_easy_setopt(c,CURLOPT_BUFFERSIZE,(long)kib*1024L);
    if(opt!=CURLE_OK){logmsg("CONT BENCH buffer option failed: %d",(int)opt);return 0;}
    SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
    SDL_SetRenderDrawColor(ren,240,245,250,255);
    debug_text(ren,24,180,3,"CONTINUOUS HTTP DOWNLOAD");
    debug_text(ren,24,225,2,"TIMED TEST - NO VIDEO PLAYER");SDL_RenderPresent(ren);
    logmsg("CONT BENCH start HTTP/1.1 GET %s window_ms=%u requested_buffer_KiB=%u no AvPlayer no media writes",open_range?"Range: bytes=0-":"no Range",seconds*1000u,kib);
    Uint32 start=SDL_GetTicks();ContinuousDisplay d={ren,start,start,0,seconds};
    ContinuousResult r=cb_run(c,(long)seconds*1000L,open_range,continuous_display,&d);
    if(open_range)logmsg("OPEN RANGE Content-Range valid=%d total=%llu",r.sink.range_valid,(unsigned long long)r.sink.range_total);
    double body=r.elapsed-r.first_byte;
    logmsg("CONT BENCH result HTTP=%ld curl=%d (%s) bytes=%llu elapsed_ms=%.0f first_byte_ms=%.0f negotiated=%s connections=%ld",r.status,(int)r.code,curl_easy_strerror(r.code),(unsigned long long)r.sink.bytes,r.elapsed*1000,r.first_byte*1000,http_name(r.version),r.connections);
    logmsg("CONT BENCH average_KiB/s=%.1f body_KiB/s=%.1f connect_ms=%.0f tls_ms=%.0f",r.elapsed>0?(double)r.sink.bytes/1024.0/r.elapsed:0,body>0?(double)r.sink.bytes/1024.0/body:0,r.connect*1000,r.tls*1000);
    if(r.status==429||r.status==503){logmsg("CONT BENCH server unavailable/rate limited; no retry");if(r.sink.retry_after[0])logmsg("CONT BENCH Retry-After: %s",r.sink.retry_after);}
    logmsg("CONT BENCH %s prefix=%s completion=%s",r.ok?"PASS":"FAIL",r.sink.prefix_n==8&&!r.sink.bad_prefix?"ftyp":"unverified",r.window_complete?"measurement deadline":r.code==CURLE_OK?"EOF":"error");
    return r.ok;
}
#include "native_bench.h"
static int seq_discard(uint64_t pos,const unsigned char *data,size_t got,void *ctx){(void)pos;(void)data;(void)got;(void)ctx;return 1;}
static int long_benchmark(SDL_Renderer *ren){
    snprintf(url,sizeof url,"%s",PARALLEL_URL);requested_http_version=CURL_HTTP_VERSION_1_1;
    uint8_t *scratch=malloc(CACHE);if(!scratch)return 0;
    uint64_t size=0;size_t got=0;int passed=0;
    SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);SDL_SetRenderDrawColor(ren,240,245,250,255);
    debug_text(ren,24,200,3,"PUBLIC SINGLE CONNECTION TEST");SDL_RenderPresent(ren);
    if(fetch_range(0,CACHE,scratch,1,&size,&got)<0||got!=CACHE||size<17u*CACHE||memcmp(scratch+4,"ftyp",4))goto finish;
    total=size;const unsigned widths[]={1,4,8,16};
    for(unsigned i=0;i<4;i++){
        SqResult r=sq_fetch(request(),CACHE,(size_t)widths[i]*CACHE,total,scratch,seq_discard,NULL,NULL,120L);
        double speed=r.seconds>0?(double)r.delivered/1024.0/r.seconds:0;
        logmsg("LONGBENCH MiB=%u curl=%d HTTP=%ld received=%u delivered=%u ms=%.0f first_byte_ms=%.0f useful_KiB/s=%.1f result=%s",widths[i],(int)r.code,r.status,(unsigned)r.received,(unsigned)r.delivered,r.seconds*1000,r.first*1000,speed,r.ok?"PASS":"FAIL");
        if(!r.ok)break;
        passed++;
    }
finish:
    free(scratch);logmsg("LONGBENCH completed=%d/4",passed);return passed==4;
}

/* Fixed public reference only. Normal playback and old benchmark untouched. */
#define PARALLEL_FILE "ux0:data/aniwatch/system/direct_mp4_parallel.txt"
static int parallel_benchmark(SDL_Renderer *ren){
    uint64_t size=0; double speed=0,best=0;unsigned best_width=0,passed=0;
    logmsg("PAR public reference benchmark: 1 then 2 then 3 then 4; 12 MiB per stage; no AvPlayer");
    if(!pb_probe(PARALLEL_URL,CA_PATH,&size))return 0;
    for(unsigned width=1;width<=PB_MAX;width++){
        char label[64];snprintf(label,sizeof label,"%u SIMULTANEOUS GETS",width);
        SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
        SDL_SetRenderDrawColor(ren,240,245,250,255);
        debug_text(ren,24,200,3,"PUBLIC MEDIA SPEED TEST");
        debug_text(ren,24,240,2,label);SDL_RenderPresent(ren);
        if(!pb_stage(PARALLEL_URL,CA_PATH,size,width,&speed)){logmsg("PAR stopped; no higher concurrency attempted");break;}
        passed++;if(speed>best){best=speed;best_width=width;}
    }
    logmsg("PAR summary passed=%u/4 best_width=%u best_KiB/s=%.1f",passed,best_width,best);
    return passed==4;
}
static uint64_t query_duration(void) {
    uint64_t best=0;
    for(unsigned i=0;i<4;i++) {
        SceAvPlayerStreamInfo si={0};
        if(sceAvPlayerGetStreamInfo(player,i,&si)>=0 && si.duration>best)best=si.duration;
    }
    return best;
}
/* Non-blocking diagnostic: bytes contiguous from decoder's last file read,
   not presentation-time buffer duration. Avoid holding cache lock for logging. */
static void log_buffer_snapshot(uint64_t position,int frames){
    if(pthread_mutex_trylock(&io_lock)!=0)return;
    uint64_t start=cursor_end,end=start;
    for(unsigned i=0;i<CACHE_SLOTS&&end<total;i++){
        CacheSlot *b=peek_block(end-end%CACHE);
        if(!b||b->base+b->n<=end)break;
        end=b->base+b->n;
    }
    unsigned demand=atomic_load(&demand_block);
    pthread_mutex_unlock(&io_lock);
    logmsg("BUF position_ms=%llu frames=%d cursor=%llu contiguous_KiB=%u demand=%u paused=%d",(unsigned long long)position,frames,(unsigned long long)start,(unsigned)((end-start)/1024),demand,atomic_load(&paused));
}
static int wrong_seek_restart(uint64_t target,uint64_t pts,uint32_t elapsed){
    return target>10000u && pts>=1000u && pts<=2500u && target>pts && target-pts>10000u && elapsed>=1000u;
}
/* No decoder API is called while holding a cache or network mutex. Gate
   stops speculative work; foreground callbacks remain available. */
static int seek_network_idle(void){
    if(pthread_mutex_trylock(&net_lock)!=0)return 0;
    pthread_mutex_unlock(&net_lock);return 1;
}
static void reset_seek_tracking(void){
    pthread_mutex_lock(&io_lock);
    logmsg("SEEK cache reset tracking old_cursor=%llu (all valid blocks retained)",(unsigned long long)cursor_end);
    cursor_end=0;sequential_reads=0;ahead_retry_after=UINT64_MAX;seek_read_budget=24;
    pthread_mutex_unlock(&io_lock);
}
static int issue_seek(uint64_t target,int recovery){
    reset_seek_tracking();
    if(!recovery)return sceAvPlayerJumpToTime(player,target);
    int p=sceAvPlayerPause(player);
    logmsg("SEEK recovery pause rc=%08x",(unsigned)p);
    if(p<0)return p;
    int j=sceAvPlayerJumpToTime(player,target);
    int r=sceAvPlayerResume(player); /* always resume if pause succeeded */
    logmsg("SEEK recovery jump rc=%08x resume rc=%08x",(unsigned)j,(unsigned)r);
    return j<0?j:r;
}
/* Run before decoder/worker startup: read existing pinned cache only. */
static int metadata_cached_read(void *unused,uint64_t pos,void *out,size_t n){
    (void)unused;uint8_t *dst=out;
    while(n){CacheSlot *b=peek_block(pos-pos%CACHE);if(!b||pos-b->base>=b->n)return 0;
        size_t take=b->n-(size_t)(pos-b->base);if(take>n)take=n;
        memcpy(dst,b->data+(size_t)(pos-b->base),take);dst+=take;pos+=take;n-=take;}
    return 1;
}
static void inspect_cached_metadata(void){
    /* Fetch only the already reserved tail blocks, which the decoder would
       normally fetch on opening. No unbounded scan or additional connection. */
    if(tail_base!=UINT64_MAX){for(uint64_t p=tail_base;p<total;p+=CACHE){if(!peek_block(p)&&!fill_cache(p)){logmsg("FORMAT tail preload incomplete; decoder may retry");break;}}}
    MiInfo i=mi_inspect(metadata_cached_read,NULL,total);
    logmsg("FORMAT video=%s audio_entry=%s width=%u height=%u duration_ms=%llu",i.video[0]?i.video:"unknown",i.audio[0]?i.audio:"unknown",i.width,i.height,(unsigned long long)i.duration_ms);
    if(i.avcc)logmsg("FORMAT AVC profile_idc=%u level_idc=%u",i.profile,i.level);
    if(i.sps)logmsg("FORMAT SPS chroma_format_idc=%u bit_depth_luma=%u bit_depth_chroma=%u",i.chroma,i.depth,i.depth_c);
    if(i.duration_ms)logmsg("FORMAT estimated_file_KiB/s=%.1f",(double)total/1024.0*1000.0/i.duration_ms);
    if(i.video[0]&&strcmp(i.video,"avc1")&&strcmp(i.video,"avc3"))logmsg("FORMAT warning: non-AVC video entry; decoder compatibility uncertain");
    if(i.avcc&&(i.level>40||(i.profile!=66&&i.profile!=77&&i.profile!=100)))logmsg("FORMAT warning: AVC profile/level outside conservative Vita video guidance");
    if(i.sps&&(i.chroma!=1||i.depth!=8||i.depth_c!=8))logmsg("FORMAT warning: not 8-bit 4:2:0 AVC");
    if(!i.video[0]||!i.avcc||!i.sps)logmsg("FORMAT incomplete: unknown fields are not a playback rejection");
}
static int play_file(SDL_Renderer *ren);
#ifdef AW_NATIVE_HD
#include "hd_backend.h"
#endif
#include "catalogue_ui.h"
#include "auto_next.h"
static int play_file_legacy(SDL_Renderer *ren){
    int success=0, have=0, frames=0;
    unsigned seek_ok=0,seek_fail=0,seek_confirmed=0,seek_video_trace=0;
    int overlay=1, pending_control=0, seek_pending_frame=0; /* 2=toggle, +/-1=seek, 3=recovery, 4=absolute */
    Uint32 overlay_tick=SDL_GetTicks(), tap_tick=0;
    int touch_down=0,touch_drag=0,touch_moved=0,tap_side=0;
    SDL_FingerID finger=0;
    float touch_x=0,touch_y=0;
    uint64_t preview_ms=0,absolute_ms=0,requested_ms=0;
    AwAnalogScrub analog={0};
    AwOnlineUI ui={0};aw_marks_clear(ui.marks);ui.skip_kind=-1;
    ui.can_mark=catalogue_play_ep>0;ui.previous=cat_step_available(catalogue_play_ep,-1);ui.next=cat_step_available(catalogue_play_ep,1);
    char mark_path[192]="";int marks_loaded=0;unsigned marks_used=0;
    if(ui.can_mark)snprintf(mark_path,sizeof mark_path,"ux0:data/aniwatch/video_info/online_mark_anilight_%d_%d_%s.txt",cat_selected.id,catalogue_play_ep,cat_dub?"dub":"sub");
    Uint32 volume_tick=0,volume_repeat=0;int volume_dir=0;
    int mark_mode=aw_native_skip_mode();
    uint64_t duration=0,position=0,seek_ms=0;
    uint64_t history_pos=0;Uint32 history_tick=SDL_GetTicks();int history_dirty=0,history_outro=0;
    int resume_state=cat_resume_requested&&catalogue_play_ep==(int)cat_resume_record.episode&&cat_selected.id==(int)cat_resume_record.id&&cat_dub==(int)cat_resume_record.dub?1:0;
    cat_resume_requested=0;
    Uint32 ui_tick=0, seek_tick=0, notice_tick=0, control_tick=0, seek_settled_at=0;
    int settle_frames=0, seek_recovery=0;
    const char *notice="";
    SceUID tid=-1; SDL_Texture *tex=held_texture;
    int tw=held_w,th=held_h;
    aw_native_release_text();
    size_t cache_alloc_size=(sizeof(CacheSlot)*CACHE_SLOTS+4095u)&~(size_t)4095u;
    void *cache_base=NULL;
    cache_mem=sceKernelAllocMemBlock("aw_online_cache",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,cache_alloc_size,NULL);
    if(cache_mem<0||sceKernelGetMemBlockBase(cache_mem,&cache_base)<0||!cache_base){
        if(cache_mem>=0)sceKernelFreeMemBlock(cache_mem);
        cache_mem=-1;logmsg("Online cache allocation failed");return 0;
    }
    blocks=(CacheSlot *)cache_base;
    total=transferred=unvalidated_bytes=discarded_ahead_bytes=0; reset_cache(); cache_hits=cache_misses=0; requests=reads=size_calls=0;retries=new_connections=0;network_seconds=0;
    ahead_fetches=ahead_hits=ahead_cancelled=ahead_failed=0;atomic_store(&demand_block,0);
    atomic_store(&seek_quiesce,0); atomic_store(&running,0); atomic_store(&paused,0); atomic_store(&control_gate,0); atomic_store(&seek_muted,0); atomic_store(&seek_audio_trace,0); control_audio_port=-1;
    atomic_store(&decoded_video,0); atomic_store(&decoded_audio,0); atomic_store(&audio_frames,0);
    atomic_store(&last_get_kib,0);atomic_store(&event1_count,0);atomic_store(&event3_count,0);atomic_store(&event5_count,0);atomic_store(&audio_errors,0);
    atomic_store(&trace_calls,0);atomic_store(&short_reads,0);atomic_store(&alloc_failures,0);
    FILE *trace_config=fopen(TRACE_FILE,"r");full_trace=trace_config!=NULL;if(trace_config)fclose(trace_config);
    logmsg("MODE %s full_trace=%d",mode_name(),full_trace);
    if(local_mode){
        local_fd=sceIoOpen(local_path,SCE_O_RDONLY,0);
        if(local_fd<0){logmsg("LOCAL cannot open %s rc=%08x",local_path,(unsigned)local_fd);goto done;}
        SceOff length=sceIoLseek(local_fd,0,SCE_SEEK_END);
        if(length<=0){logmsg("LOCAL invalid size rc=%lld",(long long)length);sceIoClose(local_fd);local_fd=-1;goto done;}
        total=(uint64_t)length;
        logmsg("LOCAL size=%llu path=%s",(unsigned long long)total,local_path);
        if(local_mode==1){sceIoClose(local_fd);local_fd=-1;}
        seq_enabled=parallel_play=dual_play=adaptive_play=0;
    }else{
    FILE *dual_config=fopen(DUAL_PLAY_FILE,"r");dual_play=dual_config!=NULL;if(dual_config)fclose(dual_config);
    FILE *play_config=fopen(PARALLEL_PLAY_FILE,"r");int public_play=dual_play||play_config!=NULL;if(play_config)fclose(play_config);
    FILE *adaptive_config=fopen(ADAPTIVE_FILE,"r");adaptive_play=adaptive_config!=NULL;if(adaptive_config)fclose(adaptive_config);
    FILE *legacy=fopen(LEGACY_FILE,"r");int legacy_mode=legacy!=NULL;if(legacy)fclose(legacy);
    if(catalogue_selected_url[0]){dual_play=public_play=adaptive_play=legacy_mode=0;}
    if(adaptive_play&&(public_play||legacy_mode)){
        logmsg("ADAPT config conflict: remove public parallel and legacy markers before adaptive playback");goto done;
    }
    parallel_play=public_play||adaptive_play;
    seq_enabled=!parallel_play&&!legacy_mode;
    seq_requests=seq_blocks=seq_cancelled=seq_failed=0;logmsg("SEQ enabled=%d (one connection, bounded 2-4 MiB ranges)",seq_enabled);
    parallel_width=parallel_play?2:1;parallel_locked=dual_play;parallel_prior=0;parallel_batches=parallel_blocks=0;atomic_store(&parallel_denied,0);
    if(catalogue_selected_url[0]){snprintf(url,sizeof url,"%s",catalogue_selected_url);logmsg("Using catalogue-selected HTTPS URL (not logged)");}
    else if(public_play){snprintf(url,sizeof url,"%s",PARALLEL_URL);logmsg("PLAYPAR public reference playback; custom URL ignored; fixed_dual=%d",dual_play);}
    else if(load_url_path(URL_FILE,1)<0){logmsg("Invalid direct_mp4_url.txt: expected one HTTPS URL");goto done;}
    if(adaptive_play)logmsg("ADAPT custom HTTPS playback enabled; initial_width=2 max_width=4; opt-in authorised concurrent ranges only");
    aw_native_loading("Connecting...","Checking video availability");SDL_RenderPresent(ren);
    if(probe()<0)goto done;
    aw_native_loading("Buffering video...","Preparing playback");SDL_RenderPresent(ren);
    log_mp4_layout();
    FILE *sync_config=fopen(SYNC_FILE,"r");int sync_mode=sync_config!=NULL;if(sync_config)fclose(sync_config);
    unsigned warmed=warm_cache(atomic_load(&last_get_kib),sync_mode);
    if(!warmed)goto done;
    parallel_prior=atomic_load(&last_get_kib);
    if(adaptive_play)logmsg("ADAPT baseline_KiB/s=%.1f min_gain=10%%",parallel_prior);
    inspect_cached_metadata();
    logmsg("Prebuffer ready: blocks=%u block_bytes=%u cache_bytes=%u",warmed,(unsigned)CACHE,(unsigned)(CACHE*CACHE_SLOTS));
    }
    aw_native_loading("Opening MP4...","Preparing video and audio");SDL_RenderPresent(ren);
    logmsg("DIRECT MP4 START");
    SceAvPlayerInitData init={0};init.memoryReplacement.allocate=alloc_mem;init.memoryReplacement.deallocate=free_mem;init.memoryReplacement.allocateTexture=alloc_frame;init.memoryReplacement.deallocateTexture=free_frame;
    if(local_mode!=1){init.fileReplacement.objectPointer=&context_tag;init.fileReplacement.open=open_remote;init.fileReplacement.close=close_remote;init.fileReplacement.readOffset=read_diagnostic;init.fileReplacement.size=size_remote;}
    init.eventReplacement.objectPointer=&context_tag;init.eventReplacement.eventCallback=event_remote;
    init.basePriority=0x60;init.numOutputVideoFrameBuffers=2;init.autoStart=1;
    player=sceAvPlayerInit(&init);
    uint32_t init_result=(uint32_t)player;
    logmsg("Init %08x (handle check v2)",(unsigned)init_result);
    /* Vita may return a high-bit-set address as its signed int handle.
       Reject null, -1, and the documented AvPlayer error-code family. */
    if(init_result==0 || init_result==UINT32_MAX ||
       (init_result & 0xffff0000u)==0x806a0000u){
        logmsg("Init failed: %08x",(unsigned)init_result);goto done;
    }
    have=1;
    logmsg("Calling AddSource");
    int rc=sceAvPlayerAddSource(player,local_mode==1?local_path:"test.mp4");logmsg("AddSource %08x",(unsigned)rc);if(rc<0)goto done;
    sceAvPlayerSetLooping(player,0);atomic_store(&running,1);
    tid=sceKernelCreateThread("st_audio",audio_thread,0x10000100,0x10000,0,0,NULL);
    if(tid>=0 && sceKernelStartThread(tid,0,NULL)<0){sceKernelDeleteThread(tid);tid=-1;}
    logmsg("Audio thread %d",tid);
    SceCtrlData initial_pad={0};sceCtrlPeekBufferPositive(0,&initial_pad,1);previous_buttons=initial_pad.buttons;
    Uint32 last=SDL_GetTicks(), start=last, last_video=last, buffer_tick=last;
    int last_audio=0, upload_failures=0, render_failures=0, rejected=0;
    Uint32 inactive_since=0;
    for(;;){
        Uint32 tick=SDL_GetTicks();
        unsigned touch_buttons=0;int absolute_requested=0,mark_row=-1,touch_skip=0;
        SDL_Event e;while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT){touch_buttons|=SCE_CTRL_CIRCLE;continue;}
            if(e.type!=SDL_FINGERDOWN&&e.type!=SDL_FINGERMOTION&&e.type!=SDL_FINGERUP)continue;
            if(e.tfinger.touchId!=aw_native_front_touch())continue;
            float x=e.tfinger.x*960.0f,y=e.tfinger.y*544.0f;
            int visible=overlay||atomic_load(&paused);
            if(e.type==SDL_FINGERDOWN&&!touch_down){
                touch_down=1;finger=e.tfinger.fingerId;touch_x=x;touch_y=y;touch_moved=0;
                touch_drag=!ui.mark_open&&visible&&frames&&duration&&x>=24&&x<=936&&y>=452&&y<=500;
            }else if(!touch_down||e.tfinger.fingerId!=finger)continue;
            if(touch_drag){
                float f=(x-40.0f)/880.0f;if(f<0)f=0;if(f>1)f=1;
                preview_ms=(uint64_t)(f*(double)duration);
                uint64_t cap=duration>1000?duration-1000:0;if(preview_ms>cap)preview_ms=cap;
                overlay=1;overlay_tick=tick;
            }else if(x-touch_x>14||touch_x-x>14||y-touch_y>14||touch_y-y>14)touch_moved=1;
            if(e.type==SDL_FINGERUP){
                if(touch_drag){requested_ms=preview_ms;absolute_requested=1;}
                else if(!touch_moved){
                    if(ui.mark_open){
                        if(touch_x>=262&&touch_x<698&&touch_y>=172&&touch_y<384){int row=(int)(touch_y-172)/53;if(row<4&&((int)(touch_y-172)%53)<47)mark_row=row;}
                        else touch_buttons|=SCE_CTRL_CIRCLE;
                    }else if(ui.skip_kind>=0&&touch_x>=722&&touch_x<=940&&touch_y>=378&&touch_y<=426)touch_skip=1;
                    else if(visible&&touch_x<70&&touch_y<70)touch_buttons|=SCE_CTRL_CIRCLE;
                    else if(visible&&touch_y>=246&&touch_y<=298&&touch_x>=224&&touch_x<=276)touch_buttons|=SCE_CTRL_LTRIGGER;
                    else if(visible&&touch_y>=246&&touch_y<=298&&touch_x>=684&&touch_x<=736)touch_buttons|=SCE_CTRL_RTRIGGER;
                    else if(visible&&touch_y>=230&&touch_y<=314&&touch_x>=438&&touch_x<=522)touch_buttons|=SCE_CTRL_CROSS;
                    else if(visible&&touch_y>=240&&touch_y<=304&&touch_x>=328&&touch_x<=392)touch_buttons|=SCE_CTRL_LEFT;
                    else if(visible&&touch_y>=240&&touch_y<=304&&touch_x>=568&&touch_x<=632)touch_buttons|=SCE_CTRL_RIGHT;
                    else{
                        int side=touch_x<320?-1:touch_x>640?1:0;
                        if(side&&side==tap_side&&tick-tap_tick<350u){touch_buttons|=side<0?SCE_CTRL_LEFT:SCE_CTRL_RIGHT;tap_side=0;}
                        else{overlay=!overlay;overlay_tick=tick;tap_side=side;tap_tick=tick;}
                    }
                }
                touch_down=touch_drag=0;
            }
        }
        SceCtrlData pad={0};int pad_valid=sceCtrlPeekBufferPositive(0,&pad,1)>0;
        unsigned pressed=touch_buttons;
        if(pad_valid){pressed|=pad.buttons&~previous_buttons;previous_buttons=pad.buttons;}
        if(!marks_loaded&&duration&&ui.can_mark){aw_marks_load(mark_path,duration,ui.marks);marks_loaded=1;}
        if(ui.mark_open){
            if(pressed&(SCE_CTRL_CIRCLE|SCE_CTRL_SQUARE)){ui.mark_open=0;}
            else{
                if((pressed&SCE_CTRL_UP)&&ui.mark_selected>0)ui.mark_selected--;
                if((pressed&SCE_CTRL_DOWN)&&ui.mark_selected<3)ui.mark_selected++;
                if(mark_row>=0)ui.mark_selected=mark_row;
                if(mark_row>=0||(pressed&SCE_CTRL_CROSS)){
                    int64_t old[3];memcpy(old,ui.marks,sizeof old);
                    if(aw_marks_set(ui.marks,ui.mark_selected,ui.mark_at,duration)&&aw_marks_save(mark_path,duration,ui.marks)){
                        marks_used|=ui.mark_selected==2?2:ui.mark_selected==3?3:1;
                        notice="MARK SAVED";logmsg("MARK saved row=%d at=%llu",ui.mark_selected,(unsigned long long)ui.mark_at);
                    }else{memcpy(ui.marks,old,sizeof old);notice="MARK NOT SAVED";}
                    notice_tick=tick;ui.mark_open=0;
                }
            }
            pressed=0;absolute_requested=0;touch_skip=0;overlay=1;overlay_tick=tick;
        }else if((pressed&SCE_CTRL_SQUARE)&&ui.can_mark&&frames&&duration&&!pending_control&&!seek_pending_frame){
            ui.mark_open=1;ui.mark_selected=0;ui.mark_at=sceAvPlayerCurrentTime(player);if(ui.mark_at>=duration)ui.mark_at=duration-1;
            pressed=0;absolute_requested=0;overlay=1;overlay_tick=tick;
        }
        if(!ui.mark_open&&mark_row<0){
            int vdir=pad_valid&&((pad.buttons&SCE_CTRL_UP)!=0)!=((pad.buttons&SCE_CTRL_DOWN)!=0)?((pad.buttons&SCE_CTRL_UP)?1:-1):0;
            if(vdir&&(vdir!=volume_dir||tick-volume_repeat>=220u)){
                int v=atomic_load(&online_volume)+vdir;if(v<0)v=0;if(v>10)v=10;atomic_store(&online_volume,v);
                volume_repeat=volume_tick=tick;ui.show_volume=1;overlay=1;overlay_tick=tick;
            }volume_dir=vdir;
        }else volume_dir=0;
        if(!ui.mark_open&&!(pressed&SCE_CTRL_CIRCLE)&&frames&&!pending_control&&!seek_pending_frame){
            int step=((pressed&SCE_CTRL_LTRIGGER)!=0)==((pressed&SCE_CTRL_RTRIGGER)!=0)?0:((pressed&SCE_CTRL_LTRIGGER)?-1:1);
            if(step&&cat_step_available(catalogue_play_ep,step)){catalogue_switch=step;logmsg("EPISODE switch direction=%d",step);break;}
        }
        /* A touch or discrete control owns the input until the stick is centred.
           Preview only while the normal seek path is eligible. */
        int settling=seek_confirmed&&(tick-seek_settled_at<2000u ||
                          (frames<settle_frames&&tick-seek_settled_at<5000u));
        int analog_ready=frames&&duration&&!atomic_load(&paused)&&
                         !pending_control&&!seek_pending_frame&&!settling&&
                         !touch_down&&!absolute_requested&&!pressed&&!ui.mark_open;
        if(!analog_ready)aw_analog_cancel(&analog);
        else if(pad_valid){
            int was_active=analog.active;
            if(aw_analog_update(&analog,pad.lx,tick,position,duration,1)){
                requested_ms=analog.target;absolute_requested=1;
                logmsg("ANALOG commit target=%llu",(unsigned long long)requested_ms);
            }else if(analog.active&&!was_active){
                logmsg("ANALOG preview start=%llu",(unsigned long long)analog.target);
            }
            if(analog.active||absolute_requested){overlay=1;overlay_tick=tick;}
        }
        if(pressed&SCE_CTRL_CIRCLE){logmsg("Stopped by user");break;}
        ui.skip_kind=-1;
        if(resume_state==1&&frames>=48&&duration&&!pressed&&!touch_down&&!analog.active&&!absolute_requested&&!ui.mark_open&&!pending_control&&!seek_pending_frame&&!settling&&!atomic_load(&paused)){
            uint64_t target=aw_history_resume(&cat_resume_record,duration);
            if(target){requested_ms=target;absolute_requested=1;resume_state=2;logmsg("HISTORY resume target=%llu",(unsigned long long)target);}
            else{resume_state=3;notice="SAVED TIME UNAVAILABLE";notice_tick=tick;logmsg("HISTORY resume duration or position mismatch");}
        }
        if(resume_state!=1&&resume_state!=2&&marks_loaded&&mark_mode!=2&&!ui.mark_open&&frames&&duration&&!pending_control&&!seek_pending_frame&&!settling&&!atomic_load(&paused)&&!touch_down&&!analog.active&&!absolute_requested){
            int section=aw_marks_section(ui.marks,position,duration,marks_used);
            if(section>=0&&mark_mode==1)ui.skip_kind=section;
            int do_skip=section>=0&&((mark_mode==0&&!pressed)||(mark_mode==1&&(touch_skip||(pressed&SCE_CTRL_CROSS))));
            if(do_skip){marks_used|=1u<<section;pressed=0;
                if(section==1){success=1;history_outro=1;logmsg("MARK outro skipped");break;}
                requested_ms=(uint64_t)ui.marks[1];absolute_requested=1;logmsg("MARK intro skip target=%llu",(unsigned long long)requested_ms);
            }
        }
        if(atomic_load(&parallel_denied)){logmsg("Server denied request; ending playback");break;}
        if(pressed&SCE_CTRL_TRIANGLE){overlay=!overlay;overlay_tick=tick;}
        if(absolute_requested||(pressed&(SCE_CTRL_CROSS|SCE_CTRL_LEFT|SCE_CTRL_RIGHT))){
            overlay=1;overlay_tick=tick;
            logmsg("Control press=%08x paused=%d pending=%d frames=%d duration=%llu",pressed,atomic_load(&paused),pending_control,frames,(unsigned long long)duration);
            if(pending_control||seek_pending_frame){notice="CONTROL BUSY";notice_tick=tick;}
            else if(!frames){notice="CONTROL NOT READY";notice_tick=tick;}
            else if(pressed&SCE_CTRL_CROSS){pending_control=2;}
            else {
                overlay=1;
                if(atomic_load(&paused)||!duration){notice=atomic_load(&paused)?"RESUME BEFORE SEEKING":"SEEK NOT READY";notice_tick=tick;}
                else if(seek_confirmed && (tick-seek_settled_at<2000u || (frames<settle_frames && tick-seek_settled_at<5000u))){notice="SEEK SETTLING";notice_tick=tick;logmsg("Seek deferred: waiting for decoder settling frames=%d required=%d",frames,settle_frames);}
                else if(absolute_requested){absolute_ms=requested_ms;pending_control=4;}
                else if(!((pressed&SCE_CTRL_LEFT)&&(pressed&SCE_CTRL_RIGHT)))pending_control=(pressed&SCE_CTRL_LEFT)?-1:1;
            }
            if(pending_control&&!atomic_load(&control_gate)){
                control_tick=tick;atomic_store(&control_gate,1);
                if(pending_control!=2)atomic_store(&seek_quiesce,1);
                notice="CONTROL WAITING FOR AUDIO";notice_tick=tick;
                logmsg("Control queued=%d",pending_control);
            }
        }
        if(pending_control&&(pending_control==2||seek_network_idle())&&pthread_mutex_trylock(&audio_seek_lock)==0){
            int cmd=pending_control;pending_control=0;
            logmsg("Control lock acquired after %u ms",(unsigned)(SDL_GetTicks()-control_tick));
            if(cmd==2&&atomic_load(&paused)){
                int r=sceAvPlayerResume(player);
                if(r>=0)atomic_store(&paused,0);
                notice=r>=0?"RESUMED":"RESUME FAILED";
                logmsg("Resume rc=%08x",(unsigned)r);
            }else{
                /* NULL drains the hardware queue (not the MP4/network cache).
                   No new audio buffers are submitted while this gate is closed. */
                if(control_audio_port>=0){
                    Uint32 drain_start=SDL_GetTicks();
                    int ar=sceAudioOutOutput(control_audio_port,NULL);
                    logmsg("Audio drain rc=%08x ms=%u",(unsigned)ar,(unsigned)(SDL_GetTicks()-drain_start));
                }
                if(cmd==2){
                    int r=sceAvPlayerPause(player);
                    if(r>=0)atomic_store(&paused,1);
                    notice=r>=0?"PAUSED":"PAUSE FAILED";
                    logmsg("Pause rc=%08x",(unsigned)r);
                }else{
                    uint64_t from=sceAvPlayerCurrentTime(player);
                    if(cmd!=3){seek_ms=cmd==4?absolute_ms:seek_target(from,duration,cmd);seek_recovery=0;}
                    if(cmd==3||seek_ms!=from){
                        atomic_store(&seek_muted,1);atomic_store(&seek_audio_trace,0);seek_video_trace=0;
                        int r=issue_seek(seek_ms,cmd==3);
                        logmsg("Seek request from=%llu target=%llu rc=%08x recovery=%d",(unsigned long long)from,(unsigned long long)seek_ms,(unsigned)r,cmd==3);
                        if(r>=0){if(cmd!=3)seek_ok++;seek_pending_frame=1;seek_tick=SDL_GetTicks();notice="SEEK REQUEST ACCEPTED";}
                        else{seek_fail++;notice="SEEK REQUEST FAILED";
                            pthread_mutex_unlock(&audio_seek_lock);atomic_store(&control_gate,0);atomic_store(&seek_quiesce,0);
                            logmsg("SEEK command failed; ending test safely");break;}
                    }else{if(resume_state==2)resume_state=3;notice="SEEK AT LIMIT";logmsg("Seek at limit");}
                }
            }
            pthread_mutex_unlock(&audio_seek_lock);
            atomic_store(&control_gate,0);atomic_store(&seek_quiesce,0);
            last=SDL_GetTicks();last_video=last;notice_tick=last;ui_tick=0;
        }else if(pending_control&&tick-control_tick>CONTROL_TIMEOUT_MS){
            logmsg("Control lock timeout command=%d",pending_control);
            if(pending_control!=2){seek_fail++;break;}
            pending_control=0;atomic_store(&control_gate,0);atomic_store(&seek_quiesce,0);
            notice="CONTROL TIMEOUT";notice_tick=tick;last=tick;
        }
        tick=SDL_GetTicks();
        if(!pending_control&&frames && (tick-ui_tick>=250 || !ui_tick)){
            position=sceAvPlayerCurrentTime(player);
            if(!duration){duration=query_duration();if(duration){logmsg("Duration ms=%llu",(unsigned long long)duration);
                logmsg("Average file rate KiB/s=%.1f (not peak bitrate)",(double)total/1024.0/((double)duration/1000.0));}}
            ui_tick=tick;
        }
        if(seek_pending_frame && SDL_GetTicks()-seek_tick>SEEK_TIMEOUT_MS){
            seek_pending_frame=0;
            if(!seek_recovery){seek_recovery=1;pending_control=3;control_tick=SDL_GetTicks();atomic_store(&control_gate,1);atomic_store(&seek_quiesce,1);
                logmsg("SEEK timeout: queue one pause-jump-resume recovery");continue;}
            seek_fail++;notice="SEEK FRAME TIMEOUT";notice_tick=SDL_GetTicks();
            logmsg("Seek frame timeout target=%llu; ending test instead of frozen playback",(unsigned long long)seek_ms);
            break;
        }
        int uploaded=0;
        SceAvPlayerFrameInfo f={0};
        if(!pending_control&&!atomic_load(&paused)&&sceAvPlayerGetVideoData(player,&f)&&f.pData){
            int w=f.details.video.width,h=f.details.video.height;
            int decoded=atomic_fetch_add(&decoded_video,1)+1;
            last=SDL_GetTicks();last_video=last; /* Decoder progress, not texture success. */
            if(seek_pending_frame){
                uint64_t pts=f.timeStamp;
                uint64_t delta=pts>seek_ms?pts-seek_ms:seek_ms-pts;
                if(seek_video_trace++<12)logmsg("Seek video pts=%llu target=%llu delta=%llu",(unsigned long long)pts,(unsigned long long)seek_ms,(unsigned long long)delta);
                /* Keyframe-aligned seeks may land near rather than exactly on target. */
                if(wrong_seek_restart(seek_ms,pts,(uint32_t)(last-seek_tick))){
                    logmsg("Seek wrong restart target=%llu pts=%llu recovery_used=%d",(unsigned long long)seek_ms,(unsigned long long)pts,seek_recovery);
                    seek_pending_frame=0;
                    if(!seek_recovery){seek_recovery=1;pending_control=3;control_tick=SDL_GetTicks();atomic_store(&control_gate,1);atomic_store(&seek_quiesce,1);
                        logmsg("SEEK wrong restart: queue one pause-jump-resume recovery");continue;}
                    seek_fail++;break;
                }
                if(aw_seek_frame_acceptable(seek_ms,pts,resume_state==2)){
                    if(resume_state==2)logmsg("HISTORY resume confirmed target=%llu pts=%llu delta=%llu",(unsigned long long)seek_ms,(unsigned long long)pts,(unsigned long long)delta);
                    logmsg("Seek frame target=%llu pts=%llu ms=%u",(unsigned long long)seek_ms,(unsigned long long)pts,(unsigned)(last-seek_tick));
                    seek_pending_frame=0;if(resume_state==2)resume_state=3;seek_confirmed++;seek_settled_at=last;settle_frames=frames+24;atomic_store(&seek_muted,0);notice="SEEK FRAME RECEIVED";notice_tick=last;
                }
            }
            if(!seek_pending_frame){
            if(decoded==1)logmsg("First decoded video %dx%d (v4 limit 1920x1088)",w,h);
            /* Match the dimensions accepted by the existing local player. */
            if(w<=0||h<=0||w>1920||h>1088||(w&1)||(h&1)){
                if(++rejected<=3)logmsg("Rejected frame dimensions %dx%d",w,h);
            }else{
                if(!tex||tw!=w||th!=h){
                    SDL_Texture *fresh=SDL_CreateTexture(ren,SDL_PIXELFORMAT_NV12,SDL_TEXTUREACCESS_STREAMING,w,h);
                    if(fresh){if(tex)SDL_DestroyTexture(tex);tex=fresh;tw=w;th=h;
                        logmsg("Created NV12 texture %dx%d",w,h);}
                    else if(upload_failures<3)logmsg("CreateTexture %dx%d failed: %s",w,h,SDL_GetError());
                }
                int pitch=(w+15)&~15, ah=(h+15)&~15;
                int rc=(tex&&tw==w&&th==h)?SDL_UpdateNVTexture(tex,NULL,f.pData,pitch,f.pData+pitch*ah,pitch):-1;
                if(rc<0&&tex&&tw==w&&th==h){
                    if(upload_failures<3&&decoded<=3)logmsg("UpdateNVTexture failed: %s; trying lock",SDL_GetError());
                    void *pixels=NULL;int tp=0;
                    if(SDL_LockTexture(tex,NULL,&pixels,&tp)==0){
                        if(pixels&&tp>=w){
                            uint8_t *dst=pixels;
                            for(int y=0;y<h;y++)memcpy(dst+y*tp,f.pData+y*pitch,w);
                            dst+=tp*h;
                            for(int y=0;y<h/2;y++)memcpy(dst+y*tp,f.pData+pitch*ah+y*pitch,w);
                            rc=0;
                        }
                        SDL_UnlockTexture(tex);
                    }
                }
                if(rc==0)uploaded=1;
                else if(++upload_failures<=3)logmsg("Texture upload failed %dx%d: %s",w,h,SDL_GetError());
            }
            }
        }
        int audio=atomic_load(&decoded_audio);
        if(audio!=last_audio){last_audio=audio;last=SDL_GetTicks();}
        SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
        if(tex&&tw>0&&th>0){
            int dw=960,dh=960*th/tw;
            if(dh>544){dh=544;dw=544*tw/th;}
            SDL_Rect dst={(960-dw)/2,(544-dh)/2,dw,dh};
            if(SDL_RenderCopy(ren,tex,NULL,&dst)==0){
                if(uploaded){
                    Uint32 now=SDL_GetTicks();
                    if(!frames){
                        logmsg("First rendered video %dx%d at %u ms",tw,th,(unsigned)(now-start));
                        overlay_tick=now;if(!local_mode)start_ahead();
                    }
                    frames++;
                    if(catalogue_play_ep>0&&resume_state!=1&&resume_state!=2&&duration&&f.timeStamp<=duration){history_pos=f.timeStamp;history_dirty=1;}
                }
            }else if(++render_failures<=3)logmsg("RenderCopy failed: %s",SDL_GetError());
        }
        if(!frames)aw_native_loading("Opening MP4...","Circle: Back");
        if(!local_mode&&frames&&tick-buffer_tick>=5000u){buffer_tick=tick;log_buffer_snapshot(position,frames);}
        if(frames){
            tick=SDL_GetTicks();
            int is_paused=atomic_load(&paused);
            int busy=resume_state==2||pending_control||seek_pending_frame||(!is_paused&&SDL_GetTicks()-last_video>1500u);
            if(overlay&&!is_paused&&!touch_down&&!analog.active&&!busy&&!ui.mark_open&&tick-overlay_tick>=3000u)overlay=0;
            const char *message=(tick-notice_tick<2500u&&(!strcmp(notice,"RESUME BEFORE SEEKING")||!strcmp(notice,"SEEK SETTLING")||!strcmp(notice,"CONTROL BUSY")||!strcmp(notice,"MARK SAVED")||!strcmp(notice,"MARK NOT SAVED")||!strcmp(notice,"SAVED TIME UNAVAILABLE")))?notice:"";
            ui.volume=atomic_load(&online_volume);if(ui.show_volume&&tick-volume_tick>=1200u)ui.show_volume=0;
            aw_native_controls(catalogue_play_title,catalogue_play_subtitle,resume_state==2?cat_resume_record.position:touch_drag?preview_ms:analog.active?analog.target:position,duration,is_paused,overlay||is_paused||touch_drag||analog.active||ui.mark_open,busy,message,&ui);
        }
        SDL_RenderPresent(ren);
        if(history_dirty&&history_pos>=10000&&!pending_control&&!seek_pending_frame&&tick-history_tick>=30000u){
            cat_history_record(history_pos,duration,0);history_tick=tick;history_dirty=0;
        }
        if(!pending_control&&!atomic_load(&paused)){
            if((atomic_load(&decoded_video)>0||audio>0)&&!sceAvPlayerIsActive(player)){
                position=sceAvPlayerCurrentTime(player);
                success=frames>0 && atomic_load(&audio_frames)>0 && !seek_pending_frame && !seek_fail;
                logmsg("Player inactive; decoded video=%d rendered=%d audio=%d",atomic_load(&decoded_video),frames,audio);
                /* Use the same switch request as the shoulder button. Only
                   accept confirmed natural completion, never a generic exit. */
                if(catalogue_play_ep>0){
                    int ended=aw_auto_next_end(success, resume_state==1||resume_state==2,
                        history_pos,duration);
                    int next=cat_step_available(catalogue_play_ep,1);
                    if(ended&&next){catalogue_switch=1;logmsg("AUTO NEXT natural end episode=%d next=%d",catalogue_play_ep,catalogue_play_ep+1);}
                    else logmsg("AUTO NEXT not queued episode=%d ended=%d next=%d last_pts=%llu duration=%llu success=%d",catalogue_play_ep,ended,next,(unsigned long long)history_pos,(unsigned long long)duration,success);
                }
                break;
            }
            if(frames && !seek_pending_frame && SDL_GetTicks()-last_video>STALL_TIMEOUT_MS){
                logmsg("Video-only stall for %u ms; ending test even if audio progresses",(unsigned)STALL_TIMEOUT_MS);break;
            }
            /* Event 1 observed on previous failed startup; require sustained
               inactivity as corroboration, not an undocumented event alone. */
            if(!frames&&!audio&&!atomic_load(&decoded_video)&&atomic_load(&event1_count)&&!sceAvPlayerIsActive(player)){
                Uint32 now=SDL_GetTicks();if(!inactive_since)inactive_since=now;
                if(now-inactive_since>=5000u){logmsg("STARTUP stopped: event 1 and inactive for 5s without decoded frames; see FORMAT lines");break;}
            }else inactive_since=0;
            Uint32 limit=(!frames && !audio)?STARTUP_TIMEOUT_MS:STALL_TIMEOUT_MS;
            if(SDL_GetTicks()-last>limit){logmsg("No decoded audio or video progress for %u ms; startup=%d",(unsigned)limit,!frames&&!audio);break;}
        }
        SDL_Delay(5);
    }
    logmsg("Render diagnostics: rejected=%d upload_failures=%d render_failures=%d",rejected,upload_failures,render_failures);

done:
    /* Use the last rendered frame, not a speculative seek target or clock reset. */
    if(catalogue_play_ep>0&&resume_state!=1&&resume_state!=2&&duration){
        int finished=success&&(history_outro||(history_pos<=duration&&duration-history_pos<=5000));
        if(finished||history_dirty)cat_history_record(history_pos,duration,finished);
    }
    atomic_store(&running,0);atomic_store(&seek_quiesce,1);stop_ahead();if(tid>=0){sceKernelWaitThreadEnd(tid,NULL,NULL);sceKernelDeleteThread(tid);}
    if(have){sceAvPlayerStop(player);sceAvPlayerClose(player);}
    if(local_fd>=0){sceIoClose(local_fd);local_fd=-1;}
    logmsg("IO summary mode=%s callbacks=%u short_or_error=%u allocation_failures=%u event1=%u",mode_name(),atomic_load(&trace_calls),atomic_load(&short_reads),atomic_load(&alloc_failures),atomic_load(&event1_count));
    logmsg("Diagnostics: reads=%u decoded_video=%d decoded_audio=%d",reads,atomic_load(&decoded_video),atomic_load(&decoded_audio));
    logmsg("Finished: completed=%d video_frames=%d audio_frames=%d range_requests=%u bytes=%llu file_size=%llu",success,frames,atomic_load(&audio_frames),requests,(unsigned long long)transferred,(unsigned long long)total);
    logmsg("NET summary retries=%u new_connections=%u transfer_seconds=%.2f active_KiB/s=%.1f",retries,new_connections,network_seconds,network_seconds>0?(double)transferred/1024.0/network_seconds:0.0);
    logmsg("CACHE hits=%u misses=%u tail_hits=%u tail_fetches=%u (header pinned)",cache_hits,cache_misses,tail_hits,tail_fetches);
    logmsg("NET waste unvalidated_bytes=%llu discarded_valid_ahead_bytes=%llu",(unsigned long long)unvalidated_bytes,(unsigned long long)discarded_ahead_bytes);
    logmsg("AHEAD summary stored=%u consumed=%u cancelled_or_discarded=%u failed=%u",ahead_fetches,ahead_hits,ahead_cancelled,ahead_failed);
    logmsg("SEQ summary enabled=%d requests=%u blocks=%u cancelled=%u failed=%u",seq_enabled,seq_requests,seq_blocks,seq_cancelled,seq_failed);
    logmsg("PLAYPAR summary enabled=%d batches=%u blocks=%u next_width=%u denied=%d",parallel_play,parallel_batches,parallel_blocks,parallel_width,atomic_load(&parallel_denied));
    logmsg("Event counts: 3=%u 5=%u audio_errors=%u",atomic_load(&event3_count),atomic_load(&event5_count),atomic_load(&audio_errors));
    if(tex)SDL_DestroyTexture(tex);
    held_texture=NULL;held_w=held_h=0;
    if(http){curl_easy_cleanup(http);http=NULL;}
    if(cache_mem>=0){sceKernelFreeMemBlock(cache_mem);cache_mem=-1;blocks=NULL;}
    aw_native_release_text();
    logmsg("Seek summary accepted=%u confirmed=%u errors=%u pending=%d duration_ms=%llu last_position_ms=%llu",seek_ok,seek_confirmed,seek_fail,seek_pending_frame,(unsigned long long)duration,(unsigned long long)position);
    logmsg("DIRECT MP4 %s",success?(seek_ok?"ENDED AFTER SEEK (verify playback)":"PASS"):"FAILED OR STOPPED");
    return success;
}

#ifdef AW_NATIVE_HD
#include "hd_backend.h"
#include "webvtt.h"
#include "native_hd_ui.inc"
#endif
static int play_file(SDL_Renderer *ren){
#ifdef AW_NATIVE_HD
    if(catalogue_selected_url[0])return play_file_hd(ren);
    logmsg("Native online: no selected stream");return 0;
#else
    return play_file_legacy(ren);
#endif
}

int native_online_run(SDL_Window *win, SDL_Renderer *ren){
    remove(LOG);logmsg(AW_ONLINE_STAGE_LABEL);
    if(!win||!ren||prepare_ca()<0)return -1;
    local_mode=0;catalogue_selected_url[0]=0;catalogue_play_ep=0;catalogue_switch=0;
    int v=aw_native_initial_volume();atomic_store(&online_volume,v<0?0:v>10?10:v);
    SDL_BlendMode old_blend=SDL_BLENDMODE_BLEND;
    SDL_GetRenderDrawBlendMode(ren,&old_blend);
    SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);
    int rc=catalogue_browser(win,ren);
    if(http){curl_easy_cleanup(http);http=NULL;}
    catalogue_selected_url[0]=0;
    SDL_SetRenderDrawBlendMode(ren,old_blend);
    return rc;
}

#ifdef AW_NATIVE_HD
#include "sub_remote49.inc"
#else
#include "sub_manager49.h"
void aw49_remote_clear(void){}
int aw49_remote_search(SDL_Renderer *r,const char *q,Aw49Result *o,int n){return -1;}
int aw49_remote_tracks(SDL_Renderer *r,const char *s,int e,int d,Aw49Remote *o,int n){return -1;}
int aw49_remote_download(SDL_Renderer *r,int i,char **p,size_t *n){*p=NULL;*n=0;return 0;}
#endif
