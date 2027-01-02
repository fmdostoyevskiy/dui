/* Runs after the original cursor feedback, on the existing IA/query thread.
 * Snapshots retained between chunks contain values only; live spatial/optics
 * pointers are reacquired on every callback and never cross into rendering. */
#ifndef WGMOD_LOS_UPDATE_H
#define WGMOD_LOS_UPDATE_H

static float g_los_sweep_snapshot[13], g_los_motion_position[3];
static float g_los_sweep_forest, g_los_sweep_range;
static los_garrison g_los_sweep_garrison;
static u32 g_los_motion_id = 0xFFFFFFFFu, g_los_motion_tick;
static int g_los_retain_detail;
static int g_los_final_missed;   /* the work frame finished, but the renderer held the exchange when it was published */

/* A stationary rescan resamples the whole fine grid, which takes many seconds
 * at 512 cells, and keeps the previous mesh on screen until it finishes. Smoke
 * (a dynamic obstacle the smoke module adds to the same cell grid the sight walk
 * reads, D10AF0 -> A7D790) therefore stayed invisible for most of its lifetime.
 * While the unit holds still, recheck a fixed subset of the published lattice
 * (the 65x65 level for 512 cells) a few points per callback. Two changed points
 * mean something moved in or out of the way: re-sweep like a moving unit, which
 * publishes a boundary-refined result within about 100ms, then refines again.
 * The points a dense sweep has published so far are watched too: it takes seconds,
 * and a second shell would otherwise go unseen until it finished. */
#define LOS_WATCH_PER_CALL 24
static u32 g_los_watch_next, g_los_watch_sweep, g_los_watch_changes;
static int los_watch_changed(const los_overlay_frame *frame, const los_ground_context *ground, long long start)
{
    const los_overlay_frame *published = &g_los_overlay_published;
    const los_overlay_header *h = &published->header;
    /* Only the producer writes the published frame, so reading it here is safe. */
    if (!h->active || !h->mesh || h->shooter_id != frame->header.shooter_id ||
        h->cells != frame->header.cells || h->step != frame->header.step ||
        h->grid[0] != frame->header.grid[0] || h->grid[1] != frame->header.grid[1] ||
        h->radius != frame->header.radius || h->detection.mode != frame->header.detection.mode) return 0;
    /* Same sight point to the engine unit: a re-test then differs only if the world did. */
    for (u32 i = 0; i < 3; i++) if (!world_close(h->eye[i],ground->eye[i],1)) return 0;
    /* Per sweep, not per publication: a sweep in progress publishes ten times a second. */
    if (g_los_watch_sweep != h->started_tick) {
        g_los_watch_sweep = h->started_tick; g_los_watch_changes = 0;
    }
    u32 cells = h->cells, stride = los_overlay_coarse_stride(cells), n = cells/stride;
    u32 watched = stride >= 2 ? (2*n+1)*(2*n+1) : (n+1)*(n+1);
    for (u32 tried = 0, probed = 0; tried < 4*LOS_WATCH_PER_CALL && probed < LOS_WATCH_PER_CALL; tried++) {
        if (g_los_watch_next >= watched) { g_los_watch_next = 0; g_los_watch_changes = 0; }
        u32 index = los_overlay_grid_index_stride(cells,g_los_watch_next++,stride);
        const world_overlay_point *old = &published->points[index];
        if (old->state != 1 && old->state != 2) continue;
        world_overlay_point fresh = *old;
        los_overlay_classify_disk(h,&fresh,ground,1);   /* the ground itself does not move */
        probed++;
        if ((fresh.state == 1 || fresh.state == 2) && fresh.state != old->state && ++g_los_watch_changes >= 2) {
            g_los_watch_changes = 0;
            return 1;
        }
        long long now;
        QueryPerformanceCounter(&now);
        if (elapsed_us(start,now) >= g_los_overlay_budget/4) break;
    }
    return 0;
}
/* Captions turn with the minimap without a new sweep. The work frame's are laid out
 * again in place; the published frame's too, under the exchange, keeping its
 * sequence so the renderer neither recopies MB nor rebuilds its mesh cache (it
 * copies the captions every frame). A busy exchange retries next callback. */
