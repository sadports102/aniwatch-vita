#ifdef AW_NATIVE_HD
#define AW_ONLINE_STAGE_LABEL "Aniwatch Online"
#else
#define AW_ONLINE_STAGE_LABEL "Aniwatch Online"
#endif
#ifndef CATALOGUE_UI_H
#define CATALOGUE_UI_H
#include "catalogue_core.h"
#include "direct_metadata.h"
#ifdef AW_NATIVE_HD
#include "skip42b_net.h"
#include "online_marks_db.h"
#endif
#include "catalogue_nav.h"
#include "online_history.h"
#include "detail_nav.h"
#include <time.h>
#include <errno.h>
#define CAT_SEARCH "ux0:data/aniwatch/system/catalogue_search.txt"
static unsigned char cat_ca_pem[CA_BYTES+1];
static size_t cat_ca_len;
static char catalogue_selected_url[4096];
static char catalogue_play_title[256],catalogue_play_subtitle[128];
static int catalogue_play_ep,catalogue_switch;
static CatAnime cat_list[25],cat_selected,cat_featured;
static AwHistoryFile cat_history;
static AwHistory cat_resume_record;
static int cat_resume_requested,cat_history_page;
static int cat_home_count(void){int left=(int)cat_history.count-cat_history_page*AW_HISTORY_VISIBLE;return left<=0?0:left<AW_HISTORY_VISIBLE?left:AW_HISTORY_VISIBLE;}
static int cat_history_pages(void){return cat_history.count?(int)(cat_history.count+AW_HISTORY_VISIBLE-1)/AW_HISTORY_VISIBLE:1;}
static AwHistory *cat_home_row(int i){return &cat_history.rows[cat_history_page*AW_HISTORY_VISIBLE+i];}

static CatEpisode cat_eps[CAT_ROWS];
static int cat_latest_epnum[25];
static char cat_latest_title[25][192],cat_latest_airdate[25][40];
static char cat_query[151],cat_status[512]="Choose a section",cat_path[600];
static int cat_count,cat_ep_count,cat_index,cat_ep_index,cat_page=1,cat_ep_page=1,cat_next,cat_ep_next,cat_section,cat_dub,cat_height=720;
static int cat_synopsis_offset,cat_synopsis_total_lines;
static int cat_detail_focus,cat_detail_scroll; /* 0 Watch, 1 Back, 2 episodes */
static Uint32 cat_last_request;
static void cat_history_record(uint64_t position,uint64_t duration,int completed){
    if(!catalogue_play_ep||!cat_selected.id||!duration||(!completed&&position<10000))return;
    AwHistory h={0};h.id=cat_selected.id;h.episode=catalogue_play_ep;h.dub=cat_dub;h.height=cat_height;h.page=cat_ep_page;
    h.completed=!!completed;h.year=cat_selected.year>0?cat_selected.year:0;h.episodes=cat_selected.episodes>0?cat_selected.episodes:0;
    h.duration=duration;h.position=completed?duration:(position>duration?duration:position);
    snprintf(h.title,sizeof h.title,"%s",cat_selected.title);snprintf(h.canonical,sizeof h.canonical,"%s",cat_selected.canonical);
    snprintf(h.cover,sizeof h.cover,"%s",cat_selected.cover);snprintf(h.banner,sizeof h.banner,"%s",cat_selected.banner);
    if(aw_history_put(&cat_history,&h)&&!aw_history_save(AW_HISTORY_PATH,&cat_history))logmsg("HISTORY save failed");
}
static const char *cat_sections[]={"Search","Popular","This season","Upcoming","Currently airing","Top rated","Latest episodes"};
static const char *aw41_nav(const char *prefix,const char *key){static char b[160];snprintf(b,sizeof b,"%s%s",prefix,aw_native_tr(key));return b;}
static const char *aw41_browse_hint(void){static char b[256];snprintf(b,sizeof b,"D-pad / LS: %s  |  X / tap: %s",aw_native_tr("Browse"),aw_native_tr("Details"));return b;}
static void cat_line(SDL_Renderer *r,int y,int scale,const char *s){
    (void)r;
    aw_native_text(24,y,scale>=3?2:1,s,242,242,246);
}
static void cat_begin(SDL_Renderer *r,const char *title){
    SDL_SetRenderDrawColor(r,13,13,16,255);SDL_RenderClear(r);
    debug_box(r,0,0,960,55,20,21,30);
    debug_box(r,24,50,56,3,108,99,255);
    aw_native_text(24,10,3,title,152,144,255);
}
#include "catalogue_artwork.h"
static void cat_wait(SDL_Renderer *r,const char *msg){art_clear();aw_native_loading(msg,"Connecting securely...");SDL_RenderPresent(r);}
/* Use the same packaged public roots as the working MP4 engine, but feed
 * them directly to libcurl to avoid OpenSSL file-path handling. */
