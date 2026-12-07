#ifndef MP4_INFO_H
#define MP4_INFO_H
/* Bounded, read-only ISO BMFF inspection. No network or allocations here. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef int (*MiRead)(void *,uint64_t,void *,size_t);
typedef struct { MiRead read; void *ctx; uint64_t size; unsigned boxes; } MiReader;
typedef struct { char video[5],audio[5]; unsigned width,height,profile,level,chroma,depth,depth_c; uint64_t duration_ms; int avcc,sps; unsigned sps_count,sps_profile,sps_level,refs,mb_width,mb_height; int sps_limits,progressive; } MiInfo;
static uint32_t mi32(const uint8_t *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static uint64_t mi64(const uint8_t *p){return (uint64_t)mi32(p)<<32|mi32(p+4);}
static unsigned mi16(const uint8_t *p){return (unsigned)p[0]<<8|p[1];}
static int mi_read(MiReader *r,uint64_t p,void *out,size_t n){return p<=r->size && n<=r->size-p && r->read(r->ctx,p,out,n);}
typedef struct {uint64_t p,end;char type[5];} MiBox;
static int mi_box(MiReader *r,uint64_t p,uint64_t end,MiBox *b){uint8_t h[16];uint64_t n;unsigned hdr=8;
 if(++r->boxes>4096||p>end||end-p<8||!mi_read(r,p,h,8))return 0;
 n=mi32(h);if(n==1){if(end-p<16||!mi_read(r,p+8,h+8,8))return 0;n=mi64(h+8);hdr=16;}else if(!n)n=end-p;
 if(n<hdr||n>end-p)return 0;
 memcpy(b->type,h+4,4);b->type[4]=0;b->p=p+hdr;b->end=p+n;return 1;
}
typedef struct{uint8_t data[512];unsigned bits,pos;int bad;} MiBits;
static unsigned mi_bits(MiBits *b,unsigned n){unsigned v=0;if(n>32||n>b->bits-b->pos){b->bad=1;return 0;}while(n--){v=(v<<1)|((b->data[b->pos/8]>>(7-b->pos%8))&1);b->pos++;}return v;}
static unsigned mi_ue(MiBits *b){unsigned z=0;while(!mi_bits(b,1)){if(b->bad||++z>30){b->bad=1;return 0;}}return ((1u<<z)-1)+mi_bits(b,z);}
/* Read the SPS fields needed for a conservative higher-level trial. */
static void mi_scaling(MiBits *b,unsigned size){
 int last=8,next=8;
 for(unsigned j=0;j<size&&!b->bad;j++){
  if(next){unsigned u=mi_ue(b); int64_t d=(u&1)?(int64_t)(u+1)/2:-(int64_t)u/2; next=(int)((last+d+256)%256); if(next<0)next+=256;}
  if(next)last=next;
 }
}
static void mi_sps_limits(MiInfo *i,MiBits b,unsigned profile){
 if(profile==100){mi_bits(&b,1);if(mi_bits(&b,1))for(unsigned k=0;k<8&&!b.bad;k++)if(mi_bits(&b,1))mi_scaling(&b,k<6?16:64);}
 unsigned frame=mi_ue(&b),poc=mi_ue(&b);
 if(frame>12||poc>2)return;
 if(poc==0){if(mi_ue(&b)>12)return;}
 else if(poc==1){mi_bits(&b,1);mi_ue(&b);mi_ue(&b);unsigned n=mi_ue(&b);if(n>255)return;for(unsigned k=0;k<n&&!b.bad;k++)mi_ue(&b);}
 unsigned refs=mi_ue(&b);mi_bits(&b,1);unsigned w=mi_ue(&b),h=mi_ue(&b);unsigned prog=mi_bits(&b,1);
 if(b.bad||w>=120||h>=68||refs>16)return;
 i->refs=refs;i->mb_width=w+1;i->mb_height=(h+1)*(2-prog);i->progressive=prog;i->sps_limits=1;
}
/* Stage 3.9.6. New paths use original SPS and the existing decoder budgets.
 * These are guarded candidates, not a claim of universal format support. */
enum { MI_REJECT=0, MI_LEGACY=1, MI_HD_OLD=2, MI_HD_1080_EXT=3,
       MI_NATIVE_PUBLIC=4, MI_NATIVE_HD=5, MI_720_PUBLIC=6, MI_720_HD=7 };
