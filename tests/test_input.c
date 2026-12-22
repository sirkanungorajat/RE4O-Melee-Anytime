/*
 * test_input.exe - offline check of the key / kick logic.
 *
 * Runs the mod's real PreMove() frame by frame against a simulated player, GLOBAL_WK, keyboard and clock.
 * No game needed. Usage: test_input.exe     (exit code 0 = all checks passed)
 */
#include "../src/common/mini_win.h"

static u32 t_now = 100000;
static int t_key[256];
static int t_focus = 1;
static DWORD WINAPI T_Tick(void) { return t_now; }
static short WINAPI T_Key(int vk) { int v = t_key[vk]; t_key[vk] &= ~1; return (short)v; }
static HWND  WINAPI T_Fg(void) { return t_focus ? (HWND)1 : NULL; }
static DWORD WINAPI T_Pid(HWND w, DWORD* pid) { (void)w; *pid = GetCurrentProcessId(); return 0; }
#define GetTickCount             T_Tick
#define GetAsyncKeyState         T_Key
#define GetForegroundWindow      T_Fg
#define GetWindowThreadProcessId T_Pid

#ifndef MOD_SOURCE
#define MOD_SOURCE "../src/mod/RE4MeleeAnytime.c"
#endif
#include MOD_SOURCE

__declspec(dllimport) void   WINAPI ExitProcess(u32);
__declspec(dllimport) HANDLE WINAPI GetStdHandle(DWORD);

static __attribute__((aligned(16))) u8 t_pl[0x900], t_g[0x9000], t_pack[0x100];
static u8* t_ppPl = t_pl; static u8* t_ppG = t_g;
static u32 t_routine; static u8 t_prompt; static int t_kicks, t_fail;
static XINPUT_STATE_ t_pad;

static void __cdecl T_SetEvt(void* target, void* routine)
{
    t_kicks++; t_routine = (u32)routine;
    t_pl[O_RNO0] = 4; t_pl[O_RNO1] = 0; *(u32*)(t_pl + O_CATCH) = (u32)target;
}
static void __thiscall T_Dmg(void* d, int f, int t) { (void)d; (void)f; (void)t; }
static DWORD WINAPI T_XInput(DWORD i, XINPUT_STATE_* s) { if (i) return 1; *s = t_pad; return 0; }

static void Frames(int n) { while (n--) { t_now += 16; PreMove(t_pl); } }
static void Tap(int vk) { t_key[vk] = 0x8001; Frames(4); t_key[vk] = 0; Frames(1); }
static void TapPad(void) { t_pad.buttons = 0x4000; Frames(4); t_pad.buttons = 0; Frames(1); }
static void Reset(void)
{
    memset(t_key, 0, sizeof(t_key)); memset(&t_pad, 0, sizeof(t_pad)); t_prompt = 0; t_focus = 1;
    t_pl[O_RNO0] = 0; t_pl[O_RNO1] = 0; *(u32*)(t_pl + O_CATCH) = 0;
    memset(t_g + G_STA0, 0, 16); *(u32*)(t_g + G_STOP0) = 0;
    Frames(100); t_kicks = 0;
}
static void Check(const char* what, int got, int want)
{
    char b[200]; DWORD w;
    wsprintfA(b, "%-66s kicks %d  expected %d  %s\r\n", what, got, want, got == want ? "OK" : "MISMATCH");
    WriteFile(GetStdHandle((DWORD)-11), b, str_len(b), &w, NULL);
    if (got != want) t_fail++;
}

void __cdecl mainCRTStartup(void)
{
    g_logEnabled = 0;
    LoadConfig();                          /* no INI: built-in defaults */
    cfg.enabled = 1;
    g_xinputTried = 1; g_xinput = T_XInput;
    G.ppPlayer = (uptr)&t_ppPl; G.ppGlobal = (uptr)&t_ppG; G.evtRoutineVar = (uptr)&t_routine;
    G.plSetEvtFunc = T_SetEvt; G.dmgInfoSet = T_Dmg; G.kickRoutine = 0x1234;
    G.gMotionFieldB = 0x50; G.motionOfsB = 0x94; G.actBtnActive = (uptr)&t_prompt;
    *(u32*)(t_g + 0x50) = (u32)t_pack; *(u32*)(t_pack + 0x94) = 1;
    t_g[G_RNO0] = 3; *(s16*)(t_pl + O_HP) = 1000;

    Reset(); Tap('H'); Frames(40);                                  Check("standing: key tap", t_kicks, 1);
    Reset(); TapPad(); Frames(40);                                  Check("standing: controller tap", t_kicks, 1);
    Reset(); t_pl[O_RNO1] = 4; Tap('H'); Frames(40);                Check("turning on the spot: key tap", t_kicks, 1);
    Reset(); t_pl[O_RNO1] = 5; Tap('H'); Frames(5); t_pl[O_RNO1] = 0; Frames(40);
                                                                    Check("press 0.15 s before a quick turn ends", t_kicks, 1);
    Reset(); t_pl[O_RNO1] = 5; Tap('H'); Frames(40); t_pl[O_RNO1] = 0; Frames(40);
                                                                    Check("press 0.7 s too early: dropped, no late kick", t_kicks, 0);
    Reset(); Tap('H'); *(u32*)(t_g + G_STA2) = 0x40000000; Tap('H'); Frames(3); t_pl[O_RNO0] = 0; *(u32*)(t_g + G_STA2) = 0; Frames(40);
                                                                    Check("press near the end of our own kick: second kick follows", t_kicks, 2);
    Reset(); *(u32*)(t_g + G_STA3) = 0xC000; Frames(100); Tap('H'); Frames(40);
                                                                    Check("multi-part cutscene flags left on, nothing running", t_kicks, 1);
    Reset(); *(u32*)(t_g + G_STA3) = 0xC000; *(u32*)(t_g + G_STA2) = 0x80000; Frames(60); Tap('H'); *(u32*)(t_g + G_STA2) = 0; Tap('H'); Frames(40);
                                                                    Check("during a multi-part cutscene and its gap", t_kicks, 0);
    Reset(); *(u32*)(t_g + G_STA2) = 0x80000; Tap('H'); *(u32*)(t_g + G_STA2) = 0; Frames(40);
                                                                    Check("press during a cutscene does not kick after it", t_kicks, 0);
    Reset(); t_prompt = 1; Tap('H'); Frames(40);                    Check("prompt on screen: left to the game", t_kicks, 0);
    Reset(); t_prompt = 1; TapPad(); t_prompt = 0; t_pl[O_RNO0] = 4; Frames(14); t_pl[O_RNO0] = 0; Frames(60);
                                                                    Check("controller press used by a prompt: no extra kick after", t_kicks, 0);
    Reset(); t_key['H'] = 1; Frames(40);                            Check("tap shorter than one frame", t_kicks, 1);
    Reset(); t_focus = 0; Frames(5); t_key['H'] = 1; Frames(5); t_focus = 1; Frames(40);
                                                                    Check("key typed in another window", t_kicks, 0);
    Reset(); t_now += 5000; t_key['H'] = 1; Frames(40);             Check("key typed while paused", t_kicks, 0);
    Reset(); t_key['H'] = 0x8001; Frames(200); t_pl[O_RNO0] = 0; Frames(60); t_key['H'] = 0; Frames(5);
                                                                    Check("holding the key: one kick", t_kicks, 1);
    cfg.allowDuringPrompts = 1;
    Reset(); t_prompt = 1; Tap('H'); Frames(40);                    Check("AllowDuringActionPrompts = 1 with a prompt", t_kicks, 1);
    ExitProcess(t_fail ? 1 : 0);
}
