/* Fills the cached world (los_world.h) from the engine. Query thread only: the callback that asks is the one the game's
 * own sight walk runs on. The map's zones are built once while it loads (F6ABFE) and its terrain does not change in a
 * match, so both are copied once and kept until the battle or the map objects change; smoke is copied every time. The
 * terrain's triangles come from the pages the game's own rays unpack, through its page cache, a few pages per cursor update.
 * Layouts: tools/re/los-notes.md, "Cached world". */
#ifndef WGMOD_LOS_WORLD_LOAD_H
#define WGMOD_LOS_WORLD_LOAD_H

typedef void *(THISCALL *fn_los_page)(void *cache, u32 page, void *handle, void *memo);   /* 690560: pins a page */
typedef void (THISCALL *fn_los_unpack)(void *cache, void *handle);                         /* 68FB10: its vertices, indices */
typedef void (THISCALL *fn_los_unpin)(void *reference);                                    /* 68F510 */
static void **g_los_zones_root = (void **)0x2026E74;     /* TTriangleTerrainZoneQueryEngine */
static fn_los_page g_los_page = (fn_los_page)0x690560;
static fn_los_unpack g_los_unpack = (fn_los_unpack)0x68FB10;
static fn_los_unpin g_los_unpin = (fn_los_unpin)0x68F510;

/* The kinds of TWorldFloor. Every map has an alias of a union of three: the ground, the objects and the flat water. */
#define LOS_FLOOR_ALIAS 0x19E1CF4                        /* +90: the one it stands for */
#define LOS_FLOOR_UNION 0x1956AAC                        /* +98 parts, +9C how many, +A8 a byte for each: left out; +B4 the ground */
#define LOS_FLOOR_FLAT 0x19E1D70                         /* +98: its height */
#define LOS_FLOOR_MESH 0x19E1DE8                         /* +A8, +AC: triangle trees */
#define LOS_FLOOR_PARTS 16
#define LOS_TREES 8
#define LOS_ZONES_MAX 0x100000                           /* above any real map: past these the layout is not what we think */
#define LOS_GRID_MAX 0x100000
#define LOS_PAGES_MAX 4096
#define LOS_FACES_MAX 0x100000

static los_world g_los_world;
static los_tracer g_los_tracer;
static struct {
    const void *floor, *engine, *zones, *types, *corners, *cells, *battle;   /* what was copied; only compared */
    u32 maps, mask, count, copy_us, obstacle_epoch;
    void *zone_memory, *face_memory, *start_memory, *list_memory;   /* kept for the next map when large enough */
    u32 zone_capacity, face_capacity, start_capacity, list_capacity;
    const char *failed;                                  /* why the copy cannot be used, for the log */
    u32 refused_class;                                   /* and the class of terrain that was not expected, if it was that */
    int busy;                                            /* not now: threads still read the last map's copy */
    const char *unfilled;                                /* why the last type was refused */
} g_los_world_of;
/* The copy of the terrain under way: counts, then pages of each tree, then the lookup grid in two passes. */
enum { LOS_LOAD_COUNT, LOS_LOAD_PAGES, LOS_LOAD_SIZES, LOS_LOAD_LISTS, LOS_LOAD_DONE };
static struct { u32 stage, trees, tree, page, pages[LOS_TREES], faces[LOS_TREES], next, load_us, slices; } g_los_world_load;

/* The entry of the zone map the sight walk uses (F6C020): the first whose types include all of mask, else the last. */
static const u8 *los_world_zone_engine(u32 mask)
{
    const u8 *root = *g_los_zones_root;
    if (!mapped_ptr(root,0x24)) return 0;
    const u8 *entry = (const u8 *)*(const u32 *)(root+0x1C);
    u32 count = *(const u32 *)(root+0x20);
    if (!count || count > 64 || !mapped_ptr(entry,count*0x6C)) return 0;
    for (u32 i = 0; i+1 < count && (*(const u32 *)entry & mask) != mask; i++) entry += 0x6C;
    return entry+4;
}

