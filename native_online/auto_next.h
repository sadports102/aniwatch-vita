#ifndef AW_AUTO_NEXT_H
#define AW_AUTO_NEXT_H
#include <stdint.h>
/* Call only after the player reports inactive in the normal playback loop.
   Match the existing history-completion window, using rendered PTS rather
   than a clock that may reset on stop. Unknown duration is not completion. */
static inline int aw_auto_next_end(int success,int resuming,uint64_t pts,uint64_t duration){
    return success && !resuming && pts>0 && duration>0 && pts<=duration && duration-pts<=5000u;
}
#endif
