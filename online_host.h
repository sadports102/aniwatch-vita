#ifndef AW_ONLINE_HOST_H
#define AW_ONLINE_HOST_H
#include <stdio.h>
#include <string.h>
#include <curl/curl.h>
#define AW_HOST_CONFIG "ux0:data/aniwatch/system/online_server.txt"
#define AW_CA_FILE "ux0:data/aniwatch/system/ca.pem"
typedef struct { char base[256]; char token[65]; } AwHost;
static inline int aw_host_valid(const char *s) {
    if (strncmp(s,"https://",8)) return 0;
    const char *p=s+8; size_t n=strlen(p);
    if(n<3 || n>253 || !strchr(p,'.') || p[0]=='.' || p[n-1]=='.') return 0;
    size_t label=0;
    for(size_t i=0;i<n;i++) {
        char c=p[i];
        if(c=='.'){if(!label||p[i-1]=='-')return 0;label=0;continue;}
        if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'))return 0;
        if((!label&&c=='-')||++label>63)return 0;
    }
    return label>0 && p[n-1]!='-';
}
static inline int aw_token_valid(const char *s){return strlen(s)==64 && strspn(s,"0123456789abcdef")==64;}
static inline int aw_read_line(FILE *f,char *out,size_t cap){
    if(!fgets(out,cap,f))return 0;
    size_t n=strcspn(out,"\r\n");
    if(out[n]==0 && !feof(f))return 0;
    out[n]=0;return n>0;
}
static inline int aw_host_read(AwHost *out){
    memset(out,0,sizeof *out);FILE *f=fopen(AW_HOST_CONFIG,"r");if(!f)return 0;
    char tok[80];int ok=aw_read_line(f,out->base,sizeof out->base)&&aw_read_line(f,tok,sizeof tok);fclose(f);
    if(!ok||!aw_host_valid(out->base)||!aw_token_valid(tok)){memset(out,0,sizeof *out);return 0;}
    memcpy(out->token,tok,65);return 1;
}
static inline int aw_curl_security(CURL *c,const AwHost *host){
    return curl_easy_setopt(c,CURLOPT_CAINFO,AW_CA_FILE)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_SSLVERSION,(long)CURL_SSLVERSION_TLSv1_2)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_HTTP_VERSION,(long)CURL_HTTP_VERSION_1_1)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_HTTPAUTH,(long)CURLAUTH_BASIC)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_USERNAME,"vita")==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_PASSWORD,host->token)==CURLE_OK &&
        curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L)==CURLE_OK;
}
#endif
