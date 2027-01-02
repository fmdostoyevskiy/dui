/* A unit's UI-side modules and descriptors by key, and the game's localised texts as ASCII (UI thread). */
#ifndef WGMOD_GAME_TEXT_H
#define WGMOD_GAME_TEXT_H

#include "lib/pointers.h"
#include "lib/text_ascii.h"

#define UNIT_KEYS          0x02026170
#define UNIT_KEY_DAMAGE    0x03C
#define UNIT_KEY_XP        0x060
#define UNIT_KEY_HPDESC    0x080
#define UNIT_KEY_NAME      0x0E4
#define UNIT_KEY_WEAPONS   0x0F4
#define UNIT_KEY_FUEL      0x164
#define UNIT_KEY_SUPPLY    0x188
#define UNIT_KEY_TRANSPORT 0x1A0
#define LOC_DICT      0x02013400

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
static void wide_text(u32 handle, char *out, u32 cap)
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
typedef struct { u32 tok[2]; char s[96]; } unit_name_text_cache;
/* Localised text of token lo:hi from the dictionary at dict, cached in nc. */
static void loc_text(u32 dict, u32 lo, u32 hi, char *out, u32 cap, unit_name_text_cache *nc)
{
    if (lo != nc->tok[0] || hi != nc->tok[1]) {
        nc->tok[0] = lo; nc->tok[1] = hi;
        nc->s[0] = 0;
        u32 text[4] = {0, 0, 0, 0}, handle = 0;
        TextLocalised(text, *(const u32 *)dict, *(const u32 *)(dict + 4), lo, hi);
        TextResolve(text, &handle);
        wide_text(handle, nc->s, sizeof nc->s);
        if (handle) StrRelease(&handle);
        TextDtor2(text);
    }
    u32 i = 0;
    for (; nc->s[i] && i + 1 < cap; i++) out[i] = nc->s[i];
    out[i] = 0;
}

static void unit_name_text(void *map, const u8 *keys, char *out, u32 cap, unit_name_text_cache *nc)
{
    u32 key = *(const u32 *)(keys + UNIT_KEY_NAME);
    const u8 *e = DescFind(map, &key);
    out[0] = 0;
    if (!readable(e, 0x30)) return;
    u32 lo = *(const u32 *)(e + 0x28), hi = *(const u32 *)(e + 0x2C);
    loc_text(LOC_DICT, lo, hi, out, cap, nc);
}

/* A unit proxy's UI-side module under a UNIT_KEY_ (or another offset into the table at UNIT_KEYS), size bytes readable, or 0. */
static const u8 *ui_module(void *unit, const u8 *keys, u32 key, u32 size)
{
    const u8 *m = ProxyModule(unit, *(const u32 *)(keys + key));
    return readable(m, size) ? m : 0;
}

