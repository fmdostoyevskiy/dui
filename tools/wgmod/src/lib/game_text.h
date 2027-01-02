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

/* For the modules that read a unit's data: the code these layouts come from, the keys' getters and the two bridges' data. */
static const wg_fingerprint g_unit_data_guards[] = {
    {0xA64240,0x7,0x14792205u}, /* bridge: data at +0x1C */
    {0xBB04D0,0x6,0xF317B9FFu}, /* mov ecx,[0x201D318] */
    {0xAAEDF0,0x9,0xC0584062u}, /* movd xmm0,[ecx+0xd0] */
    {0xB12880,0x8,0x82363010u}, /* the key getters: mov eax,[0x2026170]; mov ecx,[eax+key]. Damage */
    {0xB15200,0x8,0xBE368E84u}, /* experience */
    {0xB165D0,0xB,0xEA4C1C8Cu}, /* HP */
    {0xB1F740,0xB,0xA6D72F38u}, /* weapons */
    {0xB15CF0,0xB,0xCCDA68F3u}, /* fuel */
    {0xB1BF00,0xB,0xA7D0D74Fu}, /* supply */
    {0xB1C6D0,0xB,0x2EBAB1F7u}, /* transport */
    {0x11E0D56,0x6,0x3783496Du}, /* the panel's update: the name's key +0xE4 */
    {0x11E0D73,0x6,0x234FF24Fu}, /* its token at entry +0x28/+0x2C */
    {0x11E0D85,0x5,0x4057E753u}, /* dictionary 0x2013400 */
    {0x11E0D9A,0x5,0x152BE8A7u}, /* call 0x731110 */
    {0xAFC450,0x6,0x2C8197E5u}, /* DescFind */
    {0x586670,0x4,0x6148CE64u}, /* descriptor at +4 */
    {0x11E0CF8,0x9,0x338A6862u}, /* HP fields */
    {0x73D49F,0x8,0xCCC8E497u}, /* out handle */
    {0x504300,0x6,0x15CE44F7u}, /* StrRelease */
    {0x732230,0x6,0x666D0728u}, /* TextDtor2 */
    {0xC73984,0x6,0x9ECAC7C7u}, /* fuel published at +0x18 */
    {0xCA04D8,0x6,0x9543C1C7u}, /* damage published at +0x1B0 */
    {0x4F7420,0x9,0x017D1788u}, /* TokenFromString */
    {0xA73E38,0xD,0xCA9FF422u}, /* the unit map's spans */
    {0x19BF3DC,0x4,0x22FD9513u}, /* -> 0xDB1F40 */
    {0x19BF89C,0x4,0x63709769u}, /* -> 0xA64240 */
};
#endif

#endif
