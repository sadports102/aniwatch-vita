#ifndef AW_MARKS47_H
#define AW_MARKS47_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* Separate per-video cache. Never writes the manual marks database. */
static int aw47_marks_valid(uint64_t dur,const int64_t m[3]){
    if(!dur||dur>86400000)return 0;
    int64_t d=(int64_t)dur;
    if(m[0]<-1||m[1]<-1||m[2]<-1)return 0;
    if((m[0]<0)!=(m[1]<0))return 0;
    if(m[0]>=0&&(m[0]>d/2||m[1]<=m[0]+1000||m[1]>=d-3000||m[1]-m[0]>240000))return 0;
    if(m[2]>=0&&(m[2]<d/2||m[2]>d-3000||d-m[2]>270000))return 0;
    return m[1]>=0||m[2]>=0;
}
static int aw47_mark_path(char *out,size_t n,const char *video){
#ifdef AW_STORAGE48E_H
    char legacy[640];int k=snprintf(legacy,sizeof legacy,"%s.aniskip47",video);return k>0&&(size_t)k<sizeof legacy&&aw48e_sidecar_path(out,n,legacy);
#else
    int k=snprintf(out,n,"%s.aniskip47",video);return k>0&&(size_t)k<n;
#endif
}
static int aw47_marks_read(const char *video,uint64_t size,uint64_t stamp,uint64_t dur,int64_t m[3]){
    char p[640],line[240],tail;unsigned long long s,t,d;long long a,b,c;
    if(!aw47_mark_path(p,sizeof p,video))return 0;
    FILE *f=fopen(p,"rb");if(!f)return 0;
    int ok=fgets(line,sizeof line,f)!=NULL;
    if(ok)ok=sscanf(line,"AW47 %llu %llu %llu %lld %lld %lld %c",&s,&t,&d,&a,&b,&c,&tail)==6&&fgetc(f)==EOF&&!ferror(f);
    fclose(f);
    if(!ok||s!=size||t!=stamp||d!=dur)return 0;
    int64_t candidate[3]={a,b,c};if(!aw47_marks_valid(dur,candidate))return 0;
    memcpy(m,candidate,sizeof candidate);return 1;
}
static int aw47_marks_write(const char *video,uint64_t size,uint64_t stamp,uint64_t dur,const int64_t m[3]){
    char p[640],tmp[660];if(!aw47_marks_valid(dur,m)||!aw47_mark_path(p,sizeof p,video))return 0;
    snprintf(tmp,sizeof tmp,"%s.part",p);FILE *f=fopen(tmp,"wb");if(!f)return 0;
    int ok=fprintf(f,"AW47 %llu %llu %llu %lld %lld %lld\n",(unsigned long long)size,(unsigned long long)stamp,(unsigned long long)dur,(long long)m[0],(long long)m[1],(long long)m[2])>0;
    if(fclose(f))ok=0;
    if(ok&&rename(tmp,p)==0)return 1;
    remove(tmp);return 0;
}
#endif
