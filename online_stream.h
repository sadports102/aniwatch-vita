#ifndef AW_ONLINE_STREAM_H
#define AW_ONLINE_STREAM_H
#include <SDL2/SDL.h>
#include "online_host.h"
/* Requires the main app's SDL renderer, initialized networking and AvPlayer module.
 * Runs the existing three-chunk diagnostic; returns number of completed chunks. */
int aw_stream_test(SDL_Renderer *renderer,const AwHost *host);
int aw_stream_playlist(SDL_Renderer *renderer,const AwHost *host,const char *id,int chunks);
#endif
