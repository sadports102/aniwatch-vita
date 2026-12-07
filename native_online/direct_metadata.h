#ifndef AW_DIRECT_METADATA_H
#define AW_DIRECT_METADATA_H
/* Direct public metadata. No media resolving, no embedded credentials. */
#include "catalogue_core.h"
#include <curl/curl.h>
#define DM_MAX 12
#define DM_CAP CAT_BODY_MAX
#define DM_CA "app0:stream_ca.pem"
#define DM_TOKEN "ux0:data/aniwatch/system/tmdb_token.txt"
typedef struct {int id,year; char src[8],type[24],title[192],original[192],alias[192],synopsis[1600],cover[512],banner[512],score[24],status[64],genres[192];} DMItem;
typedef struct {char *p;size_t n;} DMBody;
typedef struct {const void *ca;size_t ca_len; volatile int *cancel; void (*log)(const char *,...); long timeout; int (*cancel_check)(void);} DMNet;
static size_t dm_recv(char *p,size_t s,size_t n,void *v){DMBody *b=v;if(s&&n>(DM_CAP-b->n)/s)return 0;size_t k=s*n;memcpy(b->p+b->n,p,k);b->n+=k;b->p[b->n]=0;return k;}
static int dm_cancelled(DMNet *n){return (n->cancel&&*n->cancel)||(n->cancel_check&&n->cancel_check());}
static int dm_abort(void *v,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d){(void)a;(void)b;(void)c;(void)d;DMNet *n=v;return dm_cancelled(n);}
static int dm_token(char *out,size_t cap){FILE *f=fopen(DM_TOKEN,"r");out[0]=0;if(!f)return 0;int ok=fgets(out,cap,f)!=NULL;fclose(f);out[strcspn(out,"\r\n")]=0;size_t n=strlen(out);if(!ok||n<16||n>=cap-1)return 0;for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)out[i])&&out[i]!='.'&&out[i]!='_'&&out[i]!='-')return 0;return 1;}
static int dm_get(DMNet *net,const char *provider,const char *url,const char *post, const char *bearer,DMBody *b){
 b->p=NULL;b->n=0;if(dm_cancelled(net)||strncmp(url,"https://",8)||!net->ca||!net->ca_len)return 0;
 CURL *c=curl_easy_init();struct curl_slist *h=NULL;long status=0;CURLcode rc=CURLE_FAILED_INIT;int ok=0;char auth[1200];
 if(!c)return 0;b->p=malloc(DM_CAP+1);if(!b->p)goto done;b->p[0]=0;
 h=curl_slist_append(NULL,!strcmp(provider,"kitsu")?"Accept: application/vnd.api+json":!strcmp(provider,"art")?"Accept: image/jpeg, image/png":"Accept: application/json");if(!h)goto done;
 if(post){struct curl_slist *q=curl_slist_append(h,"Content-Type: application/json");if(!q)goto done;h=q;curl_easy_setopt(c,CURLOPT_POSTFIELDS,post);}
 if(bearer){snprintf(auth,sizeof auth,"Authorization: Bearer %s",bearer);struct curl_slist *q=curl_slist_append(h,auth);if(!q)goto done;h=q;}
 struct curl_blob ca={.data=(void*)net->ca,.len=net->ca_len,.flags=CURL_BLOB_NOCOPY};if(curl_easy_setopt(c,CURLOPT_CAINFO_BLOB,&ca)!=CURLE_OK)goto done;
 curl_easy_setopt(c,CURLOPT_HTTPHEADER,h);curl_easy_setopt(c,CURLOPT_URL,url);curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);curl_easy_setopt(c,CURLOPT_PROTOCOLS,(long)CURLPROTO_HTTPS);curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(c,CURLOPT_PROXY,"");curl_easy_setopt(c,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);curl_easy_setopt(c,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,net->timeout&&net->timeout<5?net->timeout:5L);curl_easy_setopt(c,CURLOPT_TIMEOUT,net->timeout?net->timeout:12L);curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_USERAGENT,"Aniwatch-Vita/0.2.0 (metadata client)");curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"gzip");curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,dm_recv);curl_easy_setopt(c,CURLOPT_WRITEDATA,b);curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,dm_abort);curl_easy_setopt(c,CURLOPT_XFERINFODATA,net);
 rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);ok=rc==CURLE_OK&&status==200&&b->n>0;
 done: if(net->log)net->log("META direct provider=%s HTTP=%ld curl=%d bytes=%u",provider,status,(int)rc,(unsigned)b->n);curl_slist_free_all(h);curl_easy_cleanup(c);if(!ok){free(b->p);b->p=NULL;b->n=0;}return ok;
}
static void dm_copy(char *d,size_t n,const char *s){snprintf(d,n,"%s",s?s:"");}
static int dm_year(const char *s){return strlen(s)>=4&&isdigit((unsigned char)s[0])&&isdigit((unsigned char)s[1])&&isdigit((unsigned char)s[2])&&isdigit((unsigned char)s[3])?atoi(s):0;}
static int dm_year_field(CatJson *j,int i,const char *key){char s[40];cat_field(j,i,key,s,sizeof s);return dm_year(s);}
static void dm_number_text(CatJson *j,int i,char *o,size_t cap){o[0]=0;if(i<0||i>=j->n)return;if(j->t[i].kind=='"'){cat_string(j,i,o,cap);return;}int n=j->t[i].hi-j->t[i].lo;if(n>0&&(size_t)n<cap&&strspn(j->s+j->t[i].lo,"0123456789.")>=(size_t)n){memcpy(o,j->s+j->t[i].lo,n);o[n]=0;}}
static void dm_url(char *d,size_t n,const char *prefix,const char *path){d[0]=0;if(!path[0])return;if(!strncmp(path,"https://",8))dm_copy(d,n,path);else if(path[0]=='/'&&path[1]!='/'&&prefix[0])snprintf(d,n,"%s%s",prefix,path);}
static void dm_genres(CatJson *j,int i,const char *key,char *out,size_t cap){out[0]=0;for(int k=0;k<cat_array_count(j,i)&&k<12;k++){char v[64];int z=cat_array_at(j,i,k);if(key)cat_field(j,z,key,v,sizeof v);else cat_string(j,z,v,sizeof v);size_t n=strlen(out);if(v[0]&&n+strlen(v)+3<cap)snprintf(out+n,cap-n,"%s%s",n?", ":"",v);}}
static int dm_parse_item(CatJson *j,int i,const char *src,const char *lang,const char *kind,DMItem *m){
 memset(m,0,sizeof *m);dm_copy(m->src,sizeof m->src,src);char tmp[512];
 if(!strcmp(src,"kitsu")){
   CatAnime a;char saved_locale[sizeof cat_locale];memcpy(saved_locale,cat_locale,sizeof saved_locale);cat_metadata_language(lang);cat_anime(j,i,&a);memcpy(cat_locale,saved_locale,sizeof cat_locale);m->id=a.id;m->year=a.year;dm_copy(m->title,sizeof m->title,cat_display_title(&a));dm_copy(m->original,sizeof m->original,a.title);dm_copy(m->alias,sizeof m->alias,a.alias[1]);dm_copy(m->synopsis,sizeof m->synopsis,a.synopsis);dm_copy(m->cover,sizeof m->cover,a.cover);dm_copy(m->banner,sizeof m->banner,a.banner);dm_copy(m->score,sizeof m->score,a.score);dm_copy(m->status,sizeof m->status,a.status);cat_field(j,cat_key(j,i,"attributes"),"subtype",m->type,sizeof m->type);
 }else if(!strcmp(src,"bangumi")){
   if(cat_true(j,cat_key(j,i,"nsfw"))||cat_int(j,cat_key(j,i,"type"))!=2)return 0;m->id=cat_int(j,cat_key(j,i,"id"));m->year=dm_year_field(j,i,"date");cat_field(j,i,"name",m->original,sizeof m->original);cat_field(j,i,"name_cn",m->alias,sizeof m->alias);dm_copy(m->title,sizeof m->title,!strncmp(lang,"zh",2)&&m->alias[0]?m->alias:m->original);if(!strncmp(lang,"zh",2))cat_field(j,i,"summary",m->synopsis,sizeof m->synopsis);cat_field(j,cat_key(j,i,"images"),"medium",tmp,sizeof tmp);dm_url(m->cover,sizeof m->cover,"",tmp);dm_number_text(j,cat_key(j,cat_key(j,i,"rating"),"score"),m->score,sizeof m->score);cat_field(j,i,"platform",m->type,sizeof m->type);
 }else if(!strcmp(src,"shiki")){
   m->id=cat_int(j,cat_key(j,i,"id"));m->year=dm_year_field(j,i,"aired_on");cat_field(j,i,"name",m->original,sizeof m->original);cat_field(j,i,"russian",m->alias,sizeof m->alias);dm_copy(m->title,sizeof m->title,!strcmp(lang,"ru")&&m->alias[0]?m->alias:m->original);if(!strcmp(lang,"ru"))cat_field(j,i,"description",m->synopsis,sizeof m->synopsis);cat_field(j,cat_key(j,i,"image"),"original",tmp,sizeof tmp);dm_url(m->cover,sizeof m->cover,"https://shikimori.one",tmp);cat_field(j,i,"kind",m->type,sizeof m->type);cat_field(j,i,"status",m->status,sizeof m->status);dm_number_text(j,cat_key(j,i,"score"),m->score,sizeof m->score);dm_genres(j,cat_key(j,i,"genres"),!strcmp(lang,"ru")?"russian":"name",m->genres,sizeof m->genres);
 }else if(!strcmp(src,"tmdb")){
   if(cat_true(j,cat_key(j,i,"adult")))return 0;m->id=cat_int(j,cat_key(j,i,"id"));int movie=!strcmp(kind,"movie");m->year=dm_year_field(j,i,movie?"release_date":"first_air_date");cat_field(j,i,movie?"title":"name",m->title,sizeof m->title);cat_field(j,i,movie?"original_title":"original_name",m->original,sizeof m->original);cat_field(j,i,"overview",m->synopsis,sizeof m->synopsis);cat_field(j,i,"poster_path",tmp,sizeof tmp);dm_url(m->cover,sizeof m->cover,"https://image.tmdb.org/t/p/w342",tmp);cat_field(j,i,"backdrop_path",tmp,sizeof tmp);dm_url(m->banner,sizeof m->banner,"https://image.tmdb.org/t/p/w780",tmp);dm_copy(m->type,sizeof m->type,kind);dm_number_text(j,cat_key(j,i,"vote_average"),m->score,sizeof m->score);cat_field(j,i,"status",m->status,sizeof m->status);dm_genres(j,cat_key(j,i,"genres"),"name",m->genres,sizeof m->genres);
 }else if(!strcmp(src,"anilist")){
   if(cat_true(j,cat_key(j,i,"isAdult")))return 0;m->id=cat_int(j,cat_key(j,i,"id"));m->year=cat_int(j,cat_key(j,cat_key(j,i,"startDate"),"year"));int titles=cat_key(j,i,"title");cat_field(j,titles,"romaji",m->original,sizeof m->original);cat_field(j,titles,"native",m->alias,sizeof m->alias);cat_field(j,titles,"english",m->title,sizeof m->title);if(!m->title[0])dm_copy(m->title,sizeof m->title,m->original);if(!strcmp(lang,"ja")&&m->alias[0])dm_copy(m->title,sizeof m->title,m->alias);cat_field(j,i,"description",m->synopsis,sizeof m->synopsis);cat_field(j,cat_key(j,i,"coverImage"),"medium",m->cover,sizeof m->cover);cat_field(j,i,"bannerImage",m->banner,sizeof m->banner);cat_field(j,i,"format",m->type,sizeof m->type);cat_field(j,i,"status",m->status,sizeof m->status);dm_number_text(j,cat_key(j,i,"averageScore"),m->score,sizeof m->score);dm_genres(j,cat_key(j,i,"genres"),NULL,m->genres,sizeof m->genres);
 }
 return m->id>0&&m->title[0];
}
static int dm_parse(const char *body,const char *src,const char *lang,const char *kind,int detail,DMItem *out,int max){CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);if(!t)return -1;CatJson j;int n=-1;if(!cat_parse(&j,body,t))goto done;int arr=0;
 if(!strcmp(src,"kitsu")||!strcmp(src,"bangumi"))arr=detail&&!strcmp(src,"bangumi")?0:cat_key(&j,0,"data");else if(!strcmp(src,"tmdb"))arr=detail?0:cat_key(&j,0,"results");else if(!strcmp(src,"anilist")){int d=cat_key(&j,0,"data");arr=detail?cat_key(&j,d,"Media"):cat_key(&j,cat_key(&j,d,"Page"),"media");}
 if(arr<0)goto done;n=0;if(detail){if(max>0&&dm_parse_item(&j,arr,src,lang,kind,out))n=1;}else if(j.t[arr].kind=='['){for(int i=arr+1;i<j.t[arr].next&&n<max;i=j.t[i].next)if(dm_parse_item(&j,i,src,lang,kind,out+n))n++;}else n=-1;
 done:free(t);return n;}
