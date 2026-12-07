#ifndef AW_CAPTION_FETCH_H
#define AW_CAPTION_FETCH_H
/* Bounded download with normal TLS checks, no redirects or source-session header. */
typedef struct { char *data; size_t len; } AwCapBody;
static size_t aw_cap_recv(char *ptr,size_t size,size_t nmemb,void *ctx){
    AwCapBody *b=ctx;if(size&&nmemb>AW_VTT_MAX_FILE/size)return 0;
    size_t n=size*nmemb;if(n>AW_VTT_MAX_FILE-b->len)return 0;
    memcpy(b->data+b->len,ptr,n);b->len+=n;return n;
}
/* Remember an explicit track label for each audio mode for this app session. */
static char aw_cap_session_label[2][64];
static void aw_cap_remember(int dub,int idx){
    if(aw_cap_selected&&idx>=0&&idx<aw_cap_selected->count)snprintf(aw_cap_session_label[!!dub],64,"%s",aw_cap_selected->items[idx].lang);
}
static int aw_cap_preferred(int dub){
    if(aw_cap_selected&&aw_cap_session_label[!!dub][0])for(int i=0;i<aw_cap_selected->count;i++)if(!strcasecmp(aw_cap_selected->items[i].lang,aw_cap_session_label[!!dub]))return i;
    char preferred[64]={0};FILE *f=fopen("ux0:data/aniwatch/system/subtitle_language.txt","r");
    if(f){if(fgets(preferred,sizeof preferred,f))preferred[strcspn(preferred,"\r\n")]=0;fclose(f);}
    return aw_cap_pick(aw_cap_selected,preferred,dub);
}
static int aw_cap_fetch_index(SDL_Renderer *r,AwVtt *track,int idx){
    if(!aw_cap_selected||idx<0||idx>=aw_cap_selected->count)return 0;
    const AwCaptionTrack *t=&aw_cap_selected->items[idx];
    if(!cat_ca_len)return 0;
    AwCapBody body={malloc(AW_VTT_MAX_FILE),0};CURL *c=curl_easy_init();
    CURLcode rc=CURLE_FAILED_INIT;long http=0;int parsed=-1;
    if(!body.data||!c)goto done;
    aw_native_loading("Loading subtitles...","Preparing episode");SDL_RenderPresent(r);
    struct curl_blob ca={.data=cat_ca_pem,.len=cat_ca_len,.flags=CURL_BLOB_NOCOPY};
    if(curl_easy_setopt(c,CURLOPT_CAINFO_BLOB,&ca)!=CURLE_OK)goto done;
    curl_easy_setopt(c,CURLOPT_URL,t->url);
    curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(c,CURLOPT_PROXY,"");
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,4L);curl_easy_setopt(c,CURLOPT_TIMEOUT,8L);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);
    curl_easy_setopt(c,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c,CURLOPT_USERAGENT,ANILIGHT_USER_AGENT);curl_easy_setopt(c,CURLOPT_REFERER,ANILIGHT_SITE_ORIGIN "/");
    curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"gzip");
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,aw_cap_recv);curl_easy_setopt(c,CURLOPT_WRITEDATA,&body);
    rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&http);
    if(rc==CURLE_OK&&http>=200&&http<300)parsed=aw_vtt_parse(track,body.data,body.len);
    done:logmsg("CAPTION download track_index=%d HTTP=%ld curl=%d bytes=%u parse=%d cues=%u",idx,http,rc,(unsigned)body.len,parsed,(unsigned)track->count);
    if(c)curl_easy_cleanup(c);free(body.data);
    return parsed==0&&track->count>0;
}
#endif
