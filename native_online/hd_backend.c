/* Experimental SDL adapter. SDL is the sole display owner. */
#define ANIWATCH_NATIVE_EXPERIMENT 1
#define ANIWATCH_HD_PIPELINE 1
#include "hd4910h/transport.inc"
#include "hd_backend.h"
#include "tsplayer.h"
#include <psp2/gxm.h>
#include <psp2/power.h>
#include <psp2/kernel/dmac.h>
#include "frame_upload.h"
#include "gpu_budget.h"
#include "codec_stats.h"
#include "mkv45a.h"
#include <strings.h>

int _newlib_heap_size_user = 96 * 1024 * 1024;
static atomic_int hd_cancel, app_volume=10;
static int app_started, app_ahead, app_poisoned;
static int app_policy;
static int app_local_mkv;
static atomic_int app_force_hd;
/* Do not set or restore clock frequencies; respect the current system/plugin clock. */
int aw_hd_force_internal(int w,int h,int refs){
    int mode=atomic_load(&app_force_hd);
    return (mode==MI_NATIVE_HD&&w==960&&h==544&&refs>8&&refs<=16)||
           (mode==MI_720_HD&&w==1280&&h==720&&refs>5&&refs<=9);
}
static SceUID app_cache=-1;
static SDL_Texture *app_frame;
static int app_tw,app_th,app_w,app_h;
static Uint32 app_fmt;
static unsigned app_uploaded;
static int app_first_frame_logged,app_error_logged;
static uint64_t app_duration;
static unsigned upload_count, dma_count, cpu_count, dma_fail, dma_disabled, force_cpu;
static uint64_t upload_ticks, wait_ticks, upload_max_ticks;
static unsigned long long elapsed_us(uint64_t ticks){
    uint64_t f=SDL_GetPerformanceFrequency();
    return f?(unsigned long long)((double)ticks*1000000.0/(double)f):0;
}
static void upload_report(void){
    if(upload_count)logmsg("RENDER upload frames=%u dma=%u cpu=%u dma_failed=%u avg_us=%llu max_us=%llu gpu_wait_avg_us=%llu",upload_count,dma_count,cpu_count,dma_fail,elapsed_us(upload_ticks/upload_count),elapsed_us(upload_max_ticks),elapsed_us(wait_ticks/upload_count));
}
#define HD_KEY "https://127.0.0.1/aniwatch-cache.mp4"
void plog(const char *fmt, ...) {
    pthread_mutex_lock(&log_lock);
    FILE *f=fopen(LOG,"a");
    if(f){va_list a;va_start(a,fmt);vfprintf(f,fmt,a);va_end(a);fputc('\n',f);fclose(f);}
    pthread_mutex_unlock(&log_lock);
}
void aw_hd_stop_failed(void){app_poisoned=1;}
void aw_hd_volume(int v){atomic_store(&app_volume,v<0?0:v>10?10:v);}
int aw_hd_audio_output(int port,const void *p){
    int v=atomic_load(&app_volume)*SCE_AUDIO_VOLUME_0DB/10;
    int stereo[2]={v,v};
    if(p)sceAudioOutSetVolume(port,SCE_AUDIO_VOLUME_FLAG_L_CH|SCE_AUDIO_VOLUME_FLAG_R_CH,stereo);
    return sceAudioOutOutput(port,p);
}
uint64_t aniwatch_native_size(void){return total;}
int aniwatch_native_read(uint64_t off,uint8_t *dst,size_t n){
    if(atomic_load(&hd_cancel)||n>INT_MAX)return -1;
    return local_mode==2?read_local(NULL,dst,off,(uint32_t)n):read_remote(NULL,dst,off,(uint32_t)n);
}
static int inspect_read(void *ctx,uint64_t off,void *dst,size_t n){
    (void)ctx;return n<=INT_MAX&&aniwatch_native_read(off,dst,n)==(int)n;
}
static void drop_texture(void){
    if(app_frame)SDL_DestroyTexture(app_frame);
    app_frame=NULL;app_tw=app_th=app_w=app_h=0;app_uploaded=0;
}
static int app_start(int ms){
    if(app_poisoned)return -1;
    atomic_store(&hd_cancel,0);atomic_store(&seek_quiesce,0);
    tsp_set_options(1,1080);tsp_set_via_server(0);
    aw_gpu_mem_log("before decoder start");
    int rc=tsp_start_vod(HD_KEY,ms);
    logmsg("Decoder start return=%d target_ms=%d",rc,ms);
    aw_gpu_mem_log("after decoder start request");
    if(rc<0)return -1;
    app_started=1;return 0;
}
static void app_stop(void){
    atomic_store(&hd_cancel,1);atomic_store(&seek_quiesce,1);
    atomic_fetch_add(&hd_generation,1);
    if(app_started){tsp_stop();app_started=0;}
}
void aw_hd_close(void){
    app_stop();drop_texture();upload_report();upload_count=0;
    if(app_ahead){stop_ahead();app_ahead=0;}
    if(!app_poisoned){app_policy=MI_REJECT;atomic_store(&app_force_hd,MI_REJECT);}
    if(app_poisoned){logmsg("Fatal stop timeout: retain allocations, no more native playback this session");return;}
    tsp_vod_cache_clear();
    if(http){curl_easy_cleanup(http);http=NULL;}
    if(app_cache>=0){sceKernelFreeMemBlock(app_cache);app_cache=-1;blocks=NULL;}
    if(local_fd>=0){sceIoClose(local_fd);local_fd=-1;}
    local_mode=0;app_local_mkv=0;total=app_duration=0;url[0]=0;
    aw_gpu_mem_log("after native close");
}
int aw_hd_open(const char *source){
    if(app_poisoned||app_started||app_cache>=0||local_fd>=0||!source||
       strncmp(source,"https://",8)||strlen(source)>=sizeof url)return -1;
    logmsg("--- Aniwatch 4.0 native SDL adapter / 4.9.10h ---");
    app_first_frame_logged=app_error_logged=0;
    app_policy=MI_REJECT;atomic_store(&app_force_hd,MI_REJECT);
    logmsg("CPU actual=%d MHz (unchanged)",scePowerGetArmClockFrequency());
    upload_count=dma_count=cpu_count=dma_fail=dma_disabled=force_cpu=0;
    upload_ticks=wait_ticks=upload_max_ticks=0;
    FILE *cpu_flag=fopen("ux0:data/aniwatch/system/online_cpu_upload.txt","r");
    if(cpu_flag){fclose(cpu_flag);force_cpu=1;}
    logmsg("RENDER upload mode=%s",force_cpu?"CPU diagnostic":"DMA preferred");
    aw_gpu_mem_log("native open entry");
    snprintf(url,sizeof url,"%s",source);
    void *mem=NULL;
    size_t size=(sizeof(CacheSlot)*CACHE_SLOTS+4095u)&~(size_t)4095u;
    app_cache=sceKernelAllocMemBlock("aw_hd_cache",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,size,NULL);
    if(app_cache<0||sceKernelGetMemBlockBase(app_cache,&mem)<0||!mem)goto fail;
    blocks=mem;reset_cache();local_mode=0;total=transferred=0;
    requests=reads=retries=new_connections=cache_hits=cache_misses=0;
    network_seconds=0;unvalidated_bytes=discarded_ahead_bytes=0;
    ahead_fetches=ahead_hits=ahead_cancelled=ahead_failed=0;
    seq_requests=seq_blocks=seq_cancelled=seq_failed=0;
    speculative=0;parallel_batches=parallel_blocks=0;parallel_width=1;
    atomic_store(&prefetch_stop,0);atomic_store(&seek_quiesce,0);
    atomic_store(&hd_cancel,0);atomic_store(&parallel_denied,0);
    atomic_store(&demand_block,0);atomic_store(&hd_pipeline_failed,0);
    atomic_store(&hd_buffering,0);atomic_store(&last_get_kib,0);
    atomic_store(&hd_peak_kib,0);atomic_store(&hd_valid_kib,0);
    atomic_store(&hd_two_batches,0);atomic_store(&hd_triple_completions,0);
    atomic_store(&hd_dual_duty,0);atomic_store(&hd_triple_duty,0);
    atomic_store(&hd_active_jobs,0);atomic_store(&hd_last_jobs,0);
    if(prepare_ca()<0||probe()<0)goto fail;
    log_mp4_layout();
    if(!warm_cache(atomic_load(&last_get_kib),0))goto fail;
    MiInfo info=mi_inspect(inspect_read,NULL,total);
    logmsg("FORMAT video=%s audio=%s size=%ux%u profile=%u level=%u chroma=%u depth=%u/%u avcc=%d sps=%d duration_ms=%llu",info.video,info.audio,info.width,info.height,info.profile,info.level,info.chroma,info.depth,info.depth_c,info.avcc,info.sps,(unsigned long long)info.duration_ms);
    aw_gpu_mem_log("after MP4 inspection");
    app_policy=mi_admit(&info);
    logmsg("FORMAT SPS limits=%d sps_count=%u sps_profile=%u sps_level=%u refs=%u mb=%ux%u progressive=%d policy=%d force_hd=%d",info.sps_limits,info.sps_count,info.sps_profile,info.sps_level,info.refs,info.mb_width,info.mb_height,info.progressive,app_policy,mi_force_hd(app_policy));
    aw_codec_record(&info,app_policy);
    if(app_policy==MI_REJECT){
        logmsg("FORMAT rejected reason=%s",aw_codec_reason(&info,app_policy));
        int identified=info.video[0]&&info.width&&info.height&&info.duration_ms&&info.audio[0]&&
          ((strcmp(info.video,"avc1")&&strcmp(info.video,"avc3"))||(info.avcc&&info.sps));
        aw_hd_close();return identified&&!app_poisoned?AW_HD_INCOMPATIBLE:-1;
    }
    atomic_store(&app_force_hd,mi_force_hd(app_policy)?app_policy:MI_REJECT);
    if(app_policy!=MI_LEGACY)logmsg("FORMAT guarded higher compatibility path: original headers and upstream decoder memory caps retained");
    app_duration=info.duration_ms;
    hd_target_kib=info.duration_ms?(unsigned)((double)total*1000.0/1024.0/info.duration_ms*1.15):763;
    hd_policy=(HdPolicy){.mode=HD_AUTO,.width=1};
    atomic_store(&hd_mode,HD_AUTO);hd_policy_set(&hd_policy,HD_AUTO);
    if(hd_target_kib&&atomic_load(&last_get_kib)<hd_target_kib){
        hd_policy.single_kib=atomic_load(&last_get_kib);hd_policy.width=2;
    }
    hd_observed_requests=requests;atomic_store(&hd_effective_width,1);
    parallel_play=dual_play=1;adaptive_play=0;seq_enabled=1;
    start_ahead();app_ahead=1;
    if(app_start(0)<0)goto fail;
    return 0;
fail:
    aw_hd_close();return -1;
}
/* Stage 4.4a: same decoder, synchronous read-only local file I/O.
 * No remote probe, TLS setup, network cache, or prefetch thread. */
