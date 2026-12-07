#ifndef TEST_OVERLAY_H
#define TEST_OVERLAY_H
/* Standalone debug UI, deliberately independent of aniwatch's local UI. */
#include <SDL2/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint64_t seek_target(uint64_t pos, uint64_t dur, int direction) {
    const uint64_t step=10000;
    if(!dur || !direction) return pos;
    uint64_t cap=dur>1000?dur-1000:0;
    if(pos>cap)pos=cap;
    if(direction<0)return pos>step?pos-step:0;
    return cap-pos<step?cap:pos+step;
}
static void fmt_time(char *out,size_t size,uint64_t ms) {
    unsigned long long s=(unsigned long long)(ms/1000);
    if(s>=3600)snprintf(out,size,"%llu:%02llu:%02llu",s/3600,(s/60)%60,s%60);
    else snprintf(out,size,"%02llu:%02llu",s/60,s%60);
}
/* Original compact 5x7 pixel glyphs. No additional font assets or libraries. */
static const char glyph_keys[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:-./+?";
static const uint8_t glyphs[][7]={
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},
 {31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},
 {31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},
 {17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {0,4,4,0,4,4,0},{0,0,0,31,0,0,0},{0,0,0,0,0,12,12},{1,2,2,4,8,8,16},{0,4,4,31,4,4,0},{14,17,1,2,4,0,4}
};
_Static_assert(sizeof glyphs/sizeof glyphs[0]==sizeof glyph_keys-1,"glyph map");
static void debug_text(SDL_Renderer *r,int x,int y,int scale,const char *s) {
    SDL_Rect rects[1600]; int n=0;
    for(;*s && x+5*scale<=960;s++,x+=6*scale){
        const char *g=strchr(glyph_keys,*s);if(!g)continue;
        for(int row=0;row<7;row++)for(int col=0;col<5;col++)
            if(glyphs[g-glyph_keys][row]&(1u<<(4-col))){
                if(n==(int)(sizeof rects/sizeof rects[0])){SDL_RenderFillRects(r,rects,n);n=0;}
                rects[n++]=(SDL_Rect){x+col*scale,y+row*scale,scale,scale};
            }
    }
    if(n)SDL_RenderFillRects(r,rects,n);
}
static void debug_box(SDL_Renderer *r,int x,int y,int w,int h,Uint8 red,Uint8 green,Uint8 blue){
    SDL_Rect rect={x,y,w,h};SDL_SetRenderDrawColor(r,red,green,blue,255);SDL_RenderFillRect(r,&rect);
}
static void draw_test_overlay(SDL_Renderer *r,uint64_t pos,uint64_t dur,int is_paused,int w,int h,unsigned speed,unsigned cache_mib,unsigned buffer_events,unsigned audio_err,unsigned seek_ok,unsigned seek_fail,const char *notice){
    char a[32],b[32],line[120];fmt_time(a,sizeof a,pos);if(dur)fmt_time(b,sizeof b,dur);else snprintf(b,sizeof b,"--:--");
    debug_box(r,0,382,960,162,17,23,32);
    SDL_SetRenderDrawColor(r,240,245,250,255);
    snprintf(line,sizeof line,"%s / %s   %s   %dX%d",a,b,is_paused?"PAUSED":"PLAYING",w,h);debug_text(r,24,396,3,line);
    debug_box(r,24,427,912,8,75,85,99);
    if(dur){int width=(int)(912.0*(double)(pos<dur?pos:dur)/(double)dur);if(width>0)debug_box(r,24,427,width,8,45,212,191);}
    SDL_SetRenderDrawColor(r,240,245,250,255);
    snprintf(line,sizeof line,"LAST GET: %u KIB/S   CACHE: %u MIB   EVENT 5: %u",speed,cache_mib,buffer_events);debug_text(r,24,447,2,line);
    snprintf(line,sizeof line,"AUDIO ERR: %u   SEEK OK: %u   SEEK ERR: %u",audio_err,seek_ok,seek_fail);debug_text(r,24,468,2,line);
    SDL_SetRenderDrawColor(r,104,218,199,255);debug_text(r,24,489,2,notice&&*notice?notice:"LEFT/RIGHT: 10 SEC   X: PAUSE   CIRCLE: EXIT");
    SDL_SetRenderDrawColor(r,195,204,215,255);debug_text(r,24,516,2,"TRIANGLE: SHOW/HIDE TEST INFO");
}
#endif
