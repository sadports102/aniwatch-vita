#ifndef AW_ONLINE_MARKS_DB_H
#define AW_ONLINE_MARKS_DB_H
#include "online_marks.h"
#include <errno.h>
#define AW_MARK_DB "ux0:data/aniwatch/video_info/online_skips.txt"
/* AW2 rows: anime ID, episode, dub flag, duration, three marks. No URLs.
 * Read one row at a time, preserve other rows, do not overwrite unreadable databases.
 * On access migrate matching legacy AW1 only; originals are removed only after
 * a verified central write, with invalid/mismatched legacy files left alone. */
static int aw_db_key(const char *legacy,int *id,int *ep,int *dub){
    const char *p=strrchr(legacy,'/');p=p?p+1:legacy;
    char mode[4]={0};int end=0;
    if(sscanf(p,"online_mark_anilight_%d_%d_%3[a-z].txt%n",id,ep,mode,&end)!=3||!end||p[end]||*id<=0||*ep<=0)return 0;
    if(strcmp(mode,"sub")&&strcmp(mode,"dub"))return 0;
    *dub=!strcmp(mode,"dub");return 1;
}
static int aw_db_row(const char *line,int *id,int *ep,int *dub,uint64_t *dur,int64_t m[3]){
    unsigned long long d;long long a,b,c;int end=0;
    if(sscanf(line,"AW2 %d %d %d %llu %lld %lld %lld%n",id,ep,dub,&d,&a,&b,&c,&end)!=7||!end||strspn(line+end," \t\r\n")!=strlen(line+end))return 0;
    *dur=d;m[0]=a;m[1]=b;m[2]=c;
    return *id>0&&*ep>0&&(*dub==0||*dub==1)&&aw_marks_valid(m,*dur);
}
static FILE *aw_db_read(const char *db){
    FILE *f=fopen(db,"r");if(f||errno!=ENOENT)return f;
    char bak[256];if(snprintf(bak,sizeof bak,"%s.bak",db)>=(int)sizeof bak){errno=EINVAL;return NULL;}
    f=fopen(bak,"r");if(!f)return NULL;fclose(f);
    if(rename(bak,db)!=0)return NULL;return fopen(db,"r");
}
/* 1 = matching row; 0 = missing; -1 = corrupt/unreadable, never replace. */
static int aw_db_find(const char *db,int id,int ep,int dub,uint64_t *dur,int64_t m[3]){
    FILE *f=aw_db_read(db);if(!f)return errno==ENOENT?0:-1;
    char line[256];int result=0;
    while(fgets(line,sizeof line,f)){
        int a,b,c;uint64_t d;int64_t n[3];
        if(!strchr(line,'\n')||!aw_db_row(line,&a,&b,&c,&d,n)){result=-1;break;}
        if(a==id&&b==ep&&c==dub){if(result){result=-1;break;}result=1;*dur=d;memcpy(m,n,sizeof n);}
    }
    if(ferror(f))result=-1;fclose(f);return result;
}
static int aw_db_write(const char *db,int id,int ep,int dub,uint64_t dur,const int64_t m[3]){
    if(!aw_marks_valid(m,dur))return 0;
    char tmp[256],bak[256];if(snprintf(tmp,sizeof tmp,"%s.tmp",db)>=(int)sizeof tmp||snprintf(bak,sizeof bak,"%s.bak",db)>=(int)sizeof bak)return 0;
    FILE *in=aw_db_read(db);if(!in&&errno!=ENOENT)return 0;
    FILE *out=fopen(tmp,"w");if(!out){if(in)fclose(in);return 0;}
    int ok=1,seen=0;char line[256];
    if(in){while(fgets(line,sizeof line,in)){
        int a,b,c;uint64_t d;int64_t n[3];
        if(!strchr(line,'\n')||!aw_db_row(line,&a,&b,&c,&d,n)){ok=0;break;}
        if(a==id&&b==ep&&c==dub){if(seen++){ok=0;break;}continue;}
        if(fputs(line,out)<0){ok=0;break;}
    }if(ferror(in))ok=0;fclose(in);}
    if(ok&&fprintf(out,"AW2 %d %d %d %llu %lld %lld %lld\n",id,ep,dub,(unsigned long long)dur,(long long)m[0],(long long)m[1],(long long)m[2])<0)ok=0;
    if(fclose(out)!=0)ok=0;
    if(!ok){remove(tmp);return 0;}
    if(rename(tmp,db)==0)return 1;
    /* Vita filesystems may reject rename over an existing destination. */
    remove(bak);if(rename(db,bak)!=0){remove(tmp);return 0;}
    if(rename(tmp,db)!=0){rename(bak,db);remove(tmp);return 0;}
    remove(bak);return 1;
}
static int aw_marks_db_save(const char *db,const char *legacy,uint64_t dur,const int64_t m[3]){
    int id,ep,dub;if(!aw_db_key(legacy,&id,&ep,&dub)||!aw_db_write(db,id,ep,dub,dur,m))return 0;
    uint64_t d;int64_t v[3];if(aw_db_find(db,id,ep,dub,&d,v)!=1||d!=dur||memcmp(v,m,sizeof v))return 0;
    /* Only remove a valid legacy file with a matching timeline. */
    if(aw_marks_load(legacy,dur,v))remove(legacy);
    return 1;
}
static int aw_marks_db_load(const char *db,const char *legacy,uint64_t dur,int64_t m[3]){
    aw_marks_clear(m);int id,ep,dub;if(!aw_db_key(legacy,&id,&ep,&dub))return 0;
    uint64_t d=0;int64_t v[3];int found=aw_db_find(db,id,ep,dub,&d,v);
    if(found==1){if((d>dur?d-dur:dur-d)>2000||!aw_marks_valid(v,dur))return 0;memcpy(m,v,sizeof v);return 1;}
    if(!aw_marks_load(legacy,dur,m))return 0;
    if(found==0)aw_marks_db_save(db,legacy,dur,m); /* preserve original on failure */
    return 1;
}
#endif
