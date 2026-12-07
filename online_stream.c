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
#include "online_stream.h"
#include <stdarg.h>
#include <malloc.h>

#define CACHE (256u*1024u)
#define LOG "ux0:data/aniwatch/logs/online_playback_test.log"
static pthread_mutex_t io_lock=PTHREAD_MUTEX_INITIALIZER, log_lock=PTHREAD_MUTEX_INITIALIZER;
static AwHost stream_host;
static char url[320];
static char playlist_id[33];
static int playlist_count=3;
/* Block zero is pinned; two LRU data blocks handle interleaved reads. */
#define CACHE_SLOTS 3
typedef struct { uint8_t data[CACHE]; uint64_t base, age; size_t n; } CacheSlot;
static CacheSlot blocks[CACHE_SLOTS];
static uint64_t cache_clock;
static unsigned cache_hits, cache_misses;
static void reset_cache(void) {
    for (int i=0;i<CACHE_SLOTS;i++) blocks[i].n=0;
    cache_clock=0;
}
static CacheSlot *find_block(uint64_t pos) {
    uint64_t start=pos-(pos%CACHE);
    for(int i=0;i<CACHE_SLOTS;i++) {
        CacheSlot *b=&blocks[i];
        if(b->n && b->base==start && pos-start<b->n) {
            b->age=++cache_clock; cache_hits++; return b;
        }
    }
    cache_misses++;
    return NULL;
}
static CacheSlot *choose_block(uint64_t start) {
    if(start==0) return &blocks[0];
    for(int i=1;i<CACHE_SLOTS;i++) if(!blocks[i].n) return &blocks[i];
    return blocks[1].age<=blocks[2].age?&blocks[1]:&blocks[2];
}
/* One decoder at a time. Prefetch only immutable HTTP data in a separate buffer. */
static struct {
    char url[320];
    uint8_t data[CACHE];
    uint64_t total;
    size_t n;
    int chunk, ok;
} next_data;
static SDL_Thread *prefetch_thread;
static int seed_ready;
/* SDL owns this texture; it survives AvPlayer teardown between chunks. */
static SDL_Texture *held_texture;
static int held_w, held_h;
static Uint32 last_presented;
static unsigned previous_buttons;
static uint64_t total;
static unsigned requests, reads, size_calls;
static int mode; /* 0 = byte count, 1 = zero status, 2 = native local */
static atomic_int decoded_video, decoded_audio;
static int context_tag;
static uint64_t transferred;
static SceAvPlayerHandle player;
static atomic_int running, paused, audio_frames;
static void logmsg(const char *fmt, ...) {
    pthread_mutex_lock(&log_lock);
    FILE *f=fopen(LOG,"a");
    if(f){va_list ap;va_start(ap,fmt);vfprintf(f,fmt,ap);va_end(ap);fputc('\n',f);fclose(f);}
    pthread_mutex_unlock(&log_lock);
}
static CURL *request_for(const char *target) {
    CURL *c=curl_easy_init(); if(!c)return NULL;
    if(!aw_curl_security(c,&stream_host)){curl_easy_cleanup(c);return NULL;}
    curl_easy_setopt(c,CURLOPT_URL,target);
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,5L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,12L);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c,CURLOPT_PROXY,"");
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
        if(!strncasecmp(line,"Content-Range: bytes ",21) && sscanf(line+21,"%llu-%llu/%llu",&a,&z,&t)==3){b->start=a;b->end=z;b->size=t;b->range_ok=1;}}
    return k;
}
/* A separate easy handle, no shared decoder state or active cache access. */
static int prefetch_worker(void *unused) {
    (void)unused;
    char range[64];
    snprintf(range,sizeof range,"0-%u",(unsigned)CACHE-1);
    CURL *c=request_for(next_data.url);
    if(!c){logmsg("PREFETCH %d curl init failed",next_data.chunk);return 0;}
    Buffer b={.cap=CACHE,.p=next_data.data};
    long status=0;
    Uint32 start=SDL_GetTicks();
    curl_easy_setopt(c,CURLOPT_RANGE,range);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
    curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,header);
    curl_easy_setopt(c,CURLOPT_HEADERDATA,&b);
    CURLcode rc=curl_easy_perform(c);
    curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_cleanup(c);
    uint64_t expected=b.size<CACHE?b.size:CACHE;
    if(rc==CURLE_OK && status==206 && b.range_ok && b.start==0 &&
       expected>0 && b.n==expected && b.end==expected-1){
        next_data.total=b.size;next_data.n=b.n;next_data.ok=1;
    }
    logmsg("PREFETCH %d %s curl=%d HTTP=%ld bytes=%u elapsed=%u ms",
        next_data.chunk,next_data.ok?"READY":"FAILED",(int)rc,status,
        (unsigned)b.n,(unsigned)(SDL_GetTicks()-start));
    return 0;
}
static void join_prefetch(void){
    if(prefetch_thread){
        Uint32 start=SDL_GetTicks();
        SDL_WaitThread(prefetch_thread,NULL);prefetch_thread=NULL;
        logmsg("PREFETCH join wait=%u ms",(unsigned)(SDL_GetTicks()-start));
    }
}
static int open_remote(void *p,const char *name) {
    (void)p;
    logmsg("Open callback: %s",name?name:"(null)");
    pthread_mutex_lock(&io_lock);
    if(seed_ready){
        seed_ready=0;
        logmsg("Using prefetched startup cache: %u bytes, size=%llu",(unsigned)blocks[0].n,(unsigned long long)total);
        pthread_mutex_unlock(&io_lock);return 0;
    }
    total=0;reset_cache();
    CURL *c=request(); int result=-1;
    if(c){curl_off_t length=-1;long status=0;
        curl_easy_setopt(c,CURLOPT_NOBODY,1L);
        CURLcode rc=curl_easy_perform(c);
        curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
        curl_easy_getinfo(c,CURLINFO_CONTENT_LENGTH_DOWNLOAD_T,&length);
        if(rc==CURLE_OK && status==200 && length>0){total=(uint64_t)length;result=0;}
        logmsg("HEAD curl=%d HTTP=%ld size=%lld",rc,status,(long long)length);
        curl_easy_cleanup(c);}
    pthread_mutex_unlock(&io_lock);return result;
}
static int close_remote(void *p){(void)p;logmsg("Close callback");return 0;}
static uint64_t size_remote(void *p){(void)p;pthread_mutex_lock(&io_lock);uint64_t n=total;if(++size_calls<=8)logmsg("Size callback: %llu",(unsigned long long)n);pthread_mutex_unlock(&io_lock);return n;}
static CacheSlot *fill_cache(uint64_t pos) {
    pos-=pos%CACHE;
    if(pos>=total) return NULL;
    CacheSlot *slot=choose_block(pos);
    size_t count=(total-pos<CACHE)?(size_t)(total-pos):CACHE;
    char range[80];snprintf(range,sizeof range,"%llu-%llu",(unsigned long long)pos,(unsigned long long)(pos+count-1));
    CURL *c=request();if(!c)return NULL;
    Buffer b={.cap=count,.p=slot->data};long status=0;slot->n=0;
    curl_easy_setopt(c,CURLOPT_RANGE,range);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
    curl_easy_setopt(c,CURLOPT_HEADERFUNCTION,header);curl_easy_setopt(c,CURLOPT_HEADERDATA,&b);
    CURLcode rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);curl_easy_cleanup(c);
    requests++;transferred+=b.n;
    logmsg("GET %s curl=%d HTTP=%ld bytes=%u",range,rc,status,(unsigned)b.n);
    if(rc!=CURLE_OK||status!=206||b.n!=count||!b.range_ok||b.start!=pos||b.end!=pos+count-1||b.size!=total){
        logmsg("Range rejected: header=%d start=%llu end=%llu size=%llu expected=%u",b.range_ok,(unsigned long long)b.start,(unsigned long long)b.end,(unsigned long long)b.size,(unsigned)count);return NULL;}
    slot->base=pos;slot->n=count;slot->age=++cache_clock;return slot;
}
static int read_remote(void *p,uint8_t *out,uint64_t pos,uint32_t len) {
    (void)p;pthread_mutex_lock(&io_lock);uint32_t done=0;
    uint64_t original=pos; unsigned call=++reads;
    if(call<=20)logmsg("Read #%u pos=%llu len=%u",call,(unsigned long long)pos,(unsigned)len);
    if(len && !out){pthread_mutex_unlock(&io_lock);return -1;}
    while(done<len && pos<total){
        CacheSlot *slot=find_block(pos);
        if(!slot) slot=fill_cache(pos);
        if(!slot) break;
        size_t off=(size_t)(pos-slot->base),n=slot->n-off;if(n>len-done)n=len-done;
        memcpy(out+done,slot->data+off,n);done+=n;pos+=n;
    }
    int result=done?(int)done:(pos>=total||len==0?0:-1);
    if(mode==1){ /* Experimental contract: zero on complete available read. */
        uint64_t available=original<total?total-original:0;
        uint32_t expected=available<len?(uint32_t)available:len;
        result=done==expected?0:-1;
    }
    if(call<=20||result<0)logmsg("Read #%u copied=%u return=%d",call,(unsigned)done,result);
    if(call==1 && done>=8)logmsg("First bytes: %02x %02x %02x %02x %02x %02x %02x %02x",out[0],out[1],out[2],out[3],out[4],out[5],out[6],out[7]);
    pthread_mutex_unlock(&io_lock);return result;
}
static void event_remote(void *p,int32_t event,int32_t source,void *data){(void)p;(void)data;logmsg("Player event=%08x source=%d",(unsigned)event,(int)source);}
static void *alloc_mem(void *a,uint32_t align,uint32_t size){(void)a;void *p=memalign(align<16?16:align,size);if(!p)logmsg("Alloc failed size=%u align=%u",(unsigned)size,(unsigned)align);return p;}
static void free_mem(void *a,void *p){(void)a;free(p);}
static void *alloc_frame(void *a,uint32_t align,uint32_t size){
    (void)a;(void)align;void *p=NULL;
    SceUID id=sceKernelAllocMemBlock("st_frame",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,(size+0x3ffff)&~0x3ffffu,NULL);
    if(id<0)id=sceKernelAllocMemBlock("st_frame",SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,(size+0xfffff)&~0xfffffu,NULL);
    if(id<0){logmsg("Frame alloc failed size=%u error=%08x",(unsigned)size,(unsigned)id);return NULL;}
    if(sceKernelGetMemBlockBase(id,&p)<0){sceKernelFreeMemBlock(id);return NULL;}return p;
}
static void free_frame(void *a,void *p){(void)a;if(p){SceUID id=sceKernelFindMemBlockByAddr(p,0);if(id>=0)sceKernelFreeMemBlock(id);}}
static int audio_thread(SceSize n,void *p){
    (void)n;(void)p;int port=-1;
    while(atomic_load(&running)){
        SceAvPlayerFrameInfo f={0};
        if(atomic_load(&paused)||!sceAvPlayerGetAudioData(player,&f)||!f.pData){sceKernelDelayThread(4000);continue;}
        if(atomic_fetch_add(&decoded_audio,1)==0)logmsg("First decoded audio rate=%u channels=%u size=%u",(unsigned)f.details.audio.sampleRate,(unsigned)f.details.audio.channelCount,(unsigned)f.details.audio.size);
        int ch=f.details.audio.channelCount,rate=f.details.audio.sampleRate;
        if(ch<1||ch>2||rate!=48000)continue;
        int samples=f.details.audio.size/(2*ch);
        if(samples<64||samples>65472)continue;
        if(port<0){port=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,samples,rate,ch==1?SCE_AUDIO_OUT_MODE_MONO:SCE_AUDIO_OUT_MODE_STEREO);logmsg("Audio port=%d samples=%d",port,samples);if(port<0){sceKernelDelayThread(10000);continue;}}
        if(sceAudioOutOutput(port,f.pData)>=0)atomic_fetch_add(&audio_frames,1);
    }
    if(port>=0)sceAudioOutReleasePort(port);
    return 0;
}
static int load_url(char *target,size_t cap,int chunk){
    int n=playlist_id[0]?snprintf(target,cap,"%s/play/%s/%d.mp4",stream_host.base,playlist_id,chunk):snprintf(target,cap,"%s/chunk/%d.mp4",stream_host.base,chunk);
    return n<0||(size_t)n>=cap?-1:0;
}
static void start_prefetch(int chunk){
    if(chunk>playlist_count || prefetch_thread)return;
    next_data.ok=0;next_data.total=0;next_data.n=0;next_data.chunk=chunk;
    if(load_url(next_data.url,sizeof next_data.url,chunk)<0)return;
    prefetch_thread=SDL_CreateThread(prefetch_worker,"next_chunk",NULL);
    if(!prefetch_thread)logmsg("PREFETCH thread failed: %s",SDL_GetError());
}
static int play_chunk(SDL_Renderer *ren, int chunk){
    int success=0, have=0, frames=0;
    SceUID tid=-1; SDL_Texture *tex=held_texture;
    int tw=held_w,th=held_h;
    total=transferred=0; reset_cache(); cache_hits=cache_misses=0; requests=reads=size_calls=0; seed_ready=0;
    atomic_store(&running,0); atomic_store(&paused,0);
    atomic_store(&decoded_video,0); atomic_store(&decoded_audio,0); atomic_store(&audio_frames,0);
    if(load_url(url,sizeof url,chunk)<0){logmsg("Invalid online_server.txt");return 0;}
    join_prefetch();
    if(next_data.ok && next_data.chunk==chunk && !strcmp(next_data.url,url)){
        total=next_data.total;blocks[0].n=next_data.n;blocks[0].base=0;blocks[0].age=++cache_clock;
        memcpy(blocks[0].data,next_data.data,blocks[0].n);seed_ready=1;
    }
    next_data.ok=0;
    logmsg("CHUNK %d START %s",chunk,url);
    SceAvPlayerInitData init={0};init.memoryReplacement.allocate=alloc_mem;init.memoryReplacement.deallocate=free_mem;init.memoryReplacement.allocateTexture=alloc_frame;init.memoryReplacement.deallocateTexture=free_frame;
    {init.fileReplacement.objectPointer=&context_tag;init.fileReplacement.open=open_remote;init.fileReplacement.close=close_remote;init.fileReplacement.readOffset=read_remote;init.fileReplacement.size=size_remote;}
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
    int rc=sceAvPlayerAddSource(player,"test.mp4");logmsg("AddSource %08x",(unsigned)rc);if(rc<0)goto done;
    sceAvPlayerSetLooping(player,0);atomic_store(&running,1);
    tid=sceKernelCreateThread("st_audio",audio_thread,0x10000100,0x10000,0,0,NULL);
    if(tid>=0 && sceKernelStartThread(tid,0,NULL)<0){sceKernelDeleteThread(tid);tid=-1;}
    logmsg("Audio thread %d",tid);
    Uint32 last=SDL_GetTicks(), start=last;
    int last_audio=0, upload_failures=0, render_failures=0, rejected=0;
    for(;;){
        SDL_Event e;while(SDL_PollEvent(&e)){}
        SceCtrlData pad={0};sceCtrlPeekBufferPositive(0,&pad,1);
        unsigned pressed=pad.buttons&~previous_buttons;previous_buttons=pad.buttons;
        if(pressed&SCE_CTRL_CIRCLE){logmsg("Stopped by user");break;}
        if(pressed&SCE_CTRL_CROSS){
            if(atomic_load(&paused)){sceAvPlayerResume(player);atomic_store(&paused,0);last=SDL_GetTicks();}
            else{atomic_store(&paused,1);sceAvPlayerPause(player);}
        }
        int uploaded=0;
        SceAvPlayerFrameInfo f={0};
        if(!atomic_load(&paused)&&sceAvPlayerGetVideoData(player,&f)&&f.pData){
            int w=f.details.video.width,h=f.details.video.height;
            int decoded=atomic_fetch_add(&decoded_video,1)+1;
            last=SDL_GetTicks(); /* Decoder progress, not texture success. */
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
                        if(chunk>1)logmsg("TRANSITION %d->%d frame gap=%u ms",chunk-1,chunk,(unsigned)(now-last_presented));
                        start_prefetch(chunk+1);
                    }
                    last_presented=now;frames++;
                }
            }else if(++render_failures<=3)logmsg("RenderCopy failed: %s",SDL_GetError());
        }
        SDL_RenderPresent(ren);
        if(!atomic_load(&paused)){
            if((atomic_load(&decoded_video)>0||audio>0)&&!sceAvPlayerIsActive(player)){
                success=frames>0 && atomic_load(&audio_frames)>0;logmsg("Player inactive; decoded video=%d rendered=%d audio=%d",atomic_load(&decoded_video),frames,audio);break;
            }
            if(SDL_GetTicks()-last>25000){logmsg("No decoded audio or video progress for 25 seconds");break;}
        }
        SDL_Delay(5);
    }
    logmsg("Render diagnostics: rejected=%d upload_failures=%d render_failures=%d",rejected,upload_failures,render_failures);

