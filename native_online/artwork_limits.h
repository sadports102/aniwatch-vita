#ifndef AW_ARTWORK_LIMITS_H
#define AW_ARTWORK_LIMITS_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define ART_MAX_BYTES (1024u*1024u)
#define ART_MAX_DIM 2048u
#define ART_MAX_PIXELS (2u*1024u*1024u)
#define ART_DISK_SLOTS 32u
static uint32_t art_hash(const char *s){uint32_t h=2166136261u;while(*s){h^=(unsigned char)*s++;h*=16777619u;}return h;}
static int art_dimensions_ok(unsigned w,unsigned h){return w&&h&&w<=ART_MAX_DIM&&h<=ART_MAX_DIM&&(uint64_t)w*h<=ART_MAX_PIXELS;}
/* Inspect dimensions before handing untrusted compressed images to SDL_image. */
static int art_image_ok(const unsigned char *p,size_t n){
    if(!p||n<24||n>ART_MAX_BYTES)return 0;
    if(!memcmp(p,"\x89PNG\r\n\x1a\n",8)){
        if(memcmp(p+8,"\0\0\0\x0dIHDR",8))return 0;
        unsigned w=((unsigned)p[16]<<24)|((unsigned)p[17]<<16)|((unsigned)p[18]<<8)|p[19];
        unsigned h=((unsigned)p[20]<<24)|((unsigned)p[21]<<16)|((unsigned)p[22]<<8)|p[23];
        return art_dimensions_ok(w,h);
    }
    if(p[0]!=0xff||p[1]!=0xd8)return 0;
    size_t i=2;
    while(i<n){
        if(p[i++]!=0xff)return 0;
        while(i<n&&p[i]==0xff)i++;
        if(i>=n)return 0;
        unsigned marker=p[i++];
        if(marker==0xd9||marker==0xda||marker==0)return 0;
        if(marker==0x01||(marker>=0xd0&&marker<=0xd7))continue;
        if(n-i<2)return 0;
        unsigned len=((unsigned)p[i]<<8)|p[i+1];
        if(len<2||len>n-i)return 0;
        if((marker>=0xc0&&marker<=0xcf)&&marker!=0xc4&&marker!=0xc8&&marker!=0xcc){
            if(len<8)return 0;
            return art_dimensions_ok(((unsigned)p[i+5]<<8)|p[i+6],((unsigned)p[i+3]<<8)|p[i+4]);
        }
        i+=len;
    }
    return 0;
}
#endif
