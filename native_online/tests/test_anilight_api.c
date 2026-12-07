#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <curl/curl.h>
#include "../catalogue_core.h"

typedef struct SDL_Renderer SDL_Renderer;
typedef unsigned int Uint32;
static Uint32 SDL_GetTicks(void) { return 10000; }
static void SDL_Delay(Uint32 ms) { (void)ms; }
static unsigned char cat_ca_pem[1];
static size_t cat_ca_len;
static Uint32 cat_last_request;
static char cat_status[160];
static CatAnime cat_selected;
static CatEpisode cat_eps[CAT_ROWS];
static int cat_ep_count;
static int cat_height = 720;
typedef struct { char *p; size_t n; } CatBody;
static void logmsg(const char *fmt, ...) { (void)fmt; }
static void cat_wait(SDL_Renderer *r, const char *s) { (void)r; (void)s; }
static size_t cat_recv(char *p, size_t s, size_t n, void *v) {
    CatBody *b = (CatBody *)v; size_t k = s * n;
    if (k > CAT_BODY_MAX - b->n) return 0;
    memcpy(b->p + b->n, p, k); b->n += k; b->p[b->n] = 0; return k;
}
#include "../anilight_api.h"

int main(void) {
    CatTok tok[CAT_TOK_MAX]; CatJson j; CatAniLightSourceList list;
    const char *good = "{\"streamProxies\":[\"https://media.satella.buzz\"],\"sources\":[{\"type\":\"mp4\",\"quality\":\"720p\",\"url\":\"opaque-token_123.abc\"},{\"type\":\"mp4\",\"quality\":\"480p\",\"url\":\"https://media.satella.buzz/e/absolute-token\"}]}";
    assert(cat_parse(&j, good, tok)); memset(&list, 0, sizeof list);
    assert(cat_anilight_collect_sources(&j, &list) == 2);
    assert(list.count == 2);
    assert(list.item[0].height == 720);
    assert(!strcmp(list.item[0].url, "https://media.satella.buzz/e/opaque-token_123.abc"));
    assert(list.item[1].height == 480);
    assert(!strcmp(list.item[1].url, "https://media.satella.buzz/e/absolute-token"));

    const char *blocked = "{\"streamProxies\":[\"https://bad.example\"],\"sources\":[{\"type\":\"mp4\",\"quality\":\"720p\",\"url\":\"secret-token\"},{\"type\":\"hls\",\"quality\":\"720p\",\"url\":\"https://media.satella.buzz/e/hls-token\"},{\"type\":\"mp4\",\"quality\":\"1080p\",\"url\":\"https://media.satella.buzz/e/1080-token\"},{\"type\":\"mp4\",\"quality\":\"720p\",\"url\":\"https://bad.example/e/foreign\"}]}";
    assert(cat_parse(&j, blocked, tok)); memset(&list, 0, sizeof list);
#ifdef AW_NATIVE_HD
    assert(cat_anilight_collect_sources(&j, &list) == 1);
    assert(list.count == 1 && list.item[0].height == 1080);
#else
    assert(cat_anilight_collect_sources(&j, &list) == 0);
    assert(list.count == 0);
#endif
    assert(cat_satella_token_ok("token-123._~"));
    assert(!cat_satella_token_ok("../token"));
    assert(!cat_satella_media_url("http://media.satella.buzz/e/token"));
    assert(!cat_satella_media_url("https://bad.example/e/token"));
    puts("PASS: native resolution gate and existing source validation");
    return 0;
}
