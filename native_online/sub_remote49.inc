/* Included after catalogue_ui.h in native_online.c. Uses the same authenticated
 * provider API and verified CA bundle, but separate caption list. No MP4 download. */
#include "sub_manager49.h"
static AwCaptionList aw49_remote_list;
void aw49_remote_clear(void){memset(&aw49_remote_list,0,sizeof aw49_remote_list);}
int aw49_remote_search(SDL_Renderer *r,const char *query,Aw49Result *out,int max){
 char q[600],url[1000];aw49_remote_clear();if(!query||!*query||!cat_load_ca()||!cat_anilight_escape(query,q,sizeof q))return -1;
 snprintf(url,sizeof url,ANILIGHT_API_BASE "/search?q=%s&hideAdult=true",q);CatAniLightDoc d;
 if(cat_anilight_request(r,"Searching AniLight catalogue",url,0,NULL,NULL,0,&d)!=1)return -1;
 int n=0;CatJson *j=&d.json;if(j->t[0].kind=='[')for(int i=1;i<j->t[0].next&&n<max;i=j->t[i].next){
  if(j->t[i].kind!='{')continue;Aw49Result x={0};cat_field(j,i,"slug",x.slug,sizeof x.slug);int t=cat_key(j,i,"title");cat_field(j,t,"english",x.title,sizeof x.title);if(!x.title[0])cat_field(j,t,"romaji",x.title,sizeof x.title);if(!x.title[0])cat_field(j,t,"native",x.title,sizeof x.title);x.year=cat_int(j,cat_key(j,i,"seasonYear"));if(x.slug[0]&&x.title[0])out[n++]=x;
 }cat_anilight_doc_free(&d);return n;
}
int aw49_remote_tracks(SDL_Renderer *r,const char *slug,int episode,int dub,Aw49Remote *out,int max){
 aw49_remote_clear();char token[513]={0},s[320],url[960];if(episode<1||episode>9999||!cat_load_ca()||!cat_anilight_escape(slug,s,sizeof s)||!cat_anilight_session(r,token,sizeof token))return -1;
 int n=0,ok=0;for(int backup=0;backup<2;backup++){snprintf(url,sizeof url,ANILIGHT_API_BASE "/sources?slug=%s&episode=%d&language=%s%s",s,episode,dub?"dub":"sub",backup?"&backup=true":"");CatAniLightDoc d;int rc=cat_anilight_request(r,"Finding subtitle tracks",url,0,NULL,token,backup,&d);if(rc==1){aw_cap_collect(&d.json,&aw49_remote_list);cat_anilight_doc_free(&d);ok=1;}if(!backup&&rc!=1)break;}
 memset(token,0,sizeof token);if(!ok)return -1;for(int i=0;i<aw49_remote_list.count&&n<max;i++){snprintf(out[n].label,64,"%s",aw49_remote_list.items[i].lang);snprintf(out[n].code,64,"%s",aw49_remote_list.items[i].code);n++;}return n;
}
int aw49_remote_download(SDL_Renderer *r,int i,char **out,size_t *len){
 *out=NULL;*len=0;if(i<0||i>=aw49_remote_list.count||!cat_ca_len)return 0;
 AwCapBody b={malloc(AW_VTT_MAX_FILE),0};CURL *c=curl_easy_init();int ok=0;long http=0;if(!c||!b.data)goto done;
 cat_wait(r,"Loading subtitles...");struct curl_blob ca={.data=cat_ca_pem,.len=cat_ca_len,.flags=CURL_BLOB_NOCOPY};
 if(curl_easy_setopt(c,CURLOPT_CAINFO_BLOB,&ca)!=CURLE_OK)goto done;
 curl_easy_setopt(c,CURLOPT_URL,aw49_remote_list.items[i].url);curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(c,CURLOPT_PROXY,"");curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,5L);curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);curl_easy_setopt(c,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);curl_easy_setopt(c,CURLOPT_USERAGENT,ANILIGHT_USER_AGENT);curl_easy_setopt(c,CURLOPT_REFERER,ANILIGHT_SITE_ORIGIN "/");curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"gzip");curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,aw_cap_recv);curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
 CURLcode rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&http);logmsg("LOCAL CAPTION HTTP=%ld curl=%d bytes=%u",http,rc,(unsigned)b.len);ok=rc==CURLE_OK&&http>=200&&http<300&&b.len>0;
 done:if(c)curl_easy_cleanup(c);if(ok){*out=b.data;*len=b.len;}else free(b.data);return ok;
}
