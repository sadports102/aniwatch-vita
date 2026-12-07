#ifndef AW_FRAME_UPLOAD_H
#define AW_FRAME_UPLOAD_H
#include <stddef.h>
static inline size_t aw_frame_upload_size(int w,int h,int pitch,int planar){
    if(w<=0||h<=0||w>1920||h>1088)return 0;
    if(planar){if((w&15)||(h&1)||pitch!=w)return 0;return (size_t)w*h*3/2;}
    if((w&7)||pitch!=w*4)return 0;
    return (size_t)w*h*4;
}
#endif
