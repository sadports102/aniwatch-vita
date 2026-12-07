#ifndef ANILIGHT_API_H
#define ANILIGHT_API_H
#include <strings.h>
#include "quality_retry40.h"

#define ANILIGHT_API_BASE "https://api.anilight.live/api"
#define ANILIGHT_SITE_ORIGIN "https://anilight.live"
#define ANILIGHT_USER_AGENT "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/137.0.0.0 Safari/537.36"
#define ANILIGHT_MAX_SOURCES 8
#define ANILIGHT_EP_CAP 1024

static unsigned char cat_al_sub[ANILIGHT_EP_CAP];
static unsigned char cat_al_dub[ANILIGHT_EP_CAP];
static int cat_al_watch_loaded;
static int cat_al_lookup_attempted;
static int cat_al_available_heights[8];
static int cat_al_available_count;

typedef struct {
    char *body;
    CatTok *tokens;
    CatJson json;
    long http_code;
} CatAniLightDoc;

typedef struct {
    CatSource item[ANILIGHT_MAX_SOURCES];
    int count;
} CatAniLightSourceList;
static CatAniLightSourceList cat_al_sources;
static int cat_al_primary_count;
static unsigned cat_al_tried;

#include "caption_tracks.h"

static void cat_anilight_doc_free(CatAniLightDoc *d) {
    if (!d) return;
    free(d->body); free(d->tokens); memset(d, 0, sizeof *d);
}

static int cat_anilight_add_header(struct curl_slist **list, const char *value) {
    struct curl_slist *next = curl_slist_append(*list, value);
    if (!next) return 0;
    *list = next;
    return 1;
}

static int cat_anilight_header_token_ok(const char *s) {
    if (!s || !*s || strlen(s) > 512) return 0;
    for (; *s; s++) if ((unsigned char)*s < 33 || (unsigned char)*s > 126 || *s == '\r' || *s == '\n') return 0;
    return 1;
}

/* Every provider API request is direct HTTPS from the Vita. No proxy/Worker,
 * no disabled TLS checks, and no redirect to a different host. */
