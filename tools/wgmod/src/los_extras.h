/* Query-side supply radius, weapon envelopes and hull sector. Independent of optics/LOS sweeps.
 * Only copied values cross to the render thread; no retained module pointers. */
#include "text_ascii.h"
#define LOS_WEAPON_MAX 8          /* distinct weapons; each draws a maximum and maybe a minimum */
#define LOS_WEAPON_NAME 32
#define LOS_WEAPON_MAX_RINGS (LOS_WEAPON_MAX*2)
#define LOS_EXTRA_SEGMENTS 60
#define LOS_EXTRA_RING_POINTS ((LOS_EXTRA_SEGMENTS+1)*2)
#define LOS_ARMOR_POINTS 86 /* 25 arc pairs, two sides of nine pairs each */
#define LOS_ARMOR_LENGTH 337.5f /* tactical metres; display choice, not an armor rule */
/* Armor first, then every ring's strip, then four caption corners per weapon ring. */
#define LOS_EXTRA_MAX_POINTS (LOS_ARMOR_POINTS + LOS_WEAPON_MAX_RINGS*(LOS_EXTRA_RING_POINTS+4))
typedef struct { float radius; u32 weapon, minimum; } los_weapon_ring;
/* The supply radius is a WPN ring of its own: rings[0] when supply is 1,
 * yellow, uncaptioned, and its weapon is this index past every name. */
#define LOS_SUPPLY_RING LOS_WEAPON_MAX
typedef struct {
    u32 flags, id, tick, started, next, total, count, overflow, armor, supply, weapons;
    float origin[3], forward[2], threshold, units;
    float axes[4]; /* view axes (view.h) of the captions; not part of los_extras_equal */
    los_weapon_ring rings[LOS_WEAPON_MAX_RINGS];
    char names[LOS_WEAPON_MAX][LOS_WEAPON_NAME]; /* per weapon; supply has none */
} los_extras_header;
typedef struct {
    los_extras_header header;
    los_overlay_point points[LOS_EXTRA_MAX_POINTS];
} los_extras_frame;
static los_extras_frame g_los_extras_work, g_los_extras_published;
static volatile u32 g_los_extras_exchange;
static volatile u32 g_los_extras_authorized_id = 0xFFFFFFFFu;
/* The way of the selected unit (glide.h), for everything drawn around it. */
static wg_glider g_los_way_work = {0xFFFFFFFFu,{{0,0,0},{0,0,0},0,0},0,0};
static wg_glide g_los_way_published;
static volatile u32 g_los_way_exchange;
static void los_way_step(const los_unit *unit, long long now)
{
    if (!unit->has_position || !__sync_bool_compare_and_swap(&g_los_way_exchange,0,1)) return;
    glider_step(&g_los_way_work,unit->id,unit->position,los_units_per_metre(),now);
    g_los_way_published = g_los_way_work.way;
    __sync_lock_release(&g_los_way_exchange);
}
static const float *g_los_front_threshold = (const float *)0x1DA7C50;

/* A80408 registers ModernWarfareSupplyControllerName at +1B0. The instance
 * constructor CF33B0 resolves descriptor SupplyRange (+24), falling back to
 * SupplyDescriptor->DefaultSupplyRange, into instance+24 in world units.
 * Read that resolved radius so trucks, helicopters, ships and FOBs use their
 * own data. Module presence identifies a supplier even when its radius is bad. */
#define LOS_SUPPLY_MODULE_VT 0x19B9F60
static const u8 *los_supply_module(u32 id)
{
    const u8 *module = module_view(0x1B0,id,0x28);
    return module && *(const u32 *)module == LOS_SUPPLY_MODULE_VT ? module : 0;
}

