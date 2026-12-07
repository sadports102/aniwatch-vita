#include <assert.h>
#include "stage35e_auto_next.h"
int main(void){
    assert(aw_auto_next_end(1,0,1199800,1200000));
    assert(aw_auto_next_end(1,0,1195000,1200000));
    assert(!aw_auto_next_end(1,0,1194999,1200000));
    assert(!aw_auto_next_end(0,0,1199800,1200000));
    assert(!aw_auto_next_end(1,1,1199800,1200000));
    assert(!aw_auto_next_end(1,0,0,1200000));
    assert(!aw_auto_next_end(1,0,100,0));
    assert(!aw_auto_next_end(1,0,1200001,1200000));
    return 0;
}
