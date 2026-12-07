#ifndef AW_RESUME_SEEK_H
#define AW_RESUME_SEEK_H
#include <stdint.h>
/* Keep the original manual seek tolerance. Resume can land on a later
   random-access point, as observed at target 600500 / PTS 604166. */
static inline int aw_seek_frame_acceptable(uint64_t target,uint64_t pts,int resuming){
    if(pts>=target)return pts-target<=(resuming?5000u:3000u);
    return target-pts<=3000u;
}
#endif
