/* The whole selection and the picked part of it. Pure: ids and flags only, tested in tests/selection.c.
 *
 * Every frame the game's selection is compared with the part last handed to it. Unchanged, it is still ours. Anything
 * else the player selected on the battlefield: a new whole. Except units missing because they died or were loaded, which
 * leave the whole; and units added to a picked part (Shift), which join it, unless a control group was recalled. */
#ifndef WGMOD_SELECTION_TRACK_H
#define WGMOD_SELECTION_TRACK_H

#define SL_UNITS   256
#define SL_WAIT_MS 1000              /* longest a handed over part may take to become the game's selection */

typedef struct { u32 id; int on; } sl_unit;
typedef struct {
    sl_unit unit[SL_UNITS];           /* the whole, and which are picked */
    u32 n;
    u32 sent[SL_UNITS], sent_n;       /* the game's selection while it is ours, sorted */
    u32 before[SL_UNITS], before_n;   /* what it was when that was handed over at wait (0: it has arrived) */
    u32 wait;
} sl_track;
enum { SL_KEPT, SL_CHANGED, SL_NEW };

static void sl_sort(u32 *id, u32 n)
{
    for (u32 i = 1; i < n; i++) {
        u32 v = id[i], j = i;
        for (; j && id[j-1] > v; j--) id[j] = id[j-1];
        id[j] = v;
    }
}
static int sl_has(const u32 *id, u32 n, u32 v) { for (u32 i = 0; i < n; i++) if (id[i] == v) return 1; return 0; }
static int sl_same(const u32 *a, u32 na, const u32 *b, u32 nb) { return na == nb && !memcmp(a,b,na*4); }

/* The picked units become what the game gets: t->sent. now: its selection at the moment, sorted. 0: nothing is picked. */
static int sl_track_send(sl_track *t, const u32 *now, u32 n, u32 tick)
{
    u32 k = 0;
    for (u32 i = 0; i < t->n; i++) k += t->unit[i].on != 0;
    if (!k) return 0;
    k = 0;
    for (u32 i = 0; i < t->n; i++) if (t->unit[i].on) t->sent[k++] = t->unit[i].id;
    t->sent_n = k;
    sl_sort(t->sent,k);
    memcpy(t->before,now,n*4); t->before_n = n;
    t->wait = tick | 1;
    return 1;
}

/* now: the game's selection, sorted. alive: whether a unit can be selected. group: whether these units are just a
 * control group. Returns what became of the whole. */
static int sl_track_follow(sl_track *t, const u32 *now, u32 n, int (*alive)(const void *, u32),
                           int (*group)(const void *, const u32 *, u32), const void *game, u32 tick)
{
    u32 keep = 0;
    int partial = 0, result = SL_KEPT;
    for (u32 i = 0; i < t->n; i++) {
        if (!alive(game,t->unit[i].id)) { result = SL_CHANGED; continue; }
        partial |= !t->unit[i].on;
        t->unit[keep++] = t->unit[i];
    }
    t->n = keep;
    if (sl_same(now,n,t->sent,t->sent_n)) { t->wait = 0; return result; }
    if (t->wait) {
        if (tick-t->wait+1 < SL_WAIT_MS && sl_same(now,n,t->before,t->before_n)) return result;
        t->wait = 0;
    }
    int ours = 1, more = partial && n > t->sent_n && t->sent_n;
    for (u32 i = 0; i < n && ours; i++) ours = sl_has(t->sent,t->sent_n,now[i]);
    for (u32 i = 0; i < t->sent_n; i++) {
        int in = sl_has(now,n,t->sent[i]);
        if (!in) more = 0;
        if (!in && ours && alive(game,t->sent[i])) ours = 0;
    }
    if (more && group(game,now,n)) more = 0;
    memcpy(t->sent,now,n*4); t->sent_n = n;
    if (ours && t->n) return result;
    if (!more) t->n = 0;
    for (u32 i = 0; i < t->n; i++) t->unit[i].on = sl_has(now,n,t->unit[i].id);
    for (u32 i = 0; i < n; i++) {
        u32 k = 0;
        while (k < t->n && t->unit[k].id != now[i]) k++;
        if (k == t->n && t->n < SL_UNITS) { t->unit[k].id = now[i]; t->unit[k].on = 1; t->n++; }
    }
    return more ? SL_CHANGED : SL_NEW;
}

#endif
