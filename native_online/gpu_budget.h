#ifndef AW_GPU_BUDGET_H
#define AW_GPU_BUDGET_H
/* Stage 3.6c: leave CDRAM outside SDL's first texture-pool allocation.
 * Do not change the decoder or patch the kernel. */
#define AW_GPU_MIB (1024u*1024u)
static inline unsigned aw_gpu_reserve_size(unsigned free_bytes){
    const unsigned leave=28u*AW_GPU_MIB, cap=80u*AW_GPU_MIB;
    if(free_bytes<=leave)return 0;
    unsigned n=free_bytes-leave;
    if(n>cap)n=cap;
    return n&~(AW_GPU_MIB-1u);
}
#ifndef AW_GPU_BUDGET_HOST_TEST
#include <psp2/kernel/sysmem.h>
#include <SDL2/SDL.h>
#include <stdio.h>
#define AW_NATIVE_MEM_LOG "ux0:data/aniwatch/logs/native_stage396.log"
static inline unsigned aw_gpu_mem_log(const char *stage){
    SceKernelFreeMemorySizeInfo m={0};m.size=sizeof m;
    int rc=sceKernelGetFreeMemorySize(&m);
    FILE *f=fopen(AW_NATIVE_MEM_LOG,"a");
    if(f){fprintf(f,"MEM %s rc=0x%08x free_user=%u free_cdram=%u free_phycont=%u\n",stage,(unsigned)rc,(unsigned)m.size_user,(unsigned)m.size_cdram,(unsigned)m.size_phycont);fclose(f);}
    return rc>=0?(unsigned)m.size_cdram:0;
}
static inline SceUID aw_gpu_reserve(void){
    unsigned n=aw_gpu_reserve_size(aw_gpu_mem_log("before SDL renderer"));
    SceUID uid=-1;
    while(n>=4u*AW_GPU_MIB){
        uid=sceKernelAllocMemBlock("aw_decoder_headroom",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,n,NULL);
        if(uid>=0)break;
        if(n<4u*AW_GPU_MIB)break;
        n-=4u*AW_GPU_MIB;
    }
    FILE *f=fopen(AW_NATIVE_MEM_LOG,"a");
    if(f){fprintf(f,"SDL headroom reserve=%u uid=0x%08x\n",uid>=0?n:0,(unsigned)uid);fclose(f);}
    return uid;
}
static inline void aw_gpu_warm_pool(SDL_Renderer *r,SceUID uid){
    /* Force SDL's lazy pool allocation while the temporary block is held. */
    SDL_Texture *t=r?SDL_CreateTexture(r,SDL_PIXELFORMAT_ABGR8888,SDL_TEXTUREACCESS_STATIC,16,16):NULL;
    FILE *f=fopen(AW_NATIVE_MEM_LOG,"a");
    if(f){fprintf(f,"SDL pool warm=%d%s%s\n",t!=NULL,t?"":" error=",t?"":SDL_GetError());fclose(f);}
    if(t)SDL_DestroyTexture(t);
    aw_gpu_mem_log("SDL pool warmed (reservation held)");
    if(uid>=0){int rc=sceKernelFreeMemBlock(uid);f=fopen(AW_NATIVE_MEM_LOG,"a");if(f){fprintf(f,"SDL reservation release rc=0x%08x\n",(unsigned)rc);fclose(f);}}
    aw_gpu_mem_log("SDL pool warmed (reservation released)");
}
#endif
#endif