/* A block of at least need bytes, the one there when it is large enough. */
static int los_world_room(void **memory, u32 *capacity, u32 need)
{
    if (need <= *capacity) return 1;
    void *room = VirtualAlloc(0,need,0x3000 /* RESERVE|COMMIT */,4 /* READWRITE */);
    if (!room) return 0;
    if (*memory) VirtualFree(*memory,0,0x8000 /* RELEASE */);
    *memory = room; *capacity = need;
    return 1;
}

/* Copies the zone triangles the mask selects, their corners and the game's lookup grid. */
static const char *los_world_copy_zones(const u8 *engine, u32 mask)
{
    los_zones *z = &g_los_world.zones;
    const u32 *corner = (const u32 *)*(const u32 *)(engine+0x18), *type = (const u32 *)*(const u32 *)(engine+0x28);
    const float *vertex = (const float *)*(const u32 *)(engine+0x38);
    const u32 *cells = (const u32 *)*(const u32 *)(engine+0x60);
    u32 count = *(const u32 *)(engine+0x1C), columns = *(const u32 *)(engine+0x40), rows = *(const u32 *)(engine+0x44);
    memset(z,0,sizeof *z);
    if (!count) return 0;                                /* a map without zones */
    if (count > LOS_ZONES_MAX || !columns || !rows || columns > 4096 || rows > 4096 || columns*rows > LOS_GRID_MAX)
        return "unexpected zone map size";
    if (!mapped_ptr(corner,count*12) || !mapped_ptr(type,count*4) || !mapped_ptr(cells,columns*rows*4))
        return "zone map not readable";
    u32 top = 0;                                         /* the highest corner used */
    for (u32 i = 0; i < count*3; i++) if (corner[i] > top) top = corner[i];
    if (top >= LOS_ZONES_MAX*3 || !mapped_ptr(vertex,(top+1)*8)) return "zone corners not readable";
    u32 listed = 0;
    for (u32 i = 0; i < columns*rows; i++) {
        const u8 *cell = (const u8 *)cells[i];
        if (!cell) continue;
        if (!mapped_ptr(cell,0x20)) return "zone map cell not readable";
        u32 n = *(const u32 *)(cell+0x1C);
        if (n > count || n > LOS_ZONES_MAX*8-listed) return "unexpected zone map lists";
        listed += n;
    }
    u32 need = count*(u32)sizeof(los_zone)+(columns*rows+1)*4+listed*4+count*4;
    if (!los_world_room(&g_los_world_of.zone_memory,&g_los_world_of.zone_capacity,need)) return "no memory for the zones";
    z->zone = g_los_world_of.zone_memory;
    z->start = (u32 *)(z->zone+count); z->list = z->start+columns*rows+1;
    g_los_tracer.stamp = z->list+listed; g_los_tracer.now = 0;
    memset(g_los_tracer.stamp,0,count*4);
    memcpy(z->min,engine,sizeof z->min);
    memcpy(z->size,engine+0x48,sizeof z->size);
    memcpy(z->inverse,engine+0x50,sizeof z->inverse);
    z->columns = columns; z->rows = rows;
    for (u32 i = 0; i < count; i++) {
        los_zone *to = &z->zone[i];
        to->type = type[i];
        if (type[i] & (type[i]-1)) return "a zone with two types";
        for (u32 k = 0; k < 3; k++) {
            const float *from = vertex+corner[i*3+k]*2;
            to->x[k] = from[0]; to->y[k] = from[1];
        }
    }
    u32 n = 0;
    for (u32 i = 0; i < columns*rows; i++) {
        z->start[i] = n;
        const u8 *cell = (const u8 *)cells[i];
        if (!cell) continue;
        const u32 *from = (const u32 *)*(const u32 *)(cell+0x18);
        u32 end = *(const u32 *)(cell+0x1C);
        if (!end) continue;
        if (!mapped_ptr(from,end*4)) return "zone map list not readable";
        for (u32 k = 0; k < end && n < listed; k++) {
            if (from[k] >= count) return "a zone index out of range";
            if (type[from[k]] & mask) { z->list[n++] = from[k]; z->types |= type[from[k]]; }
        }
    }
    z->start[columns*rows] = n;
    z->count = count;
    return 0;
}

