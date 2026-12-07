#ifndef AW_OFFLINE_SKIP42G_LOOKUP_H
#define AW_OFFLINE_SKIP42G_LOOKUP_H
#include "offline_skip42g.h"
/* 1 = within five seconds, 2 = larger mismatch requiring explicit preview. */
static int awg_lookup(DMNet *net,int mal,int ep,uint64_t dur,int manual,int64_t m[3],int *rows){
 int64_t strict[3]={-1,-1,-1},relaxed[3]={-1,-1,-1};int ns=0,nr=0;*rows=0;
 for(int pass=0;pass<2&&!dm_cancelled(net);pass++){
  AwSkip42b data;int n=aw42f_net_request(net,mal,ep,pass?0:dur,&data);if(n>*rows)*rows=n;
  if(n>0){int64_t temp[3];int count=awg_select(&data,dur,temp,AWG_TOL,net->log);
   if(count){if(strict[1]<0&&temp[1]>=0){strict[0]=temp[0];strict[1]=temp[1];}if(strict[2]<0&&temp[2]>=0)strict[2]=temp[2];ns=awg_count(strict);}
   count=awg_select(&data,dur,temp,AWG_PREVIEW_TOL,NULL);
   if(count){if(relaxed[1]<0&&temp[1]>=0){relaxed[0]=temp[0];relaxed[1]=temp[1];}if(relaxed[2]<0&&temp[2]>=0)relaxed[2]=temp[2];nr=awg_count(relaxed);}
  }
  if(ns==2)break;
 }
 m[0]=m[1]=m[2]=-1;if(dm_cancelled(net))return 0;
 if(strict[1]>=0){relaxed[0]=strict[0];relaxed[1]=strict[1];}if(strict[2]>=0)relaxed[2]=strict[2];nr=awg_count(relaxed);
 if(nr>ns&&(manual||ns==0)){memcpy(m,relaxed,sizeof relaxed);return 2;}
 if(ns){memcpy(m,strict,sizeof strict);return 1;}return 0;
}
#endif
