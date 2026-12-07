#ifndef AW_HD_BACKEND_H
#define AW_HD_BACKEND_H
#include <SDL2/SDL.h>
#include <stdint.h>
typedef struct {
    uint64_t position,duration;
    unsigned shown,dropped,skipped,buffering,cache_kib,width;
    int ended,error,seekable;
} AwHdStatus;
/* Return -2 only for a positively identified incompatible format. */
#define AW_HD_INCOMPATIBLE (-2)
int aw_hd_open(const char *url);
int aw_hd_open_local(const char *path);
int aw_hd_usable(void);
int aw_hd_seek(uint64_t ms);
void aw_hd_pause(int on);
void aw_hd_volume(int value);
int aw_hd_poll(SDL_Renderer *r, AwHdStatus *s);
int aw_hd_draw(SDL_Renderer *r);
void aw_hd_close(void);
#endif
