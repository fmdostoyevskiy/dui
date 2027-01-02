/* ------------------------------------------------------------------------------------------------ */
#ifndef WGMOD_PANEL_LAYOUT_H
#define WGMOD_PANEL_LAYOUT_H

/* Selected-unit panel redesign: layout ("Unit overview panel - hierarchy revision" mockup)           */
/*
 * Pure drawing from a pm_model, so the host test can render it. Colours come only from the game's olive HUD palette
 * (game_palette.h): the mockup's colours are mapped to the palette entry with the same role. The mockup is drawn at 1.52x the game's panel
 * (912 px for our 600), so its sizes are scaled by 1/1.52 at a HUD scale of 1. The smallest texts are kept
 * readable at 9-10 px instead of the mockup's 7. No outer frame: flat opaque blocks with 3 px gaps, bottom up:
 *   units row     150 px identity block (type name, xN), then one chip per unit: index (stacks), veterancy tag
 *                 (filled by the XP progress), exact health (muted near full); health segments (grouped
 *                 for more points), coloured by health; four-part morale bar coloured by the morale state, with
 *                 the suppression number (blank at 0; one unit adds the state word); under it the fuel bar and
 *                 movement time (amber at 40 % or less, red dashes when out), numbers in one column. A unit below
 *                 40 % health is critical: red top edge, warm background, red index.
 *                 When a unit of the stack carries another, every chip gets a top line with the passenger.
 *   weapons row   3 equal blocks: name, real rounds left / full load (stack sum) coloured by how much is left
 *                 (>= 90 % muted, >= 40 % normal, >= 15 % amber, else red). REARM when all is gone, "N EMPTY"
 *                 for a stack, the salvo reload countdown (one unit) while its fire detail isn't up. A weapon that is
 *                 off is a grey block. Left out when no unit has a weapon.
 *   fire detail   above each weapon block while that weapon is engaged ([panel] fire_detail=1: always): one row
 *                 per unit with its index, hit chance, separate aim (cyan, top) and reload (dark green, bottom) bars,
 *                 with shot reload replacing salvo reload in light green on the same track (bar only, no
 *                 countdown), and the time to the next shot, else the rounds left in the salvo; EMPTY for a
 *                 unit out of that ammo. GUID/ALGN fills the lower track white with that tip, independently
 *                 of aim; MOVING is a small muted label beside the weapon name; DISABLED/STUNNED tint
 *                 the weapon card and replace its contents.
 *                 Critical units' rows are
 *                 marked as in their chips.
 * Supply vehicles show their supply (and, identified, the AMMO / FUEL / REPAIR toggles) in the weapons row.
 * Enemy units (not own or allied) show only what the game's panel does (panel_model.h drops the rest): each
 * weapon's full load without the rounds left, in the fire detail the hit chance with the game's aim and reload
 * bars and no times or salvo, the morale state word instead of the suppression number (its bar filled to the state),
 * fuel as normal / low / empty only (a full, 40 % or empty bar; autonomy ???/max, the max without crits), the supply as ???/max, and the rank
 * without its progress. Unidentified units also show no fuel (the game gives them no low / empty colour).
 * Weapon names have their native texture icon on the left, tinted with the name when switched off.
 */

#include "lib/text_ascii.h"   /* pm_strip_tags */

#define PM_COLS 3

enum { PM_WAIT_NONE, PM_WAIT_GUID, PM_WAIT_ALGN };
enum { PM_BLOCK_NONE, PM_BLOCK_MOVING, PM_BLOCK_DISABLED, PM_BLOCK_STUNNED };

typedef struct {
    int valid, on, engaged;
    int rounds, cap;          /* real rounds left / full load; rounds < 0: the sim weapon was not found */
    int salvo_left, salvo_n;  /* rounds left in the current salvo / per full salvo */
    float reload;             /* < 0 ready, else progress to the next shot 0..1 (including between salvos) */
    int hit;                  /* % */
    float aim;                /* 0..1 */
    float reload_s;           /* seconds until reloaded (valid while reload >= 0) */
    float aim_s;              /* seconds until aimed; <= 0: unknown or aimed */
    int shot_reload;          /* active reload is between shots within a salvo, rather than between salvos */
    int wait;                 /* GUID / ALGN replaces the reload track, without changing the aim clock */
    int blocked;              /* a pre-aim restriction, shown on the weapon block */
} pm_wpn;

typedef struct {
    int has_hp; float hp, hp_max;
    int has_morale;                    /* the damage module was found (it also holds hp) */
    int morale, supp, supp_max;        /* morale state 0..3; supp < 0: suppression unknown */
    int rank, rank_top; float xp;      /* rank < 0: unknown; xp < 0: progress hidden (an enemy's) */
    int has_fuel; float fuel, fuel_max;
    float autonomy_s, autonomy_max_s;  /* base-rate movement time left / on a full tank, seconds; < 0 unknown */
    int fuel_crit;                     /* a fuel crit is active: higher consumption or a leak */
    int has_supply; float supply, supply_max;   /* supply < 0: hidden (an enemy's: the max alone) */
    char passenger[80];                /* name of the unit it carries, "" for none */
    pm_wpn w[PM_COLS];
} pm_unit;

typedef struct {
    u32 n;
    u32 id[4];
    char name[96];   /* bytes, up to three a character (text_ascii.h) */
    int command;              /* the name carried the game's #command tag */
    char wname[PM_COLS][64];
    u32 wicon[PM_COLS];       /* borrowed native UI textures, used only during this panel Draw */
    pm_unit u[4];
    int enemy;                /* not own or allied: rounds left, salvo, countdowns and suppression are hidden */
    int sup_toggles;          /* identified supply vehicle: the game's ammo / fuel / repair toggles are shown */
    int sup_on[3];            /* ammo, fuel, repair: supplying (the toggle's state, so a click shows at once) */
    u8 wcol[16][16];          /* first unit: column + 1 of (turret, weapon), 0 none; matches the game's toggles */
} pm_model;

/* Seconds of movement that fuel lasts, as the game burns it (0xC7182C): every 0.2 s tick a moving unit burns
 * rate * multiplier + idle * 0.2, rate = FuelCapacity / FuelMoveDuration * 0.2 (per tick), idle = a leak crit's fuel
 * per second (else 0), multiplier = the consumption crit's factor (else 1). Unknown (< 0) stays distinct from empty. */
static float pm_autonomy(float fuel, float rate, float idle, float mult)
{
    if (!(fuel >= 0 && rate >= 0 && idle >= 0 && mult >= 0)) return -1;
    float per_s = rate * mult * 5 + idle;
    if (!(per_s > 0 && per_s < 1e30f)) return -1;
    float seconds = fuel / per_s;
    return seconds >= 0 && seconds < 1e7f ? seconds : -1;
}

