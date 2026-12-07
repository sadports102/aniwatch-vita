#ifndef AW_ONLINE_MARKS_H
#define AW_ONLINE_MARKS_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static inline void aw_marks_clear(int64_t m[3]){m[0]=m[1]=m[2]=-1;}
static inline int aw_marks_valid(const int64_t m[3],uint64_t dur){
    if(!dur||dur>INT64_MAX)return 0;
    for(int i=0;i<3;i++)if(m[i]<-1||(m[i]>=0&&(uint64_t)m[i]>=dur))return 0;
    return (m[1]<0||(m[0]>=0&&m[1]-m[0]>1000))&&(m[2]<0||dur-(uint64_t)m[2]>=3000);
}
static inline int aw_marks_set(int64_t m[3],int row,uint64_t t,uint64_t dur){
    if(row==3){aw_marks_clear(m);return 1;}
    if(row<0||row>2||!dur||t>=dur||dur>INT64_MAX)return 0;
    int64_t n[3];memcpy(n,m,sizeof n);n[row]=(int64_t)t;
    if(row==0&&n[1]>=0&&n[1]-n[0]<=1000)n[1]=-1;
    if(row==1&&n[0]<0)n[0]=0;
    if(!aw_marks_valid(n,dur))return 0;
    memcpy(m,n,sizeof n);return 1;
}
static inline int aw_marks_section(const int64_t m[3],uint64_t pos,uint64_t dur,unsigned used){
    if(!aw_marks_valid(m,dur)||pos>=dur)return -1;
    if(!(used&1)&&m[1]>=0&&pos>=(uint64_t)m[0]&&pos<(uint64_t)(m[1]-1000))return 0;
    if(!(used&2)&&m[2]>=0&&pos>=(uint64_t)m[2]&&dur-pos>1500)return 1;
    return -1;
}
static inline int aw_marks_load(const char *path,uint64_t dur,int64_t m[3]){
    aw_marks_clear(m);FILE *fp=fopen(path,"r");if(!fp)return 0;
    unsigned long long d=0;long long a,b,c;int n=fscanf(fp,"AW1 %llu %lld %lld %lld",&d,&a,&b,&c);fclose(fp);
    if(n!=4||!d||(d>dur?d-dur:dur-d)>2000)return 0;
    int64_t v[3]={a,b,c};if(!aw_marks_valid(v,dur))return 0;memcpy(m,v,sizeof v);return 1;
}
static inline int aw_marks_save(const char *path,uint64_t dur,const int64_t m[3]){
    if(!aw_marks_valid(m,dur))return 0;
    char tmp[256],bak[256];if(snprintf(tmp,sizeof tmp,"%s.tmp",path)>=(int)sizeof tmp||snprintf(bak,sizeof bak,"%s.bak",path)>=(int)sizeof bak)return 0;
    FILE *fp=fopen(tmp,"w");if(!fp)return 0;
    int ok=fprintf(fp,"AW1 %llu %lld %lld %lld\n",(unsigned long long)dur,(long long)m[0],(long long)m[1],(long long)m[2])>0;
    if(fclose(fp)!=0)ok=0;
    if(!ok){remove(tmp);return 0;}
    if(rename(tmp,path)==0)return 1;
    remove(bak);if(rename(path,bak)!=0){remove(tmp);return 0;}
    if(rename(tmp,path)!=0){rename(bak,path);remove(tmp);return 0;}
    remove(bak);return 1;
}
#endif