/* No map to copy, now: forget the copy too, so that the next map is copied whatever its addresses are. */
static int los_world_lost(const char *why) { g_los_world_of.floor = 0; g_los_world_of.failed = why; return 0; }

/* Brings the copy in line with the map now loaded, its terrain apart: los_world_load. 0 when there is nothing usable; g_los_world_of.failed says why. */
static int los_world_begin(void)
{
    const u8 *floor = los_floor_object(), *types = *g_los_types_manager;
    g_los_world_of.busy = 0;
    if (!floor || !mapped_ptr(types,0xD0)) return los_world_lost("no map");
    u32 mask = *(const u32 *)(types+0xCC);               /* +C4, by the walk's eighth argument: 2 */
    const u8 *engine = los_world_zone_engine(mask);
    if (!mapped_ptr(engine,0x64)) return los_world_lost("no zone map");
    const void *zones = (const void *)*(const u32 *)(engine+0x18), *type = (const void *)*(const u32 *)(engine+0x28);
    const void *corners = (const void *)*(const u32 *)(engine+0x38), *cells = (const void *)*(const u32 *)(engine+0x60);
    u32 count = *(const u32 *)(engine+0x1C);
    if (g_los_world_of.floor == floor && g_los_world_of.engine == engine && g_los_world_of.zones == zones &&
        g_los_world_of.types == type && g_los_world_of.corners == corners && g_los_world_of.cells == cells &&
        g_los_world_of.battle == g_los_battle && g_los_world_of.mask == mask && g_los_world_of.count == count)
        return !g_los_world_of.failed;
    if (LOS_GET(running)) { LOS_SET(cancelled,1); g_los_world_of.busy = 1; return 0; }
    long long start, end;
    QueryPerformanceCounter(&start);
    g_los_world_of.floor = floor; g_los_world_of.engine = engine; g_los_world_of.zones = zones;
    g_los_world_of.types = type; g_los_world_of.corners = corners; g_los_world_of.cells = cells;
    g_los_world_of.battle = g_los_battle; g_los_world_of.mask = mask; g_los_world_of.count = count;
    los_world *w = &g_los_world;
    g_los_world_of.failed = "the copy did not finish";    /* until it has: a fault on the way ends this call */
    memset(&w->faces,0,sizeof w->faces);
    w->water = 0; g_los_world_of.refused_class = 0;
    memset(&g_los_world_load,0,sizeof g_los_world_load);
    g_los_world_of.obstacle_epoch++; g_los_world_of.maps++;
    /* The box every height query is clamped to (6B2930). */
    memcpy(w->min,floor+0x20,sizeof w->min); memcpy(w->max,floor+0x30,sizeof w->max);
    const char *failed = 0;
    for (u32 i = 0; i < 2; i++)
        if (!los_finite(w->min[i]) || !los_finite(w->max[i]) || !(w->max[i] > w->min[i])) failed = "unexpected map edges";
    if (!failed) {
        float columns = (w->max[0]-w->min[0])/LOS_FACE_CELL, rows = (w->max[1]-w->min[1])/LOS_FACE_CELL;
        if (columns >= 4096 || rows >= 4096 || columns*rows >= LOS_GRID_MAX/2) failed = "map too large";
        else { w->faces.columns = (u32)columns+1; w->faces.rows = (u32)rows+1; memcpy(w->faces.min,w->min,sizeof w->min); }
    }
    if (!failed) failed = los_world_copy_zones(engine,mask);
    g_los_world_of.failed = failed;
    QueryPerformanceCounter(&end);
    g_los_world_of.copy_us = los_elapsed_us(start,end);
    return !failed;
}

static int los_world_refused(const char *why) { g_los_world_of.unfilled = why; return 0; }

/* What the terrain consists of: triangle trees, the ground's first, and the height of the water (0: none). A ray meets the
 * nearest of them (6B4660), a height is the highest (6B6700). */
