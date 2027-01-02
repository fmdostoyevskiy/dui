/* What the player's machine is, for the log: Windows or Wine and the processor. Only ntdll and kernel32, which are ready
 * before any DllMain runs; the screen follows in the first battle, from camera.h. Requires runtime.h. */
#ifndef WGMOD_SYSTEM_LOG_H
#define WGMOD_SYSTEM_LOG_H

/* The processor's name, 48 characters in the last three extended CPUID leaves; empty when it has none. */
static void system_cpu_name(char name[49])
{
    u32 r[12], most, b, c, d;
    name[0] = 0;
    __asm__ volatile("cpuid" : "=a"(most), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000u));
    if (most < 0x80000004u) return;
    for (u32 i = 0; i < 3; i++)
        __asm__ volatile("cpuid" : "=a"(r[i*4]), "=b"(r[i*4+1]), "=c"(r[i*4+2]), "=d"(r[i*4+3]) : "a"(0x80000002u+i), "c"(0));
    memcpy(name,r,48);
    name[48] = 0;
}

static void log_system(void)
{
    sbuf b = SBUF(200);
    HANDLE ntdll = GetModuleHandleA("ntdll.dll");
    /* RtlGetVersion: GetVersionEx answers what the exe's manifest declares, not what runs. */
    u32 version[69] = {sizeof version};
    long (WINAPI *get_version)(u32 *) = ntdll ? (long (WINAPI *)(u32 *))GetProcAddress(ntdll,"RtlGetVersion") : 0;
    sb_s(&b,"dui: system: Windows ");
    if (get_version && !get_version(version)) {
        sb_u(&b,version[1]); sb_s(&b,"."); sb_u(&b,version[2]); sb_s(&b,"."); sb_u(&b,version[3]);
    } else sb_s(&b,"(version unknown)");
    const char *(*wine)(void) = ntdll ? (const char *(*)(void))GetProcAddress(ntdll,"wine_get_build_id") : 0;
    if (ntdll && !wine) wine = (const char *(*)(void))GetProcAddress(ntdll,"wine_get_version");
    if (wine) { sb_s(&b,", as Wine reports it ("); sb_s(&b,wine()); sb_s(&b,")"); }
    sb_log(&b);

    u32 info[9] = {0};
    char name[49];
    GetSystemInfo(info);
    system_cpu_name(name);
    const char *s = name;
    while (*s == ' ') s++;
    for (u32 n = slen(name); n && name[n-1] == ' ';) name[--n] = 0;
    sb_clear(&b);
    sb_s(&b,"dui: system: processor "); sb_s(&b,*s ? s : "(no name)"); sb_s(&b,", "); sb_u(&b,info[5]); sb_s(&b," threads");
    sb_log(&b);
}

/* The picture's size and the main monitor's, for the log: in the first battle, and when the picture changes. For
 * the UI thread only, which already made USER32 calls: a thread's first one makes it a Windows input thread (los.h). */
static void screen_log(const u32 size[2])
{
    static u32 logged[2];
    if (logged[0] == size[0] && logged[1] == size[1]) return;
    logged[0] = size[0]; logged[1] = size[1];
    sbuf b = SBUF(160);
    sb_s(&b,"dui: screen: the game draws "); sb_u(&b,size[0]); sb_s(&b,"x"); sb_u(&b,size[1]);
    HANDLE user = GetModuleHandleA("user32.dll");
    int (WINAPI *metric)(int) = user ? (int (WINAPI *)(int))GetProcAddress(user,"GetSystemMetrics") : 0;
    BOOL (WINAPI *mode)(const unsigned short *, u32, void *) =
        user ? (BOOL (WINAPI *)(const unsigned short *, u32, void *))GetProcAddress(user,"EnumDisplaySettingsW") : 0;
    u32 now[55] = {0};                          /* DEVMODEW: its size at +68, width, height at +172, refresh rate at +184 */
    now[17] = sizeof now;
    if (mode && mode(0,0xFFFFFFFFu /* as it is set now */,now)) {
        sb_s(&b,", monitor "); sb_u(&b,now[43]); sb_s(&b,"x"); sb_u(&b,now[44]); sb_s(&b," at "); sb_u(&b,now[46]); sb_s(&b," Hz");
    }
    if (metric) {                               /* smaller than the monitor: Windows' display scaling */
        sb_s(&b,", "); sb_i(&b,metric(0)); sb_s(&b,"x"); sb_i(&b,metric(1)); sb_s(&b," as Windows tells the game");
    }
    sb_log(&b);
}

#endif
