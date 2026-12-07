#include "webvtt.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){AwVtt t={0}; const AwVttCue *c[4];
const char *s="\xef\xbb\xbfWEBVTT\r\n\r\nNOTE ignore\r\nignored\r\n\r\nID1\r\n00:01.000 --> 00:03.500 align:center\r\n<i>Hello</i> &amp; goodbye\r\nSecond line\r\n\r\n00:00:02.000 --> 00:00:04.000\r\nOverlap\r\n\r\n00:01:00.000 --> 00:01:01.000\r\nLater\r\n";
assert(!aw_vtt_parse(&t,s,strlen(s)));assert(t.count==3);assert(!aw_vtt_active(&t,999,c,4));assert(aw_vtt_active(&t,1000,c,4)==1);assert(!strcmp(c[0]->text,"Hello & goodbye\nSecond line"));assert(aw_vtt_active(&t,2000,c,4)==2);assert(aw_vtt_active(&t,3500,c,4)==1);assert(!strcmp(c[0]->text,"Overlap"));assert(!aw_vtt_active(&t,4000,c,4));assert(aw_vtt_active(&t,60500,c,4)==1);assert(!strcmp(c[0]->text,"Later"));assert(aw_vtt_active(&t,1500,c,4)==1);assert(aw_vtt_parse(&t,"invalid",7)==-1&&t.count==3);aw_vtt_free(&t);assert(!t.count&&!t.cues);puts("WebVTT parser tests PASS");}
