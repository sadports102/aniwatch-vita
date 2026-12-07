#ifndef AW_SUB_MANAGER49_H
#define AW_SUB_MANAGER49_H
/* Shared public boundary: no source URLs or session tokens exposed to UI. */
#define AW49_RESULTS 24
typedef struct { char title[192],slug[160]; int year; } Aw49Result;
typedef struct { char label[64],code[64]; } Aw49Remote;
int aw49_remote_search(SDL_Renderer *,const char *,Aw49Result *,int);
int aw49_remote_tracks(SDL_Renderer *,const char *,int,int,Aw49Remote *,int);
int aw49_remote_download(SDL_Renderer *,int,char **,size_t *);
void aw49_remote_clear(void);
#endif