static void los_overlay_follow_published(void)
{
    float axes[4];
    view_axes(axes);
    /* Only the producer writes the published frame, so reading it here is safe. */
    los_overlay_frame *published = &g_los_overlay_published;
    if (!published->header.active || !published->header.detection.count ||
        !view_axes_moved(published->header.label_axes,axes)) return;
    static los_overlay_header header;
    static world_overlay_point labels[LOS_OVERLAY_MAX_RINGS*4];
    header = published->header;
    memcpy(labels,published->labels,sizeof labels);
    los_overlay_relabel(&header,labels,axes);
    if (!__sync_bool_compare_and_swap(&g_los_overlay_exchange,0,1)) return;
    memcpy(published->labels,labels,sizeof labels);
    memcpy(published->header.label_axes,axes,sizeof axes);
    __sync_lock_release(&g_los_overlay_exchange);
}
static void los_overlay_follow_view(los_overlay_frame *frame)
{
    float axes[4];
    view_axes(axes);
    /* Below the threshold the old axes stay, so a slow turn still adds up to a re-layout. */
    if (frame->header.detection.count && view_axes_moved(frame->header.label_axes,axes))
        los_overlay_relabel(&frame->header,frame->labels,axes);
    los_overlay_follow_published();
}

/* No overlay: takes it down and forgets the unit, so the next one counts as new. */
static void los_update_stop(void)
{
    los_overlay_clear();
    g_los_motion_id = 0xFFFFFFFFu;
}
/* Nothing at all to show, the weapon, armor and supply extras included. */
static void los_update_none(void)
{
    g_los_extras_authorized_id = 0xFFFFFFFFu;
    los_update_stop();
}

/* los_mesh_job.h: the mesh from our own copy of the map, on threads of its own. 0: the engine has to answer, as below. */
static int los_mesh_update(const los_unit *unit, const los_ground_context *ground, const los_detection_profile *detection,
                           float radius, long long start);