done:
    atomic_store(&running,0);if(tid>=0){sceKernelWaitThreadEnd(tid,NULL,NULL);sceKernelDeleteThread(tid);}
    if(have){sceAvPlayerStop(player);sceAvPlayerClose(player);}
    logmsg("Diagnostics: reads=%u decoded_video=%d decoded_audio=%d",reads,atomic_load(&decoded_video),atomic_load(&decoded_audio));
    logmsg("Finished: completed=%d video_frames=%d audio_frames=%d range_requests=%u bytes=%llu file_size=%llu",success,frames,atomic_load(&audio_frames),requests,(unsigned long long)transferred,(unsigned long long)total);
    logmsg("CACHE hits=%u misses=%u (header pinned)",cache_hits,cache_misses);
    held_texture=tex;held_w=tw;held_h=th;
    logmsg("CHUNK %d %s", chunk, success?"PASS":"FAILED OR STOPPED");
    return success;
}

static int run_playlist(SDL_Renderer *ren,const AwHost *host,const char *id,int chunks){
    if(!ren||!host||!aw_host_valid(host->base)||!aw_token_valid(host->token)) return 0;
    stream_host=*host;
    snprintf(playlist_id,sizeof playlist_id,"%s",id);playlist_count=chunks;
    remove(LOG);logmsg("Hosted Stage 9 playback; chunks=%d",chunks);
    mode=0;next_data.ok=0;last_presented=0;
    SceCtrlData pad={0};sceCtrlPeekBufferPositive(0,&pad,1);previous_buttons=pad.buttons;
    int count=0;
    for(int chunk=1;chunk<=chunks;chunk++){
        Uint32 start=SDL_GetTicks();
        if(!play_chunk(ren,chunk))break;
        count++;logmsg("CHUNK %d elapsed=%u ms",chunk,(unsigned)(SDL_GetTicks()-start));
    }
    join_prefetch();next_data.ok=0;
    if(held_texture){SDL_DestroyTexture(held_texture);held_texture=NULL;}
    held_w=held_h=0;last_presented=0;
    logmsg("PLAYLIST completed=%d/%d",count,chunks);
    return count;
}

int aw_stream_test(SDL_Renderer *ren,const AwHost *host){return run_playlist(ren,host,"",3);}
int aw_stream_playlist(SDL_Renderer *ren,const AwHost *host,const char *id,int chunks){
    if(!id||chunks<1||chunks>32)return 0;
    if(strcmp(id,"demo")&&(strlen(id)!=32||strspn(id,"0123456789abcdef")!=32))return 0;
    return run_playlist(ren,host,id,chunks);
}
