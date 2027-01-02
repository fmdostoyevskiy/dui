/* Objective names from one camp's list on either side. Requires config.h and patch.h. */
#ifndef WGMOD_ZONE_NAMES_H
#define WGMOD_ZONE_NAMES_H

/* The client names each command zone once (0xBC7780), from TModernWarfareZoneNamesDico (the scenario's
 * CampToZoneNames: camp 0 = ALPHA, BRAVO..., camp 1 = ANNA, BORIS...) by the local player's camp. Every label,
 * popup and event reads that stored name, so replacing the camp argument of its only call covers them all.
 * The name is local to this client; nothing in the simulation reads it. */
#define ZN_CALL 0xBC77DCu
typedef void *(THISCALL *zn_name_fn)(void *dico, void *out, u32 zone, int camp, int letter);

static void *THISCALL zn_name(void *dico, void *out, u32 zone, int camp, int letter)
{
    return ((zn_name_fn)0xCBBA30)(dico, out, zone, g_zone_names, letter);
}

static const wg_fingerprint g_zn_guards[] = {
    {0xBC7780,0x8F,0x90D7D8C6u}, /* zone naming: local camp, the call and the stored name */
    {0xCBBA30,0xB3,0x29BDA018u}, /* dictionary lookup: argument layout */
};

static void install_zone_names(void)
{
    if (g_zone_names < 0) return;
    if (!images_match(g_zn_guards,sizeof g_zn_guards/sizeof g_zn_guards[0])) {
        log_s("dui: objective names disabled (build/layout fingerprint mismatch)\n");
        return;
    }
    patch_call(ZN_CALL, (void *)zn_name);
}

#endif
