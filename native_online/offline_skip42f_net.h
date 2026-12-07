#ifndef AW_OFFLINE_SKIP42F_NET_H
#define AW_OFFLINE_SKIP42F_NET_H
#include "skip42b.h"
#include "direct_metadata.h"
/* Private offline helpers: independent of online episode matching. */
static int aw42f_net_mapping(const char *body,const char *wanted){
 CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);if(!t)return 0;CatJson j;int id=0;
 if(cat_parse(&j,body,t)){
  int a=cat_key(&j,0,"data");if(a<0||j.t[a].kind!='[')goto done;
  /* Refuse incomplete pages, even when the current page has one MAL ID. */
  int next=cat_key(&j,cat_key(&j,0,"links"),"next");if(next>=0&&j.t[next].kind!='n')goto done;
  for(int i=a+1;i<j.t[a].next;i=j.t[i].next){int attr=cat_key(&j,i,"attributes");char site[64];cat_field(&j,attr,"externalSite",site,sizeof site);if(strcmp(site,wanted))continue;
   int v=cat_key(&j,attr,"externalId");int m=cat_kitsu_id(&j,v);if(!m)m=cat_int(&j,v);if(!m||(id&&id!=m)){id=0;goto done;}id=m;
  }
 }
 done:free(t);return id;
}
static int aw42f_net_query_unique(const char *const *queries,int i){
 if(!queries[i]||!queries[i][0])return 0;
 for(int k=0;k<i;k++)if(queries[k]&&!strcmp(queries[k],queries[i]))return 0;
 return 1;
}
static int aw42f_net_anilist_mal(const char *body,int id){
 CatTok *t=malloc(sizeof *t*CAT_TOK_MAX);if(!t)return 0;CatJson j;int mal=0;
 if(cat_parse(&j,body,t)){int m=cat_key(&j,cat_key(&j,0,"data"),"Media");char type[24];cat_field(&j,m,"type",type,sizeof type);if(cat_int(&j,cat_key(&j,m,"id"))==id&&!strcmp(type,"ANIME"))mal=cat_int(&j,cat_key(&j,m,"idMal"));}
 free(t);return mal;
}
static int aw42f_net_request(DMNet *net,int mal,int episode,uint64_t duration,AwSkip42b *out){
 memset(out,0,sizeof *out);if(mal<=0||episode<=0||duration>86400000)return 0;char url[256];
 snprintf(url,sizeof url,"https://api.aniskip.com/v2/skip-times/%d/%d?types=op&types=ed&episodeLength=%llu.%03llu",mal,episode,(unsigned long long)(duration/1000),(unsigned long long)(duration%1000));DMBody b;
 if(!dm_get(net,"aniskip",url,NULL,NULL,&b)){if(net->log)net->log("ANISKIP request failed mal=%d episode=%d",mal,episode);return 0;}int n=aw42b_parse(b.p,out);free(b.p);if(net->log)net->log("ANISKIP response mal=%d episode=%d valid_rows=%d",mal,episode,n);return n;
}
/* Positive ID = unique exact year/title. -2 = ambiguous, -1 = request failed, 0 = no match. */
static int aw42f_net_unique_metadata(const CatAnime *a,const DMItem *m,int n){
 if(n<0)return -1;if(!a->year)return 0;int hit=0;
 for(int i=0;i<n;i++)if(m[i].id>0&&dm_match(a,m+i,1)==0){if(hit&&hit!=m[i].id)return -2;hit=m[i].id;}
 return hit;
}
/* One direct lookup for explicitly selected AniList metadata. */
static int aw42f_net_mal_from_al(DMNet *net,int id){
 if(id<=0)return 0;char body[320];snprintf(body,sizeof body,"{\"query\":\"query($id:Int){Media(id:$id,type:ANIME){id idMal type}}\",\"variables\":{\"id\":%d}}",id);DMBody b;
 if(!dm_get(net,"anilist","https://graphql.anilist.co",body,NULL,&b))return 0;
 int mal=aw42f_net_anilist_mal(b.p,id);free(b.p);return mal;
}
static int aw42f_net_ids(DMNet *net,int kitsu,int *mal,int *al){
 *mal=*al=0;if(kitsu<=0)return 0;char url[160];snprintf(url,sizeof url,"https://kitsu.io/api/edge/anime/%d/mappings?page%%5Blimit%%5D=20",kitsu);DMBody b;
 if(!dm_get(net,"kitsu",url,NULL,NULL,&b))return 0;
 *mal=aw42f_net_mapping(b.p,"myanimelist/anime");*al=aw42f_net_mapping(b.p,"anilist/anime");free(b.p);return *mal||*al;
}
static int aw42f_net_mal_from_kitsu(DMNet *net,int kitsu){
 int mal=0,al=0;if(!aw42f_net_ids(net,kitsu,&mal,&al))return 0;
 if(!mal&&al)mal=aw42f_net_mal_from_al(net,al);
 if(net->log)net->log("ANISKIP mapping kitsu=%d anilist=%d mal=%d",kitsu,al,mal);
 return mal;
}
#endif
