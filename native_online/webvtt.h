#ifndef AW_WEBVTT_H
#define AW_WEBVTT_H
#include <stddef.h>
#include <stdint.h>
#define AW_VTT_MAX_FILE (1024u*1024u)
#define AW_VTT_MAX_CUES 8192u
#define AW_VTT_MAX_TEXT 4096u
typedef struct { uint64_t start_ms, end_ms; char *text; } AwVttCue;
typedef struct { AwVttCue *cues; size_t count; } AwVtt;
/* Initialize to {0}. Parse replaces track only on success. 0=success, -1=invalid/limit/allocation. */
int aw_vtt_parse(AwVtt *track, const char *data, size_t len);
void aw_vtt_free(AwVtt *track);
/* Return number of active cues, fill up to capacity (borrowed pointers). End is exclusive.
   Uses absolute media time, not wall time; valid after seeks, pauses and resume. */
size_t aw_vtt_active(const AwVtt *track, uint64_t pos_ms, const AwVttCue **out, size_t capacity);
#endif
