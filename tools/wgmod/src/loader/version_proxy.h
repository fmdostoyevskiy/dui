/* Forward version.dll exports to the system DLL. Requires runtime.h. */
#ifndef WGMOD_VERSION_PROXY_H
#define WGMOD_VERSION_PROXY_H

#define VERSION_EXPORTS(X) \
    X(GetFileVersionInfoA) X(GetFileVersionInfoByHandle) X(GetFileVersionInfoExA) X(GetFileVersionInfoExW) \
    X(GetFileVersionInfoSizeA) X(GetFileVersionInfoSizeExA) X(GetFileVersionInfoSizeExW) X(GetFileVersionInfoSizeW) \
    X(GetFileVersionInfoW) X(VerFindFileA) X(VerFindFileW) X(VerInstallFileA) X(VerInstallFileW) \
    X(VerLanguageNameA) X(VerLanguageNameW) X(VerQueryValueA) X(VerQueryValueW)

#define X(n) void *p_##n; \
    __attribute__((naked)) void n(void) { __asm__ volatile("jmpl *_p_" #n); }
VERSION_EXPORTS(X)
#undef X

static int load_real_version(void)
{
    char path[300];
    u32 n = GetSystemDirectoryA(path, 260);
    if (!n) return 0;
    path[n] = 0;
    scat(path, "\\version.dll");
    HANDLE h = LoadLibraryA(path);
    if (!h) { log_s("dui: could not load system version.dll\n"); return 0; }
#define X(n) p_##n = GetProcAddress(h, #n);
    VERSION_EXPORTS(X)
#undef X
    return 1;
}

#endif
