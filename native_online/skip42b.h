#ifndef AW_SKIP42B_H
#define AW_SKIP42B_H
#include "catalogue_core.h"
#include <stdint.h>
#include <math.h>
/* Read-only AniSkip suggestions. No fuzzy title matches, no writes to marks. */
#define AW_SKIP42B_MAX 32
typedef struct { int64_t start,end,duration; int kind; } AwSkip42bRow;
typedef struct { AwSkip42bRow row[AW_SKIP42B_MAX]; int n; } AwSkip42b;
static int aw42b_mapping(const char *body){
 CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);if(!t)return 0;CatJson j;int id=0;
 if(cat_parse(&j,body,t)){
  int a=cat_key(&j,0,"data");if(a<0||j.t[a].kind!='[')goto done;
  /* Refuse incomplete pages, even when the current page has one MAL ID. */
  int next=cat_key(&j,cat_key(&j,0,"links"),"next");if(next>=0&&j.t[next].kind!='n')goto done;
  for(int i=a+1;i<j.t[a].next;i=j.t[i].next){int attr=cat_key(&j,i,"attributes");char site[64];cat_field(&j,attr,"externalSite",site,sizeof site);if(strcmp(site,"myanimelist/anime"))continue;
   int v=cat_key(&j,attr,"externalId");int m=cat_kitsu_id(&j,v);if(!m)m=cat_int(&j,v);if(!m||(id&&id!=m)){id=0;goto done;}id=m;
  }
 }
 done:free(t);return id;
}
static int64_t aw42b_ms(CatJson *j,int i){
 if(i<0||i>=j->n||j->t[i].kind=='"')return -1;char *end;double v=strtod(j->s+j->t[i].lo,&end);
 if(end==j->s+j->t[i].lo||end!=j->s+j->t[i].hi||!isfinite(v)||v<0||v>86400.0)return -1;return (int64_t)(v*1000.0+0.5);
}
static int aw42b_parse(const char *body,AwSkip42b *out){
 memset(out,0,sizeof *out);CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);if(!t)return 0;CatJson j;
 if(cat_parse(&j,body,t)&&cat_true(&j,cat_key(&j,0,"found"))){
  int a=cat_key(&j,0,"results");if(a>=0&&j.t[a].kind=='['){
   for(int i=a+1;i<j.t[a].next;i=j.t[i].next){char type[16];cat_field(&j,i,"skipType",type,sizeof type);int kind=!strcmp(type,"op")?0:!strcmp(type,"ed")?1:-1;if(kind<0)continue;
    int x=cat_key(&j,i,"interval");int64_t s=aw42b_ms(&j,cat_key(&j,x,"startTime")),e=aw42b_ms(&j,cat_key(&j,x,"endTime")),d=aw42b_ms(&j,cat_key(&j,i,"episodeLength"));
    if(s<0||e<=s+1000||d<=0||e>d+1000||e-s>240000)continue;
    if(out->n>=AW_SKIP42B_MAX){out->n=0;break;}out->row[out->n++]=(AwSkip42bRow){s,e,d,kind};
   }
  }
 }
 free(t);return out->n;
}
/* Require matching duration, reject conflicting intervals. The current outro
 * UI finishes an episode, so only use endings that extend to the file end. */
static int aw42b_select(const AwSkip42b *src,uint64_t dur,int64_t m[3]){
 m[0]=m[1]=m[2]=-1;if(!dur||dur>86400000)return 0;int seen[2]={0},bad[2]={0};int64_t starts[2]={0},ends[2]={0};int64_t d=(int64_t)dur;
 for(int i=0;i<src->n;i++){AwSkip42bRow r=src->row[i];int k=r.kind;if(k<0||k>1||llabs(r.duration-d)>1000||r.end>d+1000||r.start>=d)continue;
  if(k==0&&(r.end>=d-3000||r.start>d/2))continue;
  if(k==1&&(r.end<d-1000||r.start<d/2||d-r.start<3000))continue;
  if(seen[k]&&(starts[k]!=r.start||ends[k]!=r.end)){bad[k]=1;continue;}seen[k]=1;starts[k]=r.start;ends[k]=r.end;
 }
 if(seen[0]&&!bad[0]){m[0]=starts[0];m[1]=ends[0];}if(seen[1]&&!bad[1])m[2]=starts[1];return m[1]>=0||m[2]>=0;
}
#endif