/* Front armor as the game shows it is BaseBlindage - 4: raw 4 is 0 (unarmored),
 * infantry is 2-3, M113A1 5 (1), T-80U 24 (20). The sim damage module's key is
 * [201E6A0]+38 (A7F9F6, DamageControllerName). TModernWarfareDamageModule
 * (vtable 19B5B08) keeps its descriptor at +4, and CA0990 walks the front armor
 * exactly like this: descriptor +18 CommonDamageDescriptor (C9D857), +6C
 * BlindageProperties (C9D7D8), +C ArmorDescriptorFront (C9D5D7), +18
 * BaseBlindage (A752A6). Returns -1 when anything is missing. */
#define LOS_DAMAGE_MODULE_VT 0x19B5B08
#define LOS_ARMOR_DISPLAY_OFFSET 4
static int los_front_armor(u32 id)
{
    const u8 *module = module_view(0x38,id,0x28);
    if (!module || *(const u32 *)module != LOS_DAMAGE_MODULE_VT) return -1;
    const u8 *descriptor = (const u8 *)*(const u32 *)(module+4);
    if (!mapped_ptr(descriptor,0x1C)) return -1;
    const u8 *common = (const u8 *)*(const u32 *)(descriptor+0x18);
    if (!mapped_ptr(common,0x70)) return -1;
    const u8 *blindage = (const u8 *)*(const u32 *)(common+0x6C);
    if (!mapped_ptr(blindage,0x10)) return -1;
    const u8 *front = (const u8 *)*(const u32 *)(blindage+0xC);
    if (!mapped_ptr(front,0x1C)) return -1;
    u32 raw = *(const u32 *)(front+0x18);
    return raw > 1000 ? -1 : (int)raw-LOS_ARMOR_DISPLAY_OFFSET;
}

static u32 los_extras_ring_base(const los_extras_header *h)
{ return h->armor ? LOS_ARMOR_POINTS : 0; }
static u32 los_extras_label_base(const los_extras_header *h)
{ return los_extras_ring_base(h)+h->count*LOS_EXTRA_RING_POINTS; }
/* Weapon rings carry captions; the supply radius (rings[0] if any) does not. */
static u32 los_extras_total(const los_extras_header *h)
{ return los_extras_label_base(h)+(h->count-h->supply)*4; }
/* Caption angle of ring i (los_overlay_ring_direction index): six places 60
 * degrees apart, as the detection captions, then the same set turned 30. */
static u32 los_extras_label_angle(u32 i)
{ return (30+i*60+(i/6)*30)%LOS_OVERLAY_RING; }

static void los_weapon_add_ring(los_extras_header *out, float radius, u32 weapon, u32 minimum)
{
    if (!los_finite(radius) || radius <= 0) return;
    for (u32 i = 0; i < out->count; i++)
        if (out->rings[i].radius == radius && out->rings[i].weapon == weapon &&
            out->rings[i].minimum == minimum) return;
    if (out->count == LOS_WEAPON_MAX_RINGS) { out->overflow = 1; return; }
    los_weapon_ring *ring = &out->rings[out->count++];
    ring->radius = radius; ring->weapon = weapon; ring->minimum = minimum;
}

/* The weapon's own panel entry starts at W+34 (6368C0: lea eax,[ecx+34]) and
 * D86840 copies its +4 string handle, the name the weapon panel shows, into
 * the UI turret. Node: +C wide inline buffer (capacity < 8) or pointer, +1C
 * length, +20 capacity (see panel_model.h). */
static void los_weapon_name(const u8 *weapon, char *out)
{
    u32 n = 0;
    const u8 *node = (const u8 *)*(const u32 *)(weapon+0x38);
    if (mapped_ptr(node,0x24)) {
        u32 length = *(const u32 *)(node+0x1C), capacity = *(const u32 *)(node+0x20);
        const unsigned short *text = capacity >= 8 ?
            (const unsigned short *)*(const u32 *)(node+0xC) : (const unsigned short *)(node+0xC);
        if (length <= 200 && mapped_ptr(text,length*2))
            for (u32 i = 0; i < length && n+1 < LOS_WEAPON_NAME; i++) out[n++] = wg_ascii(text[i]);
    }
    while (n && out[n-1] == ' ') n--;
    out[n] = 0;
}

