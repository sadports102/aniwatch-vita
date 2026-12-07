#ifndef NATIVE_ONLINE_H
#define NATIVE_ONLINE_H
#include <SDL2/SDL.h>
#include <stdint.h>
/* Host owns SDL, fonts, network and AvPlayer module for the entire app lifetime. */
int native_online_run(SDL_Window *win, SDL_Renderer *ren);
const char *aw_native_tr(const char *s);
void aw_native_text(int x,int y,int style,const char *s,int r,int g,int b);
SDL_Texture *aw_native_art_load(const char *path,int w,int h);
void aw_native_card(SDL_Texture *tex,int x,int y,int w,int h,const char *title,const char *badge,int selected);
void aw_native_panel(int x,int y,int w,int h,const char *label,int selected);
void aw_native_fit(int x,int y,int w,int style,const char *s,int dim);
void aw_native_episode(int y,int number,const char *title,const char *audio,int selected);
void aw_native_banner(SDL_Texture *tex,int x,int y,int w,int h);
int aw_native_width(const char *s);
int aw_native_caption_width(const char *s,int size);
void aw_native_caption_text(int x,int y,int size,const char *s,int dark);
void aw_native_release_text(void);
const char *aw_native_language(void);
void aw_native_loading(const char *title,const char *detail);
/* Host rendering helpers: no local-player state is modified. */
SDL_TouchID aw_native_front_touch(void);
typedef struct {
    int previous,next,volume,show_volume,mark_open,mark_selected,skip_kind,can_mark;
    int64_t marks[3];
    uint64_t mark_at;
} AwOnlineUI;
int aw_native_skip_mode(void);
int aw_native_initial_volume(void);
void aw_native_controls(const char *title,const char *subtitle,uint64_t pos,uint64_t dur,int paused,int visible,int busy,const char *status,const AwOnlineUI *ui);
#endif
