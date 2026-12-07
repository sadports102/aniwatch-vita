/* Initial captions load before decoder start; explicit changes load with playback paused. */
#include "caption_fetch.h"
#include "online_marks_db.h"
static void aw_hd_load_vtt(AwVtt *track,const char *path){
    FILE *f=fopen(path,"rb");if(!f)return;
    char *data=malloc(AW_VTT_MAX_FILE+1u);
    if(data){size_t n=fread(data,1,AW_VTT_MAX_FILE+1u,f);
        if(n<=AW_VTT_MAX_FILE&&!ferror(f)&&aw_vtt_parse(track,data,n)==0)
            logmsg("VTT loaded cues=%u",(unsigned)track->count);
        free(data);
    }
    fclose(f);
}
typedef struct { const AwVttCue *cues[4]; size_t count; char rows[4][512]; int widths[4],nr,size; } AwVttLayout;
/* Settings are online-only and do not modify the original local player. */
typedef struct {int size,bg,low,on;} AwCaptionPrefs;
static AwCaptionPrefs aw_caption_prefs={1,1,1,1};
static const char *aw_caption_pref_path="ux0:data/aniwatch/system/online_subtitle_settings.txt";
static void aw_caption_load_prefs(void){
    FILE *f=fopen(aw_caption_pref_path,"r");int a,b,c,d;
    if(f){if(fscanf(f,"%d %d %d %d",&a,&b,&c,&d)==4&&a>=0&&a<=2&&b>=0&&b<=1&&c>=0&&c<=1&&d>=0&&d<=1)aw_caption_prefs=(AwCaptionPrefs){a,b,c,d};fclose(f);}
}
static void aw_caption_save_prefs(void){
    FILE *f=fopen(aw_caption_pref_path,"w");if(f){fprintf(f,"%d %d %d %d\n",aw_caption_prefs.size,aw_caption_prefs.bg,aw_caption_prefs.low,aw_caption_prefs.on);fclose(f);}
}
/* Right-side panel. Track choice is staged until Apply; no network on row navigation. */
#define AW_SUB_MENU_ROWS 6
static int aw_caption_row_y(int i){return 92+i*62;}
static int aw_caption_track_count(void){return aw_cap_selected?aw_cap_selected->count:0;}
static void aw_caption_change_row(int row,int dir,int *candidate,int *sub_on){
    int n=aw_caption_track_count();
    if(row==0)*sub_on=!*sub_on;
    else if(row==1&&n){*candidate=*candidate<0?(dir<0?n-1:0):(*candidate+n+dir)%n;}
    else if(row==2)aw_caption_prefs.size=(aw_caption_prefs.size+3+dir)%3;
    else if(row==3)aw_caption_prefs.bg=!aw_caption_prefs.bg;
    else if(row==4)aw_caption_prefs.low=!aw_caption_prefs.low;
}
static void aw_caption_panel(SDL_Renderer *r,int row,int candidate,int loaded,int sub_on,int manual){
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r,12,12,20,245);SDL_Rect p={600,0,360,544};SDL_RenderFillRect(r,&p);
    aw_native_text(618,16,3,"Subtitles",245,245,250);
    aw_native_panel(858,14,86,40,"Close",0);
    const char *sizes[]={"Small","Medium","Large"};
    const char *label[]={"Subtitles","Track","Text size","Background","Position","Apply & close"};
    const char *track=candidate>=0&&candidate<aw_caption_track_count()?aw_cap_selected->items[candidate].lang:manual?"Local WebVTT": "No tracks found";
    const char *value[]={sub_on?"On":"Off",track,sizes[aw_caption_prefs.size],aw_caption_prefs.bg?"Dark box":"Text outline",aw_caption_prefs.low?"Lower":"Standard",""};
    char buf[128];
    for(int i=0;i<AW_SUB_MENU_ROWS;i++){
        int y=aw_caption_row_y(i);
        if(i==5){aw_native_panel(616,y,328,54,label[i],row==i);continue;}
        SDL_SetRenderDrawColor(r,row==i?61:33,row==i?53:33,row==i?100:45,255);SDL_Rect q={616,y,328,54};SDL_RenderFillRect(r,&q);
        aw_native_fit(628,y+4,304,0,label[i],1);
        if(i==1&&candidate>=0&&candidate<aw_caption_track_count())snprintf(buf,sizeof buf,"%s%s (%d/%d)",track,candidate==loaded?" *":"",candidate+1,aw_caption_track_count());
        else snprintf(buf,sizeof buf,"%s",value[i]);
        aw_native_fit(650,y+25,250,1,buf,0);
        aw_native_text(626,y+25,1,"<",185,175,255);aw_native_text(916,y+25,1,">",185,175,255);
    }
    aw_native_fit(618,470,320,0,"Up/Down: row   Left/Right: change",1);
    aw_native_fit(618,490,320,0,"X: select/apply   O: close",1);
    aw_native_fit(618,512,320,0,"* = loaded track",1);
}

