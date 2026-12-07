#ifndef AW_SKIP42B_NET_H
#define AW_SKIP42B_NET_H
#include "skip42b.h"
#include "direct_metadata.h"
static int aw42b_mal(DMNet *net,int kitsu){
 if(kitsu<=0)return 0;char url[160];snprintf(url,sizeof url,"https://kitsu.io/api/edge/anime/%d/mappings?page%%5Blimit%%5D=20",kitsu);DMBody b;
 if(!dm_get(net,"kitsu",url,NULL,NULL,&b))return 0;int mal=aw42b_mapping(b.p);free(b.p);return mal;
}
static int aw42b_request(DMNet *net,int mal,int episode,uint64_t duration,AwSkip42b *out){
 memset(out,0,sizeof *out);if(mal<=0||episode<=0||duration>86400000)return 0;char url[256];
 snprintf(url,sizeof url,"https://api.aniskip.com/v2/skip-times/%d/%d?types=op&types=ed&episodeLength=%llu.%03llu",mal,episode,(unsigned long long)(duration/1000),(unsigned long long)(duration%1000));DMBody b;
 if(!dm_get(net,"aniskip",url,NULL,NULL,&b))return 0;int n=aw42b_parse(b.p,out);free(b.p);return n;
}
#endif
