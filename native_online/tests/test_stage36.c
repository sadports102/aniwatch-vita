#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../detail_nav.h"
#include "../online_history.h"
int main(void){
 int heights[]={1080,720,480,360};
 assert(aw_quality_pick(heights,4,1080)==1080);
 assert(aw_quality_pick(heights,4,720)==720);
 assert(aw_quality_step(heights,4,1080,-1)==360);
 assert(aw_quality_step(heights,4,360,1)==1080);
 AwHistory h={0}; h.id=1;h.episode=1;h.page=1;h.height=1080;h.position=50000;h.duration=1440000;
 strcpy(h.title,"test"); assert(aw_history_valid(&h));
 AwHistoryFile f={.magic=0x41574831u};
 assert(aw_history_put(&f,&h));assert(f.count==1);
 assert(aw_history_resume(&f.rows[0],1440000)==50000);
 h.height=2160;assert(!aw_history_valid(&h));
 puts("PASS: four resolution navigation and 1080p resume history");
}
