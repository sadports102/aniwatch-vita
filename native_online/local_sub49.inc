#include "sub_manager49.h"
#include "sub_storage49.h"
static int net_init(void);
static int aw49_offset,aw49_prefs_loaded;
static int aw49_mode,aw49_key_seen,aw49_key_submit,aw49_key_cancel,aw49_pick,aw49_count,aw49_episode,aw49_dub;
static float aw49_key_time;
static char aw49_input[512],aw49_default[192],aw49_message[192],aw49_label[64],aw49_code[64];
static Aw49Result aw49_results[AW49_RESULTS];static Aw49Remote aw49_remote[32];
static int aw49_result;static char *aw49_pending;static size_t aw49_pending_len;static AwVtt aw49_preview;
static void aw49_clear_pending(void){free(aw49_pending);aw49_pending=NULL;aw49_pending_len=0;aw_vtt_free(&aw49_preview);}
/* Local sidecars share the existing WebVTT parser, but not online playback state. */
static Aw49Track aw49_tracks[AW49_TRACKS];
static AwVtt aw49_vtt;
static int aw49_n,aw49_selected=-1,aw49_menu,aw49_was_paused,aw49_row;
static int aw49_on=1,aw49_size=1,aw49_bg=1,aw49_low=1;
static char aw49_video[AW49_PATH],aw49_preferred[64];
static const AwVttCue *aw49_cached[4];static size_t aw49_nc;static int aw49_cached_size=-1,aw49_nr;
static char aw49_rows[4][512];static int aw49_widths[4];
static void aw49_reset(void){if(aw49_mode==1||aw49_mode==2)SDL_StopTextInput();aw49_mode=0;aw49_clear_pending();aw49_remote_clear();aw_vtt_free(&aw49_vtt);aw49_n=aw49_menu=aw49_nr=0;aw49_selected=-1;aw49_nc=0;aw49_cached_size=-1;aw49_video[0]=0;}
static int aw49_select(int i){if(i<0||i>=aw49_n)return 0;AwVtt tmp={0};if(!aw49_load(aw49_video,aw49_tracks[i].index,&tmp)||!tmp.count){aw_vtt_free(&tmp);return 0;}aw_vtt_free(&aw49_vtt);aw49_vtt=tmp;aw49_selected=i;aw49_nc=0;aw49_cached_size=-1;return 1;}
static void aw49_open(const char *path){aw49_reset();if(strlen(path)>=sizeof aw49_video)return;strcpy(aw49_video,path);if(!aw49_prefs_loaded){aw49_pref_load(&aw49_on,&aw49_size,&aw49_bg,&aw49_low,&aw49_offset,aw49_preferred,sizeof aw49_preferred);aw49_prefs_loaded=1;}aw49_n=aw49_discover(path,aw49_tracks);for(int k=0;k<3&&aw49_selected<0;k++)for(int i=0;i<aw49_n;i++){Aw49Track *t=&aw49_tracks[i];if((k==0&&(!*aw49_preferred||strcasecmp(t->label,aw49_preferred)))||(k==1&&(!aw49_preference(t)||strstr(t->label,"Forced")||strstr(t->label,"Signs")||strstr(t->label,"forced")||strstr(t->label,"signs"))))continue;if(aw49_select(i))break;}}
static int aw49_font(void){return aw49_size==0?F_BODY:aw49_size==2?F_H2:F_SUB;}
static void aw49_draw_sub(void){if(!aw49_on||aw49_selected<0||aw49_menu||mk_open||an_on)return;
#ifdef AW_NATIVE_HD
 if(pl_hd&&pl_hd_seek_pending)return;
#endif
 if(pl_jump_t>0)return;
 const AwVttCue *cues[4];int64_t t=(int64_t)pl_pos-aw49_offset;size_t n=t<0?0:aw_vtt_active(&aw49_vtt,(uint64_t)t,cues,4);if(n>4)n=4;if(!n){aw49_nc=0;aw49_nr=0;return;}int changed=n!=aw49_nc||aw49_cached_size!=aw49_size;for(size_t i=0;i<n&&!changed;i++)if(aw49_cached[i]!=cues[i])changed=1;
 int font=aw49_font();if(changed){aw49_cached_size=aw49_size;aw49_nc=n;memcpy(aw49_cached,cues,n*sizeof *cues);aw49_nr=0;for(size_t i=0;i<n&&aw49_nr<4;i++){const unsigned char *p=(const unsigned char*)cues[i]->text;while(*p&&aw49_nr<4){while(*p==' '||*p=='\n'||*p=='\r')p++;if(!*p)break;char *row=aw49_rows[aw49_nr];size_t used=0,last=0;const unsigned char *begin=p;row[0]=0;while(*p&&*p!='\n'&&*p!='\r'){size_t len=(*p&0xe0)==0xc0?2:(*p&0xf0)==0xe0?3:(*p&0xf8)==0xf0?4:1;for(size_t j=1;j<len;j++)if(!p[j]||(p[j]&0xc0)!=0x80){len=1;break;}if(used+len>=512)break;memcpy(row+used,p,len);row[used+len]=0;int w=0;fb_size(font,row,&w,NULL);if(w>860){row[used]=0;break;}if(*p==' ')last=used+1;p+=len;used+=len;}if(*p&&*p!='\n'&&*p!='\r'&&last){row[last-1]=0;p=begin+last;}if(p==begin){p++;continue;}fb_size(font,row,&aw49_widths[aw49_nr],NULL);aw49_nr++;}}}
 int lh=aw49_size==0?27:aw49_size==2?42:32;int top=(pl_ui_a>0.1f?350:aw49_low?514:470)-aw49_nr*lh;for(int i=0;i<aw49_nr;i++){int w=aw49_widths[i],x=(SCREEN_W-w)/2,y=top+i*lh;if(aw49_bg)fill(x-7,y-1,w+14,lh,0,0,0,190);else{ text(font,x-1,y,AL_L,aw49_rows[i],0,0,0,255);text(font,x+1,y,AL_L,aw49_rows[i],0,0,0,255);text(font,x,y-1,AL_L,aw49_rows[i],0,0,0,255);text(font,x,y+1,AL_L,aw49_rows[i],0,0,0,255);}text(font,x,y,AL_L,aw49_rows[i],255,255,255,255);}}
