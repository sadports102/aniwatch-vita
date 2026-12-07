/* Offline marks menu only. Requests run on a worker; rendering and applying
 * suggestions stay on the main thread. No changes to local paths or saved marks. */
#include "manual_skip42f.h"
enum { AWF_IDLE,AWF_KEYBOARD,AWF_AUTO,AWF_SEARCH,AWF_RESULTS,AWF_LOOKUP,AWF_PREVIEW };
static struct {
    int state,seen,submit,cancel,sel,n,mal,episode,ok,rows,manual;
    float keyboard_t;
    char query[151];
    Show show; Episode ep; uint64_t duration;
    DMItem items[DM_MAX];
    int64_t marks[3];
    SDL_Thread *thread; SDL_atomic_t done,stop;
} awf;
static int aw42f_cancelled(void){return SDL_AtomicGet(&awf.stop);}
static int aw42f_active(void){return awf.state!=AWF_IDLE;}
static void aw42f_abandon(void){
    if(awf.state==AWF_KEYBOARD)SDL_StopTextInput();
    if(awf.thread){SDL_AtomicSet(&awf.stop,1);SDL_WaitThread(awf.thread,NULL);awf.thread=NULL;}
    awf.state=AWF_IDLE;awf.submit=awf.cancel=0;
}
static int aw42f_ready(void){
    if(cfg_skip==2||!pl_dur||!pl_got_frame||shows[pl_show].kind!=K_ANIME){toast("AniSkip: unavailable for this video");return 0;}
    if(skip_find(shows[pl_show].eps[pl_ep].path)){toast("%s",aw_native_tr("Manual marks retained"));return 0;}
    return 1;
}
static int aw42f_worker(void *unused){
    (void)unused;awf.ok=0;awf.rows=0;
    if(awf.state==AWF_AUTO){awf.ok=aw42b_offline_fetch(&awf.show,&awf.ep,awf.duration,awf.marks,&awf.mal,&awf.rows);goto done;}
    size_t size=0;unsigned char *ca=dm_read_ca(&size);if(!ca){awf.rows=-1;goto done;}
    DMNet net={ca,size,NULL,net_log,12L,aw42f_cancelled};
    if(awf.state==AWF_SEARCH){
        awf.n=dm_request(&net,"anilist",awf.query,0,"en","tv",awf.items,DM_MAX);
        if(awf.n<=0&&!aw42f_cancelled())awf.n=dm_request(&net,"kitsu",awf.query,0,"en","tv",awf.items,DM_MAX);
        net_log("ANISKIP manual search results=%d",awf.n);
    }else if(awf.state==AWF_LOOKUP){
        int mal=awf.mal;
        if(!mal&&awf.sel>=0&&awf.sel<awf.n){DMItem *m=awf.items+awf.sel;
            mal=!strcmp(m->src,"anilist")?aw42f_net_mal_from_al(&net,m->id):aw42f_net_mal_from_kitsu(&net,m->id);
        }
        awf.mal=mal;
        if(mal>0&&!aw42f_cancelled()){
            awf.ok=awg_lookup(&net,mal,awf.episode,awf.duration,1,awf.marks,&awf.rows);
            net_log("ANISKIP manual mal=%d episode=%d duration_ms=%llu rows=%d matched=%d",mal,awf.episode,(unsigned long long)awf.duration,awf.rows,awf.ok);
        }else net_log("ANISKIP manual missing MAL mapping");
    }
    free(ca);
 done: SDL_AtomicSet(&awf.done,1);return 0;
}
static int aw42f_begin(int state){
    if(!net_init()){toast("AniSkip: network initialization failed");awf.state=AWF_IDLE;return 0;}
    awf.show=shows[pl_show];awf.ep=awf.show.eps[pl_ep];awf.duration=pl_dur;
    awf.state=state;SDL_AtomicSet(&awf.done,0);SDL_AtomicSet(&awf.stop,0);
    awf.thread=SDL_CreateThread(aw42f_worker,"aniskip",NULL);
    if(!awf.thread){awf.state=AWF_IDLE;toast("AniSkip: could not start lookup");return 0;}return 1;
}
static void aw42f_start_auto(void){if(aw42f_ready()){awf.manual=0;awf.mal=0;awf.episode=shows[pl_show].eps[pl_ep].number;aw42f_begin(AWF_AUTO);}}
static void aw42f_start_manual(void){
    if(!aw42f_ready())return;
    awf.manual=1;awf.query[0]=0;awf.seen=awf.submit=awf.cancel=0;awf.keyboard_t=0;awf.n=0;awf.sel=0;awf.mal=0;
    awf.state=AWF_KEYBOARD;SDL_StartTextInput();
}
static int aw42f_event(SDL_Event *ev){
    if(!aw42f_active())return 0;
    if(awf.state==AWF_KEYBOARD){
        if(ev->type==SDL_TEXTINPUT){size_t n=strlen(awf.query),a=strlen(ev->text.text);if(n+a<sizeof awf.query)memcpy(awf.query+n,ev->text.text,a+1);return 1;}
        if(ev->type==SDL_KEYDOWN){SDL_Keycode k=ev->key.keysym.sym;
            if(k==SDLK_RETURN)awf.submit=1;else if(k==SDLK_ESCAPE)awf.cancel=1;
            else if(k==SDLK_BACKSPACE){size_t n=strlen(awf.query);if(n){do{n--;}while(n&&((unsigned char)awf.query[n]&0xc0)==0x80);awf.query[n]=0;}}
            return 1;
        }
        if(ev->type==SDL_QUIT)awf.cancel=1;
    }
    if(ev->type==SDL_FINGERDOWN||ev->type==SDL_FINGERMOTION||ev->type==SDL_FINGERUP){
        if(awf.state!=AWF_KEYBOARD&&ev->type==SDL_FINGERUP&&ev->tfinger.touchId==touch_front_id()){
            tap_pending=1;tap_x=ev->tfinger.x*SCREEN_W;tap_y=ev->tfinger.y*SCREEN_H;
        }
        return 1;
    }
    return ev->type==SDL_TEXTINPUT;
}
static void aw42f_apply(void){
    if(aw42f_ready()&&awf.duration==pl_dur&&!strcmp(awf.ep.path,shows[pl_show].eps[pl_ep].path)){
        sk_is=awf.marks[0];sk_ie=awf.marks[1];sk_os=awf.marks[2];sk_external=1;
        sk_used[0]=sk_used[1]=0;
        int cached=aw47_save_current(awf.marks);
        net_log("ANISKIP 4.7a saved suggestions=%d",cached);
        toast(cached?"AniSkip: saved":"AniSkip: applied, save failed");
        if(awf.manual&&awf.mal>0&&awf.episode==awf.ep.number&&awf.ep.season>0&&awf.ep.season<SEASON_SPECIAL){
            int saved=awg_write(awf.show.dir,awf.ep.season,awf.mal);
            net_log("ANISKIP remember season=%d mal=%d saved=%d",awf.ep.season,awf.mal,saved);
            if(!saved)toast("Marks applied; season ID could not be saved");
        }
    }
    awf.state=AWF_IDLE;
}
static int aw42f_update(float dt){
    if(!aw42f_active())return 0;
    if(awf.state==AWF_KEYBOARD){
        awf.keyboard_t+=dt;
        if(SDL_IsScreenKeyboardShown(win))awf.seen=1;else if(awf.seen)awf.submit=1;
        if(awf.cancel||(!awf.seen&&pressed(SCE_CTRL_CIRCLE))){aw42f_abandon();return 1;}
        if(!awf.submit&&!awf.seen&&awf.keyboard_t>3.5f){aw42f_abandon();toast("AniSkip: system keyboard unavailable");return 1;}
        if(awf.submit){SDL_StopTextInput();awf.state=AWF_IDLE;awf.submit=0;
            int type=aw42f_query(awf.query,shows[pl_show].eps[pl_ep].number,&awf.mal,&awf.episode);
            if(type<0){if(awf.query[0])toast("Enter a title or MAL:ID:EP");return 1;}
            aw42f_begin(type==1?AWF_LOOKUP:AWF_SEARCH);
        }return 1;
    }
    if(pressed(SCE_CTRL_CIRCLE)||(tap_pending&&tap_x>740&&tap_y>462)){tap_pending=0;aw42f_abandon();return 1;}
    if(awf.thread){
        if(!SDL_AtomicGet(&awf.done))return 1;
        SDL_WaitThread(awf.thread,NULL);awf.thread=NULL;
        if(awf.state==AWF_AUTO){if(awf.ok==2)awf.state=AWF_PREVIEW;else if(awf.ok==1)aw42f_apply();else{awf.state=AWF_IDLE;toast("AniSkip: no matching marks; try Search AniSkip");}return 1;}
        if(awf.state==AWF_SEARCH){if(awf.n>0){awf.state=AWF_RESULTS;awf.sel=0;}else{awf.state=AWF_IDLE;toast(awf.n<0||awf.rows<0?"AniSkip: search failed":"AniSkip: no titles found");}return 1;}
        if(awf.state==AWF_LOOKUP){if(awf.ok)awf.state=AWF_PREVIEW;else{awf.state=AWF_IDLE;toast(!awf.mal?"AniSkip: no MAL mapping":awf.rows>0?"AniSkip: marks do not match video length":"AniSkip: no usable marks; check log");}return 1;}
    }
    if(awf.state==AWF_RESULTS){
        int pick=pressed(SCE_CTRL_CROSS);
        if(pressed(SCE_CTRL_UP)&&awf.sel>0)awf.sel--;
        if(pressed(SCE_CTRL_DOWN)&&awf.sel+1<awf.n)awf.sel++;
        if(tap_pending&&tap_x>=40&&tap_x<920&&tap_y>=100&&tap_y<448){int i=(awf.sel/5)*5+(int)(tap_y-100)/70;if(i<awf.n){awf.sel=i;pick=1;}}
        tap_pending=0;
        if(pick){awf.mal=0;aw42f_begin(AWF_LOOKUP);}
    }else if(awf.state==AWF_PREVIEW){if(pressed(SCE_CTRL_CROSS)||(tap_pending&&tap_x>=40&&tap_x<400&&tap_y>462)){tap_pending=0;aw42f_apply();}}
    return 1;
}
static void aw42f_draw(void){
    if(!aw42f_active())return;
    fill(0,0,SCREEN_W,SCREEN_H,C_BG,255);
    text(F_H2,40,24,AL_L,fit_cached(F_H2,T("Search AniSkip"),880),C_TEXT,255);
    if(awf.state==AWF_KEYBOARD){
        text(F_BODY,40,105,AL_L,fit_cached(F_BODY,T("Enter anime title, or MAL:ID:EP for a specific episode."),880),C_SOFT,255);
        text(F_SMALL,40,140,AL_L,fit_cached(F_SMALL,T("Example: MAL:12345:2 (ID 12345, episode 2)"),880),C_DIM,255);
        text(F_BODYB,40,210,AL_L,fit_cached(F_BODYB,awf.query,880),C_TEXT,255);return;
    }
    if(awf.state==AWF_RESULTS){
        text(F_SMALL,40,70,AL_L,fit_cached(F_SMALL,T("Choose the correct season / version. X selects."),880),C_SOFT,255);
        for(int i=(awf.sel/5)*5;i<awf.n&&i<(awf.sel/5)*5+5;i++){
            DMItem *m=awf.items+i;int y=100+(i%5)*70;char info[128];
            rrect(40,y,880,62,12,i==awf.sel?52:36,i==awf.sel?50:36,i==awf.sel?84:46,255);
            if(i==awf.sel)rrect_line(40,y,880,62,12,2,C_ACCENT,255);
            text(F_BODYB,58,y+6,AL_L,fit_cached(F_BODYB,m->title,844),C_TEXT,255);
            snprintf(info,sizeof info,"%d  |  %s  |  %s ID %d",m->year,m->type,m->src,m->id);
            text(F_SMALL,58,y+34,AL_L,info,C_SOFT,255);
        }
        char page[64];snprintf(page,sizeof page,T("%d / %d   Up / Down"),awf.sel+1,awf.n);text(F_SMALL,40,478,AL_L,page,C_DIM,255);
    }else if(awf.state==AWF_PREVIEW){
        char b[256],t[96];snprintf(b,sizeof b,T("MAL ID %d  |  Episode %d"),awf.mal,awf.episode);text(F_BODY,40,100,AL_L,b,C_TEXT,255);
        const char *labels[]={"Intro start","Intro end","Outro start"};
        for(int i=0;i<3;i++){if(awf.marks[i]>=0)fmt_time(t,sizeof t,awf.marks[i]);else snprintf(t,sizeof t,"%s",T("Not available"));snprintf(b,sizeof b,"%s: %s",T(labels[i]),t);text(F_BODY,40,160+i*52,AL_L,b,C_TEXT,255);}
        if(awf.ok==2)text(F_BODYB,40,324,AL_L,fit_cached(F_BODYB,T("Length differs by over 5s. Verify times before accepting."),880),C_ACCENT,255);
        text(F_SMALL,40,365,AL_L,fit_cached(F_SMALL,T("Accepted suggestions are saved. Manual marks remain unchanged."),880),C_DIM,255);
        if(awf.manual&&awf.episode==awf.ep.number)text(F_SMALL,40,395,AL_L,fit_cached(F_SMALL,T("Use marks also remembers this season ID."),880),C_SOFT,255);
        rrect(40,462,360,48,12,C_PANEL2,255);textc(F_BODYB,220,486,AL_C,fit_cached(F_BODYB,T("X: Use marks"),320),C_TEXT,255);
    }else{
        const char *msg=awf.state==AWF_SEARCH?"Searching anime titles...":awf.state==AWF_LOOKUP?"Checking selected episode...":"Finding matching marks...";
        textc(F_SUB,SCREEN_W/2,SCREEN_H/2,AL_C,fit_cached(F_SUB,T(msg),880),C_TEXT,255);
        textc(F_SMALL,SCREEN_W/2,SCREEN_H/2+38,AL_C,fit_cached(F_SMALL,T("Playback remains paused."),880),C_SOFT,255);
    }
    rrect(740,462,180,48,12,C_PANEL2,255);textc(F_BODYB,830,486,AL_C,fit_cached(F_BODYB,T("O: Cancel"),160),C_TEXT,255);
}