typedef struct { u8 *tree[LOS_TREES]; u32 trees; float water; } los_parts;
static const char *los_world_unknown(u32 class) { g_los_world_of.refused_class = class; return "unexpected terrain class"; }
static const u8 *los_world_aliased(const u8 *floor)
{
    for (u32 i = 0; i < 4 && mapped_ptr(floor,0xB8) && *(const u32 *)floor == LOS_FLOOR_ALIAS; i++) floor = (const u8 *)*(const u32 *)(floor+0x90);
    return mapped_ptr(floor,0xB8) ? floor : 0;
}
static const char *los_world_add_tree(los_parts *p, u32 tree)
{
    if (!tree) return 0;
    if (p->trees == LOS_TREES) return "too many terrain parts";
    p->tree[p->trees++] = (u8 *)tree;
    return 0;
}
static const char *los_world_parts(const u8 *floor, los_parts *p)
{
    memset(p,0,sizeof *p);
    floor = los_world_aliased(floor);
    if (!floor) return "terrain not readable";
    const u8 *ground = floor, *left_out = 0;
    const u32 *part = 0;
    u32 parts = 0;
    if (*(const u32 *)floor == LOS_FLOOR_UNION) {
        part = (const u32 *)*(const u32 *)(floor+0x98); parts = *(const u32 *)(floor+0x9C); left_out = (const u8 *)*(const u32 *)(floor+0xA8);
        if (!parts || parts > LOS_FLOOR_PARTS || !mapped_ptr(part,parts*4) || !mapped_ptr(left_out,parts)) return "terrain parts not readable";
        ground = los_world_aliased((const u8 *)*(const u32 *)(floor+0xB4));
        if (!ground) return "no ground";
    }
    if (*(const u32 *)ground != LOS_FLOOR_MESH) return los_world_unknown(*(const u32 *)ground);
    if (!*(const u32 *)(ground+0xA8)) return "no ground";
    const char *failed = los_world_add_tree(p,*(const u32 *)(ground+0xA8));
    if (!failed) failed = los_world_add_tree(p,*(const u32 *)(ground+0xAC));
    int listed = !parts;
    for (u32 i = 0; i < parts && !failed; i++) {
        if (left_out[i]) continue;                       /* an empty one: a map without objects */
        const u8 *at = los_world_aliased((const u8 *)part[i]);
        if (!at) return "terrain parts not readable";
        if (at == ground) { listed = 1; continue; }
        u32 class = *(const u32 *)at;
        if (class == LOS_FLOOR_FLAT) {
            float height = *(const float *)(at+0x98);
            if (!los_finite(height)) return "unexpected water height";
            if (height > p->water) p->water = height;
        } else if (class == LOS_FLOOR_MESH) {
            failed = los_world_add_tree(p,*(const u32 *)(at+0xA8));
            if (!failed) failed = los_world_add_tree(p,*(const u32 *)(at+0xAC));
        } else return los_world_unknown(class);
    }
    return failed ? failed : listed ? 0 : "no ground";
}

/* One of those trees. Its triangles lie packed in pages in one block of data: per page a list of indices ([+E4] + the
 * page's entry in the table at +F4), after the vertices' table at +F0 and before the next section at +D8, so that the
 * tables' lengths are known. */
