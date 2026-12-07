#include "online.h"
#include <curl/curl.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef struct { char *p; size_t cap, len; } Buffer;
static size_t receive(char *p, size_t s, size_t n, void *arg) {
    Buffer *b = arg;
    if (s && n > SIZE_MAX / s) return 0;
    size_t bytes = s*n;
    if (bytes >= b->cap-b->len) return 0;
    memcpy(b->p+b->len,p,bytes); b->len+=bytes; b->p[b->len]=0;
    return bytes;
}
static int request(const char *base, const char *path, const char *a, const char *ep, int dub, char *out, size_t cap) {
    if (!base || !a || !out || !cap) return -1;
    out[0]=0;
    CURL *c=curl_easy_init(); if (!c) return -1;
    char *x=curl_easy_escape(c,a,0), *y=ep?curl_easy_escape(c,ep,0):NULL;
    char url[2048]; int n=-1, result=-1;
    if (!x || (ep&&!y)) goto done;
    if (!strcmp(path,"search")) n=snprintf(url,sizeof url,"%s/search?q=%s",base,x);
    else n=snprintf(url,sizeof url,"%s/%s?id=%s&mode=%s&episode=%s",base,path,x,dub?"dub":"sub",y?y:"");
    if(n<0 || (size_t)n>=sizeof url) goto done;
    Buffer b={out,cap,0};
    curl_easy_setopt(c,CURLOPT_URL,url);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,5L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
    long status=0;
    if(curl_easy_perform(c)==CURLE_OK && curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status)==CURLE_OK && status==200) result=0;
 done:
    curl_free(x); curl_free(y); curl_easy_cleanup(c);
    if(result) out[0]=0;
    return result;
}
int online_search(const char *b,const char *q,char *o,size_t n){return request(b,"search",q,NULL,0,o,n);}
int online_episodes(const char *b,const char *id,int d,char *o,size_t n){return request(b,"episodes",id,NULL,d,o,n);}
int online_stream(const char *b,const char *id,const char *e,int d,char *o,size_t n){return request(b,"stream",id,e,d,o,n);}