/* One weapon: its maximum and, when it has one, its minimum. A second weapon
 * with the same name and maximum (twin mounts, a shared stock) adds nothing. */
static void los_weapon_add(los_extras_header *out, const char *name, float max, float min)
{
    for (u32 w = 0; w < out->weapons; w++) {
        if (!same_text(out->names[w],name)) continue;
        for (u32 i = 0; i < out->count; i++)
            if (out->rings[i].weapon == w && !out->rings[i].minimum && out->rings[i].radius == max) return;
    }
    if (out->weapons == LOS_WEAPON_MAX) { out->overflow = 1; return; }
    u32 w = out->weapons++;
    u32 n = 0;
    for (; name[n] && n+1 < LOS_WEAPON_NAME; n++) out->names[w][n] = name[n];
    out->names[w][n] = 0;
    los_weapon_add_ring(out,max,w,0);
    if (min > 0 && min < max) los_weapon_add_ring(out,min,w,1);
}

/* Each sim weapon keeps its own weapon-panel entry at W+34 (D8A5FA copies
 * it into the UI turret in weapon order), so W+50 is the entry's +1C
 * interface group: CE179E copies it from mounted SalvoStockIndex_ForInterface
 * (+18, registered at CE4FA2). The panel (11E1110) hides groups below 0 and
 * shows the lowest three; only weapons of those columns get rings. */
#define LOS_WEAPON_COLUMNS 3
static u32 los_weapon_columns(const u32 *turrets, u32 count, int columns[LOS_WEAPON_COLUMNS])
{
    u32 n = 0;
    for (u32 t = 0; t < count; t++) {
        const u8 *turret = (const u8 *)turrets[t];
        if (!mapped_ptr(turret,0x28)) continue;
        const u8 *weapons = (const u8 *)*(const u32 *)(turret+0x20);
        u32 nw = *(const u32 *)(turret+0x24);
        if (nw > 16 || (nw && !mapped_ptr(weapons,nw*0x70))) continue;
        for (u32 w = 0; w < nw; w++) {
            int group = *(const int *)(weapons+w*0x70+0x50);
            if (group < 0) continue;
            u32 c = 0;
            while (c < n && columns[c] < group) c++;
            if (c == LOS_WEAPON_COLUMNS || (c < n && columns[c] == group)) continue;
            if (n < LOS_WEAPON_COLUMNS) n++;
            for (u32 k = n-1; k > c; k--) columns[k] = columns[k-1];
            columns[c] = group;
        }
    }
    return n;
}

static void los_weapon_ranges(los_extras_header *out, const u8 *manager)
{
    if (!mapped_ptr(manager,0x28) || *(const u32 *)manager != 0x19BF3A8) return;
    const u32 *turrets = (const u32 *)*(const u32 *)(manager+0x20);
    u32 count = *(const u32 *)(manager+0x24);
    if (count > 16 || (count && !mapped_ptr(turrets,count*4))) return;
    int columns[LOS_WEAPON_COLUMNS];
    u32 shown = los_weapon_columns(turrets,count,columns);
    /* Column order, so each weapon's shade follows its place on the panel. */
    for (u32 c = 0; c < shown; c++)
    for (u32 t = 0; t < count; t++) {
        const u8 *turret = (const u8 *)turrets[t];
        if (!mapped_ptr(turret,0x28)) continue;
        const u8 *weapons = (const u8 *)*(const u32 *)(turret+0x20);
        u32 n = *(const u32 *)(turret+0x24);
        if (n > 16 || (n && !mapped_ptr(weapons,n*0x70))) continue;
        for (u32 w = 0; w < n; w++) {
            const u8 *weapon = weapons+w*0x70;
            if (*(const int *)(weapon+0x50) != columns[c]) continue;
            /* Weapons the player switched off on the weapon panel draw no ring.
             * The toggle reaches turret 0xD8FB90 -> 0xCE1360, which sets W+0 to
             * 1 (2 while it still guides a missile) and back to 0; the panel's
             * enabled byte is W+0x5C = (W+0 == 0) (0xCE1753). */
            if (*(const u32 *)weapon) continue;
            const u8 *mounted = (const u8 *)*(const u32 *)(weapon+0x14);
            if (!mapped_ptr(mounted,0x10)) continue;
            const u8 *ammo = (const u8 *)*(const u32 *)(mounted+0xC);
            if (!mapped_ptr(ammo,0x88)) continue;
            /* C2F81D..896: PorteeMaximale/Minimale at +6C/+70,
             * TBA at +74/+78, HA at +7C/+80. Native distance, not metres.
             * One envelope per weapon: the ground range, or for a weapon with
             * none (anti-air) its longer air range. Switched-on weapons show
             * even if crit-disabled (W+0x69), empty or reloading. */
            float max = 0, min = 0;
            for (u32 category = 0; category < 3; category++) {
                float hi = *(const float *)(ammo+0x6C+category*8);
                float lo = *(const float *)(ammo+0x70+category*8);
                if (!los_finite(hi) || hi <= 0 || !los_finite(lo) || lo < 0 || lo > hi) continue;
                if (hi > max) { max = hi; min = lo; }
                if (category == 0) break;
            }
            if (max <= 0) continue;
            char name[LOS_WEAPON_NAME];
            los_weapon_name(weapon,name);
            los_weapon_add(out,name,max,min);
        }
    }
}

