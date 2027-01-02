/* Admission and state replacement policies, independent of the native ABI. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
#include "modules/events/event_queue.h"
#include "modules/events/event_policy.h"
#include "lib/score.h"
static void hit_checks(void)
{
    static ep_policy p;
    assert(!ep_add(&p,1,0,6000,1,100,2,200,1));
    assert(!ep_add(&p,2,1000,6000,1,100,2,200,1)); /* per unit */
    assert(ep_add(&p,1,6000,6000,1,100,2,200,1) == 3); /* inclusive boundary */
    assert(!ep_add(&p,1,6001,6000,.5f,10,2,200,1)); /* consumed */
    assert(!ep_add(&p,2,7001,6000,1,100,2,200,1)); /* expired */
    assert(!ep_add(&p,3,0,6000,.5f,50,2,200,1));
    assert(!ep_add(&p,3,5000,6000,1,100,2,200,1));
    assert(!ep_add(&p,3,6001,6000,.5f,50,2,200,1));
    assert(ep_add(&p,3,7000,6000,.5f,50,2,200,1) == 3); /* rolling, not fixed buckets */
    assert(!ep_add(&p,4,0,6000,1,100,2,200,1));
    assert(!ep_add(&p,4,1,6000,4,400,2,200,0)); /* on-screen clears totals */
    assert(!ep_add(&p,4,2,6000,1,100,2,200,1));
    assert(ep_add(&p,4,3,6000,1,0,2,200,1) == 1);
    assert(ep_add(&p,4,4,6000,0,100,2,200,1) == 2); /* independent totals */
    assert(!ep_add(&p,5,0,6000,-3,NAN,0,0,1));
    assert(ep_add(&p,5,1,6000,.1f,.1f,0,0,1) == 3);
    memset(&p,0,sizeof p);
    for (u32 i = 0; i < EP_HITS+10; i++) assert(!ep_add(&p,1,i,6000,.01f,1,2,200,1));
    ep_unit *u = ep_slot(&p,1,100,6000); assert(u->count == EP_HITS);
    for (u32 i = 2; i < EP_UNITS+10; i++) ep_add(&p,i,100,6000,.1f,1,2,200,1);
    /* Preserve a colliding unit after an earlier slot in its probe chain expires. */
    memset(&p,0,sizeof p);
    ep_add(&p,1,0,6000,.1f,0,2,200,1);
    ep_add(&p,1+EP_UNITS,5000,6000,1,100,2,200,1);
    assert(ep_add(&p,1+EP_UNITS,7000,6000,1,100,2,200,1) == 3);
    memset(&p,0,sizeof p);
    assert(!ep_add(&p,1,~0u-100,6000,1,100,2,200,1));
    assert(ep_add(&p,1,50,6000,1,100,2,200,1) == 3);
}
static void screen_checks(void)
{
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}, p[3] = {0,0,.5f};
    assert(ep_on_screen(m,p));
    p[0] = 1; assert(ep_on_screen(m,p));
    p[0] = 1.01f; assert(!ep_on_screen(m,p));
    p[0] = 0; p[1] = -2; assert(!ep_on_screen(m,p));
    p[1] = 0; p[2] = -1; assert(ep_on_screen(m,p));
    p[2] = -1.01f; assert(!ep_on_screen(m,p));
    p[2] = 2; assert(!ep_on_screen(m,p));
    m[15] = -1; assert(!ep_on_screen(m,p));
    /* Perspective and translation, rather than just identity projections. */
    m[15] = 1; m[11] = 1; p[0] = 2; p[2] = 2;
    assert(ep_on_screen(m,p)); /* w = 3 */
    m[12] = 2; assert(!ep_on_screen(m,p));
}
static void state_checks(void)
{
    static const u32 pairs[][2] = {{EQ_OBJECTIVE_SECURED,EQ_OBJECTIVE_LOST},{EQ_FOB_CAPTURED,EQ_FOB_LOST},
        {EQ_SUPPLY_CAPTURED,EQ_SUPPLY_LOST},{EQ_BOAT_CAPTURED,EQ_BOAT_LOST},
        {EQ_AIR_SECURED,EQ_AIR_LOST},{EQ_NAVAL_SECURED,EQ_NAVAL_LOST},{EQ_SPAWN_SECURED,EQ_SPAWN_LOST},
        {EQ_OBJECTIVE_CONTESTED,EQ_OBJECTIVE_SECURED},{EQ_OBJECTIVE_LOST_ENEMY,EQ_OBJECTIVE_CONTESTED},
        {EQ_SPAWN_ENEMY,EQ_SPAWN_LOST_ENEMY}};
    for (u32 i = 0; i < sizeof pairs/sizeof pairs[0]; i++) {
        eq_queue q = {0}; float pos[3] = {1,2,3};
        eq_push_subject(&q,pairs[i][0],"secured",pos,1000,15000,42);
        u32 stale = q.row[0].revision;
        eq_push_subject(&q,pairs[i][1],"lost",0,16000,15000,42);
        assert(q.count == 1 && q.row[0].kind == pairs[i][1] && q.row[0].count == 1);
        assert(!q.row[0].located && !eq_find(&q,stale));
        assert(eq_push_subject(&q,pairs[i][0],"secured",pos,17000,15000,42) == 1);
        assert(q.count == 1 && q.row[0].count == 1);
        assert(eq_push_subject(&q,pairs[i][0],"secured",pos,18000,15000,42) == 2);
        assert(q.row[0].count == 2);
        eq_push_subject(&q,pairs[i][0],"secured",pos,18001,15000,43);
        assert(q.count == 2); /* same name, different ID */
        eq_push_subject(&q,pairs[i][1],"lost",pos,33002,15000,42);
        assert(q.count == 3); /* outside window */
        eq_push_subject(&q,pairs[i][0],"secured",pos,33003,0,42);
        assert(q.count == 4); /* disabled */
    }
    eq_queue q = {0};
    eq_push_subject(&q,EQ_OBJECTIVE_SECURED,"secured",0,0,15000,1);
    eq_push_subject(&q,EQ_AIR_SECURED,"air",0,1,15000,1);
    eq_push_subject(&q,EQ_OBJECTIVE_ENEMY,"enemy",0,2,15000,1);
    assert(q.count == 2 && q.row[0].kind == EQ_OBJECTIVE_ENEMY && q.row[1].kind == EQ_AIR_SECURED);
}
static void score_checks(void)
{
    /* A draw until the leader is ahead by the margin, either way round; scores count as at least 1. */
    assert(score_state(0,0,.1f) == SCORE_DRAW && score_state(1,0,.1f) == SCORE_DRAW);
    assert(score_state(109,100,.1f) == SCORE_DRAW && score_state(100,109,.1f) == SCORE_DRAW);
    assert(score_state(110,100,.1f) == SCORE_AHEAD && score_state(100,110,.1f) == SCORE_BEHIND);
    assert(score_state(2,0,.1f) == SCORE_AHEAD && score_state(0,500,.1f) == SCORE_BEHIND);
    ep_score s = {0};
    int was = -1;
    assert(!ep_score_step(&s,SCORE_DRAW,1,0,60000,&was) && !ep_score_step(&s,SCORE_DRAW,1,500000,60000,&was));
    assert(!ep_score_step(&s,SCORE_AHEAD,1,600000,60000,&was) && !ep_score_step(&s,SCORE_AHEAD,1,659999,60000,&was));
    assert(ep_score_step(&s,SCORE_AHEAD,1,660000,60000,&was) && was == SCORE_DRAW);
    assert(!ep_score_step(&s,SCORE_AHEAD,1,900000,60000,&was)); /* reported once */
    /* A change that does not hold restarts the minute, however often it recurs. */
    for (u32 t = 1000000; t < 1600000; t += 100000) {
        assert(!ep_score_step(&s,SCORE_DRAW,1,t,60000,&was));
        assert(!ep_score_step(&s,SCORE_AHEAD,1,t+59000,60000,&was));
    }
    assert(!ep_score_step(&s,SCORE_DRAW,1,1700000,60000,&was));
    assert(!ep_score_step(&s,SCORE_BEHIND,1,1730000,60000,&was)); /* a different state restarts it too */
    assert(!ep_score_step(&s,SCORE_BEHIND,1,1789999,60000,&was));
    assert(ep_score_step(&s,SCORE_BEHIND,1,1790000,60000,&was) && was == SCORE_AHEAD && s.reported == SCORE_BEHIND);
    /* Closed until either side has a quarter of its limit; without a limit there is nothing to wait for. */
    const int limit[2] = {6000,6000}, none[2] = {0,0}, one[2] = {0,2000};
    const int early[2] = {1499,1000}, first[2] = {1500,0}, second[2] = {0,1500}, start[2] = {0,0};
    assert(!score_open(start,limit) && !score_open(early,limit));
    assert(score_open(first,limit) && score_open(second,limit));
    assert(score_open(start,none) && score_open(second,one) && !score_open(first,one));
    /* While closed nothing is reported, but the time counts: a lead held long enough is reported as it opens. */
    ep_score c = {0};
    assert(!ep_score_step(&c,SCORE_AHEAD,0,1000,60000,&was) && !ep_score_step(&c,SCORE_AHEAD,0,500000,60000,&was));
    assert(c.reported == SCORE_DRAW && ep_score_step(&c,SCORE_AHEAD,1,500001,60000,&was) && was == SCORE_DRAW);
    ep_score d = {0};
    assert(!ep_score_step(&d,SCORE_AHEAD,0,1000,60000,&was) && !ep_score_step(&d,SCORE_AHEAD,1,60999,60000,&was));
    assert(ep_score_step(&d,SCORE_AHEAD,1,61000,60000,&was));
}
int main(void)
{
    score_checks();
    hit_checks(); screen_checks(); state_checks();
    puts("event policy: rolling per-unit thresholds, consumed totals, screen projection, latest states and debounced score margin pass");
}
