#ifndef AW_DETAIL_NAV_H
#define AW_DETAIL_NAV_H
#define AW_DETAIL_EP_Y 350
#define AW_DETAIL_EP_STEP 64
#define AW_DETAIL_TOP 55
#define AW_DETAIL_BOTTOM 478
#define AW_DETAIL_EP_H 58
static int aw_detail_max(int count){
    int bottom=AW_DETAIL_EP_Y+(count>0?(count-1)*AW_DETAIL_EP_STEP+AW_DETAIL_EP_H:48)+10;
    return bottom>AW_DETAIL_BOTTOM?bottom-AW_DETAIL_BOTTOM:0;
}
static int aw_detail_clamp(int scroll,int count){int max=aw_detail_max(count);return scroll<0?0:scroll>max?max:scroll;}
static int aw_detail_reveal(int scroll,int index,int count){
    if(count<=0)return 0;
    if(index<0)index=0;if(index>=count)index=count-1;
    int y=AW_DETAIL_EP_Y+index*AW_DETAIL_EP_STEP;
    if(y-scroll<AW_DETAIL_TOP+4)scroll=y-AW_DETAIL_TOP-4;
    if(y+AW_DETAIL_EP_H-scroll>AW_DETAIL_BOTTOM-4)scroll=y+AW_DETAIL_EP_H-AW_DETAIL_BOTTOM+4;
    return aw_detail_clamp(scroll,count);
}
static int aw_detail_visible(int y,int h,int scroll){return y-scroll<AW_DETAIL_BOTTOM&&y+h-scroll>AW_DETAIL_TOP;}
static int aw_detail_hit(int x,int y,int scroll,int count){
    if(x<40||x>=920||y<AW_DETAIL_TOP||y>=AW_DETAIL_BOTTOM)return -1;
    int dy=y+scroll-AW_DETAIL_EP_Y;
    if(dy<0||dy/AW_DETAIL_EP_STEP>=count||dy%AW_DETAIL_EP_STEP>=AW_DETAIL_EP_H)return -1;
    return dy/AW_DETAIL_EP_STEP;
}
static int aw_detail_nearest(int scroll,int index,int count){
    if(count<=0)return 0;
    if(index<0)index=0;if(index>=count)index=count-1;
    int first=(scroll+AW_DETAIL_TOP-AW_DETAIL_EP_Y+AW_DETAIL_EP_STEP-1)/AW_DETAIL_EP_STEP;
    int last=(scroll+AW_DETAIL_BOTTOM-AW_DETAIL_EP_H-AW_DETAIL_EP_Y)/AW_DETAIL_EP_STEP;
    if(first<0)first=0;if(first>=count)first=count-1;
    if(last<0)last=0;if(last>=count)last=count-1;
    if(last<first)last=first;
    return index<first?first:index>last?last:index;
}
static int aw_quality_pick(const int *heights,int n,int preferred){
    for(int i=0;i<n;i++)if(heights[i]==preferred)return preferred;
    for(int i=0;i<n;i++)if(heights[i]<=preferred)return heights[i];
    return n>0?heights[0]:preferred;
}
static int aw_quality_step(const int *heights,int n,int current,int step){
    if(n<=0)return current;
    for(int i=0;i<n;i++)if(heights[i]==current)return heights[(i+n+(step<0?-1:1))%n];
    return heights[0];
}
#endif