static int los_extras_prepare(los_extras_header *out, const u8 *shooter, u32 flags)
{
    memset(out,0,sizeof *out);
    los_unit unit;
    los_capture_unit(&unit,(u8 *)shooter,0);
    out->flags = flags & (LOS_CONTROL_WEAPONS | LOS_CONTROL_ARMOR);
    if (!out->flags) return 0;
    out->units = los_units_per_metre();
    view_axes(out->axes);
    if (!unit.has_position || !(out->units > 0)) return 0;
    for (u32 i = 0; i < 3; i++) if (!los_finite(unit.position[i])) return 0;
    out->id = unit.id;
    memcpy(out->origin,unit.position,sizeof out->origin);
    /* WPN shows a supplier's radius first, then any weapons it carries.
     * Empty/disabled supply still has the same geometric reach; this does not
     * promise an active transfer. A bad radius draws nothing. */
    if (out->flags & LOS_CONTROL_WEAPONS) {
        const u8 *supply = los_supply_module(unit.id);
        if (supply) {   /* module_view checked it maps 0x28 bytes, the radius at +0x24 included */
            los_weapon_add_ring(out,*(const float *)(supply+0x24),LOS_SUPPLY_RING,0);
            out->supply = out->count;
        }
        /* A80670 registers WeaponManagerControllerName at +208, and DA0225..25A resolves that module table. Read
         * there, it does not depend on the custom panel's hook. */
        los_weapon_ranges(out,module_view(0x208,unit.id,0x28));
    }
    /* Below 2 front armor (unarmored, infantry, light vehicles) the facing
     * hardly matters, so no cone; also none if the armor can't be read. A
     * supplier without ground optics (a FOB) gets none either: blind units
     * reach this only as suppliers, for their radius. */
    if ((out->flags & LOS_CONTROL_ARMOR) && unit.spatial_kind < 4 &&
        los_ground_optical_strength(unit.id) > 0 && los_front_armor(unit.id) >= 2) {
        const u8 *spatial = (const u8 *)unit.spatial;
        /* B51F70 stores 540AE0's world-to-hull rotation at +A0/+B0/+C0;
         * B54BE3 copies it into the armor query. The first ROW is the hull's
         * longitudinal world axis (+A0/+A4/+A8). Reading +B0 for Y instead
         * mirrors turns on flat ground and mixes axes on slopes. Incoming
         * -X is front (C84253), so the display points along positive hull X. */
        float x = *(const float *)(spatial+0xA0), y = *(const float *)(spatial+0xA4);
        float squared = x*x+y*y, threshold = *g_los_front_threshold;
        if (los_finite(squared) && squared > .0001f && squared < 4 &&
            los_finite(threshold) && threshold > 0 && threshold <= 1) {
            float length = wg_sqrt(squared);
            out->forward[0] = x/length; out->forward[1] = y/length;
            out->threshold = threshold; out->armor = 1;
        }
    }
    out->total = los_extras_total(out);
    return 1;
}

