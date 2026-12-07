#ifndef NATIVE_BENCH_H
#define NATIVE_BENCH_H
#include <psp2/net/http.h>
#include <psp2/libssl.h>
/* Standalone native HTTPS benchmark. Uses firmware trust store, never disables
   verification. One GET per launch, no redirects/retries or media writes. */
static int native_benchmark(SDL_Renderer *ren){
    unsigned kib=0; char line[64], extra;
    FILE *f=fopen(NATIVE_BENCH_FILE,"r");
    if(!f)return 0;
    int parsed=fgets(line,sizeof line,f)&&sscanf(line,"%u %c",&kib,&extra)==1&&fgetc(f)==EOF;
    fclose(f);
    if(!parsed||!bench_native_size_valid(kib)){
        logmsg("NATIVE BENCH config must be 16, 64, 128, 256, 512 or 1024");return 0;
    }
    if(load_url_path(URL_FILE,0)<0){logmsg("NATIVE BENCH requires direct_mp4_url.txt");return 0;}
    unsigned seconds,curl_kib;
    if(!bench_options_load(BENCH_OPTIONS_FILE,&seconds,&curl_kib)){logmsg("BENCH options invalid; expected 30 or 60, then curl buffer KiB");return 0;}
    unsigned cap=kib*1024u; unsigned char *buf=malloc(cap),prefix[8];
    if(!buf){logmsg("NATIVE BENCH allocation failed");return 0;}
    int ssl=0,http_init=0,tpl=-1,conn=-1,req=-1,rc=0,status=0,ok=0,eof=0,deadline=0;
    unsigned prefix_n=0, reads=0,min_read=cap,max_read=0;uint64_t bytes=0;
    Uint32 start=0,first=0,elapsed=0; const char *stage="load SSL";
    logmsg("NATIVE BENCH start read_KiB=%u window_ms=%u HTTP/1.1 GET no Range no AvPlayer no media writes; firmware CA verification",kib,seconds*1000u);
    rc=sceSysmoduleLoadModule(SCE_SYSMODULE_SSL);if(rc<0)goto out;
    stage="load HTTP";rc=sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP);if(rc<0)goto out;
    stage="SSL init";rc=sceSslInit(1024*1024);if(rc<0)goto out;ssl=1;
    stage="HTTP init";rc=sceHttpInit(1024*1024);if(rc<0)goto out;http_init=1;
    stage="TLS verify";rc=sceHttpsEnableOption(SCE_HTTPS_FLAG_SERVER_VERIFY|SCE_HTTPS_FLAG_CN_CHECK|SCE_HTTPS_FLAG_NOT_AFTER_CHECK|SCE_HTTPS_FLAG_NOT_BEFORE_CHECK|SCE_HTTPS_FLAG_KNOWN_CA_CHECK);if(rc<0)goto out;
    stage="template";tpl=sceHttpCreateTemplate("Vita MP4 benchmark",SCE_HTTP_VERSION_1_1,0);if(tpl<0){rc=tpl;goto out;}
#define NATIVE_CHECK(s,expr) do{stage=(s);rc=(expr);if(rc<0)goto out;}while(0)
    NATIVE_CHECK("redirect off",sceHttpSetAutoRedirect(tpl,0));
    NATIVE_CHECK("auth off",sceHttpSetAuthEnabled(tpl,0));
    NATIVE_CHECK("resolve timeout",sceHttpSetResolveTimeOut(tpl,3000000));
    /* Firmware rejects zero DNS resolver retries. Leave its default intact.
       This does not add application-level HTTP retries. */
    logmsg("NATIVE BENCH DNS retry policy=firmware default; one HTTP GET");
    NATIVE_CHECK("connect timeout",sceHttpSetConnectTimeOut(tpl,5000000));
    NATIVE_CHECK("send timeout",sceHttpSetSendTimeOut(tpl,5000000));
    NATIVE_CHECK("receive timeout",sceHttpSetRecvTimeOut(tpl,5000000));
    start=SDL_GetTicks();ContinuousDisplay d={ren,start,start,0,seconds};
    stage="connection";conn=sceHttpCreateConnectionWithURL(tpl,url,0);if(conn<0){rc=conn;goto out;}
    stage="request";req=sceHttpCreateRequestWithURL(conn,SCE_HTTP_METHOD_GET,url,0);if(req<0){rc=req;goto out;}
    NATIVE_CHECK("identity header",sceHttpAddRequestHeader(req,"Accept-Encoding","identity",SCE_HTTP_HEADER_OVERWRITE));
    NATIVE_CHECK("send",sceHttpSendRequest(req,NULL,0));
    NATIVE_CHECK("status",sceHttpGetStatusCode(req,&status));
    logmsg("NATIVE BENCH HTTP=%d",status);
    if(status!=200){stage="non-200 response (no retry or redirect)";goto out;}
    while(SDL_GetTicks()-start<seconds*1000u){
        stage="read";rc=sceHttpReadData(req,buf,cap);
        if(rc<0)goto out;
        if(rc==0){eof=1;break;}
        if((unsigned)rc>cap){stage="invalid read count";goto out;}
        if(!reads)first=SDL_GetTicks()-start;
        reads++;if((unsigned)rc<min_read)min_read=(unsigned)rc;if((unsigned)rc>max_read)max_read=(unsigned)rc;
        unsigned take=8-prefix_n;if(take>(unsigned)rc)take=(unsigned)rc;
        memcpy(prefix+prefix_n,buf,take);prefix_n+=take;
        if(prefix_n==8&&memcmp(prefix+4,"ftyp",4)){stage="invalid MP4 prefix";goto out;}
        bytes+=(unsigned)rc;continuous_display(&d,bytes);
    }
    deadline=!eof;ok=prefix_n==8&&memcmp(prefix+4,"ftyp",4)==0;
    stage=ok?(eof?"EOF":"measurement deadline"):"incomplete MP4 prefix";
out:
    if(start)elapsed=SDL_GetTicks()-start;
    logmsg("NATIVE BENCH result %s stage=%s rc=%08x HTTP=%d read_KiB=%u bytes=%llu elapsed_ms=%u first_read_ms=%u",ok?"PASS":"FAIL",stage,(unsigned)rc,status,kib,(unsigned long long)bytes,(unsigned)elapsed,(unsigned)first);
    logmsg("NATIVE BENCH average_KiB/s=%.1f reads=%u min_read=%u max_read=%u mean_read=%.1f deadline=%d",elapsed?(double)bytes*1000/1024/elapsed:0,reads,reads?min_read:0,max_read,reads?(double)bytes/reads:0,deadline);
    if(!ok&&req>=0&&status==0){int err=0;unsigned detail=0;int e=sceHttpsGetSslError(req,&err,&detail);logmsg("NATIVE BENCH SSL diagnostic rc=%08x error=%08x detail=%08x",(unsigned)e,(unsigned)err,detail);}
    if(status==429||status==503)logmsg("NATIVE BENCH rate limited/unavailable; stop, no retry");
    if(req>=0)sceHttpDeleteRequest(req);
    if(conn>=0)sceHttpDeleteConnection(conn);
    if(tpl>=0)sceHttpDeleteTemplate(tpl);
    if(http_init)sceHttpTerm();
    if(ssl)sceSslTerm();
    free(buf);return ok;
#undef NATIVE_CHECK
}
#endif
