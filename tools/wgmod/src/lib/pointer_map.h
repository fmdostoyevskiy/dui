/* Pointer to pointer, for one thread. Keys are never cleared, only their values, so a lookup may stop at an empty slot;
 * a put reuses the first entry of its probe run without a value, or the first of all when the run is full.
 * Pointers are compared, never dereferenced. */
#ifndef WGMOD_POINTER_MAP_H
#define WGMOD_POINTER_MAP_H

#include "util.h"

#define POINTER_MAP_SLOTS  16384   /* three per label ever drawn and still alive: 1000 labels overran 4096 */
#define POINTER_MAP_PROBES 16
typedef struct { struct { const void *key; void *value; } e[POINTER_MAP_SLOTS]; } pointer_map;

/* key's slot, or POINTER_MAP_SLOTS; *spare: the slot a new key would take. */
static inline u32 pointer_map_slot(const pointer_map *m, const void *key, u32 *spare)
{
    u32 at = pointer_hash(key);
    *spare = POINTER_MAP_SLOTS;
    /* Search past entries without a value before reusing one: a duplicate key could survive its removal and later
     * bring back a freed pointer. */
    for (u32 i = 0; i < POINTER_MAP_PROBES; i++) {
        u32 k = (at+i) & (POINTER_MAP_SLOTS-1);
        if (m->e[k].key == key) return k;
        if (!m->e[k].value && *spare == POINTER_MAP_SLOTS) *spare = k;
        if (!m->e[k].key) break;
    }
    if (*spare == POINTER_MAP_SLOTS) *spare = at & (POINTER_MAP_SLOTS-1);
    return POINTER_MAP_SLOTS;
}

static inline void pointer_map_put(pointer_map *m, const void *key, void *value)
{
    u32 spare, k = pointer_map_slot(m,key,&spare);
    if (k == POINTER_MAP_SLOTS) k = spare;
    m->e[k].key = key; m->e[k].value = value;
}

static inline void *pointer_map_get(const pointer_map *m, const void *key)
{
    u32 spare, k = pointer_map_slot(m,key,&spare);
    return k == POINTER_MAP_SLOTS ? 0 : m->e[k].value;
}

/* Forgets key, if it still maps to value. */
static inline void pointer_map_drop(pointer_map *m, const void *key, const void *value)
{
    u32 spare, k = pointer_map_slot(m,key,&spare);
    if (k != POINTER_MAP_SLOTS && m->e[k].value == value) m->e[k].value = 0;
}

/* Forgets every key that maps to value. */
static inline void pointer_map_drop_value(pointer_map *m, const void *value)
{
    for (u32 k = 0; value && k < POINTER_MAP_SLOTS; k++) if (m->e[k].value == value) m->e[k].value = 0;
}

#endif
