#ifndef AW_CAPTION_TRACKS_H
#define AW_CAPTION_TRACKS_H
/* Provider metadata only. No guessed endpoint calls or arbitrary caption hosts. */
#define AW_CAPTION_MAX 32
#define AW_CAPTION_PREFIX "https://api.anilight.live/api/proxy/captions?token="
typedef struct { char lang[64]; char code[64]; char url[4096]; } AwCaptionTrack;
typedef struct { AwCaptionTrack items[AW_CAPTION_MAX]; int count; } AwCaptionList;
static AwCaptionList aw_cap_primary,aw_cap_backup;
static const AwCaptionList *aw_cap_selected;
static void aw_cap_reset(void){memset(&aw_cap_primary,0,sizeof aw_cap_primary);memset(&aw_cap_backup,0,sizeof aw_cap_backup);aw_cap_selected=NULL;}
/* No credentials, arbitrary hosts, query additions, or control characters. */
static int aw_cap_url(const char *raw,char *out,size_t cap){
    const char *t=raw;size_t prefix=strlen(AW_CAPTION_PREFIX);
    if(!strncmp(t,AW_CAPTION_PREFIX,prefix))t+=prefix;
    size_t n=strlen(t);if(!n||n>3000||prefix+n>=cap)return 0;
    for(size_t i=0;i<n;i++){
        unsigned char c=t[i];
        if(isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~'||c=='='||c=='+'||c=='/')continue;
        if(c=='%'&&i+2<n&&isxdigit((unsigned char)t[i+1])&&isxdigit((unsigned char)t[i+2])){i+=2;continue;}
        return 0;
    }
    /* Raw tokens may contain base64 punctuation; encode them as a query value. */
    memcpy(out,AW_CAPTION_PREFIX,prefix);size_t w=prefix;
    int already_url=raw!=t;
    for(size_t i=0;i<n;i++){
        unsigned char c=t[i];
        if(c=='%'||isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~'||(already_url&&(c=='='||c=='+'||c=='/'))){if(w+1>=cap)return 0;out[w++]=c;}
        else {if(w+3>=cap)return 0;snprintf(out+w,4,"%%%02X",c);w+=3;}
    }out[w]=0;return 1;
}
static int aw_cap_read(CatJson *j,int i,char *out,size_t cap){
    if(i<0||i>=j->n||j->t[i].kind!='"'||(size_t)(j->t[i].hi-j->t[i].lo-2)>=cap){if(cap)out[0]=0;return 0;}
    cat_string(j,i,out,cap);return out[0]!=0;
}
static void aw_cap_add(AwCaptionList *l,const char *lang,const char *code,const char *raw){
    if(l->count>=AW_CAPTION_MAX||!lang||!*lang||strlen(lang)>=sizeof l->items[0].lang)return;
    for(const unsigned char *p=(const unsigned char*)lang;*p;p++)if(*p<32||*p==127)return;
    AwCaptionTrack *t=&l->items[l->count];if(!aw_cap_url(raw,t->url,sizeof t->url))return;
    for(int i=0;i<l->count;i++)if(!strcmp(l->items[i].url,t->url))return;
    snprintf(t->lang,sizeof t->lang,"%s",lang);snprintf(t->code,sizeof t->code,"%s",code?code:lang);l->count++;
}
static void aw_cap_row(CatJson *j,int row,const char *key,AwCaptionList *l){
    char lang[64]={0},label[64]={0},raw[4096]={0};
    if(j->t[row].kind=='"'){if(key&&aw_cap_read(j,row,raw,sizeof raw))aw_cap_add(l,key,key,raw);return;}
    if(j->t[row].kind!='{')return;
    const char *langs[]={"language","lang","code","srclang"};
    const char *values[]={"token","url","src","file"};
    for(unsigned i=0;i<sizeof langs/sizeof *langs&&!lang[0];i++)aw_cap_read(j,cat_key(j,row,langs[i]),lang,sizeof lang);
    if(!lang[0]&&key)snprintf(lang,sizeof lang,"%s",key);
    aw_cap_read(j,cat_key(j,row,"label"),label,sizeof label);
    for(unsigned i=0;i<sizeof values/sizeof *values&&!raw[0];i++)aw_cap_read(j,cat_key(j,row,values[i]),raw,sizeof raw);
    if(raw[0])aw_cap_add(l,label[0]?label:lang,lang,raw);
}
static void aw_cap_container(CatJson *j,int a,AwCaptionList *l){
    if(a<0||a>=j->n)return;
    if(j->t[a].kind=='['){for(int i=a+1;i<j->t[a].next;i=j->t[i].next)aw_cap_row(j,i,NULL,l);}
    else if(j->t[a].kind=='{'){
        for(int i=a+1;i<j->t[a].next;){int v=j->t[i].next;char key[64];if(v>=j->t[a].next)break;
            if(aw_cap_read(j,i,key,sizeof key))aw_cap_row(j,v,key,l);i=j->t[v].next;}
    }
}
static void aw_cap_collect(CatJson *j,AwCaptionList *l){
    const char *keys[]={"captions","subtitles","tracks","subtitleTracks","captionTracks"};
    int roots[]={0,cat_key(j,0,"data")};
    for(unsigned r=0;r<sizeof roots/sizeof *roots;r++)for(unsigned k=0;k<sizeof keys/sizeof *keys;k++){
        int a=cat_key(j,roots[r],keys[k]);if(a>=0){int before=l->count;aw_cap_container(j,a,l);logmsg("CAPTION metadata field=%s kind=%c accepted=%d",keys[k],j->t[a].kind,l->count-before);}
    }
    logmsg("CAPTION discovered tracks=%d (credentials omitted)",l->count);
    for(int i=0;i<l->count;i++)logmsg("CAPTION track=%d label=%s",i,l->items[i].lang);
}
/* Recognize common English full/forced labels without defaulting to other languages. */
static int aw_cap_kind(const AwCaptionTrack *t){
    char a[64],b[64];
    for(size_t i=0;i<sizeof a;i++){a[i]=(char)tolower((unsigned char)t->lang[i]);b[i]=(char)tolower((unsigned char)t->code[i]);}
    a[63]=b[63]=0;
    int english=!strcmp(a,"en")||!strncmp(a,"en ",3)||!strncmp(a,"en(",3)||!strncmp(a,"en-",3)||!strncmp(a,"en_",3)||!strncmp(a,"english",7)||!strcmp(b,"en")||!strncmp(b,"en-",3)||!strncmp(b,"en_",3)||!strncmp(b,"english",7);
    if(!strcmp(a,"forced")||!strcmp(a,"signs")||!strcmp(a,"signs & songs")||!strcmp(a,"signs and songs"))return 2;
    if(english&&(strstr(a,"forced")||strstr(a,"sign")||strstr(b,"forced")||strstr(b,"sign")))return 2;
    return english?1:0;
}
static int aw_cap_pick(const AwCaptionList *l,const char *preferred,int dub){
    if(!l||!l->count)return -1;
    if(preferred&&*preferred){
        for(int i=0;i<l->count;i++)if(!strcasecmp(l->items[i].lang,preferred))return i;
        for(int i=0;i<l->count;i++)if(!strcasecmp(l->items[i].code,preferred)&&aw_cap_kind(&l->items[i])==(dub?2:1))return i;
    }
    for(int k=0;k<2;k++)for(int i=0;i<l->count;i++)if(aw_cap_kind(&l->items[i])==(dub?(k?1:2):(k?2:1)))return i;
    return -1;
}
#endif
