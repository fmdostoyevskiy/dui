/* Native weapon textures. The UI weapon's +0x24 is the same borrowed texture passed to B+0xEC by
 * 0x11DF0DD. Query its size and draw it through the game's texture helpers, without owning the resource.
 * The texture helper's this pointer is resource-table+0x28 (native 0x11F9326), not the rectangle
 * drawer at +0x10. The latter supplies a TMeshMaterial where the helper expects its base technique,
 * causing a later virtual call through RTTI data when the renderer processes the queued material.
 * Icons occupy disjoint spaces in the weapon cards; submit them after the panel's untextured batch so
 * their backgrounds cannot cover them. The queue lasts only for this UI-thread Draw. */
#ifndef WGMOD_PANEL_TEXTURES_H
#define WGMOD_PANEL_TEXTURES_H

typedef float *(THISCALL *fn_pi_size)(void *texture, float *size);
typedef void(THISCALL *fn_pi_draw)(void *drawer, void *ctx, const float *rect, void *texture,
                                const u8 *bgra, int layer);
static fn_pi_size g_pi_size;
static fn_pi_draw g_pi_draw;
#ifndef PANEL_NO_GAME
static int readable(const void *p, u32 n);
#endif
typedef struct { void *texture; float r[4]; u32 rgba; } pi_icon;
#define PI_MAX 128   /* the selection panel's symbols; the unit panel has three */
static pi_icon g_pi[PI_MAX];
static u32 g_pi_n;

/* Returns the width used, or zero for a missing/unavailable texture (leave the label's space intact). */
static float pd_weapon_icon(u32 icon, float x, float y0, float y1, float maxw, float maxh, u32 rgba)
{
    void *texture = (void *)(__SIZE_TYPE__)icon;
    if (!icon || !g_pi_size || !g_pi_draw || g_pi_n >= PI_MAX || !(maxw > 0 && maxh > 0)) return 0;
#ifndef PANEL_NO_GAME
    if (!readable(texture, 0x30)) return 0;
    const u32 *vt = *(const u32 *const *)texture;
    if (!vt_ptr(vt) || !readable(vt, 0x3C) || !vt_ptr((void *)(__SIZE_TYPE__)vt[0x38 / 4])) return 0;
#endif
    float size[2] = {0, 0};
    g_pi_size(texture, size);
    if (!(size[0] > 0 && size[0] < 65536 && size[1] > 0 && size[1] < 65536)) return 0;
    float scale = maxw / size[0], hs = maxh / size[1];
    if (hs < scale) scale = hs;
    float w = snap(size[0] * scale), h = snap(size[1] * scale);
    if (!(w > 0 && h > 0)) return 0;
    pi_icon *q = &g_pi[g_pi_n++];
    q->texture = texture; q->rgba = rgba;
    q->r[0] = x; q->r[1] = snap((y0 + y1 - h) / 2);
    q->r[2] = x + w; q->r[3] = q->r[1] + h;
    return w;
}

static void pi_flush(pdraw *d)
{
    if (!heap_ptr(d->texture_drawer) || !g_pi_draw) { g_pi_n = 0; return; }
    for (u32 i = 0; i < g_pi_n; i++) {
        const pi_icon *q = &g_pi[i];
        u32 rgba = q->rgba;
        u8 bgra[4] = {(u8)(rgba >> 8), (u8)(rgba >> 16), (u8)(rgba >> 24), (u8)rgba};
        g_pi_draw(d->texture_drawer, d->ctx, q->r, q->texture, bgra, -1);
    }
    g_pi_n = 0;
}

static void install_panel_textures(void)
{
#ifndef PANEL_NO_GAME
    static const u8 c_icon[14] = {0xFF,0x73,0x24,0x8B,0x8F,0xD0,0x00,0x00,0x00,0xE8,0x05,0xF1,0xF9,0xFF};
    static const u8 c_size[10] = {0x55,0x8B,0xEC,0x6A,0xFF,0x68,0x08,0x63,0x83,0x01};
    static const u8 c_draw[16] = {0x53,0x56,0x8B,0x74,0x24,0x14,0x8B,0xD9,0x57,0x8B,0xCE,0xE8,0x10,0xC0,0x6E,0xFF};
    static const u8 c_submit[13] = {0x50,0xFF,0xB7,0xEC,0x00,0x00,0x00,0x8D,0x44,0x24,0x40,0xF3,0x0F};
    static const u8 c_drawers[22] = {0x8B,0x8F,0x00,0x01,0x00,0x00,0x8B,0x41,0x04,0x8B,0x40,0x0C,
        0x8B,0x50,0x28,0x8B,0x40,0x10,0x89,0x54,0x24,0x10};
    static const u8 c_texture_this[4] = {0x8B,0x4C,0x24,0x14}; /* +10 after pushing the layer */
    static const u8 c_texture_call[5] = {0xE8,0x15,0x79,0xEE,0xFF};
    if (!bytes_match(0x11DF0DD, c_icon, 14) || !bytes_match(0x7CD280, c_size, 10) ||
        !bytes_match(0x10E11D0, c_draw, 16) || !bytes_match(0x11F9845, c_submit, 13) ||
        !bytes_match(0x11F931A, c_drawers, 22) || !bytes_match(0x11F982F, c_texture_this, 4) ||
        !bytes_match(0x11F98B6, c_texture_call, 5)) {
        log_s("dui: panel weapon textures unavailable (expected WarGame3.exe build 131544)\n");
        return;
    }
    g_pi_size = (fn_pi_size)0x007CD280;
    g_pi_draw = (fn_pi_draw)0x010E11D0;
    log_s("dui: panel weapon textures enabled\n");
#endif
}

#endif
