/* What the rail's roster learns of the match's players (UI thread), for what is drawn on the ground (the simulation's
 * thread). Without the rail nobody writes it: no names, the side unknown. */
#ifndef WGMOD_PLAYERS_H
#define WGMOD_PLAYERS_H

static volatile int g_player_side = -1;   /* the local player's side as the rail shows it: 0 blue, 1 red, -1 unknown */

#define TEAM_NAME_MAX       4
/* Team names for allies' tags. */
typedef struct { volatile u32 seq; char name[TEAM_NAME_MAX+1]; } team_name;
static team_name g_team_names[20];
static void team_name_put(int number, const char *name)
{
    if (number < 0 || number >= 20 || !name) return;
    char tag[TEAM_NAME_MAX+1];
    u32 n = 0;
    for (const char *s = name; *s && n < TEAM_NAME_MAX; s++) {
        char c = *s;
        if (c >= 'a' && c <= 'z') c = (char)(c-32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) tag[n++] = c;
    }
    tag[n] = 0;
    team_name *t = &g_team_names[number];
    u32 i = 0;
    while (i <= n && t->name[i] == tag[i]) i++;
    if (i > n) return;
    t->seq++; __sync_synchronize();
    for (i = 0; i <= n; i++) t->name[i] = tag[i];
    __sync_synchronize(); t->seq++;
}
static void team_name_get(u32 number, char *out)
{
    out[0] = 0;
    if (number >= 20) return;
    team_name *t = &g_team_names[number];
    for (int tries = 0; tries < 4; tries++) {
        u32 a = t->seq;
        if (a & 1) continue;
        __sync_synchronize();
        for (u32 i = 0; i <= TEAM_NAME_MAX; i++) out[i] = t->name[i];
        __sync_synchronize();
        if (t->seq == a) { out[TEAM_NAME_MAX] = 0; return; }
    }
    out[0] = 0;
}

#endif
