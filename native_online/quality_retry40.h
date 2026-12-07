#ifndef AW_QUALITY_RETRY40_H
#define AW_QUALITY_RETRY40_H
/* Selection policy only: stable provider order for equal heights, never upscale
 * on fallback, never retry a candidate. Caller scopes list to episode/language. */
static int aw_quality_retry_index(const int *heights,int count,unsigned tried,int wanted,int fallback){
 if(count<0||count>8)return -1;
 int best=-1;
 for(int i=0;i<count;i++){
  if((tried&(1u<<i))||heights[i]<=0||(fallback?heights[i]>wanted:heights[i]!=wanted))continue;
  if(best<0||heights[i]>heights[best])best=i;
 }
 return best;
}
#endif
