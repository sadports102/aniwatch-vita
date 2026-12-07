#ifndef AW_SIDECARS49_H
#define AW_SIDECARS49_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include "webvtt.h"
#define AW49_TRACKS 32
#define AW49_PATH 640
static int aw49_path(char *out,size_t cap,const char *video,const char *suffix){int n=snprintf(out,cap,"%s%s",video,suffix);return n>=0&&(size_t)n<cap;}
static void aw49_suffix(char *s,int i){if(i<32)snprintf(s,32,".sub%02d.vtt",i+1);else if(i<34)snprintf(s,32,"%s",i==32?".captions.tsv":".tsv");else snprintf(s,32,".sub%02d.info",i-33);}
static int aw49_state(const char *p){SceIoStat st;int rc=sceIoGetstat(p,&st);if(rc>=0)return SCE_S_ISDIR(st.st_mode)?-1:1;return (unsigned)rc==0x80010002u?0:-1;}
static int aw49_split(char *line,char **f,int count){line[strcspn(line,"\r\n")]=0;for(int i=0;i<count;i++){f[i]=line;char *t=strchr(line,'\t');if(i==count-1)return !t;if(!t)return 0;*t=0;line=t+1;}return 0;}
/* Only exact sibling names are allowed; never trust manifest path strings. */
typedef struct {int index;char label[64],code[64];} Aw49Track;
static int aw49_discover(const char *video,Aw49Track *tracks){char p[AW49_PATH],s[32];int n=0;for(int i=0;i<32;i++){aw49_suffix(s,i);if(aw49_path(p,sizeof p,video,s)&&aw49_state(p)==1){tracks[n].index=i;snprintf(tracks[n].label,64,"Track %02d",i+1);tracks[n++].code[0]=0;}}
 if(!aw49_path(p,sizeof p,video,".captions.tsv"))return n;FILE *f=fopen(p,"rb");if(!f)goto extra;char line[512];if(fgets(line,sizeof line,f)&&!strncmp(line,"index\tlabel\tcode\tfile_suffix\tstatus",35)){for(int k=0;k<32&&fgets(line,sizeof line,f);k++){char *v[5];if(!aw49_split(line,v,5)||strcmp(v[4],"saved"))continue;char *end;long i=strtol(v[0],&end,10);if(*end||i<1||i>32)continue;aw49_suffix(s,(int)i-1);if(strcmp(s,v[3]))continue;for(int j=0;j<n;j++)if(tracks[j].index==i-1){if(*v[1])snprintf(tracks[j].label,64,"%s",v[1]);snprintf(tracks[j].code,64,"%s",v[2]);}}}fclose(f);extra: for(int j=0;j<n;j++){snprintf(s,sizeof s,".sub%02d.info",tracks[j].index+1);if(!aw49_path(p,sizeof p,video,s))continue;FILE *m=fopen(p,"rb");if(!m)continue;char l[140],*v[2];if(fgets(l,sizeof l,m)&&aw49_split(l,v,2)){snprintf(tracks[j].label,64,"%s",v[0]);snprintf(tracks[j].code,64,"%s",v[1]);}fclose(m);}return n;}
static int aw49_load(const char *video,int idx,AwVtt *track){char p[AW49_PATH],s[32];if(idx<0||idx>=32)return 0;aw49_suffix(s,idx);if(!aw49_path(p,sizeof p,video,s))return 0;FILE *f=fopen(p,"rb");if(!f)return 0;char *b=malloc(AW_VTT_MAX_FILE+1);if(!b){fclose(f);return 0;}size_t n=fread(b,1,AW_VTT_MAX_FILE+1,f);int ok=!ferror(f)&&n<=AW_VTT_MAX_FILE&&aw_vtt_parse(track,b,n)==0;free(b);fclose(f);return ok;}
static int aw49_preference(const Aw49Track *t){return (!strncasecmp(t->label,"English",7)||!strcasecmp(t->code,"en")||!strncasecmp(t->code,"en-",3))?1:0;}
/* Exact known sidecars only. Preflight both endpoints, then rename; video last. */
static int aw49_import_move(const char *src,const char *dst){char a[AW49_PATH],b[AW49_PATH],s[32],part[48];int have[66]={0},moved[66]={0};
 if(aw49_state(src)!=1||aw49_state(dst)!=0)return 0;
 for(int i=0;i<66;i++){aw49_suffix(s,i);snprintf(part,sizeof part,"%s.part",s);if(!aw49_path(a,sizeof a,src,part)||aw49_state(a)!=0)return 0;if(!aw49_path(a,sizeof a,src,s)||!aw49_path(b,sizeof b,dst,s))return 0;have[i]=aw49_state(a);if(have[i]<0||aw49_state(b)!=0)return 0;}
 for(int i=0;i<66;i++)if(have[i]){aw49_suffix(s,i);aw49_path(a,sizeof a,src,s);aw49_path(b,sizeof b,dst,s);if(sceIoRename(a,b)<0)goto rollback;moved[i]=1;}
 if(sceIoRename(src,dst)>=0)return 1;
 rollback:;int ok=1;for(int i=65;i>=0;i--)if(moved[i]){aw49_suffix(s,i);aw49_path(a,sizeof a,src,s);aw49_path(b,sizeof b,dst,s);if(aw49_state(a)!=0||sceIoRename(b,a)<0)ok=0;}return ok?0:-1;}
/* AniDL writes metadata last; it has no season field. Season 1 is only a preview. */
static int aw49_metadata(const char *video,char *query,size_t cap){char p[AW49_PATH],line[1024],*v[7];if(!aw49_path(p,sizeof p,video,".tsv"))return 0;FILE *f=fopen(p,"rb");if(!f)return 0;int ok=fgets(line,sizeof line,f)&&!strncmp(line,"provider\tslug\ttitle\tepisode\tepisode_title\tlanguage\trequested_height",67)&&fgets(line,sizeof line,f)&&aw49_split(line,v,7)&&!strcmp(v[0],"AniLight");if(ok){char *end;long ep=strtol(v[3],&end,10);if(*end||ep<1||ep>9999||!*v[2]||strlen(v[2])>100)ok=0;else {int n=snprintf(query,cap,"%s S01E%04ld",v[2],ep);ok=n>0&&(size_t)n<cap;}}fclose(f);return ok;}
#endif