/* For the installers: the code these layouts come from, the keys' getters and the two bridges' data. */
static int unit_data_match(void)
{
    static const u8 c_bwr[7] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x1C, 0xFF};       /* 0xA64240 bridge: data at +0x1C */
    static const u8 c_clk[6] = {0x8B, 0x0D, 0x18, 0xD3, 0x01, 0x02};             /* 0xBB04D0: mov ecx,[0x201D318] */
    static const u8 c_tick[9] = {0x51, 0x66, 0x0F, 0x6E, 0x81, 0xD0, 0x00, 0x00, 0x00}; /* 0xAAEDF0: movd xmm0,[ecx+0xd0] */
    /* key getters: mov eax,[0x2026170]; mov ecx,[eax+key] */
    static const u8 c_kdmg[8] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x48, 0x3C};
    static const u8 c_kxp[8] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x48, 0x60};
    static const u8 c_khp[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x80, 0x00, 0x00, 0x00};
    static const u8 c_kwpn[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0xF4, 0x00, 0x00, 0x00};
    static const u8 c_kfuel[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x64, 0x01, 0x00, 0x00};
    static const u8 c_ksup[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0x88, 0x01, 0x00, 0x00};
    static const u8 c_ktr[11] = {0xA1, 0x70, 0x61, 0x02, 0x02, 0x8B, 0x88, 0xA0, 0x01, 0x00, 0x00};
    /* Update: name token [entry+0x28/+0x2C] with key +0xE4, dictionary 0x2013400, 0x731110 */
    static const u8 c_name[6] = {0x8B, 0x89, 0xE4, 0x00, 0x00, 0x00};                 /* 0x11E0D56 */
    static const u8 c_tok[6] = {0x8B, 0x48, 0x28, 0x8B, 0x50, 0x2C};                  /* 0x11E0D73 */
    static const u8 c_dict[5] = {0xA1, 0x00, 0x34, 0x01, 0x02};                       /* 0x11E0D85 */
    static const u8 c_loc[5] = {0xE8, 0x71, 0x03, 0x55, 0xFF};                        /* 0x11E0D9A call 0x731110 */
    static const u8 c_find[6] = {0x8B, 0x41, 0x2C, 0x8B, 0x49, 0x30};                 /* 0xAFC450 */
    static const u8 c_desc[4] = {0x8B, 0x41, 0x04, 0xC3};                             /* 0x586670 */
    static const u8 c_hpd[9] = {0x8B, 0x40, 0x18, 0xF3, 0x0F, 0x10, 0x49, 0x18, 0xF3}; /* 0x11E0CF8 */
    static const u8 c_res[8] = {0x8B, 0x7D, 0x08, 0xC7, 0x07, 0x00, 0x00, 0x00};      /* 0x73D49F out handle */
    static const u8 c_rel[6] = {0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x0E};                  /* 0x504300 */
    static const u8 c_tdtor[6] = {0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x0C};                /* 0x732230 */
    static const u8 c_fuel[6] = {0x8B, 0x4E, 0x18, 0x89, 0x48, 0x18};                 /* 0xC73984 */
    static const u8 c_dpub[6] = {0x8B, 0x8E, 0xB0, 0x01, 0x00, 0x00};                 /* 0xCA04D8 */
    static const u8 c_tokfn[9] = {0x56, 0x68, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0x74, 0x24};  /* 0x4F7420 */
    static const u8 c_spans[13] = {0x8B, 0x01, 0x8D, 0x55, 0xE8, 0x52, 0x8D, 0x55, 0xE0, 0x52, 0xFF, 0x50, 0x40};
    return bytes_match(0xA64240, c_bwr, 7) && bytes_match(0xBB04D0, c_clk, 6) && bytes_match(0xAAEDF0, c_tick, 9) &&
           bytes_match(0xB12880, c_kdmg, 8) && bytes_match(0xB15200, c_kxp, 8) && bytes_match(0xB165D0, c_khp, 11) &&
           bytes_match(0xB1F740, c_kwpn, 11) && bytes_match(0xB15CF0, c_kfuel, 11) &&
           bytes_match(0xB1BF00, c_ksup, 11) && bytes_match(0xB1C6D0, c_ktr, 11) &&
           bytes_match(0x11E0D56, c_name, 6) && bytes_match(0x11E0D73, c_tok, 6) &&
           bytes_match(0x11E0D85, c_dict, 5) && bytes_match(0x11E0D9A, c_loc, 5) &&
           bytes_match(0xAFC450, c_find, 6) && bytes_match(0x586670, c_desc, 4) &&
           bytes_match(0x11E0CF8, c_hpd, 9) && bytes_match(0x73D49F, c_res, 8) && bytes_match(0x504300, c_rel, 6) &&
           bytes_match(0x732230, c_tdtor, 6) && bytes_match(0xC73984, c_fuel, 6) &&
           bytes_match(0xCA04D8, c_dpub, 6) && bytes_match(0x4F7420, c_tokfn, 9) &&
           bytes_match(0xA73E38, c_spans, 13) && original_u32(0x019BF3DC) == 0xDB1F40 &&
           original_u32(0x019BF87C + 0x20) == 0xA64240;
}
#endif

#endif
