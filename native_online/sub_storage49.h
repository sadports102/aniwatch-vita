#ifndef AW_SUB_STORAGE49_H
#define AW_SUB_STORAGE49_H
/* New subtitle files are always copied, never overwrite existing tracks. */
static int aw49_read_local(const char *path,char **out,size_t *len){
 *out=NULL;*len=0;FILE *f=fopen(path,"rb");if(!f)return 0;char *b=malloc(AW_VTT_MAX_FILE+1);if(!b){fclose(f);return 0;}size_t n=fread(b,1,AW_VTT_MAX_FILE+1,f);int ok=!ferror(f)&&n>0&&n<=AW_VTT_MAX_FILE;fclose(f);if(!ok){free(b);return 0;}*out=b;*len=n;return 1;
}
/* SRT uses comma milliseconds. Only convert timing lines, not spoken text. */
static int aw49_parse_local(char **data,size_t *len,AwVtt *v){
 if(aw_vtt_parse(v,*data,*len)==0&&v->count)return 1;aw_vtt_free(v);
 size_t skip=*len>=3&&!memcmp(*data,"\xef\xbb\xbf",3)?3:0;size_t n=*len-skip;if(n>AW_VTT_MAX_FILE-9||memchr(*data,0,n))return 0;
 char *b=malloc(n+9);if(!b)return 0;memcpy(b,"WEBVTT\n\n",8);memcpy(b+8,*data+skip,n);b[n+8]=0;
 for(size_t i=8;i<n+8;){size_t end=i;while(end<n+8&&b[end]!='\n')end++;char hold=b[end];b[end]=0;
  if(strstr(b+i," --> ")&&i+12<=end&&b[i+2]==':'&&b[i+5]==':'&&b[i+8]==',')for(size_t j=i;j+4<=end;j++)if(b[j]==','&&j>=i+8&&b[j-3]==':'&&b[j+1]>='0'&&b[j+1]<='9'&&b[j+2]>='0'&&b[j+2]<='9'&&b[j+3]>='0'&&b[j+3]<='9')b[j]='.';
  b[end]=hold;i=end+1;
 }
 if(aw_vtt_parse(v,b,n+8)!=0||!v->count){aw_vtt_free(v);free(b);return 0;}free(*data);*data=b;*len=n+8;return 1;
}
static int aw49_write_new(const char *path,const char *data,size_t n){
 char tmp[AW49_PATH+16];int k=snprintf(tmp,sizeof tmp,"%s.part",path);if(k<0||k>=(int)sizeof tmp||aw49_state(path)!=0||aw49_state(tmp)!=0)return 0;
 FILE *f=fopen(tmp,"wb");if(!f)return 0;int ok=fwrite(data,1,n,f)==n;if(fclose(f))ok=0;
 if(!ok||aw49_state(path)!=0||sceIoRename(tmp,path)<0){remove(tmp);return 0;}return 1;
}
static void aw49_clean_field(char *s){for(;*s;s++)if((unsigned char)*s<32||*s==127)*s=' ';}
static int aw49_save_track(const char *video,const char *data,size_t len,const char *label,const char *code){
 char p[AW49_PATH],meta[AW49_PATH],suffix[32],l[64],c[64],line[140];
 for(int i=0;i<AW49_TRACKS;i++){aw49_suffix(suffix,i);if(!aw49_path(p,sizeof p,video,suffix))return -1;snprintf(suffix,sizeof suffix,".sub%02d.info",i+1);if(!aw49_path(meta,sizeof meta,video,suffix))return -1;
  if(aw49_state(p)!=0||aw49_state(meta)!=0)continue;
  snprintf(l,sizeof l,"%s",label);snprintf(c,sizeof c,"%s",code);aw49_clean_field(l);aw49_clean_field(c);int k=snprintf(line,sizeof line,"%s\t%s\n",l,c);if(k<0||k>=(int)sizeof line)return -1;
  if(!aw49_write_new(meta,line,(size_t)k))return -1;if(!aw49_write_new(p,data,len)){remove(meta);return -1;}return i;
 }return -1;
}
#define AW49_PREFS "ux0:data/aniwatch/system/offline_subtitles.txt"
static void aw49_pref_load(int *on,int *size,int *bg,int *low,int *offset,char *label,size_t cap){
 if(aw49_state(AW49_PREFS)==0&&aw49_state(AW49_PREFS ".bak")==1)sceIoRename(AW49_PREFS ".bak",AW49_PREFS);
 FILE *f=fopen(AW49_PREFS,"rb");if(!f)return;int a,b,c,d,e;char v[64];if(fscanf(f,"%d %d %d %d %d\n",&a,&b,&c,&d,&e)==5&&a>=0&&a<=1&&b>=0&&b<=2&&c>=0&&c<=1&&d>=0&&d<=1&&e>=-60000&&e<=60000){*on=a;*size=b;*bg=c;*low=d;*offset=e;if(fgets(v,sizeof v,f)){v[strcspn(v,"\r\n")]=0;snprintf(label,cap,"%s",v);}}fclose(f);
}
static int aw49_pref_save(int on,int size,int bg,int low,int offset,const char *label){
 const char *tmp=AW49_PREFS ".part",*bak=AW49_PREFS ".bak";char buf[160],l[64];snprintf(l,sizeof l,"%s",label);aw49_clean_field(l);int n=snprintf(buf,sizeof buf,"%d %d %d %d %d\n%s\n",on,size,bg,low,offset,l);
 if(n<0||n>=(int)sizeof buf||aw49_state(tmp)!=0||aw49_state(bak)!=0)return 0;
 FILE *f=fopen(tmp,"wb");if(!f)return 0;int ok=fwrite(buf,1,(size_t)n,f)==(size_t)n;if(fclose(f))ok=0;if(!ok){remove(tmp);return 0;}
 int old=aw49_state(AW49_PREFS);if(old<0||(old&&sceIoRename(AW49_PREFS,bak)<0)){remove(tmp);return 0;}
 if(sceIoRename(tmp,AW49_PREFS)<0){if(old)sceIoRename(bak,AW49_PREFS);remove(tmp);return 0;}if(old)remove(bak);return 1;
}
#endif
