/* Separate online UI, included after the main app's drawing and network helpers.
 * No references to local player internals. */
#include "online_parse.h"
#include "online_stream.h"
#include "online_host.h"
#define ONLINE_CONFIG DATA_ROOT "/system/online_server.txt"
#define ONLINE_LOG DATA_ROOT "/logs/online_debug.log"
#define AW_BODY_MAX (64*1024)
enum { AW_HEALTH=1, AW_SEARCH, AW_EPISODES, AW_PLAY };
static AwHost online_cfg;
static char online_host[256], online_status[256]="Square: search for anime. Triangle: connection test.";
static char aw_query[151], aw_edit[151], aw_title[192], aw_id[24];
static AwSearch aw_results[AW_SEARCH_MAX];
static AwEpisode aw_episodes[AW_EP_MAX];
static int aw_nresults, aw_nepisodes, aw_result_sel, aw_ep_sel, aw_screen, aw_dub;
static int aw_kb, aw_kb_seen;
static float aw_kb_t;
static SDL_Thread *aw_thread;
static SDL_atomic_t aw_done;
static struct { int kind; char path[600], body[AW_BODY_MAX]; AwHost host; size_t used; long http; CURLcode rc; } aw_job;
static void aw_log(void){FILE *f=fopen(ONLINE_LOG,"a");if(f){fprintf(f,"%s: %s\n",online_host,online_status);fclose(f);}}
static int online_read_host(void) {
    int ok=aw_host_read(&online_cfg);snprintf(online_host,sizeof online_host,"%s",ok?online_cfg.base:"");return ok;
}
static size_t aw_write(void *ptr,size_t size,size_t count,void *unused){
    (void)unused;
    if(size && count>(sizeof aw_job.body-1-aw_job.used)/size)return 0;
    size_t n=size*count;memcpy(aw_job.body+aw_job.used,ptr,n);aw_job.used+=n;aw_job.body[aw_job.used]=0;return n;
}
static int aw_worker(void *unused){
    (void)unused;CURL *c=curl_easy_init();aw_job.rc=CURLE_FAILED_INIT;
    if(c){char url[900];snprintf(url,sizeof url,"%s%s",aw_job.host.base,aw_job.path);
        if(!aw_curl_security(c,&aw_job.host)){curl_easy_cleanup(c);SDL_AtomicSet(&aw_done,1);return 0;}
        curl_easy_setopt(c,CURLOPT_URL,url);curl_easy_setopt(c,CURLOPT_PROXY,"");
        curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,aw_write);curl_easy_setopt(c,CURLOPT_WRITEDATA,NULL);
        curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT_MS,3500L);curl_easy_setopt(c,CURLOPT_TIMEOUT_MS,20000L);
        curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
        aw_job.rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&aw_job.http);curl_easy_cleanup(c);
    }
    SDL_AtomicSet(&aw_done,1);return 0;
}
static void aw_start(int kind,const char *path){
    if(aw_thread)return;
    if(!online_read_host()){snprintf(online_status,sizeof online_status,"Set HTTPS hostname and 64-character token in online_server.txt");aw_log();return;}
    if(!net_init()){snprintf(online_status,sizeof online_status,"Network initialization failed");aw_log();return;}
    memset(&aw_job,0,sizeof aw_job);aw_job.kind=kind;
    aw_job.host=online_cfg;snprintf(aw_job.path,sizeof aw_job.path,"%s",path);
    snprintf(online_status,sizeof online_status,"%s...",kind==AW_SEARCH?"Searching":kind==AW_EPISODES?"Loading episodes":kind==AW_PLAY?"Preparing episode":"Testing connection");
    SDL_AtomicSet(&aw_done,0);aw_thread=SDL_CreateThreadWithStackSize(aw_worker,"aw_online",256*1024,NULL);
    if(!aw_thread){snprintf(online_status,sizeof online_status,"Could not start online worker");aw_log();}
}
static void online_test(void){aw_start(AW_HEALTH,"/health");}
static void aw_search(void){
    if(!aw_query[0]||aw_thread)return;
    char encoded[460],path[600];url_enc(aw_query,encoded,sizeof encoded);snprintf(path,sizeof path,"/search?q=%s",encoded);
    aw_screen=0;aw_nresults=0;aw_result_sel=0;aw_start(AW_SEARCH,path);
}
static void aw_load_episodes(void){
    if(!aw_id[0]||aw_thread)return;
    char path[100];snprintf(path,sizeof path,"/episodes?id=%s&mode=%s",aw_id,aw_dub?"dub":"sub");
    aw_screen=1;aw_nepisodes=0;aw_ep_sel=0;aw_start(AW_EPISODES,path);
}
static void aw_pick_result(void){
    if(aw_thread||aw_result_sel<0||aw_result_sel>=aw_nresults)return;
    snprintf(aw_id,sizeof aw_id,"%s",aw_results[aw_result_sel].id);
    snprintf(aw_title,sizeof aw_title,"%s",aw_results[aw_result_sel].title);aw_load_episodes();
}
static void aw_pick_episode(void){
    if(aw_thread||aw_ep_sel<0||aw_ep_sel>=aw_nepisodes)return;
    char path[160];snprintf(path,sizeof path,"/play?id=%s&episode=%s&mode=%s",aw_id,aw_episodes[aw_ep_sel].number,aw_dub?"dub":"sub");
    aw_start(AW_PLAY,path);
}
static void aw_toggle(void){if(aw_screen==1&&!aw_thread){aw_dub=!aw_dub;aw_load_episodes();}}
static void aw_launch_playlist(const char *id,int count);
static void aw_finish(void){
    if(!aw_thread||!SDL_AtomicGet(&aw_done))return;
    SDL_WaitThread(aw_thread,NULL);aw_thread=NULL;
    if(aw_job.rc!=CURLE_OK)snprintf(online_status,sizeof online_status,"Connection failed: %s",curl_easy_strerror(aw_job.rc));
    else if(aw_job.kind==AW_PLAY&&aw_job.http==202)snprintf(online_status,sizeof online_status,"Preparing video on server. Select episode again in a few seconds.");
    else if(aw_job.http!=200)snprintf(online_status,sizeof online_status,"HTTP %ld: %.150s",aw_job.http,aw_job.body);
    else if(aw_job.kind==AW_HEALTH){
        if(!strcmp(aw_job.body,"ok; provider configured=true"))snprintf(online_status,sizeof online_status,"Connected. Provider configured.");
        else if(!strcmp(aw_job.body,"ok; provider configured=false"))snprintf(online_status,sizeof online_status,"Connected. Provider not configured.");
        else snprintf(online_status,sizeof online_status,"Unexpected health response");
    } else if(aw_job.kind==AW_SEARCH){
        aw_nresults=aw_search_parse(aw_job.body,aw_results);aw_result_sel=0;
        snprintf(online_status,sizeof online_status,"%d search result%s",aw_nresults,aw_nresults==1?"":"s");
    } else if(aw_job.kind==AW_EPISODES){
        aw_nepisodes=aw_episode_parse(aw_job.body,aw_episodes);aw_ep_sel=0;
        snprintf(online_status,sizeof online_status,"%d %s episode%s",aw_nepisodes,aw_dub?"Dub":"Sub",aw_nepisodes==1?"":"s");
    } else if(aw_job.kind==AW_PLAY){
        char id[33],extra;int count=0;
        if(sscanf(aw_job.body,"READY %32s %d %c",id,&count,&extra)==2&&count>=1&&count<=32&&(!strcmp(id,"demo")||(strlen(id)==32&&strspn(id,"0123456789abcdef")==32))){
            if(page==PG_ONLINE&&!in_details&&!in_settings&&!drawer_open&&!in_player&&!in_fetch&&!rs_open)aw_launch_playlist(id,count);
            else snprintf(online_status,sizeof online_status,"Video ready; return to Online and select episode again.");
        }else snprintf(online_status,sizeof online_status,"Invalid playback response");
    }
    aw_log();
}
static void aw_keyboard(void){
    if(aw_thread||aw_kb)return;aw_kb=1;aw_kb_seen=0;aw_kb_t=0;aw_edit[0]=0;SDL_StartTextInput();
}
static void aw_text_event(const char *s){
    if(!aw_kb)return;size_t n=strlen(aw_edit),len=strlen(s);
    if(len<=sizeof aw_edit-1-n)memcpy(aw_edit+n,s,len+1);
}
static void aw_update_keyboard(float dt){
    aw_kb_t+=dt;
    if(SDL_IsScreenKeyboardShown(win)){aw_kb_seen=1;return;}
    if(!aw_kb_seen&&aw_kb_t<=1.5f)return;
    aw_kb=0;SDL_StopTextInput();
    char *s=aw_edit;while(*s==' ')s++;
    size_t n=strlen(s);while(n&&s[n-1]==' ')s[--n]=0;
    if(*s){snprintf(aw_query,sizeof aw_query,"%s",s);aw_search();}
    else if(!aw_kb_seen)snprintf(online_status,sizeof online_status,"Keyboard unavailable. Try Square again.");
    tap_pending=0;
}
static void aw_launch_playlist(const char *id,int chunks){
    fill(0,0,SCREEN_W,SCREEN_H,C_BG,255);textc(F_SUB,480,272,AL_C,"Starting online episode...",C_TEXT,255);SDL_RenderPresent(ren);
    int count=aw_stream_playlist(ren,&aw_job.host,id,chunks);
    SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);
    read_input();btn_old=btn;tap_pending=0;nhits_prev=0;t_down=0;
    snprintf(online_status,sizeof online_status,"Episode playback: %d/%d chunks. See online_playback_test.log",count,chunks);
}
static void aw_play_test(void){
    if(aw_thread||aw_kb)return;
    if(!online_read_host()||!net_init()){snprintf(online_status,sizeof online_status,"Check online_server.txt and Wi-Fi");aw_log();return;}
    fill(0,0,SCREEN_W,SCREEN_H,C_BG,255);textc(F_SUB,480,272,AL_C,"Starting Stage 9 playback test...",C_TEXT,255);SDL_RenderPresent(ren);
    int count=aw_stream_test(ren,&online_cfg);
    SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);
    read_input();btn_old=btn;tap_pending=0;nhits_prev=0;t_down=0;
    snprintf(online_status,sizeof online_status,"Playback test: %d/3 chunks. See online_playback_test.log",count);aw_log();
}
static void aw_button(int x,int y,int w,const char *label,int action,int active){
    if(active)rrect(x,y,w,38,10,C_ACCENT,255);else rrect(x,y,w,38,10,C_PANEL2,255);
    textc(F_BODYB,x+w/2,y+19,AL_C,label,C_TEXT,255);
    hit(x,y,w,38,H_ONLINE_ACTION,action,1);
}
enum { AW_ACT_SEARCH, AW_ACT_HEALTH, AW_ACT_TEST, AW_ACT_SUB, AW_ACT_DUB, AW_ACT_BACK };
static void aw_action(int action){
    if(aw_kb||aw_thread)return;
    switch(action){
    case AW_ACT_SEARCH:aw_keyboard();break;
    case AW_ACT_HEALTH:online_test();break;
    case AW_ACT_TEST:aw_play_test();break;
    case AW_ACT_SUB:if(aw_dub)aw_toggle();break;
    case AW_ACT_DUB:if(!aw_dub)aw_toggle();break;
    case AW_ACT_BACK:aw_screen=0;snprintf(online_status,sizeof online_status,"%d search results",aw_nresults);break;
    }
}
static void draw_online(void){
    fill(0,0,SCREEN_W,SCREEN_H,C_BG,255);
    text(F_H2,32,76,AL_L,aw_screen?fit_cached(F_H2,aw_title,880):"Online Anime",C_TEXT,255);
    aw_button(32,120,180,"Search",AW_ACT_SEARCH,0);
    aw_button(224,120,182,"Connection",AW_ACT_HEALTH,0);
    aw_button(418,120,188,"Playback test",AW_ACT_TEST,0);
    if(aw_screen){aw_button(632,120,120,"Sub",AW_ACT_SUB,!aw_dub);aw_button(764,120,120,"Dub",AW_ACT_DUB,aw_dub);}
    else textc(F_SMALL,925,139,AL_R,"Stage 9 / online beta",C_DIM,255);
    char line[256];
    if(aw_screen)snprintf(line,sizeof line,"%s episodes | %d available",aw_dub?"Dub":"Sub",aw_nepisodes);
    else snprintf(line,sizeof line,"Search: %s",aw_query[0]?aw_query:"Press Square or tap Search");
    text(F_BODY,34,169,AL_L,fit_cached(F_BODY,line,890),C_SOFT,255);
    int count=aw_screen?aw_nepisodes:aw_nresults,sel=aw_screen?aw_ep_sel:aw_result_sel;
    const int visible=6;
    int start=sel>=visible?sel-visible+1:0;
    for(int i=start;i<count&&i<start+visible;i++){
        int y=200+(i-start)*42;
        if(i==sel)rrect(32,y,896,38,9,C_TINT,255);else rrect(32,y,896,38,9,C_PANEL,255);
        if(aw_screen)snprintf(line,sizeof line,"Episode %s",aw_episodes[i].number);
        else snprintf(line,sizeof line,"%s",aw_results[i].title);
        textc(F_BODYB,48,y+19,AL_L,fit_cached(F_BODYB,line,800),C_TEXT,255);
        if(i==sel)textc(F_SMALL,910,y+19,AL_R,">",C_ACCLT,255);
        hit(32,y,896,38,H_ONLINE_ROW,i,1);
    }
    if(!count)textc(F_BODY,480,315,AL_C,aw_thread?"Please wait...":aw_screen?"No episodes loaded":"Search to browse anime",C_DIM,255);
    text(F_SMALL,34,460,AL_L,fit_cached(F_SMALL,online_status,890),C_SOFT,255);
    if(aw_thread)text(F_SMALL,34,480,AL_L,"Network request in progress",C_DIM,255);
    if(aw_kb)textc(F_SMALL,480,485,AL_C,fit_cached(F_SMALL,aw_edit,880),C_TEXT,255);
}
static void aw_row(int i){
    if(aw_thread||aw_kb)return;
    if(aw_screen){if(i>=0&&i<aw_nepisodes){aw_ep_sel=i;aw_pick_episode();}}
    else if(i>=0&&i<aw_nresults){aw_result_sel=i;aw_pick_result();}
}
static void update_online(float dt){
    if(aw_kb||aw_thread)return;
    if(pressed(SCE_CTRL_SQUARE)){aw_keyboard();return;}
    if(pressed(SCE_CTRL_TRIANGLE)){if(aw_screen)aw_toggle();else online_test();return;}
    if(pressed(SCE_CTRL_SELECT)){aw_play_test();return;}
    if(pressed(SCE_CTRL_CIRCLE)){if(aw_screen)aw_action(AW_ACT_BACK);else go_page(PG_HOME);return;}
    int *sel=aw_screen?&aw_ep_sel:&aw_result_sel,count=aw_screen?aw_nepisodes:aw_nresults;
    if(n_up(dt)&&*sel>0)(*sel)--;
    if(n_down(dt)&&*sel<count-1)(*sel)++;
    if(aw_screen){if(n_left(dt)){*sel-=6;if(*sel<0)*sel=0;}if(n_right(dt)&&count){*sel+=6;if(*sel>=count)*sel=count-1;}}
    if(pressed(SCE_CTRL_CROSS)){if(aw_screen)aw_pick_episode();else if(count)aw_pick_result();else aw_keyboard();}
}