/* The game's low-fuel rule (0x11DDD9B): current / max <= 0.4, compared in floats. */
static int pm_fuel_low(float fuel, float max) { return max > 0 && fuel / max <= 0.4f; }

/* An enemy's fuel as the game's panel gives it away (0x11DDD40): only its colour, normal, low (<= 40 %) or empty,
 * never the level. The bar keeps just that: full, 40 % or empty (fuel_max 1, so the shares are exact). */
static void pm_fuel_coarse(float *fuel, float *max)
{
    float f = *fuel, m = *max;
    *max = 1;
    *fuel = !(f > 0) || !(m > 0) ? 0 : pm_fuel_low(f, m) ? 0.4f : 1;
}

/* Colours: only the game's olive HUD palette (game_palette.h), alpha included, so the panel and the rail sit in the
 * game's HUD without colours of their own. Shared with the right-side rail (rail_layout.h): */
#define PL_BG        GP_BLOCK_5      /* the vanilla panel's background */
#define PL_HEAD      GP_OVERBLOCK_0  /* a darker strip */
#define PL_EDGE      GP_LINE_0
#define PL_LINE      GP_LINE_0
#define PL_TEXT      GP_TEXT_0
#define PL_MUTE      GP_LINE_0
#define PL_BTN       GP_BLOCK_0
#define PL_BTN_EDGE  GP_LINE_0
#define PL_OFF       GP_BLOCK_3
#define PL_OFF_EDGE  GP_LINE_2
#define PL_OFF_T     GP_TEXT_2       /* text and icons on a button that is off */
#define PL_HP_EMPTY  GP_BLOCK_33
#define PL_BAD       GP_TEXT_6

/* the panel's roles */
#define PX_BLOCK     GP_BLOCK_32     /* weapon blocks, identity block, supply */
#define PX_CHIP      GP_BLOCK_5      /* unit chips, fire detail, an empty weapon slot */
#define PX_CRIT_BG   GP_BLOCK_26     /* a critical unit (below 40 % health) */
#define PX_CRIT      GP_TEXT_6       /* red: critical, empty, rearm */
#define PX_TRACK     GP_BLOCK_33     /* empty part of every bar */
#define PX_TEXT      GP_TEXT_0
#define PX_NAME      GP_TEXT_15      /* the unit type's name */
#define PX_MUTE      GP_LINE_0       /* secondary text, veterancy tag, health at full */
#define PX_AIM       GP_TEXT_9       /* cyan aim bar and countdown */
#define PX_CD        GP_TEXT_19      /* dark green salvo reload bar and countdown */
#define PX_SHOT      GP_TEXT_12      /* light green shot reload, on the same track */
#define PX_WAIT      GP_TEXT_15      /* white: guiding or aligning, no timed reload implied */
#define PX_DISABLE_BG GP_BLOCK_26    /* warm tint: firing disabled */
#define PX_STUN_BG   GP_BLOCK_28     /* red tint: stunned */
#define PX_FILL      GP_BLOCK_1      /* fuel and supply bars */
#define PX_XP        GP_BLOCK_23     /* veterancy progress inside the tag */
#define PX_AMBER     GP_TEXT_3
#define PX_DIM       GP_TEXT_21      /* a unit's weapon that is off, in the fire detail */
#define PX_OFF_BG    GP_BLOCK_25     /* a weapon or supply toggle that is off */
#define PX_OFF_T     GP_TEXT_2
/* Calm uses normal HUD text green; other morale states keep the game's warning colours. */
static const u32 px_band[4] = {PX_TEXT, GP_TEXT_12, GP_TEXT_3, GP_TEXT_6};
static const char *const pl_band_word[4] = {"CALM", "WORRIED", "SHAKEN", "PANICKED"};
static const char *const pl_rank[5] = {"RKI", "TRD", "HRD", "VET", "ELI"};

/* Upper-case copy, as the game's HUD writes names and labels. */
static const char *pl_up(char *dst, u32 cap, const char *s)
{
    u32 n = 0;
    for (; s[n] && n + 1 < cap; n++) dst[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 32) : s[n];
    dst[n] = 0;
    return dst;
}

/* A game-style button: fill and 1 px border; grey when off. (The rail's buttons.) */
static void pl_button(pdraw *d, float x0, float y0, float x1, float y1, float t, int off)
{
    pd_rect(d, x0 + t, y0 + t, x1 - t, y1 - t, off ? PL_OFF : PL_BTN);
    pd_frame(d, x0, y0, x1, y1, t, off ? PL_OFF_EDGE : PL_BTN_EDGE);
}

/* The mouse over a clickable control: a light wash and a bright border, drawn over the control. Shared by the
 * selected-unit panel and the right-side rail so every button reacts the same way. */
#define PL_HOVER_WASH GP_OVERBLOCK_1
static void pl_hover(pdraw *d, float x0, float y0, float x1, float y1, float t)
{
    pd_rect(d, x0 + t, y0 + t, x1 - t, y1 - t, PL_HOVER_WASH);
    pd_frame(d, x0, y0, x1, y1, t, PL_TEXT);
}

/* The mouse in UI coordinates, recorded from the in-game root's input (rail.h); ok = 0 when unknown or a modal
 * window has it. Only used for hover highlights. */
static float g_ui_mouse[2];
static int g_ui_mouse_ok;

static float pl_text_w(const pf_size *f, const char *s)
{
    float w = 0;
    const u8 *rows;
    while (*s) w += pf_next(f, &s, &rows)->adv16 / 16.0f;
    return w;
}

/* Text cut to max_w with "..." when it doesn't fit. */
static float pl_text_fit(pdraw *d, const pf_size *f, float x, float y, const char *s, float max_w, u32 rgba)
{
    if (pl_text_w(f, s) <= max_w) return pd_text(d, f, x, y, s, rgba);
    char b[256];
    float dots = pl_text_w(f, "..."), w = 0;
    u32 n = 0;
    while (s[n]) {
        const u8 *rows;
        const char *next = s + n;
        float a = pf_next(f, &next, &rows)->adv16 / 16.0f;
        if (w + a + dots > max_w || (u32)(next - s) > sizeof b - 4) break;
        w += a;
        for (; s + n < next; n++) b[n] = s[n];
    }
    while (n && b[n - 1] == ' ') n--;
    b[n] = '.'; b[n + 1] = '.'; b[n + 2] = '.'; b[n + 3] = 0;
    return pd_text(d, f, x, y, b, rgba);
}

