/* UI-side weapon grouping and snapshot reading. Requires the panel model helpers and pm_sim_view. */
#ifndef WGMOD_PANEL_WEAPONS_H
#define WGMOD_PANEL_WEAPONS_H

/* Full load of a weapon from its sim stock (rounds), or 0. */
static int pm_cap(const pm_sim_wpn *W)
{
    return W && W->stock && W->per > 0 && W->cap > 0 ? W->cap / W->per : 0;
}

/* Rounds left in it, or 0. */
static int pm_left(const pm_sim_wpn *W)
{
    return W && W->stock && W->per > 0 && W->res >= 0 && W->loaded >= 0 ? (W->res + W->loaded) / W->per : 0;
}

/* Update 0x11E1110 groups by signed +0x1C, then assigns the first three groups in key order to widgets.
 * Group IDs need not be consecutive (the Tomcat uses 0, 2, 3). +0x20 instead supplies the ammo
 * deduplication bit index inside a group; it is not a HUD column. Keep the lowest PM_COLS visible groups. */
static u32 pm_weapon_groups(const u8 *tur, u32 nt, int groups[PM_COLS])
{
    u32 n = 0;
    for (u32 t = 0; t < nt; t++, tur += 0x28) {
        const u8 *wp = *(const u8 *const *)(tur + 0x20);
        u32 nw = *(const u32 *)(tur + 0x24);
        if (nw > 16 || !readable(wp, nw * 0x34)) continue;
        for (u32 w = 0; w < nw; w++, wp += 0x34) {
            int group = *(const int *)(wp + 0x1C);
            if (group < 0) continue;
            u32 c = 0;
            while (c < n && groups[c] < group) c++;
            if (c == PM_COLS || (c < n && groups[c] == group)) continue;
            if (n < PM_COLS) n++;
            for (u32 k = n - 1; k > c; k--) groups[k] = groups[k - 1];
            groups[c] = group;
        }
    }
    return n;
}

/* enemy: keep only what the game's panel shows for a unit that isn't own or allied (see the header). */
static void pm_unit_weapons(pm_model *pm, u32 slot, const u8 *wd, float now, int enemy)
{
    pm_unit *u = &pm->u[slot];
    const pm_sim_wpn *simw[PM_COLS] = {0, 0, 0}, *statew[PM_COLS] = {0, 0, 0};
    const pm_sim_tur *aim_t[PM_COLS] = {0, 0, 0};
    int stock[PM_COLS] = {-1, -1, -1}, rounds[PM_COLS] = {0, 0, 0}, cap[PM_COLS] = {0, 0, 0}, ns[PM_COLS] = {0, 0, 0};
    u32 seen[PM_COLS] = {0, 0, 0};
    float last[PM_COLS] = {-1, -1, -1}, ui_reload[PM_COLS] = {1, 1, 1};
    const pm_sim_unit *su = pm_sim_view(slot, wd);
    const u8 *tur = *(const u8 *const *)(wd + 0x20);
    u32 nt = *(const u32 *)(wd + 0x24);
    if (nt > 16 || !readable(tur, nt * 0x28)) return;
    int groups[PM_COLS];
    u32 ng = pm_weapon_groups(tur, nt, groups);
    for (u32 t = 0; t < nt; t++, tur += 0x28) {
        const u8 *wp = *(const u8 *const *)(tur + 0x20);
        u32 nw = *(const u32 *)(tur + 0x24);
        int active = *(const int *)(tur + 4);
        const pm_sim_tur *T = pm_sim_turret(su, t);
        if (nw > 16 || !readable(wp, nw * 0x34)) continue;
        for (u32 w = 0; w < nw; w++, wp += 0x34) {
            int group = *(const int *)(wp + 0x1C);
            u32 c = 0;
            while (c < ng && groups[c] != group) c++;
            if (c == ng) continue;
            if (slot == 0) pm->wcol[t][w] = (u8)(c + 1);
            pm_wpn *o = &u->w[c];
            int first = !o->valid;
            /* the first weapon of a column names it, unless its turret is using another weapon of the column */
            /* a ship's card can cover several turrets: an idle one must not replace the one that is engaging */
            int take = first || ((int)w == active && ((tur[0x14] & 0x80) || !o->engaged));
            if (take) {
                if (slot == 0) {
                    wide_text(*(const u32 *)(wp + 4), pm->wname[c], sizeof pm->wname[c]);
                    pm->wicon[c] = *(const u32 *)(wp + 0x24);
                }
                o->on = wp[0x28] != 0;
                o->engaged = (tur[0x14] & 0x80) && (active < 0 ? first : (int)w == active);
                o->hit = *(const int *)(tur + 0x10);
                o->aim = (float)*(const int *)(tur + 8) / 100.0f;
                ui_reload[c] = (float)*(const int *)(tur + 0xC) / 100.0f;
                aim_t[c] = T;
                statew[c] = pm_sim_weapon(su, t, w);
            }
            /* Weapons of one column usually share a stock (+0x20, the game's own index for this, 0x11DEC97): count each
             * stock once. A ship's launchers have one each. The timers follow the stock in use, and the reload starts
             * at the last shot of any weapon on it. */
            const pm_sim_wpn *W = pm_sim_weapon(su, t, w);
            int idx = *(const int *)(wp + 0x20), left = pm_left(W);
            u32 bit = 1u << (idx & 31);
            if (!(seen[c] & bit)) { seen[c] |= bit; ns[c]++; rounds[c] += left; cap[c] += pm_cap(W); }
            if (first || (idx != stock[c] && ((take && o->engaged) || (!o->engaged && left && !pm_left(simw[c]))))) {
                simw[c] = W; stock[c] = idx; last[c] = -1;
            }
            if (W && idx == stock[c] && W->last > last[c]) last[c] = W->last;
            if (!first) continue;
            o->valid = 1;
            o->rounds = -1;
        }
    }
    for (u32 c = 0; c < PM_COLS; c++) {
        pm_wpn *o = &u->w[c];
        if (o->hit < 0) o->hit = 0;
        if (o->hit > 100) o->hit = 100;
        if (o->aim < 0) o->aim = 0;
        if (o->aim > 1) o->aim = 1;
        if (!o->valid) continue;
        if (enemy) {
            /* the game's own bars: aim and reload progress, no counts, no times */
            o->rounds = -1;
            o->cap = cap[c];
            o->salvo_left = o->salvo_n = 0;
            o->reload = ui_reload[c] < 0 ? 0 : ui_reload[c] > 1 ? 1 : ui_reload[c];
            o->reload_s = o->aim_s = 0;
            continue;
        }
        pm_real(o, simw[c], last[c], now);
        if (ns[c] > 1 && o->rounds >= 0) { o->rounds = rounds[c]; o->cap = cap[c]; }
        pm_aim(o, aim_t[c], now);
        /* movement and stun belong to the unit; unknown without its turret, as before */
        pm_fire_status(o, statew[c], aim_t[c] ? su->moving : -1, aim_t[c] ? su->block : -1);
    }
}

#endif
