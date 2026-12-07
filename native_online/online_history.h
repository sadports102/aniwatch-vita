#ifndef AW_ONLINE_HISTORY_H
#define AW_ONLINE_HISTORY_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define AW_HISTORY_MAX 32
#define AW_HISTORY_VISIBLE 3
#define AW_HISTORY_PATH "ux0:data/aniwatch/video_info/online_history_v1.bin"
/* No playback URL, provider session or access token is persisted. */
typedef struct {
    uint32_t id,episode,dub,height,page,completed,next_available,year,episodes;
    uint64_t position,duration;
    char title[192],canonical[192],cover[512],banner[512];
} AwHistory;
typedef struct {uint32_t magic,count;AwHistory rows[AW_HISTORY_MAX];} AwHistoryFile;
static int aw_history_valid(const AwHistory *h){
    return h->id>0&&h->id<=INT32_MAX&&h->episode>0&&h->episode<100000&&h->page>0&&h->page<=100000&&h->dub<=1&&h->completed<=1&&h->next_available<=1&&h->year<=3000&&h->episodes<=INT32_MAX&&
    (h->height==360||h->height==480||h->height==720||h->height==1080)&&h->duration>0&&h->duration<=86400000ULL&&h->position<=h->duration&&
    h->title[0]&&memchr(h->title,0,sizeof h->title)&&memchr(h->canonical,0,sizeof h->canonical)&&memchr(h->cover,0,sizeof h->cover)&&memchr(h->banner,0,sizeof h->banner);
}
static int aw_history_read_one(const char *path,AwHistoryFile *h){
    FILE *f=fopen(path,"rb");if(!f)return 0;
    int ok=fread(h,1,sizeof *h,f)==sizeof *h&&fgetc(f)==EOF&&!ferror(f);fclose(f);
    if(!ok||h->magic!=0x41574831u||h->count>AW_HISTORY_MAX)return 0;
    for(unsigned i=0;i<h->count;i++)if(!aw_history_valid(&h->rows[i]))return 0;
    return 1;
}
static void aw_history_load(const char *path,AwHistoryFile *h){
    char bak[256];snprintf(bak,sizeof bak,"%s.bak",path);
    if(aw_history_read_one(path,h)||aw_history_read_one(bak,h))return;
    memset(h,0,sizeof *h);h->magic=0x41574831u;
}
static int aw_history_save(const char *path,const AwHistoryFile *h){
    char tmp[256],bak[256];if(snprintf(tmp,sizeof tmp,"%s.tmp",path)>=(int)sizeof tmp||snprintf(bak,sizeof bak,"%s.bak",path)>=(int)sizeof bak)return 0;
    FILE *f=fopen(tmp,"wb");if(!f)return 0;int ok=fwrite(h,1,sizeof *h,f)==sizeof *h;if(fclose(f)!=0)ok=0;
    if(!ok){remove(tmp);return 0;}if(rename(tmp,path)==0)return 1;
    remove(bak);if(rename(path,bak)!=0){remove(tmp);return 0;}
    if(rename(tmp,path)!=0){rename(bak,path);remove(tmp);return 0;}remove(bak);return 1;
}
/* One recent entry per show and language; newest first. */
static int aw_history_put(AwHistoryFile *h,const AwHistory *row){
    if(!aw_history_valid(row)||h->count>AW_HISTORY_MAX)return 0;
    unsigned n=0;for(;n<h->count;n++)if(h->rows[n].id==row->id&&h->rows[n].dub==row->dub)break;
    if(n==h->count&&h->count<AW_HISTORY_MAX)h->count++;
    if(n>=AW_HISTORY_MAX)n=AW_HISTORY_MAX-1;
    memmove(h->rows+1,h->rows,n*sizeof h->rows[0]);h->rows[0]=*row;return 1;
}
static uint64_t aw_history_resume(const AwHistory *h,uint64_t duration){
    if(!h||h->completed||h->position<10000||h->position>=duration||duration-h->position<5000)return 0;
    uint64_t delta=duration>h->duration?duration-h->duration:h->duration-duration;
    return delta<=2000?h->position:0;
}
#endif
