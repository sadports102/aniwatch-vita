#ifndef AW_MKV45A_H
#define AW_MKV45A_H
/* Conservative header gate for the experimental local Matroska path. No writes,
 * bounded EBML traversal, no allocations based on untrusted element lengths. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <limits.h>
typedef int (*AwMkvRead)(void *,uint64_t,void *,size_t); /* exact read, boolean */
typedef struct {AwMkvRead rd;void *ctx;unsigned steps;} AwMkvReader;
typedef struct {uint32_t id;uint64_t start,end;int unknown;} AwMkvElem;
typedef struct {unsigned w,h,refs,level,profile;uint64_t frame_ns;} AwMkvInfo;
static int awm_elem(AwMkvReader *r,uint64_t off,uint64_t end,AwMkvElem *e){
    unsigned char b[12]; if(off>=end||++r->steps>4096)return 0;
    size_t n=end-off<sizeof b?(size_t)(end-off):sizeof b;
    if(!r->rd(r->ctx,off,b,n)||!b[0])return 0;
    unsigned a=1;while(a<=4&&!(b[0]&(0x80u>>(a-1))))a++;
    if(a>4||a>=n||!b[a])return 0;
    unsigned z=1;while(z<=8&&!(b[a]&(0x80u>>(z-1))))z++;
    if(z>8||a+z>n)return 0;
    uint32_t id=0;for(unsigned i=0;i<a;i++)id=(id<<8)|b[i];
    uint64_t size=b[a]&(0xffu>>z);int unk=size==(0xffu>>z);
    for(unsigned i=1;i<z;i++){size=(size<<8)|b[a+i];unk=unk&&b[a+i]==255;}
    uint64_t start=off+a+z;if(!unk&&size>end-start)return 0;
    *e=(AwMkvElem){id,start,unk?end:start+size,unk};return 1;
}
static int awm_uint(AwMkvReader*r,AwMkvElem e,uint64_t *v){
    unsigned char b[8];uint64_t n=e.end-e.start;if(e.unknown||!n||n>8||!r->rd(r->ctx,e.start,b,(size_t)n))return 0;
    *v=0;for(unsigned i=0;i<n;i++)*v=(*v<<8)|b[i];return 1;
}
static int awm_text(AwMkvReader*r,AwMkvElem e,char*b,size_t cap){
    uint64_t n=e.end-e.start;if(e.unknown||n>=cap||!r->rd(r->ctx,e.start,b,(size_t)n))return 0;
    b[n]=0;return !memchr(b,0,(size_t)n);
}
typedef struct {unsigned char b[512];unsigned n,pos;int bad;} AwMkvBits;
static unsigned awm_bits(AwMkvBits*b,unsigned n){
    unsigned v=0;if(n>32||b->pos>b->n*8||n>b->n*8-b->pos){b->bad=1;return 0;}
    while(n--){v=(v<<1)|((b->b[b->pos/8]>>(7-b->pos%8))&1);b->pos++;}return v;
}
static unsigned awm_ue(AwMkvBits*b){unsigned n=0;while(!awm_bits(b,1)){if(b->bad||++n>24){b->bad=1;return 0;}}return ((1u<<n)-1)+awm_bits(b,n);}
static int awm_sps(const unsigned char*p,size_t n,AwMkvInfo*out){
    AwMkvBits b={{0},0,0,0};if(n<5||n>sizeof b.b||p[0]&0x80||(p[0]&31)!=7)return 0;
    unsigned zeros=0;for(size_t i=1;i<n;i++){if(zeros>=2&&p[i]==3){zeros=0;continue;}b.b[b.n++]=p[i];zeros=p[i]?0:zeros+1;}
    unsigned profile=awm_bits(&b,8);awm_bits(&b,8);unsigned level=awm_bits(&b,8);awm_ue(&b);
    if(profile==100){if(awm_ue(&b)!=1||awm_ue(&b)!=0||awm_ue(&b)!=0)return 0;awm_bits(&b,1);if(awm_bits(&b,1))return 0; /* custom scaling matrices deferred */}
    else if(profile!=66&&profile!=77)return 0;
    if(awm_ue(&b)>12)return 0;
    unsigned poc=awm_ue(&b);if(poc==0){if(awm_ue(&b)>12)return 0;}else if(poc!=2)return 0; /* POC type 1 deferred */
    unsigned refs=awm_ue(&b);awm_bits(&b,1);unsigned mw=awm_ue(&b)+1,mh=awm_ue(&b)+1;
    if(!awm_bits(&b,1)||b.bad||!mw||!mh||mw>120||mh>68||refs>16||!level||level>41)return 0;
    unsigned mbs=mw*mh;
    if(refs>32768u/mbs)return 0;
    *out=(AwMkvInfo){mw*16,mh*16,refs,level,profile,0};return 1;
}
static int awm_avcc(AwMkvReader*r,AwMkvElem e,AwMkvInfo*out){
    unsigned char b[4096];uint64_t n=e.end-e.start;
    if(e.unknown||n<9||n>sizeof b||!r->rd(r->ctx,e.start,b,(size_t)n)||b[0]!=1||(b[4]&3)!=3)return 0;
    unsigned count=b[5]&31;size_t off=6;if(!count)return 0;
    AwMkvInfo first={0};
    for(unsigned i=0;i<count;i++){if(off+2>n)return 0;size_t len=(b[off]<<8)|b[off+1];off+=2;
        AwMkvInfo t;if(len>n-off||!awm_sps(b+off,len,&t)||t.profile!=b[1]||t.level!=b[3])return 0;
        if(i&&(t.w!=first.w||t.h!=first.h||t.refs!=first.refs))return 0;
        first=t;off+=len;}
    if(off>=n||!b[off])return 0;
    count=b[off++];
    for(unsigned i=0;i<count;i++){if(off+2>n)return 0;size_t len=(b[off]<<8)|b[off+1];off+=2;if(!len||len>n-off||(b[off]&31)!=8)return 0;off+=len;}
    *out=first;return 1;
}
static int awm_track(AwMkvReader*r,AwMkvElem tr,AwMkvInfo*out,unsigned *video,unsigned *audio){
    uint64_t type=0,frame=0;char codec[64]={0};AwMkvElem priv={0};int encoded=0;
    for(uint64_t p=tr.start;p<tr.end;){AwMkvElem e;if(!awm_elem(r,p,tr.end,&e)||e.unknown)return 0;p=e.end;
        if(e.id==0x83){if(!awm_uint(r,e,&type))return 0;}
        else if(e.id==0x86){if(!awm_text(r,e,codec,sizeof codec))return 0;}
        else if(e.id==0x63a2)priv=e;
        else if(e.id==0x6d80)encoded=1;
        else if(e.id==0x23e383){if(!awm_uint(r,e,&frame))return 0;}}
    if(type==1){if(++*video!=1||encoded||strcmp(codec,"V_MPEG4/ISO/AVC")||!priv.id||!awm_avcc(r,priv,out))return 0;
        out->frame_ns=frame;
        if(frame&&(frame<16000000u||(out->h>720&&frame<32000000u)))return 0;
    }else if(type==2){unsigned char b[2];if(++*audio!=1||encoded||strcmp(codec,"A_AAC")||!priv.id||priv.end-priv.start<2||!r->rd(r->ctx,priv.start,b,2))return 0;
        unsigned object=b[0]>>3,rate=((b[0]&7)<<1)|(b[1]>>7),ch=(b[1]>>3)&15;
        if(object!=2||rate>=13||ch<1||ch>2)return 0; /* AAC-LC mono/stereo */
    }
    return 1;
}
static int aw_mkv45_inspect(AwMkvRead rd,void*ctx,uint64_t len,AwMkvInfo*out){
    AwMkvReader r={rd,ctx,0};AwMkvElem h,seg;unsigned video=0,audio=0;
    memset(out,0,sizeof *out);
    if(!awm_elem(&r,0,len,&h)||h.id!=0x1a45dfa3||h.unknown)return 0;
    int doc=0;for(uint64_t p=h.start;p<h.end;){AwMkvElem e;if(!awm_elem(&r,p,h.end,&e)||e.unknown)return 0;p=e.end;
        if(e.id==0x4282){char text[16];if(!awm_text(&r,e,text,sizeof text)||strcmp(text,"matroska"))return 0;doc=1;}}
    if(!doc||!awm_elem(&r,h.end,len,&seg)||seg.id!=0x18538067)return 0;
    for(uint64_t p=seg.start;p<seg.end;){AwMkvElem e;if(!awm_elem(&r,p,seg.end,&e)||e.unknown)return 0;p=e.end;
        if(e.id==0x1f43b675)return 0; /* Tracks must precede first Cluster */
        if(e.id==0x1654ae6b){for(uint64_t q=e.start;q<e.end;){AwMkvElem tr;if(!awm_elem(&r,q,e.end,&tr)||tr.unknown)return 0;q=tr.end;
            if(tr.id==0xae&&!awm_track(&r,tr,out,&video,&audio))return 0;}return video==1&&audio==1;}}
    return 0;
}
#endif
