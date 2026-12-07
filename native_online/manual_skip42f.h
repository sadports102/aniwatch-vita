#ifndef AW_MANUAL_SKIP42F_H
#define AW_MANUAL_SKIP42F_H
#include <limits.h>
#include <ctype.h>
#include <string.h>
/* 1 = direct MAL ID, 0 = title, -1 = malformed/empty. Episode override is explicit. */
static int aw42f_positive(const char **p,int *out){
 const char *s=*p;int v=0;if(*s<'0'||*s>'9')return 0;
 while(*s>='0'&&*s<='9'){int d=*s++-'0';if(v>(INT_MAX-d)/10)return 0;v=v*10+d;}
 if(!v)return 0;*p=s;*out=v;return 1;
}
static int aw42f_query(const char *s,int default_ep,int *mal,int *ep){
 *mal=0;*ep=default_ep;while(isspace((unsigned char)*s))s++;
 if(!*s)return -1;
 if(!((s[0]=='m'||s[0]=='M')&&(s[1]=='a'||s[1]=='A')&&(s[2]=='l'||s[2]=='L')&&s[3]==':'))return default_ep>0?0:-1;
 s+=4;if(!aw42f_positive(&s,mal))return -1;
 if(*s==':'){s++;if(!aw42f_positive(&s,ep))return -1;}
 while(isspace((unsigned char)*s))s++;
 return !*s&&*ep>0?1:-1;
}
#endif
