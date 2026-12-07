#ifndef AW_CHAPTERS42B_H
#define AW_CHAPTERS42B_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
/* Bounded ISO BMFF reader, reads Nero/FFmpeg chpl lists only, not samples.
 * All offsets are 64-bit; read callback must return 1 for a complete read. */
#define AW_CH42_MAX 128
typedef struct {uint64_t ms;char title[256];} AwChapter42;
typedef struct {int n;AwChapter42 ch[AW_CH42_MAX];} AwChapters42;
typedef int (*AwChRead42)(void *,uint64_t,void *,size_t);
static uint32_t aw_ch42_be32(const unsigned char *b){return (uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3];}
static uint64_t aw_ch42_be64(const unsigned char *b){return (uint64_t)aw_ch42_be32(b)<<32|aw_ch42_be32(b+4);}
static int aw_ch42_list(AwChRead42 read,void *ctx,uint64_t p,uint64_t end,AwChapters42 *out){
 unsigned char hdr[9],entry[9];if(end-p<5||!read(ctx,p,hdr,5)||hdr[0]>1)return 0;unsigned ver=hdr[0];p+=4;if(ver){if(end-p<5||!read(ctx,p,hdr,5))return 0;p+=4;}else if(!read(ctx,p,hdr+4,1))return 0;
 unsigned n=hdr[4];p++;if(!n||n>AW_CH42_MAX)return 0;uint64_t last=0;
 for(unsigned i=0;i<n;i++){if(end-p<9||!read(ctx,p,entry,9))return 0;p+=9;uint64_t ms=aw_ch42_be64(entry)/10000;unsigned len=entry[8];if(ms>86400000||(i&&ms<=last)||end-p<len)return 0;
  if(len&&!read(ctx,p,out->ch[i].title,len))return 0;out->ch[i].title[len]=0;for(unsigned j=0;j<len;j++)if((unsigned char)out->ch[i].title[j]<32)out->ch[i].title[j]=' ';p+=len;out->ch[i].ms=ms;last=ms;
 }
 out->n=(int)n;return 1;
}
static int aw_ch42_walk(AwChRead42 read,void *ctx,uint64_t p,uint64_t end,int depth,unsigned *budget,AwChapters42 *out){
 while(end-p>=8&&*budget){(*budget)--;unsigned char b[16];if(!read(ctx,p,b,8))return 0;uint64_t len=aw_ch42_be32(b),header=8;if(len==1){if(end-p<16||!read(ctx,p+8,b+8,8))return 0;len=aw_ch42_be64(b+8);header=16;}else if(!len)len=end-p;if(len<header||len>end-p)return 0;
  if(depth==2&&!memcmp(b+4,"chpl",4)){if(aw_ch42_list(read,ctx,p+header,p+len,out))return 1;out->n=0;}
  if((depth==0&&!memcmp(b+4,"moov",4))||(depth==1&&!memcmp(b+4,"udta",4))){if(aw_ch42_walk(read,ctx,p+header,p+len,depth+1,budget,out))return 1;}
  p+=len;
 }return 0;
}
static int aw_ch42_read(AwChRead42 read,void *ctx,uint64_t len,AwChapters42 *out){memset(out,0,sizeof *out);unsigned budget=4096;return aw_ch42_walk(read,ctx,0,len,0,&budget,out);}
static int aw_ch42_current(const AwChapters42 *c,uint64_t pos,uint64_t dur){int k=-1;for(int i=0;i<c->n;i++){if(c->ch[i].ms>=dur||c->ch[i].ms>pos)break;k=i;}return k;}
static int aw_ch42_step(const AwChapters42 *c,uint64_t pos,uint64_t dur,int dir,uint64_t *target){if(!dur)return 0;if(dir>0){for(int i=0;i<c->n;i++)if(c->ch[i].ms>pos+500&&c->ch[i].ms<dur-((dur>1000)?1000:dur)){*target=c->ch[i].ms;return 1;}}else if(dir<0){for(int i=c->n-1;i>=0;i--)if(c->ch[i].ms<dur&&c->ch[i].ms+2000<pos){*target=c->ch[i].ms;return 1;}if(pos){*target=0;return 1;}}return 0;}
#endif