static float pd_text_r(pdraw *d, const pf_size *f, float right, float y, const char *s, u32 rgba)
{
    float x = right - pl_text_w(f, s);
    pd_text(d, f, x, y, s, rgba);
    return x;
}

static void sb_1(sbuf *s, float v)   /* one decimal */
{
    int t = (int)(v * 10 + 0.5f);
    sb_i(s, t / 10); sb_s(s, "."); sb_i(s, t % 10);
}

static void sb_secs(sbuf *s, float v)   /* countdown: 4.3s, 12s, 1:05 */
{
    if (v < 0) v = 0;
    if (v < 10) { sb_1(s, v); sb_s(s, "s"); return; }
    int t = (int)(v + 0.5f);
    if (t < 60) { sb_i(s, t); sb_s(s, "s"); return; }
    sb_clock(s, (u32)t);
}

/* Movement autonomy in whole seconds, independent of weapon countdown formatting. */
static void sb_autonomy(sbuf *s, float seconds)
{
    sb_i(s, seconds > 0 ? (int)seconds : 0);
}

/* A full tank's autonomy, to the nearest second: the burn rate is a float a hair too large (FuelCapacity /
 * FuelMoveDuration * 0.2), so a 1800 s tank comes out at 1799.99 and would read 1799 rounded down. */
static void sb_autonomy_max(sbuf *s, float seconds)
{
    sb_autonomy(s, seconds + 0.5f);
}

/* Time to the next shot: the longer of the reload and the aim countdowns; *aiming says which. 0: none.
 * A shot reload (between shots within a salvo) has its bar only, never a countdown: 0 while it is the longer. */
static float pl_next(const pm_wpn *w, int *aiming)
{
    if (w->wait || w->blocked) { *aiming = 0; return 0; }
    float r = w->reload >= 0 ? w->reload_s : 0, a = w->aim < 1 && w->aim_s > 0 ? w->aim_s : 0;
    *aiming = a > r;
    return a > r ? a : w->shot_reload ? 0 : r;
}

/* ---- pieces ---- */

typedef struct {
    float s, t;
    const pf_size *name, *wname, *ammo, *small, *hp, *num, *idx, *vet, *acc, *val, *tiny;
} pl_ctx;

static float pl_px(const pl_ctx *c, float v) { return snap(v * c->s); }
static float pl_px1(const pl_ctx *c, float v) { float p = pl_px(c, v); return p < 1 ? 1 : p; }

/* Baseline that centres f's capitals between y0 and y1. */
static float pl_base(const pf_size *f, float y0, float y1) { return snap((y0 + y1) / 2 + f->ascent / 2 - 1); }

/* Segmented bar of v out of max, filled from the left. */
static void pl_seg_bar(pdraw *d, float x0, float y0, float x1, float y1, float v, float max, int segs, float gap,
                       u32 fill, u32 empty)
{
    if (segs < 1) segs = 1;
    float seg = (x1 - x0 - (segs - 1) * gap) / segs, per = max / segs;
    for (int i = 0; i < segs; i++) {
        float sx = snap(x0 + i * (seg + gap)), ex = i == segs - 1 ? x1 : snap(x0 + i * (seg + gap) + seg);
        float f = per > 0 ? v / per - i : 0;
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        pd_rect(d, sx, y0, ex, y1, empty);
        if (f > 0) pd_rect(d, sx, y0, snap(sx + (ex - sx) * f), y1, fill);
    }
}

/* A plain bar: track, then p (0..1) of it filled. */
static void pl_bar(pdraw *d, float x0, float y0, float x1, float y1, float p, u32 fill)
{
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    pd_rect(d, x0, y0, x1, y1, PX_TRACK);
    if (p > 0) pd_rect(d, x0, y0, snap(x0 + (x1 - x0) * p), y1, fill);
}

/* Rounds left of a full load: >= 90 % muted (nothing to see), >= 40 % normal, >= 15 % amber, else red. */
static u32 pl_ammo_col(float a, float m)
{
    if (m <= 0) return PX_TEXT;
    if (a >= m * 0.9f) return PX_MUTE;
    if (a >= m * 0.4f) return PX_TEXT;
    if (a >= m * 0.15f) return PX_AMBER;
    return PX_CRIT;
}

static int pl_low(const pm_wpn *w) { return (w->reload < 0 || w->shot_reload) && w->salvo_n > 0 && w->salvo_left * 4 <= w->salvo_n; }
static u32 pl_reload_col(const pm_wpn *w) { return w->shot_reload ? PX_SHOT : PX_CD; }

#define PL_UNKNOWN "?\?\?"     /* a hidden amount (escaped: "?" "?" "/" would be a trigraph) */

static int pl_crit(const pm_unit *u) { return u->has_hp && u->hp_max > 0 && u->hp < u->hp_max * 0.4f; }

static int pl_wait(const pm_wpn *w) { return w->on && !w->blocked ? w->wait : PM_WAIT_NONE; }
static const char *pl_wait_word(int wait) { return wait == PM_WAIT_GUID ? "GUID" : "ALGN"; }
static const char *const pl_block_word[] = {"", "MOVING", "DISABLED", "STUNNED"};

/* One reason per weapon card, including mixed stacks: STUNNED > DISABLED > MOVING. */
static int pl_weapon_block(const pm_model *m, u32 col)
{
    int cause = PM_BLOCK_NONE;
    if (!m->enemy)
        for (u32 i = 0; i < m->n; i++) {
            const pm_wpn *w = &m->u[i].w[col];
            if (w->valid && w->on && w->blocked > cause) cause = w->blocked;
        }
    return cause;
}

/* ---- weapons row ---- */

