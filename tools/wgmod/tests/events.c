/* Queue semantics, including overflow, interleaved aggregation and invalidated clicks. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
typedef unsigned int u32;
#include "modules/events/event_queue.h"
int main(void)
{
    eq_queue q = {0}; float a[3] = {1,2,3}, b[3] = {4,5,6};
    assert(eq_push(&q,EQ_DAMAGED,"Unit damaged: Leopard",a,1000,3000) == 1);
    u32 pressed = q.row[0].revision;
    assert(eq_push(&q,EQ_SUPPRESSED,"Unit suppressed: Leopard",a,1100,3000) == 1);
    assert(eq_push(&q,EQ_DAMAGED,"Unit damaged: Leopard",b,4000,3000) == 2);
    assert(q.count == 2 && q.row[0].count == 2 && q.row[0].time_ms == 4000);
    assert(q.row[0].located && !memcmp(q.row[0].position,b,12));
    assert(!eq_find(&q,pressed)); /* merge invalidates navigation captured by a mouse press */
    assert(q.row[1].kind == EQ_SUPPRESSED);
    pressed = q.row[1].revision;
    assert(eq_find(&q,pressed)); /* moving another row does not change this event */
    assert(eq_push(&q,EQ_DAMAGED,"Unit damaged: Leopard",0,4100,3000) == 2);
    assert(!q.row[0].located && q.row[0].position[0] == 0); /* do not inherit old coordinates */
    assert(eq_push(&q,EQ_DAMAGED,"Unit damaged: Leopard",a,7101,3000) == 1);
    assert(q.row[0].count == 1 && q.count == 3);
    assert(eq_push(&q,EQ_DAMAGED,"Unit damaged: Leopard",a,7101,0) == 1);
    assert(q.count == 4); /* merging disabled */
    for (u32 i = 0; i < 100; i++) {
        char text[64]; snprintf(text,sizeof text,"Unique event %u",i);
        eq_push(&q,i%EQ_KINDS,text,a,8000+i,3000);
        assert(q.count <= 20);
    }
    assert(q.count == 20 && !strcmp(q.row[0].text,"Unique event 99"));
    assert(!strcmp(q.row[19].text,"Unique event 80"));
    assert(!eq_find(&q,pressed));
    assert(eq_push(&q,(80%EQ_KINDS+1)%EQ_KINDS,"Unique event 80",b,8200,3000) == 1); /* different kind */
    char text[500]; memset(text,'x',sizeof text); text[499] = 0;
    eq_push(&q,EQ_BEACON,text,a,9000,3000); text[0] = 'z';
    assert(q.row[0].text[0] == 'x' && strlen(q.row[0].text) == EQ_TEXT-1);
    float bad[3] = {NAN,1,2}; eq_push(&q,EQ_BEACON,"NaN",bad,9000,3000);
    assert(!q.row[0].located);
    bad[0] = INFINITY; assert(!eq_position(bad));
    bad[0] = 0; assert(eq_position(bad));
    assert(!eq_push(&q,EQ_KINDS,"bad kind",a,0,3000));
    assert(!eq_push(&q,EQ_HALF,"",a,0,3000));
    eq_queue wrapped = {0};
    eq_push(&wrapped,EQ_DAMAGED,"wrap",a,~0u-10,3000);
    assert(eq_push(&wrapped,EQ_DAMAGED,"wrap",b,20,3000) == 2);
    assert(EQ_KINDS == 36);
    puts("events: bounded history, burst merging, latest location, text ownership and stale clicks pass");
}