static int cat_load_ca(void){
    FILE *in=fopen(CA_SRC,"rb");
    cat_ca_len=0;
    if(!in){logmsg("CATALOGUE CA: cannot open %s errno=%d",CA_SRC,errno);return 0;}
    size_t n=fread(cat_ca_pem,1,sizeof cat_ca_pem,in);
    int ok=!ferror(in)&&n==CA_BYTES&&feof(in);
    fclose(in);
    if(!ok){logmsg("CATALOGUE CA: invalid size=%u expected=%u",(unsigned)n,CA_BYTES);return 0;}
    cat_ca_pem[n]=0;cat_ca_len=n;
    logmsg("CATALOGUE CA: loaded %u bytes from %s, memory mode",(unsigned)n,CA_SRC);
    return 1;
}
typedef struct {char *p;size_t n;} CatBody;
static size_t cat_recv(char *p,size_t s,size_t n,void *v){CatBody *b=v;if(s&&n>(CAT_BODY_MAX-b->n)/s)return 0;size_t k=s*n;memcpy(b->p+b->n,p,k);b->n+=k;b->p[b->n]=0;return k;}
/* Request only public catalogue data; at most one request at a time. */
#include "anilight_api.h"
static int cat_fetch(SDL_Renderer *r,const char *path,int episode,int latest){
    cat_wait(r,episode?"Loading episode metadata":"Loading anime catalogue");
    if(cat_last_request){Uint32 d=SDL_GetTicks()-cat_last_request;if(d<1200)SDL_Delay(1200-d);}
    cat_last_request=SDL_GetTicks();
    char target[800];int z=snprintf(target,sizeof target,"https://kitsu.io/api/edge%s",path);if(z<0||z>=(int)sizeof target)return 0;
    CatBody b={malloc(CAT_BODY_MAX+1),0};CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);CURL *c=curl_easy_init();int ok=0;long code=0;struct curl_slist *headers=NULL;CURLcode rc=CURLE_FAILED_INIT;char err[CURL_ERROR_SIZE]={0};
    if(!b.p||!t||!c){snprintf(cat_status,sizeof cat_status,"Metadata allocation failed");goto end;}
    headers=curl_slist_append(NULL,"Accept: application/vnd.api+json");if(!headers){snprintf(cat_status,sizeof cat_status,"Metadata header allocation failed");goto end;}curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers);
    b.p[0]=0;curl_easy_setopt(c,CURLOPT_URL,target);
    if(!cat_ca_len){snprintf(cat_status,sizeof cat_status,"Catalogue CA not loaded");goto end;}
    struct curl_blob ca={.data=cat_ca_pem,.len=cat_ca_len,.flags=CURL_BLOB_NOCOPY};
    rc=curl_easy_setopt(c,CURLOPT_CAINFO_BLOB,&ca);
    if(rc!=CURLE_OK){logmsg("CATALOGUE CA: setopt failed curl=%d %s",rc,curl_easy_strerror(rc));snprintf(cat_status,sizeof cat_status,aw_native_tr("CA setup error CURL %d"),rc);goto end;}
    logmsg("CATALOGUE CA: memory setopt OK bytes=%u",(unsigned)cat_ca_len);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);curl_easy_setopt(c,CURLOPT_PROTOCOLS,(long)CURLPROTO_HTTPS);
    curl_easy_setopt(c,CURLOPT_PROXY,"");curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,10L);curl_easy_setopt(c,CURLOPT_TIMEOUT,30L);
    curl_easy_setopt(c,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);curl_easy_setopt(c,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);
    curl_easy_setopt(c,CURLOPT_TCP_NODELAY,1L);curl_easy_setopt(c,CURLOPT_ERRORBUFFER,err);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"gzip");curl_easy_setopt(c,CURLOPT_USERAGENT,"Aniwatch-catalogue-test/1.3");curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,cat_recv);curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);
    logmsg("CATALOGUE begin host=kitsu.io section=%d episode=%d latest=%d IPv4 HTTP/1.1 connect=10s total=30s",cat_section,episode,latest);
    rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
    double dns=0,conn=0,tls=0,first=0,total_s=0;char *ip=NULL;
    curl_easy_getinfo(c,CURLINFO_NAMELOOKUP_TIME,&dns);curl_easy_getinfo(c,CURLINFO_CONNECT_TIME,&conn);
    curl_easy_getinfo(c,CURLINFO_APPCONNECT_TIME,&tls);curl_easy_getinfo(c,CURLINFO_STARTTRANSFER_TIME,&first);
    curl_easy_getinfo(c,CURLINFO_TOTAL_TIME,&total_s);curl_easy_getinfo(c,CURLINFO_PRIMARY_IP,&ip);
    logmsg("CATALOGUE request type=%s HTTP=%ld curl=%d bytes=%u",episode?"episodes":latest?"latest-episodes":"browse",code,rc,(unsigned)b.n);
    logmsg("CATALOGUE timing_ms dns=%.0f connect=%.0f tls=%.0f first_byte=%.0f total=%.0f ip=%s",dns*1000,conn*1000,tls*1000,first*1000,total_s*1000,ip&&*ip?ip:"none");
    if(rc!=CURLE_OK)logmsg("CATALOGUE error: %s / %s",curl_easy_strerror(rc),err[0]?err:"no additional detail");
    if(code==429){snprintf(cat_status,sizeof cat_status,"Rate limited. Wait before requesting again.");goto end;}
    if(rc!=CURLE_OK||code!=200){snprintf(cat_status,sizeof cat_status,aw_native_tr("Metadata error HTTP %ld CURL %d"),code,rc);goto end;}
    CatJson j;if(!cat_parse(&j,b.p,t)){snprintf(cat_status,sizeof cat_status,"Invalid or oversized JSON response");goto end;}
    cat_metadata_language(aw_native_language());
    int n=episode?cat_episodes(&j,cat_eps,CAT_ROWS):latest?cat_latest_episodes(&j,cat_list,cat_latest_epnum,cat_latest_title,cat_latest_airdate,25):cat_animes(&j,cat_list,25);
    if(n<0){snprintf(cat_status,sizeof cat_status,"Unexpected metadata response");goto end;}
    if(episode){cat_ep_count=n;cat_ep_index=0;cat_ep_next=cat_more(&j);}
    else{cat_count=n;cat_index=0;cat_next=cat_more(&j);}
    snprintf(cat_status,sizeof cat_status,"Kitsu: %d | %s",n,aw_native_tr("Catalogue data only; not stream availability"));
    ok=1;
end: if(c)curl_easy_cleanup(c);curl_slist_free_all(headers);free(b.p);free(t);return ok;
}
static int cat_browse(SDL_Renderer *r){
    if(cat_page<1||cat_page>100000)return 0;int offset=(cat_page-1)*12;
    const char *paging="page%5Blimit%5D=12";
    if(cat_section==0){CURL *c=curl_easy_init();if(!c)return 0;char *q=curl_easy_escape(c,cat_query,0);if(!q){curl_easy_cleanup(c);return 0;}snprintf(cat_path,sizeof cat_path,"/anime?filter%%5Btext%%5D=%s&%s&page%%5Boffset%%5D=%d",q,paging,offset);curl_free(q);curl_easy_cleanup(c);}
    else if(cat_section==2){time_t now=time(NULL);struct tm *tm=gmtime(&now);static const char *seasons[]={"winter","spring","summer","fall"};if(!tm||tm->tm_year<120||tm->tm_mon<0||tm->tm_mon>11){cat_count=cat_next=0;snprintf(cat_status,sizeof cat_status,"Check Vita system date");return 0;}snprintf(cat_path,sizeof cat_path,"/anime?filter%%5Bseason%%5D=%s&filter%%5BseasonYear%%5D=%d&sort=popularityRank&%s&page%%5Boffset%%5D=%d",seasons[tm->tm_mon/3],tm->tm_year+1900,paging,offset);}
    else if(cat_section==6){snprintf(cat_path,sizeof cat_path,"/episodes?filter%%5BmediaType%%5D=Anime&sort=-airdate&include=media&page%%5Blimit%%5D=12&page%%5Boffset%%5D=%d",offset);}
    else{const char *base=cat_section==1?"sort=popularityRank":cat_section==3?"filter%5Bstatus%5D=upcoming&sort=startDate":cat_section==4?"filter%5Bstatus%5D=current&sort=popularityRank":"sort=ratingRank";snprintf(cat_path,sizeof cat_path,"/anime?%s&%s&page%%5Boffset%%5D=%d",base,paging,offset);}
    cat_count=cat_next=0;return cat_fetch(r,cat_path,0,cat_section==6);
}
static void cat_load_eps(SDL_Renderer *r){
    char p[160];cat_ep_count=cat_ep_next=0;
    if(cat_ep_page<1||cat_ep_page>100000)return;
    snprintf(p,sizeof p,"/anime/%d/episodes?sort=number&page%%5Blimit%%5D=20&page%%5Boffset%%5D=%d",cat_selected.id,(cat_ep_page-1)*20);
    if(cat_fetch(r,p,1,0))cat_anilight_load_watch(r);
}
static void cat_search_file(void){FILE *f=fopen(CAT_SEARCH,"r");if(!f)return;if(fgets(cat_query,sizeof cat_query,f))cat_query[strcspn(cat_query,"\r\n")]=0;fclose(f);}
static int cat_keyboard(SDL_Window *win,SDL_Renderer *r){
    char edit[151]="";int seen=0;Uint32 start=SDL_GetTicks();SDL_StartTextInput();
    for(;;){SDL_Event ev;int submit=0,cancel=0;while(SDL_PollEvent(&ev)){
        if(ev.type==SDL_TEXTINPUT){size_t n=strlen(edit),a=strlen(ev.text.text);if(n+a<sizeof edit)memcpy(edit+n,ev.text.text,a+1);}
        if(ev.type==SDL_KEYDOWN){if(ev.key.keysym.sym==SDLK_RETURN)submit=1;else if(ev.key.keysym.sym==SDLK_ESCAPE)cancel=1;else if(ev.key.keysym.sym==SDLK_BACKSPACE){size_t n=strlen(edit);if(n){do{n--;}while(n&&((unsigned char)edit[n]&0xc0)==0x80);edit[n]=0;}}}
        if(ev.type==SDL_QUIT)cancel=1;
    }
    if(SDL_IsScreenKeyboardShown(win))seen=1;else if(seen)submit=1;
    SceCtrlData p={0};sceCtrlPeekBufferPositive(0,&p,1);
    if(!seen&&SDL_GetTicks()-start>1800&&(p.buttons&SCE_CTRL_CIRCLE))cancel=1;
    if(!seen&&SDL_GetTicks()-start>3500){cancel=1;snprintf(cat_status,sizeof cat_status,"Keyboard unavailable. Use catalogue_search.txt");}
    if(submit||cancel){SDL_StopTextInput();if(submit&&!cancel&&edit[0]){strcpy(cat_query,edit);return 1;}return 0;}
    cat_begin(r,"SEARCH ANIME");cat_line(r,120,2,edit);cat_line(r,180,2,"Enter title with system keyboard");SDL_RenderPresent(r);SDL_Delay(20);
    }
}
static int cat_resolve(SDL_Renderer *r,int ep,int dub,int height,char *out){return cat_anilight_resolve(r,ep,dub,height,out,4096);}
static int cat_step_available(int ep,int direction){
    int next=ep+direction;
    return ep>0&&next>0&&next<ANILIGHT_EP_CAP&&(cat_dub?cat_al_dub[next]:cat_al_sub[next]);
}
static int cat_select_number(SDL_Renderer *r,int number,int direction){
    for(int i=0;i<cat_ep_count;i++)if(cat_eps[i].number==number){cat_ep_index=i;return 1;}
    int oldpage=cat_ep_page,oldindex=cat_ep_index;
    if((direction>0&&!cat_ep_next)||(direction<0&&cat_ep_page<=1))return 0;
    cat_ep_page+=direction;cat_load_eps(r);
    for(int i=0;i<cat_ep_count;i++)if(cat_eps[i].number==number){cat_ep_index=i;return 1;}
    cat_ep_page=oldpage;cat_load_eps(r);if(oldindex<cat_ep_count)cat_ep_index=oldindex;
    return 0;
}
static size_t cat_wrap_end(const char *text,size_t p,size_t n){
    char line[201];size_t end=p,last_space=p;
    while(end<n && end-p<196){
        unsigned char c=(unsigned char)text[end];
        if(c=='\n')return end>p?end:end+1;
        size_t next=end+1;
        while(next<n&&((unsigned char)text[next]&0xc0)==0x80)next++;
        if(next-p>=sizeof line)break;
        memcpy(line,text+p,next-p);line[next-p]=0;
        if(aw_native_width(line)>680&&end>p)break;
        if(c==' ')last_space=end;
        end=next;
    }
    if(end<n&&last_space>p)return last_space;
    return end>p?end:p+1;
}
/* Wrap once to count lines, clamp the scroll position, then draw only the
   visible window. This keeps long synopses out of a single GPU-heavy frame. */
