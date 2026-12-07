#ifndef AW_IMPORT47_H
#define AW_IMPORT47_H
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
typedef struct { char title[112]; int movie,season,episode; } AwImport47;
static int aw47_safe_name(const char *s){
    size_t n=strlen(s);if(!n||n>100||s[0]=='.'||s[0]==' '||s[n-1]=='.'||s[n-1]==' ')return 0;
    for(size_t i=0;i<n;i++)if((unsigned char)s[i]<32||strchr("/\\:*?\"<>|",s[i]))return 0;
    return 1;
}
static int aw47_num(const char **p,int max){int n=0,k=0;while(isdigit((unsigned char)**p)){if(++k>4)return 0;n=n*10+*(*p)++-'0';}return k&&n>0&&n<=max?n:0;}
/* Only unambiguous explicit patterns. No guessed resolution/year-as-episode. */
static int aw47_parse(const char *input,AwImport47 *o){
    char b[256];size_t n=strlen(input);memset(o,0,sizeof *o);
    if(!n||n>=sizeof b)return 0;
    memcpy(b,input,n+1);if(n>4&&(!strcasecmp(b+n-4,".mp4")||!strcasecmp(b+n-4,".mkv")))b[n-=4]=0;
    const char *start=b;while(*start==' ')start++;
    if(!strncasecmp(start,"Movie: ",7)){start+=7;o->movie=1;o->season=1;o->episode=1;}
    const char *end=start+strlen(start);
    if(!o->movie){
        const char *chosen=NULL;
        for(const char *p=start;*p;p++){
            if(p==start||!(p[-1]==' '||p[-1]=='_'||p[-1]=='.')||tolower((unsigned char)*p)!='s')continue;
            const char *q=p+1;int s=aw47_num(&q,99);if(!s||tolower((unsigned char)*q)!='e')continue;
            q++;int e=aw47_num(&q,9999);if(!e||(*q&&*q!=' '&&*q!='_'&&*q!='['&&*q!='('))continue;
            if(chosen)return 0;
            chosen=p;o->season=s;o->episode=e;
            /* Only optional bracket/parenthesis release tags, not ranges or titles. */
            while(*q==' '||*q=='_')q++;
            while(*q=='['||*q=='('){char close=*q++=='['?']':')';while(*q&&*q!=close)q++;if(!*q)return 0;q++;while(*q==' ')q++;}
            if(*q)return 0;
        }
        if(!chosen){ /* Title - 01, optionally followed by release tags */
            const char *p=NULL;for(const char *q=start;(q=strstr(q," - "));q+=3)p=q;
            if(!p)return 0;
            const char *q=p+3;int e=aw47_num(&q,9999);if(!e)return 0;
            while(*q==' ')q++;
            while(*q=='['||*q=='('){char close=*q++=='['?']':')';while(*q&&*q!=close)q++;if(!*q)return 0;q++;while(*q==' ')q++;}
            if(*q)return 0;
            chosen=p;o->season=1;o->episode=e;
        }
        end=chosen;
    }
    /* Trim common delimiter and leading release-group tags. */
    while(start<end&&*start=='['){const char *q=strchr(start,']');if(!q||q>=end)return 0;start=q+1;while(*start==' ')start++;}
    while(end>start&&(end[-1]==' '||end[-1]=='_'||end[-1]=='.'||end[-1]=='-'))end--;
    size_t len=(size_t)(end-start);if(!len||len>=sizeof o->title)return 0;
    memcpy(o->title,start,len);o->title[len]=0;
    return aw47_safe_name(o->title);
}
#endif
