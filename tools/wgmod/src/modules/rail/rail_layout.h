/* Right HUD: the icon-rail mockup, using the selected-unit panel's drawing/font/palette.
 * Pure layout and hit testing; no engine objects or input polling here. */
#ifndef WGMOD_RAIL_LAYOUT_H
#define WGMOD_RAIL_LAYOUT_H

#include "modules/events/event_queue.h"
#define RH_PLAYERS 20
#define RH_PING_HIGH 250              /* ms; from here the roster's ping turns red */
#define RH_PING_HIGH_INK GP_BLOCK_18  /* dull red #8C5151: close to the muted ping, just warmer */
#define RH_GONE_INK GP_TEXT_21        /* grey #878787, the panel's "off" text (PX_DIM) */
enum { RH_NONE, RH_FASTER, RH_SLOWER, RH_MARK0, RH_MARK1, RH_MARK2, RH_MARK3,
       RH_LOS0, RH_LOS1, RH_LOS2, RH_LOS3, RH_PLAYERS_TOGGLE, RH_MESH, RH_TIMER, RH_EVENT0 };
/* state: the player's TTeam+0x13C (RH_TEAM_*), or -1 when the rail could not link the row to its team. */
#define RH_NAME 100   /* bytes: 32 characters of three */
typedef struct { char name[RH_NAME]; int score, ping, state, gone; } rh_player;
typedef struct {
    int score[2], target[2], count[2];
    char gain[2][24];
    int dim[2];   /* the side is not winning (drawing, losing or too early to say): its total and bar are greyed */
    rh_player player[2][RH_PLAYERS];
    int speed, speeds, markers, marker, los, open;
    /* Game clock, whole seconds. Hidden unless the match has a clock; clickable when both readings exist. */
    int has_left, has_spent, timer_left, timer_spent, timer_view;   /* timer_view: 0 = time left, 1 = elapsed */
    u32 controls;
    int events_enabled;
    int own;   /* the local player's side (0 or 1), or -1 */
    const eq_queue *events;
} rh_model;
typedef struct {
    float rect[4], players[4], timer[4], button[RH_TIMER + 1][4];
    float s, head;   /* head: height of the clock block above the speed arrows (0 without a clock) */
    int los, open;
    u32 event_count, navigable;
} rh_layout;

/* Who has left the match. The game's own record is the player's TTeam state (rail.h reads it): the scripted
 * TWorld.PlayerSurrender calls TTeam.ApplySurrender, which turns "playing" into "surrendered", or "left" when it came
 * from a disconnect. That is exact and immediate. Without it (row not linked to a team) the fallback is the ping: the
 * native updater (0x11DD090) writes -1 for a player missing from the network table, as after a disconnect; AI players
 * and the host never have a ping. So a player whose ping was reading and then stopped for RH_GONE_MS is gone, and
 * comes back if it reads again. Rows are matched by team and name (zero-padded, compared whole) across frames; gone
 * rows keep their order at the bottom. */
#define RH_TEAM_PLAYING     0xA
#define RH_TEAM_SURRENDERED 3
#define RH_TEAM_LEFT        7
#define RH_GONE_MS 3000u
typedef struct { char name[RH_NAME]; u32 silent_since; int heard, silent; } rh_seen;
typedef struct { rh_seen p[2][RH_PLAYERS]; int n[2]; } rh_roster;

