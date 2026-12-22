/*
 * test_proxy.exe - offline check of the winmm.dll loader.
 *
 * Loads build\out\winmm.dll (the proxy) by full path in a 32-bit process, then:
 *   - checks it pulled in the real SysWOW64 winmm.dll,
 *   - calls a few forwarded functions through the proxy and compares with the real DLL,
 *   - checks RE4MeleeAnytime.dll was loaded next to it (it must stay inactive
 *     here, because the host is not bio4.exe; see RE4MeleeAnytime.log).
 * Usage: test_proxy.exe "<full path to proxy winmm.dll>"
 */
#include "../src/common/mini_win.h"

__declspec(dllimport) void   WINAPI ExitProcess(u32);
__declspec(dllimport) HANDLE WINAPI GetStdHandle(DWORD);
__declspec(dllimport) wchar* WINAPI GetCommandLineW(void);

static int g_fail;
static int slen(const char* s) { int n = 0; while (s[n]) n++; return n; }
static void Out(const char* s) { DWORD w; WriteFile(GetStdHandle((DWORD)-11), s, slen(s), &w, NULL); }
static void Check(const char* what, int ok) { char b[200]; wsprintfA(b, "%-52s %s\r\n", what, ok ? "OK" : "FAIL"); Out(b); if (!ok) g_fail++; }

typedef DWORD (WINAPI *u_v)(void);
typedef DWORD (WINAPI *u_u)(DWORD);
typedef DWORD (WINAPI *u_pu)(void*, DWORD);

void __cdecl mainCRTStartup(void)
{
    wchar* cl = GetCommandLineW();
    int q = 0;
    while (*cl && (q || (*cl != ' '))) { if (*cl == '"') q = !q; cl++; }
    while (*cl == ' ') cl++;
    wchar path[520]; int n = 0;
    for (; *cl && n < 519; cl++) if (*cl != '"') path[n++] = *cl;
    path[n] = 0;

    HMODULE proxy = LoadLibraryW(path);
    Check("proxy winmm.dll loads", proxy != NULL);
    if (!proxy) ExitProcess(1);
    HMODULE real = GetModuleHandleW(L"C:\\Windows\\SysWOW64\\winmm.dll");
    Check("real SysWOW64 winmm.dll loaded by the proxy", real != NULL && real != proxy);
    Check("RE4MeleeAnytime.dll loaded by the proxy", GetModuleHandleW(L"RE4MeleeAnytime.dll") != NULL);
    if (!real) ExitProcess(1);

    u_v pt = (u_v)GetProcAddress(proxy, "timeGetTime"), rt = (u_v)GetProcAddress(real, "timeGetTime");
    Check("timeGetTime exported by proxy (stub, not the real one)", pt && rt && pt != rt);
    if (pt && rt) { DWORD a = pt(), b = rt(); Check("timeGetTime through proxy matches real", (b - a) < 50); }

    u_v pn = (u_v)GetProcAddress(proxy, "joyGetNumDevs"), rn = (u_v)GetProcAddress(real, "joyGetNumDevs");
    Check("joyGetNumDevs through proxy matches real", pn && rn && pn() == rn());

    u_u pb = (u_u)GetProcAddress(proxy, "timeBeginPeriod"), pe = (u_u)GetProcAddress(proxy, "timeEndPeriod");
    Check("timeBeginPeriod/timeEndPeriod (stdcall, 1 arg) return 0", pb && pe && pb(1) == 0 && pe(1) == 0);

    /* stack stays balanced across a stdcall-with-args call through a stub */
    u_pu pc = (u_pu)GetProcAddress(proxy, "timeGetDevCaps");
    u32 caps[2] = {0, 0};
    Check("timeGetDevCaps through proxy fills caps", pc && pc(caps, 8) == 0 && caps[0] >= 1);

    Check("ordinal-only export #2 resolves", GetProcAddress(proxy, (LPCSTR)2) != NULL);

    Out(g_fail ? "RESULT: FAILED\r\n" : "RESULT: ALL CHECKS PASSED\r\n");
    ExitProcess(g_fail ? 1 : 0);
}