typedef struct { u8 *object; const u8 *data; u32 pages, indices, table; } los_tree;
static const char *los_world_tree(u8 *tree, los_tree *out)
{
    memset(out,0,sizeof *out);
    if (!mapped_ptr(tree,0x18C)) return "terrain not readable";
    const u32 *at = (const u32 *)(tree+0xD8);            /* +D8 .. +F8: the sections and tables */
    u32 lists = at[0], indices = at[3], vertex_table = at[6], index_table = at[7], bytes = indices-vertex_table;
    if (!tree[0x145]) return "the terrain is not in pages";
    if (indices <= vertex_table || index_table <= indices || lists-index_table != bytes || bytes % 4 || bytes/4 > LOS_PAGES_MAX)
        return "unexpected terrain layout";
    out->object = tree; out->data = (const u8 *)*(const u32 *)(tree+0x18);
    out->pages = bytes/4; out->indices = indices; out->table = index_table;
    return mapped_ptr(out->data,lists) ? 0 : "terrain data not readable";
}
/* A page's number of indices, as packed. */
static u32 los_tree_indices(const los_tree *t, u32 page)
{
    u32 at = *(const u32 *)(t->data+t->table+page*4);
    return at < t->table-t->indices-4 ? *(const u32 *)(t->data+t->indices+at) : 0xFFFFFFFFu;
}
static const char *los_world_count_faces(const u8 *floor)
{
    u32 faces = 0;
    los_parts parts;
    const char *failed = los_world_parts(floor,&parts);
    if (failed) return failed;
    for (u32 which = 0; which < parts.trees; which++) {
        los_tree tree;
        failed = los_world_tree(parts.tree[which],&tree);
        if (failed) return failed;
        for (u32 page = 0; page < tree.pages; page++) {
            u32 n = los_tree_indices(&tree,page);
            if (n % 3 || n/3 > LOS_FACES_MAX-faces) return "unexpected terrain page";
            faces += n/3;
        }
        g_los_world_load.pages[which] = tree.pages; g_los_world_load.faces[which] = faces;
    }
    g_los_world_load.trees = parts.trees; g_los_world.water = parts.water;
    if (!los_world_room(&g_los_world_of.face_memory,&g_los_world_of.face_capacity,(faces+1)*(u32)sizeof(los_face))) return "no memory for the terrain";
    g_los_world.faces.face = g_los_world_of.face_memory;
    return 0;
}

/* The query's hold on a page, as the game's own (6956xx): made empty, filled by g_los_page and g_los_unpack. Addresses. */
typedef struct {
    u32 nodes, cache, page, object;                      /* cache, page and object: what g_los_unpin takes */
    u32 vertices, indices, narrow;                       /* 5 u16 per vertex: two we do not need, x, y, height */
    u32 lists, planes;                                   /* narrow: indices of 16 bits, else 32 */
} los_page;

static const char *los_world_copy_page(const los_page *page, const u8 *tree, u32 indices)
{
    los_faces *f = &g_los_world.faces;
    const u32 *object = (const u32 *)page->object;
    if (!mapped_ptr(object,0x30) || !mapped_ptr((const void *)object[1],8) || !mapped_ptr((const void *)object[2],8))
        return "terrain page not readable";
    const unsigned short *vertex = (const unsigned short *)page->vertices, *narrow = (const unsigned short *)page->indices;
    const u32 *wide = (const u32 *)page->indices;
    u32 vertices = *(const u32 *)object[1], bytes = *(const u32 *)object[2];
    if (bytes != indices*(page->narrow ? 2 : 4) || !vertices || vertices > LOS_FACES_MAX ||
        !mapped_ptr(vertex,vertices*10) || !mapped_ptr(wide,bytes)) return "terrain page not as packed";
    const float *base = (const float *)(tree+0x80), *scale = (const float *)(tree+0xA0);
    for (u32 i = 0; i < indices; i += 3) {
        los_face *to = &f->face[f->count];
        for (u32 k = 0; k < 3; k++) {
            u32 corner = page->narrow ? narrow[i+k] : wide[i+k];
            if (corner >= vertices) return "a terrain corner out of range";
            const unsigned short *from = vertex+corner*5+2;
            to->x[k] = (float)from[0]*scale[0]+base[0]; to->y[k] = (float)from[1]*scale[1]+base[1];
            to->z[k] = (float)from[2]*scale[2]+base[2];
        }
        f->count++;
    }
    return 0;
}
static const char *los_world_next_page(const u8 *floor)
{
    los_tree tree;
    u32 which = g_los_world_load.tree, number = g_los_world_load.page;
    if (number == g_los_world_load.pages[which]) {
        if (g_los_world.faces.count != g_los_world_load.faces[which]) return "terrain pages do not add up";
        if (!which) g_los_world.faces.ground = g_los_world.faces.count;
        g_los_world_load.page = 0; g_los_world_load.tree++;
        return 0;
    }
    los_parts parts;
    const char *failed = los_world_parts(floor,&parts);
    if (failed) return failed;
    if (parts.trees != g_los_world_load.trees) return "the terrain changed";
    failed = los_world_tree(parts.tree[which],&tree);
    if (failed) return failed;
    if (tree.pages != g_los_world_load.pages[which]) return "the terrain changed";
    u32 indices = los_tree_indices(&tree,number);
    if (indices % 3 || indices/3 > g_los_world_load.faces[which]-g_los_world.faces.count) return "the terrain changed";
    const float *base = (const float *)(tree.object+0x80), *scale = (const float *)(tree.object+0xA0);
    for (u32 k = 0; k < 3; k++) if (!los_finite(base[k]) || !(scale[k] > 0 && scale[k] < 10000)) return "unexpected terrain scale";
    los_page page;
    memset(&page,0,sizeof page); page.page = 0xFFFFFFFFu;
    void *cache = tree.object+0x158;
    g_los_page(cache,number,&page,0);
    g_los_unpack(cache,&page);
    failed = los_world_copy_page(&page,tree.object,indices);
    g_los_unpin(&page.cache);
    g_los_world_load.page++;
    return failed;
}

