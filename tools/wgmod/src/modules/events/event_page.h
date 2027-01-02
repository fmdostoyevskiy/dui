/* The event log as a page of the rail: copies the history's rows. */
#ifndef WGMOD_EVENT_PAGE_H
#define WGMOD_EVENT_PAGE_H

#include "lib/rail_parts.h"
#include "event_queue.h"

_Static_assert(EQ_CAPACITY <= RAIL_LINES && EQ_TEXT <= RAIL_TEXT, "every event fits the page");

static void eq_lines(const eq_queue *q, rail_lines *out)
{
    static const eq_mask bad = EQ_BIT(EQ_DESTROYED) | EQ_BIT(EQ_FOB_LOST) | EQ_BIT(EQ_SUPPLY_LOST) | EQ_BIT(EQ_BOAT_LOST) |
        EQ_BIT(EQ_TEAM_WINNING_LOST) | EQ_BIT(EQ_ENEMY_WINNING) | EQ_BIT(EQ_MATCH_LOST);
    out->count = q->count;
    for (u32 i = 0; i < q->count; i++) {
        const eq_event *e = &q->row[i];
        rail_line *r = &out->line[i];
        r->id = e->revision; r->time_ms = e->time_ms; r->count = e->count;
        r->clickable = e->located; r->bad = (bad & EQ_BIT(e->kind)) != 0;
        eq_copy(r->text,e->text,sizeof r->text);
    }
}

#endif
