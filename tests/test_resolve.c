/*
 * test_resolve.exe - offline check of RE4MeleeAnytime's signature scanning.
 *
 * Maps bio4.exe as an image (no code runs, nothing is written to the file),
 * runs the mod's real Resolve() on it, and compares every result with the
 * addresses found by hand while reverse-engineering Steam 1.1.0.
 *
 * Usage: test_resolve.exe "<path>\bio4.exe"     (exit code 0 = all checks passed)
 */
#include "../src/mod/RE4MeleeAnytime.c"

__declspec(dllimport) void   WINAPI ExitProcess(u32);
__declspec(dllimport) HANDLE WINAPI GetStdHandle(DWORD);
__declspec(dllimport) wchar* WINAPI GetCommandLineW(void);

static int g_fail;

static void Out(const char* s) { DWORD w; WriteFile(GetStdHandle((DWORD)-11), s, str_len(s), &w, NULL); }

static void Check(const char* what, u32 got, u32 want)
{
    char b[200];
    wsprintfA(b, "%-34s got %08X  expected %08X  %s\r\n", what, got, want, got == want ? "OK" : "MISMATCH");
    Out(b);
    if (got != want) g_fail++;
}

#define VA(x) ((u32)((x) - g_base + 0x400000u))   /* report as if loaded at the preferred base */

