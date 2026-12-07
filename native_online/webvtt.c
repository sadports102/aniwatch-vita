#include "webvtt.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static char *line_next(char **p) {
    if (!*p || !**p) return NULL;
    char *s=*p,*q=s; while(*q && *q!='\n' && *q!='\r') q++;
    if(*q){ char c=*q; *q++=0; if(c=='\r'&&*q=='\n') q++; } *p=q; return s;
}
static int blank(const char *s){while(*s==' '||*s=='\t')s++;return !*s;}
static int starts(const char *s,const char *p){size_t n=strlen(p);return !strncmp(s,p,n)&&(!s[n]||s[n]==' '||s[n]=='\t');}
static int two(const char **p,unsigned *v){const char *s=*p;if(!isdigit((unsigned char)s[0])||!isdigit((unsigned char)s[1]))return 0;*v=(unsigned)(s[0]-'0')*10+(unsigned)(s[1]-'0');*p=s+2;return 1;}
static int stamp(const char **p,uint64_t *out){
    const char *s=*p;uint64_t first=0,h=0;unsigned n=0,m=0,sec=0,ms=0;
    while(isdigit((unsigned char)*s)){if(++n>9)return 0;first=first*10+(unsigned)(*s++-'0');}
    if(n<2||*s++!=':')return 0;
    if(!two(&s,&m))return 0;
    if(*s==':'){s++;h=first;if(!two(&s,&sec))return 0;}
    else{if(n!=2||first>59)return 0;sec=m;m=(unsigned)first;}
    if(m>59||sec>59||*s++!='.')return 0;
    for(int i=0;i<3;i++){if(!isdigit((unsigned char)*s))return 0;ms=ms*10+(unsigned)(*s++-'0');}
    *out=((h*60+m)*60+sec)*1000+ms;*p=s;return 1;
}
static int timing(const char *s,uint64_t *a,uint64_t *b){
    if(!stamp(&s,a)||(*s!=' '&&*s!='\t'))return 0;
    while(*s==' '||*s=='\t')s++;
    if(strncmp(s,"-->",3))return 0;
    s+=3;if(*s!=' '&&*s!='\t')return 0;
    while(*s==' '||*s=='\t')s++;
    return stamp(&s,b)&&(!*s||*s==' '||*s=='\t')&&*b>*a;
}
/* Flatten WebVTT markup for simple native text rendering; no HTML execution. */
static int append_text(char *dst,size_t *used,const char *src){
    static const struct {const char *s,*r;} entities[]={{"&amp;","&"},{"&lt;","<"},{"&gt;",">"},{"&nbsp;","\xc2\xa0"},{"&lrm;","\xe2\x80\x8e"},{"&rlm;","\xe2\x80\x8f"}};
    if(*used){if(*used>=AW_VTT_MAX_TEXT)return 0;dst[(*used)++]='\n';}
    while(*src){
        if(*src=='<'){const char *e=strchr(src,'>');if(e){src=e+1;continue;}}
        int found=0;
        if(*src=='&')for(size_t i=0;i<sizeof entities/sizeof *entities;i++){size_t n=strlen(entities[i].s),r=strlen(entities[i].r);if(!strncmp(src,entities[i].s,n)){if(*used+r>AW_VTT_MAX_TEXT)return 0;memcpy(dst+*used,entities[i].r,r);*used+=r;src+=n;found=1;break;}}
        if(found)continue;
        if(*used>=AW_VTT_MAX_TEXT)return 0;
        dst[(*used)++]=*src++;
    } dst[*used]=0;return 1;
}
void aw_vtt_free(AwVtt *t){if(!t)return;for(size_t i=0;i<t->count;i++)free(t->cues[i].text);free(t->cues);t->cues=NULL;t->count=0;}
int aw_vtt_parse(AwVtt *t,const char *data,size_t len){
    if(!t||!data||!len||len>AW_VTT_MAX_FILE||memchr(data,0,len))return -1;
    char *buf=malloc(len+1);if(!buf)return -1;memcpy(buf,data,len);buf[len]=0;
    char *p=buf;if(len>=3&&!memcmp(p,"\xef\xbb\xbf",3))p+=3;
    AwVtt tmp={0};char *s=line_next(&p);size_t cap=0;
    if(!s||!starts(s,"WEBVTT"))goto fail;
    while((s=line_next(&p))&&!blank(s)){} /* header metadata */
    while((s=line_next(&p))){
        if(blank(s))continue;
        if(starts(s,"NOTE")||starts(s,"STYLE")||starts(s,"REGION")){while((s=line_next(&p))&&!blank(s)){}continue;}
        uint64_t a,b; if(!timing(s,&a,&b)){s=line_next(&p);if(!s)break;if(blank(s))continue;if(!timing(s,&a,&b)){while((s=line_next(&p))&&!blank(s)){}continue;}}
        char text[AW_VTT_MAX_TEXT+1]={0};size_t used=0;
        while((s=line_next(&p))&&!blank(s)){if(!append_text(text,&used,s))goto fail;}
        if(!used)continue;
        if(tmp.count==AW_VTT_MAX_CUES)goto fail;
        if(tmp.count==cap){size_t nc=cap?cap*2:32;AwVttCue *q=realloc(tmp.cues,nc*sizeof *q);if(!q)goto fail;tmp.cues=q;cap=nc;}
        char *copy=malloc(used+1);if(!copy)goto fail;memcpy(copy,text,used+1);
        tmp.cues[tmp.count++]=(AwVttCue){a,b,copy};
    }
    free(buf);aw_vtt_free(t);*t=tmp;return 0;
fail: free(buf);aw_vtt_free(&tmp);return -1;
}
size_t aw_vtt_active(const AwVtt *t,uint64_t pos,const AwVttCue **out,size_t cap){size_t n=0;if(!t)return 0;for(size_t i=0;i<t->count;i++){const AwVttCue *c=t->cues+i;if(c->start_ms<=pos&&pos<c->end_ms){if(out&&n<cap)out[n]=c;n++;}}return n;}
