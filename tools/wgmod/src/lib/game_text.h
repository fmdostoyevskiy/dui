/* A unit's UI-side modules and descriptors by key, and the game's localised texts as ASCII (UI thread). */
#ifndef WGMOD_GAME_TEXT_H
#define WGMOD_GAME_TEXT_H

#include "lib/pointers.h"
#include "lib/text_ascii.h"

#define PM_KEYS          0x02026170
#define PM_KEY_DAMAGE    0x03C
#define PM_KEY_XP        0x060
#define PM_KEY_HPDESC    0x080
#define PM_KEY_NAME      0x0E4
#define PM_KEY_WEAPONS   0x0F4
#define PM_KEY_FUEL      0x164
#define PM_KEY_SUPPLY    0x188
#define PM_KEY_TRANSPORT 0x1A0
#define PM_LOC_DICT      0x02013400

typedef void *(THISCALL *fn_desc_find)(void *map, const u32 *key);
typedef void(THISCALL *fn_text_loc)(void *text, u32 dict_lo, u32 dict_hi, u32 tok_lo, u32 tok_hi);
typedef void *(THISCALL *fn_text_resolve)(void *text, u32 *handle);
typedef void *(THISCALL *fn_token)(void *token, const char *s);
#define DescFind        ((fn_desc_find)0x00AFC450)
#define TextLocalised   ((fn_text_loc)0x00731110)
#define TextResolve     ((fn_text_resolve)0x0073D470)
#define TokenFromString ((fn_token)0x004F7420)          /* 8-byte localisation token from its ASCII name */
#define TextDtor2       ((fn_void)0x00732230)
#define StrRelease      ((fn_void)0x00504300)

#ifndef PANEL_NO_GAME
static void pm_wstr(u32 handle, char *out, u32 cap)
{
    const u8 *node = (const u8 *)(__SIZE_TYPE__)handle;
    u32 n = 0;
    if (readable(node, 0x24)) {
        u32 len = *(const u32 *)(node + 0x1C), wcap = *(const u32 *)(node + 0x20);
        const unsigned short *s = wcap >= 8 ? *(const unsigned short *const *)(node + 0xC)
                                            : (const unsigned short *)(node + 0xC);
        if (len > 200) len = 200;
        if (readable(s, 2 * len)) n = wg_text(s, len, out, cap);
    }
    out[n] = 0;
}

/* A unit name's token -> text, cached per use (resolving goes through the game's localisation dictionary):
 * cache 0 is the selection's type, 1..4 the passengers of the selected units. */
typedef struct { u32 tok[2]; char s[96]; } pm_name_cache;
/* Localised text of token lo:hi from the dictionary at dict, cached in nc. */
static void pm_loc(u32 dict, u32 lo, u32 hi, char *out, u32 cap, pm_name_cache *nc)
{
    if (lo != nc->tok[0] || hi != nc->tok[1]) {
        nc->tok[0] = lo; nc->tok[1] = hi;
        nc->s[0] = 0;
        u32 text[4] = {0, 0, 0, 0}, handle = 0;
        TextLocalised(text, *(const u32 *)dict, *(const u32 *)(dict + 4), lo, hi);
        TextResolve(text, &handle);
        pm_wstr(handle, nc->s, sizeof nc->s);
        if (handle) StrRelease(&handle);
        TextDtor2(text);
    }
    u32 i = 0;
    for (; nc->s[i] && i + 1 < cap; i++) out[i] = nc->s[i];
    out[i] = 0;
}

static void pm_name(void *map, const u8 *keys, char *out, u32 cap, pm_name_cache *nc)
{
    u32 key = *(const u32 *)(keys + PM_KEY_NAME);
    const u8 *e = DescFind(map, &key);
    out[0] = 0;
    if (!readable(e, 0x30)) return;
    u32 lo = *(const u32 *)(e + 0x28), hi = *(const u32 *)(e + 0x2C);
    pm_loc(PM_LOC_DICT, lo, hi, out, cap, nc);
}
#endif

#endif