static int cat_wrap(SDL_Renderer *r,int y,const char *text,int *first_line,int visible_lines){
    if(!text||!first_line||visible_lines<=0)return 0;
    static char cached[sizeof cat_selected.synopsis];
    static unsigned short starts[sizeof cat_selected.synopsis],ends[sizeof cat_selected.synopsis];
    static int total=0;
    if(strcmp(cached,text)){
        snprintf(cached,sizeof cached,"%s",text);size_t n=strlen(cached),p=0;total=0;
        while(p<n&&total<(int)(sizeof starts/sizeof starts[0])){
            size_t end=cat_wrap_end(cached,p,n);starts[total]=p;ends[total]=end;total++;
            p=end;while(p<n&&(cached[p]==' '||cached[p]=='\n'||cached[p]=='\r'))p++;
        }
    }
    int max_first=total>visible_lines?total-visible_lines:0;
    if(*first_line<0)*first_line=0;
    if(*first_line>max_first)*first_line=max_first;
    for(int row=*first_line;row<total&&row<*first_line+visible_lines;row++){
        char b[201];size_t len=ends[row]-starts[row];if(len>=sizeof b)len=sizeof b-1;
        memcpy(b,cached+starts[row],len);b[len]=0;
        aw_native_fit(228,y+(row-*first_line)*24,680,1,b,0);
    }
    return total;
}
/* Home is screen 5. Screen 0 remains the full category chooser. */
static int cat_home_move(int i,int dir){
    int n=cat_home_count();if(i<0||i>=5+n)i=0;
    if(dir==1){if(i>=5)i=0;else if(i>=2)i--;}
    if(dir==2){if(i==0&&n)i=5;else if(i>=1&&i<4)i++;else if(i==4&&n)i=5+n-1;}
    if(dir==3){if(i>=6)i--;else if(i>=1&&i<=4)i=0;}
    if(dir==4){if(i==0)i=1;else if(i>=5&&i+1<5+n)i++;}
    return i;
}
static int cat_history_open(SDL_Renderer *r,int i,int *selected_ep){
    if(i<0||i>=cat_home_count())return 0;
    AwHistory h=*cat_home_row(i);memset(&cat_selected,0,sizeof cat_selected);
    cat_selected.id=h.id;cat_selected.year=h.year;cat_selected.episodes=h.episodes;
    snprintf(cat_selected.title,sizeof cat_selected.title,"%s",h.title);snprintf(cat_selected.canonical,sizeof cat_selected.canonical,"%s",h.canonical);
    snprintf(cat_selected.cover,sizeof cat_selected.cover,"%s",h.cover);snprintf(cat_selected.banner,sizeof cat_selected.banner,"%s",h.banner);
    cat_anilight_reset();cat_ep_page=h.page;cat_load_eps(r);
    int ep=h.episode;cat_dub=h.dub;cat_height=h.height;
    if(h.completed&&cat_step_available(ep,1)&&cat_select_number(r,ep+1,1))ep++;
    int found=0;for(int j=0;j<cat_ep_count;j++)if(cat_eps[j].number==ep){cat_ep_index=j;found=1;break;}
    if(!found||ep<=0||ep>=ANILIGHT_EP_CAP||!(cat_dub?cat_al_dub[ep]:cat_al_sub[ep])){snprintf(cat_status,sizeof cat_status,"Saved episode unavailable - choose an episode");return 0;}
    *selected_ep=ep;cat_al_available_count=0;cat_resume_record=h;cat_resume_requested=!h.completed&&h.position>=10000;return 1;
}
/* Native segmented control: no textures, heap allocations or new fonts. */
static void cat_seg_round(SDL_Renderer *r,int x,int y,int w,int h,int rad,int cr,int cg,int cb){
    SDL_SetRenderDrawColor(r,cr,cg,cb,255);
    for(int row=0;row<h;row++){
        int dy=row<rad?rad-1-row:row>=h-rad?row-(h-rad):0;
        int dx=rad;
        while(dx>0&&dx*dx+dy*dy>rad*rad)dx--;
        int inset=rad-dx;
        SDL_RenderDrawLine(r,x+inset,y+row,x+w-1-inset,y+row);
    }
}
static void cat_seg_cc(SDL_Renderer *r,int x,int y,int cr,int cg,int cb,int br,int bg,int bb){
    cat_seg_round(r,x,y,24,16,4,cr,cg,cb);
    cat_seg_round(r,x+2,y+2,20,12,2,br,bg,bb);
    SDL_SetRenderDrawColor(r,cr,cg,cb,255);
    /* Two small C shapes, drawn as pixel-aligned strokes. */
    for(int i=0;i<2;i++){
        int a=x+5+i*8;
        SDL_RenderDrawLine(r,a+1,y+5,a+5,y+5);
        SDL_RenderDrawLine(r,a,y+6,a,y+9);
        SDL_RenderDrawLine(r,a+1,y+10,a+5,y+10);
    }
}
static void cat_seg_mic(SDL_Renderer *r,int x,int y,int cr,int cg,int cb){
    cat_seg_round(r,x+8,y,8,15,4,cr,cg,cb);
    SDL_SetRenderDrawColor(r,cr,cg,cb,255);
    /* U-shaped microphone cradle, stem and stand. */
    for(int d=0;d<2;d++){
        SDL_RenderDrawLine(r,x+4+d,y+9,x+4+d,y+14);
        SDL_RenderDrawLine(r,x+19-d,y+9,x+19-d,y+14);
        SDL_RenderDrawLine(r,x+4+d,y+14,x+9,y+18-d);
        SDL_RenderDrawLine(r,x+19-d,y+14,x+14,y+18-d);
        SDL_RenderDrawLine(r,x+9,y+18-d,x+14,y+18-d);
        SDL_RenderDrawLine(r,x+11+d,y+18,x+11+d,y+22);
        SDL_RenderDrawLine(r,x+7,y+22+d,x+16,y+22+d);
    }
}
static void cat_detail_selector(SDL_Renderer *r,int x,int y,int sub,int dub,int selected){
    /* 222 x 48: same hit region and vertical footprint as Stage 3.5d/e. */
    cat_seg_round(r,x,y,222,48,14,66,64,81);
    cat_seg_round(r,x+1,y+1,220,46,13,24,24,31);
    for(int i=0;i<2;i++){
        const char *label=i?"DUB":"SUB";
        int enabled=i?dub:sub,active=enabled&&(selected==i);
        int bx=x+4+i*111;
        int br=24,bg=24,bb=31;
        int cr=165,cg=164,cb=179;
        if(active){br=108;bg=90;bb=246;cr=cg=cb=255;
            cat_seg_round(r,bx,y+4,103,40,11,br,bg,bb);
        }else if(!enabled){cr=91;cg=90;cb=105;}
        int tw=aw_native_width(label);
        int ix=bx+(103-(24+7+tw))/2;
        if(i)cat_seg_mic(r,ix,y+12,cr,cg,cb);
        else cat_seg_cc(r,ix,y+16,cr,cg,cb,br,bg,bb);
        aw_native_text(ix+31,y+12,1,label,cr,cg,cb);
    }
}
static int cat_mode_available(int dub){
    if(!cat_al_watch_loaded)return 0;
    for(int ep=1;ep<ANILIGHT_EP_CAP;ep++)if(dub?cat_al_dub[ep]:cat_al_sub[ep])return 1;
    return 0;
}
static int cat_ep_available(int i){return i>=0&&i<cat_ep_count&&(cat_dub?cat_eps[i].dub_available:cat_eps[i].sub_available);}
/* Detail-only enrichment, never changes canonical title, Kitsu ID or provider mapping. */
#ifdef AW_NATIVE_HD
static AwSkip42b cat_skip42b;
static int cat_skip_kitsu,cat_skip_mal;
static void cat_skip_prepare(SDL_Renderer *r,int ep){
 memset(&cat_skip42b,0,sizeof cat_skip42b);
 if(aw_native_skip_mode()==2||!cat_selected.id||ep<=0)return;
 int64_t m[3];uint64_t dur;int have=aw_db_find(AW_MARK_DB,cat_selected.id,ep,cat_dub,&dur,m);
 if(have!=0)return; /* manual record (including explicit clear), or damaged database */
 char path[192];snprintf(path,sizeof path,"ux0:data/aniwatch/video_info/online_mark_anilight_%d_%d_%s.txt",cat_selected.id,ep,cat_dub?"dub":"sub");
 FILE *f=fopen(path,"r");if(f){fclose(f);return;}if(errno!=ENOENT)return;
 cat_wait(r,"Loading episode metadata");DMNet net={cat_ca_pem,cat_ca_len,NULL,logmsg,3L};
 if(cat_skip_kitsu!=cat_selected.id||!cat_skip_mal){cat_skip_kitsu=cat_selected.id;cat_skip_mal=aw42b_mal(&net,cat_selected.id);}
 if(cat_skip_mal)aw42b_request(&net,cat_skip_mal,ep,0,&cat_skip42b);
 logmsg("ANISKIP online mal=%d episode=%d results=%d",cat_skip_mal,ep,cat_skip42b.n);
}
#endif
static void cat_local_metadata(SDL_Renderer *r){
 const char *lang=aw_native_language();if(!cat_selected.id||!lang||!strcmp(lang,"en"))return;
 const char *src=dm_regional(lang);char token[1024];int tmdb=dm_token(token,sizeof token);memset(token,0,sizeof token);
 if(!src&&!tmdb)return;
 DMNet net={cat_ca_pem,cat_ca_len,NULL,logmsg,5L};DMItem *items=calloc(DM_MAX,sizeof *items);if(!items)return;
 cat_wait(r,"Loading anime catalogue");
 const char *kind="tv"; /* Do not guess movies/season equivalence for TMDB. */
 const char *query=cat_selected.alias[1][0]&&src&&!strcmp(src,"bangumi")?cat_selected.alias[1]:cat_selected.title;
 if(src){int n=dm_request(&net,src,query,0,lang,kind,items,DM_MAX);int k=dm_match(&cat_selected,items,n);if(k>=0){DMItem m; if(dm_request(&net,src,NULL,items[k].id,lang,kind,&m,1)==1&&dm_match(&cat_selected,&m,1)==0){if(m.title[0])dm_copy(cat_selected.local_title,sizeof cat_selected.local_title,m.title);if(m.synopsis[0])dm_copy(cat_selected.synopsis,sizeof cat_selected.synopsis,m.synopsis);if(!cat_selected.cover[0]&&m.cover[0])dm_copy(cat_selected.cover,sizeof cat_selected.cover,m.cover);logmsg("META localized Kitsu=%d via %s=%d",cat_selected.id,src,m.id);free(items);return;}}}
 /* TMDB can localize a uniquely matched original TV title and year only. */
 if(tmdb&&cat_selected.episodes>1){int n=dm_request(&net,"tmdb",cat_selected.title,0,lang,kind,items,DM_MAX);int k=dm_match(&cat_selected,items,n);if(k>=0){DMItem *m=items+k;if(m->title[0])dm_copy(cat_selected.local_title,sizeof cat_selected.local_title,m->title);if(m->synopsis[0])dm_copy(cat_selected.synopsis,sizeof cat_selected.synopsis,m->synopsis);logmsg("META localized Kitsu=%d via tmdb=%d",cat_selected.id,m->id);}}
 free(items);
}
static void cat_detail_open(SDL_Renderer *r){
    cat_synopsis_offset=cat_synopsis_total_lines=0;cat_detail_focus=0;cat_detail_scroll=0;cat_ep_page=1;
    cat_anilight_reset();cat_load_eps(r);
    cat_local_metadata(r);
    if(!cat_mode_available(cat_dub)&&cat_mode_available(!cat_dub))cat_dub=!cat_dub;
}
/* Resolve once for the menu, discard the temporary URL. Playback resolves a fresh URL. */
static int cat_quality_open(SDL_Renderer *r,int ep){
    cat_al_available_count=0;int preferred=cat_height;
    cat_resolve(r,ep,cat_dub,cat_height,catalogue_selected_url);memset(catalogue_selected_url,0,sizeof catalogue_selected_url);memset(&cat_al_sources,0,sizeof cat_al_sources);
    if(!cat_al_available_count){cat_height=preferred;return 0;}
    cat_height=aw_quality_pick(cat_al_available_heights,cat_al_available_count,preferred);
    snprintf(cat_status,sizeof cat_status,"Choose an available resolution");return 1;
}
static int catalogue_browser(SDL_Window *win,SDL_Renderer *r){
    if(!cat_load_ca()){logmsg("CATALOGUE trust bundle load failed");return 0;}
    cat_count=cat_ep_count=cat_next=cat_ep_next=0;cat_anilight_reset();
    snprintf(cat_status,sizeof cat_status,"Choose a section");
    int screen=5,menu=0,selected_ep=0,redraw=1,rendered_screen=-1,home_index=0,detail_from_home=0;unsigned old=~0u;char line[256];cat_search_file();
    CatNav nav={.blocked=1};int nav_screen=-1,touch_down=0,touch_screen=-1,tx=0,ty=0,dragging=0,drag_start=0;SDL_FingerID finger=0;
    SDL_TouchID front=aw_native_front_touch();
    aw_history_load(AW_HISTORY_PATH,&cat_history);cat_history_page=0;cat_resume_requested=0;memset(&cat_featured,0,sizeof cat_featured);
    cat_section=1;cat_page=1;if(cat_browse(r)&&cat_count)cat_featured=cat_list[0];
    snprintf(cat_status,sizeof cat_status,"Choose an anime or browse the catalogue");
    for(;;){
        SDL_Event e;unsigned touch=0;int tap_index=-1;
        while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT){art_clear();return 0;}
            if(e.type==SDL_WINDOWEVENT&&e.window.event==SDL_WINDOWEVENT_EXPOSED)redraw=1;
            if(e.type==SDL_RENDER_DEVICE_RESET||e.type==SDL_RENDER_TARGETS_RESET){art_clear();redraw=1;}
            if((e.type==SDL_FINGERDOWN||e.type==SDL_FINGERUP||e.type==SDL_FINGERMOTION)&&e.tfinger.touchId==front){
                int x=(int)(e.tfinger.x*960),y=(int)(e.tfinger.y*544);
                if(e.type==SDL_FINGERDOWN&&!touch_down){touch_down=1;finger=e.tfinger.fingerId;touch_screen=screen;tx=x;ty=y;dragging=0;drag_start=cat_detail_scroll;}
                else if(e.type==SDL_FINGERMOTION&&touch_down&&e.tfinger.fingerId==finger&&touch_screen==2&&screen==2&&ty>=AW_DETAIL_TOP&&ty<AW_DETAIL_BOTTOM){
                    int dx=x-tx,dy=y-ty;
                    if(dragging||(abs(dy)>12&&abs(dy)>abs(dx))){dragging=1;cat_detail_scroll=aw_detail_clamp(drag_start-dy,cat_ep_count);redraw=1;}
                }
                else if(e.type==SDL_FINGERUP&&touch_down&&e.tfinger.fingerId==finger){
                    touch_down=0;if(touch_screen!=screen)continue;
                    int dx=x-tx,dy=y-ty;
                    if((dragging||(abs(dy)>25&&abs(dy)>abs(dx)))&&screen==2&&ty>=AW_DETAIL_TOP&&ty<AW_DETAIL_BOTTOM){
                        dragging=0;cat_detail_scroll=aw_detail_clamp(drag_start-dy,cat_ep_count);
                        if(cat_detail_scroll==0)cat_detail_focus=0;
                        else if(cat_ep_count&&cat_detail_scroll>0){cat_ep_index=aw_detail_nearest(cat_detail_scroll,cat_ep_index,cat_ep_count);cat_detail_focus=2;}
                        redraw=1;continue;
                    }
                    if(abs(dy)>45&&abs(dy)>abs(dx)&&screen==1){touch|=dy<0?SCE_CTRL_DOWN:SCE_CTRL_UP;continue;}
                    if(abs(dx)>25||abs(dy)>25||x<0||x>=960||y<0||y>=544)continue;
                    if(x>=808&&y<55&&screen!=4&&screen!=2){touch|=SCE_CTRL_CIRCLE;continue;}
                    if(screen==5){
                        if(x>=40&&x<590&&y>=76&&y<246){home_index=0;touch|=SCE_CTRL_CROSS;}
                        else if(x>=620&&x<920&&y>=76&&y<248){int q=(y-76)/44;if((y-76)%44<38&&q<4){home_index=q+1;touch|=SCE_CTRL_CROSS;}}
                        else if(y>=264&&y<302&&x>=760&&x<830)touch|=SCE_CTRL_LTRIGGER;
                        else if(y>=264&&y<302&&x>=850&&x<920)touch|=SCE_CTRL_RTRIGGER;
                        else if(x>=40&&x<940&&y>=310&&y<470){int q=(x-40)/300;if(q<cat_home_count()&&(x-40)%300<280){home_index=5+q;touch|=SCE_CTRL_CROSS;}}
                    }
                    else if(screen==0){for(int i=0;i<7;i++){int bx=40+(i%2)*450,by=86+(i/2)*78;if(x>=bx&&x<bx+430&&y>=by&&y<by+62){menu=i;touch|=SCE_CTRL_CROSS;break;}}
                        if(y>=420&&y<468&&x>=40&&x<260)touch|=SCE_CTRL_SQUARE;}
                    else if(screen==1){tap_index=cat_grid_hit(x,y,art_list_from(),cat_count);if(tap_index>=0){cat_index=tap_index;touch|=SCE_CTRL_CROSS;}
                        else if(y>=418&&y<466){if(x>=40&&x<220)touch|=SCE_CTRL_LTRIGGER;else if(x>=740&&x<920)touch|=SCE_CTRL_RTRIGGER;else if(x>=260&&x<420)touch|=SCE_CTRL_UP;else if(x>=540&&x<700)touch|=SCE_CTRL_DOWN;}
                        else if(!cat_count&&y>=210&&y<260)touch|=SCE_CTRL_SQUARE;}
                    else if(screen==2){
                        int content_y=y+cat_detail_scroll;
                        if(y<AW_DETAIL_TOP){if(x>=808)touch|=SCE_CTRL_CIRCLE;}
                        else if(y<AW_DETAIL_BOTTOM){
                            if(content_y>=263&&content_y<311){
                                if(x>=228&&x<424){cat_detail_focus=0;touch|=SCE_CTRL_CROSS;}
                                else if(x>=442&&x<572)touch|=SCE_CTRL_CIRCLE;
                                else if(x>=698&&x<808)touch|=SCE_CTRL_LTRIGGER;
                                else if(x>=810&&x<920)touch|=SCE_CTRL_RTRIGGER;
                            }else{int i=aw_detail_hit(x,y,cat_detail_scroll,cat_ep_count);
                                if(i>=0){cat_ep_index=i;cat_detail_focus=2;touch|=SCE_CTRL_CROSS;}}
                        }else if(y>=480&&y<505){if(x>=40&&x<220){cat_detail_focus=2;touch|=SCE_CTRL_LEFT;}else if(x>=740&&x<920){cat_detail_focus=2;touch|=SCE_CTRL_RIGHT;}else if(x>=360&&x<600)touch|=SCE_CTRL_SQUARE;}
                    }else if(screen==4){
                        if(x>=300&&x<660&&y>=166&&y<342){int i=(y-166)/44;if(i<cat_al_available_count){cat_height=cat_al_available_heights[i];redraw=1;}}
                        else if(y>=352&&y<400){if(x>=300&&x<470)touch|=SCE_CTRL_CROSS;else if(x>=490&&x<660)touch|=SCE_CTRL_CIRCLE;}
                    }
                }
            }
        }
        SceCtrlData pad={0};pad.lx=pad.ly=128;sceCtrlPeekBufferPositive(0,&pad,1);
        unsigned b=pad.buttons&~old;old=pad.buttons;
        if(nav_screen!=screen){nav_screen=screen;nav.blocked=1;nav.dir=0;}
        int dir=cat_axis(pad.lx,pad.ly);
        if(pad.buttons&SCE_CTRL_UP)dir=1;else if(pad.buttons&SCE_CTRL_DOWN)dir=2;else if(pad.buttons&SCE_CTRL_LEFT)dir=3;else if(pad.buttons&SCE_CTRL_RIGHT)dir=4;
        b&=~(SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT);
        dir=cat_nav_repeat(&nav,dir,SDL_GetTicks());
        if(dir==1)b|=SCE_CTRL_UP;else if(dir==2)b|=SCE_CTRL_DOWN;else if(dir==3)b|=SCE_CTRL_LEFT;else if(dir==4)b|=SCE_CTRL_RIGHT;
        /* Touch activation must not combine with a held stick movement. */
        if(touch)b=touch;else if(screen==2&&touch_down&&dragging)b=0;
        if(b)redraw=1;
        if(b&SCE_CTRL_CIRCLE){
            if(screen==5){art_clear();return 0;}
            if(screen==0)screen=5;
            else if(screen==4){catalogue_selected_url[0]=0;screen=2;}
            else if(screen==2){screen=detail_from_home?5:1;detail_from_home=0;cat_resume_requested=0;}
            else screen--;
        }
        else if(screen==5){
            int d=(b&SCE_CTRL_UP)?1:(b&SCE_CTRL_DOWN)?2:(b&SCE_CTRL_LEFT)?3:(b&SCE_CTRL_RIGHT)?4:0;
            if((b&SCE_CTRL_LTRIGGER)&&cat_history_page>0){cat_history_page--;home_index=5;}
            if((b&SCE_CTRL_RTRIGGER)&&cat_history_page+1<cat_history_pages()){cat_history_page++;home_index=5;}
            home_index=cat_home_move(home_index,d);
            if(b&SCE_CTRL_SQUARE){home_index=1;b|=SCE_CTRL_CROSS;}
            if(b&SCE_CTRL_CROSS){
                cat_resume_requested=0;detail_from_home=0;
                if(home_index==0&&cat_featured.id){cat_selected=cat_featured;cat_detail_open(r);detail_from_home=1;screen=2;}
                else if(home_index>=5){detail_from_home=2;cat_history_open(r,home_index-5,&selected_ep);cat_synopsis_offset=cat_synopsis_total_lines=0;cat_detail_focus=2;cat_detail_scroll=aw_detail_reveal(0,cat_ep_index,cat_ep_count);screen=2;}
                else if(home_index==2||home_index==0){menu=0;screen=0;}
                else {menu=cat_section=home_index==1?0:home_index==3?1:6;cat_page=1;if(cat_section!=0||cat_keyboard(win,r)){cat_browse(r);screen=1;}}
                old=~0u;
            }
        }
        else if(screen==0){
            if((b&SCE_CTRL_UP)&&menu>=2)menu-=2;if((b&SCE_CTRL_DOWN)&&menu+2<7)menu+=2;
            if((b&SCE_CTRL_LEFT)&&menu%2)menu--;if((b&SCE_CTRL_RIGHT)&&!(menu%2)&&menu+1<7)menu++;
            if(b&SCE_CTRL_CROSS){cat_section=menu;cat_page=1;
                    if(menu==0){if(cat_query[0]||cat_keyboard(win,r)){cat_browse(r);screen=1;}}else{cat_browse(r);screen=1;}old=~0u;
                }
            if(b&SCE_CTRL_SQUARE){cat_section=menu=0;if(cat_keyboard(win,r)){cat_page=1;cat_browse(r);screen=1;}old=~0u;}
        }else if(screen==1){
            int d=(b&SCE_CTRL_UP)?1:(b&SCE_CTRL_DOWN)?2:(b&SCE_CTRL_LEFT)?3:(b&SCE_CTRL_RIGHT)?4:0;
            cat_index=cat_grid_move(cat_index,cat_count,d);
            if((b&SCE_CTRL_RTRIGGER)&&cat_next){cat_page++;cat_browse(r);}if((b&SCE_CTRL_LTRIGGER)&&cat_page>1){cat_page--;cat_browse(r);}
            if((b&SCE_CTRL_SQUARE)&&!cat_count){cat_browse(r);old=~0u;}
            if((b&SCE_CTRL_CROSS)&&cat_count){detail_from_home=0;cat_selected=cat_list[cat_index];cat_resume_requested=0;cat_detail_open(r);screen=2;old=~0u;}
        }else if(screen==2){
            if(b&SCE_CTRL_LTRIGGER){if(cat_mode_available(0))cat_dub=0;else snprintf(cat_status,sizeof cat_status,"SUB unavailable");}
            if(b&SCE_CTRL_RTRIGGER){if(cat_mode_available(1))cat_dub=1;else snprintf(cat_status,sizeof cat_status,"DUB unavailable");}
            if(b&SCE_CTRL_TRIANGLE){if(cat_detail_scroll){cat_detail_scroll=0;cat_detail_focus=0;}else if(cat_synopsis_offset+3<cat_synopsis_total_lines)cat_synopsis_offset++;else cat_synopsis_offset=0;}
            if(b&SCE_CTRL_SQUARE){cat_anilight_reset();cat_load_eps(r);if(!cat_mode_available(cat_dub)&&cat_mode_available(!cat_dub))cat_dub=!cat_dub;cat_detail_scroll=0;cat_detail_focus=0;old=~0u;}
            if(b&SCE_CTRL_DOWN){
                if(cat_detail_focus!=2){cat_detail_focus=2;cat_ep_index=0;}
                else if(cat_ep_index+1<cat_ep_count)cat_ep_index++;
                else if(cat_ep_next){cat_ep_page++;cat_load_eps(r);cat_detail_scroll=aw_detail_clamp(AW_DETAIL_EP_Y-AW_DETAIL_TOP-4,cat_ep_count);}
                cat_detail_scroll=aw_detail_reveal(cat_detail_scroll,cat_ep_index,cat_ep_count);
            }
            if(b&SCE_CTRL_UP){
                if(cat_detail_focus==2&&cat_ep_index>0){cat_ep_index--;cat_detail_scroll=aw_detail_reveal(cat_detail_scroll,cat_ep_index,cat_ep_count);}
                else{cat_detail_focus=0;cat_detail_scroll=0;}
            }
            if(b&SCE_CTRL_LEFT){if(cat_detail_focus==2&&cat_ep_page>1){cat_ep_page--;cat_load_eps(r);cat_detail_scroll=aw_detail_clamp(AW_DETAIL_EP_Y-AW_DETAIL_TOP-4,cat_ep_count);}else if(cat_detail_focus!=2){cat_detail_focus=0;cat_detail_scroll=0;}}
            if(b&SCE_CTRL_RIGHT){if(cat_detail_focus==2&&cat_ep_next){cat_ep_page++;cat_load_eps(r);cat_detail_scroll=aw_detail_clamp(AW_DETAIL_EP_Y-AW_DETAIL_TOP-4,cat_ep_count);}else if(cat_detail_focus!=2){cat_detail_focus=1;cat_detail_scroll=0;}}
            if(b&SCE_CTRL_CROSS){
                if(cat_detail_focus==1){screen=detail_from_home?5:1;detail_from_home=0;cat_resume_requested=0;}
                else if(cat_ep_count){
                    int i=cat_ep_index;
                    if(cat_detail_focus==0&&!cat_ep_available(i))for(int j=0;j<cat_ep_count;j++)if(cat_ep_available(j)){i=j;break;}
                    if(cat_ep_available(i)){
                        cat_ep_index=i;cat_detail_focus=2;cat_detail_scroll=aw_detail_reveal(cat_detail_scroll,i,cat_ep_count);selected_ep=cat_eps[i].number;
                        if(cat_resume_requested&&(cat_resume_record.episode!=(unsigned)selected_ep||cat_resume_record.dub!=(unsigned)cat_dub))cat_resume_requested=0;
                        if(cat_quality_open(r,selected_ep))screen=4;
                    }else snprintf(cat_status,sizeof cat_status,aw_native_tr("Selected episode unavailable in %s"),cat_dub?"DUB":"SUB");
                }else snprintf(cat_status,sizeof cat_status,"No episodes loaded - Square to retry");
                old=~0u;
            }
        }else if(screen==4){
            if(b&(SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT)){
                int step=(b&(SCE_CTRL_DOWN|SCE_CTRL_RIGHT))?1:-1;
                cat_height=aw_quality_step(cat_al_available_heights,cat_al_available_count,cat_height,step);
            }
            if(b&SCE_CTRL_CROSS){
                int played=0,switched=0;
                for(;;){
                cat_al_available_count=0;
                int wanted=cat_height;
                if(!cat_resolve(r,selected_ep,cat_dub,wanted,catalogue_selected_url)){
                    if(!cat_al_available_count||!cat_al_pick_source(wanted,1,catalogue_selected_url,sizeof catalogue_selected_url)){
                        if(switched||!cat_al_available_count)screen=2;
                        break;
                    }
                    logmsg("QUALITY missing %dp; using %dp",wanted,cat_height);
                }
                {
                    logmsg("CATALOGUE handoff id=%d episode=%d language=%s height=%d provider=anilight (URL omitted)",cat_selected.id,selected_ep,cat_dub?"dub":"sub",cat_height);
                    snprintf(catalogue_play_title,sizeof catalogue_play_title,"%s",cat_display_title(&cat_selected));
                    char ep_label[96];snprintf(ep_label,sizeof ep_label,aw_native_tr("Episode %d"),selected_ep);
                    snprintf(catalogue_play_subtitle,sizeof catalogue_play_subtitle,"%s  |  %s  |  %dp",ep_label,cat_dub?"DUB":"SUB",cat_height);
                    catalogue_play_ep=selected_ep;catalogue_switch=0;
#ifdef AW_NATIVE_HD
                    cat_skip_prepare(r,selected_ep);
#endif
                    art_clear();played=play_file(r);
#ifdef AW_NATIVE_HD
                    /* Only retry explicit format rejection before playback. */
                    if(played==AW_HD_INCOMPATIBLE){
                        while(played==AW_HD_INCOMPATIBLE){
                            int rejected=cat_height;
                            if(!cat_al_pick_source(rejected,1,catalogue_selected_url,sizeof catalogue_selected_url))break;
                            logmsg("QUALITY incompatible %dp; trying %dp",rejected,cat_height);
                            aw_native_loading("Trying compatible resolution","Please wait");SDL_RenderPresent(r);
                            snprintf(catalogue_play_subtitle,sizeof catalogue_play_subtitle,"%s  |  %s  |  %dp",ep_label,cat_dub?"DUB":"SUB",cat_height);
                            played=play_file(r);
                        }
                    }
#endif
                    cat_resume_requested=0;
                    catalogue_play_ep=0;catalogue_selected_url[0]=0;
                    screen=2; /* return to combined details, retaining episode and language */
                    snprintf(cat_status,sizeof cat_status,"%s",played<0?"No compatible MP4 resolution available":played?"Playback finished":"Playback stopped");
                    old=~0u;redraw=1;
                    int step=catalogue_switch;catalogue_switch=0;
                    if(!step)break;
                    int next=selected_ep+step;
                    if(!cat_step_available(selected_ep,step)||!cat_select_number(r,next,step)){
                        snprintf(cat_status,sizeof cat_status,"Adjacent episode unavailable - select an episode");break;
                    }
                    selected_ep=next;cat_detail_scroll=aw_detail_reveal(cat_detail_scroll,cat_ep_index,cat_ep_count);switched=1;
                }
                }
            }
        }
        if(art_sync(screen==4?2:screen))redraw=1;
        if(!redraw){SDL_Delay(20);continue;}
        if(rendered_screen!=screen){aw_native_release_text();rendered_screen=screen;}
        cat_begin(r,AW_ONLINE_STAGE_LABEL);if(screen!=2&&screen!=4)aw_native_panel(808,8,128,39,"Back",0);
        if(screen==5){
            aw_native_banner(art_texture(cat_featured.banner,550,170),40,76,550,170);
            aw_native_fit(55,88,520,1,"Featured - Popular anime",0);
            aw_native_fit(55,148,520,3,cat_featured.id?cat_display_title(&cat_featured):"Browse anime",0);
            aw_native_panel(55,194,210,38,"View details",home_index==0);
            const char *quick[]={"Search","Browse categories","Popular","Latest episodes"};
            for(int i=0;i<4;i++)aw_native_panel(620,76+i*44,300,38,quick[i],home_index==i+1);
            snprintf(line,sizeof line,"%s  |  %d / %d",aw_native_tr("Continue Watching"),cat_history_page+1,cat_history_pages());aw_native_fit(40,268,690,3,line,0);
            if(cat_history_pages()>1){aw_native_panel(760,264,70,38,"L <",0);aw_native_panel(850,264,70,38,"R >",0);}
            if(!cat_home_count())aw_native_fit(40,323,880,1,"Watch an episode to see your progress here",1);
            for(int i=0;i<cat_home_count();i++){
                AwHistory *h=cat_home_row(i);int x=40+i*300;
                aw_native_card(art_texture(h->cover,96,144),x,310,96,144,"","",home_index==i+5);
                aw_native_fit(x+108,314,172,1,h->title,0);
                snprintf(line,sizeof line,aw_native_tr("EP %u | %s"),h->episode,h->dub?"Dub":"Sub");aw_native_fit(x+108,350,172,0,line,1);
                if(h->completed)snprintf(line,sizeof line,"Finished");else snprintf(line,sizeof line,aw_native_tr("%llu:%02llu / %llu:%02llu"),(unsigned long long)(h->position/60000),(unsigned long long)(h->position/1000%60),(unsigned long long)(h->duration/60000),(unsigned long long)(h->duration/1000%60));
                aw_native_fit(x+108,378,172,0,line,1);
                debug_box(r,x+108,412,160,4,68,68,76);debug_box(r,x+108,412,(int)(160*h->position/h->duration),4,108,99,255);
                aw_native_fit(x+108,430,172,0,h->completed?"Next / replay":"Resume",0);
            }
        }else if(screen==0){
            for(int i=0;i<7;i++)aw_native_panel(40+(i%2)*450,86+(i/2)*78,430,62,cat_sections[i],i==menu);
            aw_native_panel(40,420,220,48,"New search",0);
            if(cat_query[0]){snprintf(line,sizeof line,aw_native_tr("Saved search: %s"),cat_query);aw_native_fit(280,432,640,1,line,1);}
        }else if(screen==1){
            snprintf(line,sizeof line,"%s  |  %s %d",aw_native_tr(cat_sections[cat_section]),aw_native_tr("Page"),cat_page);aw_native_fit(29,76,900,3,line,0);
            int from=art_list_from();
            for(int i=from;i<cat_count&&i<from+CAT_COLS;i++){
                int x=CAT_CARD_X+(i-from)*CAT_CARD_STEP;
                if(cat_section==6)snprintf(line,sizeof line,aw_native_tr("EP %d"),cat_latest_epnum[i]);
                else if(cat_list[i].episodes>0)snprintf(line,sizeof line,aw_native_tr("%d EP"),cat_list[i].episodes);else line[0]=0;
                aw_native_card(art_texture(cat_list[i].cover,CAT_CARD_W,CAT_CARD_H),x,CAT_CARD_Y,CAT_CARD_W,CAT_CARD_H,cat_display_title(&cat_list[i]),line,i==cat_index);
            }
            if(cat_count){aw_native_fit(29,379,900,2,cat_display_title(&cat_list[cat_index]),0);
                snprintf(line,sizeof line,"%s %d / %d  |  %s: %d",aw_native_tr("Row"),from/CAT_COLS+1,(cat_count+CAT_COLS-1)/CAT_COLS,aw_native_tr("Results"),cat_count);aw_native_fit(29,402,900,0,line,1);
            }else aw_native_panel(360,210,240,50,"Retry",1);
            aw_native_panel(40,418,180,48,aw41_nav("L: ","Previous page"),0);aw_native_panel(260,418,160,48,aw41_nav("Up: ","Previous row"),0);
            aw_native_panel(540,418,160,48,aw41_nav("Down: ","Next row"),0);aw_native_panel(740,418,180,48,aw41_nav("R: ","Next page"),0);
            aw_native_fit(29,479,900,0,aw41_browse_hint(),1);
        }else if(screen==2||screen==4){
            cat_detail_scroll=aw_detail_clamp(cat_detail_scroll,cat_ep_count);
            int sc=cat_detail_scroll;
            SDL_Rect clip={0,AW_DETAIL_TOP,960,AW_DETAIL_BOTTOM-AW_DETAIL_TOP};
            SDL_RenderSetClipRect(r,&clip);
            if(aw_detail_visible(70,240,sc)){
                if(aw_detail_visible(70,180,sc))aw_native_banner(art_texture(cat_selected.banner,640,180),280,70-sc,640,180);
                art_draw(r,cat_selected.cover,40,70-sc,160,240);
            }
            if(aw_detail_visible(70,40,sc))aw_native_fit(228,70-sc,700,3,cat_display_title(&cat_selected),0);
            if(aw_detail_visible(112,32,sc)){
                snprintf(line,sizeof line,aw_native_tr("%s  |  %d  |  %d episodes  |  Rating: %s"),cat_selected.status,cat_selected.year,cat_selected.episodes,cat_selected.score[0]?cat_selected.score:"Unknown");
                aw_native_fit(228,112-sc,700,1,line,0);
            }
            if(aw_detail_visible(144,28,sc))aw_native_fit(228,144-sc,700,0,cat_selected.genres,1);
            if(aw_detail_visible(172,80,sc)){
                if(cat_selected.synopsis[0])cat_synopsis_total_lines=cat_wrap(r,172-sc,cat_selected.synopsis,&cat_synopsis_offset,3);
                else aw_native_fit(228,172-sc,680,1,"No synopsis available",1);
            }
            if(aw_detail_visible(263,48,sc)){
                aw_native_panel(228,263-sc,196,48,cat_resume_requested?"Resume":"Watch Now",cat_detail_focus==0);
                aw_native_panel(442,263-sc,130,48,"Back",cat_detail_focus==1);
                int sub=cat_mode_available(0),dub=cat_mode_available(1);
                cat_detail_selector(r,698,263-sc,sub,dub,cat_dub);
            }
            if(aw_detail_visible(320,30,sc)){
                aw_native_fit(40,320-sc,500,2,"Episodes",0);
                snprintf(line,sizeof line,"%s %d  |  %s: %d",aw_native_tr("Page"),cat_ep_page,aw_native_tr("Episodes"),cat_selected.episodes);aw_native_fit(650,326-sc,270,0,line,1);
            }
            for(int i=0;i<cat_ep_count;i++){
                int y=AW_DETAIL_EP_Y+i*AW_DETAIL_EP_STEP;
                if(!aw_detail_visible(y,AW_DETAIL_EP_H,sc))continue;
                snprintf(line,sizeof line,aw_native_tr("%s  |  %s"),cat_dub?"DUB":"SUB",aw_native_tr(cat_ep_available(i)?"Available":"Unavailable"));
                aw_native_episode(y-sc,cat_eps[i].number,cat_eps[i].title,line,cat_detail_focus==2&&i==cat_ep_index);
            }
            if(!cat_ep_count&&aw_detail_visible(375,32,sc))aw_native_fit(40,375-sc,880,1,"No episodes loaded - Square to retry",1);
            SDL_RenderSetClipRect(r,NULL);
            /* Opaque overlays also protect the fixed UI on drivers with imperfect clipping. */
            debug_box(r,0,0,960,AW_DETAIL_TOP,20,21,30);
            debug_box(r,24,50,56,3,108,99,255);
            aw_native_text(24,10,3,AW_ONLINE_STAGE_LABEL,152,144,255);
            aw_native_panel(808,8,128,39,"Back",0);
            debug_box(r,0,AW_DETAIL_BOTTOM,960,544-AW_DETAIL_BOTTOM,20,21,30);
            aw_native_fit(40,480,180,0,aw41_nav("< ","Previous page"),1);aw_native_fit(228,480,505,0,"L/R Sub/Dub | Square Retry | Triangle Top / Synopsis",1);aw_native_fit(740,480,180,0,aw41_nav("", "Next page"),1);
            int max=aw_detail_max(cat_ep_count);
            if(max){debug_box(r,939,AW_DETAIL_TOP+6,4,AW_DETAIL_BOTTOM-AW_DETAIL_TOP-12,42,42,56);
                int track=AW_DETAIL_BOTTOM-AW_DETAIL_TOP-12,thumb=track*track/(track+max);if(thumb<22)thumb=22;
                debug_box(r,939,AW_DETAIL_TOP+6+(track-thumb)*sc/max,4,thumb,108,99,255);}
            if(screen==4){
                SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);SDL_SetRenderDrawColor(r,0,0,0,190);SDL_RenderFillRect(r,NULL);
                debug_box(r,260,105,440,312,23,23,32);
                aw_native_fit(300,116,360,2,"Select resolution",0);
                snprintf(line,sizeof line,aw_native_tr("Episode %d  |  %s"),selected_ep,cat_dub?"DUB":"SUB");aw_native_fit(300,144,360,0,line,1);
                for(int i=0;i<cat_al_available_count&&i<4;i++){
                    snprintf(line,sizeof line,aw_native_tr("%dp"),cat_al_available_heights[i]);aw_native_panel(300,166+i*44,360,40,line,cat_height==cat_al_available_heights[i]);
                }
                aw_native_panel(300,352,170,48,cat_resume_requested?"Resume":"Play",1);aw_native_panel(490,352,170,48,"Back",0);
            }
        }
        cat_line(r,507,2,cat_status);SDL_RenderPresent(r);redraw=0;SDL_Delay(20);
    }
}
#endif