static void dm_escape(const char *s,char *out,size_t cap){size_t w=0;for(;*s&&w+3<cap;s++){unsigned char c=*s;if(c=='"'||c=='\\')out[w++]='\\';out[w++]=c<32?' ':c;}out[w]=0;}
static const char *dm_lang(const char *l){if(!strcmp(l,"zh-Hant"))return "zh-TW";if(!strcmp(l,"zh-Hans"))return "zh-CN";if(!strcmp(l,"ja"))return "ja-JP";if(!strcmp(l,"ko"))return "ko-KR";if(!strcmp(l,"en"))return "en-US";return l;}
#define DM_AL_FIELDS "id isAdult title{romaji english native} startDate{year} description(asHtml:false) coverImage{medium} bannerImage format status averageScore genres"
static int dm_request(DMNet *net,const char *src,const char *q,int id,const char *lang,const char *kind,DMItem *out,int max){
 char url[1024],body[1600],escaped[512],token[1024];const char *post=NULL,*bearer=NULL;int detail=id>0;CURL *c=curl_easy_init();if(!c)return -1;char *enc=curl_easy_escape(c,q?q:"",0);if(!enc){curl_easy_cleanup(c);return -1;}
 if(!strcmp(src,"kitsu")){if(detail)snprintf(url,sizeof url,"https://kitsu.io/api/edge/anime/%d",id);else snprintf(url,sizeof url,"https://kitsu.io/api/edge/anime?filter%%5Btext%%5D=%s&page%%5Blimit%%5D=12%s",enc,!strcmp(kind,"movie")?"&filter%5Bsubtype%5D=movie":"");}
 else if(!strcmp(src,"bangumi")){if(detail)snprintf(url,sizeof url,"https://api.bgm.tv/v0/subjects/%d",id);else{snprintf(url,sizeof url,"https://api.bgm.tv/v0/search/subjects?limit=12");dm_escape(q,escaped,sizeof escaped);snprintf(body,sizeof body,"{\"keyword\":\"%s\",\"filter\":{\"type\":[2],\"nsfw\":false}}",escaped);post=body;}}
 else if(!strcmp(src,"shiki")){if(detail)snprintf(url,sizeof url,"https://shikimori.one/api/animes/%d",id);else snprintf(url,sizeof url,"https://shikimori.one/api/animes?search=%s&limit=12&censored=true%s",enc,!strcmp(kind,"movie")?"&kind=movie":"");}
 else if(!strcmp(src,"tmdb")){if(!dm_token(token,sizeof token)){curl_free(enc);curl_easy_cleanup(c);return -1;}bearer=token;const char *k=!strcmp(kind,"movie")?"movie":"tv";if(detail)snprintf(url,sizeof url,"https://api.themoviedb.org/3/%s/%d?language=%s",k,id,dm_lang(lang));else snprintf(url,sizeof url,"https://api.themoviedb.org/3/search/%s?query=%s&language=%s&include_adult=false",k,enc,dm_lang(lang));}
 else if(!strcmp(src,"anilist")){snprintf(url,sizeof url,"https://graphql.anilist.co");dm_escape(q?q:"",escaped,sizeof escaped);if(detail)snprintf(body,sizeof body,"{\"query\":\"query($id:Int){Media(id:$id,type:ANIME){%s}}\",\"variables\":{\"id\":%d}}",DM_AL_FIELDS,id);else snprintf(body,sizeof body,"{\"query\":\"query($s:String){Page(perPage:12){media(search:$s,type:ANIME,isAdult:false%s){%s}}}\",\"variables\":{\"s\":\"%s\"}}",!strcmp(kind,"movie")?",format:MOVIE":"",DM_AL_FIELDS,escaped);post=body;}
 else {curl_free(enc);curl_easy_cleanup(c);return -1;}curl_free(enc);curl_easy_cleanup(c);DMBody b;int ok=dm_get(net,src,url,post,bearer,&b);memset(token,0,sizeof token);if(!ok)return -1;int n=dm_parse(b.p,src,lang,kind,detail,out,max);free(b.p);if(detail&&n==1&&out->id!=id)return -1;return n;
}
/* Only exact title + year matches, unique; metadata never changes playback IDs. */
static int dm_match(const CatAnime *a,const DMItem *m,int n){int hit=-1;if(!a->year)return -1;for(int i=0;i<n;i++){if(a->year!=m[i].year)continue;const char *keys[]={a->title,a->canonical,a->alias[0],a->alias[1],a->alias[2]};const char *vals[]={m[i].title,m[i].original,m[i].alias};int same=0;for(int j=0;j<5;j++)for(int k=0;k<3;k++)if(cat_same_title(keys[j],vals[k]))same=1;if(!same)continue;if(hit>=0)return -1;hit=i;}return hit;}
static const char *dm_regional(const char *lang){if(!strcmp(lang,"ru"))return "shiki";if(!strncmp(lang,"zh",2)||!strcmp(lang,"ja"))return "bangumi";return NULL;}
#endif
