#ifndef AW_STORAGE48E_H
#define AW_STORAGE48E_H
/* Startup-only metadata migration. No media, importer or conversion operations.
 * All moves are same-volume renames; never replace an existing destination. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef AW48E_HOST
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#ifndef DATA_ROOT
#define DATA_ROOT "test-data"
#endif
static int aw48e_type(const char *p){struct stat s;if(lstat(p,&s))return errno==ENOENT?0:-1;return S_ISDIR(s.st_mode)?2:S_ISREG(s.st_mode)?1:-1;}
static int aw48e_mkdir(const char *p){return mkdir(p,0777)==0;}
static int aw48e_rename(const char *a,const char *b){return rename(a,b)==0;}
static int aw48e_rmdir(const char *p){return rmdir(p)==0;}
#else
#include <psp2/io/stat.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
static int aw48e_type(const char *p){SceIoStat s;int rc=sceIoGetstat(p,&s);if(rc<0)return (unsigned)rc==0x80010002u?0:-1;return SCE_S_ISDIR(s.st_mode)?2:SCE_S_ISREG(s.st_mode)?1:-1;}
static int aw48e_mkdir(const char *p){return sceIoMkdir(p,0777)>=0;}
static int aw48e_rename(const char *a,const char *b){return sceIoRename(a,b)>=0;}
static int aw48e_rmdir(const char *p){return sceIoRmdir(p)>=0;}
#endif
#define AW48E_PATH 1024
static char aw48e_error[AW48E_PATH];
static unsigned aw48e_moved;
static int aw48e_fail(const char *p){snprintf(aw48e_error,sizeof aw48e_error,"%s",p);return 0;}
static int aw48e_join(char *out,size_t n,const char *a,const char *b){int k=snprintf(out,n,"%s/%s",a,b);return k>=0&&(size_t)k<n;}
static int aw48e_dir(const char *p){int t=aw48e_type(p);return t==2||(t==0&&aw48e_mkdir(p));}
static int aw48e_parent(const char *p){char b[AW48E_PATH];size_t n=strlen(p),r=strlen(DATA_ROOT);if(n>=sizeof b||strncmp(p,DATA_ROOT "/",r+1))return 0;memcpy(b,p,n+1);for(char *s=b+r+1;*s;s++){if(*s=='/'){*s=0;if(!aw48e_dir(b))return 0;*s='/';}}return 1;}
/* Snapshot directory names before renames (FAT directory iteration may otherwise skip entries). */
typedef struct{char **v;size_t n,cap;} Aw48eNames;
static void aw48e_free(Aw48eNames *a){for(size_t i=0;i<a->n;i++)free(a->v[i]);free(a->v);memset(a,0,sizeof *a);}
static int aw48e_add(Aw48eNames *a,const char *s){if(!strcmp(s,".")||!strcmp(s,".."))return 1;if(a->n==a->cap){size_t nc=a->cap?a->cap*2:32;char **v=realloc(a->v,nc*sizeof *v);if(!v)return 0;a->v=v;a->cap=nc;}size_t n=strlen(s)+1;char *v=malloc(n);if(!v)return 0;memcpy(v,s,n);a->v[a->n++]=v;return 1;}
static int aw48e_list(const char *p,Aw48eNames *a){int ok=1;
#ifdef AW48E_HOST
DIR *d=opendir(p);if(!d)return 0;for(;;){errno=0;struct dirent *e=readdir(d);if(!e){if(errno)ok=0;break;}if(!aw48e_add(a,e->d_name)){ok=0;break;}}closedir(d);
#else
SceUID d=sceIoDopen(p);if(d<0)return 0;for(;;){SceIoDirent e;memset(&e,0,sizeof e);int rc=sceIoDread(d,&e);if(rc<=0){if(rc<0)ok=0;break;}if(!aw48e_add(a,e.d_name)){ok=0;break;}}sceIoDclose(d);
#endif
return ok;}
static int aw48e_move(const char *a,const char *b,unsigned depth){int x=aw48e_type(a),y=aw48e_type(b);if(x==0)return 1;if(x<0||y<0||depth>24)return aw48e_fail(a);if(y==0){if(!aw48e_parent(b)||aw48e_type(b)!=0||!aw48e_rename(a,b))return aw48e_fail(a);aw48e_moved++;return 1;}
/* Never resolve conflicting files by guessing. The startup error names the original. */
if(x!=2||y!=2)return aw48e_fail(a);
Aw48eNames list={0};int ok=aw48e_list(a,&list);for(size_t i=0;ok&&i<list.n;i++){char s[AW48E_PATH],t[AW48E_PATH];ok=aw48e_join(s,sizeof s,a,list.v[i])&&aw48e_join(t,sizeof t,b,list.v[i])&&aw48e_move(s,t,depth+1);}aw48e_free(&list);if(!ok)return aw48e_error[0]?0:aw48e_fail(a);return aw48e_rmdir(a)?1:aw48e_fail(a);}
static int aw48e_suffix(const char *s,const char *end){size_t a=strlen(s),b=strlen(end);return a>=b&&!strcmp(s+a-b,end);}
static int aw48e_sidecar_name(const char *s){if(aw48e_suffix(s,".aniskip47")||aw48e_suffix(s,".aniskip47.part"))return 1;const char *p="aniskip_season_";if(strncmp(s,p,strlen(p)))return 0;s+=strlen(p);const char *start=s;while(*s>='0'&&*s<='9')s++;return s>start&&(!strcmp(s,".txt")||!strcmp(s,".txt.part"));}
/* The relative media path is the key, not a lossy hash or translated title. */
static int aw48e_sidecar_path(char *out,size_t n,const char *legacy){size_t r=strlen(DATA_ROOT);int k;if(!strncmp(legacy,DATA_ROOT "/anime/",r+7)||!strncmp(legacy,DATA_ROOT "/movies/",r+8)){k=snprintf(out,n,DATA_ROOT "/video_info/%s",legacy+r+1);if(k<0||(size_t)k>=n)return 0;return aw48e_parent(out);}k=snprintf(out,n,"%s",legacy);return k>=0&&(size_t)k<n;}
static int aw48e_scan_marks(const char *dir,unsigned depth){if(depth>24)return aw48e_fail(dir);Aw48eNames a={0};int ok=aw48e_list(dir,&a);for(size_t i=0;ok&&i<a.n;i++){char p[AW48E_PATH],q[AW48E_PATH];if(!aw48e_join(p,sizeof p,dir,a.v[i])){ok=0;break;}int t=aw48e_type(p);if(t==2)ok=aw48e_scan_marks(p,depth+1);else if(t==1&&aw48e_sidecar_name(a.v[i]))ok=aw48e_sidecar_path(q,sizeof q,p)&&aw48e_move(p,q,0);else if(t<0)ok=0;}aw48e_free(&a);return ok?1:aw48e_error[0]?0:aw48e_fail(dir);}
#include "storage48e_map.h"
static int aw48e_done(const char *path){
    FILE *f=fopen(path,"rb");if(!f)return 0;char b[40];int ok=fgets(b,sizeof b,f)&&!strcmp(b,"storage-layout-48e\n")&&fgetc(f)==EOF&&!ferror(f);fclose(f);return ok;
}
static int aw48e_migrate(void){aw48e_error[0]=0;aw48e_moved=0;if(!aw48e_dir(DATA_ROOT))return aw48e_fail(DATA_ROOT);const char *dirs[]={"anime","movies","system","video_info","cache","logs","import","conversion"};for(size_t i=0;i<sizeof dirs/sizeof *dirs;i++){char p[AW48E_PATH];if(!aw48e_join(p,sizeof p,DATA_ROOT,dirs[i])||!aw48e_dir(p))return aw48e_fail(dirs[i]);}
Aw48eNames a={0};int ok=aw48e_list(DATA_ROOT,&a);for(size_t i=0;ok&&i<a.n;i++){const char *group=aw48e_group(a.v[i]);if(!group)continue;char p[AW48E_PATH],q[AW48E_PATH],d[AW48E_PATH];ok=aw48e_join(p,sizeof p,DATA_ROOT,a.v[i])&&aw48e_join(d,sizeof d,DATA_ROOT,group)&&aw48e_join(q,sizeof q,d,a.v[i])&&aw48e_move(p,q,0);}aw48e_free(&a);if(!ok&&!aw48e_error[0])aw48e_fail(DATA_ROOT);
/* After successful first scan, new sidecars are written to video_info directly. */
const char *marker=DATA_ROOT "/system/storage48e.done";
if(ok&&(aw48e_type(marker)==0||(aw48e_type(marker)==1&&!aw48e_done(marker)))){ok=aw48e_scan_marks(DATA_ROOT "/anime",0)&&aw48e_scan_marks(DATA_ROOT "/movies",0);if(ok){FILE *f=fopen(marker,"wb");if(!f)ok=aw48e_fail(marker);else{int n=fputs("storage-layout-48e\n",f),r=fclose(f);if(n<0||r)ok=aw48e_fail(marker);}}}
else if(ok&&aw48e_type(marker)!=1)ok=aw48e_fail(marker);
char path[AW48E_PATH];if(aw48e_join(path,sizeof path,DATA_ROOT,"logs/migration48e.log")){FILE *f=fopen(path,"a");if(f){if(ok)fprintf(f,"PASS: moved %u entries\n",aw48e_moved);else fprintf(f,"BLOCKED: %s\n",aw48e_error);fclose(f);}}
return ok;}
#endif
