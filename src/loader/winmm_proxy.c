/*
 * winmm.dll (loader for RE4MeleeAnytime)
 *
 * Why this exists: re4_tweaks (dinput8.dll) can chain-load exactly one extra
 * DLL through "WrappedDLLPath" in dinput8.ini, and that slot is already used
 * (for example by RE4LaserWidth.dll). Rather than touch that configuration,
 * this tiny proxy sits in Bin32 as winmm.dll, a DLL bio4.exe imports that is
 * not a Windows "KnownDLL", so Windows loads the copy next to the game first.
 *
 * It does two things only:
 *   1. loads the real C:\Windows\SysWOW64\winmm.dll and forwards every one of
 *      its exports (same names, same ordinals) through a jump table, and
 *   2. loads RE4MeleeAnytime.dll from the same folder.
 *
 * Deleting this file (and RE4MeleeAnytime.dll) fully uninstalls the mod.
 */
#include "../common/mini_win.h"
#include "winmm_names.h"

void* g_winmm_procs[WINMM_EXPORT_COUNT];   /* read by the generated jump stubs */

/* Only reached if the system winmm.dll lacks an export this proxy was built
   with (a much older or newer Windows). Returns an error code; the game only
   uses a handful of winmm functions (timers, joystick, sound) and all of them
   exist on every supported Windows version. */
static int __cdecl MissingExport(void) { return 1; /* MMSYSERR_ERROR */ }

static void LoadRealWinmm(void)
{
    wchar path[520];
    u32 n = GetSystemDirectoryW(path, 480);          /* SysWOW64 for a 32-bit process */
    if (!n || n >= 480) return;
    const wchar* tail = L"\\winmm.dll";
    for (int i = 0; tail[i]; i++) path[n++] = tail[i];
    path[n] = 0;

    HMODULE real = LoadLibraryW(path);
    for (int i = 0; i < WINMM_EXPORT_COUNT; i++) {
        void* p = 0;
        if (real) {
            if (kWinmmExports[i].name) p = GetProcAddress(real, kWinmmExports[i].name);
            else                       p = GetProcAddress(real, (LPCSTR)(uptr)kWinmmExports[i].ordinal);
        }
        g_winmm_procs[i] = p ? p : (void*)MissingExport;
    }
    if (!real) OutputDebugStringA("RE4MeleeAnytime loader: could not load the system winmm.dll\n");
}

static void LoadMod(HMODULE self)
{
    wchar path[600];
    u32 n = GetModuleFileNameW(self, path, 512);
    if (!n || n >= 512) return;
    while (n > 0 && path[n - 1] != '\\' && path[n - 1] != '/') n--;
    const wchar* name = L"RE4MeleeAnytime.dll";
    for (int i = 0; name[i]; i++) path[n++] = name[i];
    path[n] = 0;
    if (GetFileAttributesW(path) == 0xFFFFFFFFu) {
        OutputDebugStringA("RE4MeleeAnytime loader: RE4MeleeAnytime.dll not found next to winmm.dll\n");
        return;
    }
    if (!LoadLibraryW(path))
        OutputDebugStringA("RE4MeleeAnytime loader: RE4MeleeAnytime.dll failed to load\n");
}

BOOL WINAPI DllMain(HMODULE h, DWORD reason, void* reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        LoadRealWinmm();
        LoadMod(h);
    }
    return TRUE;
}
