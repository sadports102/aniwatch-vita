#ifndef AW_ONLINE_PARSE_H
#define AW_ONLINE_PARSE_H
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#define AW_SEARCH_MAX 20
#define AW_EP_MAX 2048
typedef struct { char id[24]; char title[192]; } AwSearch;
typedef struct { char number[24]; } AwEpisode;
static int aw_numeric(const char *s, int decimal) {
    size_t n=strlen(s); if(!n || n>=24 || s[0]<'0'||s[0]>'9') return 0;
    int dot=0;
    for(size_t i=0;i<n;i++) {
        if(s[i]>='0'&&s[i]<='9') continue;
        if(decimal && !dot && s[i]=='.' && i+1<n) {dot=1;continue;}
        return 0;
    }
    return 1;
}
/* In-place parsing of the Stage 2 text protocol. Malformed records are skipped. */
static int aw_search_parse(char *body, AwSearch *out) {
    int n=0;
    for(char *line=body;line && *line && n<AW_SEARCH_MAX;) {
        char *next=strchr(line,'\n');if(next)*next++=0;
        line[strcspn(line,"\r")]=0;
        char *tab=strchr(line,'\t');
        if(tab){*tab++=0;if(aw_numeric(line,0)&&*tab&&!strchr(tab,'\t')&&strlen(tab)<sizeof out[n].title){
            snprintf(out[n].id,sizeof out[n].id,"%s",line);snprintf(out[n].title,sizeof out[n].title,"%s",tab);n++;
        }}
        line=next;
    }
    return n;
}
static int aw_episode_parse(char *body, AwEpisode *out) {
    int n=0;
    for(char *line=body;line && *line && n<AW_EP_MAX;) {
        char *next=strchr(line,'\n');if(next)*next++=0;
        line[strcspn(line,"\r")]=0;
        if(aw_numeric(line,1)){snprintf(out[n].number,sizeof out[n].number,"%s",line);n++;}
        line=next;
    }
    return n;
}
#endif
