#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../catalogue_core.h"

static CatTok tok[CAT_TOK_MAX];
int main(void) {
    CatJson j;
    CatAnime anime[4];
    CatEpisode page[4];
    char slug[160], token[128];

    const char *kitsu =
      "{\"data\":[{\"id\":\"42\",\"attributes\":{\"canonicalTitle\":\"No Game No Life\",\"startDate\":\"2014-04-09\",\"titles\":{\"en\":\"No Game No Life\"},\"episodeCount\":12}}]}";
    assert(cat_parse(&j, kitsu, tok));
    assert(cat_animes(&j, anime, 4) == 1);
    assert(anime[0].year == 2014);
    assert(!strcmp(anime[0].title, "No Game No Life"));
    assert(!strcmp(anime[0].canonical, "No Game No Life"));

    const char *latest =
      "{\"data\":[{\"id\":\"900\",\"attributes\":{\"number\":12,\"canonicalTitle\":\"Episode 12\",\"airdate\":\"2026-11-29\"},\"relationships\":{\"media\":{\"data\":{\"type\":\"anime\",\"id\":\"42\"}}}}],\"included\":[{\"id\":\"42\",\"type\":\"anime\",\"attributes\":{\"canonicalTitle\":\"No Game No Life\",\"startDate\":\"2014-04-09\",\"titles\":{\"en\":\"No Game No Life\"},\"episodeCount\":12}}]}";
    CatAnime latest_anime[4]; int latest_ep[4]; char latest_title[4][192], latest_date[4][40];
    assert(cat_parse(&j, latest, tok));
    assert(cat_latest_episodes(&j, latest_anime, latest_ep, latest_title, latest_date, 4) == 1);
    assert(latest_anime[0].id == 42 && latest_ep[0] == 12);
    assert(!strcmp(latest_anime[0].title, "No Game No Life"));
    assert(!strcmp(latest_title[0], "Episode 12"));
    assert(!strcmp(latest_date[0], "2026-11-29"));

    const char *search =
      "[{\"id\":99,\"slug\":\"no-game-no-life-tvf9\",\"anilistId\":19815,\"idMal\":19815,\"seasonYear\":2014,\"title\":{\"english\":\"No Game No Life\",\"romaji\":\"No Game No Life\",\"native\":\"NGNL\"}},{\"id\":100,\"slug\":\"other-show\",\"seasonYear\":2013,\"title\":{\"english\":\"Other Show\"}}]";
    assert(cat_parse(&j, search, tok));
    assert(cat_anilight_match(&j, &anime[0], slug, sizeof slug));
    assert(!strcmp(slug, "no-game-no-life-tvf9"));

    const char *wrong_year =
      "[{\"slug\":\"wrong-season\",\"seasonYear\":2015,\"title\":{\"english\":\"No Game No Life\"}}]";
    assert(cat_parse(&j, wrong_year, tok));
    assert(!cat_anilight_match(&j, &anime[0], slug, sizeof slug));

    const char *ambiguous =
      "[{\"slug\":\"season-a\",\"seasonYear\":2014,\"title\":{\"english\":\"No Game No Life\"}},{\"slug\":\"season-b\",\"seasonYear\":2014,\"title\":{\"romaji\":\"No Game No Life\"}}]";
    assert(cat_parse(&j, ambiguous, tok));
    assert(!cat_anilight_match(&j, &anime[0], slug, sizeof slug));

    const char *watch =
      "{\"subEpisodes\":3,\"dubEpisodes\":1,\"episodes\":[1,{\"number\":2,\"sub\":true,\"dub\":true},{\"epNum\":3,\"subReleased\":true,\"dubReleased\":false}]}";
    unsigned char sub_flags[32], dub_flags[32];
    assert(cat_parse(&j, watch, tok));
    assert(cat_anilight_cache_flags(&j, sub_flags, dub_flags, sizeof sub_flags) == 3);
    assert(sub_flags[1] && !dub_flags[1]);
    assert(sub_flags[2] && dub_flags[2]);
    assert(sub_flags[3] && !dub_flags[3]);
    memset(page, 0, sizeof page);
    page[0].number = 1; page[1].number = 2; page[2].number = 3; page[3].number = 4;
    cat_anilight_apply_flags(page, 4, sub_flags, dub_flags, sizeof sub_flags);
    assert(page[0].sub_available && !page[0].dub_available);
    assert(page[1].sub_available && page[1].dub_available);
    assert(page[2].sub_available && !page[2].dub_available);
    assert(!page[3].sub_available && !page[3].dub_available);

    assert(cat_parse(&j, "{\"sessionToken\":\"short-lived-token.123\"}", tok));
    assert(cat_anilight_session_token(&j, token, sizeof token));
    assert(!strcmp(token, "short-lived-token.123"));
    assert(cat_quality_height("720p") == 720);
    assert(cat_quality_height("480") == 480);
    assert(cat_quality_height("1080p") == 1080);
    assert(cat_quality_height("auto") == 0);

    puts("PASS: Kitsu latest-episode joins, AniLight exact title/year matching, ambiguous match rejection, episode Sub/Dub availability, session token parsing and quality parsing");
    return 0;
}