static void rh_roster_update(rh_roster *r, rh_model *m, u32 now)
{
    for (int t = 0; t < 2; t++) {
        rh_player sorted[RH_PLAYERS];
        int n = m->count[t] < RH_PLAYERS ? m->count[t] : RH_PLAYERS, live = 0;
        for (int i = 0; i < n; i++) {
            rh_player *p = &m->player[t][i];
            rh_seen *e = 0;
            int nth = 0;   /* players may share a name: the second of it is not the first */
            for (int k = 0; k < i; k++) nth += !memcmp(m->player[t][k].name,p->name,sizeof p->name);
            for (int k = 0; k < r->n[t] && !e; k++)
                if (!memcmp(r->p[t][k].name,p->name,sizeof p->name) && !nth--) e = &r->p[t][k];
            if (!e && r->n[t] < RH_PLAYERS) {
                e = &r->p[t][r->n[t]++];
                memset(e,0,sizeof *e);
                memcpy(e->name,p->name,sizeof e->name);
            }
            p->gone = 0;
            if (e) {
                if (p->ping >= 0) { e->heard = 1; e->silent = 0; }
                else if (e->heard) {
                    if (!e->silent) { e->silent = 1; e->silent_since = now; }
                    p->gone = now-e->silent_since >= RH_GONE_MS;
                }
            }
            if (p->state >= 0) p->gone = p->state == RH_TEAM_SURRENDERED || p->state == RH_TEAM_LEFT;
            live += !p->gone;
        }
        for (int i = 0, a = 0, b = live; i < n; i++) sorted[m->player[t][i].gone ? b++ : a++] = m->player[t][i];
        memcpy(m->player[t],sorted,n*sizeof *sorted);
    }
}

/* The native gain text mixes the number with markup, e.g. "[+0]#conquest", where "#conquest" is an inline icon in
 * vanilla. Keeps only the signed number ("+0"), skipping "#tag" words (which may contain digits); empty if none. */
static void rh_gain_number(char *s)
{
    const char *p = s;
    char sign = '+';
    while (*p) {
        if (*p == '#') {
            p++;
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_') p++;
            continue;
        }
        if ((*p == '+' || *p == '-') && p[1] >= '0' && p[1] <= '9') { sign = *p++; break; }
        if (*p >= '0' && *p <= '9') break;
        p++;
    }
    if (!*p) { s[0] = 0; return; }
    char out[24];
    int n = 0;
    out[n++] = sign;
    while (*p >= '0' && *p <= '9' && n < (int)sizeof out - 1) out[n++] = *p++;
    out[n] = 0;
    memcpy(s,out,n+1);
}

/* The match rules object keeps one float of seconds (rules+8) that the base tick counts down (timer mode 1) or up
 * (mode 2), plus the (minutes, seconds) of the half- and quarter-time announcements. Those are only armed for
 * countdown matches, where the clock reads time left when they fire, so the match length is twice the first and four
 * times the second. Without a consistent pair there is no length, hence no elapsed reading in a countdown match. */
static void rh_clock_derive(rh_model *m, int mode, float value, int pairs, const int *ms)
{
    m->has_left = m->has_spent = m->timer_left = m->timer_spent = 0;
    if (!(value >= 0 && value < 360000.0f)) return;
    if (mode == 2) { m->has_spent = 1; m->timer_spent = (int)value; return; }
    if (mode != 1) return;
    int left = (int)value; if ((float)left < value) left++;   /* a countdown shows the second still to run */
    m->has_left = 1; m->timer_left = left;
    int half = pairs >= 1 ? ms[0]*60+ms[1] : 0, quarter = pairs >= 2 ? ms[2]*60+ms[3] : 0;
    int total = half > 0 && half < 100000 ? 2*half : 0;
    if (total && quarter > 0 && (4*quarter > total+4 || 4*quarter+4 < total)) total = 0;
    if (total && (float)total+1 >= value) {
        m->has_spent = 1;
        m->timer_spent = (float)total > value ? (int)((float)total-value) : 0;
    }
}

/* The tick can leave a finished countdown a little below zero, which rh_clock_derive takes for "no clock". ran: a
 * countdown has shown in this match, so it stands at 0:00 from then on. */
static float rh_clock_floor(int *ran, int mode, float value)
{
    if (mode != 1) return value;
    if (value > 0 && value < 360000.0f) *ran = 1;
    return *ran && value < 0 ? 0 : value;
}

static int rh_clock_shows_spent(const rh_model *m)
{ return m->has_spent && (!m->has_left || m->timer_view); }

