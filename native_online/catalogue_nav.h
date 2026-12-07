#ifndef CATALOGUE_NAV_H
#define CATALOGUE_NAV_H
#include <stdint.h>
#define CAT_COLS 6
#define CAT_CARD_W 132
#define CAT_CARD_H 198
#define CAT_CARD_STEP 154
#define CAT_CARD_X 29
#define CAT_CARD_Y 142
#define CAT_EP_VISIBLE 5
#define CAT_EP_Y 106
#define CAT_EP_STEP 66
/* 0 neutral, 1 up, 2 down, 3 left, 4 right. Dominant axis avoids diagonal jumps. */
static int cat_axis(int x,int y){
    int dx=x-128,dy=y-128,ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
    if(ax<78&&ay<78)return 0;
    return ax>ay?(dx<0?3:4):(dy<0?1:2);
}
typedef struct {int dir,blocked;uint32_t next;} CatNav;
static int cat_nav_repeat(CatNav *n,int dir,uint32_t now){
    if(!dir){n->dir=n->blocked=0;return 0;}
    if(n->blocked)return 0;
    if(dir!=n->dir){n->dir=dir;n->next=now+350;return dir;}
    if((int32_t)(now-n->next)>=0){n->next=now+70;return dir;}
    return 0;
}
static int cat_grid_move(int index,int count,int dir){
    if(count<=0)return 0;
    if(index<0||index>=count)index=0;
    if(dir==1&&index>=CAT_COLS)index-=CAT_COLS;
    if(dir==2&&index/CAT_COLS<(count-1)/CAT_COLS){index+=CAT_COLS;if(index>=count)index=count-1;}
    if(dir==3&&index>0)index--;
    if(dir==4&&index+1<count)index++;
    return index;
}
static int cat_grid_from(int index){return index<0?0:index/CAT_COLS*CAT_COLS;}
static int cat_grid_hit(int x,int y,int from,int count){
    if(x<CAT_CARD_X||y<CAT_CARD_Y||y>=CAT_CARD_Y+CAT_CARD_H+35)return -1;
    int dx=x-CAT_CARD_X,col=dx/CAT_CARD_STEP;
    if(col>=CAT_COLS||dx%CAT_CARD_STEP>=CAT_CARD_W||from+col>=count)return -1;
    return from+col;
}
static int cat_episode_from(int index){return index>=CAT_EP_VISIBLE?index-CAT_EP_VISIBLE+1:0;}
#endif