/* One step of the copy; why it cannot go on, or 0. */
static const char *los_world_load_step(const u8 *floor)
{
    los_faces *f = &g_los_world.faces;
    u32 cells = f->columns*f->rows, *next = &g_los_world_load.next;
    const char *failed = 0;
    switch (g_los_world_load.stage) {
    case LOS_LOAD_COUNT:
        failed = los_world_count_faces(floor);
        g_los_world_load.stage++;
        break;
    case LOS_LOAD_PAGES:
        if (g_los_world_load.tree < g_los_world_load.trees) return los_world_next_page(floor);
        if (!los_world_room(&g_los_world_of.start_memory,&g_los_world_of.start_capacity,(cells+1)*4)) return "no memory for the terrain's grid";
        f->start = g_los_world_of.start_memory;
        memset(f->start,0,(cells+1)*4);
        g_los_world_load.stage++;
        break;
    case LOS_LOAD_SIZES:
        for (u32 i = 0; i < 256 && *next < f->count; i++) los_face_list(f,(*next)++,0);
        if (*next < f->count) break;
        u32 listed = 0;
        for (u32 i = 0; i < cells; i++) { listed += f->start[i]; f->start[i] = listed; }
        f->start[cells] = listed;
        if (listed > LOS_FACES_MAX*16) return "unexpected terrain triangles";
        if (!los_world_room(&g_los_world_of.list_memory,&g_los_world_of.list_capacity,(listed+1)*4)) return "no memory for the terrain's grid";
        f->list = g_los_world_of.list_memory;
        g_los_world_load.stage++;
        break;
    case LOS_LOAD_LISTS:
        for (u32 i = 0; i < 256 && *next; i++) los_face_list(f,--*next,1);
        if (!*next) g_los_world_load.stage++;
        break;
    }
    return failed;
}
/* Goes on with the terrain until it is all there (1) or budget microseconds have passed since start. After los_world_begin,
 * and only when that found a usable map; a failure here makes the map unusable. */
static int los_world_load(long long start, int budget)
{
    if (g_los_world_load.stage == LOS_LOAD_DONE) return 1;
    const u8 *floor = los_floor_object();
    if (!floor || floor != g_los_world_of.floor) { g_los_world_of.failed = "the terrain changed"; return 0; }
    long long before, now;
    QueryPerformanceCounter(&before);
    now = before;
    g_los_world_load.slices++;
    while (g_los_world_load.stage != LOS_LOAD_DONE && los_elapsed_us(start,now) < (u32)budget) {
        g_los_world_of.failed = "the copy did not finish";    /* as in los_world_begin: a fault on the way ends this call */
        g_los_world_of.failed = los_world_load_step(floor);
        if (g_los_world_of.failed) return 0;
        QueryPerformanceCounter(&now);
    }
    g_los_world_load.load_us += los_elapsed_us(before,now);
    return g_los_world_load.stage == LOS_LOAD_DONE;
}