static void rh_clock_text(sbuf *b, int seconds)
{
    if (seconds < 0) seconds = 0;
    if (seconds > 999*60+59) seconds = 999*60+59;
    sb_clock(b,(u32)seconds);
}

/* What the players button opens: 0 nothing, 1 the roster, 2 the event log. */
static int rh_cycle(int current, int events_enabled)
{ return current == 0 ? 1 : current == 1 && events_enabled ? 2 : 0; }

static int rh_contains(const float *r, float x, float y)
{ return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }

/* The rail always ends at right. The roster opens towards the battlefield (left).
 * Shrink uniformly when the minimap/orders leave less than the mockup's 400px. */
static int rh_arrange(rh_layout *l, float right, float top, float bottom, float scale, const rh_model *m)
{
    memset(l, 0, sizeof *l);
    float height = 400; /* keep room for all twenty players when speed is unavailable */
    int clock = m->has_left || m->has_spent;
    if (clock) height += 30;
    if (scale <= 0 || bottom <= top) return 0;
    if (height * scale > bottom - top) scale = (bottom - top) / height;
    if (scale < 0.5f) return 0;
    l->s = scale; l->los = m->los; l->open = m->open;
    float x = right - 44 * scale, y = top, s = scale;
    l->rect[0] = x; l->rect[1] = y; l->rect[2] = right; l->rect[3] = top + height * s;
    if (clock) {
        float a[4] = {x+4*s,y+5*s,right-4*s,y+27*s};
        memcpy(l->timer, a, sizeof a);
        memcpy(l->button[RH_TIMER], a, sizeof a);   /* always hoverable for its tip; a click acts only with both readings */
        l->head = 30*s; y += l->head;
    }
    if (m->speeds) {
        float a[4] = {x+5*s,y+7*s,right-5*s,y+21*s};
        memcpy(l->button[RH_FASTER], a, sizeof a);
        a[1] = y+37*s; a[3] = y+51*s;
        memcpy(l->button[RH_SLOWER], a, sizeof a);
        y += 56*s;
    }
    y += 194*s;
    for (int i = 0; i < 4; i++) {
        int id = (m->los ? RH_LOS0 : RH_MARK0) + i;
        if (!m->los && !m->markers) continue;
        float a[4] = {x+5*s,y+i*27*s,right-5*s,y+(i*27+24)*s};
        memcpy(l->button[id], a, sizeof a);
    }
    float a[4] = {x+5*s,y+117*s,right-5*s,y+141*s};
    memcpy(l->button[m->los ? RH_MESH : RH_PLAYERS_TOGGLE], a, sizeof a);
    l->players[0] = x-215*s; l->players[1] = top;
    l->players[2] = x+s; l->players[3] = top+(52+17*(m->count[0]+m->count[1]))*s;
    if (l->players[3] > l->rect[3]) l->players[3] = l->rect[3];
    if (m->open == 2) {
        l->players[0] = x-360*s;
        l->event_count = m->events ? m->events->count : 0;
        if (l->event_count > EQ_CAPACITY) l->event_count = EQ_CAPACITY;
        l->players[3] = top+(36+17*(l->event_count ? l->event_count : 1))*s;
        for (u32 i = 0; i < l->event_count; i++)
            if (m->events->row[i].located) l->navigable |= 1u<<i;
    }
    return 1;
}

static int rh_event_hit(const rh_layout *l, float x, float y)
{
    if (l->open != 2 || !rh_contains(l->players,x,y) || y < l->players[1]+30*l->s) return -1;
    int row = (int)((y-l->players[1]-30*l->s)/(17*l->s));
    return row >= 0 && (u32)row < l->event_count && (l->navigable & (1u<<row)) ? row : -1;
}

static int rh_hit(const rh_layout *l, float x, float y)
{
    for (int i = 1; i <= RH_TIMER; i++)
        if (rh_contains(l->button[i],x,y)) return i;
    int row = rh_event_hit(l,x,y);
    return row >= 0 ? RH_EVENT0+row : RH_NONE;
}

