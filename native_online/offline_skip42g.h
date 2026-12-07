#ifndef AW_OFFLINE_SKIP42G_H
#define AW_OFFLINE_SKIP42G_H
#include "skip42b.h"
#include <stdio.h>
#include <limits.h>
#include <ctype.h>
#include <errno.h>
#define AWG_TOL 5000
#define AWG_PREVIEW_TOL 30000
/* The offline player finishes on outro skip: never suggest a non-terminal ED.
 * External marks remain button-only. No time scaling is applied. */
static int awg_count(const int64_t m[3]) {return (m[1]>=0)+(m[2]>=0);}
static int awg_select(const AwSkip42b *src,uint64_t dur,int64_t m[3],int64_t tol,void (*log)(const char*,...)){
 m[0]=m[1]=m[2]=-1;if(!dur||dur>86400000||src->n<0||src->n>AW_SKIP42B_MAX)return 0;
 int64_t d=(int64_t)dur,best[2]={INT64_MAX,INT64_MAX},s[2]={0},e[2]={0};int bad[2]={0};
 for(int i=0;i<src->n;i++){
  AwSkip42bRow r=src->row[i];int k=r.kind;const char *why=NULL;int64_t delta=llabs(r.duration-d);
  if(k<0||k>1||r.duration<=0||r.start<0||r.end<=r.start+1000||r.end-r.start>240000||r.end>r.duration+1000)why="invalid interval";
  else if(delta>tol)why="duration mismatch";
  else if(r.start>=d||r.end>d+AWG_TOL)why="outside local video";
  else if(k==0&&(r.end>=d-3000||r.start>d/2))why="intro location";
  else if(k==1&&(r.end<d-AWG_TOL||r.end<r.duration-AWG_TOL||r.start<d/2||d-r.start<3000))why="non-terminal outro";
  if(why){if(log)log("ANISKIP rejected kind=%d delta_ms=%lld reason=%s",k,(long long)delta,why);continue;}
  if(delta>best[k])continue;
  if(delta==best[k]){if(s[k]!=r.start||e[k]!=r.end)bad[k]=1;continue;}
  best[k]=delta;s[k]=r.start;e[k]=r.end;bad[k]=0;
 }
 for(int k=0;k<2;k++)if(best[k]!=INT64_MAX){
  if(bad[k]){if(log)log("ANISKIP rejected kind=%d reason=conflicting nearest intervals",k);continue;}
  if(k==0){m[0]=s[k];m[1]=e[k];}else m[2]=s[k];
  if(log)log("ANISKIP accepted kind=%d delta_ms=%lld tolerance_ms=%lld",k,(long long)best[k],(long long)tol);
 }
 return awg_count(m);
}
/* Mapping keyed by actual show directory and season, not translated title. */
static int awg_path(char *path,size_t n,const char *dir,int season){
 if(!dir||!*dir||season<=0||season>=100)return 0;
#ifdef AW_STORAGE48E_H
 char legacy[640];int len=snprintf(legacy,sizeof legacy,"%s/aniskip_season_%d.txt",dir,season);return len>0&&(size_t)len<sizeof legacy&&aw48e_sidecar_path(path,n,legacy);
#else
 int len=snprintf(path,n,"%s/aniskip_season_%d.txt",dir,season);return len>0&&(size_t)len<n;
#endif
}
static int awg_read(const char *dir,int season){
 char path[640],line[80];if(!awg_path(path,sizeof path,dir,season))return 0;
 FILE *f=fopen(path,"r");if(!f)return 0;
 int id=0;if(!fgets(line,sizeof line,f)){fclose(f);return 0;}
 /* Reject oversized/multiple lines and invalid IDs. */
 if(!ferror(f)&&!(!feof(f)&&fgetc(f)!=EOF)){
  char *p=line,*end;errno=0;long v=strtol(p,&end,10);if(!errno&&end!=p&&v>0&&v<=INT_MAX){while(isspace((unsigned char)*end))end++;if(!*end)id=(int)v;}
 }
 fclose(f);return id;
}
static int awg_write(const char *dir,int season,int mal){
 char path[640],tmp[660];if(mal<=0||!awg_path(path,sizeof path,dir,season))return 0;
 if(awg_read(dir,season)==mal)return 1;
 snprintf(tmp,sizeof tmp,"%s.part",path);FILE *f=fopen(tmp,"w");if(!f)return 0;
 int ok=fprintf(f,"%d\n",mal)>0;if(fclose(f))ok=0;
 if(ok&&rename(tmp,path)==0)return 1;
 remove(tmp);return 0; /* preserve existing mapping on failure */
}
#endif