/* The smoke circles as they are now ([20266C0]+8: a list of used flag, x, y, radius; [+128] their types). Moves
 * obstacle_epoch when they changed. 0 when they cannot be copied. */
static int los_world_obstacles(void)
{
    const u8 *manager = *g_los_cells_manager;
    if (!mapped_ptr(manager,0x12C)) return 0;
    const u8 *from = (const u8 *)*(const u32 *)(manager+0x14);
    u32 count = *(const u32 *)(manager+0x18), n = 0;
    const u32 *type = (const u32 *)*(const u32 *)(manager+0x128);
    if (count && (count > 0x10000 || !mapped_ptr(from,count*0x10) || !mapped_ptr(type,count*4))) return 0;
    los_world *w = &g_los_world;
    int changed = 0;
    for (u32 i = 0; i < count; i++, from += 0x10) {
        if (!from[0]) continue;
        if (n == LOS_WORLD_OBSTACLES || type[i] & (type[i]-1)) return 0;
        los_obstacle now = {((const float *)from)[1],((const float *)from)[2],((const float *)from)[3],type[i]};
        if (n >= w->obstacles || memcmp(&w->obstacle[n],&now,sizeof now)) changed = 1;
        w->obstacle[n++] = now;
    }
    if (n != w->obstacles) changed = 1;
    w->obstacles = n;
    g_los_world_of.obstacle_epoch += (u32)changed;
    return 1;
}

/* The numbers of every terrain type on this map for an observer of this kind, as los_ground_trace asks for them. 0 when
 * one cannot be read. The cost is that near the ground; high is what it comes to at a helicopter's full height. */
static int los_world_rules(los_type_rules *rules, float *high, u32 kind)
{
    u32 types = g_los_world.zones.types | 1;             /* 1: open ground, which no triangle carries */
    for (u32 i = 0; i < g_los_world.obstacles; i++) types |= g_los_world.obstacle[i].type;
    memset(rules,0,sizeof *rules); memset(high,0,LOS_TYPES*sizeof high[0]);
    for (u32 i = 0; i < LOS_TYPES; i++) {
        u32 type = i ? 1u << (i-1) : 0;
        if (type && !(types & type)) continue;
        u8 *descriptor = g_los_type(*g_los_types_manager,type);
        u8 copy[0x58];
        if (!probe_copy(copy,descriptor,sizeof copy)) return los_world_refused("a terrain type is not readable");
        memcpy(&rules->canopy[i],copy+0x48,4);
        rules->hard[i] = copy[0x56] != 0;
        rules->costly[i] = g_los_type_blocks(descriptor,kind) != 0;
        rules->cost[i] = g_los_forest_cost(descriptor,kind,LOS_TARGET_KIND,0);
        high[i] = g_los_forest_cost(descriptor,kind,LOS_TARGET_KIND,1);
    }
    return 1;
}

/* The same for an observer at a height (forest: 0 to 1, AB01E0), kept until something it depends on changes, and at most two
 * seconds; the height changes all the time. Null when a type cannot be read. */
static const los_type_rules *los_world_rules_for(u32 kind, float forest)
{
    static los_type_rules low, rules;
    static float high[LOS_TYPES];
    static struct { u32 kind, epoch, maps, tick; } of;
    if (of.maps != g_los_world_of.maps || of.kind != kind || of.epoch != g_los_world_of.obstacle_epoch || GetTickCount()-of.tick >= 2000) {
        of.maps = 0;
        if (!los_world_rules(&low,high,kind)) return 0;
        of.maps = g_los_world_of.maps; of.kind = kind; of.epoch = g_los_world_of.obstacle_epoch;
        of.tick = GetTickCount();
    }
    rules = low;
    for (u32 i = 0; i < LOS_TYPES; i++) rules.cost[i] = (high[i]-low.cost[i])*forest+low.cost[i];
    return &rules;
}
#endif
