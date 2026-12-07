/* 0 settings; 1 title keyboard; 2 file keyboard; 3 anime matches;
 * 4 episode/audio confirmation; 5 tracks; 6 preview. */
/* A deliberate modal operation may stall the main loop for several seconds.
 * Rebase its frame/sleep clocks after returning, not during ordinary playback. */
static int aw49_clock_rebase,aw49_release_gate;
static void aw49_modal_operation(void){aw49_clock_rebase=1;aw49_release_gate=1;}
static void aw49_status(const char *s){snprintf(aw49_message,sizeof aw49_message,"%s",s);}
static void aw49_save_prefs(void){if(!aw49_pref_save(aw49_on,aw49_size,aw49_bg,aw49_low,aw49_offset,aw49_preferred))aw49_status("Subtitle settings could not be saved");}
static void aw49_keyboard(int mode){aw49_mode=mode;aw49_input[0]=0;aw49_key_seen=aw49_key_submit=aw49_key_cancel=0;aw49_key_time=0;aw49_modal_operation();SDL_StartTextInput();}
static int aw49_event(SDL_Event *e){
 if(!aw49_menu)return 0;if(aw49_mode==1||aw49_mode==2){
  if(e->type==SDL_TEXTINPUT){size_t n=strlen(aw49_input),a=strlen(e->text.text);if(n+a<sizeof aw49_input)memcpy(aw49_input+n,e->text.text,a+1);return 1;}
  if(e->type==SDL_KEYDOWN){SDL_Keycode k=e->key.keysym.sym;if(k==SDLK_RETURN)aw49_key_submit=1;else if(k==SDLK_ESCAPE)aw49_key_cancel=1;else if(k==SDLK_BACKSPACE){size_t n=strlen(aw49_input);if(n){do{n--;}while(n&&((unsigned char)aw49_input[n]&0xc0)==0x80);aw49_input[n]=0;}}return 1;}
 }
 return e->type==SDL_TEXTINPUT||e->type==SDL_FINGERDOWN||e->type==SDL_FINGERMOTION||e->type==SDL_FINGERUP;
}
static int aw49_preview_data(char *data,size_t n,const char *label,const char *code){
 aw49_clear_pending();aw49_pending=data;aw49_pending_len=n;
 if(!data||!aw49_parse_local(&aw49_pending,&aw49_pending_len,&aw49_preview)){aw49_clear_pending();aw49_status("Invalid or unsupported subtitle file");return 0;}
 snprintf(aw49_label,sizeof aw49_label,"%s",label);snprintf(aw49_code,sizeof aw49_code,"%s",code);aw49_mode=6;aw49_pick=0;return 1;
}
static void aw49_close_menu(void){aw49_clear_pending();aw49_remote_clear();aw49_menu=aw49_mode=0;if(!aw49_was_paused){pl_backend_pause(0);pl_paused=0;}pl_show_ui();}
static int aw49_update_menu(float dt){
 if(!aw49_menu){if(!pressed(SCE_CTRL_START)||!pl_got_frame||!aw49_video[0]||pl_pend||mk_open||an_on)return 0;aw49_menu=1;aw49_mode=aw49_row=0;aw49_release_gate=1;aw49_message[0]=0;aw49_was_paused=pl_paused;if(!pl_paused){pl_backend_pause(1);pl_paused=1;}tap_pending=0;return 1;}
 tap_pending=0;
 if(aw49_mode==1||aw49_mode==2){
  aw49_clock_rebase=1; /* SDL system keyboard can block event polling. */
  aw49_key_time+=dt;if(SDL_IsScreenKeyboardShown(win))aw49_key_seen=1;else if(aw49_key_seen)aw49_key_submit=1;
  if(aw49_key_cancel||(!aw49_key_seen&&pressed(SCE_CTRL_CIRCLE))||(!aw49_key_seen&&!aw49_key_submit&&aw49_key_time>3.5f)){aw49_modal_operation();SDL_StopTextInput();aw49_mode=0;aw49_status("Keyboard cancelled or unavailable");return 1;}
  if(!aw49_key_submit)return 1;int mode=aw49_mode;aw49_modal_operation();SDL_StopTextInput();aw49_mode=0;
  if(mode==1){const char *q=aw49_input[0]?aw49_input:aw49_default;if(!net_init()){aw49_status("Network initialization failed");return 1;}aw49_count=aw49_remote_search(ren,q,aw49_results,AW49_RESULTS);if(aw49_count>0){aw49_mode=3;aw49_pick=0;}else aw49_status(aw49_count<0?"Subtitle search failed":"No matching titles");}
  else {char *b=NULL;size_t n=0;const char *p=aw49_input;size_t len=strlen(p);if(len<5||(strcasecmp(p+len-4,".vtt")&&strcasecmp(p+len-4,".srt"))||strncmp(p,"ux0:",4)||!aw49_read_local(p,&b,&n)){aw49_status("Cannot open local VTT or SRT file");return 1;}aw49_preview_data(b,n,"Local subtitle","");}
  return 1;
 }
 /* Do not treat a held keyboard confirm/cancel or download button as a new menu action. */
 if(aw49_release_gate){if(btn&(SCE_CTRL_CROSS|SCE_CTRL_CIRCLE|SCE_CTRL_START|SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT))return 1;aw49_release_gate=0;return 1;}
 if(pressed(SCE_CTRL_CIRCLE)||pressed(SCE_CTRL_START)){if(aw49_mode){aw49_clear_pending();aw49_remote_clear();aw49_mode=0;aw49_message[0]=0;}else aw49_close_menu();return 1;}
 int up=pressed(SCE_CTRL_UP),down=pressed(SCE_CTRL_DOWN),cross=pressed(SCE_CTRL_CROSS),dir=pressed(SCE_CTRL_LEFT)?-1:pressed(SCE_CTRL_RIGHT)?1:0;
 if(aw49_mode==3||aw49_mode==5){if(up&&aw49_pick>0)aw49_pick--;if(down&&aw49_pick+1<aw49_count)aw49_pick++;if(cross){if(aw49_mode==3){aw49_result=aw49_pick;aw49_mode=4;aw49_row=0;}else{char *b=NULL;size_t n=0;aw49_modal_operation();if(aw49_remote_download(ren,aw49_pick,&b,&n)){if(!aw49_preview_data(b,n,aw49_remote[aw49_pick].label,aw49_remote[aw49_pick].code))aw49_mode=5;}else aw49_status("Subtitle download failed; try again");}}return 1;}
 if(aw49_mode==4){if(up||down)aw49_row=(aw49_row+(up?2:1))%3;if(dir&&aw49_row==0){aw49_episode+=dir;if(aw49_episode<1)aw49_episode=1;if(aw49_episode>9999)aw49_episode=9999;}if((dir||cross)&&aw49_row==1)aw49_dub=!aw49_dub;if(cross&&aw49_row==2){aw49_modal_operation();aw49_count=aw49_remote_tracks(ren,aw49_results[aw49_result].slug,aw49_episode,aw49_dub,aw49_remote,32);if(aw49_count>0){aw49_mode=5;aw49_pick=0;}else aw49_status(aw49_count<0?"Subtitle lookup failed":"No tracks for this episode / audio mode");}return 1;}
 if(aw49_mode==6){if(up&&aw49_pick>0)aw49_pick--;if(down&&aw49_pick+1<(int)aw49_preview.count)aw49_pick++;if(cross){aw49_modal_operation();int slot=aw49_save_track(aw49_video,aw49_pending,aw49_pending_len,aw49_label,aw49_code);if(slot<0){aw49_status("Could not save: no free track slot or storage error");return 1;}aw49_n=aw49_discover(aw49_video,aw49_tracks);for(int i=0;i<aw49_n;i++)if(aw49_tracks[i].index==slot&&aw49_select(i)){aw49_on=1;snprintf(aw49_preferred,sizeof aw49_preferred,"%s",aw49_tracks[i].label);break;}aw49_clear_pending();aw49_remote_clear();aw49_mode=0;aw49_row=0;aw49_status("Subtitle saved alongside video");aw49_save_prefs();}return 1;}
 if(up)aw49_row=(aw49_row+8)%9;if(down)aw49_row=(aw49_row+1)%9;
 if(!dir&&!cross)return 1;if(!dir)dir=1;
 if(aw49_row==0)aw49_on=!aw49_on;
 else if(aw49_row==1||aw49_row==2){if(!aw49_n)return 1;int idx=aw49_selected;for(int k=0;k<aw49_n;k++){idx=(idx+aw49_n+dir)%aw49_n;if(aw49_row==1&&aw49_selected>=0&&!strcasecmp(aw49_tracks[idx].code,aw49_tracks[aw49_selected].code))continue;if(aw49_row==2&&aw49_selected>=0&&strcasecmp(aw49_tracks[idx].code,aw49_tracks[aw49_selected].code))continue;aw49_clock_rebase=1;if(aw49_select(idx)){snprintf(aw49_preferred,sizeof aw49_preferred,"%s",aw49_tracks[idx].label);break;}}}
 else if(aw49_row==3){aw49_size=(aw49_size+3+dir)%3;aw49_cached_size=-1;}
 else if(aw49_row==4)aw49_bg=!aw49_bg;else if(aw49_row==5)aw49_low=!aw49_low;
 else if(aw49_row==6){aw49_offset+=dir*250;if(aw49_offset>60000)aw49_offset=60000;if(aw49_offset< -60000)aw49_offset=-60000;aw49_nc=0;}
 else if(aw49_row==7){if(cross){if(shows[pl_show].kind!=K_ANIME){aw49_status("Online lookup is for anime episodes; select a local file");return 1;}Episode *e=&shows[pl_show].eps[pl_ep];aw49_episode=e->number>0?e->number:1;aw49_dub=0;if(e->season>1&&e->season<100)snprintf(aw49_default,sizeof aw49_default,"%s Season %d",shows[pl_show].name,e->season);else snprintf(aw49_default,sizeof aw49_default,"%s",shows[pl_show].name);aw49_keyboard(1);}return 1;}
 else if(aw49_row==8){if(cross)aw49_keyboard(2);return 1;}
 aw49_clock_rebase=1;aw49_save_prefs();return 1;
}
static void aw49_draw_menu(void){if(!aw49_menu)return;fill(0,0,SCREEN_W,SCREEN_H,0,0,0,160);rrect(90,22,780,500,14,20,20,30,250);text(F_H2,115,35,AL_L,aw_native_tr("Subtitles"),C_TEXT,255);
 if(aw49_mode==0){const char *keys[]={"Subtitles","Language","Track","Size","Background","Position","Subtitle delay","Download missing subtitles","Select local subtitle file"};const char *sizes[]={"Small","Medium","Large"};char delay[32];snprintf(delay,sizeof delay,"%+.2f s",aw49_offset/1000.0);char track_label[96],fallback_label[64];const char *track_display=aw49_selected>=0?aw49_tracks[aw49_selected].label:"No tracks found";if(aw49_selected>=0){snprintf(fallback_label,sizeof fallback_label,"Track %02d",aw49_tracks[aw49_selected].index+1);if(!strcmp(track_display,fallback_label)){snprintf(track_label,sizeof track_label,aw_native_tr("Track %02d"),aw49_tracks[aw49_selected].index+1);track_display=track_label;}}const char *vals[]={aw49_on?"On":"Off",aw49_selected>=0&&aw49_tracks[aw49_selected].code[0]?aw49_tracks[aw49_selected].code:"Unknown",track_display,sizes[aw49_size],aw49_bg?"Dark box":"Text outline",aw49_low?"Lower":"Standard",delay,"X","X"};for(int i=0;i<9;i++){int y=86+i*41;if(i==aw49_row)rrect(105,y-3,750,37,7,55,48,90,255);text(F_BODY,120,y,AL_L,fit_cached(F_BODY,aw_native_tr(keys[i]),390),C_TEXT,255);text(F_SMALL,520,y+3,AL_L,fit_cached(F_SMALL,aw_native_tr(vals[i]),320),C_SOFT,255);}}
 else if(aw49_mode==1||aw49_mode==2){text(F_BODY,120,100,AL_L,fit_cached(F_BODY,aw_native_tr(aw49_mode==1?"Enter anime title; blank uses suggested title":"Enter full ux0: path to .srt or .vtt"),720),C_TEXT,255);if(aw49_mode==1)text(F_BODY,120,145,AL_L,fit_cached(F_BODY,aw49_default,720),C_SOFT,255);text(F_BODY,120,210,AL_L,fit_cached(F_BODY,aw49_input,720),C_TEXT,255);}
 else if(aw49_mode==3||aw49_mode==5){text(F_BODY,120,84,AL_L,fit_cached(F_BODY,aw_native_tr(aw49_mode==3?"Choose exact season / release":"Choose a subtitle track"),720),C_TEXT,255);for(int i=(aw49_pick/6)*6;i<aw49_count&&i<(aw49_pick/6)*6+6;i++){int y=120+(i%6)*54;char b[256];if(aw49_mode==3)snprintf(b,sizeof b,"%s (%d)",aw49_results[i].title,aw49_results[i].year);else snprintf(b,sizeof b,"%s [%s]",aw49_remote[i].label,aw49_remote[i].code);if(i==aw49_pick)rrect(105,y-3,750,48,7,55,48,90,255);text(F_BODY,120,y,AL_L,fit_cached(F_BODY,b,710),C_TEXT,255);if(aw49_mode==3)text(F_SMALL,120,y+22,AL_L,fit_cached(F_SMALL,aw49_results[i].slug,710),C_SOFT,255);}}
 else if(aw49_mode==4){char ep[96];snprintf(ep,sizeof ep,aw_native_tr("Episode %d"),aw49_episode);const char *v[]={ep,aw49_dub?"Audio: DUB":"Audio: SUB","Find tracks (X)"};text(F_BODY,120,86,AL_L,fit_cached(F_BODY,aw49_results[aw49_result].title,710),C_TEXT,255);for(int i=0;i<3;i++){int y=145+i*60;if(i==aw49_row)rrect(105,y-3,750,50,7,55,48,90,255);text(F_BODY,120,y,AL_L,fit_cached(F_BODY,aw_native_tr(v[i]),710),C_TEXT,255);}}
 else if(aw49_mode==6){char b[320];AwVttCue *cue=&aw49_preview.cues[aw49_pick];snprintf(b,sizeof b,aw_native_tr("%s | Cue %d/%u | %.2f s"),!strcmp(aw49_label,"Local subtitle")?aw_native_tr(aw49_label):aw49_label,aw49_pick+1,(unsigned)aw49_preview.count,cue->start_ms/1000.0);text(F_BODY,120,100,AL_L,fit_cached(F_BODY,b,710),C_TEXT,255);text(F_BODY,120,180,AL_L,fit_cached(F_BODY,cue->text,710),C_TEXT,255);text(F_SMALL,120,290,AL_L,fit_cached(F_SMALL,aw_native_tr("Check the cue against your video. X saves; O discards."),710),C_SOFT,255);}
 text(F_SMALL,120,465,AL_L,fit_cached(F_SMALL,aw_native_tr(aw49_message),710),C_SOFT,255);text(F_SMALL,120,491,AL_L,fit_cached(F_SMALL,aw_native_tr("Up / Down   Left / Right   X Select   O Back"),710),C_SOFT,255);
}
