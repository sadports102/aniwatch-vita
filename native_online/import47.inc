/* A bounded, user-confirmed inbox importer; no background file moves. */
#include "import47.h"
#define AW47_INBOX DATA_ROOT "/import"
#define AW47_MAX 64
static struct {int open,n,sel,preview,kb,seen,submit,cancel;float age;char files[AW47_MAX][256],query[256],dest[512],folder[512],season_dir[512],error[160];AwImport47 info;} imp47;
static int aw47_missing(int rc){return (unsigned)rc==0x80010002u;}
static int aw47_dir(const char *p){SceIoStat st;int rc=sceIoGetstat(p,&st);if(rc>=0)return SCE_S_ISDIR(st.st_mode);if(!aw47_missing(rc))return 0;return sceIoMkdir(p,0777)>=0;}
/* Discover AniDL's one-level slug folders; nested files require final metadata. */
static void aw49_scan_dir(const char *dir,const char *prefix,int nested){
    SceUID d=sceIoDopen(dir);if(d<0)return;SceIoDirent de;
    while(imp47.n<AW47_MAX){memset(&de,0,sizeof de);if(sceIoDread(d,&de)<=0)break;
        if(de.d_name[0]=='.'||strchr(de.d_name,'/')||strchr(de.d_name,'\\'))continue;
        char rel[256],full[512],query[256];int k=snprintf(rel,sizeof rel,"%s%s",prefix,de.d_name);if(k<0||k>=(int)sizeof rel)continue;
        k=snprintf(full,sizeof full,"%s/%s",AW47_INBOX,rel);if(k<0||k>=(int)sizeof full)continue;
        if(SCE_S_ISDIR(de.d_stat.st_mode)){if(!nested){char sub[258];snprintf(sub,sizeof sub,"%s/",rel);aw49_scan_dir(full,sub,1);}continue;}
        if(!aw45_local_video(de.d_name)||(nested&&!aw49_metadata(full,query,sizeof query)))continue;
        snprintf(imp47.files[imp47.n++],sizeof imp47.files[0],"%s",rel);
    }sceIoDclose(d);
}
static void aw47_scan(void){
    imp47.n=imp47.sel=imp47.preview=0;imp47.error[0]=0;
    SceUID d=sceIoDopen(AW47_INBOX);if(d<0){snprintf(imp47.error,sizeof imp47.error,"Cannot open import folder");return;}sceIoDclose(d);
    aw49_scan_dir(AW47_INBOX,"",0);
}
static void aw47_open(void){if(in_details)close_details();drawer_open=0;drawer_t=0;nhits_prev=0;imp47.open=1;imp47.kb=0;aw47_scan();}
static void aw47_close(void){if(imp47.kb)SDL_StopTextInput();imp47.open=imp47.kb=0;tap_pending=0;nhits_prev=0;}
static int aw47_plan(const char *q){
    imp47.preview=0;imp47.error[0]=0;
    char aw49_query[256],aw49_source[512];
    if(imp47.sel>=0&&imp47.sel<imp47.n&&!strcmp(q,imp47.files[imp47.sel])){
        int k=snprintf(aw49_source,sizeof aw49_source,"%s/%s",AW47_INBOX,q);
        if(k>0&&k<(int)sizeof aw49_source&&aw49_metadata(aw49_source,aw49_query,sizeof aw49_query))q=aw49_query;
    }
    if(!aw47_parse(q,&imp47.info)){snprintf(imp47.error,sizeof imp47.error,"Use Title S01E02 or Movie: Title. Square edits.");return 0;}
    AwImport47 *a=&imp47.info;const char *root=a->movie?MOVIE_ROOT:ANIME_ROOT;
    int found=-1;for(int i=0;i<nshows;i++){
        Show *sh=&shows[i];if(sh->kind!=(a->movie?K_MOVIE:K_ANIME))continue;
        const char *base=strrchr(sh->dir,'/');base=base?base+1:sh->dir;
        if(strcasecmp(sh->name,a->title)&&((a->movie&&!strcmp(sh->dir,MOVIE_ROOT))||strcasecmp(base,a->title)))continue;
        if(found>=0){snprintf(imp47.error,sizeof imp47.error,"Ambiguous library title; edit the folder name");return 0;}found=i;
    }
    if(found>=0&&a->movie){snprintf(imp47.error,sizeof imp47.error,"Movie already exists in library; source retained");return 0;}
    int k=found>=0?snprintf(imp47.folder,sizeof imp47.folder,"%s",shows[found].dir):snprintf(imp47.folder,sizeof imp47.folder,"%s/%s",root,a->title);
    if(k<0||k>=(int)sizeof imp47.folder)return 0;
    const char *ext=strrchr(imp47.files[imp47.sel],'.');if(!ext)return 0;
    k=a->movie?snprintf(imp47.season_dir,sizeof imp47.season_dir,"%s",imp47.folder):snprintf(imp47.season_dir,sizeof imp47.season_dir,"%s/Season %02d",imp47.folder,a->season);
    if(k<0||k>=(int)sizeof imp47.season_dir)return 0;
    k=a->movie?snprintf(imp47.dest,sizeof imp47.dest,"%s/%s%s",imp47.season_dir,a->title,ext):snprintf(imp47.dest,sizeof imp47.dest,"%s/S%02dE%04d%s",imp47.season_dir,a->season,a->episode,ext);
    if(k<0||k>=(int)sizeof imp47.dest)return 0;
    imp47.preview=1;return 1;
}
/* -1 means directory could not be verified, 1 means conflicting episode. */
static int aw47_duplicate(const char *dir,int season,int nested,const AwImport47 *a){
    SceUID fd=sceIoDopen(dir);if(fd<0)return -1;
    int result=0,rc;SceIoDirent de;
    for(;;){memset(&de,0,sizeof de);rc=sceIoDread(fd,&de);if(rc<=0){if(rc<0)result=-1;break;}if(de.d_name[0]=='.')continue;
        if(SCE_S_ISDIR(de.d_stat.st_mode)){int sn=nested?season_of_dir(de.d_name):0;if(sn){char p[512];int k=snprintf(p,sizeof p,"%s/%s",dir,de.d_name);if(k<0||k>=(int)sizeof p){result=-1;break;}result=aw47_duplicate(p,sn,0,a);if(result)break;}}
        else if(aw45_local_video(de.d_name)){char stem[256];if(strlen(de.d_name)>=sizeof stem){result=-1;break;}snprintf(stem,sizeof stem,"%s",de.d_name);stem[strlen(stem)-4]=0;int sn,num;parse_ep(stem,&sn,&num);if(a->movie||((season?season:(sn?sn:1))==a->season&&num==a->episode)){result=1;break;}}
    }sceIoDclose(fd);return result;
}
static void aw47_move(void){
    if(!imp47.preview||imp47.sel<0||imp47.sel>=imp47.n)return;
    char source[512],side[640];SceIoStat st;
    snprintf(source,sizeof source,"%s/%s",AW47_INBOX,imp47.files[imp47.sel]);
    if(sceIoGetstat(source,&st)<0||SCE_S_ISDIR(st.st_mode)||st.st_size<=0){snprintf(imp47.error,sizeof imp47.error,"Source missing or empty; nothing moved");return;}
    if(prog_find(source)||skip_find(source)||(aw47_mark_path(side,sizeof side,source)&&!aw47_missing(sceIoGetstat(side,&st)))){snprintf(imp47.error,sizeof imp47.error,"Source has saved history or marks; nothing moved");return;}
    /* Rescan the actual destination before the rename. Reject logical duplicates
       across MP4/MKV and direct/nested season locations, not only equal filenames. */
    int rc=sceIoGetstat(imp47.folder,&st);
    if(rc>=0){
        if(!SCE_S_ISDIR(st.st_mode)){snprintf(imp47.error,sizeof imp47.error,"Destination folder conflicts with a file");return;}
        int duplicate=aw47_duplicate(imp47.folder,imp47.info.movie?1:0,!imp47.info.movie,&imp47.info);
        if(duplicate){snprintf(imp47.error,sizeof imp47.error,duplicate>0?"Episode already exists; source retained":"Cannot verify existing episodes; source retained");return;}
    }else if(!aw47_missing(rc)){snprintf(imp47.error,sizeof imp47.error,"Cannot verify destination; source retained");return;}
    if(!aw47_dir(imp47.folder)||!aw47_dir(imp47.season_dir)||!aw47_missing(sceIoGetstat(imp47.dest,&st))){snprintf(imp47.error,sizeof imp47.error,"Destination unavailable or exists; source retained");return;}
    /* Same ux0 volume; no copy/delete fallback. Do not run other file writers concurrently. */
    int moved=aw49_import_move(source,imp47.dest);
    if(moved!=1){snprintf(imp47.error,sizeof imp47.error,moved<0?"Import interrupted; check both folders":"Import conflict or rename failed; source retained");return;}
    net_log("IMPORT 4.7a moved one video");do_rescan();aw47_scan();toast("Video imported");
}
static void aw47_keyboard(void){if(!imp47.n)return;imp47.query[0]=0;imp47.kb=1;imp47.seen=imp47.submit=imp47.cancel=0;imp47.age=0;SDL_StartTextInput();}
static int aw47_event(SDL_Event *ev){
    if(!imp47.open||!imp47.kb)return 0;
    if(ev->type==SDL_TEXTINPUT){size_t n=strlen(imp47.query),a=strlen(ev->text.text);if(n+a<sizeof imp47.query)memcpy(imp47.query+n,ev->text.text,a+1);return 1;}
    if(ev->type==SDL_KEYDOWN){SDL_Keycode k=ev->key.keysym.sym;if(k==SDLK_RETURN)imp47.submit=1;else if(k==SDLK_ESCAPE)imp47.cancel=1;else if(k==SDLK_BACKSPACE){size_t n=strlen(imp47.query);if(n){do{n--;}while(n&&((unsigned char)imp47.query[n]&0xc0)==0x80);imp47.query[n]=0;}}return 1;}
    return ev->type==SDL_FINGERDOWN||ev->type==SDL_FINGERUP||ev->type==SDL_FINGERMOTION;
}
static void aw47_update(float dt){
    if(imp47.kb){imp47.age+=dt;if(SDL_IsScreenKeyboardShown(win))imp47.seen=1;else if(imp47.seen)imp47.submit=1;
        if(imp47.cancel||(!imp47.seen&&pressed(SCE_CTRL_CIRCLE))||(!imp47.seen&&!imp47.submit&&imp47.age>3.5f)){SDL_StopTextInput();imp47.kb=0;return;}
        if(imp47.submit){SDL_StopTextInput();imp47.kb=0;aw47_plan(imp47.query);}return;}
    if(pressed(SCE_CTRL_CIRCLE)){if(imp47.preview){imp47.preview=0;imp47.error[0]=0;}else aw47_close();return;}
    if(!imp47.n){if(pressed(SCE_CTRL_TRIANGLE))aw47_scan();return;}
    if(pressed(SCE_CTRL_SQUARE)){aw47_keyboard();return;}
    if(imp47.preview){if(pressed(SCE_CTRL_CROSS))aw47_move();return;}
    if(n_up(dt)&&imp47.sel>0)imp47.sel--;
    if(n_down(dt)&&imp47.sel+1<imp47.n)imp47.sel++;
    if(pressed(SCE_CTRL_TRIANGLE)){aw47_scan();return;}
    if(pressed(SCE_CTRL_CROSS))aw47_plan(imp47.files[imp47.sel]);
}
static void aw47_draw(void){
    fill(0,0,SCREEN_W,SCREEN_H,C_BG,255);text(F_H2,40,20,AL_L,T("Import videos"),C_TEXT,255);
    text(F_SMALL,40,64,AL_L,AW47_INBOX,C_DIM,255);
    if(imp47.kb){text(F_BODY,40,130,AL_L,fit_cached(F_BODY,T("Enter Title S01E02 or Movie: Title"),880),C_TEXT,255);text(F_BODY,40,185,AL_L,fit_cached(F_BODY,imp47.query,880),C_ACCLT,255);return;}
    if(imp47.preview){text(F_BODYB,40,112,AL_L,fit_cached(F_BODYB,T("From:"),880),C_SOFT,255);text(F_BODY,40,148,AL_L,fit_cached(F_BODY,imp47.files[imp47.sel],880),C_TEXT,255);text(F_BODYB,40,215,AL_L,fit_cached(F_BODYB,T("To:"),880),C_SOFT,255);text(F_BODY,40,251,AL_L,fit_cached(F_BODY,imp47.dest,880),C_TEXT,255);text(F_SMALL,40,330,AL_L,fit_cached(F_SMALL,T("X confirms move. Existing files are not replaced."),880),C_DIM,255);}
    else if(!imp47.n)text(F_BODY,40,170,AL_L,fit_cached(F_BODY,T("No MP4 or MKV files in the import folder."),880),C_TEXT,255);
    else for(int i=(imp47.sel/5)*5;i<imp47.n&&i<(imp47.sel/5)*5+5;i++){
        int y=104+(i%5)*60;int sel=i==imp47.sel;rrect(40,y,880,50,10,sel?52:36,sel?50:36,sel?84:46,255);textc(F_BODY,58,y+25,AL_L,fit_cached(F_BODY,imp47.files[i],844),C_TEXT,255);}
    if(imp47.error[0])text(F_SMALL,40,420,AL_L,fit_cached(F_SMALL,T(imp47.error),880),C_ACCLT,255);
    text(F_SMALL,40,482,AL_L,fit_cached(F_SMALL,T(imp47.preview?"X: Import   Square: Edit   O: Back":"X: Preview   Square: Edit title / episode   Triangle: Refresh   O: Back"),880),C_SOFT,255);
}
