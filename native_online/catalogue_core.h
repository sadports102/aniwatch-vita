#ifndef CATALOGUE_CORE_H
#define CATALOGUE_CORE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <limits.h>
/* Bounded JSON reader. Each token has an exclusive subtree index. */
#define CAT_TOK_MAX 32768
#define CAT_BODY_MAX (512u*1024u)
typedef struct { int lo,hi,next; char kind; } CatTok;
typedef struct { const char *s; int pos,len,n; CatTok *t; } CatJson;
static void cat_ws(CatJson *j){while(j->pos<j->len && isspace((unsigned char)j->s[j->pos]))j->pos++;}
static int cat_value(CatJson *j,int depth){
    cat_ws(j); if(depth>64||j->n>=CAT_TOK_MAX||j->pos>=j->len)return -1;
    int i=j->n++; CatTok *t=&j->t[i]; t->lo=j->pos; char c=j->s[j->pos++];t->kind=c;
    if(c=='"'){
        int closed=0;while(j->pos<j->len){unsigned char a=j->s[j->pos++];if(a=='"'){closed=1;break;}if(a<32)return -1;if(a=='\\'){if(j->pos>=j->len)return -1;char e=j->s[j->pos++];if(e=='u'){for(int k=0;k<4;k++)if(j->pos>=j->len||!isxdigit((unsigned char)j->s[j->pos++]))return -1;}else if(!strchr("\"\\/bfnrt",e))return -1;}}if(!closed)return -1;
    }else if(c=='{'||c=='['){
        char end=c=='{'?'}':']';cat_ws(j);if(j->pos>=j->len)return -1;
        if(j->s[j->pos]==end)j->pos++;else for(;;){
            cat_ws(j);if(c=='{'){if(j->pos>=j->len||j->s[j->pos]!='"'||cat_value(j,depth+1)<0)return -1;cat_ws(j);if(j->pos>=j->len||j->s[j->pos++]!=':')return -1;}
            if(cat_value(j,depth+1)<0)return -1;cat_ws(j);if(j->pos>=j->len)return -1;char sep=j->s[j->pos++];if(sep==end)break;if(sep!=',')return -1;
        }
    }else{
        while(j->pos<j->len&&!strchr(" \t\r\n,]}",j->s[j->pos]))j->pos++;
        int n=j->pos-t->lo;const char *p=j->s+t->lo;
        if(!((n==4&&!memcmp(p,"null",4))||(n==4&&!memcmp(p,"true",4))||(n==5&&!memcmp(p,"false",5)))){
            int k=0;if(p[k]=='-')k++;if(k>=n||!isdigit((unsigned char)p[k]))return -1;
            if(p[k]=='0')k++;else while(k<n&&isdigit((unsigned char)p[k]))k++;
            if(k<n&&p[k]=='.'){k++;int a=k;while(k<n&&isdigit((unsigned char)p[k]))k++;if(k==a)return -1;}
            if(k<n&&(p[k]=='e'||p[k]=='E')){k++;if(k<n&&(p[k]=='+'||p[k]=='-'))k++;int a=k;while(k<n&&isdigit((unsigned char)p[k]))k++;if(k==a)return -1;}
            if(k!=n)return -1;
        }
    }
    t->hi=j->pos;t->next=j->n;return i;
}
static int cat_parse(CatJson *j,const char *s,CatTok *t){size_t n=strlen(s);if(n>CAT_BODY_MAX)return 0;*j=(CatJson){s,0,(int)n,0,t};if(cat_value(j,0)!=0)return 0;cat_ws(j);return j->pos==j->len;}
static int cat_key(CatJson *j,int obj,const char *key){if(obj<0||obj>=j->n||j->t[obj].kind!='{')return -1;size_t len=strlen(key);for(int i=obj+1;i<j->t[obj].next;){CatTok *k=&j->t[i];int v=k->next;if(v>=j->t[obj].next)return -1;if(k->kind=='"'&&(size_t)(k->hi-k->lo-2)==len&&!memcmp(j->s+k->lo+1,key,len))return v;i=j->t[v].next;}return -1;}
static int cat_int(CatJson *j,int i){if(i<0||i>=j->n)return 0;char *end;long x=strtol(j->s+j->t[i].lo,&end,10);return end==j->s+j->t[i].hi&&x>0&&x<=INT_MAX?(int)x:0;}
static int cat_true(CatJson *j,int i){return i>=0&&i<j->n&&j->t[i].kind=='t';}
static unsigned cat_hex4(const char *p){unsigned v=0;for(int k=0;k<4;k++){unsigned char h=p[k];v=v*16+(unsigned)(isdigit(h)?h-'0':tolower(h)-'a'+10);}return v;}
static void cat_string(CatJson *j,int i,char *out,size_t cap){
 if(!cap)return;out[0]=0;if(i<0||i>=j->n||j->t[i].kind!='"')return;
 size_t w=0;int end=j->t[i].hi-1;
 for(int p=j->t[i].lo+1;p<end;){unsigned char c=j->s[p++];unsigned v=c;unsigned char bytes[4];size_t n=1;
  if(c=='\\'){c=j->s[p++];v=c;if(c=='u'){v=cat_hex4(j->s+p);p+=4;if(v>=0xd800&&v<=0xdbff&&p+6<=end&&j->s[p]=='\\'&&j->s[p+1]=='u'){unsigned low=cat_hex4(j->s+p+2);if(low>=0xdc00&&low<=0xdfff){v=0x10000+((v-0xd800)<<10)+(low-0xdc00);p+=6;}}if(v>=0xd800&&v<=0xdfff)v=0xfffd;}else if(strchr("bfnrt",c))v=' ';
   if(v<32)v=' ';if(v<0x80)bytes[0]=(unsigned char)v;else if(v<0x800){n=2;bytes[0]=0xc0|(v>>6);bytes[1]=0x80|(v&63);}else if(v<0x10000){n=3;bytes[0]=0xe0|(v>>12);bytes[1]=0x80|((v>>6)&63);bytes[2]=0x80|(v&63);}else{n=4;bytes[0]=0xf0|(v>>18);bytes[1]=0x80|((v>>12)&63);bytes[2]=0x80|((v>>6)&63);bytes[3]=0x80|(v&63);}}
  else{bytes[0]=c;if(c>=0xc2&&c<=0xdf)n=2;else if(c>=0xe0&&c<=0xef)n=3;else if(c>=0xf0&&c<=0xf4)n=4;else if(c>=128)bytes[0]='?';if(n>1){if(p+(int)n-1>end){break;}int good=1;for(size_t k=1;k<n;k++)if(((unsigned char)j->s[p+k-1]&0xc0)!=0x80)good=0;if(!good){n=1;bytes[0]='?';}else{memcpy(bytes+1,j->s+p,n-1);p+=(int)n-1;}}}
  if(w+n>=cap)break;memcpy(out+w,bytes,n);w+=n;
 }out[w]=0;
}
static void cat_field(CatJson *j,int obj,const char *key,char *out,size_t cap){cat_string(j,cat_key(j,obj,key),out,cap);}
#define CAT_ROWS 100
typedef struct {
    int id,episodes,year;
    char title[192],canonical[192],status[64],synopsis[1600];
    char local_title[192],alias[3][192];
    char cover[512],banner[512],score[24],genres[192];
    char provider_slug[160];
    int provider_matched,provider_sub_count,provider_dub_count;
} CatAnime;
typedef struct {
    int number,sub_available,dub_available;
    char title[192],aired[40];
} CatEpisode;
typedef struct {
    int height;
    char type[16],quality[32],url[4096];
} CatSource;
/* Kitsu JSON:API IDs are decimal strings, not MAL IDs. */
static int cat_kitsu_id(CatJson *j,int i){char b[32];cat_string(j,i,b,sizeof b);if(!b[0])return 0;for(const char *p=b;*p;p++)if(!isdigit((unsigned char)*p))return 0;char *end;long n=strtol(b,&end,10);return !*end&&n>0&&n<=INT_MAX?(int)n:0;}
static void cat_title(CatJson *j,int attr,char *out,size_t cap){int t=cat_key(j,attr,"titles");cat_field(j,t,"en",out,cap);if(!out[0])cat_field(j,t,"en_us",out,cap);if(!out[0])cat_field(j,t,"en_jp",out,cap);if(!out[0])cat_field(j,attr,"canonicalTitle",out,cap);if(!out[0])cat_field(j,t,"ja_jp",out,cap);}
static char cat_locale[16]="en";
static void cat_metadata_language(const char *lang){snprintf(cat_locale,sizeof cat_locale,"%s",lang?lang:"en");}
static void cat_local_field(CatJson *j,int obj,char *out,size_t cap){
 out[0]=0;if(obj<0||j->t[obj].kind!='{')return;
 const char *alt=!strcmp(cat_locale,"ja")?"ja_jp":!strcmp(cat_locale,"ko")?"ko_kr":!strcmp(cat_locale,"zh-Hant")?"zh_tw":!strcmp(cat_locale,"zh-Hans")?"zh_cn":!strcmp(cat_locale,"pt-BR")?"pt_br":cat_locale;
 cat_field(j,obj,cat_locale,out,cap);if(!out[0])cat_field(j,obj,alt,out,cap);
}
static const char *cat_display_title(const CatAnime *a){return a->local_title[0]?a->local_title:a->title;}
static void cat_anime(CatJson *j,int i,CatAnime *a){
    memset(a,0,sizeof *a);int attr=cat_key(j,i,"attributes");if(attr<0||cat_true(j,cat_key(j,attr,"nsfw")))return;
    a->id=cat_kitsu_id(j,cat_key(j,i,"id"));a->episodes=cat_int(j,cat_key(j,attr,"episodeCount"));
    cat_title(j,attr,a->title,sizeof a->title);cat_field(j,attr,"canonicalTitle",a->canonical,sizeof a->canonical);
    int titles=cat_key(j,attr,"titles");cat_local_field(j,titles,a->local_title,sizeof a->local_title);
    cat_field(j,titles,"en_jp",a->alias[0],sizeof a->alias[0]);cat_field(j,titles,"ja_jp",a->alias[1],sizeof a->alias[1]);cat_field(j,titles,"en_us",a->alias[2],sizeof a->alias[2]);
    char start[24]={0};cat_field(j,attr,"startDate",start,sizeof start);if(strlen(start)>=4&&isdigit((unsigned char)start[0])&&isdigit((unsigned char)start[1])&&isdigit((unsigned char)start[2])&&isdigit((unsigned char)start[3]))a->year=(start[0]-'0')*1000+(start[1]-'0')*100+(start[2]-'0')*10+(start[3]-'0');
    cat_field(j,attr,"status",a->status,sizeof a->status);cat_field(j,attr,"synopsis",a->synopsis,sizeof a->synopsis);if(!a->synopsis[0])cat_field(j,attr,"description",a->synopsis,sizeof a->synopsis);
    char localized[1600];cat_local_field(j,cat_key(j,attr,"synopsis"),localized,sizeof localized);if(!localized[0])cat_local_field(j,cat_key(j,attr,"description"),localized,sizeof localized);if(!localized[0]&&!a->synopsis[0]){int ob=cat_key(j,attr,"synopsis");cat_field(j,ob,"en",localized,sizeof localized);if(!localized[0])cat_field(j,ob,"en_us",localized,sizeof localized);if(!localized[0]){ob=cat_key(j,attr,"description");cat_field(j,ob,"en",localized,sizeof localized);if(!localized[0])cat_field(j,ob,"en_us",localized,sizeof localized);}}if(localized[0])snprintf(a->synopsis,sizeof a->synopsis,"%s",localized);
    int image=cat_key(j,attr,"posterImage");cat_field(j,image,"small",a->cover,sizeof a->cover);if(!a->cover[0])cat_field(j,image,"medium",a->cover,sizeof a->cover);if(!a->cover[0])cat_field(j,image,"tiny",a->cover,sizeof a->cover);if(!a->cover[0])cat_field(j,image,"original",a->cover,sizeof a->cover);
    cat_field(j,attr,"averageRating",a->score,sizeof a->score);
    cat_field(j,cat_key(j,attr,"coverImage"),"small",a->banner,sizeof a->banner);
}
static int cat_animes(CatJson *j,CatAnime *a,int max){int d=cat_key(j,0,"data"),n=0;if(d<0||j->t[d].kind!='[')return -1;for(int i=d+1;i<j->t[d].next&&n<max;i=j->t[i].next){cat_anime(j,i,&a[n]);if(a[n].id&&a[n].title[0])n++;}return n;}
static int cat_episodes(CatJson *j,CatEpisode *e,int max){int d=cat_key(j,0,"data"),n=0;if(d<0||j->t[d].kind!='[')return -1;for(int i=d+1;i<j->t[d].next&&n<max;i=j->t[i].next){int attr=cat_key(j,i,"attributes");memset(&e[n],0,sizeof e[n]);e[n].number=cat_int(j,cat_key(j,attr,"number"));cat_title(j,attr,e[n].title,sizeof e[n].title);cat_field(j,attr,"airdate",e[n].aired,sizeof e[n].aired);if(e[n].number){if(!e[n].title[0])snprintf(e[n].title,sizeof e[n].title,"Episode %d",e[n].number);n++;}}return n;}
/* AniLight JSON helpers. These parse only public catalogue/availability fields;
 * opaque media tokens are handled by the provider adapter, never logged. */