static int los_extras_equal(const los_extras_header *a, const los_extras_header *b)
{
    if (a->flags != b->flags || a->id != b->id || a->count != b->count || a->weapons != b->weapons ||
        a->armor != b->armor || a->supply != b->supply ||
        a->units != b->units || a->threshold != b->threshold) return 0;
    for (u32 i = 0; i < 3; i++) if (!los_close(a->origin[i],b->origin[i],a->units)) return 0;
    for (u32 i = 0; i < 2; i++) if (!los_close(a->forward[i],b->forward[i],.002f)) return 0;
    for (u32 i = 0; i < a->count; i++)
        if (a->rings[i].radius != b->rings[i].radius || a->rings[i].weapon != b->rings[i].weapon ||
            a->rings[i].minimum != b->rings[i].minimum) return 0;
    for (u32 i = 0; i < a->weapons; i++) if (!same_text(a->names[i],b->names[i])) return 0;
    return 1;
}

static void los_extras_copy_frame(los_extras_frame *to, const los_extras_frame *from)
{
    to->header = from->header;
    memcpy(to->points,from->points,from->header.next*sizeof from->points[0]);
}

static void los_extras_sample(los_extras_frame *frame, u32 index)
{
    const los_extras_header *h = &frame->header;
    los_overlay_point *p = &frame->points[index];
    float x, y, width = h->units*2;
    if (h->armor && index < LOS_ARMOR_POINTS) {
        /* Fixed LOS_ARMOR_LENGTH display extent; only the opening describes armor.
         * Interpolate sin(angle), derive cos: endpoints exactly obey the live
         * sector threshold without needing inverse trig or a runtime CRT. */
        float s, c, r = h->units*LOS_ARMOR_LENGTH;
        if (index < 50) {
            s = h->threshold*((float)(index/2)/12-1);
            r += index & 1 ? width : -width;
        } else {
            u32 side = (index-50)/18, pair = (index-50)%18;
            s = side ? h->threshold : -h->threshold;
            r *= (float)(pair/2)/8;
            c = wg_sqrt(1-s*s);
            float offset = pair & 1 ? width : -width;
            x = c*r-s*offset; y = s*r+c*offset;
            goto rotate;
        }
        c = wg_sqrt(1-s*s);
        x = c*r; y = s*r;
rotate:;
        float world_x = x*h->forward[0]-y*h->forward[1];
        y = x*h->forward[1]+y*h->forward[0]; x = world_x;
    } else if (index >= los_extras_label_base(h)) {
        u32 label = (index-los_extras_label_base(h))/4;
        const los_weapon_ring *ring = &h->rings[h->supply+label];
        float offset[2];
        los_label_offset(h->units,ring->radius,los_extras_label_angle(label),h->names[ring->weapon],
                         h->axes,(index-los_extras_label_base(h))%4,offset);
        x = offset[0]; y = offset[1];
    } else {
        u32 slot = index-los_extras_ring_base(h);
        const los_weapon_ring *ring = &h->rings[slot/LOS_EXTRA_RING_POINTS];
        u32 pair = slot%LOS_EXTRA_RING_POINTS;
        los_overlay_ring_direction((pair/2%LOS_EXTRA_SEGMENTS)*(LOS_OVERLAY_RING/LOS_EXTRA_SEGMENTS),&x,&y);
        float r = ring->radius+(pair & 1 ? width : -width);
        if (r < 0) r = 0;
        x *= r; y *= r;
    }
    p->position[0] = h->origin[0]+x; p->position[1] = h->origin[1]+y;
    p->state = los_ground_height(p->position[0],p->position[1],&p->position[2]) ? 1 : 3;
}