void __cdecl mainCRTStartup(void)
{
    /* argument = everything after the program name */
    wchar* cl = GetCommandLineW();
    int q = 0;
    while (*cl && (q || (*cl != ' '))) { if (*cl == '"') q = !q; cl++; }
    while (*cl == ' ') cl++;
    wchar path[520]; int n = 0;
    for (; *cl && n < 519; cl++) if (*cl != '"') path[n++] = *cl;
    path[n] = 0;

    g_logEnabled = 1;
    g_log = GetStdHandle((DWORD)-11);
    HMODULE h = LoadLibraryExW(path, NULL, 0x00000001 /* DONT_RESOLVE_DLL_REFERENCES */);
    if (!h) { Out("cannot map bio4.exe\r\n"); ExitProcess(2); }
    g_base = (uptr)h;
    if (!ParseSections()) { Out("ParseSections failed\r\n"); ExitProcess(2); }
    u32 ts = rd32(g_base + rd32(g_base + 0x3C) + 8);
    Check("PE timestamp", ts, EXPECTED_TIMESTAMP);

    Out("---- Resolve() log ----\r\n");
    int ok = Resolve();
    Out("---- checks ----\r\n");
    Check("Resolve() result", (u32)ok, 1);
    Check("PlSetEvtFunc", VA((uptr)G.plSetEvtFunc), 0x681130);
    Check("pPL (player pointer)", VA(G.ppPlayer), 0xC57054);
    Check("action routine variable", VA(G.evtRoutineVar), 0xC1BCC4);
    Check("kick routine", VA(G.kickRoutine), 0x449E40);
    Check("pG (GLOBAL_WK pointer)", VA(G.ppGlobal), 0xC06F3C);
    Check("motion pack field (variant B)", G.gMotionFieldB, 0x50);
    Check("motion offset B", G.motionOfsB, 0x94);
    Check("motion offset A", G.motionOfsA, 0xA74);
    Check("cDmgInfo::set (via thunk)", VA(FollowThunk((uptr)G.dmgInfoSet)), 0x5AEF70);
    Check("vanilla kick radius (float bits)", *(u32*)&G.vanillaRadius, 0x44960000 /* 1200.0f */);
    Check("damage tables found", (u32)G.nDmgTables, 12);
    {
        int hasDefault = 0;
        for (int i = 0; i < G.nDmgTables; i++) if (VA(G.dmgTables[i]) == 0xC001B8) hasDefault = 1;
        Check("default damage table present", (u32)hasDefault, 1);
        Check("default kick damage", rd32(G.dmgTables[0] - VA(G.dmgTables[0]) + 0xC001B8 + WEP_KICK * 4), 200);
    }
    Check("Ashley pointer", VA(G.ppAshley), 0xC57060);
    Check("EmMgr", VA(G.emMgr), 0xBFDB04);
    Check("cEm10 vtable", VA(G.em10Vtbl), 0xB1035C);
    Check("action prompt active flag", VA(G.actBtnActive), 0xC50302);
    Check("cPlLeon::move vtable slot", VA(G.leonVtblSlot), 0xB27E6C);
    Check("slot leads to cPlayer::move", VA(FollowThunk(FollowThunk(rd32(G.leonVtblSlot)))), 0x764D20);

    /* ---- other characters (v1.2.0) ---- */
    Check("Krauser melee routine", VA(G.krRoutine), 0x433F10);
    Check("Krauser motion offset 1", G.krOfs[0], 0xA74);
    Check("Krauser motion offset 2", G.krOfs[1], 0xA78);
    Check("Wesker melee routine", VA(G.wkRoutine), 0x434BA0);
    Check("Wesker motion offset", G.wkOfs, 0xAD0);
    {
        static const char* nm[6] = { "Leon", "Ashley", "Ada", "HUNK", "Krauser", "Wesker" };
        for (int i = 0; i < 6; i++) {
            if (i == 1) { Check("Ashley not hooked", (u32)G.vtSlot[1], 0); continue; }
            char b[64]; int k = 0; const char* p = nm[i]; while (*p) b[k++] = *p++;
            const char* s = " move slot -> cPlayer::move"; while (*s) b[k++] = *s++; b[k] = 0;
            uptr f = G.vtSlot[i] ? FollowThunk(FollowThunk(rd32(G.vtSlot[i]))) : 0;
            if (i == 4 && f) { Check("Krauser's own move", VA(f), 0x8FF530); f = FollowThunk(FollowThunk(f + 8 + rd32(f + 4))); }
            Check(b, f ? VA(f) : 0, 0x764D20);
        }
        int distinct = 1;
        for (int i = 0; i < 6; i++) for (int j = i + 1; j < 6; j++) if (G.vtSlot[i] && G.vtSlot[i] == G.vtSlot[j]) distinct = 0;
        Check("each class has its own slot", (u32)distinct, 1);
    }

    /* ---- controller tap / double-tap logic (pure function, simulated frames) ---- */
    Out("---- controller tap logic ----\r\n");
    cfg.tapKick = 1; cfg.doubleTapKick = 0; cfg.doubleTapMs = 250; g_tapPending = 0;
    {
        int r;
        r = PadTapStep(1, 0, 0, 0);    Check("tap: nothing yet", (u32)r, (u32)-1);
        r = PadTapStep(0, 0, 0, 100);  Check("tap: still waiting at 100 ms", (u32)r, (u32)-1);
        r = PadTapStep(0, 0, 0, 251);  Check("tap: front kick after window", (u32)r, KICK_FRONT);
        r = PadTapStep(0, 0, 0, 400);  Check("tap: fires only once", (u32)r, (u32)-1);
        r = PadTapStep(1, 0, 0, 1000); r = PadTapStep(1, 0, 0, 1200);
        Check("double tap: roundhouse at once", (u32)r, KICK_ROUNDHOUSE);
        r = PadTapStep(0, 0, 0, 1500); Check("double tap: no extra single kick", (u32)r, (u32)-1);
        r = PadTapStep(1, 1, 0, 2000); r = PadTapStep(0, 1, 0, 2300);
        Check("tap while aim held: nothing", (u32)r, (u32)-1);
        r = PadTapStep(1, 0, 0, 3000); r = PadTapStep(0, 0, 1, 3100); r = PadTapStep(0, 0, 0, 3400);
        Check("tap then kick/pause: dropped", (u32)r, (u32)-1);
        r = PadTapStep(1, 0, 0, 4000); r = PadTapStep(0, 1, 0, 4300);
        Check("tap then aim before window ends: dropped", (u32)r, (u32)-1);
        r = PadTapStep(1, 0, 0, 5000); int a = PadTapStep(0, 0, 0, 5260); int b = PadTapStep(1, 0, 0, 5300); int c2 = PadTapStep(0, 0, 0, 5560);
        Check("two slow taps: front, then...", (u32)a, KICK_FRONT);
        Check("  ...second tap starts a new wait", (u32)b, (u32)-1);
        Check("  ...and gives a second front kick", (u32)c2, KICK_FRONT);
        cfg.doubleTapMs = 0;
        r = PadTapStep(1, 0, 0, 6000); Check("DoubleTapWindowMs=0: instant tap kick", (u32)r, KICK_FRONT);
    }

    Out(g_fail ? "RESULT: FAILED\r\n" : "RESULT: ALL CHECKS PASSED\r\n");
    ExitProcess(g_fail ? 1 : 0);
}
