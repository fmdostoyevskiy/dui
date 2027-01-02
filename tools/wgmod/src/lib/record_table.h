/* Values the sim thread copies out for the UI thread, one record per game object.
 *
 * The sim changes and frees its objects while the UI draws, and no pointer check on the UI side can close that
 * window. So a sim-side hook copies the few values wanted into a record here, and the UI reads only the copy. Keys and
 * aliases are addresses that are compared, never dereferenced.
 *
 * A record is found by its key (record_get), or by one of up to three aliases (record_find). Aliases are for native
 * UI/sim bridges: the UI knows a unit or team by the proxy module it reads, which is one of the bridge's buffers at
 * +18 / +1C / +20 (UI copy, sim, swap). Those rotate but stay the same three objects, so a record keeps all three.
 * When a dead bridge's buffer is reused by another, the record written last wins.
 *
 * Keys are hashed and never cleared, so a lookup may stop at an empty slot. A full probe run reuses its least recently
 * written slot. Live objects store on every update, so that slot belongs to a dead one. (Always taking the first slot
 * let two live units of a full run evict each other on every tick.)
 *
 * Each slot is a seqlock: a writer takes it from even to odd with a compare-exchange, and skips the store when another
 * writer holds it; a reader retries until the count is even and unchanged around its copy.
 *
 * A search by alias compares those of every record, so they sit in an array of their own, apart from the values. It
 * scans them without the lock, which is safe because a record's set is written once and then left alone, and checks
 * the record it picked under it. Requires u32, u8 and memcpy.
 */
#ifndef WGMOD_RECORD_TABLE_H
#define WGMOD_RECORD_TABLE_H

#include "util.h"

#define RECORD_PROBES    16
#define RECORD_TRIES     64
#define RECORD_BARRIER() __asm__ volatile("" ::: "memory")

typedef struct {
    const void *volatile key;       /* 0: never used */
    volatile u32 seq;
    u32 gen;                        /* store order, newest wins */
    const void *alias[3];
} record_head;

typedef struct {
    record_head *heads;
    u8 *values;
    u32 slots, size;                /* slots: a power of two */
    volatile u32 gen;
} record_table;

#define RECORD_TABLE(name, type, count) \
    _Static_assert((count) >= RECORD_PROBES && (count) <= 65536 && !((count) & ((count)-1)), "record table size"); \
    static record_head name##_heads[count]; \
    static type name##_values[count]; \
    static record_table name = {name##_heads,(u8 *)name##_values,count,sizeof(type),0}

/* Sim thread: a bridge's three buffers now, the aliases for record_store. The UI may be rotating them. */
static inline void bridge_buffers(const u8 *bridge, const void *buf[3])
{ for (u32 i = 0; i < 3; i++) buf[i] = *(const void *const *)(bridge+0x18+4*i); }

static inline int record_has_alias(const record_head *h, const void *alias)
{ return h->alias[0] == alias || h->alias[1] == alias || h->alias[2] == alias; }

/* Sim thread: value (the table's type) becomes key's record. alias: its three aliases, or 0 for a table without. */
static inline void record_store(record_table *t, const void *key, const void *const alias[3], const void *value)
{
    u32 at = pointer_hash(key), oldest = at & (t->slots-1), slot = ~0u, empty = ~0u;
    int age = 0;
    for (u32 i = 0; i < RECORD_PROBES; i++) {
        u32 j = (at+i) & (t->slots-1);
        const record_head *h = &t->heads[j];
        if (h->key == key) { slot = j; break; }
        if (!h->key) { empty = j; break; }
        int a = (int)(t->gen-h->gen);   /* stores since this slot was written; < 0: written just now */
        if (a > age) { age = a; oldest = j; }
    }
    if (slot == ~0u) slot = empty != ~0u ? empty : oldest;
    record_head *h = &t->heads[slot];
    u32 q = h->seq;
    if ((q & 1) || __sync_val_compare_and_swap(&h->seq,q,q+1) != q) return;
    RECORD_BARRIER();
    if (alias) {
        /* Read mid-rotation, a bridge's buffers can hold a null or a duplicate: keep its last complete set then. The
         * same three in another order are the same set. */
        int complete = alias[0] && alias[1] && alias[2] && alias[0] != alias[1] && alias[1] != alias[2] &&
                       alias[0] != alias[2];
        int known = record_has_alias(h,alias[0]) && record_has_alias(h,alias[1]) && record_has_alias(h,alias[2]);
        if (h->key != key || (complete && !known)) for (u32 i = 0; i < 3; i++) h->alias[i] = alias[i];
    }
    h->key = key;
    h->gen = __sync_add_and_fetch(&t->gen,1);
    memcpy(t->values+slot*t->size,value,t->size);
    RECORD_BARRIER();
    h->seq = q+2;
}

/* Copies h's value into out if it is still the record of key, or names alias. 0 also when it was being written on
 * every try; out is then garbage. */
static inline int record_copy(const record_table *t, const record_head *h, const void *key, const void *alias, void *out)
{
    for (u32 tries = 0; tries < RECORD_TRIES; tries++) {
        u32 q = h->seq;
        if (q & 1) { __asm__ volatile("pause"); continue; }
        RECORD_BARRIER();
        int same = key ? h->key == key : record_has_alias(h,alias);
        memcpy(out,t->values+(u32)(h-t->heads)*t->size,t->size);
        RECORD_BARRIER();
        if (h->seq == q) return same;
    }
    return 0;
}

/* UI thread: copies key's record into out; 0 when there is none (out is then garbage). */
static inline int record_get(const record_table *t, const void *key, void *out)
{
    u32 at = pointer_hash(key);
    for (u32 i = 0; key && i < RECORD_PROBES; i++) {
        const record_head *h = &t->heads[(at+i) & (t->slots-1)];
        if (h->key == key) return record_copy(t,h,key,0,out);
        if (!h->key) return 0;
    }
    return 0;
}

/* UI thread: copies the newest record with this alias into out; 0 when there is none (out is then garbage). */
static inline int record_find(const record_table *t, const void *alias, void *out)
{
    if (!alias) return 0;
    const record_head *best = 0;
    for (const record_head *h = t->heads, *end = h+t->slots; h < end; h++)
        if (h->key && record_has_alias(h,alias) && (!best || (int)(h->gen-best->gen) > 0)) best = h;
    return best && record_copy(t,best,0,alias,out);
}

#endif