static int cat_anilight_request(SDL_Renderer *r, const char *stage,
                                const char *url, int post, const char *post_body,
                                const char *session_token, int allow_404,
                                CatAniLightDoc *doc) {
    if (!doc || !url || strncmp(url, "https://api.anilight.live/", 26) != 0) return 0;
    memset(doc, 0, sizeof *doc);
    cat_wait(r, stage);
    if (cat_last_request) {
        Uint32 elapsed = SDL_GetTicks() - cat_last_request;
        if (elapsed < 900) SDL_Delay(900 - elapsed);
    }
    cat_last_request = SDL_GetTicks();

    doc->body = (char *)malloc(CAT_BODY_MAX + 1);
    doc->tokens = (CatTok *)malloc(sizeof(CatTok) * CAT_TOK_MAX);
    CURL *c = curl_easy_init();
    struct curl_slist *headers = NULL;
    char err[CURL_ERROR_SIZE] = {0};
    CURLcode rc = CURLE_FAILED_INIT;
    long code = 0;
    int ok = 0;
    if (!doc->body || !doc->tokens || !c) {
        snprintf(cat_status, sizeof cat_status, "AniLight request allocation failed");
        goto done;
    }
    if (!cat_ca_len) {
        snprintf(cat_status, sizeof cat_status, "Catalogue CA not loaded");
        goto done;
    }
    if (session_token && !cat_anilight_header_token_ok(session_token)) {
        snprintf(cat_status, sizeof cat_status, "AniLight session header rejected");
        goto done;
    }

    if (!cat_anilight_add_header(&headers, "Accept: application/json") ||
        !cat_anilight_add_header(&headers, "Origin: " ANILIGHT_SITE_ORIGIN) ||
        !cat_anilight_add_header(&headers, "Referer: " ANILIGHT_SITE_ORIGIN "/") ||
        (post && !cat_anilight_add_header(&headers, "Content-Type: application/json"))) {
        snprintf(cat_status, sizeof cat_status, "AniLight header allocation failed");
        goto done;
    }
    if (session_token) {
        char h[600]; snprintf(h, sizeof h, "x-source-session: %s", session_token);
        if (!cat_anilight_add_header(&headers, h)) {
            snprintf(cat_status, sizeof cat_status, "AniLight session header allocation failed");
            goto done;
        }
    }

    doc->body[0] = 0;
    struct curl_blob ca = { .data = cat_ca_pem, .len = cat_ca_len, .flags = CURL_BLOB_NOCOPY };
    rc = curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca);
    if (rc != CURLE_OK) {
        snprintf(cat_status, sizeof cat_status, aw_native_tr("AniLight CA setup CURL %d"), rc);
        goto done;
    }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_PROXY, "");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
    curl_easy_setopt(c, CURLOPT_TCP_NODELAY, 1L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "gzip");
    curl_easy_setopt(c, CURLOPT_USERAGENT, ANILIGHT_USER_AGENT);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, err);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, cat_recv);
    CatBody body = { doc->body, 0 };
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
    if (post) {
        const char *payload = post_body ? post_body : "{}";
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, payload);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)strlen(payload));
    }
    rc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    doc->http_code = code;
    double total_s = 0; char *ip = NULL;
    curl_easy_getinfo(c, CURLINFO_TOTAL_TIME, &total_s);
    curl_easy_getinfo(c, CURLINFO_PRIMARY_IP, &ip);
    logmsg("ANILIGHT stage=%s HTTP=%ld curl=%d bytes=%u elapsed_ms=%.0f ip=%s",
           stage, code, rc, (unsigned)body.n, total_s * 1000.0, ip && *ip ? ip : "none");
    if (rc != CURLE_OK) {
        logmsg("ANILIGHT error stage=%s: %s / %s", stage, curl_easy_strerror(rc), err[0] ? err : "no additional detail");
        snprintf(cat_status, sizeof cat_status, aw_native_tr("AniLight %s CURL %d"), aw_native_tr(stage), rc);
        goto done;
    }
    if (code == 404 && allow_404) { ok = -1; goto done; }
    if (code == 429) {
        snprintf(cat_status, sizeof cat_status, "AniLight rate limited; wait before retrying");
        goto done;
    }
    if (code < 200 || code >= 300) {
        snprintf(cat_status, sizeof cat_status, aw_native_tr("AniLight %s HTTP %ld"), aw_native_tr(stage), code);
        goto done;
    }
    if (!cat_parse(&doc->json, doc->body, doc->tokens)) {
        snprintf(cat_status, sizeof cat_status, "AniLight returned invalid/oversized JSON");
        goto done;
    }
    ok = 1;
done:
    if (c) curl_easy_cleanup(c);
    curl_slist_free_all(headers);
    if (ok != 1) cat_anilight_doc_free(doc);
    return ok;
}

static int cat_anilight_escape(const char *src, char *out, size_t cap) {
    if (!src || !out || !cap) return 0;
    CURL *c = curl_easy_init(); if (!c) return 0;
    char *q = curl_easy_escape(c, src, 0);
    int ok = q && strlen(q) < cap;
    if (ok) snprintf(out, cap, "%s", q);
    if (q) curl_free(q);
    curl_easy_cleanup(c);
    return ok;
}

static void cat_anilight_reset(void) {
    cat_selected.provider_slug[0] = 0;
    cat_selected.provider_matched = 0;
    cat_selected.provider_sub_count = 0;
    cat_selected.provider_dub_count = 0;
    memset(cat_al_sub, 0, sizeof cat_al_sub);
    memset(cat_al_dub, 0, sizeof cat_al_dub);
    cat_al_watch_loaded = 0;
    cat_al_lookup_attempted = 0;
    cat_al_available_count = 0;
}