static void pl_weapon(pdraw *d, const pl_ctx *c, const pm_model *m, u32 col, int detail, float x0, float y0,
                      float x1, float y1)
{
    int rounds = 0, cap = 0, known = 1, on = 0, any = 0, empty = 0, load = 0;
    for (u32 i = 0; i < m->n; i++) {
        const pm_wpn *w = &m->u[i].w[col];
        if (!w->valid) continue;
        any++;
        on |= w->on;
        load += w->cap;
        if (w->rounds < 0) known = 0;
        else { rounds += w->rounds; cap += w->cap; empty += w->rounds == 0; }
    }
    if (!any) {     /* an empty slot keeps the row whole */
        pd_rect(d, x0, y0, x1, y1, PX_CHIP);
        return;
    }
    int off = !on;
    int blocked = pl_weapon_block(m, col);
    int prominent = blocked == PM_BLOCK_DISABLED || blocked == PM_BLOCK_STUNNED;
    u32 bg = blocked == PM_BLOCK_STUNNED ? PX_STUN_BG : PX_DISABLE_BG;
    pd_rect(d, x0, y0, x1, y1, off ? PX_OFF_BG : prominent ? bg : PX_BLOCK);
    if (prominent) {
        const char *label = pl_block_word[blocked];
        float w = pl_text_w(c->ammo, label);
        pd_text(d, c->ammo, snap(x0 + (x1 - x0 - w) / 2), pl_base(c->ammo, y0, y1), label, PX_WAIT);
        return;
    }

    float pad = pl_px(c, 8), base = pl_base(c->ammo, y0, y1), right = x1 - pad;
    u32 mute = off ? PX_OFF_T : PX_MUTE;
    sbuf b = SBUF(160);
    if (known) {
        sb_s(&b, "/"); sb_i(&b, cap);
        right = pd_text_r(d, c->small, right, base, b.b, mute);
        sb_clear(&b);
        sb_i(&b, rounds);
        right = pd_text_r(d, c->ammo, right - pl_px(c, 1), base, b.b, off ? PX_OFF_T : pl_ammo_col(rounds, cap));
        sb_clear(&b);
        /* left of the count: REARM when all is gone, how many of a stack are empty, or one unit's salvo reload */
        const pm_wpn *w0 = &m->u[0].w[col];
        if (rounds == 0) {
            right = pd_text_r(d, c->small, right - pl_px(c, 6), base, "REARM", off ? PX_OFF_T : PX_CRIT);
        } else if (empty) {
            sb_i(&b, empty); sb_s(&b, " EMPTY");
            right = pd_text_r(d, c->small, right - pl_px(c, 6), base, b.b, off ? PX_OFF_T : PX_CRIT);
        } else if (m->n == 1 && !detail && !w0->wait && !w0->blocked && w0->reload >= 0 &&
                   !w0->shot_reload && w0->reload_s > 0) {
            sb_secs(&b, w0->reload_s);
            right = pd_text_r(d, c->small, right - pl_px(c, 6), base, b.b, off ? PX_OFF_T : PX_CD);
        }
    } else {
        /* rounds left unknown (an enemy's, as the game's panel) or the sim weapon not found: the full load alone */
        if (load > 0) {
            sb_s(&b, "/"); sb_i(&b, load);
            right = pd_text_r(d, c->small, right, base, b.b, mute);
        }
        right = pd_text_r(d, c->ammo, right - pl_px(c, 1), base, "-", mute);
    }

    char nm[64];
    float gap = pl_px(c, 6), name_x = x0 + pad;
    float icon_w = pd_weapon_icon(m->wicon[col], name_x, y0, y1, pl_px(c, 24), pl_px(c, 16),
                                 off ? PX_OFF_T : PX_TEXT);
    if (icon_w > 0) name_x += icon_w + gap;
    float name_w = right - gap - name_x;
    if (blocked == PM_BLOCK_MOVING) name_w -= gap + pl_text_w(c->tiny, "MOVING");
    float end = pl_text_fit(d, c->wname, name_x, base, pl_up(nm, sizeof nm, m->wname[col]), name_w,
                            off ? PX_OFF_T : PX_TEXT);
    if (blocked == PM_BLOCK_MOVING) pd_text(d, c->tiny, end + gap, base, "MOVING", PX_MUTE);
}

static void pl_supply(pdraw *d, const pl_ctx *c, const pm_model *m, float x0, float y0, float x1, float y1)
{
    float sup = 0, max = 0;
    for (u32 i = 0; i < m->n; i++) if (m->u[i].has_supply) { sup += m->u[i].supply; max += m->u[i].supply_max; }
    pd_rect(d, x0, y0, x1, y1, PX_BLOCK);
    float pad = pl_px(c, 8), base = pl_base(c->ammo, y0, y1);
    float x = pd_text(d, c->wname, x0 + pad, base, "SUPPLY", PX_MUTE) + pl_px(c, 8);
    sbuf b = SBUF(160);
    if (m->enemy) {     /* the game's panel gives an enemy's max alone (T_SLAMMO, 0x11DDE8C): ???/max */
        x = pd_text(d, c->ammo, x, base, PL_UNKNOWN, PX_MUTE) + pl_px(c, 1);
        sb_s(&b, "/"); sb_i(&b, (int)(max + 0.5f));
        pd_text(d, c->small, x, base, b.b, PX_MUTE);
        return;
    }
    sb_i(&b, (int)(sup + 0.5f));
    x = pd_text(d, c->ammo, x, base, b.b, pl_ammo_col(sup, max)) + pl_px(c, 1);
    sb_clear(&b);
    sb_s(&b, "/"); sb_i(&b, (int)(max + 0.5f));
    x = pd_text(d, c->small, x, base, b.b, PX_MUTE) + pl_px(c, 10);
    float bh = pl_px1(c, 3), by = snap((y0 + y1) / 2 - bh / 2);
    if (x1 - pad > x) pl_bar(d, x, by, x1 - pad, by + bh, max > 0 ? sup / max : 0, PX_FILL);
}

/* One of the supply vehicle's toggles (what it hands out): a block like a weapon's, grey while switched off. */
static void pl_supply_toggle(pdraw *d, const pl_ctx *c, const char *label, int on, float x0, float y0, float x1,
                             float y1)
{
    pd_rect(d, x0, y0, x1, y1, on ? PX_BLOCK : PX_OFF_BG);
    float base = pl_base(c->wname, y0, y1), w = pl_text_w(c->wname, label);
    pd_text(d, c->wname, snap(x0 + (x1 - x0 - w) / 2), base, label, on ? PX_TEXT : PX_OFF_T);
}

/* ---- fire detail ---- */

static int pl_firing(const pm_wpn *w)
{
    return w->valid && w->on && !w->blocked && (w->engaged || w->wait == PM_WAIT_GUID) &&
           (w->rounds != 0 || w->wait == PM_WAIT_GUID);
}

/* Whether weapon column col gets its fire detail: engaged by a unit, or always ([panel] fire_detail=1). */
static int pl_detail_on(const pm_model *m, u32 col)
{
    int any = 0;
    for (u32 i = 0; i < m->n; i++) {
        const pm_wpn *w = &m->u[i].w[col];
        if (pl_firing(w)) return 1;
        any |= w->valid && w->on;
    }
    return any && g_panel_detail_always;
}

#define PL_DROW 15     /* fire detail row */
#define PL_DPAD 3      /* fire detail block's top and bottom padding */