/* The minimap turned: lay the frame's sampled captions out again in axes. */
static void los_extras_relabel(los_extras_frame *frame, const float *axes)
{
    memcpy(frame->header.axes,axes,sizeof frame->header.axes);
    for (u32 i = los_extras_label_base(&frame->header); i < frame->header.next; i++) los_extras_sample(frame,i);
}

static u32 los_extras_update_candidate(los_extras_header candidate, long long start)
{
    los_extras_frame *frame = &g_los_extras_work;
    u32 tick = GetTickCount();
    int changed = !los_extras_equal(&candidate,&frame->header);
    int identity = candidate.id != frame->header.id || candidate.flags != frame->header.flags ||
        candidate.supply != frame->header.supply;
    /* A finished frame of this unit and toggle set stays on screen while its
     * replacement fills, like the detection rings' completed-sweep swap.
     * Publishing each restart's zeroed points made moving rings blink out and
     * refill. Only the producer writes the published copy, so reading it here
     * needs no lock. */
    const los_extras_header *shown = &g_los_extras_published.header;
    int retained = !identity && shown->total && shown->next == shown->total &&
        shown->id == candidate.id && shown->flags == candidate.flags && shown->supply == candidate.supply &&
        tick-shown->tick <= 250;
    /* Without a retained frame, freeze short moving previews so repeated
     * movement cannot discard every unfinished point. With one, finish the
     * replacement first: restarting it would only delay the swap. Armor is
     * always first, independently of LOS progress. */
    if (identity || (changed && (frame->header.next == frame->header.total ||
        (!retained && tick-frame->header.started >= 100 && frame->header.next >= 4))) ||
        (!changed && tick-frame->header.started >= 2000 && frame->header.next == frame->header.total)) {
        frame->header = candidate; frame->header.started = tick;
        memset(frame->points,0,frame->header.total*sizeof frame->points[0]);
    }
    /* Below the threshold the old axes stay, so a slow turn still adds up to a re-layout. */
    if (view_axes_moved(frame->header.axes,candidate.axes)) los_extras_relabel(frame,candidate.axes);
    u32 budget = los_input_mode() ? g_los_overlay_budget/3 : g_los_overlay_budget;
    u32 before = frame->header.next;
    for (u32 i = 0; i < 128 && frame->header.next < frame->header.total; i++) {
        long long now;
        QueryPerformanceCounter(&now);
        if (los_elapsed_us(start,now) >= budget) break;
        los_extras_sample(frame,frame->header.next++);
    }
    frame->header.tick = GetTickCount();
    /* A retained frame stays on screen while the replacement fills, so its
     * captions turn too: lay them out in a copy, then swap them in below. */
    static los_extras_frame relabelled;
    int keep = retained && frame->header.next < frame->header.total;
    int turn = keep && view_axes_moved(shown->axes,candidate.axes);
    u32 labels = los_extras_label_base(shown);
    if (turn) {
        relabelled.header = *shown;
        los_extras_relabel(&relabelled,candidate.axes);
    }
    if (__sync_bool_compare_and_swap(&g_los_extras_exchange,0,1)) {
        if (keep) {
            g_los_extras_published.header.tick = frame->header.tick;
            if (turn) {
                memcpy(g_los_extras_published.header.axes,candidate.axes,sizeof candidate.axes);
                memcpy(&g_los_extras_published.points[labels],&relabelled.points[labels],
                    (shown->next-labels)*sizeof relabelled.points[0]);
            }
        } else los_extras_copy_frame(&g_los_extras_published,frame);
        __sync_lock_release(&g_los_extras_exchange);
    }
    return frame->header.next-before;
}

static u32 los_extras_update(const u8 *shooter, long long start)
{
    los_extras_header candidate;
    if (!los_extras_prepare(&candidate,shooter,los_controls_state())) {
        g_los_extras_authorized_id = 0xFFFFFFFFu; return 0;
    }
    return los_extras_update_candidate(candidate,start);
}
