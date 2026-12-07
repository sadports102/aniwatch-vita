#ifndef BENCH_OPTIONS_H
#define BENCH_OPTIONS_H
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <ctype.h>
/* Optional one-line configuration: seconds and curl receive hint in KiB. */
static int bench_options_parse(const char *s,unsigned *seconds,unsigned *curl_kib){
    char *end; long a,b;
    errno=0;a=strtol(s,&end,10);if(errno||end==s||!isspace((unsigned char)*end))return 0;
    s=end;errno=0;b=strtol(s,&end,10);if(errno||end==s)return 0;
    while(isspace((unsigned char)*end))end++;
    if(*end||(a!=30&&a!=60)||(b!=16&&b!=64&&b!=128&&b!=256&&b!=512&&b!=1024))return 0;
    *seconds=(unsigned)a;*curl_kib=(unsigned)b;return 1;
}
static int bench_options_load(const char *path,unsigned *seconds,unsigned *curl_kib){
    *seconds=30;*curl_kib=256;
    FILE *f=fopen(path,"r");if(!f)return errno==ENOENT;
    char line[80];int ok=fgets(line,sizeof line,f)!=NULL&&fgetc(f)==EOF&&!ferror(f)&&bench_options_parse(line,seconds,curl_kib);
    fclose(f);return ok;
}
static int bench_native_size_valid(unsigned kib){return kib==16||kib==64||kib==128||kib==256||kib==512||kib==1024;}
#endif