int aw_hd_usable(void){return !app_poisoned;}
int aw_hd_open_local(const char *path){
    if(app_poisoned||app_started||app_cache>=0||local_fd>=0||!path)return -1;
    logmsg("LOCAL HD 4.4a open");
    app_first_frame_logged=app_error_logged=0;
    app_policy=MI_REJECT;atomic_store(&app_force_hd,MI_REJECT);
    upload_count=dma_count=cpu_count=dma_fail=dma_disabled=force_cpu=0;
    upload_ticks=wait_ticks=upload_max_ticks=0;
    local_mode=2;total=app_duration=0;reads=0;
    atomic_store(&hd_cancel,0);atomic_store(&seek_quiesce,0);
    atomic_store(&hd_buffering,0);atomic_store(&hd_pipeline_failed,0);
    atomic_store(&parallel_denied,0);atomic_store(&hd_effective_width,1);
    local_fd=sceIoOpen(path,SCE_O_RDONLY,0);
    if(local_fd<0)goto fail;
    SceOff size=sceIoLseek(local_fd,0,SCE_SEEK_END);
    if(size<=0)goto fail;
    total=(uint64_t)size;
    /* Matroska is enabled in the offline library. The pinned VOD reader
       sniffs container bytes from the existing virtual reader. */
    size_t pathlen=strlen(path);
    if(pathlen>=4&&!strcasecmp(path+pathlen-4,".mkv")){
        AwMkvInfo mk;
        if(!aw_mkv45_inspect(inspect_read,NULL,total,&mk)){
            logmsg("LOCAL MKV 4.5b header rejected: require progressive AVC 8-bit L<=4.1 and one AAC-LC mono/stereo track");
            aw_hd_close();return AW_HD_INCOMPATIBLE;
        }
        app_local_mkv=1;app_policy=MI_LEGACY;
        if(mk.w==960&&mk.h==544&&mk.refs>8&&mk.refs<=16)atomic_store(&app_force_hd,MI_NATIVE_HD);
        if(mk.w==1280&&mk.h==720&&mk.refs>5&&mk.refs<=9)atomic_store(&app_force_hd,MI_720_HD);
        logmsg("LOCAL MKV 4.5b admitted coded=%ux%u refs=%u level=%u frame_ns=%llu",mk.w,mk.h,mk.refs,mk.level,(unsigned long long)mk.frame_ns);
        if(app_start(0)<0)goto fail;
        return 0;
    }
    MiInfo info=mi_inspect(inspect_read,NULL,total);
    app_policy=mi_admit(&info);
    aw_codec_record(&info,app_policy);
    logmsg("LOCAL HD FORMAT size=%ux%u refs=%u level=%u policy=%d duration=%llu",info.width,info.height,info.refs,info.level,app_policy,(unsigned long long)info.duration_ms);
    if(app_policy==MI_REJECT||!info.duration_ms){aw_hd_close();return AW_HD_INCOMPATIBLE;}
    atomic_store(&app_force_hd,mi_force_hd(app_policy)?app_policy:MI_REJECT);
    app_duration=info.duration_ms;
    if(app_start(0)<0)goto fail;
    return 0;
fail:
    aw_hd_close();return -1;
}
int aw_hd_seek(uint64_t ms){
    if(!app_started||ms>INT_MAX)return -1;
    app_stop();drop_texture();atomic_store(&hd_buffering,0);
    logmsg("APP SEEK target=%llu",(unsigned long long)ms);
    return app_start((int)ms);
}
void aw_hd_pause(int on){if(app_started)tsp_pause(on);}
static unsigned cache_kib(void){
    if(pthread_mutex_trylock(&io_lock))return 0;
    uint64_t begin=cursor_end,end=begin;
    for(unsigned i=0;i<CACHE_SLOTS&&end<total;i++){
        CacheSlot *b=peek_block(end-end%CACHE);
        if(!b||b->base+b->n<=end)break;
        end=b->base+b->n;
    }
    pthread_mutex_unlock(&io_lock);
    return (unsigned)((end-begin)/1024);
}
/* Decoder slots are linear GXM textures. Copy only a newly presented picture
 * into an SDL texture so the existing renderer remains the only GPU owner.
 * This adapter adds a copy; verify throughput/memory on actual hardware. */