/* Returns the block's top. */
static float pl_detail(pdraw *d, const pl_ctx *c, const pm_model *m, u32 col, float x0, float x1, float bottom)
{
    u32 n = m->n;
    float rh = pl_px(c, PL_DROW), padv = pl_px(c, PL_DPAD);
    float top = bottom - n * rh - 2 * padv;
    pd_rect(d, x0, top, x1, bottom, PX_CHIP);

    float mark = pl_px1(c, 2), idxw = n > 1 ? pl_px(c, 17) : pl_px(c, 4), accw = pl_px(c, 29), gap = pl_px(c, 5);
    float padr = pl_px(c, 8), valw = pl_text_w(c->val, "EMPTY");
    float w2 = pl_text_w(c->val, "00.0s");
    if (w2 > valw) valw = w2;
    float ch = pl_px1(c, 2), ah = pl_px1(c, 2), g2 = pl_px1(c, 1);

    for (u32 i = 0; i < n; i++) {
        float ry = top + padv + i * rh, ry1 = ry + rh;
        int crit = pl_crit(&m->u[i]);
        if (crit) {
            pd_rect(d, x0, ry, x1, ry1, PX_CRIT_BG);
            pd_rect(d, x0, ry, x0 + mark, ry1, PX_CRIT);
        }
        sbuf b = SBUF(160);
        float x = x0 + mark;
        if (n > 1) {
            sb_i(&b, (int)i + 1);
            float base = pl_base(c->idx, ry, ry1);
            pd_text(d, c->idx, snap(x + (idxw - pl_text_w(c->idx, b.b)) / 2), base, b.b, crit ? PX_CRIT : PX_MUTE);
            sb_clear(&b);
        }
        x += idxw;
        float acc_r = x + accw, base = pl_base(c->acc, ry, ry1);
        const pm_wpn *w = &m->u[i].w[col];
        if (!w->valid) {      /* this unit lacks the weapon: an empty row keeps the rows in line with the chips */
            pd_text_r(d, c->acc, acc_r, base, "-", PX_DIM);
            continue;
        }
        int dim = !w->on;
#define PL_D(col) (dim ? PX_DIM : (col))
        int firing = pl_firing(w);
        if (firing && w->hit > 0) {     /* artillery and indirect fire report 0 */
            sb_i(&b, w->hit); sb_s(&b, "%");
            pd_text_r(d, c->acc, acc_r, base, b.b, PL_D(PX_TEXT));
            sb_clear(&b);
        } else {
            pd_text_r(d, c->acc, acc_r, base, "-", PL_D(PX_MUTE));
        }

        /* Independent clocks: aim above reload, even when both are progressing at once.
         * Hit chance is already printed on the left and does not occupy a progress track. */
        float bx0 = acc_r + gap, bx1 = x1 - padr - valw - gap;
        float by = snap(ry + (rh - ch - g2 - ah) / 2);
        int aiming = 0;
        float next = m->enemy ? 0 : pl_next(w, &aiming);
        int wait = m->enemy ? PM_WAIT_NONE : pl_wait(w);
        pl_bar(d, bx0, by, bx1, by + ah, firing ? w->aim : 0, PL_D(PX_AIM));
        pl_bar(d, bx0, by + ah + g2, bx1, by + ah + g2 + ch,
               wait ? 1 : w->reload >= 0 ? w->reload : 1, PL_D(wait ? PX_WAIT : pl_reload_col(w)));

        /* EMPTY, else the time to the next shot, else the rounds left in the salvo (not for an enemy) */
        float vr = x1 - padr, vb = pl_base(c->val, ry, ry1);
        if (wait) {
            pd_text_r(d, c->val, vr, vb, pl_wait_word(wait), PL_D(PX_WAIT));
        } else if (w->rounds == 0) {
            pd_text_r(d, c->val, vr, vb, "EMPTY", PL_D(PX_CRIT));
        } else if (m->enemy) {
        } else if (next > 0) {
            sb_secs(&b, next);
            pd_text_r(d, c->val, vr, vb, b.b, PL_D(aiming ? PX_AIM : pl_reload_col(w)));
        } else if (w->salvo_n > 0 && w->rounds > 0) {
            sb_i(&b, w->salvo_left);
            pd_text_r(d, c->val, vr, vb, b.b, PL_D(pl_low(w) ? PX_AMBER : PX_MUTE));
        }
#undef PL_D
    }
    return top;
}

/* ---- unit chips ---- */

