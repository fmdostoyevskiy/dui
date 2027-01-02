/* Exercise the native 32-bit module spans, identity checks and status offsets without running the game. */
#define main panel_render_main
#include "panel.c"
#undef main
#include <sys/mman.h>

/* Permit the host's non-PIE callback address in the otherwise identical image-address check. */
#undef IMAGE_HI
#define IMAGE_HI 0x10000000u
static int mapped_ptr(const void *p, u32 n) { return readable(p, n); }
static int probe_copy(void *dst, const void *src, u32 n) { if (!readable(src, n)) return 0; memcpy(dst, src, n); return 1; }
#include "modules/panel/panel_status.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL panel status line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static const u8 *current[4], *pending[4];
static u32 current_n = 4, pending_n = 4;
static void THISCALL spans(void *collection, module_span *a, module_span *b)
{
    (void)collection;
    a->p = (u32)current; a->n = current_n;
    b->p = (u32)pending; b->n = pending_n;
}

int main(void)
{
    CHECK(sizeof(void *) == 4);
    void *image = mmap((void *)0x01900000, 0x00800000, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (image == MAP_FAILED) { perror("map status tables"); return 1; }
    static u8 keys[0x220], unit[0x30], module[0x200];
    static u32 collection_vt[18], motion_vt[28];
    static const u32 *collection = collection_vt;
    *(u8 **)0x0201E6A0 = keys;
    *(u32 *)(keys + 0x38) = 1; *(u32 *)(keys + 0xA8) = 1;
    ((void **)0x02026F10)[1] = &collection;
    collection_vt[0x40/4] = (u32)spans;
    *(u32 *)(unit + 0x20) = *(u32 *)(module + 8) = 0x10002;
    current[2] = module;
    CHECK(pm_sim_module(unit, 0x38) == module);
    current[2] = 0; pending[2] = module;
    CHECK(pm_sim_module(unit, 0x38) == module);
    pending_n = 2;
    CHECK(!pm_sim_module(unit, 0x38));
    pending_n = 4;
    *(u32 *)(module + 8) = 0x20002;   /* recycled slot, different generation */
    CHECK(!pm_sim_module(unit, 0x38));
    CHECK(pm_unit_block(unit) == -1);
    *(u32 *)(module + 8) = 0x10002;
    /* Another unit's module still in the current slot: the pending one is the unit's. */
    static u8 stale[0x200];
    *(u32 *)(stale + 8) = 0x20002; *(u32 *)stale = *(u32 *)module = 0x019B5B08;
    current[2] = stale; pending[2] = module;
    CHECK(pm_sim_module(unit, 0x38) == module && sim_module(0, 0x38, 0x10002, 0x019B5B08) == module);
    CHECK(sim_module(0, 0x38, 0x20002, 0x019B5B08) == stale && !sim_module(0, 0x38, 0x10002, 0x019B5B0C));
    CHECK(!sim_module(0, 0x38, 0x30002, 0x019B5B08) && !sim_module(0, 0x38, ~0u, 0x019B5B08));
    current[2] = 0;

    *(u32 *)module = 0x019B5B08;
    CHECK(pm_unit_block(unit) == PM_BLOCK_NONE);
    module[0x1C7] = 1;
    CHECK(pm_unit_block(unit) == PM_BLOCK_STUNNED);
    module[0x1D1] = 1;
    CHECK(pm_unit_block(unit) == PM_BLOCK_STUNNED);
    module[0x1C7] = 0;
    CHECK(pm_unit_block(unit) == PM_BLOCK_DISABLED);
    module[0x1D1] = 0; module[0x1C6] = 1;
    CHECK(pm_unit_block(unit) == PM_BLOCK_DISABLED);

    *(u32 **)module = motion_vt;
    motion_vt[0x6C/4] = 0x00B17250;
    *(u32 *)(module + 0x170) = 7;
    CHECK(pm_moving(unit) == 1);
    *(u32 *)(module + 0x170) = 0;
    CHECK(pm_moving(unit) == 0);
    motion_vt[0x6C/4] = 0x00CE1E60;
    const u32 still[] = {2, 3, 10, 17};
    for (u32 i = 0; i < sizeof still / sizeof still[0]; i++) {
        *(u32 *)(module + 0x160) = still[i];
        CHECK(pm_moving(unit) == 0);
    }
    *(u32 *)(module + 0x160) = 4;
    CHECK(pm_moving(unit) == 1);
    motion_vt[0x6C/4] = 0;
    CHECK(pm_moving(unit) == -1);
    *(u32 *)(keys + 0xA8) = 256;
    CHECK(pm_moving(unit) == -1);

    /* The sim-thread capture: turret/weapon layout, values, alignment, unit status and the size limits. */
    {
        static u8 mgr[0xD0], bridge[0x24], tur0[0x140], tur1[0x140], weps0[2 * 0x70], weps1[0x70], stock[0x30];
        static u8 mount[0x20], ammo[0xD4];
        static const u8 *turs[2] = {tur0, tur1};
        static pm_sim_unit s;
        for (u32 i = 0; i < 3; i++) *(u32 *)(bridge + 0x18 + 4 * i) = 0x7000 + 0x100 * i;
        *(const u8 ***)(mgr + 0x20) = (const u8 **)turs; *(u32 *)(mgr + 0x24) = 2;
        *(u8 **)(tur0 + 0x20) = weps0; *(u32 *)(tur0 + 0x24) = 2;
        *(u8 **)(tur1 + 0x20) = weps1; *(u32 *)(tur1 + 0x24) = 1;
        *(u8 **)(tur0 + 0xB8) = unit; *(u8 **)(tur1 + 0xB8) = unit;
        *(u32 *)(tur0 + 0x84) = 2; *(float *)(tur0 + 0x28) = 14; *(float *)(tur0 + 0x2C) = 10;
        *(u32 *)(tur1 + 0x84) = 9;
        *(u32 *)tur1 = 0x019BEF94; *(u8 **)(tur1 + 0x80) = weps1; tur1[0x88] = 1; *(u32 *)(tur1 + 0x120) = 3;
        u8 *w1 = weps0 + 0x70;
        *(float *)(w1 + 0x30) = 5; *(u8 **)(w1 + 0x6C) = stock; *(u8 **)(w1 + 0x14) = mount; w1[0x69] = 1;
        *(u8 **)(mount + 0xC) = ammo; *(float *)(ammo + 0x5C) = 2; *(float *)(ammo + 0xD0) = 20;
        *(int *)stock = 40; *(int *)(stock + 8) = 4; *(int *)(stock + 0x10) = 2; *(int *)(stock + 0x14) = 2;
        *(int *)(stock + 0x18) = 60; *(float *)(stock + 0x20) = 7; *(int *)(stock + 0x28) = 3; *(int *)(stock + 4) = 1;
        *(u32 *)(module + 8) = 0x10002;            /* the damage module from above, still disabled (+0x1C6) */
        *(u32 *)module = 0x019B5B08;
        pm_sim_capture(mgr, &s);
        CHECK(s.nt == 2 && s.nw[0] == 2 && s.nw[1] == 1 && s.first[1] == 2);
        const void *buf[3];
        bridge_buffers(bridge, buf);
        CHECK(buf[0] == (void *)0x7000 && buf[2] == (void *)0x7200);
        CHECK(s.t[0].ok && s.t[0].state == 2 && s.t[0].end == 14 && s.t[0].start == 10 && s.t[1].state == -1);
        const pm_sim_wpn *sw = pm_sim_weapon(&s, 0, 1);
        CHECK(sw && sw->stock && sw->res == 40 && sw->loaded == 4 && sw->per == 2 && sw->cap == 60);
        CHECK(sw->last == 5 && sw->ready == 7 && sw->guid_wait && sw->disabled && sw->unstabilised);
        CHECK(sw->base_shot == 2 && sw->base_salvo == 20 && !sw->align);
        CHECK(!pm_sim_weapon(&s, 0, 0)->stock && pm_sim_weapon(&s, 1, 0)->align);
        CHECK(s.block == PM_BLOCK_DISABLED && s.moving == -1);   /* movement key left out of range above */
        /* limits: more than PM_SIM_W weapons, a bogus count, an unreadable turret */
        static u8 big[16 * 0x70];
        *(u8 **)(tur0 + 0x20) = big; *(u32 *)(tur0 + 0x24) = 16;
        pm_sim_capture(mgr, &s);
        CHECK(s.nw[0] == 16 && s.nw[1] == 0 && !pm_sim_weapon(&s, 1, 0));
        *(u32 *)(tur0 + 0x24) = 17;
        pm_sim_capture(mgr, &s);
        CHECK(s.nw[0] == 0 && s.nw[1] == 1);
        turs[0] = 0;
        pm_sim_capture(mgr, &s);
        CHECK(!pm_sim_turret(&s, 0) && pm_sim_weapon(&s, 1, 0) && s.block == PM_BLOCK_DISABLED);
        *(u32 *)(mgr + 0x24) = 0x40000000;
        pm_sim_capture(mgr, &s);
        CHECK(s.nt == 0 && s.moving == -1 && s.block == -1);
    }
    munmap(image, 0x00800000);
    if (!fails) puts("panel status: current/pending modules, recycled IDs, stun/disable priority, movement predicates and sim capture pass");
    return fails != 0;
}
