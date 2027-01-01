/* [colors]: the colours of what the mod draws on the ground, RRGGBB in dui.ini, and the options page's COLORS tab
 * (settings_layout.h). Read on every use, so a change shows at once. How strong each thing is (its alpha) stays as designed.
 * Orders default to WARNO's own colours (RGB of its OrderDisplay.ndf; user, 2026-12-31), but supply keeps the game's supply
 * yellow, as WARNO draws it like a move. The other defaults are entries of game_palette.h. From DUI-karolcha-edition (6f76043, 1a6ad66), whose own defaults differ.
 * Pure: no game, no windows.h. Requires u32. */
#ifndef WGMOD_COLORS_H
#define WGMOD_COLORS_H

#include "text.h"
#include "game_palette.h"

/* name, key in dui.ini, default. tests/check-config.py and check-settings.py read these lines. The salvo rings start from
 * the lighter of the label colours: shown as it is, the label colour itself is all but black on the ground. */
#define CO_LIST(X) \
    X(MOVE,"move",0x80BBFFFFu) \
    X(FAST,"fast_move",0x0077FFFFu) \
    X(REVERSE,"reverse",0xCCE4FFFFu) \
    X(HUNT,"attack_move",0xFF9933FFu) \
    X(ATTACK,"attack",0xF00000FFu) \
    X(UNLOAD,"unload",0x96D14FFFu) \
    X(LOAD,"load",0xCCFF99FFu) \
    X(ALTITUDE,"altitude",0x80BBFFFFu) \
    X(EVACUATE,"evacuate",0xFFCC00FFu) \
    X(SUPPLY,"supply",GP_BLOCK_30) \
    X(OTHER,"other",0x7F00FFFFu) \
    X(BOUGHT_BLUE,"bought_blue",GP_PLAYER_SELF_LIGHT) \
    X(BOUGHT_RED,"bought_red",GP_LINE_3) \
    X(SALVO_OWN,"salvo_own",GP_PLAYER_SELF_LIGHT) \
    X(SALVO_ALLY,"salvo_ally",GP_PLAYER_ALLY_LIGHT) \
    X(HIDDEN,"los_hidden",GP_LINE_1) \
    X(EDGE,"los_edge",GP_LINE_1) \
    X(ARMOR,"los_armor",GP_LINE_1) \
    X(RESUPPLY,"los_supply",GP_BLOCK_30)

#define CO_ENUM(name,key,rgba) CO_##name,
enum { CO_LIST(CO_ENUM) CO_COUNT };
#define CO_KEY(name,key,rgba) key,
#define CO_RGB(name,key,rgba) (rgba) >> 8,
static const char *const g_co_keys[CO_COUNT] = { CO_LIST(CO_KEY) };
static const u32 g_co_default[CO_COUNT] = { CO_LIST(CO_RGB) };
static u32 g_co[CO_COUNT] = { CO_LIST(CO_RGB) };

static inline u32 co_argb(u32 alpha, u32 which) { return alpha << 24 | (g_co[which] & 0xFFFFFF); }

/* rgb, darker by part of 255 when that is below 0, else lighter by it. */
static inline u32 co_shade(u32 rgb, int part)
{
    u32 out = 0;
    for (u32 shift = 0; shift < 24; shift += 8) {
        int c = (int)(rgb >> shift & 255);
        c += part < 0 ? c*part/255 : (255-c)*part/255;
        out |= (u32)c << shift;
    }
    return out;
}

/* About how much light a colour is, 0 to 1. */
static inline float co_light(u32 rgb)
{
    float r = (float)(rgb >> 16 & 255)/255, g = (float)(rgb >> 8 & 255)/255, b = (float)(rgb & 255)/255;
    return .3f*r*r+.59f*g*g+.11f*b*b;
}

/* Six hex digits, a '#' before them allowed; anything else is the fallback. */
static inline u32 co_parse(const char *s, u32 fallback)
{
    u32 v = 0, n = 0;
    while (*s == ' ') s++;
    if (*s == '#') s++;
    for (; *s && *s != ' ' && *s != ';'; s++, n++) {
        u32 c = (u32)*s, d = c >= '0' && c <= '9' ? c-'0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32)-'a'+10 : 16;
        if (d > 15 || n == 6) return fallback;
        v = v << 4 | d;
    }
    return n == 6 ? v : fallback;
}
static inline void co_text(sbuf *b, u32 rgb) { sb_hex(b,rgb & 0xFFFFFF,6); }

/* What the tab offers: twelve hues and a gray, light, full and dark. Any other colour can be written into dui.ini. */
#define CO_COLUMNS 13
#define CO_SHADES  3
#define CO_CELLS   (CO_COLUMNS*CO_SHADES)
static const u32 g_co_cells[CO_CELLS] = {
    0xFF9C9C,0xFFC08A,0xFFD98A,0xFFF3A0,0xD4FF8A,0x9CFF9C,0x8AFFD4,0x9CFFFF,0x9CCBFF,0xA6A6FF,0xD3A0FF,0xFFA0DC,0xFFFFFF,
    0xFF2020,0xFF7A1A,0xFFB000,0xFFE600,0x9BE800,0x1FD61F,0x00D9A0,0x00D1FF,0x1E8CFF,0x3A4BFF,0x9A3DFF,0xFF35B5,0x9A9A9A,
    0x8C1010,0x8C430A,0x8C6400,0x8A7E00,0x527C00,0x0F6E14,0x007A5C,0x006F8A,0x124E96,0x1E2894,0x55208C,0x8C1A62,0x202020,
};

#endif