/* Whether a press in one layout still means the same control in the other. The event list may have grown meanwhile. */
static int rh_same_controls(const rh_layout *a, const rh_layout *b)
{
    return a->los == b->los && a->open == b->open && !memcmp(a->rect,b->rect,sizeof a->rect) &&
        !memcmp(a->button,b->button,sizeof a->button);
}

/* Only a press and release on the same live control constitute a click. */
static int rh_click(int *pressed, int hit, int left, int blocked)
{
    if (blocked) { *pressed = RH_NONE; return RH_NONE; }
    if (left == 1) *pressed = hit;
    if (left != 2) return RH_NONE;
    int action = hit && *pressed == hit ? hit : RH_NONE;
    *pressed = RH_NONE;
    return action;
}

static void rh_text_in(pdraw *d, const pf_size *f, float x, float y, float width, const char *text, u32 color,
                       int align)
{
    float w = pl_text_w(f,text);
    if (align == 1 && w < width) x += (width-w)/2;
    if (align == 2 && w < width) x += width-w;
    pl_text_fit(d,f,x,y,text,width,color);
}

static void rh_text(pdraw *d, float x, float y, float width, float px, const char *text, u32 color, int align)
{ rh_text_in(d,pf_pick(px*d->s),x,y,width,text,color,align); }

/* A live number: tabular digits (pf_num), so it keeps its width as it changes. */
static void rh_num(pdraw *d, float x, float y, float width, float px, const char *text, u32 color, int align)
{ rh_text_in(d,pf_num(pf_pick(px*d->s)),x,y,width,text,color,align); }

/* Match the bottom panel's pixel-aligned geometry in both renderer paths. */
static void rh_rect(pdraw *d, float x0, float y0, float x1, float y1, u32 color)
{ pd_rect(d,snap(x0),snap(y0),snap(x1),snap(y1),color); }
static void rh_frame(pdraw *d, float x0, float y0, float x1, float y1, float t, u32 color)
{ pd_frame(d,snap(x0),snap(y0),snap(x1),snap(y1),snap(t),color); }
static void rh_button(pdraw *d, float x0, float y0, float x1, float y1, float t, int off)
{ pl_button(d,snap(x0),snap(y0),snap(x1),snap(y1),snap(t),off); }
static void rh_hover(pdraw *d, const float *r, float t)
{ pl_hover(d,snap(r[0]),snap(r[1]),snap(r[2]),snap(r[3]),snap(t)); }

static const char *rh_tip(int id)
{
    static const char *const tip[] = {"FASTER","SLOWER","ATTACK","DEFEND","HELP","CUSTOM MESSAGE",
                                      "STEALTH / EXPOSURE","OPTICS / SPOTTING","WEAPON RANGES","FRONT ARMOR",
                                      "PLAYERS","LINE OF SIGHT MESH","TIME"};
    return id >= RH_FASTER && id <= RH_TIMER ? tip[id-RH_FASTER] : 0;
}

/* Small bitmap symbols stay crisp at HUD scales, independent of font coverage. */
static void rh_icon(pdraw *d, const float *r, int icon, u32 color)
{
    static const char *const bits[6] = {
        "0001000" "0011100" "0111110" "0001000" "0001000" "0001000" "0001000", /* attack */
        "1111111" "1000001" "1000001" "1000001" "0100010" "0010100" "0001000", /* shield */
        "0011100" "0011100" "1111111" "1111111" "1111111" "0011100" "0011100", /* help */
        "1111111" "1000001" "1010101" "1000001" "1111111" "0010000" "0100000", /* message */
        "0001000" "0011100" "0111110" "1111111" "0000000" "0000000" "0000000", /* up */
        "0001000" "0011100" "0111110" "1111111" "0000000" "0000000" "0000000"  /* down, flipped */
    };
    float p = d->s*2, x = (r[0]+r[2]-7*p)/2, y = (r[1]+r[3]-7*p)/2;
    if (icon >= 4) p = d->s; /* compact arrows in the speed selector */
    x = (r[0]+r[2]-7*p)/2; y = (r[1]+r[3]-7*p)/2;
    for (int row = 0; row < 7; row++) for (int col = 0; col < 7; col++) {
        int rr = icon == 5 ? 6-row : row;
        if (bits[icon][rr*7+col] == '1') rh_rect(d,snap(x+col*p),snap(y+row*p),snap(x+(col+1)*p),snap(y+(row+1)*p),color);
    }
}