static void aw_hd_draw_vtt(SDL_Renderer *r,const AwVtt *track,AwVttLayout *layout,uint64_t pos,int controls){
    int size=aw_caption_prefs.size;
    const AwVttCue *cues[4];size_t n=aw_vtt_active(track,pos,cues,4);if(n>4)n=4;
    if(!n){layout->count=0;layout->nr=0;return;}
    int changed=n!=layout->count||size!=layout->size;
    for(size_t i=0;i<n&&!changed;i++)if(layout->cues[i]!=cues[i])changed=1;
    char (*rows)[512]=layout->rows;int nr=layout->nr;
    if(changed){
    memset(layout->rows,0,sizeof layout->rows);nr=0;layout->size=size;
    memcpy(layout->cues,cues,n*sizeof *cues);layout->count=n;
    for(size_t i=0;i<n&&nr<4;i++){
        const unsigned char *p=(const unsigned char*)cues[i]->text;
        while(*p&&nr<4){
            while(*p==' '||*p=='\n'||*p=='\r')p++;
            if(!*p)break;
            size_t used=0,last_space=0;
            const unsigned char *begin=p;
            while(*p&&*p!='\n'&&*p!='\r'){
                size_t len=1;
                if((*p&0xe0)==0xc0)len=2;else if((*p&0xf0)==0xe0)len=3;else if((*p&0xf8)==0xf0)len=4;
                for(size_t j=1;j<len;j++)if(!p[j]){len=1;break;}
                if(used+len>=sizeof rows[0])break;
                memcpy(rows[nr]+used,p,len);rows[nr][used+len]=0;
                if(aw_native_caption_width(rows[nr],size)>860){rows[nr][used]=0;break;}
                if(*p==' ')last_space=used+1;
                p+=len;used+=len;
            }
            if(*p&&*p!='\n'&&*p!='\r'&&last_space){
                rows[nr][last_space-1]=0;p=begin+last_space;
            }
            if(p==begin){p++;continue;}
            nr++;
        }
    }
    layout->nr=nr;for(int i=0;i<nr;i++)layout->widths[i]=aw_native_caption_width(rows[i],size);
    }
    const int line[]={27,32,42};int lh=line[size];
    int top=(controls?360:aw_caption_prefs.low?514:490)-nr*lh;
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND);
    for(int i=0;i<nr;i++){
        int w=layout->widths[i],x=(960-w)/2,y=top+i*lh;
        if(aw_caption_prefs.bg){SDL_Rect bg={x-6,y-1,w+12,lh};SDL_SetRenderDrawColor(r,0,0,0,190);SDL_RenderFillRect(r,&bg);}
        else{aw_native_caption_text(x-1,y,size,rows[i],1);aw_native_caption_text(x+1,y,size,rows[i],1);aw_native_caption_text(x,y-1,size,rows[i],1);aw_native_caption_text(x,y+1,size,rows[i],1);}
        aw_native_caption_text(x,y,size,rows[i],0);
    }
}
static int play_file_hd(SDL_Renderer *ren){
    int success=0, frames=0, open_result=0, mark_was_paused=0;
    unsigned seek_ok=0,seek_fail=0,seek_confirmed=0;
    int overlay=1, pending_control=0, seek_pending_frame=0; /* 2=toggle, +/-1=seek, 3=recovery, 4=absolute */
    Uint32 overlay_tick=SDL_GetTicks(), tap_tick=0;
    int touch_down=0,touch_drag=0,touch_moved=0,tap_side=0;
    SDL_FingerID finger=0;
    float touch_x=0,touch_y=0;
    uint64_t preview_ms=0,absolute_ms=0,requested_ms=0;
    AwAnalogScrub analog={0};
    AwOnlineUI ui={0};aw_marks_clear(ui.marks);ui.skip_kind=-1;
    ui.can_mark=catalogue_play_ep>0;ui.previous=cat_step_available(catalogue_play_ep,-1);ui.next=cat_step_available(catalogue_play_ep,1);
    char mark_path[192]="";int marks_loaded=0,marks_external=0;unsigned marks_used=0;
    if(ui.can_mark)snprintf(mark_path,sizeof mark_path,"ux0:data/aniwatch/video_info/online_mark_anilight_%d_%d_%s.txt",cat_selected.id,catalogue_play_ep,cat_dub?"dub":"sub");
    Uint32 volume_tick=0,volume_repeat=0;int volume_dir=0;
    int mark_mode=aw_native_skip_mode();
    uint64_t duration=0,position=0,seek_ms=0;
    uint64_t history_pos=0;Uint32 history_tick=SDL_GetTicks();int history_dirty=0,history_outro=0;
    int resume_state=cat_resume_requested&&catalogue_play_ep==(int)cat_resume_record.episode&&cat_selected.id==(int)cat_resume_record.id&&cat_dub==(int)cat_resume_record.dub?1:0;
    cat_resume_requested=0;
    Uint32 seek_tick=0, notice_tick=0, seek_settled_at=0;
    int settle_frames=0;
    const char *notice="";

    AwVtt captions={0};
    AwVttLayout caption_layout={0};
    AwHdStatus hs={0};
    aw_caption_load_prefs();
    int hd_open=0,sub_on=aw_caption_prefs.on,cap_loaded=-1,manual_caption=0;
    int cap_menu=0,cap_row=0,cap_candidate=-1,cap_was_paused=0;
    int select_held=0,select_long=0;Uint32 select_tick=0;
    unsigned last_shown=0,last_report=0;
    Uint32 last_present=0;int was_ui_active=1;
    uint64_t present_ticks=0;unsigned presents=0;
    Uint32 last_video=SDL_GetTicks();
    atomic_store(&paused,0);
    aw_native_release_text();
    if(held_texture){SDL_DestroyTexture(held_texture);held_texture=NULL;held_w=held_h=0;}
    aw_native_loading("Connecting...","Preparing native player");SDL_RenderPresent(ren);
    /* Prefer manual sidecar; otherwise fetch the matching provider track. */
    if(catalogue_play_ep>0){
        char path[192];snprintf(path,sizeof path,"ux0:data/aniwatch/video_info/subtitles/%d_%d_%s.vtt",cat_selected.id,catalogue_play_ep,cat_dub?"dub":"sub");
        aw_hd_load_vtt(&captions,path);
        manual_caption=captions.count>0;
        if(!manual_caption){int idx=aw_cap_preferred(cat_dub);
            if(idx>=0&&aw_cap_fetch_index(ren,&captions,idx))cap_loaded=idx;
            else {aw_vtt_free(&captions);logmsg("CAPTION no suitable or readable default track; use subtitle menu");}
        }
    }
    aw_native_loading("Connecting...","Preparing native player");SDL_RenderPresent(ren);
    aw_hd_volume(atomic_load(&online_volume));
    open_result=aw_hd_open(catalogue_selected_url);
    if(open_result<0){logmsg("Native open failed rc=%d",open_result);if(open_result==AW_HD_INCOMPATIBLE&&resume_state==1)cat_resume_requested=1;goto done;}
    hd_open=1;
    SceCtrlData initial_pad={0};sceCtrlPeekBufferPositive(0,&initial_pad,1);previous_buttons=initial_pad.buttons;
    last_video=SDL_GetTicks();
    for(;;){
        Uint32 tick=SDL_GetTicks();
        unsigned touch_buttons=0;int absolute_requested=0,mark_row=-1,touch_skip=0,cap_touch_open=0,cap_touch_row=-1,cap_touch_dir=1,cap_touch_close=0,quit=0;
        SDL_Event e;while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT){quit=1;continue;}
            if(e.type!=SDL_FINGERDOWN&&e.type!=SDL_FINGERMOTION&&e.type!=SDL_FINGERUP)continue;
            if(e.tfinger.touchId!=aw_native_front_touch())continue;
            float x=e.tfinger.x*960.0f,y=e.tfinger.y*544.0f;
            int visible=overlay||atomic_load(&paused);
            if(e.type==SDL_FINGERDOWN&&!touch_down){
                touch_down=1;finger=e.tfinger.fingerId;touch_x=x;touch_y=y;touch_moved=0;
                touch_drag=!cap_menu&&!ui.mark_open&&visible&&frames&&duration&&x>=24&&x<=936&&y>=452&&y<=500;
            }else if(!touch_down||e.tfinger.fingerId!=finger)continue;
            if(touch_drag){
                float f=(x-40.0f)/880.0f;if(f<0)f=0;if(f>1)f=1;
                preview_ms=(uint64_t)(f*(double)duration);
                uint64_t cap=duration>1000?duration-1000:0;if(preview_ms>cap)preview_ms=cap;
                overlay=1;overlay_tick=tick;
            }else if(x-touch_x>14||touch_x-x>14||y-touch_y>14||touch_y-y>14)touch_moved=1;
            if(e.type==SDL_FINGERUP){
                if(touch_drag){requested_ms=preview_ms;absolute_requested=1;}
                else if(!touch_moved){
                    if(cap_menu){
                        if(touch_x>=858&&touch_y<62)cap_touch_close=1;
                        else if(touch_x>=616&&touch_x<=944&&touch_y>=92&&touch_y<92+AW_SUB_MENU_ROWS*62){cap_touch_row=(int)(touch_y-92)/62;cap_touch_dir=touch_x<650?-1:1;}
                        else if(touch_x<600)cap_touch_close=1;
                    }else if(!ui.mark_open&&visible&&frames&&touch_x>=790&&touch_x<=944&&touch_y>=130&&touch_y<=178)cap_touch_open=1;
                    else if(ui.mark_open){
                        if(touch_x>=262&&touch_x<698&&touch_y>=172&&touch_y<384){int row=(int)(touch_y-172)/53;if(row<4&&((int)(touch_y-172)%53)<47)mark_row=row;}
                        else touch_buttons|=SCE_CTRL_CIRCLE;
                    }else if(ui.skip_kind>=0&&touch_x>=722&&touch_x<=940&&touch_y>=378&&touch_y<=426)touch_skip=1;
                    else if(visible&&touch_x<70&&touch_y<70)touch_buttons|=SCE_CTRL_CIRCLE;
                    else if(visible&&touch_y>=246&&touch_y<=298&&touch_x>=224&&touch_x<=276)touch_buttons|=SCE_CTRL_LTRIGGER;
                    else if(visible&&touch_y>=246&&touch_y<=298&&touch_x>=684&&touch_x<=736)touch_buttons|=SCE_CTRL_RTRIGGER;
                    else if(visible&&touch_y>=230&&touch_y<=314&&touch_x>=438&&touch_x<=522)touch_buttons|=SCE_CTRL_CROSS;
                    else if(visible&&touch_y>=240&&touch_y<=304&&touch_x>=328&&touch_x<=392)touch_buttons|=SCE_CTRL_LEFT;
                    else if(visible&&touch_y>=240&&touch_y<=304&&touch_x>=568&&touch_x<=632)touch_buttons|=SCE_CTRL_RIGHT;
                    else{
                        int side=touch_x<320?-1:touch_x>640?1:0;
                        if(side&&side==tap_side&&tick-tap_tick<350u){touch_buttons|=side<0?SCE_CTRL_LEFT:SCE_CTRL_RIGHT;tap_side=0;}
                        else{overlay=!overlay;overlay_tick=tick;tap_side=side;tap_tick=tick;}
                    }
                }
                touch_down=touch_drag=0;
            }
        }
        SceCtrlData pad={0};int pad_valid=sceCtrlPeekBufferPositive(0,&pad,1)>0;
        unsigned pressed=touch_buttons;
        if(pad_valid){pressed|=pad.buttons&~previous_buttons;previous_buttons=pad.buttons;}
        if(quit){logmsg("Stopped by SDL quit");break;}
        /* Short SELECT release toggles captions; holding it opens the right panel. */
        int select_tap=0;
        if(pad_valid){
            if(pad.buttons&SCE_CTRL_SELECT){
                if(!select_held){select_held=1;select_long=0;select_tick=tick;}
                else if(!select_long&&tick-select_tick>=600u){select_long=1;if(!cap_menu)cap_touch_open=1;}
            }else if(select_held){if(!select_long)select_tap=1;select_held=0;select_long=0;}
        }
        pressed&=~SCE_CTRL_SELECT;
        if(select_tap&&!cap_menu)pressed|=SCE_CTRL_SELECT;
        int cap_guard=cap_menu;
        if(cap_touch_open&&!cap_menu&&!ui.mark_open&&frames&&!pending_control&&!seek_pending_frame&&!hs.buffering){
            cap_menu=1;cap_guard=1;cap_row=0;cap_candidate=cap_loaded>=0?cap_loaded:manual_caption?-1:aw_cap_preferred(cat_dub);
            cap_was_paused=atomic_load(&paused);if(!cap_was_paused){aw_hd_pause(1);atomic_store(&paused,1);}
            aw_analog_cancel(&analog);tap_side=0;pressed=0;absolute_requested=0;
        }
        if(cap_menu){
            int apply=0,close=0;
            if(pressed&SCE_CTRL_UP){if(cap_row>0)cap_row--;}
            if(pressed&SCE_CTRL_DOWN){if(cap_row<AW_SUB_MENU_ROWS-1)cap_row++;}
            if(cap_touch_row>=0){cap_row=cap_touch_row;if(cap_row==5)apply=1;else aw_caption_change_row(cap_row,cap_touch_dir,&cap_candidate,&sub_on);}
            else if(pressed&(SCE_CTRL_LEFT|SCE_CTRL_RIGHT)){if(cap_row<5)aw_caption_change_row(cap_row,(pressed&SCE_CTRL_LEFT)?-1:1,&cap_candidate,&sub_on);}
            else if(pressed&SCE_CTRL_CROSS){if(cap_row==5)apply=1;else aw_caption_change_row(cap_row,1,&cap_candidate,&sub_on);}
            if(cap_touch_close||(pressed&SCE_CTRL_CIRCLE)||select_tap)close=1;
            if(apply){
                if(cap_candidate>=0&&(cap_candidate!=cap_loaded||!captions.count)){
                    AwVtt next={0};
                    if(aw_cap_fetch_index(ren,&next,cap_candidate)){
                        aw_vtt_free(&captions);captions=next;memset(&caption_layout,0,sizeof caption_layout);cap_loaded=cap_candidate;manual_caption=0;aw_cap_remember(cat_dub,cap_loaded);notice="SUBTITLE TRACK LOADED";
                    }else{aw_vtt_free(&next);notice="SUBTITLE LOAD FAILED";}
                    notice_tick=SDL_GetTicks();
                }
                close=1;
            }
            if(close){
                aw_caption_prefs.on=sub_on;aw_caption_save_prefs();cap_menu=0;
                if(!cap_was_paused){aw_hd_pause(0);atomic_store(&paused,0);}
                tick=last_video=SDL_GetTicks();
            }
            pressed=0;absolute_requested=0;touch_skip=0;overlay=1;overlay_tick=tick;
        }
        if(!marks_loaded&&duration&&ui.can_mark){
            int manual=aw_marks_db_load(AW_MARK_DB,mark_path,duration,ui.marks);
            if(!manual&&mark_mode!=2&&aw42b_select(&cat_skip42b,duration,ui.marks)){
                marks_external=1;mark_mode=1; /* third-party timings only offer a button, never automatic */
                logmsg("ANISKIP duration matched; button-only suggestions");
            }
            marks_loaded=1;
        }
        if(ui.mark_open){
            if(pressed&(SCE_CTRL_CIRCLE|SCE_CTRL_SQUARE)){ui.mark_open=0;}
            else{
                if((pressed&SCE_CTRL_UP)&&ui.mark_selected>0)ui.mark_selected--;
                if((pressed&SCE_CTRL_DOWN)&&ui.mark_selected<3)ui.mark_selected++;
                if(mark_row>=0)ui.mark_selected=mark_row;
                if(mark_row>=0||(pressed&SCE_CTRL_CROSS)){
                    int64_t old[3];memcpy(old,ui.marks,sizeof old);
                    if(marks_external)aw_marks_clear(ui.marks);
                    if(aw_marks_set(ui.marks,ui.mark_selected,ui.mark_at,duration)&&aw_marks_db_save(AW_MARK_DB,mark_path,duration,ui.marks)){
                        marks_used|=ui.mark_selected==2?2:ui.mark_selected==3?3:1;
                        marks_external=0;mark_mode=aw_native_skip_mode();
                        notice="MARK SAVED";logmsg("MARK saved row=%d at=%llu",ui.mark_selected,(unsigned long long)ui.mark_at);
                    }else{memcpy(ui.marks,old,sizeof old);notice="MARK NOT SAVED";}
                    notice_tick=tick;ui.mark_open=0;
                }
            }
            if(!ui.mark_open&&!mark_was_paused){aw_hd_pause(0);atomic_store(&paused,0);last_video=tick;}
            pressed=0;absolute_requested=0;touch_skip=0;overlay=1;overlay_tick=tick;
        }else if(!cap_guard&&(pressed&SCE_CTRL_SQUARE)&&ui.can_mark&&frames&&duration&&!pending_control&&!seek_pending_frame){
            mark_was_paused=atomic_load(&paused);if(!mark_was_paused){aw_hd_pause(1);atomic_store(&paused,1);}
            ui.mark_open=1;ui.mark_selected=0;ui.mark_at=position;if(ui.mark_at>=duration)ui.mark_at=duration-1;
            pressed=0;absolute_requested=0;overlay=1;overlay_tick=tick;
        }
        if(!cap_guard&&!ui.mark_open&&mark_row<0){
            int vdir=pad_valid&&((pad.buttons&SCE_CTRL_UP)!=0)!=((pad.buttons&SCE_CTRL_DOWN)!=0)?((pad.buttons&SCE_CTRL_UP)?1:-1):0;
            if(vdir&&(vdir!=volume_dir||tick-volume_repeat>=220u)){
                int v=atomic_load(&online_volume)+vdir;if(v<0)v=0;if(v>10)v=10;atomic_store(&online_volume,v);
                volume_repeat=volume_tick=tick;ui.show_volume=1;overlay=1;overlay_tick=tick;
            }volume_dir=vdir;
        }else volume_dir=0;
        if(!cap_guard&&!ui.mark_open&&!(pressed&SCE_CTRL_CIRCLE)&&frames&&!pending_control&&!seek_pending_frame){
            int step=((pressed&SCE_CTRL_LTRIGGER)!=0)==((pressed&SCE_CTRL_RTRIGGER)!=0)?0:((pressed&SCE_CTRL_LTRIGGER)?-1:1);
            if(step&&cat_step_available(catalogue_play_ep,step)){catalogue_switch=step;logmsg("EPISODE switch direction=%d",step);break;}
        }
        /* A touch or discrete control owns the input until the stick is centred.
           Preview only while the normal seek path is eligible. */
        int settling=seek_confirmed&&(tick-seek_settled_at<2000u ||
                          (frames<settle_frames&&tick-seek_settled_at<5000u));
        int analog_ready=!cap_guard&&frames&&duration&&!atomic_load(&paused)&&
                         !pending_control&&!seek_pending_frame&&!settling&&
                         !touch_down&&!absolute_requested&&!pressed&&!ui.mark_open;
        if(!analog_ready)aw_analog_cancel(&analog);
        else if(pad_valid){
            int was_active=analog.active;
            if(aw_analog_update(&analog,pad.lx,tick,position,duration,1)){
                requested_ms=analog.target;absolute_requested=1;
                logmsg("ANALOG commit target=%llu",(unsigned long long)requested_ms);
            }else if(analog.active&&!was_active){
                logmsg("ANALOG preview start=%llu",(unsigned long long)analog.target);
            }
            if(analog.active||absolute_requested){overlay=1;overlay_tick=tick;}
        }
        if(pressed&SCE_CTRL_CIRCLE){logmsg("Stopped by user");break;}
        ui.skip_kind=-1;
        if(!cap_guard&&resume_state==1&&frames>=48&&duration&&!pressed&&!touch_down&&!analog.active&&!absolute_requested&&!ui.mark_open&&!pending_control&&!seek_pending_frame&&!settling&&!atomic_load(&paused)){
            uint64_t target=aw_history_resume(&cat_resume_record,duration);
            if(target){requested_ms=target;absolute_requested=1;resume_state=2;logmsg("HISTORY resume target=%llu",(unsigned long long)target);}
            else{resume_state=3;notice="SAVED TIME UNAVAILABLE";notice_tick=tick;logmsg("HISTORY resume duration or position mismatch");}
        }
        if(!cap_guard&&resume_state!=1&&resume_state!=2&&marks_loaded&&mark_mode!=2&&!ui.mark_open&&frames&&duration&&!pending_control&&!seek_pending_frame&&!settling&&!atomic_load(&paused)&&!touch_down&&!analog.active&&!absolute_requested){
            int section=aw_marks_section(ui.marks,position,duration,marks_used);
            if(section>=0&&mark_mode==1)ui.skip_kind=section;
            int do_skip=section>=0&&((mark_mode==0&&!pressed)||(mark_mode==1&&(touch_skip||(pressed&SCE_CTRL_CROSS))));
            if(do_skip){marks_used|=1u<<section;pressed=0;
                if(section==1){success=1;history_outro=1;logmsg("MARK outro skipped");break;}
                requested_ms=(uint64_t)ui.marks[1];absolute_requested=1;logmsg("MARK intro skip target=%llu",(unsigned long long)requested_ms);
            }
        }
        if(pressed&SCE_CTRL_SELECT){if(captions.count){sub_on=!sub_on;aw_caption_prefs.on=sub_on;aw_caption_save_prefs();notice=sub_on?"SUBTITLES ON":"SUBTITLES OFF";}else notice="NO TRACK LOADED - HOLD SELECT";notice_tick=tick;}
        if(pressed&SCE_CTRL_TRIANGLE){overlay=!overlay;overlay_tick=tick;}
        if(absolute_requested||(pressed&(SCE_CTRL_CROSS|SCE_CTRL_LEFT|SCE_CTRL_RIGHT))){
            overlay=1;overlay_tick=tick;
            logmsg("Control press=%08x paused=%d pending=%d frames=%d duration=%llu",pressed,atomic_load(&paused),pending_control,frames,(unsigned long long)duration);
            if(pending_control||seek_pending_frame){notice="CONTROL BUSY";notice_tick=tick;}
            else if(!frames){notice="CONTROL NOT READY";notice_tick=tick;}
            else if(pressed&SCE_CTRL_CROSS){pending_control=2;}
            else {
                overlay=1;
                if(atomic_load(&paused)||!duration){notice=atomic_load(&paused)?"RESUME BEFORE SEEKING":"SEEK NOT READY";notice_tick=tick;}
                else if(seek_confirmed && (tick-seek_settled_at<2000u || (frames<settle_frames && tick-seek_settled_at<5000u))){notice="SEEK SETTLING";notice_tick=tick;logmsg("Seek deferred: waiting for decoder settling frames=%d required=%d",frames,settle_frames);}
                else if(absolute_requested){absolute_ms=requested_ms;pending_control=4;}
                else if(!((pressed&SCE_CTRL_LEFT)&&(pressed&SCE_CTRL_RIGHT)))pending_control=(pressed&SCE_CTRL_LEFT)?-1:1;
            }
            if(pending_control){
                notice="CONTROL QUEUED";notice_tick=tick;
                logmsg("Control queued=%d",pending_control);
            }
        }

        if(pending_control){
            int cmd=pending_control;pending_control=0;
            if(cmd==2){
                int on=!atomic_load(&paused);aw_hd_pause(on);atomic_store(&paused,on);
                notice=on?"PAUSED":"RESUMED";
            }else{
                seek_ms=cmd==4?absolute_ms:seek_target(position,duration,cmd);
                if(seek_ms!=position){
                    if(aw_hd_seek(seek_ms)<0){seek_fail++;break;}
                    seek_ok++;seek_pending_frame=1;seek_tick=SDL_GetTicks();last_shown=0;
                    notice="SEEK REQUEST ACCEPTED";
                }else if(resume_state==2)resume_state=3;
            }
            notice_tick=last_video=SDL_GetTicks();
        }
        aw_hd_volume(atomic_load(&online_volume));
        if(aw_hd_poll(ren,&hs)<0||hs.error){logmsg("Native decoder or SDL adapter failed");break;}
        tick=SDL_GetTicks();
        if(hs.duration)duration=hs.duration;
        int uploaded=hs.shown!=last_shown&&hs.shown;
        if(uploaded){
            last_shown=hs.shown;last_video=tick;
            if(seek_pending_frame){
                /* Native start is keyframe aligned, so confirm from the new session's
                   first visible frame rather than old AvPlayer timestamps. */
                seek_pending_frame=0;seek_confirmed++;seek_settled_at=tick;settle_frames=frames+24;
                if(resume_state==2)resume_state=3;
                notice="SEEK FRAME RECEIVED";notice_tick=tick;
                logmsg("Native seek target=%llu actual=%llu",(unsigned long long)seek_ms,(unsigned long long)hs.position);
            }
        }
        if(hs.shown&&!seek_pending_frame)position=hs.position;
        /* Count decoder frames independently of display refresh; never skip
           input handling, seek confirmation, marks or history on idle polls. */
        if(uploaded){
            if(!frames)overlay_tick=tick;
            frames++;
            if(catalogue_play_ep>0&&resume_state!=1&&resume_state!=2&&duration&&position<=duration){
                history_pos=position;history_dirty=1;
            }
        }
        int is_paused=atomic_load(&paused);
        int busy=resume_state==2||seek_pending_frame||hs.buffering||(!is_paused&&tick-last_video>1500u);
        if(frames&&overlay&&!is_paused&&!touch_down&&!analog.active&&!busy&&!ui.mark_open&&tick-overlay_tick>=3000u)overlay=0;
        int visible=overlay||is_paused||touch_drag||analog.active||ui.mark_open;
        ui.volume=atomic_load(&online_volume);
        if(ui.show_volume&&tick-volume_tick>=1200u)ui.show_volume=0;
        const char *status=tick-notice_tick<2500u?notice:"";
        int ui_active=!frames||seek_pending_frame||visible||busy||ui.skip_kind>=0||ui.show_volume||*status;
        /* Present every new picture. Between pictures redraw active UI at
           25Hz, and redraw once when it disappears. Hidden idle frames do
           not consume another clear/draw/swap. */
        if(uploaded||(!last_present)||((ui_active||was_ui_active)&&tick-last_present>=40u)){
            SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
            int drawn=aw_hd_draw(ren);
            if(drawn<0){logmsg("Native SDL draw failed");break;}
            if(!frames||seek_pending_frame)aw_native_loading(seek_pending_frame?"Seeking...":"Opening MP4...","Circle: Back");
            if(frames){
                if(!cap_menu&&sub_on&&drawn>0&&!seek_pending_frame&&!ui.mark_open)aw_hd_draw_vtt(ren,&captions,&caption_layout,position,visible);
                if(cap_menu)aw_caption_panel(ren,cap_row,cap_candidate,cap_loaded,sub_on,manual_caption);
                else{
                aw_native_controls(catalogue_play_title,catalogue_play_subtitle,resume_state==2?cat_resume_record.position:touch_drag?preview_ms:analog.active?analog.target:position,duration,is_paused,visible,busy,status,&ui);
                    if(visible&&!ui.mark_open)aw_native_panel(790,130,154,48,"Subtitles",0);
                }
            }
            uint64_t pt=SDL_GetPerformanceCounter();SDL_RenderPresent(ren);
            present_ticks+=SDL_GetPerformanceCounter()-pt;presents++;
            last_present=SDL_GetTicks();was_ui_active=ui_active;
        }
        if(history_dirty&&history_pos>=10000&&!seek_pending_frame&&tick-history_tick>=30000u){
            cat_history_record(history_pos,duration,0);history_tick=tick;history_dirty=0;
        }
        if(tick-last_report>=5000u){
            logmsg("NATIVE pos=%llu frames=%d cache=%u width=%u buffer=%u dropped=%u skipped=%u",
                (unsigned long long)position,frames,hs.cache_kib,hs.width,hs.buffering,hs.dropped,hs.skipped);
            if(presents){uint64_t freq=SDL_GetPerformanceFrequency();
                logmsg("RENDER UI presents=%u avg_present_us=%llu",presents,freq?(unsigned long long)((double)present_ticks*1000000.0/freq/presents):0ull);
                presents=0;present_ticks=0;}
            last_report=tick;
        }
        if(hs.ended){
            success=frames>0&&!seek_pending_frame&&!seek_fail;
            if(catalogue_play_ep>0&&aw_auto_next_end(success,resume_state==1||resume_state==2,history_pos,duration)&&cat_step_available(catalogue_play_ep,1))catalogue_switch=1;
            break;
        }
        if(seek_pending_frame&&tick-seek_tick>SEEK_TIMEOUT_MS){seek_fail++;logmsg("Native seek timeout");break;}
        if(!is_paused&&tick-last_video>(frames?STALL_TIMEOUT_MS:STARTUP_TIMEOUT_MS)){logmsg("Native frame stall");break;}
        SDL_Delay(uploaded?1:5);
    }
done:
    if(catalogue_play_ep>0&&resume_state!=1&&resume_state!=2&&duration){
        int finished=success&&(history_outro||(history_pos<=duration&&duration-history_pos<=5000));
        if(finished||history_dirty)cat_history_record(history_pos,duration,finished);
    }
    if(hd_open)aw_hd_close();
    aw_vtt_free(&captions);aw_native_release_text();
    logmsg("Native end success=%d frames=%d seeks=%u confirmed=%u failed=%u",success,frames,seek_ok,seek_confirmed,seek_fail);
    return open_result==AW_HD_INCOMPATIBLE?AW_HD_INCOMPATIBLE:success;
}