static int cat_anilight_find_show(SDL_Renderer *r) {
    if (cat_selected.provider_matched && cat_selected.provider_slug[0]) return 1;
    if (cat_al_lookup_attempted) return 0;
    const char *queries[5] = { cat_selected.title, cat_selected.canonical, cat_selected.alias[0], cat_selected.alias[1], cat_selected.alias[2] };
    int successful_search = 0;
    for (int pass = 0; pass < 5; pass++) {
        if (!queries[pass][0]) continue;
        int dup=0;for(int prev=0;prev<pass;prev++)if(cat_same_title(queries[prev],queries[pass]))dup=1;if(dup)continue;
        char q[600], url[1000];
        if (!cat_anilight_escape(queries[pass], q, sizeof q)) {
            snprintf(cat_status, sizeof cat_status, "AniLight title encoding failed"); return 0;
        }
        snprintf(url, sizeof url, ANILIGHT_API_BASE "/search?q=%s&hideAdult=true", q);
        CatAniLightDoc d;
        int rc = cat_anilight_request(r, "Searching AniLight catalogue", url, 0, NULL, NULL, 0, &d);
        if (rc != 1) return 0;
        successful_search = 1;
        int matched = cat_anilight_match(&d.json, &cat_selected, cat_selected.provider_slug, sizeof cat_selected.provider_slug);
        cat_anilight_doc_free(&d);
        if (matched) {
            cat_al_lookup_attempted = 1;
            cat_selected.provider_matched = 1;
            logmsg("ANILIGHT matched Kitsu id=%d slug=%s year=%d", cat_selected.id, cat_selected.provider_slug, cat_selected.year);
            return 1;
        }
    }
    if (successful_search) {
        cat_al_lookup_attempted = 1;
        logmsg("ANILIGHT no unique exact title/year match Kitsu id=%d year=%d", cat_selected.id, cat_selected.year);
        snprintf(cat_status, sizeof cat_status, "No unique AniLight match; catalogue remains available");
    }
    return 0;
}

static int cat_anilight_load_watch(SDL_Renderer *r) {
    if (cat_al_watch_loaded) {
        cat_anilight_apply_flags(cat_eps, cat_ep_count, cat_al_sub, cat_al_dub, ANILIGHT_EP_CAP);
        return 1;
    }
    if (!cat_anilight_find_show(r)) return 0;
    char slug[320], url[512];
    if (!cat_anilight_escape(cat_selected.provider_slug, slug, sizeof slug)) { snprintf(cat_status, sizeof cat_status, "AniLight slug encoding failed"); return 0; }
    snprintf(url, sizeof url, ANILIGHT_API_BASE "/watch/%s", slug);
    CatAniLightDoc d;
    int rc = cat_anilight_request(r, "Checking AniLight episode availability", url, 0, NULL, NULL, 0, &d);
    if (rc != 1) return 0;
    int rows = cat_anilight_cache_flags(&d.json, cat_al_sub, cat_al_dub, ANILIGHT_EP_CAP);
    cat_selected.provider_sub_count = cat_int(&d.json, cat_key(&d.json, 0, "subEpisodes"));
    cat_selected.provider_dub_count = cat_int(&d.json, cat_key(&d.json, 0, "dubEpisodes"));
    cat_al_watch_loaded = rows >= 0;
    if (cat_al_watch_loaded) {
        cat_anilight_apply_flags(cat_eps, cat_ep_count, cat_al_sub, cat_al_dub, ANILIGHT_EP_CAP);
        snprintf(cat_status, sizeof cat_status, aw_native_tr("AniLight: SUB %d / DUB %d episodes"), cat_selected.provider_sub_count, cat_selected.provider_dub_count);
    } else snprintf(cat_status, sizeof cat_status, "AniLight episode response was incomplete");
    cat_anilight_doc_free(&d);
    return cat_al_watch_loaded;
}

static int cat_anilight_session(SDL_Renderer *r, char *token, size_t cap) {
    CatAniLightDoc d;
    int rc = cat_anilight_request(r, "Creating short-lived AniLight source session",
        ANILIGHT_API_BASE "/sources/session", 1, "{}", NULL, 0, &d);
    if (rc != 1) return 0;
    int ok = cat_anilight_session_token(&d.json, token, cap);
    cat_anilight_doc_free(&d);
    if (!ok) snprintf(cat_status, sizeof cat_status, "AniLight session response missing token");
    return ok;
}

