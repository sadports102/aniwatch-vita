#ifndef CATALOGUE_ARTWORK_H
#define CATALOGUE_ARTWORK_H
#include "artwork_limits.h"
#define ART_DIR "ux0:data/aniwatch/cache/online_art"
#define ART_VISIBLE CAT_COLS
#define ART_SLOTS CAT_COLS
typedef struct {char url[512];int w,h,state,wanted;SDL_Texture *tex;} ArtSlot;
static ArtSlot art_slots[ART_SLOTS];
static CURLM *art_multi;
static CURL *art_easy;
static unsigned char *art_bytes;
static size_t art_len;
static int art_active=-1;
static char art_job_url[512];
static Uint32 art_next_request;
static void art_cancel(void){
    if(art_multi&&art_easy)curl_multi_remove_handle(art_multi,art_easy);
    if(art_easy)curl_easy_cleanup(art_easy);
    if(art_multi)curl_multi_cleanup(art_multi);
    art_easy=NULL;art_multi=NULL;free(art_bytes);art_bytes=NULL;art_len=0;art_active=-1;art_job_url[0]=0;
}
static void art_drop(int i){if(art_active==i)art_cancel();if(art_slots[i].tex)SDL_DestroyTexture(art_slots[i].tex);memset(&art_slots[i],0,sizeof art_slots[i]);}
static void art_clear(void){art_cancel();for(int i=0;i<ART_SLOTS;i++)art_drop(i);}
static int art_url_ok(const char *u){return u&&strncmp(u,"https://",8)==0&&strlen(u)<sizeof art_slots[0].url;}
static void art_paths(const char *url,char *img,char *key){unsigned i=art_hash(url)%ART_DISK_SLOTS;snprintf(img,128,ART_DIR "/%02u.img",i);snprintf(key,128,ART_DIR "/%02u.key",i);}
static int art_key_matches(const char *path,const char *u){char b[512];FILE *f=fopen(path,"rb");if(!f)return 0;size_t n=fread(b,1,sizeof b,f);int ok=!ferror(f)&&feof(f)&&n==strlen(u)&&!memcmp(b,u,n);fclose(f);return ok;}
static int art_file_ok(const char *path){FILE *f=fopen(path,"rb");if(!f)return 0;unsigned char *b=malloc(ART_MAX_BYTES+1);if(!b){fclose(f);return 0;}size_t n=fread(b,1,ART_MAX_BYTES+1,f);int ok=!ferror(f)&&feof(f)&&art_image_ok(b,n);fclose(f);free(b);return ok;}
static int art_write(const char *path,const void *data,size_t n){FILE *f=fopen(path,"wb");if(!f)return 0;int ok=fwrite(data,1,n,f)==n; if(fclose(f)!=0)ok=0;if(!ok)remove(path);return ok;}
static int art_cached(int i){ArtSlot *s=&art_slots[i];char img[128],key[128];art_paths(s->url,img,key);if(!art_key_matches(key,s->url))return 0;if(art_file_ok(img))s->tex=aw_native_art_load(img,s->w,s->h);if(!s->tex){remove(key);remove(img);return 0;}s->state=1;logmsg("ART cache hit");return 1;}
static size_t art_recv(char *p,size_t s,size_t n,void *v){(void)v;if(s&&n>(ART_MAX_BYTES-art_len)/s)return 0;size_t k=s*n;memcpy(art_bytes+art_len,p,k);art_len+=k;return k;}
static int art_start(int i){
    ArtSlot *s=&art_slots[i];art_bytes=malloc(ART_MAX_BYTES);art_easy=curl_easy_init();art_multi=curl_multi_init();art_len=0;
    if(!art_bytes||!art_easy||!art_multi||!cat_ca_len)goto fail;
    struct curl_blob ca={.data=cat_ca_pem,.len=cat_ca_len,.flags=CURL_BLOB_NOCOPY};
    if(curl_easy_setopt(art_easy,CURLOPT_CAINFO_BLOB,&ca)!=CURLE_OK)goto fail;
    curl_easy_setopt(art_easy,CURLOPT_URL,s->url);curl_easy_setopt(art_easy,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(art_easy,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(art_easy,CURLOPT_PROTOCOLS,(long)CURLPROTO_HTTPS);curl_easy_setopt(art_easy,CURLOPT_REDIR_PROTOCOLS,(long)CURLPROTO_HTTPS);curl_easy_setopt(art_easy,CURLOPT_FOLLOWLOCATION,1L);curl_easy_setopt(art_easy,CURLOPT_MAXREDIRS,3L);
    curl_easy_setopt(art_easy,CURLOPT_PROXY,"");curl_easy_setopt(art_easy,CURLOPT_CONNECTTIMEOUT,5L);curl_easy_setopt(art_easy,CURLOPT_TIMEOUT,12L);curl_easy_setopt(art_easy,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(art_easy,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);curl_easy_setopt(art_easy,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);
    curl_easy_setopt(art_easy,CURLOPT_MAXFILESIZE_LARGE,(curl_off_t)ART_MAX_BYTES);curl_easy_setopt(art_easy,CURLOPT_USERAGENT,"Aniwatch-artwork/1.0");curl_easy_setopt(art_easy,CURLOPT_WRITEFUNCTION,art_recv);
    if(curl_multi_add_handle(art_multi,art_easy)!=CURLM_OK)goto fail;
    art_active=i;snprintf(art_job_url,sizeof art_job_url,"%s",s->url);return 1;
fail: art_cancel();s->state=2;return 0;
}
static void art_finish(CURLcode rc){
    int i=art_active;if(i<0)return;ArtSlot *s=&art_slots[i];long code=0;curl_easy_getinfo(art_easy,CURLINFO_RESPONSE_CODE,&code);
    if(!strcmp(s->url,art_job_url)&&rc==CURLE_OK&&code==200&&art_image_ok(art_bytes,art_len)){
        char img[128],key[128];art_paths(s->url,img,key);sceIoMkdir(ART_DIR,0777);
        remove(key); /* Never associate old bytes with a new URL on collision. */
        if(art_write(img,art_bytes,art_len)){
            s->tex=aw_native_art_load(img,s->w,s->h);
            if(s->tex)art_write(key,s->url,strlen(s->url));else remove(img);
        }
    }
    s->state=s->tex?1:2;logmsg("ART HTTP=%ld curl=%d bytes=%u texture=%d",code,rc,(unsigned)art_len,s->tex!=NULL);
    art_cancel();art_next_request=SDL_GetTicks()+((code==429)?30000u:250u);
}
static int art_find(const char *u,int w,int h){for(int i=0;i<ART_SLOTS;i++)if(art_slots[i].url[0]&&art_slots[i].w==w&&art_slots[i].h==h&&!strcmp(art_slots[i].url,u))return i;return -1;}
static int art_list_from(void){return cat_grid_from(cat_index);}
/* First mark existing visible entries, then evict invisible ones, then add new entries. */
static int art_sync(int screen){
    const char *urls[ART_SLOTS]={0};int widths[ART_SLOTS]={0},heights[ART_SLOTS]={0},n=0,changed=0;
    if(screen==1){int from=art_list_from();for(int i=from;i<cat_count&&i<from+ART_VISIBLE;i++){urls[n]=cat_list[i].cover;widths[n]=CAT_CARD_W;heights[n++]=CAT_CARD_H;}}
    else if(screen==5){urls[n]=cat_featured.banner;widths[n]=550;heights[n++]=170;for(int i=0;i<cat_home_count();i++){urls[n]=cat_home_row(i)->cover;widths[n]=96;heights[n++]=144;}}
    else if(screen==2){urls[n]=cat_selected.cover;widths[n]=160;heights[n++]=240;urls[n]=cat_selected.banner;widths[n]=640;heights[n++]=180;}
    for(int i=0;i<ART_SLOTS;i++)art_slots[i].wanted=0;
    for(int k=0;k<n;k++)if(art_url_ok(urls[k])){int i=art_find(urls[k],widths[k],heights[k]);if(i>=0)art_slots[i].wanted=1;}
    for(int i=0;i<ART_SLOTS;i++)if(art_slots[i].url[0]&&!art_slots[i].wanted){art_drop(i);changed=1;}
    for(int k=0;k<n;k++)if(art_url_ok(urls[k])&&art_find(urls[k],widths[k],heights[k])<0){for(int i=0;i<ART_SLOTS;i++)if(!art_slots[i].url[0]){ArtSlot *s=&art_slots[i];snprintf(s->url,sizeof s->url,"%s",urls[k]);s->w=widths[k];s->h=heights[k];s->wanted=1;break;}}
    if(art_active>=0){int running=0;CURLMcode m=curl_multi_perform(art_multi,&running);if(m!=CURLM_OK){art_finish(CURLE_RECV_ERROR);return 1;}int left=0;CURLMsg *msg;while((msg=curl_multi_info_read(art_multi,&left))){if(msg->msg==CURLMSG_DONE){CURLcode rc=msg->data.result;art_finish(rc);return 1;}}if(!running){art_finish(CURLE_RECV_ERROR);return 1;}}
    else for(int i=0;i<ART_SLOTS;i++)if(art_slots[i].wanted&&!art_slots[i].state){if((int32_t)(SDL_GetTicks()-art_next_request)<0)break;if(art_cached(i))return 1;art_start(i);break;}
    return changed;
}
static SDL_Texture *art_texture(const char *u,int w,int h){int i=art_find(u,w,h);return i>=0?art_slots[i].tex:NULL;}
static void art_draw(SDL_Renderer *r,const char *u,int x,int y,int w,int h){int i=art_find(u,w,h);SDL_Rect dst={x,y,w,h};if(i>=0&&art_slots[i].tex){SDL_RenderCopy(r,art_slots[i].tex,NULL,&dst);return;}debug_box(r,x,y,w,h,36,36,48);}
#endif
