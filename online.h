#ifndef ONLINE_H
#define ONLINE_H
#include <stddef.h>
/* Returns 0 on success. Caller supplies output buffer. */
int online_search(const char *base, const char *query, char *out, size_t cap);
int online_episodes(const char *base, const char *id, int dub, char *out, size_t cap);
int online_stream(const char *base, const char *id, const char *episode, int dub, char *out, size_t cap);
#endif