static int mi_match_sps(const MiInfo *i){
 return i->sps_limits && i->sps_count==1 && i->progressive &&
        i->sps_profile==i->profile && i->sps_level==i->level &&
        i->mb_width==(i->width+15)/16 && i->mb_height==(i->height+15)/16;
}
static int mi_admit(const MiInfo *i){
 if((strcmp(i->video,"avc1")&&strcmp(i->video,"avc3")) || strcmp(i->audio,"mp4a") ||
    !i->avcc || !i->sps || i->chroma!=1 || i->depth!=8 || i->depth_c!=8 ||
    !(i->profile==66||i->profile==77||i->profile==100) ||
    !i->width || !i->height || i->width>1920 || i->height>1080 || !i->level) return MI_REJECT;
 int exact1080=i->width==1920&&i->height==1080;
 int exact720=i->width==1280&&i->height==720;
 int native=i->width==960&&i->height==544;
 /* Reject known failed reference counts even if a level tag was lowered. */
 if(i->sps_limits && ((exact1080&&i->refs>6)||(exact720&&i->refs>9)))return MI_REJECT;
 int matched=mi_match_sps(i);
 if(!strcmp(i->video,"avc1")&&matched&&i->profile==100){
   if(exact1080&&(i->level==50||i->level==51)&&i->refs<=6)return MI_HD_1080_EXT;
   if(native&&(i->level==40||i->level==41)&&i->refs<=16){
     if(i->refs>8)return MI_NATIVE_HD;
     if(i->level==41)return MI_NATIVE_PUBLIC;
   }
   if(exact720&&i->level==41&&i->refs<=9){
     return i->refs>5?MI_720_HD:MI_720_PUBLIC;
   }
 }
 /* Preserve Stage 3.9/3.9.1's normal admission, except explicit failure limits. */
 if(i->level<=40){
   if(i->sps_limits&&native&&i->refs>8)return MI_REJECT;
   return MI_LEGACY;
 }
 if((i->level==41||i->level==42||i->level==50)&&matched&&
    (i->width>1280||i->height>720)){
   unsigned mbs=i->mb_width*i->mb_height;
   if(mbs&&mbs<=8160&&i->refs<=4&&mbs*i->refs<=32768)return MI_HD_OLD;
 }
 /* Level 5.2 not enabled: one 3.9.2a test was manually flagged. */
 return MI_REJECT;
}
static int mi_force_hd(int policy){return policy==MI_NATIVE_HD||policy==MI_720_HD;}
static int mi_sps(MiInfo *i,const uint8_t *p,size_t n){MiBits b={0};unsigned z=0,j=0;if(n<4||(p[0]&31)!=7)return 0;
 for(size_t k=1;k<n&&j<sizeof b.data;k++){if(z>=2&&p[k]==3){z=0;continue;}b.data[j++]=p[k];z=p[k]==0?z+1:0;}
 b.bits=j*8;unsigned profile=mi_bits(&b,8);mi_bits(&b,8);unsigned level=mi_bits(&b,8);mi_ue(&b);
 unsigned c=1,d=0,dc=0;
 switch(profile){case 100:case 110:case 122:case 244:case 44:case 83:case 86:case 118:case 128:case 138:case 139:case 134:case 135:case 144:
 c=mi_ue(&b);if(c==3)mi_bits(&b,1);d=mi_ue(&b);dc=mi_ue(&b);break;
 case 66:case 77:case 88:break;default:return 0;}
 if(b.bad||c>3||d>6||dc>6)return 0;
 i->chroma=c;i->depth=d+8;i->depth_c=dc+8;i->sps=1;i->sps_profile=profile;i->sps_level=level;
 if((profile==66||profile==77||profile==100)&&c==1&&d==0&&dc==0)mi_sps_limits(i,b,profile);
 return 1;
}
static void mi_avcc(MiReader *r,MiBox b,MiInfo *i){uint8_t h[8],s[512];if(b.end-b.p<8||!mi_read(r,b.p,h,8)||h[0]!=1)return;
 i->avcc=1;i->sps_count=h[5]&31;i->profile=h[1];i->level=h[3];unsigned n=mi16(h+6);if((h[5]&31)&&n&&n<=b.end-b.p-8){size_t take=n<sizeof s?n:sizeof s;if(mi_read(r,b.p+8,s,take))mi_sps(i,s,take);}}
static void mi_walk(MiReader *r,uint64_t p,uint64_t end,MiInfo *i,unsigned depth){if(depth>7)return;MiBox b;
 while(p<end&&mi_box(r,p,end,&b)){p=b.end;
 if(!strcmp(b.type,"moov")||!strcmp(b.type,"trak")||!strcmp(b.type,"mdia")||!strcmp(b.type,"minf")||!strcmp(b.type,"stbl"))mi_walk(r,b.p,b.end,i,depth+1);
 else if(!strcmp(b.type,"mvhd")){uint8_t h[32];if(b.end-b.p<20||!mi_read(r,b.p,h,20))continue;uint64_t d;unsigned ts;if(h[0]==1){if(b.end-b.p<32||!mi_read(r,b.p,h,32))continue;ts=mi32(h+20);d=mi64(h+24);}else if(h[0]==0){ts=mi32(h+12);d=mi32(h+16);}else continue;if(ts&&d<=UINT64_MAX/1000)i->duration_ms=d*1000/ts;}
 else if(!strcmp(b.type,"stsd")){uint8_t h[8];if(b.end-b.p<8||!mi_read(r,b.p,h,8))continue;unsigned n=mi32(h+4);uint64_t q=b.p+8;MiBox e;
 for(unsigned k=0;k<n&&k<64&&mi_box(r,q,b.end,&e);k++){q=e.end;
 if(!strcmp(e.type,"avc1")||!strcmp(e.type,"avc3")||!strcmp(e.type,"hvc1")||!strcmp(e.type,"hev1")||!strcmp(e.type,"av01")||!strcmp(e.type,"vp09")||!strcmp(e.type,"mp4v")||!strcmp(e.type,"encv")){
 if(i->video[0]){continue;}
 memcpy(i->video,e.type,5);uint8_t v[28];if(e.end-e.p>=78&&mi_read(r,e.p,v,28)){i->width=mi16(v+24);i->height=mi16(v+26);uint64_t c=e.p+78;MiBox x;while(mi_box(r,c,e.end,&x)){c=x.end;if(!strcmp(x.type,"avcC")){mi_avcc(r,x,i);break;}}}}
 else if(!i->audio[0]&&(!strcmp(e.type,"mp4a")||!strcmp(e.type,"ac-3")||!strcmp(e.type,"ec-3")||!strcmp(e.type,"Opus")||!strcmp(e.type,"alac")||!strcmp(e.type,"enca")))memcpy(i->audio,e.type,5);
 }}
 }}
static MiInfo mi_inspect(MiRead read,void *ctx,uint64_t size){MiReader r={read,ctx,size,0};MiInfo i={0};mi_walk(&r,0,size,&i,0);return i;}
#endif