/* Health segments: one per point while they stay at least 3 px wide, else one per 2, 5, 10, 20, 50... points. */
static int pl_hp_segs(float max, float w)
{
    static const int step[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    int pts = (int)(max + 0.5f);
    if (pts < 1) return 1;
    for (u32 k = 0; k < sizeof step / sizeof step[0]; k++) {
        int n = (pts + step[k] - 1) / step[k];
        if (n * 3 <= w) return n;
    }
    return 1;
}

/* chip rows, layout px: the critical edge's room (kept in every chip so a stack's rows line up), top padding, line 1 (index, veterancy, health), health segments, morale, fuel (as tall as
 * morale), bottom padding, gaps between; the cargo line on top when any unit of the stack carries another */
#define PL_C_EDGE  2
#define PL_C_PADT  3
#define PL_C_L1    13
#define PL_C_GAP   3
#define PL_C_SEG   7
#define PL_C_L3    9
#define PL_C_PADB  5
#define PL_C_CARGO 12
#define PL_C_PADX  7

static float pl_chip_h(const pl_ctx *c, int cargo, int fuel)
{
    float h = pl_px1(c, PL_C_EDGE) + pl_px(c, PL_C_PADT) + pl_px(c, PL_C_L1) + pl_px(c, PL_C_GAP) + pl_px(c, PL_C_SEG) +
              pl_px(c, PL_C_GAP) + pl_px(c, PL_C_L3) + pl_px(c, PL_C_PADB);
    if (cargo) h += pl_px(c, PL_C_CARGO) + pl_px(c, PL_C_GAP);
    if (fuel) h += pl_px(c, PL_C_L3) + pl_px(c, PL_C_GAP);
    return h;
}

/* The chip readouts that get a tooltip naming them (there are no labels) */
enum { PL_TIP_VET, PL_TIP_HPNUM, PL_TIP_HPSEG, PL_TIP_MORALE, PL_TIP_FUEL, PL_TIPS };

/* Where the last drawn panel put its clickable parts (screen rectangles x0, y0, x1, y1), for the click hook. */
typedef struct {
    int shown;
    float frame[4], name[4];
    int col_shown[PM_COLS];
    float col[PM_COLS][4];
    int detail_shown[PM_COLS];
    float detail[PM_COLS][4]; /* the fire-detail block above weapon k, down to the weapons row */
    int cargo_shown[4];
    float cargo[4][4];        /* the passenger line of unit i's chip */
    int sup_shown;
    float sup[3][4];          /* the supply toggles: ammo, fuel, repair */
    /* Unlabelled readouts of unit i's chip, for the hover tooltips: veterancy tag, health (its number, then its
     * segments), morale and fuel rows; x1 <= x0 when not drawn. */
    float tip[4][PL_TIPS][4];
} pl_hits;
static pl_hits g_pl_hits;

/* Which of those parts the game's own buttons were moved onto on the last frame (panel_buttons.h), i.e. which
 * really take a click; only these get a hover highlight. */
typedef struct { int name, col[PM_COLS], sup[3], cargo[4]; } pl_clicks;
static pl_clicks g_pl_click;

static void pl_set(float *r, float x0, float y0, float x1, float y1) { r[0] = x0; r[1] = y0; r[2] = x1; r[3] = y1; }
static int pl_in(const float *r, float x, float y) { return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }

static void pl_chip(pdraw *d, const pl_ctx *c, const pm_model *m, u32 i, int cargo, int fuel, float x0, float y0, float x1,
                    float y1)
{
    const pm_unit *u = &m->u[i];
    int crit = pl_crit(u), one = m->n == 1;
    pd_rect(d, x0, y0, x1, y1, crit ? PX_CRIT_BG : PX_CHIP);
    float edge = pl_px1(c, PL_C_EDGE);
    if (crit) pd_rect(d, x0, y0, x1, y0 + edge, PX_CRIT);
    float x = x0 + pl_px(c, PL_C_PADX), r = x1 - pl_px(c, PL_C_PADX), y = y0 + edge + pl_px(c, PL_C_PADT);
    sbuf b = SBUF(160);

    /* passenger: centred between the chip's top and line 1 (the critical edge's room above it included), not in its
     * own line, which sits below that room */
    if (cargo) {
        float lh = pl_px(c, PL_C_CARGO), l1y = y + lh + pl_px(c, PL_C_GAP);
        if (u->passenger[0]) {
            char nm[80];
            float base = pl_base(c->tiny, y0, l1y), mk = pl_px1(c, 4), my = snap((y0 + l1y - mk) / 2);
            pd_rect(d, x, my, x + mk, my + mk, PX_TEXT);     /* marker, like vanilla's icon */
            pl_text_fit(d, c->tiny, x + mk + pl_px(c, 4), base, pl_up(nm, sizeof nm, u->passenger),
                        r - (x + mk + pl_px(c, 4)), PX_TEXT);
            g_pl_hits.cargo_shown[i] = 1;
            pl_set(g_pl_hits.cargo[i], x0, y0, x1, y + lh);
        }
        y += lh + pl_px(c, PL_C_GAP);
    }

    /* line 1: index (stacks), veterancy tag filled by its progress; health on the right (muted when near full) */
    float l1 = pl_px(c, PL_C_L1), lx = x, hg = pl_px(c, PL_C_GAP) / 2;   /* hover areas reach half a gap out */
    if (!one) {
        sb_i(&b, (int)i + 1);
        lx = pd_text(d, c->idx, x, pl_base(c->idx, y, y + l1), b.b, crit ? PX_CRIT : PX_MUTE) + pl_px(c, 5);
        sb_clear(&b);
    }
    if (u->rank >= 0) {
        const char *rk = u->rank < 5 ? pl_rank[u->rank] : "?";
        float t = c->t, padt = pl_px(c, 3), th = snap(c->vet->ascent + 2 * pl_px1(c, 2) + 2 * t);
        float bx0 = lx, bx1 = snap(lx + pl_text_w(c->vet, rk) + 2 * padt), by0 = snap(y + (l1 - th) / 2), by1 = by0 + th;
        float p = u->xp < 0 ? 0 : u->rank_top ? 1 : u->xp;
        if (p > 0) pd_rect(d, bx0 + t, by0 + t, snap(bx0 + t + (bx1 - bx0 - 2 * t) * (p > 1 ? 1 : p)), by1 - t,
                           PX_XP);
        pd_frame(d, bx0, by0, bx1, by1, t, PX_MUTE);
        pd_text(d, c->vet, bx0 + padt, pl_base(c->vet, by0, by1), rk, PX_MUTE);
        pl_set(g_pl_hits.tip[i][PL_TIP_VET], bx0 - pl_px(c, 3), y, bx1 + pl_px(c, 3), y + l1 + hg);
        lx = bx1 + pl_px(c, 6);
    }
    float base1 = pl_base(c->hp, y, y + l1);
    float frac = u->has_hp && u->hp_max > 0 ? u->hp / u->hp_max : 1;
    if (u->has_hp) {
        sb_1(&b, u->hp);
        float hx = pd_text_r(d, c->hp, r, base1, b.b,
                             frac >= 0.95f ? PX_MUTE : frac >= 0.7f ? PX_TEXT : frac >= 0.4f ? PX_AMBER : PX_CRIT);
        sb_clear(&b);
        pl_set(g_pl_hits.tip[i][PL_TIP_HPNUM], hx - pl_px(c, 3), y, x1, y + l1 + hg);
    }
    y += l1 + pl_px(c, PL_C_GAP);

    /* health segments */
    float sh = pl_px(c, PL_C_SEG);
    if (u->has_hp) {
        int segs = pl_hp_segs(u->hp_max, r - x);
        float gap = segs > 10 ? c->t : pl_px(c, 2);
        if (segs * (gap + 2) > r - x) gap = 0;
        u32 hc = frac >= 0.95f ? PX_MUTE : frac >= 0.7f ? PX_TEXT : frac >= 0.4f ? PX_AMBER : PX_CRIT;
        pl_seg_bar(d, x, y, r, y + sh, u->hp, u->hp_max, segs, gap, hc, PX_TRACK);
        pl_set(g_pl_hits.tip[i][PL_TIP_HPSEG], x0, y - hg, x1, y + sh + hg);
    }
    y += sh + pl_px(c, PL_C_GAP);

    /* The morale and fuel rows are built alike: a bar, then its number in one right-hand column shared by both
     * rows, so the two bars start and end together. */
    float l3 = pl_px(c, PL_C_L3), bh = pl_px1(c, 3);
    u32 st = (u32)u->morale & 3;
    sbuf fb = SBUF(160);
    if (u->has_morale) {
        if (u->supp > 0) sb_i(&b, u->supp);
        if (u->supp < 0 || one) { if (b.n) sb_s(&b, " "); sb_s(&b, pl_band_word[st]); }
    }
    if (fuel && u->has_fuel && u->autonomy_s >= 0 && !m->enemy) {
        sb_autonomy(&fb, u->autonomy_s);
        if (u->autonomy_max_s >= 0) { sb_s(&fb, "/"); sb_autonomy_max(&fb, u->autonomy_max_s); }
    } else if (fuel && u->has_fuel && m->enemy && u->autonomy_max_s >= 0) {
        sb_s(&fb, PL_UNKNOWN "/");     /* an enemy's: the max alone, as the game's fuel text */
        sb_autonomy_max(&fb, u->autonomy_max_s);
    }
    float nw = pl_px(c, 18), tw = pl_text_w(c->num, b.b), fw = pl_text_w(c->num, fb.b);
    if (fw > (r - x) * 0.6f && fuel && u->has_fuel && u->autonomy_s >= 0 && !m->enemy) {
        sb_clear(&fb); sb_autonomy(&fb, u->autonomy_s);     /* no room for the maximum: what is left alone */
        fw = pl_text_w(c->num, fb.b);
    }
    if (fw > tw) tw = fw;
    if (tw > (r - x) * 0.5f) tw = (r - x) * 0.5f;
    if (tw > nw) nw = tw;
    float bar_r = r - nw - pl_px(c, 5);

    /* morale: suppression / max (an enemy: the state) coloured by the state, the number (blank at 0) or word */
    if (u->has_morale) {
        float by = snap(y + (l3 - bh) / 2);
        float p = u->supp >= 0 && u->supp_max > 0 ? (float)u->supp / u->supp_max : (st + 1) / 4.0f;
        pl_seg_bar(d, x, by, bar_r, by + bh, p, 1, 4, pl_px1(c, 2), px_band[st], PX_TRACK);
        if (b.n) {
            float bw = pl_text_w(c->num, b.b);
            if (bw <= nw) pd_text_r(d, c->num, r, pl_base(c->num, y, y + l3), b.b, px_band[st]);
            else pl_text_fit(d, c->num, r - nw, pl_base(c->num, y, y + l3), b.b, nw, px_band[st]);
        }
        pl_set(g_pl_hits.tip[i][PL_TIP_MORALE], x0, y - hg, x1, y + l3 + hg);
    }
    y += l3 + pl_px(c, PL_C_GAP);

    /* fuel: level bar and movement autonomy left / on a full tank (never raw fuel units), amber at 40 % or less (the
     * game's rule), solid red
     * while a fuel crit burns faster or leaks; out of fuel, the whole track turns into red dashes */
    if (fuel && u->has_fuel) {
        float p = u->fuel_max > 0 ? u->fuel / u->fuel_max : 0;
        int out = !(p > 0);
        u32 fc = out || (u->fuel_crit && !m->enemy) ? PX_CRIT : pm_fuel_low(u->fuel, u->fuel_max) ? PX_AMBER : PX_MUTE;
        float by = snap(y + (l3 - bh) / 2);
        if (out) {
            float dash = pl_px1(c, 4), gap = pl_px1(c, 2);
            for (float dx = x; dx < bar_r; dx += dash + gap)
                pd_rect(d, dx, by, dx + dash < bar_r ? dx + dash : bar_r, by + bh, PX_CRIT);
        } else {
            pl_bar(d, x, by, bar_r, by + bh, p, fc);
        }
        if (fb.n) pd_text_r(d, c->num, r, pl_base(c->num, y, y + l3), fb.b, fc);
        pl_set(g_pl_hits.tip[i][PL_TIP_FUEL], x0, y - hg, x1, y1);
    }
}

/* ---- the panel ---- */

#define PL_W   600
#define PL_GAP 3      /* between blocks */
#define PL_WH  23     /* weapons row */
#define PL_ID  150    /* identity block */
#define PL_TOG 80     /* a supply toggle */

static const char *const pl_sup_label[3] = {"AMMO", "FUEL", "REPAIR"};

static int pl_armed(const pm_unit *u)
{
    for (u32 k = 0; k < PM_COLS; k++) if (u->w[k].valid) return 1;
    return 0;
}

/* x range of item k of n equal items with gaps g between them, across x0..x1 */
static void pl_cell(float x0, float x1, float g, u32 k, u32 n, float *a, float *b)
{
    float w = (x1 - x0 - (n - 1) * g) / n;
    *a = snap(x0 + k * (w + g));
    *b = k == n - 1 ? x1 : snap(x0 + k * (w + g) + w);
}

/* What the readout under the mouse is, or 0. */
static const char *pl_tip_text(const pm_model *m, float mx, float my)
{
    static const char *const tip[PL_TIPS] = {"VETERANCY", "HEALTH", "HEALTH", "SUPPRESSION", "AUTONOMY"};
    for (u32 i = 0; i < m->n && i < 4; i++)
        for (u32 k = 0; k < PL_TIPS; k++) {
            const float *r = g_pl_hits.tip[i][k];
            if (r[2] > r[0] && pl_in(r, mx, my)) return tip[k];
        }
    return 0;
}

/* A small box like the rail's tooltips (but opaque), just above the mouse and kept within the panel's width. */
static void pl_tooltip(pdraw *d, const pl_ctx *c, const pm_model *m, float mx, float my, float px0, float px1)
{
    const char *tip = pl_tip_text(m, mx, my);
    if (!tip) return;
    /* Native texture submissions must precede this overlay as well as follow the card backgrounds. */
    if (g_pi_n && d->ctx && d->drawer) { pd_submit(d, "panel"); pi_flush(d); }
    float pad = pl_px(c, 5), w = snap(pl_text_w(c->small, tip) + 2 * pad), h = pl_px(c, 16);
    float tx = snap(mx - w / 2), ty1 = snap(my - pl_px(c, 10)), ty = ty1 - h;
    if (tx + w > px1) tx = px1 - w;
    if (tx < px0) tx = px0;
    pd_rect(d, tx, ty, tx + w, ty1, PX_BLOCK);     /* opaque: it sits over the chip's own readouts */
    pd_frame(d, tx, ty, tx + w, ty1, c->t, PL_EDGE);
    pd_text(d, c->small, tx + pad, pl_base(c->small, ty, ty1), tip, PL_TEXT);
}

/* Draws the panel centred on cx with its bottom at y = bottom. */
static void pd_panel(pdraw *d, float cx, float bottom, const pm_model *m)
{
    g_pi_n = 0;
    pl_ctx c;
    float s = d->s * (g_panel_scale / 100.0f);
    if (s < 0.575f) s = 0.575f;   /* smaller, the 8 px font overlaps */
    c.s = s;
    c.t = snap(s) < 1 ? 1 : snap(s);
    c.name = pf_pick(14 * s);
    c.wname = pf_pick(11 * s);
    /* the fonts that carry live numbers have tabular digits (pf_num), so counts and timers keep their width */
    c.ammo = pf_num(pf_pick(13 * s));
    c.small = pf_num(pf_pick(10 * s));
    c.hp = pf_num(pf_pick(11 * s));
    c.num = pf_num(pf_pick(10 * s));
    c.idx = pf_num(pf_pick(10 * s));
    c.vet = pf_pick(9 * s);
    c.acc = pf_num(pf_pick(11 * s));
    c.val = pf_num(pf_pick(10 * s));
    c.tiny = pf_pick(9 * s);
    float g = pl_px1(&c, PL_GAP);
    float x0 = snap(cx - pl_px(&c, PL_W) / 2), x1 = x0 + pl_px(&c, PL_W), y1 = snap(bottom);

    int armed = 0, supply = 0, cargo = 0, fuel = 0;
    for (u32 i = 0; i < m->n; i++) {
        armed |= pl_armed(&m->u[i]);
        supply |= m->u[i].has_supply;
        cargo |= m->u[i].passenger[0] != 0;
        fuel |= m->u[i].has_fuel;
    }
    int supply_only = !armed && supply;
    float uy = y1 - pl_chip_h(&c, cargo, fuel);              /* top of the units row */
    float wy1 = uy - g, wy = wy1 - pl_px(&c, PL_WH);           /* weapons row */
    float y0 = armed || supply ? wy : uy;

    memset(&g_pl_hits, 0, sizeof g_pl_hits);
    g_pl_hits.shown = 1;
    pl_set(g_pl_hits.frame, x0, y0, x1, y1);

    /* weapons row: weapon blocks, or supply for supply vehicles, or nothing for unarmed units */
    int detail[PM_COLS] = {0};
    if (supply_only) {
        float tx0 = m->sup_toggles ? snap(x1 - 3 * pl_px(&c, PL_TOG) - 2 * g) : x1 + g;
        pl_supply(d, &c, m, x0, wy, tx0 - g, wy1);
        if (m->sup_toggles) {
            g_pl_hits.sup_shown = 1;
            for (u32 k = 0; k < 3; k++) {
                float bx0, bx1;
                pl_cell(tx0, x1, g, k, 3, &bx0, &bx1);
                pl_supply_toggle(d, &c, pl_sup_label[k], m->sup_on[k], bx0, wy, bx1, wy1);
                pl_set(g_pl_hits.sup[k], bx0, wy, bx1, wy1);
            }
        }
    } else if (armed) {
        for (u32 k = 0; k < PM_COLS; k++) {
            float cx0, cx1;
            pl_cell(x0, x1, g, k, PM_COLS, &cx0, &cx1);
            detail[k] = pl_detail_on(m, k);
            pl_weapon(d, &c, m, k, detail[k], cx0, wy, cx1, wy1);
            for (u32 i = 0; i < m->n; i++) g_pl_hits.col_shown[k] |= m->u[i].w[k].valid;
            pl_set(g_pl_hits.col[k], cx0, wy, cx1, wy1);
        }
    }

    /* identity block */
    float idx1 = x0 + pl_px(&c, PL_ID);
    pd_rect(d, x0, uy, idx1, y1, PX_BLOCK);
    pl_set(g_pl_hits.name, x0, uy, idx1, y1);
    {
        float pad = pl_px(&c, 9), base = pl_base(c.name, uy, y1);
        char xn[8] = {0}, nm[96];
        if (m->n > 1) { xn[0] = 'x'; xn[1] = (char)('0' + m->n); }
        float xw = m->n > 1 ? pl_text_w(c.small, xn) + pl_px(&c, 5) : 0;
        float nx0 = x0 + pad;
        if (m->command) nx0 = pd_text(d, c.tiny, nx0, base, "CMD", PX_TEXT) + pl_px(&c, 5);
        const char *name = m->name[0] ? pl_up(nm, sizeof nm, m->name) : "-";
        const pf_size *nf = c.name;     /* a long name steps down a size before it is cut */
        if (pl_text_w(nf, name) > idx1 - pad - xw - nx0) nf = pf_pick(12 * s);
        float nx = pl_text_fit(d, nf, nx0, base, name, idx1 - pad - xw - nx0, PX_NAME);
        if (m->n > 1) pd_text(d, c.small, nx + pl_px(&c, 5), base, xn, PX_MUTE);
    }

    /* unit chips */
    for (u32 i = 0; i < m->n; i++) {
        float cx0, cx1;
        pl_cell(idx1 + g, x1, g, i, m->n, &cx0, &cx1);
        pl_chip(d, &c, m, i, cargo, fuel, cx0, uy, cx1, y1);
    }

    /* hover: whichever clickable part the mouse is over */
    if (g_ui_mouse_ok) {
        float mx = g_ui_mouse[0], my = g_ui_mouse[1];
        const float *h = 0;
        for (u32 k = 0; k < PM_COLS && !h; k++)
            if (g_pl_click.col[k] && g_pl_hits.col_shown[k] && !supply_only && pl_in(g_pl_hits.col[k], mx, my))
                h = g_pl_hits.col[k];
        for (u32 k = 0; k < 3 && !h; k++)
            if (g_pl_click.sup[k] && g_pl_hits.sup_shown && pl_in(g_pl_hits.sup[k], mx, my)) h = g_pl_hits.sup[k];
        for (u32 i = 0; i < 4 && !h; i++)
            if (g_pl_click.cargo[i] && g_pl_hits.cargo_shown[i] && pl_in(g_pl_hits.cargo[i], mx, my)) h = g_pl_hits.cargo[i];
        if (!h && g_pl_click.name && pl_in(g_pl_hits.name, mx, my)) h = g_pl_hits.name;
        if (h) pl_hover(d, h[0], h[1], h[2], h[3], c.t);
    }

    /* fire detail above the weapon blocks, bottoms in line */
    if (armed)
        for (u32 k = 0; k < PM_COLS; k++) {
            if (!detail[k]) continue;
            float cx0, cx1;
            pl_cell(x0, x1, g, k, PM_COLS, &cx0, &cx1);
            float top = pl_detail(d, &c, m, k, cx0, cx1, y0 - g);
            g_pl_hits.detail_shown[k] = 1;
            pl_set(g_pl_hits.detail[k], cx0, top, cx1, y0);
        }

    /* tooltip naming the chip readout under the mouse, drawn last so nothing covers it */
    if (g_ui_mouse_ok) pl_tooltip(d, &c, m, g_ui_mouse[0], g_ui_mouse[1], x0, x1);
}

#endif