static int cat_array_count(CatJson *j,int arr){
    if(arr<0||arr>=j->n||j->t[arr].kind!='[')return 0;
    int n=0;for(int i=arr+1;i<j->t[arr].next;i=j->t[i].next)n++;
    return n;
}
static int cat_array_at(CatJson *j,int arr,int wanted){
    if(arr<0||arr>=j->n||j->t[arr].kind!='['||wanted<0)return -1;
    int n=0;for(int i=arr+1;i<j->t[arr].next;i=j->t[i].next,n++)if(n==wanted)return i;
    return -1;
}
static int cat_number(CatJson *j,int i){
    if(i<0||i>=j->n)return 0;
    if(j->t[i].kind=='"')return cat_kitsu_id(j,i);
    return cat_int(j,i);
}
static void cat_normalize_title(const char *in,char *out,size_t cap){
    size_t n=0;if(!cap)return;for(;*in&&n+1<cap;in++){
        unsigned char c=(unsigned char)*in;
        if(c<128&&isalnum(c))out[n++]=(char)tolower(c);
    }out[n]=0;
}
static int cat_same_title(const char *a,const char *b){
    char x[256],y[256];cat_normalize_title(a,x,sizeof x);cat_normalize_title(b,y,sizeof y);
    int nonascii=0;for(const unsigned char *p=(const unsigned char*)a;*p;p++)if(*p>=128)nonascii=1;for(const unsigned char *p=(const unsigned char*)b;*p;p++)if(*p>=128)nonascii=1;
    if (!nonascii && x[0] && y[0]) return !strcmp(x,y);
    return a && b && *a && *b && !strcasecmp(a,b);
}
typedef struct {
    char slug[160],english[192],romaji[192],native_title[192];
    int anilist_id,mal_id,year;
} CatAniLightRow;
static void cat_anilight_row(CatJson *j,int i,CatAniLightRow *r){
    memset(r,0,sizeof *r);cat_field(j,i,"slug",r->slug,sizeof r->slug);
    r->anilist_id=cat_number(j,cat_key(j,i,"anilistId"));r->mal_id=cat_number(j,cat_key(j,i,"idMal"));r->year=cat_number(j,cat_key(j,i,"seasonYear"));
    int t=cat_key(j,i,"title");cat_field(j,t,"english",r->english,sizeof r->english);cat_field(j,t,"romaji",r->romaji,sizeof r->romaji);cat_field(j,t,"native",r->native_title,sizeof r->native_title);
}
/* Match only exact normalized titles and, when both exist, the same year.
 * Multiple exact matches are rejected rather than guessing between seasons. */
