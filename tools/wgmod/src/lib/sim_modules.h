/* The modules of the game's units, found by unit id. For the sim thread, inside a feature's guard.
 *
 * Every module class has a key (a field of the key singleton at 0x201E6A0, set when the class registers its name) and
 * a collection under it (0x2026F10, 0x101 per bank). A collection indexes its modules by the low half of the id, so
 * whatever comes out must still be checked for class or owner: a slot may hold another unit's module.
 *
 * It answers in two ways: virtual +3C gives one view, of the values in use (module_view), and +40 gives two spans,
 * the current modules and the pending ones (module_spans, sim_module).
 *
 * The sim can free all of this meanwhile, so each hop is probed or copied out first. Requires mapped_ptr, probe_copy,
 * IMAGE_LO and IMAGE_HI. */
#ifndef WGMOD_SIM_MODULES_H
#define WGMOD_SIM_MODULES_H

typedef struct { u32 p, n; } module_span;
typedef void (THISCALL *fn_module_view)(void *, module_span *, void *);
typedef void (THISCALL *fn_module_spans)(void *, module_span *, module_span *);

static void **g_module_keys = (void **)0x201E6A0;
static u32 *g_module_tables = (u32 *)0x2026F10;

static int code_ptr(u32 p) { return p >= IMAGE_LO && p < IMAGE_HI; }

/* The key at key_offset, or ~0. */
static u32 module_key(u32 key_offset)
{
    const u8 *keys = (const u8 *)*g_module_keys;
    u32 key = mapped_ptr(keys,key_offset+4) ? *(const u32 *)(keys+key_offset) : ~0u;
    return key < 256 ? key : ~0u;
}

static void *module_collection(u32 bank, u32 key_offset)
{
    u32 key = module_key(key_offset);
    return key != ~0u ? (void *)g_module_tables[bank*0x101+key] : 0;
}

/* The code at a virtual slot of collection, or 0. */
static u32 module_virtual(const void *collection, u32 slot)
{
    u32 vt, fn;
    return collection && probe_copy(&vt,collection,4) && code_ptr(vt) && probe_copy(&fn,(const u8 *)vt+slot,4) &&
           code_ptr(fn) ? fn : 0;
}

/* A collection's current and pending modules; 0 when it has none. */
static int module_spans(void *collection, module_span spans[2])
{
    spans[0] = spans[1] = (module_span){0,0};
    fn_module_spans fill = (fn_module_spans)module_virtual(collection,0x40);
    if (!fill) return 0;
    fill(collection,&spans[0],&spans[1]);
    return 1;
}

/* What a span holds in id's slot, unchecked. */
static const u8 *module_slot(const module_span *s, u32 id)
{
    u32 index = id & 0xFFFF;
    const u32 *entry = (const u32 *)s->p+index;
    return s->p && index < s->n && s->n <= 65536 && mapped_ptr(entry,4) ? (const u8 *)*entry : 0;
}

/* The module of unit id as 0xB36D10 finds it, unchecked: the current one, else the pending one. */
static const u8 *module_of(u32 bank, u32 key_offset, u32 id)
{
    module_span spans[2];
    if (id == 0xFFFFFFFFu || !module_spans(module_collection(bank,key_offset),spans)) return 0;
    const u8 *m = module_slot(&spans[0],id);
    return m ? m : module_slot(&spans[1],id);
}

/* The module that says it is unit id's, 12 bytes mapped, or 0. The current one's slot may hold another unit's: the pending
 * one is asked then, which module_of (and the game) would not do. */
static const u8 *owned_module(u32 bank, u32 key_offset, u32 id)
{
    module_span spans[2];
    if (id == 0xFFFFFFFFu || !module_spans(module_collection(bank,key_offset),spans)) return 0;
    for (u32 i = 0; i < 2; i++) {
        const u8 *m = module_slot(&spans[i],id);
        if (mapped_ptr(m,12) && *(const u32 *)(m+8) == id) return m;
    }
    return 0;
}

/* The same, of that class only. */
static const u8 *sim_module(u32 bank, u32 key_offset, u32 id, u32 vtable)
{
    const u8 *m = owned_module(bank,key_offset,id);
    return m && *(const u32 *)m == vtable ? m : 0;
}

/* Unit id's module in the view of those in use, size bytes mapped, or 0. Its class is not checked. */
static const u8 *module_view(u32 key_offset, u32 id, u32 size)
{
    void *collection = module_collection(0,key_offset);
    fn_module_view fill = (fn_module_view)module_virtual(collection,0x3C);
    if (!fill) return 0;
    module_span view = {0,0};
    fill(collection,&view,0);
    const u8 *m = module_slot(&view,id);
    return mapped_ptr(m,size) ? m : 0;
}

#endif
