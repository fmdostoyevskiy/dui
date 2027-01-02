/* Shared build-131544 game ABI, UI lookup and drawing primitives. Requires runtime.h. */
#ifndef WGMOD_GAME_API_H
#define WGMOD_GAME_API_H

typedef void(THISCALL *fn_void)(void *);
typedef void(THISCALL *fn_void_int)(void *, int);
typedef void(THISCALL *fn_void_ptr)(void *, void *);
typedef float(THISCALL *fn_float)(void *);
typedef void *(THISCALL *fn_ptr)(void *);
typedef void *(THISCALL *fn_ptr_ptr)(void *, void *);
typedef void *(__attribute__((cdecl)) *fn_alloc)(u32);

typedef void(THISCALL *fn_fill_rect)(void *drawer, void *ctx, const float *rect, const u8 *rgba, int layer);
#define FillRect ((fn_fill_rect)0x010DF610)   /* thiscall(drawer, ctx, rect*, bgra*, -1), ret 0x10 */

typedef void *(THISCALL *fn_dtor)(void *, int flags);
#define PANEL_VTABLE 0x01A01210
#define ButtonSetOn ((fn_void_int)0x0118C960)

/* Shared HUD pixel rounding. */
static float snap(float v) { return (float)(int)(v + 0.5f); }

/* Unit lookup from the UI side                                                                      */
/*
 * The UI looks units up by TObjectId in the gameplay logic's unit map, reached through the in-game selection
 * handler H: its base constructor (0x98DE00) stores H in the global 0x201DF18 and the logic holder at H+0x15C, and
 * its destructor clears both. holder->vt[1]() = logic, logic+0x2C = map (exactly the sequence at 0x98E277 and
 * 0x9B4F4D); 0x131B350(map, id) = unit proxy, and 0x131B2E0(proxy, key) its UI-side modules, the keys read from
 * the table at [0x2026170]. The proxy carries the damage module only while the unit is selected.
 */

#define SEL_HANDLER     0x0201DF18  /* TSelectionHandlerInGame* while a match is running, else 0 */
#define HANDLER_HOLDER  0x15C       /* selection handler -> logic holder */
#define LOGIC_MAP       0x02C       /* logic -> unit map */
/* Code image of WarGame3.exe: game objects live on the heap, never in here. */
#define IMAGE_LO        0x00400000u
#define IMAGE_HI        0x02268000u

typedef void *(THISCALL *fn_ptr_u32)(void *, u32);
#define UnitMapFind  ((fn_ptr_u32)0x0131B350)  /* (unit map, TObjectId) -> unit proxy */
#define ProxyModule  ((fn_ptr_u32)0x0131B2E0)  /* (unit proxy, module key) -> UI-side module */

static int heap_ptr(const void *p)
{
    return (u32)p >= 0x10000u && ((u32)p < IMAGE_LO || (u32)p >= IMAGE_HI);
}

/* Whether n bytes at p can be read. heap_ptr is only an address-range test: objects the simulation frees or swaps
 * under a reader (2026-12-13: a visibility component, [vis+0x10] = 0x84CE15EE) hold garbage that passes it, so every
 * hop of a chain into sim objects that another thread owns is checked with this before it is followed. It catches
 * unmapped memory only; a freed block that is still mapped reads stale values. */
#ifdef WG_HOST_NOGUARD   /* the 64-bit host tests keep their IsBadReadPtr stand-in */
IMPORT BOOL WINAPI IsBadReadPtr(const void *, u32);
static int probe_readable(const void *p, u32 n) { return !IsBadReadPtr(p,n); }
static int probe_copy(void *dst, const void *src, u32 n) { if (IsBadReadPtr(src,n)) return 0; memcpy(dst,src,n); return 1; }
#endif
static int mapped_ptr(const void *p, u32 n) { return heap_ptr(p) && probe_readable(p,n); }

static void *unit_map(void)
{
    u8 *h = *(u8 **)SEL_HANDLER;
    void **holder = h ? *(void ***)(h + HANDLER_HOLDER) : 0;
    if (!mapped_ptr(holder, 4)) return 0;
    u8 *logic = ((fn_ptr)(*(void ***)holder)[1])(holder);
    if (!mapped_ptr(logic, LOGIC_MAP + 4)) return 0;
    void *map = *(void **)(logic + LOGIC_MAP);
    return mapped_ptr(map, 4) ? map : 0;   /* a pointer into the image means the chain is wrong: stay off */
}

#endif
