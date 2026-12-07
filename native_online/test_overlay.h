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
/* Host font cache: one texture per line, instead of per-pixel rectangles. */
static void debug_text(SDL_Renderer *r,int x,int y,int scale,const char *s) {
    Uint8 red=240,green=245,blue=250,alpha=255;
    SDL_GetRenderDrawColor(r,&red,&green,&blue,&alpha);
    aw_native_text(x,y,scale>=3?2:0,s,red,green,blue);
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
    SDL_SetRenderDrawColor(r,104,218,199,255);debug_text(r,24,489,2,notice&&*notice?notice:"LEFT/RIGHT: 10 SEC   X: PAUSE   CIRCLE: EPISODE LIST");
    SDL_SetRenderDrawColor(r,195,204,215,255);debug_text(r,24,516,2,"TRIANGLE: SHOW/HIDE TEST INFO");
}
#endif