static int copy_frame(SDL_Renderer *r,vita2d_texture *tx,int w,int h){
    SceGxmTexture *g=&tx->gxm_tex;
    int cw=sceGxmTextureGetWidth(g),ch=sceGxmTextureGetHeight(g);
    unsigned fmt=sceGxmTextureGetFormat(g);
    const uint8_t *data=sceGxmTextureGetData(g);
    if(!data||cw<w||ch<h||cw>1920||ch>1088||w<=0||h<=0){logmsg("SDL frame invalid size=%dx%d storage=%dx%d format=0x%08x",w,h,cw,ch,fmt);return -1;}
    Uint32 sf;
    if(fmt==SCE_GXM_TEXTURE_FORMAT_A8B8G8R8)sf=SDL_PIXELFORMAT_ABGR8888;
    else if(fmt==SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC1)sf=SDL_PIXELFORMAT_IYUV;
    else {logmsg("SDL unsupported frame format=0x%08x",fmt);return -1;}
    int fresh=!app_frame||app_tw!=cw||app_th!=ch||app_fmt!=sf;
    if(fresh){
        drop_texture();
        app_frame=SDL_CreateTexture(r,sf,SDL_TEXTUREACCESS_STREAMING,cw,ch);
        if(!app_frame){logmsg("SDL frame creation: %s",SDL_GetError());aw_gpu_mem_log("SDL frame allocation failed");return -1;}
        app_tw=cw;app_th=ch;app_fmt=sf;
    }
    /* SDL GXM owns the destination. The previous submitted draw must finish
       before overwriting its single streaming texture. No decoder GPU slot
       is retained across tsp_frame calls. First upload uses SDL's normal
       path to initialise the YUV conversion profile. */
    uint64_t begin=SDL_GetPerformanceCounter();
    if(!fresh)sceGxmDisplayQueueFinish();
    uint64_t after_wait=SDL_GetPerformanceCounter();
    int rc=-1, used_dma=0;
    if(!fresh&&!force_cpu&&!dma_disabled){
        SDL_RendererInfo ri={0};int native=0;
        if(SDL_GetRendererInfo(r,&ri)==0&&ri.name&&!strcmp(ri.name,"VITA gxm")){
            for(unsigned i=0;i<ri.num_texture_formats;i++)if(ri.texture_formats[i]==sf)native=1;
        }
        if(native){
            void *dst=NULL;int pitch=0;
            if(SDL_LockTexture(app_frame,NULL,&dst,&pitch)==0){
                size_t n=aw_frame_upload_size(cw,ch,pitch,sf==SDL_PIXELFORMAT_IYUV);
                if(n&&dst){
                    int dr=sceDmacMemcpy(dst,data,(SceSize)n);
                    if(dr>=0){rc=0;used_dma=1;}
                    else{dma_fail++;dma_disabled=1;logmsg("RENDER DMA rejected rc=0x%08x; CPU fallback",(unsigned)dr);}
                }else{dma_disabled=1;logmsg("RENDER DMA layout mismatch pitch=%d storage=%dx%d; CPU fallback",pitch,cw,ch);}
                SDL_UnlockTexture(app_frame);
            }else{dma_disabled=1;logmsg("RENDER DMA lock failed: %s",SDL_GetError());}
        }else{dma_disabled=1;logmsg("RENDER DMA native texture unavailable; CPU fallback");}
    }
    if(!used_dma&&sf==SDL_PIXELFORMAT_IYUV){
        if((cw&1)||(ch&1))return -1;
        size_t y=(size_t)cw*ch;
        rc=SDL_UpdateYUVTexture(app_frame,NULL,data,cw,data+y,cw/2,data+y+y/4,cw/2);
    }else if(!used_dma)rc=SDL_UpdateTexture(app_frame,NULL,data,cw*4);
    if(rc<0){logmsg("SDL frame upload: %s",SDL_GetError());return -1;}
    uint64_t took=SDL_GetPerformanceCounter()-after_wait;
    upload_ticks+=took;wait_ticks+=after_wait-begin;upload_count++;
    if(took>upload_max_ticks)upload_max_ticks=took;
    if(used_dma)dma_count++;else cpu_count++;
    if(upload_count==1)logmsg("RENDER frame storage=%dx%d gxm=0x%08x SDL=%s",cw,ch,fmt,SDL_GetPixelFormatName(sf));
    if(upload_count%120u==0)upload_report();
    app_w=w;app_h=h;return 0;
}
int aw_hd_poll(SDL_Renderer *r,AwHdStatus *out){
    memset(out,0,sizeof *out);
    if(!app_started)return -1;
    const TspStatus *st=tsp_status();
    if(!st)return -1;
    /* The normal UI error/close path stops the trial, releases the decoder
     * and releases resources. Never continue after reported damaged pictures. */
    if((app_local_mkv||app_policy!=MI_LEGACY)&&(st->errors||st->damaged||st->audio_errors)){
        logmsg("COMPAT abort decoder_errors=%u damaged=%u audio_errors=%u shown=%u",(unsigned)st->errors,(unsigned)st->damaged,(unsigned)st->audio_errors,(unsigned)st->shown);
        out->error=1;return 0;
    }
    int w=0,h=0,pos=0,dur=0;
    vita2d_texture *tx=tsp_frame(&w,&h);
    if(tx&&st->shown!=app_uploaded){
        if(copy_frame(r,tx,w,h)<0)return -1;
        app_uploaded=st->shown;
        if(!app_first_frame_logged){app_first_frame_logged=1;logmsg("First SDL frame displayed size=%dx%d",w,h);aw_gpu_mem_log("first native frame uploaded");}
    }
    tsp_vod_pos(&pos,&dur);
    out->position=pos<0?0:(uint64_t)pos;out->duration=dur>0?(uint64_t)dur:app_duration;
    out->shown=app_uploaded;out->dropped=st->dropped;out->skipped=st->skipped;
    out->buffering=st->buffering;out->seekable=st->seekable;
    out->cache_kib=local_mode==2?0:cache_kib();out->width=local_mode==2?1:atomic_load(&hd_effective_width);
    out->ended=st->state==TSP_ENDED;out->error=st->state==TSP_ERROR||atomic_load(&hd_pipeline_failed)||atomic_load(&parallel_denied);
    if(out->error&&!app_error_logged){app_error_logged=1;logmsg("Native error state=%d decoder_errors=%u pipeline_failed=%d denied=%d",(int)st->state,(unsigned)st->errors,atomic_load(&hd_pipeline_failed),atomic_load(&parallel_denied));aw_gpu_mem_log("native playback error");}
    atomic_store(&hd_buffering,st->buffering&&!st->paused);
    return 0;
}
int aw_hd_draw(SDL_Renderer *r){
    if(!app_frame||app_w<=0||app_h<=0)return 0;
    int dw=960,dh=960*app_h/app_w;if(dh>544){dh=544;dw=544*app_w/app_h;}
    SDL_Rect src={0,0,app_w,app_h},dst={(960-dw)/2,(544-dh)/2,dw,dh};
    return SDL_RenderCopy(r,app_frame,&src,&dst)<0?-1:1;
}