static void los_update(void *cursor, const float *position)
{
    /* The ids the renderer may draw keep their last values until this callback has decided: clearing them first
     * blinked the overlay whenever a render landed in between. Every path without a unit must clear both. */
    u8 *c = cursor;
    u8 *selected = (u8 *)*(u32 *)(c+0x3C);
    u32 mode = los_input_mode();
    if (!los_input_active()) {
        los_update_none(); return;
    }
    los_log_once(LOS_DIAG_ALT,"dui: LOS Alt detected on query thread\n");
    if (!c[0x70]) {
        los_log_once(LOS_DIAG_INACTIVE,"dui: LOS waiting: cursor active flag is zero while Alt held\n");
        los_update_none(); return;
    }
    if (!mapped_ptr(selected,0x34)) { los_update_none(); return; }
    u32 selected_count = *(u32 *)(selected+0x30);
    int detached = los_follow_detached(c,selected);
    void *shooter = 0;
    los_ground_context ground;
    los_unit unit;
    long long start = 0, end = 0;
    QueryPerformanceCounter(&start);
    if (!(world_units_per_metre() > 0)) { los_update_none(); return; }
    if (detached) {
        if (!los_ground_prepare_cursor(&ground,&unit,position)) {
            los_update_none(); return;
        }
        los_log_once(LOS_DIAG_CURSOR_OBSERVER,"dui: LOS cursor observer accepted\n");
    } else {
        if (selected_count != 1 || !mapped_ptr((void *)*(u32 *)(selected+0x2C),4)) {
            los_log_once(LOS_DIAG_SELECTION,"dui: LOS waiting: single selection has no unit list\n");
            los_update_none(); return;
        }
        shooter = (void *)*(u32 *)*(u32 *)(selected+0x2C);
        if (!mapped_ptr(shooter,0x144)) { los_update_none(); return; }
        if (!los_selection_identified(shooter)) {
            los_log_once(LOS_DIAG_IDENTIFICATION,"dui: LOS unavailable: selected unit is not identified by the viewing team\n");
            los_update_none(); return;
        }
        los_capture_unit(&unit,shooter,0);
        los_way_step(&unit,start);
        int blind = unit.spatial_kind <= 4 && !(los_ground_optical_strength(unit.id) > 0);
        if (blind && !los_supply_module(unit.id)) {
            los_log_once(LOS_DIAG_NO_OPTICS,"dui: LOS unavailable: selected non-supply unit has no ground optics\n");
            los_update_none(); return;
        }
        g_los_extras_authorized_id = unit.id;
        /* Suppliers with optics (trucks) get the normal tool. Blind ones (FOBs,
         * supply helicopters) and planes keep only their range overlays. */
        if (blind || !mode) {
            los_extras_update(shooter,start);
            los_update_stop(); return;
        }
        if (!los_ground_prepare(&ground,shooter,0,mode)) {
            los_extras_update(shooter,start);
            los_overlay_reject("no ground/helicopter sight module or no ground optics"); return;
        }
        los_capture_unit(&unit,shooter,ground.snapshot);
        los_log_once(LOS_DIAG_SELECTED,"dui: LOS single unit accepted\n");
    }
    g_los_authorized_id = unit.id;
    /* The free (cursor) observer draws only the mesh: no weapon, optics or
     * stealth rings, and nothing at all with MESH off. Its mode is fixed, so
     * the ring toggles never restart its sweep. */
    g_los_extras_authorized_id = detached ? 0xFFFFFFFFu : unit.id;
    u32 extra_slots = detached ? 0 : los_extras_update(shooter,start);
    if (detached) mode = los_controls_state() & LOS_CONTROL_MESH ? LOS_MODE_SPOTTING : LOS_MODE_NONE;
    if (!mode) { los_update_stop(); return; }
    los_detection_profile detection;
    if (!los_detection_prepare(&detection,mode,shooter,&ground)) {
        los_overlay_reject("no valid ground optics/stealth values"); return;
    }
    los_log_once(LOS_DIAG_QUERY,"dui: LOS ground sight ready; sampling terrain\n");
    u32 tick = GetTickCount();
    float units = world_units_per_metre();
    int same_unit = g_los_motion_id == unit.id;
    int moved = 0;
    if (same_unit) for (u32 i = 0; i < 3; i++)
        if (!world_close(g_los_motion_position[i],ground.snapshot[i],units*0.1f)) moved = 1;
    /* Entering/leaving a district, or losing a firing position, needs the fast
     * preview even when the squad's centre has not moved. */
    if (same_unit && !los_garrison_equal(&g_los_sweep_garrison,&ground.garrison)) moved = 1;
    if (moved) g_los_motion_tick = tick;
    if (!same_unit) g_los_motion_tick = tick-1000;
    if (moved || !same_unit) memcpy(g_los_motion_position,ground.snapshot,sizeof g_los_motion_position);
    g_los_motion_id = unit.id;
    float radius = detached ? g_los_reference_ground_sight : los_detection_radius(&detection);
    u32 controls = los_controls_state();
    u32 mesh = (controls & LOS_CONTROL_MESH) != 0;
    /* Keep the spotting radius, but spend no terrain slots on disabled rings. */
    if (detached || !(controls & (LOS_CONTROL_OPTICS | LOS_CONTROL_STEALTH))) detection.count = 0;
    if (mesh && los_mesh_update(&unit,&ground,&detection,radius,start)) return;
    /* A holding unit's rings change when it fires (each weapon's noise), when cover changes or when a ring set is
     * switched on. Treat that as movement: fast sweeps, each shown when finished, with the last one up until then.
     * Restarting the dense sweep instead blanked the overlay on every change. */
    const los_overlay_header *shown = &g_los_overlay_work.header;
    if (same_unit && shown->active && shown->shooter_id == unit.id && shown->detection.mode == detection.mode &&
        (!los_detection_equal(&shown->detection,&detection) || !world_close(shown->radius,radius,units)))
        g_los_motion_tick = tick;
    int moving = tick-g_los_motion_tick < 400;
    u32 cells = g_los_overlay_cells;
    if (moving) {
        /* A power-of-two moving grid always has a small initial lattice, even
         * when the configured dense grid has no useful power-of-two divisor. */
        cells = 16;
        while (cells*2 <= g_los_overlay_cells) cells *= 2;
    }
    los_overlay_frame *frame = &g_los_overlay_work;
    float tolerance = moving ? radius/4 : units;
    /* Finish the bounded moving preview before adopting small live optics or
     * altitude changes. Restarting every metre can starve a climbing helicopter. */
    int defer_changes = moving && frame->header.adaptive && !frame->header.complete;
    int restart = !frame->header.active || frame->header.shooter_id != unit.id ||
        frame->header.detection.mode != detection.mode || frame->header.mesh != mesh ||
        !los_garrison_equal(&g_los_sweep_garrison,&ground.garrison) ||
        (!defer_changes && !los_detection_equal(&frame->header.detection,&detection)) ||
        frame->header.cells != cells ||
        frame->header.units_per_metre != units ||
        tick-g_los_overlay_last_query_tick > 2000 ||
        !world_close(g_los_sweep_range,ground.range,moving ? radius/4 : units) ||
        !world_close(frame->header.radius,radius,moving ? radius/4 : units);
    for (u32 i = 0; i < 3; i++)
        if (!world_close(frame->header.eye[i],ground.eye[i],tolerance)) restart = 1;
    if (frame->header.adaptive != (u32)moving) {
        int resume = !restart && !moving && ground.range == g_los_sweep_range &&
            ground.forest == g_los_sweep_forest;
        for (u32 i = 0; i < 13; i++)
            if (ground.snapshot[i] != g_los_sweep_snapshot[i]) resume = 0;
        for (u32 i = 0; i < 3; i++)
            if (ground.eye[i] != frame->header.eye[i]) resume = 0;
        for (u32 i = 0; i < detection.count; i++)
            if (detection.ranges[i] != frame->header.detection.ranges[i]) resume = 0;
        if (resume) {
            los_overlay_refine_dense(frame);
            /* Every ready child survives in the incremental mesh, so publishing
             * dense progress cannot replace it with a coarser parent. */
            g_los_retain_detail = 0;
        } else restart = 1;
    }
    /* A moving sweep restarts as soon as it is finished, which would throw away a result not shown yet. */
    if (g_los_final_missed && moving && frame->header.active && frame->header.complete &&
        frame->header.shooter_id == unit.id && frame->header.detection.mode == detection.mode &&
        frame->header.mesh == mesh) los_overlay_publish(tick,1);
    g_los_final_missed = 0;
    int refresh = !restart && frame->header.complete && !moving &&
        tick-g_los_overlay_done_tick >= 2000;
    if (frame->header.complete && (moving || refresh)) restart = 1;
    if (restart) {
        /* Retain the last mesh of this unit during resampling. Never translate
         * terrain vertices: all published XYZ remain at actual terrain positions. */
        int retain = same_unit && frame->header.active &&
            frame->header.detection.mode == detection.mode && frame->header.mesh == mesh &&
            (moving || los_detection_equal(&frame->header.detection,&detection)) &&
            frame->header.shooter_id == unit.id && tick-g_los_overlay_last_query_tick < 2000;
        /* Retain nearby finished stationary detail during resampling. Large
         * changes favor a fresh preview. Only the producer writes the header. */
        const los_overlay_header *published = &g_los_overlay_published.header;
        g_los_retain_detail = retain && published->complete && published->cells == cells &&
            published->units_per_metre == units && world_close(published->radius,radius,units*25);
        for (u32 i = 0; i < 3; i++)
            if (!world_close(published->eye[i],ground.eye[i],radius/16)) g_los_retain_detail = 0;
        /* While moving, keep the last finished sweep on screen until the next
         * one finishes, like WARNO's completed-result swap. Publishing every
         * coarse preview over it made the overlay alternate between two
         * resolutions each sweep. Only a first sweep (nothing finished to keep)
         * publishes its preview immediately. */
        if (moving) g_los_retain_detail = retain && published->active && published->complete &&
            published->shooter_id == unit.id && published->detection.mode == detection.mode &&
            published->units_per_metre == units;
        los_overlay_begin(&unit,ground.snapshot,radius,cells,tick,!retain,&detection,mesh);
        frame->header.adaptive = moving;
        if (moving) los_adaptive_begin(frame);
        memcpy(g_los_sweep_snapshot,ground.snapshot,sizeof g_los_sweep_snapshot);
        g_los_sweep_forest = ground.forest;
        g_los_sweep_range = ground.range;
        g_los_sweep_garrison = ground.garrison;
    }
    g_los_overlay_last_query_tick = tick;
    /* Freeze the sight point for a coherent sweep, even across movement chunks.
     * These copied values contain no engine pointer. Live context pointers remain local. */
    memcpy(ground.snapshot,g_los_sweep_snapshot,sizeof ground.snapshot);
    ground.forest = g_los_sweep_forest;
    ground.garrison = g_los_sweep_garrison;
    memcpy(ground.eye,frame->header.eye,sizeof ground.eye);
    /* Optics caps the sampled disk, not the engine's forest-cost budget. */
    ground.range = g_los_sweep_range;
    if (mesh && !moving && los_watch_changed(frame,&ground,start)) {
        /* Treat it as movement: the next callback starts a fast adaptive sweep. */
        g_los_motion_tick = tick;
        los_log_once(LOS_DIAG_WATCH,"dui: LOS obstacle change seen while stationary; re-sweeping\n");
    }
    los_overlay_follow_view(frame);
    if (frame->header.complete) { los_overlay_publish(tick,0); return; }
    u32 count = los_overlay_point_count(frame);
    u32 ring_points = los_overlay_ring_points(frame);
    u32 decorations = los_overlay_decoration_points(frame);
    u32 total = (mesh ? count : 0)+decorations;
    u32 preview = cells/los_overlay_frame_stride(frame);
    u32 coarse_end = decorations+(preview+1)*(preview+1);
    int had_preview = frame->header.next >= coarse_end;
    for (u32 i = 0; i < 512-extra_slots && !frame->header.complete; i++) {
        /* Get the initial lattice on screen first, then share slots equally
         * between boundary searches and patch probes. Coarse edges are useful
         * immediately, even when a moving sweep never reaches the fine grid. */
        if (frame->header.edge_next < frame->header.edge_count &&
            (frame->header.sampled || (frame->header.next >= coarse_end && i%2 == 1)))
            los_contour_sample(frame,&ground);
        else if (!frame->header.sampled) {
            u32 slot = frame->header.next++;
            if (moving && slot >= coarse_end)
                frame->header.sampled = los_adaptive_sample(frame,&ground);
            else {
                u32 index = slot < decorations ? count+slot :
                    los_overlay_grid_index_stride(cells,slot-decorations,los_overlay_frame_stride(frame));
                /* A stopped snapshot keeps its adaptive samples, including
                 * missing surfaces. Never reuse visibility across a restart. */
                int known = frame->header.incremental && (index < count ? frame->points[index].state :
                    index-count < ring_points ? frame->ring[index-count].state :
                    frame->labels[index-count-ring_points].state);
                if (!known) los_overlay_sample(frame,index,&ground);
                frame->header.sampled = !mesh ? frame->header.next == total : moving ? frame->header.next == coarse_end &&
                    g_los_adaptive_head == g_los_adaptive_tail : frame->header.next == total;
            }
        }
        frame->header.complete = frame->header.sampled && frame->header.edge_next == frame->header.edge_count;
        QueryPerformanceCounter(&end);
        if (elapsed_us(start,end) >= g_los_overlay_budget) break;
    }
    tick = GetTickCount();
    if (g_los_profile) {
        QueryPerformanceCounter(&end);
        u32 elapsed = elapsed_us(start,end);
        g_los_profile_query.chunks++;
        if (elapsed > g_los_profile_query.max_chunk_us) g_los_profile_query.max_chunk_us = elapsed;
        if (!had_preview && frame->header.next >= coarse_end)
            g_los_profile_query.preview_ms = tick-frame->header.started_tick;
        g_los_profile_query.edges = frame->header.edge_count;
        g_los_profile_query.overflow = frame->header.edge_overflow;
    }
    /* Spend at most 100ms refining a moving snapshot once its preview exists.
     * Slow engine calls can delay that preview, but cannot cause endless
     * refinement of a sight point the helicopter has already left behind. */
    if (moving && frame->header.next >= coarse_end && tick-frame->header.started_tick >= 100)
        frame->header.complete = 1;
    if (frame->header.next >= ring_points && !(g_los_diagnostics & (1u << LOS_DIAG_RING))) {
        u32 surfaces = 0;
        for (u32 i = 0; i < ring_points; i++) surfaces += frame->ring[i].state == 1;
        los_log_once(LOS_DIAG_RING,surfaces ? "dui: LOS ring terrain samples found\n" :
            "dui: LOS waiting: all ring terrain rays missed or returned invalid coordinates\n");
    }
    if (frame->header.complete) g_los_overlay_done_tick = tick;
    /* Stationary refreshes retain finished detail; a stopped snapshot continues
     * its existing refinement. Moving sweeps retain the last finished result. */
    if (frame->header.complete || (!g_los_retain_detail && frame->header.next >= coarse_end)) {
        int shown = los_overlay_publish(tick,frame->header.complete || (moving && !had_preview));
        g_los_final_missed = frame->header.complete && !shown;
    }
    else los_overlay_keep_alive(tick,frame->header.shooter_id);
    if (frame->header.next >= coarse_end)
        los_profile_report(frame->header.complete ? "query-complete" : "query-preview",&g_los_profile_query,
                           tick-frame->header.started_tick,&g_los_profile_query_log_tick);
}

#endif