static void rh_draw(pdraw *d, const rh_layout *l, const rh_model *m, int hover)
{
    float s = l->s, x = l->rect[0], top = l->rect[1], right = l->rect[2];
    d->s = s;
    rh_rect(d,x,top,right,l->rect[3],PL_BG);
    rh_frame(d,x,top,right,l->rect[3],s,PL_EDGE);
    float ty = top+l->head;   /* the rest of the rail hangs below the clock block */
    if (l->timer[2] > l->timer[0]) {
        const float *t = l->timer;
        int spent = rh_clock_shows_spent(m);
        sbuf c = SBUF(160); rh_clock_text(&c,spent ? m->timer_spent : m->timer_left);
        rh_rect(d,t[0],t[1],t[2],t[3],PL_HEAD);
        rh_frame(d,t[0],t[1],t[2],t[3],s,PL_LINE);
        rh_num(d,t[0],t[1]+15*s,t[2]-t[0],11,c.b,PL_TEXT,1);
        if (hover == RH_TIMER && m->has_left && m->has_spent) rh_hover(d,t,s);
        rh_rect(d,x+7*s,top+29*s,right-7*s,top+30*s,PL_LINE);
    }
    float y = ty+8*s;
    if (m->speeds) {
        static const char *const speed[] = {"BT","VS","S","N","F","VF"};
        for (int i = RH_FASTER; i <= RH_SLOWER; i++) {
            const float *r = l->button[i];
            int disabled = i == RH_FASTER ? m->speed >= m->speeds-1 : m->speed <= 0;
            rh_button(d,r[0],r[1],r[2],r[3],s,disabled);
            rh_icon(d,r,i == RH_FASTER ? 4 : 5,disabled ? PL_MUTE : PL_TEXT);
            if (hover == i && !disabled) rh_hover(d,r,s);
        }
        rh_text(d,x,ty+33*s,44*s,10,m->speed >= 0 && m->speed < 6 ? speed[m->speed] : "?",PL_TEXT,1);
        y = ty+64*s;
        rh_rect(d,x+7*s,y-5*s,right-7*s,y-4*s,PL_LINE);
    }
    const u32 team[2] = {GP_TEXT_9,GP_TEXT_6};
    const u32 total[2] = {m->dim[0] ? RH_GONE_INK : team[0], m->dim[1] ? RH_GONE_INK : team[1]};
    sbuf b = SBUF(160); sb_i(&b,m->score[0]);
    rh_num(d,x+2*s,y+10*s,40*s,10,b.b,total[0],1);
    rh_num(d,x+2*s,y+24*s,40*s,9,m->gain[0],team[0],1);
    float bar = y+30*s;
    for (int i = 0; i < 2; i++) {
        float bx = x+(9+i*16)*s;
        float fraction = m->target[i] > 0 ? (float)m->score[i]/m->target[i] : 0;
        if (fraction < 0) fraction = 0;
        if (fraction > 1) fraction = 1;
        rh_rect(d,bx,bar,bx+10*s,bar+104*s,PL_HP_EMPTY);
        rh_rect(d,bx+s,bar+(103-102*fraction)*s,bx+9*s,bar+103*s,total[i]);
        rh_frame(d,bx,bar,bx+10*s,bar+104*s,s,PL_LINE);
    }
    rh_num(d,x+2*s,bar+117*s,40*s,9,m->gain[1],team[1],1);
    sb_clear(&b); sb_i(&b,m->score[1]);
    rh_num(d,x+2*s,bar+131*s,40*s,10,b.b,total[1],1);
    sb_clear(&b);
    if (m->target[0] > 0 && m->target[0] == m->target[1]) { sb_s(&b,"/"); sb_i(&b,m->target[0]); }
    else if (m->target[0] > 0 || m->target[1] > 0) sb_s(&b,"/ VAR");
    else sb_s(&b,"/ --");
    rh_num(d,x+s,bar+147*s,42*s,9,b.b,PL_MUTE,1);
    y = ty+(m->speeds ? 250 : 194)*s;
    rh_rect(d,x+7*s,y-8*s,right-7*s,y-7*s,PL_LINE);
    static const char *const los[] = {"SLT","OPT","WPN","FA"};
    for (int i = 0; i < 4; i++) {
        int id = (m->los ? RH_LOS0 : RH_MARK0)+i;
        const float *r = l->button[id];
        if (r[2] <= r[0]) continue;
        int on = m->los ? (m->controls & (1u<<i)) != 0 : m->marker == i;
        /* Idle markers are available actions; only LoS toggles use the grey off state. */
        rh_button(d,r[0],r[1],r[2],r[3],s,m->los && !on);
        if (m->los) rh_text(d,r[0],r[1]+16*s,r[2]-r[0],10,los[i],on ? PL_TEXT : PL_OFF_T,1);
        else rh_icon(d,r,i,PL_TEXT);
        if (hover == id || (!m->los && on)) rh_hover(d,r,s);
    }
    const float *r = l->button[m->los ? RH_MESH : RH_PLAYERS_TOGGLE];
    rh_rect(d,x+7*s,r[1]-6*s,right-7*s,r[1]-5*s,PL_LINE);
    int mesh_on = (m->controls & LOS_CONTROL_MESH) != 0;
    rh_button(d,r[0],r[1],r[2],r[3],s,m->los && !mesh_on);
    sb_clear(&b);
    if (m->los) sb_s(&b,"MESH");
    else {
        sb_s(&b,m->open ? "> " : "< ");
        if (m->open == 2) sb_s(&b,"LOG"); else sb_i(&b,m->count[0]+m->count[1]);
    }
    rh_num(d,r[0],r[1]+16*s,r[2]-r[0],10,b.b,m->los && !mesh_on ? PL_OFF_T : PL_TEXT,1);
    if (hover == (m->los ? RH_MESH : RH_PLAYERS_TOGGLE) || (!m->los && m->open)) rh_hover(d,r,s);
    if (m->open == 1) {
        float px = l->players[0], pr = l->players[2], py = top+6*s;
        rh_rect(d,px,top,pr,l->players[3],PL_BG);
        rh_frame(d,px,top,pr,l->players[3],s,PL_EDGE);
        for (int t = 0; t < 2; t++) {
            rh_rect(d,px+6*s,py,pr-6*s,py+16*s,PL_HEAD);
            rh_text(d,px+10*s,py+12*s,116*s,9,t ? "TEAM B" : "TEAM A",team[t],0);
            rh_text(d,pr-70*s,py+12*s,36*s,9,"SCORE",team[t],2);
            rh_text(d,pr-30*s,py+12*s,20*s,9,"MS",team[t],2);
            py += 16*s;
            for (int i = 0; i < m->count[t] && i < RH_PLAYERS; i++,py+=17*s) {
                if (py+17*s > l->players[3]-s) break;
                const rh_player *p = &m->player[t][i];
                u32 ink = p->gone ? RH_GONE_INK : PL_TEXT;
                rh_text(d,px+10*s,py+12*s,122*s,11,p->name,ink,0);
                /* Bold: the team's topmost player still in the match, who controls its surrendered players' units.
                 * Gone rows have sunk, so that is the first row. The font has one weight: draw again, shifted. */
                if (!i && !p->gone) rh_text(d,px+10*s+(s < 2 ? 1 : 2),py+12*s,122*s,11,p->name,ink,0);
                sb_clear(&b); if (p->score >= 0) sb_i(&b,p->score); else sb_s(&b,"--");
                rh_num(d,pr-70*s,py+12*s,36*s,10,b.b,ink,2);
                sb_clear(&b); if (p->ping >= 0) sb_i(&b,p->ping); else sb_s(&b,"--");
                rh_num(d,pr-30*s,py+12*s,20*s,9,b.b,
                        p->gone ? RH_GONE_INK : p->ping >= RH_PING_HIGH ? RH_PING_HIGH_INK : PL_MUTE,2);
            }
            py += 4*s;
        }
    }
    if (m->open == 2) {
        float px = l->players[0], pr = l->players[2], py = top+30*s;
        /* Chat-like translucent dark window, compact timestamped lines, thin frame. */
        rh_rect(d,px,top,pr,l->players[3],GP_BLOCK_10);
        rh_frame(d,px,top,pr,l->players[3],s,PL_EDGE);
        rh_text(d,px+10*s,top+17*s,170*s,11,"BATTLEFIELD LOG",PL_TEXT,0);
        sb_clear(&b);
        sb_i(&b,(int)l->event_count); sb_s(&b," / 20");
        rh_num(d,pr-70*s,top+17*s,60*s,9,b.b,PL_MUTE,2);
        rh_rect(d,px+6*s,top+24*s,pr-6*s,top+25*s,PL_LINE);
        if (!l->event_count) rh_text(d,px+10*s,py+12*s,320*s,10,"No events yet",PL_MUTE,0);
        for (u32 i = 0; i < l->event_count; i++,py+=17*s) {
            const eq_event *e = &m->events->row[i];
            if (hover == RH_EVENT0+(int)i) rh_rect(d,px+s,py,pr-s,py+17*s,PL_HEAD);
            sb_clear(&b); sb_clock(&b,e->time_ms/1000);
            rh_num(d,px+7*s,py+12*s,36*s,9,b.b,PL_MUTE,0);
            rh_text(d,px+44*s,py+12*s,8*s,10,e->located ? ">" : "",PL_MUTE,0);
            u32 color = e->kind == EQ_DESTROYED || e->kind == EQ_FOB_LOST || e->kind == EQ_SUPPLY_LOST ||
                        e->kind == EQ_BOAT_LOST || e->kind == EQ_TEAM_WINNING_LOST ||
                        e->kind == EQ_ENEMY_WINNING || e->kind == EQ_MATCH_LOST ? PL_BAD : PL_TEXT;
            rh_text(d,px+56*s,py+12*s,(e->count > 1 ? 255 : 295)*s,10,e->text,color,0);
            if (e->count > 1) {
                sb_clear(&b); sb_s(&b,"x"); sb_i(&b,e->count > 9999 ? 9999 : (int)e->count);
                if (e->count > 9999) sb_s(&b,"+");
                rh_num(d,pr-48*s,py+12*s,40*s,9,b.b,PL_MUTE,2);
            }
        }
    }
    int speed_off = (hover == RH_FASTER && m->speed >= m->speeds-1) || (hover == RH_SLOWER && m->speed <= 0);
    if (rh_tip(hover) && !speed_off && !(hover == RH_PLAYERS_TOGGLE && m->open)) {
        const float *h = l->button[hover];
        float w = 140*s, tx = (m->open ? l->players[0] : x)-w-4*s;
        rh_rect(d,tx,h[1],tx+w,h[1]+24*s,PL_BG);
        rh_frame(d,tx,h[1],tx+w,h[1]+24*s,s,PL_EDGE);
        const char *tip = hover != RH_PLAYERS_TOGGLE ? rh_tip(hover) :
            m->events_enabled ? "PLAYERS / EVENT LOG" : rh_tip(hover);
        if (hover == RH_TIMER) tip = rh_clock_shows_spent(m) ? "TIME ELAPSED" : "TIME REMAINING";
        rh_text(d,tx+4*s,h[1]+16*s,w-8*s,10,tip,PL_TEXT,1);
    }
}

#endif
