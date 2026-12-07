/* Included by main.c after the legacy Fetch Info implementation. */
static unsigned char *dm_read_ca(size_t *n){
 *n=0;FILE *f=fopen(DM_CA,"rb");if(!f)return NULL;unsigned char *p=malloc(512*1024+1);if(p){*n=fread(p,1,512*1024+1,f);if(ferror(f)||!feof(f)||!*n||*n>512*1024){free(p);p=NULL;*n=0;}}fclose(f);return p;
}
/* Safe replacement: preserve old metadata/artwork when a rename fails. */
static int dm_replace(const char *part,const char *fin){
 char bak[700];if(snprintf(bak,sizeof bak,"%s.aw42.bak",fin)>=(int)sizeof bak)return 0;
 if(file_exists(bak)){if(!file_exists(fin)){if(sceIoRename(bak,fin)<0)return 0;}else if(sceIoRemove(bak)<0)return 0;}
 int old=file_exists(fin);if(old&&sceIoRename(fin,bak)<0)return 0;
 if(sceIoRename(part,fin)<0){if(old)sceIoRename(bak,fin);return 0;}if(old)sceIoRemove(bak);return 1;
}
static int dm_image(DMNet *net,const char *url,const char *path){
 if(!url[0])return 0;DMBody b;if(!dm_get(net,"art",url,NULL,NULL,&b))return 0;
 /* Only accept common image signatures; never overwrite a working cover with HTML. */
 const unsigned char *p=(unsigned char*)b.p;int jpg=b.n>=4&&p[0]==0xff&&p[1]==0xd8&&p[b.n-2]==0xff&&p[b.n-1]==0xd9;
 int png=b.n>=8&&!memcmp(p,"\x89PNG\r\n\x1a\n",8);int ok=0;
 if((jpg||png)&&!f_cancel){char part[700];if(snprintf(part,sizeof part,"%s.part",path)<(int)sizeof part){FILE *f=fopen(part,"wb");if(f){int wrote=fwrite(b.p,1,b.n,f)==b.n;int closed=fclose(f)==0;if(wrote&&closed&&!f_cancel)ok=dm_replace(part,path);if(!ok)sceIoRemove(part);}}}
 free(b.p);return ok;
}
static int fetch_direct_search(void){
 size_t ca_len;unsigned char *ca=dm_read_ca(&ca_len);if(!ca){snprintf(net_err,sizeof net_err,"Metadata CA unavailable");return 0;}
 DMNet net={ca,ca_len,&f_cancel,net_log,12L};DMItem *items=calloc(DM_MAX,sizeof *items);if(!items){free(ca);return 0;}
 const char *kind=fj_kind==K_MOVIE?"movie":"tv";const char *regional=dm_regional(fj_lang);
 const char *providers[4]={"kitsu",NULL,NULL,NULL};int pn=1;
 if(fj_mode==1){pn=0;if(regional)providers[pn++]=regional;providers[pn++]="kitsu";char token[1024];if(dm_token(token,sizeof token))providers[pn++]="tmdb";memset(token,0,sizeof token);if(pn<4)providers[pn++]="anilist";}
 int good=0;
 for(int k=0;k<pn&&!f_cancel&&f_nres<F_MAX;k++){
   int quota=pn==1?F_MAX:((F_MAX-f_nres)/(pn-k));if(quota<1)quota=1;
   int n=dm_request(&net,providers[k],fj_query,0,fj_lang,kind,items,quota);if(n<0)continue;good=1;
   for(int j=0;j<n&&f_nres<F_MAX;j++){DMItem *m=items+j;FRes *r=&fres[f_nres++];memset(r,0,sizeof *r);dm_copy(r->src,sizeof r->src,m->src);snprintf(r->id,sizeof r->id,"%d",m->id);dm_copy(r->type,sizeof r->type,m->type);if(m->year)snprintf(r->year,sizeof r->year,"%d",m->year);dm_copy(r->title,sizeof r->title,m->title);dm_copy(r->poster,sizeof r->poster,m->cover);}
 }
 free(items);if(!good||f_cancel){free(ca);snprintf(net_err,sizeof net_err,"Direct metadata unavailable; retry or use LEGACY");return 0;}
 SDL_AtomicSet(&f_listed,1);
 for(int i=0;i<f_nres&&!f_cancel;i++){char path[300];snprintf(path,sizeof path,TMP_DIR "/p%d.jpg",i);SDL_AtomicSet(&f_pready[i],dm_image(&net,fres[i].poster,path)?1:-1);}
 free(ca);return 1;
}
static void dm_info_line(FILE *f,const char *key,const char *value){if(!value||!*value)return;fprintf(f,"%s=",key);for(;*value;value++){unsigned char c=*value;fputc(c<32?' ':c,f);}fputc('\n',f);}
static int fetch_direct_apply(void){
 size_t ca_len;unsigned char *ca=dm_read_ca(&ca_len);if(!ca){snprintf(net_err,sizeof net_err,"Metadata CA unavailable");return 0;}DMNet net={ca,ca_len,&f_cancel,net_log,12L};
 DMItem m;char *end=NULL;long id=strtol(fj_id,&end,10);int ok=0;if(!end||*end||id<=0||id>INT_MAX)goto done;
 if(dm_request(&net,fj_src,NULL,(int)id,fj_lang,fj_kind==K_MOVIE?"movie":"tv",&m,1)!=1||f_cancel)goto done;
 char fin[600],part[620];snprintf(fin,sizeof fin,"%s/info.txt",fj_dir);snprintf(part,sizeof part,"%s.part",fin);FILE *f=fopen(part,"w");if(!f)goto done;
 dm_info_line(f,"title",m.title);/* Existing load_info reads 1200-byte lines and stores 1024-byte descriptions. */
 size_t len=strlen(m.synopsis);if(len>1000){len=1000;while(len&&((unsigned char)m.synopsis[len]&0xc0)==0x80)len--;m.synopsis[len]=0;}dm_info_line(f,"synopsis",m.synopsis);if(m.year){char y[16];snprintf(y,sizeof y,"%d",m.year);dm_info_line(f,"year",y);}dm_info_line(f,"genres",m.genres);dm_info_line(f,"rating",m.score);dm_info_line(f,"type",m.type);dm_info_line(f,"status",m.status);dm_info_line(f,"metadata_source",m.src);dm_info_line(f,"metadata_id",fj_id);dm_info_line(f,"metadata_language",fj_lang);
 int err=ferror(f);if(fclose(f)!=0)err=1;if(err||f_cancel||!dm_replace(part,fin)){sceIoRemove(part);goto done;}
 ok=1;if(!f_cancel){snprintf(fin,sizeof fin,"%s/cover.jpg",fj_dir);dm_image(&net,m.cover,fin);}if(!f_cancel){snprintf(fin,sizeof fin,"%s/banner.jpg",fj_dir);dm_image(&net,m.banner,fin);}
 done:free(ca);if(!ok)snprintf(net_err,sizeof net_err,"Could not save direct metadata");return ok;
}
static int fetch_do_search(void){return fj_mode==2?fetch_legacy_search():fetch_direct_search();}
static int fetch_do_apply(void){return fj_mode==2?fetch_legacy_apply():fetch_direct_apply();}