static int cat_anilight_match(CatJson *j,const CatAnime *a,char *slug,size_t cap){
    int arr=0;if(j->t[0].kind!='[')return 0;int count=cat_array_count(j,arr),matches=0;char found[160]={0};
    for(int k=0;k<count;k++){
        CatAniLightRow r;cat_anilight_row(j,cat_array_at(j,arr,k),&r);if(!r.slug[0])continue;
        if(a->year&&r.year&&a->year!=r.year)continue;
        int hit=cat_same_title(a->title,r.english)||cat_same_title(a->title,r.romaji)||cat_same_title(a->title,r.native_title)||
                cat_same_title(a->canonical,r.english)||cat_same_title(a->canonical,r.romaji)||cat_same_title(a->canonical,r.native_title);
        for(int z=0;z<3&&!hit;z++)hit=cat_same_title(a->alias[z],r.english)||cat_same_title(a->alias[z],r.romaji)||cat_same_title(a->alias[z],r.native_title);
        if(!hit)continue;matches++;snprintf(found,sizeof found,"%s",r.slug);
    }
    if(matches!=1||strlen(found)>=cap)return 0;snprintf(slug,cap,"%s",found);return 1;
}
static int cat_anilight_episode_flags(CatJson *j,CatEpisode *eps,int n){
    int arr=cat_key(j,0,"episodes");if(arr<0||j->t[arr].kind!='[')return 0;
    for(int i=0;i<n;i++)eps[i].sub_available=eps[i].dub_available=0;
    int rows=cat_array_count(j,arr);
    for(int k=0;k<rows;k++){
        int item=cat_array_at(j,arr,k),number=0,sub=0,dub=0;
        if(item>=0&&j->t[item].kind=='{'){
            number=cat_number(j,cat_key(j,item,"number"));if(!number)number=cat_number(j,cat_key(j,item,"epNum"));
            sub=cat_true(j,cat_key(j,item,"sub"))||cat_true(j,cat_key(j,item,"subReleased"));
            dub=cat_true(j,cat_key(j,item,"dub"))||cat_true(j,cat_key(j,item,"dubReleased"));
        }else if(item>=0){number=cat_number(j,item);sub=number>0;}
        if(!number)continue;
        for(int e=0;e<n;e++)if(eps[e].number==number){eps[e].sub_available=sub;eps[e].dub_available=dub;break;}
    }
    return rows;
}
static int cat_anilight_cache_flags(CatJson *j,unsigned char *sub,unsigned char *dub,size_t cap){
    int arr=cat_key(j,0,"episodes");if(arr<0||j->t[arr].kind!='['||!sub||!dub||cap<2)return -1;
    memset(sub,0,cap);memset(dub,0,cap);int rows=cat_array_count(j,arr);
    for(int k=0;k<rows;k++){
        int item=cat_array_at(j,arr,k),number=0,s=0,d=0;
        if(item>=0&&j->t[item].kind=='{'){
            number=cat_number(j,cat_key(j,item,"number"));if(!number)number=cat_number(j,cat_key(j,item,"epNum"));
            s=cat_true(j,cat_key(j,item,"sub"))||cat_true(j,cat_key(j,item,"subReleased"));
            d=cat_true(j,cat_key(j,item,"dub"))||cat_true(j,cat_key(j,item,"dubReleased"));
        }else if(item>=0){number=cat_number(j,item);s=number>0;}
        if(number>0&&(size_t)number<cap){sub[number]=(unsigned char)(s!=0);dub[number]=(unsigned char)(d!=0);}
    }
    return rows;
}
static void cat_anilight_apply_flags(CatEpisode *eps,int n,const unsigned char *sub,const unsigned char *dub,size_t cap){
    for(int i=0;i<n;i++){int ep=eps[i].number;eps[i].sub_available=ep>0&&(size_t)ep<cap?sub[ep]!=0:0;eps[i].dub_available=ep>0&&(size_t)ep<cap?dub[ep]!=0:0;}
}
static int cat_anilight_session_token(CatJson *j,char *out,size_t cap){
    cat_field(j,0,"sessionToken",out,cap);return out[0]!=0;
}
static int cat_quality_height(const char *quality){
    int h=0;for(const unsigned char *p=(const unsigned char*)quality;*p;p++)if(isdigit(*p)){h=h*10+(*p-'0');if(h>9999)return 0;}
    return h>=100&&h<=4320?h:0;
}
static int cat_latest_episodes(CatJson *j,CatAnime *anime,int *numbers,char (*titles)[192],char (*airdates)[40],int max){
    int data=cat_key(j,0,"data"),included=cat_key(j,0,"included"),n=0;
    if(data<0||j->t[data].kind!='['||included<0||j->t[included].kind!='[')return -1;
    for(int i=data+1;i<j->t[data].next&&n<max;i=j->t[i].next){
        int attr=cat_key(j,i,"attributes"),rel=cat_key(j,i,"relationships");
        int media=cat_key(j,rel,"media"),md=cat_key(j,media,"data");
        int anime_id=cat_kitsu_id(j,cat_key(j,md,"id"));if(!anime_id)continue;
        int found=-1;
        for(int k=included+1;k<j->t[included].next;k=j->t[k].next){
            if(j->t[k].kind!='{')continue;
            char type[32];cat_field(j,k,"type",type,sizeof type);
            if(strcmp(type,"anime"))continue;
            if(cat_kitsu_id(j,cat_key(j,k,"id"))==anime_id){found=k;break;}
        }
        if(found<0)continue;
        CatAnime item;cat_anime(j,found,&item);if(!item.id||!item.title[0])continue;
        anime[n]=item;numbers[n]=cat_int(j,cat_key(j,attr,"number"));
        cat_field(j,attr,"canonicalTitle",titles[n],192);
        if(!titles[n][0])snprintf(titles[n],192,"Episode %d",numbers[n]);
        cat_field(j,attr,"airdate",airdates[n],40);
        n++;
    }
    return n;
}
static int cat_more(CatJson *j){int i=cat_key(j,cat_key(j,0,"links"),"next");return i>=0&&j->t[i].kind=='"'&&j->t[i].hi-j->t[i].lo>2;}
/* Explicit operator supplied URLs only. No extraction, token reconstruction,
   or fallback to a different episode, language or resolution. */
static int cat_https(const char *s){if(strncmp(s,"https://",8)||!s[8]||strlen(s)>=4095)return 0;for(;*s;s++)if((unsigned char)*s<=32||(unsigned char)*s==127)return 0;return 1;}
static int cat_source(FILE *f,int id,int ep,int dub,int height,char *out,size_t cap){
    char line[4608],lang[8],u[4096],extra;int a,b,h,found=0;if(!cap)return 0;out[0]=0;if(!f)return 0;
    while(fgets(line,sizeof line,f)){if(!strchr(line,'\n')&&!feof(f)){int c;while((c=fgetc(f))!=EOF&&c!='\n'){}continue;}
        if(line[0]=='#')continue;
        if(sscanf(line,"%d %d %7s %d %4095s %c",&a,&b,lang,&h,u,&extra)!=5)continue;
        if(a!=id||b!=ep||h!=height||strcmp(lang,dub?"dub":"sub")||!cat_https(u)||strlen(u)>=cap)continue;
        if(found){out[0]=0;return 0;}strcpy(out,u);found=1;
    }return found;
}
#endif