static int cat_satella_media_url(const char *url) {
    static const char prefix[] = "https://media.satella.buzz/e/";
    return url && !strncmp(url, prefix, sizeof prefix - 1) && url[sizeof prefix - 1] != 0 && cat_https(url);
}
static int cat_satella_token_ok(const char *token) {
    if (!token || !*token || strlen(token) > 2048) return 0;
    for (const unsigned char *p = (const unsigned char *)token; *p; p++)
        if (!(isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~')) return 0;
    return 1;
}
static int cat_satella_proxy_ok(const char *proxy) {
    if (!proxy) return 0;
    return !strcmp(proxy, "https://media.satella.buzz") || !strcmp(proxy, "https://media.satella.buzz/");
}

static int cat_anilight_height_supported(int h) {
    if(h==360||h==480||h==720)return 1;
#ifdef AW_NATIVE_HD
    if(h==1080){
        FILE *legacy=fopen("ux0:data/aniwatch/system/online_legacy_player.txt","r");
        if(legacy){fclose(legacy);return 0;}
        return 1;
    }
#endif
    return 0;
}

static void cat_anilight_add_source(CatAniLightSourceList *list, const char *type,
                                    const char *quality, const char *raw,
                                    CatJson *root) {
    if (!list || list->count >= ANILIGHT_MAX_SOURCES || strcasecmp(type, "mp4")) return;
    int height = cat_quality_height(quality);
    if (!cat_anilight_height_supported(height)) return;
    char final[4096] = {0};
    if (cat_satella_media_url(raw)) snprintf(final, sizeof final, "%s", raw);
    else if (cat_satella_token_ok(raw)) {
        int proxies = cat_key(root, 0, "streamProxies");
        for (int k = 0; k < cat_array_count(root, proxies); k++) {
            char proxy[256]; cat_string(root, cat_array_at(root, proxies, k), proxy, sizeof proxy);
            if (cat_satella_proxy_ok(proxy)) {
                snprintf(final, sizeof final, "https://media.satella.buzz/e/%s", raw);
                break;
            }
        }
    }
    if (!final[0] || !cat_satella_media_url(final)) return;
    for (int i = 0; i < list->count; i++) if (list->item[i].height == height && !strcmp(list->item[i].url, final)) return;
    CatSource *s = &list->item[list->count++]; memset(s, 0, sizeof *s);
    s->height = height; snprintf(s->type, sizeof s->type, "mp4");
    snprintf(s->quality, sizeof s->quality, "%s", quality);
    snprintf(s->url, sizeof s->url, "%s", final);
}

static int cat_anilight_collect_sources(CatJson *j, CatAniLightSourceList *list) {
    int arr = cat_key(j, 0, "sources");
    int before = list->count;
    for (int k = 0; k < cat_array_count(j, arr); k++) {
        int row = cat_array_at(j, arr, k);
        char type[16], quality[32];
        cat_field(j, row, "type", type, sizeof type);
        cat_field(j, row, "quality", quality, sizeof quality);
        int u = cat_key(j, row, "url");
        if (u < 0) continue;
        if (j->t[u].kind == '"') {
            char raw[4096]; cat_string(j, u, raw, sizeof raw);
            cat_anilight_add_source(list, type, quality, raw, j);
        } else if (j->t[u].kind == '[') {
            for (int x = 0; x < cat_array_count(j, u); x++) {
                char raw[4096]; cat_string(j, cat_array_at(j, u, x), raw, sizeof raw);
                cat_anilight_add_source(list, type, quality, raw, j);
            }
        }
    }
    return list->count - before;
}

static void cat_anilight_add_height(int h) {
    if (!cat_anilight_height_supported(h)) return;
    for (int i = 0; i < cat_al_available_count; i++) if (cat_al_available_heights[i] == h) return;
    if (cat_al_available_count < (int)(sizeof cat_al_available_heights / sizeof cat_al_available_heights[0]))
        cat_al_available_heights[cat_al_available_count++] = h;
}
static void cat_anilight_sort_heights(void) {
    for (int i = 0; i < cat_al_available_count; i++) for (int k = i + 1; k < cat_al_available_count; k++)
        if (cat_al_available_heights[k] > cat_al_available_heights[i]) {
            int t = cat_al_available_heights[i]; cat_al_available_heights[i] = cat_al_available_heights[k]; cat_al_available_heights[k] = t;
        }
}

/* No URLs written to logs or disk. Select each candidate at most once. */
static int cat_al_pick_source(int height, int lower_only, char *out,size_t cap){
    int heights[ANILIGHT_MAX_SOURCES]={0};
    if(cat_al_sources.count<0||cat_al_sources.count>ANILIGHT_MAX_SOURCES)return 0;
    for(int i=0;i<cat_al_sources.count;i++)if(strlen(cat_al_sources.item[i].url)<cap)heights[i]=cat_al_sources.item[i].height;
    int best=aw_quality_retry_index(heights,cat_al_sources.count,cat_al_tried,height,lower_only);
    if(best<0)return 0;
    cat_al_tried|=1u<<best;
    CatSource *c=&cat_al_sources.item[best];cat_height=c->height;
    aw_cap_selected=best<cat_al_primary_count?&aw_cap_primary:&aw_cap_backup;
    snprintf(out,cap,"%s",c->url);
    logmsg("ANILIGHT selected quality=%dp source=%s tracks=%d",cat_height,best<cat_al_primary_count?"primary":"backup",aw_cap_selected->count);
    return 1;
}
static int cat_anilight_resolve(SDL_Renderer *r, int episode, int dub, int height, char *out, size_t cap) {
    if (!out || !cap) return 0;
    out[0] = 0;
    aw_cap_reset();
    if (!cat_anilight_load_watch(r)) return 0;
    if (episode <= 0 || episode >= ANILIGHT_EP_CAP || !(dub ? cat_al_dub[episode] : cat_al_sub[episode])) {
        snprintf(cat_status, sizeof cat_status, aw_native_tr("AniLight has no %s audio for episode %d"), dub ? "DUB" : "SUB", episode);
        return 0;
    }
    char token[513] = {0};
    if (!cat_anilight_session(r, token, sizeof token)) return 0;
    char slug[320], url[900];
    if (!cat_anilight_escape(cat_selected.provider_slug, slug, sizeof slug)) { memset(token, 0, sizeof token); snprintf(cat_status, sizeof cat_status, "AniLight slug encoding failed"); return 0; }
    snprintf(url, sizeof url, ANILIGHT_API_BASE "/sources?slug=%s&episode=%d&language=%s", slug, episode, dub ? "dub" : "sub");
    CatAniLightSourceList *sources = &cat_al_sources; memset(sources, 0, sizeof *sources);
    CatAniLightDoc primary;
    int rc = cat_anilight_request(r, "Resolving AniLight MP4 sources", url, 0, NULL, token, 0, &primary);
    if (rc == 1) { cat_anilight_collect_sources(&primary.json, sources); aw_cap_collect(&primary.json,&aw_cap_primary); cat_anilight_doc_free(&primary); }
    else { memset(token, 0, sizeof token); return 0; }

    cat_al_primary_count=sources->count;cat_al_tried=0;
    {
        char backup_url[960]; snprintf(backup_url, sizeof backup_url, "%s&backup=true", url);
        CatAniLightDoc backup;
        int brc = cat_anilight_request(r, "Checking AniLight backup MP4 sources", backup_url, 0, NULL, token, 1, &backup);
        if (brc == 1) { cat_anilight_collect_sources(&backup.json, sources); aw_cap_collect(&backup.json,&aw_cap_backup); cat_anilight_doc_free(&backup); }
        else if (brc == 0 && !sources->count) { memset(token, 0, sizeof token); return 0; }
    }
    memset(token, 0, sizeof token);
    cat_al_available_count = 0;
    for (int i = 0; i < sources->count; i++) cat_anilight_add_height(sources->item[i].height);
    cat_anilight_sort_heights();
    if(cat_al_pick_source(height,0,out,cap)){
        snprintf(cat_status,sizeof cat_status,"AniLight MP4 ready");return 1;
    }
    if (cat_al_available_count) {
        int best = cat_al_available_heights[0];
        cat_height = best;
        char list[80] = {0};
        for (int i = 0; i < cat_al_available_count; i++) {
            char part[16]; snprintf(part, sizeof part, "%s%dp", i ? ", " : "", cat_al_available_heights[i]);
            strncat(list, part, sizeof list - strlen(list) - 1);
        }
        snprintf(cat_status, sizeof cat_status, aw_native_tr("Available MP4: %s. Press X for %dp"), list, best);
    } else {
        snprintf(cat_status, sizeof cat_status, "No compatible MP4 resolution available; HLS/other hosts skipped");
    }
    return 0;
}

#endif
