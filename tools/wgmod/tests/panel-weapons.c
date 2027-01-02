/* Native 32-bit UI weapon records through the production reader, without engine lookups. */
#define main panel_render_main
#include "panel.c"
#undef main
#undef W

#define CHECK(x) do { if (!(x)) { printf("FAIL panel weapons line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static pm_sim_unit snapshot;
static int have_snapshot = 1;
static const pm_sim_unit *pm_sim_view(u32 slot, const u8 *data)
{
    (void)slot; (void)data;
    return have_snapshot ? &snapshot : 0;
}
static void wide_text(u32 handle, char *out, u32 cap)
{
    static const char *names[] = {"M61", "AIM-54", "AIM-9", "ALT"};
    snprintf(out, cap, "%s", handle < 4 ? names[handle] : "?");
}
#include "modules/panel/panel_weapons.h"

static u8 data[0x28], turrets[3 * 0x28], weapons[3][2 * 0x34];
static pm_model model;

static void mount(u32 t, u32 w, int group, u32 stock, u32 name)
{
    u8 *wp = weapons[t] + w * 0x34;
    *(u32 *)(wp + 4) = name;
    *(int *)(wp + 0x1C) = group;
    *(u32 *)(wp + 0x20) = stock;
    *(u32 *)(wp + 0x24) = 100 + name;
    wp[0x28] = 1;
}

static void reset(void)
{
    memset(data, 0, sizeof data);
    memset(turrets, 0, sizeof turrets);
    memset(weapons, 0, sizeof weapons);
    memset(&snapshot, 0, sizeof snapshot);
    memset(&model, 0, sizeof model);
    have_snapshot = 1;
    model.n = 1;
    snapshot.nt = 3;
    *(u8 **)(data + 0x20) = turrets;
    *(u32 *)(data + 0x24) = 3;
    const int groups[] = {0, 2, 3}; /* Tomcat's SalvoStockIndex_ForInterface, including the hole at 1. */
    for (u32 t = 0; t < 3; t++) {
        u8 *tur = turrets + t * 0x28;
        *(u8 **)(tur + 0x20) = weapons[t];
        *(u32 *)(tur + 0x24) = 1;
        mount(t, 0, groups[t], (u32)groups[t], t);
        snapshot.first[t] = (u8)(2 * t);
        snapshot.nw[t] = 1;
        snapshot.t[t].ok = 1;
        pm_sim_wpn *s = &snapshot.w[2 * t];
        s->stock = 1; s->per = 1; s->shots = 2; s->loaded = 2; s->cap = 2; s->last = -1;
    }
}

int main(void)
{
    CHECK(sizeof(void *) == 4);
    reset();
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.wicon[0] == 100 && model.wicon[1] == 101 && model.wicon[2] == 102);
    for (u32 c = 0; c < 3; c++) {
        CHECK(model.u[0].w[c].valid && model.u[0].w[c].rounds == 2);
        CHECK(model.wcol[c][0] == c + 1);
    }
    CHECK(!strcmp(model.wname[2], "AIM-9"));

    /* Each unit in the stack uses the same compacted columns without overwriting names or toggle pairs. */
    model.n = 2;
    pm_unit_weapons(&model, 1, data, 10, 0);
    CHECK(model.u[1].w[2].valid && model.u[1].w[2].rounds == 2);
    CHECK(model.wcol[2][0] == 3 && !strcmp(model.wname[2], "AIM-9"));

    /* Empty ammo, off, and unavailable sim data never hide a mounted weapon. */
    memset(&model.u[0], 0, sizeof model.u[0]);
    snapshot.w[4].loaded = 0;
    weapons[2][0x28] = 0;
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.u[0].w[2].valid && !model.u[0].w[2].on && model.u[0].w[2].rounds == 0);
    CHECK(!strcmp(model.wname[2], "AIM-9") && model.wcol[2][0] == 3);
    memset(&model.u[0], 0, sizeof model.u[0]);
    have_snapshot = 0;
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.u[0].w[2].valid && model.u[0].w[2].rounds == -1);
    CHECK(!strcmp(model.wname[2], "AIM-9"));

    reset();
    pm_unit_weapons(&model, 0, data, 10, 1);
    CHECK(model.u[0].w[2].valid && model.u[0].w[2].rounds == -1 && model.u[0].w[2].cap == 2);

    /* Sort by interface group, not traversal order or +0x20 stock ID. Native click pairs follow this map. */
    reset();
    mount(0, 0, 3, 0, 2);
    mount(1, 0, 0, 7, 0);
    mount(2, 0, 2, 31, 1);
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(!strcmp(model.wname[0], "M61") && !strcmp(model.wname[1], "AIM-54"));
    CHECK(!strcmp(model.wname[2], "AIM-9"));
    CHECK(model.wcol[0][0] == 3 && model.wcol[1][0] == 1 && model.wcol[2][0] == 2);

    /* Different native groups can share +0x20 (ships); keep their cards and real ammo separate. */
    reset();
    mount(1, 0, 2, 0, 1);
    mount(2, 0, 3, 0, 2);
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(!strcmp(model.wname[0], "M61") && !strcmp(model.wname[1], "AIM-54"));
    CHECK(!strcmp(model.wname[2], "AIM-9"));
    CHECK(model.wcol[0][0] == 1 && model.wcol[1][0] == 2 && model.wcol[2][0] == 3);
    CHECK(model.u[0].w[1].rounds == 2 && model.u[0].w[2].rounds == 2);

    /* Alternate firing modes in one interface group share a card and stock; the active mode names it. */
    reset();
    mount(1, 1, 2, 2, 3);
    *(u32 *)(turrets + 0x28 + 0x24) = 2;
    *(int *)(turrets + 0x28 + 4) = 1;
    snapshot.nw[1] = 2;
    snapshot.w[3] = snapshot.w[2];
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(!strcmp(model.wname[1], "ALT") && model.u[0].w[1].rounds == 2);
    CHECK(model.wicon[1] == 103);
    CHECK(model.wcol[1][0] == 2 && model.wcol[1][1] == 2 && model.wcol[2][0] == 3);

    /* A negative interface group is hidden even when its stock ID looks like a valid column. */
    reset();
    mount(1, 0, -1, 1, 1);
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.wcol[1][0] == 0 && model.wcol[2][0] == 2);
    CHECK(!strcmp(model.wname[1], "AIM-9") && !model.u[0].w[2].valid);

    /* More groups than widgets: retain the lowest three, including when encountered last. */
    reset();
    mount(0, 0, 100, 0, 0);
    mount(0, 1, 3, 3, 2);
    *(u32 *)(turrets + 0x24) = 2;
    mount(1, 0, 2, 2, 1);
    mount(2, 0, 0, 0, 0);
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.wcol[0][0] == 0 && model.wcol[0][1] == 3);
    CHECK(model.wcol[1][0] == 2 && model.wcol[2][0] == 1);

    reset();
    *(u32 *)(data + 0x24) = 17;
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(!model.u[0].w[0].valid);
    *(u32 *)(data + 0x24) = 3;
    *(u32 *)(turrets + 0x24) = 17;
    *(u8 **)(turrets + 0x28 + 0x20) = 0;
    pm_unit_weapons(&model, 0, data, 10, 0);
    CHECK(model.wcol[0][0] == 0 && model.wcol[1][0] == 0 && model.wcol[2][0] == 1);
    CHECK(!strcmp(model.wname[0], "AIM-9"));

    puts(fails ? "panel weapons: FAIL" : "panel weapons: sparse/sorted interface groups, stacks, ammo, hidden modes and toggle mapping pass");
    return fails != 0;
}
