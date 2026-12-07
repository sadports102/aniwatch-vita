#ifndef AW_CODEC_STATS_H
#define AW_CODEC_STATS_H
#include <stdio.h>
#include "hd4910h/mp4_info.h"
static const char *aw_codec_reason(const MiInfo *i,int policy){
 if(policy!=MI_REJECT)return "admitted";
 if(!i->video[0]||!i->width||!i->height)return "unidentified";
 if(!strcmp(i->video,"hvc1")||!strcmp(i->video,"hev1"))return "hevc";
 if(strcmp(i->video,"avc1")&&strcmp(i->video,"avc3"))return "other_video_codec";
 if(!i->avcc||!i->sps)return "avc_headers_unverified";
 if(i->depth!=8||i->depth_c!=8)return "avc_bit_depth";
 if(strcmp(i->audio,"mp4a"))return "audio_codec_or_missing";
 if(i->width>1920||i->height>1080)return "resolution";
 if(i->sps_limits&&((i->width==1920&&i->height==1080&&i->refs>6)||(i->width==1280&&i->height==720&&i->refs>9)))return "reference_limit";
 return "other_avc_admission";
}
/* Local, bounded attempt journal; no URLs, tokens, titles or unique user IDs. */
static void aw_codec_record(const MiInfo *i,int policy){
 const char *path="ux0:data/aniwatch/logs/codec_stats.tsv";
 FILE *f=fopen(path,"a+");if(!f)return;
 if(fseek(f,0,SEEK_END)!=0){fclose(f);return;}long n=ftell(f);
 if(n<0){fclose(f);return;}
 if(n>=512*1024){fclose(f);const char *old="ux0:data/aniwatch/logs/codec_stats.old.tsv";remove(old);if(rename(path,old)!=0)return;f=fopen(path,"w");if(!f)return;n=0;}
 if(n==0)fputs("reason\tvideo\taudio\twidth\theight\tprofile\tlevel\tdepth\trefs\tpolicy\n",f);
 fprintf(f,"%s\t%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%d\n",aw_codec_reason(i,policy),i->video,i->audio,i->width,i->height,i->profile,i->level,i->depth,i->refs,policy);
 fclose(f);
}
#endif
