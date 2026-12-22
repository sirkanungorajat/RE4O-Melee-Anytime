/*
 * RE4MeleeAnytime - vanilla melee on demand for Resident Evil 4 UHD (Steam 1.1.0):
 * Leon, Ada, HUNK, Krauser and Wesker (Ashley has no melee).
 *
 * How it works (see README.md, "How it works", for the full write-up):
 *
 *   When the game offers a "Kick" prompt and you press the action button, the
 *   enemy's prompt handler calls the game's own "start player action" function
 *   (PlSetEvtFunc) with Leon's kick routine. That routine plays Leon's kick
 *   motion and, at the motion's hit frame, calls the game's area-damage
 *   function twice (two spheres in front of Leon, weapon type 0x14 = kick,
 *   up to 10 targets each). That area damage is what hurts and knocks down
 *   every enemy in reach; the "prompt" enemy is not special-cased there.
 *
 *   This mod presses that same button for you: on a hotkey it calls the same
 *   PlSetEvtFunc with the same kick routine and the same arguments the game's
 *   own handlers use, so animation, timing, hit spheres, damage, knock-down,
 *   sound, invincibility timer and the return to idle are all the game's own
 *   code. The only thing it supplies is the "target" the routine faces during
 *   wind-up: a private dummy placed straight ahead of Leon, so he kicks where
 *   he is facing instead of snapping toward an enemy.
 *
 *   Other characters: the game's two kick-prompt handlers choose the routine by
 *   player type (Krauser and Wesker have their own; HUNK's neck snap is left out
 *   because it needs a real enemy). This mod makes the same choice.
 *   Per-frame work happens in a wrapper around each player class's move (one
 *   vtable slot per class, found through the game's own RTTI). No game code bytes are patched unless
 *   RangeMultiplier != 1.0 (then two float operands inside the kick routine are
 *   redirected to a variable owned by this DLL).
 *
 * Built freestanding (no CRT). See BUILD.md.
 */
#include "../common/mini_win.h"

#define MOD_NAME    "RE4MeleeAnytime"
#define MOD_VERSION "1.2.1"

/* user32 / kernel32 bits not in mini_win.h */
typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_end(ap) __builtin_va_end(ap)
__declspec(dllimport) int WINAPI wvsprintfA(char*, const char*, va_list);

/* ------------------------------------------------------------------------ */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------ */

static int  str_len(const char* s) { int n = 0; while (s[n]) n++; return n; }
static int  wstr_len(const wchar* s) { int n = 0; while (s[n]) n++; return n; }
static void wstr_cpy(wchar* d, const wchar* s) { while ((*d++ = *s++)) {} }
static void wstr_cat(wchar* d, const wchar* s) { d += wstr_len(d); wstr_cpy(d, s); }

static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

static int str_ieq(const char* a, const char* b)
{
    while (*a && *b) { if (up(*a) != up(*b)) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}

static float f_abs(float x) { return x < 0 ? -x : x; }

static float f_sin(float x) { float r; __asm__ volatile("fsin" : "=t"(r) : "0"(x)); return r; }
static float f_cos(float x) { float r; __asm__ volatile("fcos" : "=t"(r) : "0"(x)); return r; }

/* formats a float with 3 decimals into buf (no CRT printf for floats) */
static char* fmt_f(char* buf, float v)
{
    char* p = buf;
    if (v < 0) { *p++ = '-'; v = -v; }
    u32 ip = (u32)v;
    u32 fp = (u32)((v - (float)ip) * 1000.0f + 0.5f);
    if (fp >= 1000) { ip++; fp -= 1000; }
    wsprintfA(p, "%u.%03u", ip, fp);
    return buf;
}

/* ------------------------------------------------------------------------ */
/* Logging                                                                   */
/* ------------------------------------------------------------------------ */

static HANDLE g_log = INVALID_HANDLE_VALUE;
static int    g_logEnabled = 1;
static int    g_verbose = 0;

static void Log(const char* fmt, ...)
{
    if (!g_logEnabled || g_log == INVALID_HANDLE_VALUE) return;
    char line[600];
    SYSTEMTIME st; GetLocalTime(&st);
    int n = wsprintfA(line, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt);
    n += wvsprintfA(line + n, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(line) - 3) n = sizeof(line) - 3;
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    DWORD w; WriteFile(g_log, line, (DWORD)n, &w, NULL);
    FlushFileBuffers(g_log);
}
#define VLog(...) do { if (g_verbose) Log(__VA_ARGS__); } while (0)

/* ------------------------------------------------------------------------ */
/* Configuration                                                             */
/* ------------------------------------------------------------------------ */

#define MAX_COMBO 4
typedef struct { int n; int vk[MAX_COMBO]; } KeyCombo;
typedef struct { int valid; u16 buttons; int lt, rt; } PadCombo;

static struct {
    int      enabled;
    KeyCombo roundKey, frontKey;
    PadCombo roundPad, frontPad;
    PadCombo tapPad;          /* one button: tap = tapKick, double tap = doubleTapKick */
    PadCombo padBlock;        /* any of these held = ignore controller kicks (aim buttons) */
    int      tapKick, doubleTapKick;
    int      doubleTapMs;
    int      bufferMs;        /* how long a press that came a moment too early is kept and retried */
    int      allowDuringPrompts;
    int      roundhouseFallback;
    int      allChars;
    int      requireStagger, requireNearby;
    float    damageMul, rangeMul, animMul;
    int      invincible;
    float    nearbyDistance;
} cfg;

static wchar g_dir[520];     /* folder of this DLL, with trailing backslash */
static wchar g_iniPath[600];

static void IniRaw(const wchar* key, const wchar* def, char* out, int outLen)
{
    wchar w[128];
    GetPrivateProfileStringW(L"MeleeAnytime", key, def, w, 128, g_iniPath);
    int i = 0, o = 0;
    for (; w[i] && o < outLen - 1; i++) {
        if (w[i] == ';' || w[i] == '#') break;           /* inline comment */
        if (w[i] == ' ' || w[i] == '\t') continue;      /* strip blanks */
        out[o++] = (w[i] < 128) ? (char)w[i] : '?';
    }
    out[o] = 0;
}

static int IniInt(const wchar* key, int def)
{
    char b[64]; IniRaw(key, L"", b, sizeof(b));
    if (!b[0]) return def;
    int neg = 0, i = 0, v = 0;
    if (b[0] == '-') { neg = 1; i = 1; }
    if (str_ieq(b, "true") || str_ieq(b, "on") || str_ieq(b, "yes")) return 1;
    if (str_ieq(b, "false") || str_ieq(b, "off") || str_ieq(b, "no")) return 0;
    for (; b[i] >= '0' && b[i] <= '9'; i++) v = v * 10 + (b[i] - '0');
    return neg ? -v : v;
}

static float IniFloat(const wchar* key, float def, float lo, float hi)
{
    char b[64]; IniRaw(key, L"", b, sizeof(b));
    if (!b[0]) return def;
    int i = 0, neg = 0, any = 0;
    float v = 0, scale = 1;
    if (b[0] == '-') { neg = 1; i++; }
    for (; b[i] >= '0' && b[i] <= '9'; i++) { v = v * 10 + (b[i] - '0'); any = 1; }
    if (b[i] == '.') { i++; for (; b[i] >= '0' && b[i] <= '9'; i++) { scale *= 0.1f; v += (b[i] - '0') * scale; any = 1; } }
    if (!any) return def;
    if (neg) v = -v;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}

typedef struct { const char* name; int vk; } NamedKey;
static const NamedKey kKeys[] = {
    {"SPACE",0x20},{"TAB",0x09},{"ENTER",0x0D},{"RETURN",0x0D},{"BACKSPACE",0x08},
    {"SHIFT",0x10},{"LSHIFT",0xA0},{"RSHIFT",0xA1},{"CTRL",0x11},{"LCTRL",0xA2},{"RCTRL",0xA3},
    {"ALT",0x12},{"LALT",0xA4},{"RALT",0xA5},{"CAPSLOCK",0x14},
    {"MOUSE3",0x04},{"MBUTTON",0x04},{"MOUSE4",0x05},{"XBUTTON1",0x05},{"MOUSE5",0x06},{"XBUTTON2",0x06},
    {"INSERT",0x2D},{"DELETE",0x2E},{"HOME",0x24},{"END",0x23},{"PAGEUP",0x21},{"PAGEDOWN",0x22},
    {"UP",0x26},{"DOWN",0x28},{"LEFT",0x25},{"RIGHT",0x27},
    {"GRAVE",0xC0},{"TILDE",0xC0},{"MINUS",0xBD},{"EQUALS",0xBB},{"LBRACKET",0xDB},{"RBRACKET",0xDD},
    {"SEMICOLON",0xBA},{"APOSTROPHE",0xDE},{"COMMA",0xBC},{"PERIOD",0xBE},{"SLASH",0xBF},{"BACKSLASH",0xDC},
};

static int ParseOneKey(const char* t)
{
    int n = str_len(t);
    if (n == 1) {
        char c = up(t[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    if ((up(t[0]) == 'F') && n >= 2 && n <= 3) {
        int v = 0; for (int i = 1; i < n; i++) { if (t[i] < '0' || t[i] > '9') { v = -1; break; } v = v * 10 + (t[i] - '0'); }
        if (v >= 1 && v <= 24) return 0x70 + v - 1;
    }
    if (n == 7 && up(t[0]) == 'N' && up(t[1]) == 'U' && up(t[2]) == 'M' && up(t[3]) == 'P' && up(t[4]) == 'A' && up(t[5]) == 'D' && t[6] >= '0' && t[6] <= '9')
        return 0x60 + (t[6] - '0');
    for (u32 i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++)
        if (str_ieq(t, kKeys[i].name)) return kKeys[i].vk;
    if ((t[0] == '0') && (t[1] == 'x' || t[1] == 'X')) {      /* raw virtual-key code, e.g. 0x47 */
        int v = 0; for (int i = 2; t[i]; i++) {
            char c = up(t[i]); int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
            if (d < 0) return 0; v = v * 16 + d; }
        if (v > 0 && v < 256) return v;
    }
    return 0;
}

static void ParseKeyCombo(const wchar* key, const wchar* def, KeyCombo* out)
{
    char b[96]; IniRaw(key, def, b, sizeof(b));
    out->n = 0;
    if (!b[0] || str_ieq(b, "NONE") || str_ieq(b, "0")) return;
    char tok[32]; int t = 0;
    for (int i = 0;; i++) {
        char c = b[i];
        if (c == '+' || c == 0) {
            tok[t] = 0;
            int vk = ParseOneKey(tok);
            if (!vk) { Log("Config: unknown key name '%s' in %ls - this binding is disabled.", tok, key); out->n = 0; return; }
            if (out->n < MAX_COMBO) out->vk[out->n++] = vk;
            t = 0;
            if (!c) break;
        } else if (t < 31) tok[t++] = c;
    }
}

/* XInput button bits */
static const NamedKey kPad[] = {
    {"DPADUP",0x0001},{"DPADDOWN",0x0002},{"DPADLEFT",0x0004},{"DPADRIGHT",0x0008},
    {"START",0x0010},{"BACK",0x0020},{"SELECT",0x0020},{"L3",0x0040},{"LS",0x0040},{"R3",0x0080},{"RS",0x0080},
    {"LB",0x0100},{"L1",0x0100},{"RB",0x0200},{"R1",0x0200},
    {"A",0x1000},{"B",0x2000},{"X",0x4000},{"Y",0x8000},
};

static void ParsePadCombo(const wchar* key, const wchar* def, PadCombo* out)
{
    char b[96]; IniRaw(key, def, b, sizeof(b));
    out->valid = 0; out->buttons = 0; out->lt = out->rt = 0;
    if (!b[0] || str_ieq(b, "NONE") || str_ieq(b, "0")) return;
    char tok[32]; int t = 0;
    for (int i = 0;; i++) {
        char c = b[i];
        if (c == '+' || c == 0) {
            tok[t] = 0;
            int found = 0;
            if (str_ieq(tok, "LT") || str_ieq(tok, "L2")) { out->lt = 1; found = 1; }
            else if (str_ieq(tok, "RT") || str_ieq(tok, "R2")) { out->rt = 1; found = 1; }
            else for (u32 k = 0; k < sizeof(kPad) / sizeof(kPad[0]); k++)
                if (str_ieq(tok, kPad[k].name)) { out->buttons |= (u16)kPad[k].vk; found = 1; break; }
            if (!found) { Log("Config: unknown controller button '%s' in %ls - this binding is disabled.", tok, key); out->valid = 0; return; }
            t = 0;
            if (!c) break;
        } else if (t < 31) tok[t++] = c;
    }
    out->valid = (out->buttons || out->lt || out->rt);
}

static void LoadConfig(void)
{
    cfg.enabled        = IniInt(L"Enabled", 1);
    ParseKeyCombo(L"RoundhouseKickKey", L"G", &cfg.roundKey);
    ParseKeyCombo(L"FrontKickKey", L"H", &cfg.frontKey);
    ParsePadCombo(L"RoundhouseKickButton", L"None", &cfg.roundPad);
    ParsePadCombo(L"FrontKickButton", L"None", &cfg.frontPad);
    ParsePadCombo(L"KickButton", L"X", &cfg.tapPad);
    ParsePadCombo(L"IgnoreKickButtonWhileHolding", L"LT+RT", &cfg.padBlock);
    {
        char b[32];
        IniRaw(L"TapKick", L"Front", b, sizeof(b));       cfg.tapKick = str_ieq(b, "Roundhouse") ? 0 : 1;
        IniRaw(L"DoubleTapKick", L"Roundhouse", b, sizeof(b)); cfg.doubleTapKick = str_ieq(b, "Front") ? 1 : 0;
    }
    cfg.doubleTapMs        = IniInt(L"DoubleTapWindowMs", 250);
    if (cfg.doubleTapMs < 0) cfg.doubleTapMs = 0;
    if (cfg.doubleTapMs > 600) cfg.doubleTapMs = 600;
    cfg.bufferMs           = IniInt(L"KickBufferMs", 300);
    if (cfg.bufferMs < 0) cfg.bufferMs = 0;
    if (cfg.bufferMs > 1000) cfg.bufferMs = 1000;
    cfg.allowDuringPrompts = IniInt(L"AllowDuringActionPrompts", 0);
    cfg.roundhouseFallback = IniInt(L"RoundhouseFallbackToFront", 1);
    cfg.allChars           = IniInt(L"AllCharacters", 1);
    cfg.requireStagger = IniInt(L"RequireEnemyStagger", 0);
    cfg.requireNearby  = IniInt(L"RequireNearbyEnemy", 0);
    cfg.damageMul      = IniFloat(L"DamageMultiplier", 1.0f, 0.0f, 10.0f);
    cfg.rangeMul       = IniFloat(L"RangeMultiplier", 1.0f, 0.25f, 3.0f);
    cfg.animMul        = IniFloat(L"AnimationSpeedMultiplier", 1.0f, 0.1f, 4.0f);
    cfg.invincible     = IniInt(L"InvincibilityDuringMelee", 1);
    cfg.nearbyDistance = IniFloat(L"NearbyEnemyDistance", 2500.0f, 500.0f, 20000.0f);
    g_logEnabled       = IniInt(L"EnableLog", 1);
    g_verbose          = IniInt(L"VerboseLog", 0);
}

/* ------------------------------------------------------------------------ */
/* Memory / PE helpers                                                       */
/* ------------------------------------------------------------------------ */

typedef struct { uptr start, end; } Range;
static uptr  g_base;
static Range g_text, g_rdata, g_data;

static int Readable(const void* p, u32 len)
{
    if (!p) return 0;
    uptr a = (uptr)p, e = a + len;
    while (a < e) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void*)a, &mbi, sizeof(mbi))) return 0;
        if (mbi.State != MEM_COMMIT) return 0;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
        if (!(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
        a = (uptr)mbi.BaseAddress + mbi.RegionSize;
    }
    return 1;
}

static u32 rd32(uptr a) { return *(volatile u32*)a; }

static int InRange(Range r, uptr a) { return a >= r.start && a < r.end; }

static int ParseSections(void)
{
    uptr b = g_base;
    if (*(u16*)b != 0x5A4D) return 0;
    uptr nt = b + rd32(b + 0x3C);
    if (rd32(nt) != 0x4550) return 0;
    u16 nsec = *(u16*)(nt + 6);
    u16 optsz = *(u16*)(nt + 20);
    uptr sh = nt + 24 + optsz;
    for (u16 i = 0; i < nsec; i++, sh += 40) {
        char name[9]; memcpy(name, (void*)sh, 8); name[8] = 0;
        uptr va = b + rd32(sh + 12), vs = rd32(sh + 8);
        if (str_ieq(name, ".text"))  { g_text.start = va;  g_text.end = va + vs; }
        if (str_ieq(name, ".rdata")) { g_rdata.start = va; g_rdata.end = va + vs; }
        if (str_ieq(name, ".data"))  { g_data.start = va;  g_data.end = va + vs; }
    }
    return g_text.start && g_rdata.start && g_data.start;
}

typedef struct { u8 b[96]; u8 m[96]; int n; } Pattern;

static int HexVal(char c)
{
    c = up(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void MakePattern(Pattern* p, const char* s)
{
    p->n = 0;
    while (*s && p->n < 96) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { p->b[p->n] = 0; p->m[p->n] = 0; p->n++; s++; if (*s == '?') s++; continue; }
        int hi = HexVal(s[0]), lo = HexVal(s[1]);
        if (hi < 0 || lo < 0) { s++; continue; }
        p->b[p->n] = (u8)(hi * 16 + lo); p->m[p->n] = 1; p->n++;
        s += 2;
    }
}

/* scans [start,end) for a pattern; returns match count, first match in *first */
static int Scan(uptr start, uptr end, const char* sig, uptr* first)
{
    Pattern p; MakePattern(&p, sig);
    int count = 0;
    *first = 0;
    if (end <= start || (uptr)p.n > end - start) return 0;
    const u8* d = (const u8*)start;
    uptr len = end - start - p.n;
    for (uptr i = 0; i <= len; i++) {
        if (d[i] != p.b[0] && p.m[0]) continue;
        int j = 1;
        for (; j < p.n; j++) if (p.m[j] && d[i + j] != p.b[j]) break;
        if (j == p.n) { if (!count) *first = start + i; count++; }
    }
    return count;
}

/* follows E9 rel32 jumps (thunks / other mods' detours are NOT followed past a non-thunk) */
static uptr FollowThunk(uptr a)
{
    for (int i = 0; i < 4 && InRange(g_text, a); i++) {
        if (*(u8*)a != 0xE9) break;
        a = a + 5 + rd32(a + 1);
    }
    return a;
}

/* finds the vtable of a class through the MSVC RTTI the game ships with */
static uptr FindVtableByRtti(const char* mangled)
{
    int n = str_len(mangled);
    uptr td = 0;
    for (uptr a = g_data.start; a + n + 1 < g_data.end; a++) {
        if (*(u8*)a == '.' && memcmp((void*)a, mangled, n + 1) == 0) { td = a - 8; break; }
    }
    if (!td) return 0;
    for (uptr a = g_rdata.start; a + 20 <= g_rdata.end; a += 4) {
        if (rd32(a + 12) != td) continue;
        if (rd32(a) != 0 || rd32(a + 4) != 0) continue;     /* signature 0, offset 0: primary vtable */
        uptr col = a;
        for (uptr v = g_rdata.start; v + 8 <= g_rdata.end; v += 4)
            if (rd32(v) == col) return v + 4;
    }
    return 0;
}

static int PatchU32(uptr addr, u32 value)
{
    DWORD old;
    if (!VirtualProtect((void*)addr, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *(volatile u32*)addr = value;
    DWORD tmp; VirtualProtect((void*)addr, 4, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, 4);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Game layout (RE4 UHD 1.1.0, names from re4_tweaks' SDK headers)            */
/* ------------------------------------------------------------------------ */

#define EXPECTED_TIMESTAMP 0x5A6192E5u

/* cUnit / cModel / cEm / cPlayer */
#define O_BEFLAG     0x004
#define O_POS        0x094
#define O_ANGY       0x0A4
#define O_RNO0       0x0FC
#define O_RNO1       0x0FD
#define O_RNO3       0x0FF
#define O_EMID       0x100
#define O_HP         0x324
#define O_DMGINFO    0x328
#define O_PFILE      0x380
#define O_PFILE2     0x384
#define O_CATCH      0x3C0

/* GLOBAL_WK */
#define G_RNO0       0x0020
#define G_STOP0      0x0170
#define G_STA0       0x501C
#define G_STA1       0x5020
#define G_STA2       0x5024
#define G_STA3       0x5028
#define G_PLTYPE     0x4FC8

#define WEP_KICK     0x14

/* Player states (cPlayer r_no_0 / r_no_1, from the game's routine tables) */
#define PL_R0_MOVE   0
#define PL_R0_ACTION 4      /* scripted action: kicks, suplex, ladders, doors, QTE ... */
#define PL_R1_MAX_FREE 4    /* 0 = stand, 1 = walk, 2 = walk back, 3 = run, 4 = turn on the spot.
                               v1.2.1: 4 was refused before, but the game's own prompt check (0x67D800) allows it. */

/* Status / stop flags that must all be clear before a kick may start */
/* v1.1.1: trimmed to what the game itself checks before it offers a melee prompt (cActionButton::move 0x58AB40
   tests only STA0 DIEDEMO and STOP0 0x100) plus the two movie flags. The v1.1.0 list also had CUTCHG, CINESCO,
   SUB_SCRN, SHOOTING, PL_ACTION, EVENT, BLACKOUT, SCOPE_CAMERA and RIDE_GONDOLA, and one of them is set during
   ordinary play, which blocked every hotkey kick in a real game. Leon's routine checks (r_no_0 == move,
   r_no_1 <= run) already keep kicks out of cutscenes, events and actions. */
#define STA0_BLOCK (0x10000000u /*MOVIE_ON*/ | 0x04000000u /*MOVIE2_ON*/ | 0x00100000u /*DIEDEMO*/)
/* Not blocked on purpose: SUBCHAR_CTRL (0x4) is set every frame while Ashley is with Leon (cPlLeon vtable
   slot 10), and TAKEAWAY (0x10000) while an enemy carries Ashley off; Leon can fight normally in both. */
#define STA1_BLOCK (0x10000000u /*SUSPEND*/ | 0x00800000u /*PL_SPEAR_SET*/ | 0x00400000u /*PL_SWIM*/ | 0x00200000u /*PL_BOAT*/ | \
                    0x00040000u /*PL_LADDER*/ | 0x00008000u /*PL_CATCHED*/ | 0x00002000u /*PL_CATCHHOLD*/ | \
                    0x00000002u /*ITEM_GET*/)
#define STA2_BLOCK (0x40000000u /*PL_EM_ACTION*/ | 0x00080000u /*EVENT_SYSTEM*/ | 0x00040000u /*INTO_SHOP*/ | 0x00008000u /*TITLE*/ | \
                    0x00000800u /*TERMINAL*/)
/* These are re-made by the game every player frame (cPlayer::move 0x764D20 clears them first) and PL_EM_ACTION is
   also set by the kick itself, so they pass by themselves: a press is kept and retried, not thrown away. */
#define STA1_MOMENTARY (STA1_BLOCK & ~(0x10000000u /*SUSPEND*/ | 0x00000002u /*ITEM_GET*/))
#define STA2_MOMENTARY 0x40000000u /*PL_EM_ACTION*/
#define STA3_BLOCK (0x00008000u /*DIV_EVENT_SET*/ | 0x00004000u /*DIV_EVENT_ING*/)
#define STOP_BLOCK (0x80000000u /*SPF_KEY*/ | 0x10000000u /*SPF_PL*/ | 0x02000000u /*SPF_CTRL*/ | 0x00000100u /*checked by cActionButton::move*/)

/* How long after a real event, movie or pause the DIV_EVENT flags are still believed (see BlockReason) */
#define DIV_EVENT_GRACE_MS 1000

typedef void (__cdecl    *PlSetEvtFunc_t)(void* target, void* routine);
typedef void (__thiscall *DmgInfoSet_t)(void* dmgInfo, int flag, int timer);
typedef void (__thiscall *Move_t)(void* self);

static struct {
    uptr  ppPlayer;          /* cPlayer** pPL */
    uptr  ppGlobal;          /* GLOBAL_WK** pG */
    uptr  ppAshley;          /* cPlayer** (Ashley), optional */
    uptr  evtRoutineVar;     /* routine pointer used while r_no_0 == 4 */
    PlSetEvtFunc_t plSetEvtFunc;
    uptr  kickRoutine;
    DmgInfoSet_t dmgInfoSet;
    u32   motionOfsA;        /* offset of the kick motion inside an em10 data file */
    u32   gMotionFieldB;     /* GLOBAL_WK field that holds the kick motion pack for variant B */
    u32   motionOfsB;
    uptr  radiusOp[2];       /* addresses of the two fld [imm32] operands in the kick routine */
    float vanillaRadius;
    uptr  dmgTables[16]; int nDmgTables;
    uptr  emMgr;             /* cManager<cEm>* */
    uptr  em10Vtbl;
    uptr  leonVtblSlot;
    /* other characters (v1.2.0). Player types (GLOBAL_WK +0x4FC8): 0 Leon, 1 Ashley, 2 Ada, 3 HUNK, 4 Krauser, 5 Wesker */
    uptr  krRoutine;         /* Krauser's melee routine: both of the game's kick prompts start it for Krauser */
    uptr  wkRoutine;         /* Wesker's melee routine: the game's first kick prompt starts it for Wesker */
    u32   krOfs[2];          /* motion offsets Krauser's routine reads from a Ganado data file */
    u32   wkOfs;             /* motion offset Wesker's routine reads from a Ganado data file */
    uptr  vtSlot[6];         /* move slot of each player class (index = player type), 0 = not hooked */
    uptr  actBtnActive;      /* cActionButton::m_active_flag: 1 while any action prompt (Kick, Suplex, Open ...) is shown */
} G;

static int   g_ready;
static float g_kickRadius;           /* only referenced by the kick routine when RangeMultiplier != 1 */
static int   g_radiusPatched;

/* the dummy "target" the kick routine faces; never exposed to any enemy list */
static __attribute__((aligned(16))) u8 g_fakeTarget[0x900];

/* ------------------------------------------------------------------------ */
/* Init: resolve everything by signature                                     */
/* ------------------------------------------------------------------------ */

#define RVA(a) ((u32)((a) - g_base))

static int Resolve(void)
{
    uptr hit; int c;

    /* 1. PlSetEvtFunc(target, routine) + pPL + routine variable */
    c = Scan(g_text.start, g_text.end, "56 8B 35 ? ? ? ? 8B CE E8 ? ? ? ? 8B 45 0C A3 ? ? ? ? A1 ? ? ? ? 33 C9 6A 0A 66 89 88 FD 00 00 00 88 88 FF 00 00 00", &hit);
    if (c != 1) { Log("FAIL: PlSetEvtFunc signature matched %d times (expected 1).", c); return 0; }
    G.plSetEvtFunc  = (PlSetEvtFunc_t)(hit - 3);
    G.ppPlayer      = rd32(hit + 3);
    G.evtRoutineVar = rd32(hit + 0x12);
    if (rd32(hit + 0x17) != G.ppPlayer || !InRange(g_data, G.ppPlayer) || !InRange(g_data, G.evtRoutineVar)) {
        Log("FAIL: PlSetEvtFunc operands look wrong."); return 0; }
    Log("PlSetEvtFunc   rva %08X  pPL rva %08X  action routine var rva %08X", RVA(hit - 3), RVA(G.ppPlayer), RVA(G.evtRoutineVar));

    /* 2. Leon's kick routine (the one the game's own Kick prompt starts) */
    c = Scan(g_text.start, g_text.end, "8B 50 50 8B 8A ? ? 00 00 03 CA 51 8D 96 D8 01 00 00", &hit);
    if (c != 1) { Log("FAIL: kick routine (motion B) signature matched %d times.", c); return 0; }
    uptr kick = hit - 0x7E;
    uptr tmp;
    if (Scan(kick + 0x14, kick + 0x14 + 0x1D, "8B 86 C0 03 00 00 8B 88 80 03 00 00 6A 1E 89 8E 80 03 00 00 8D 8E 28 03 00 00 6A 00 E8", &tmp) != 1) {
        Log("FAIL: kick routine prologue check failed."); return 0; }
    G.kickRoutine   = kick;
    G.gMotionFieldB = *(u8*)(hit + 2);
    G.motionOfsB    = rd32(hit + 5);
    uptr kickEnd = kick + 0x700;
    if (Scan(kick, kickEnd, "8B 86 80 03 00 00 8B 90 ? ? 00 00 03 D0 52 8D 86 D8 01 00 00", &hit) != 1) { Log("FAIL: kick motion A operand not found."); return 0; }
    G.motionOfsA = rd32(hit + 8);
    if (Scan(kick, kickEnd, "A1 ? ? ? ? 81 88 24 50 00 00 00 00 00 40", &hit) < 1) { Log("FAIL: pG not found in kick routine."); return 0; }
    G.ppGlobal = rd32(hit + 1);
    if (Scan(kick, kickEnd, "6A 0F 6A 00 8D 8E 28 03 00 00 E8", &hit) < 1) { Log("FAIL: cDmgInfo::set call not found."); return 0; }
    G.dmgInfoSet = (DmgInfoSet_t)(hit + 15 + rd32(hit + 11));
    if (!InRange(g_text, (uptr)G.dmgInfoSet)) { Log("FAIL: cDmgInfo::set target out of range."); return 0; }
    Log("Kick routine   rva %08X  pG rva %08X  motionA +%X  motionB G+%X/+%X  DmgInfoSet rva %08X",
        RVA(kick), RVA(G.ppGlobal), G.motionOfsA, G.gMotionFieldB, G.motionOfsB, RVA((uptr)G.dmgInfoSet));

    /* 3. two hit-sphere radius operands inside the kick routine (used only if RangeMultiplier != 1) */
    {
        uptr a = kick; int n = 0;
        while (n < 2 && Scan(a, kickEnd, "D9 05 ? ? ? ? 83 C4 0C 6A 0A 51 D9 1C 24 8D 4D F0 6A 14 51 E8", &hit) >= 1) {
            G.radiusOp[n++] = hit + 2; a = hit + 1;
        }
        if (n == 2 && rd32(G.radiusOp[0]) == rd32(G.radiusOp[1]) && Readable((void*)rd32(G.radiusOp[0]), 4)) {
            G.vanillaRadius = *(float*)rd32(G.radiusOp[0]);
            char fb[32]; Log("Kick hit radius %s (two spheres, max 10 targets each, weapon type 0x14)", fmt_f(fb, G.vanillaRadius));
        } else { G.radiusOp[0] = G.radiusOp[1] = 0; Log("WARN: kick radius operands not found; RangeMultiplier unavailable."); }
    }

    /* 4. per-enemy-class damage tables (kick entry = index 0x14), used only if DamageMultiplier != 1 */
    if (Scan(g_text.start, g_text.end, "83 FE 31 72 05 BE 02 00 00 00 8B 45 08 0F B6 80 00 01 00 00", &hit) == 1) {
        uptr a = hit, e = hit + 0xA0;
        G.nDmgTables = 0;
        while (a < e && G.nDmgTables < 16) {
            uptr m;
            if (Scan(a, e, "8B 04 B5", &m) < 1) break;
            uptr t = rd32(m + 3);
            if (InRange(g_data, t)) {
                int dup = 0; for (int i = 0; i < G.nDmgTables; i++) if (G.dmgTables[i] == t) dup = 1;
                if (!dup) G.dmgTables[G.nDmgTables++] = t;
            }
            a = m + 1;
        }
        Log("Damage tables: %d (default kick damage %u)", G.nDmgTables, G.nDmgTables ? rd32(G.dmgTables[G.nDmgTables - 1] + WEP_KICK * 4) : 0);
    } else Log("WARN: damage table function not found; DamageMultiplier unavailable.");

    /* 5. optional: Ashley pointer (vanilla also refreshes her invincibility timer on a kick) */
    if (Scan(g_text.start, g_text.end, "A1 ? ? ? ? 85 C0 74 1E 80 B8 2C 03 00 00 00 8D 88 28 03 00 00 75 0F", &hit) >= 1 && InRange(g_data, rd32(hit + 1)))
        G.ppAshley = rd32(hit + 1);

    /* 6. enemy manager + em10 (Ganado) class, for motion A and the optional nearby/stagger checks */
    if (Scan(g_text.start, g_text.end, "8B 0C 85 ? ? ? ? 56 FF D1 B3 FF 83 C4 04 38 9E FC 00 00 00 75 ? 56 B9", &hit) == 1 && InRange(g_data, rd32(hit + 0x19)))
        G.emMgr = rd32(hit + 0x19);
    G.em10Vtbl = FindVtableByRtti(".?AVcEm10@@");

    /* 6b. cActionButton "prompt is shown" flag (same pattern RE4 Tweaks uses), cross-checked against
           cActionButton::move, which clears it (+0x42 = 0) and sets it when a prompt is displayed */
    if (Scan(g_text.start, g_text.end, "80 3D ? ? ? ? 01 75 ? 6A 01 E8 ? ? ? ? 83 C4 04 EB", &hit) == 1 && InRange(g_data, rd32(hit + 2)) &&
        Scan(g_text.start, g_text.end, "C6 47 42 00 A1 ? ? ? ? F7 80 70 01 00 00 00 01 00 00", &tmp) == 1)
        G.actBtnActive = rd32(hit + 2);
    if (G.actBtnActive) Log("Action prompt flag rva %08X (hotkey kicks wait while a Kick/Suplex/other prompt is shown)", RVA(G.actBtnActive));
    else Log("WARN: action prompt flag not found; hotkey kicks cannot step aside for on-screen prompts.");
    Log("EmMgr rva %08X  cEm10 vtable rva %08X  Ashley ptr rva %08X", G.emMgr ? RVA(G.emMgr) : 0, G.em10Vtbl ? RVA(G.em10Vtbl) : 0, G.ppAshley ? RVA(G.ppAshley) : 0);

    /* 7. sanity: the routine variable must be slot 4 of cPlayer's r_no_0 table */
    if (Scan(g_text.start, g_text.end, "83 A0 20 50 00 00 FB A1 ? ? ? ? 83 EC 14 53 56 8B F1 B9 FF FF 7F FF", &hit) != 1) {
        Log("FAIL: cPlayer::move signature not found."); return 0; }
    uptr plMove = hit - 8;
    if (Scan(plMove, plMove + 0x400, "0F B6 86 FC 00 00 00 8B 0C 85", &hit) != 1 || rd32(hit + 10) + 4 * PL_R0_ACTION != G.evtRoutineVar) {
        Log("FAIL: player routine table cross-check failed."); return 0; }

    /* 8. cPlLeon vtable, slot 4 = move (must lead to cPlayer::move) */
    uptr vt = FindVtableByRtti(".?AVcPlLeon@@");
    if (!vt) { Log("FAIL: cPlLeon vtable not found via RTTI."); return 0; }
    uptr slot = vt + 4 * 4;
    uptr cur = rd32(slot);
    uptr t1 = FollowThunk(cur);
    if (FollowThunk(t1) != plMove && t1 != plMove) {
        /* cPlLeon::move is "jmp cPlayer::move" in 1.1.0; another mod may have redirected the slot already */
        Log("NOTE: cPlLeon::move slot (%08X) does not lead straight to cPlayer::move; chaining to it anyway.", cur);
    }
    G.leonVtblSlot = slot;
    G.vtSlot[0] = slot;
    Log("cPlLeon vtable rva %08X, move slot -> %08X", RVA(vt), cur);

    /* 9. other characters. Optional: if anything here fails, those characters are simply left alone. */
    /* 9a. the game's first kick-prompt handler picks the routine by player type:
           HUNK -> his own neck-snap (not usable without a real enemy), Krauser -> krRoutine, Wesker -> wkRoutine,
           everyone else -> the shared kick routine. */
    if (Scan(g_text.start, g_text.end, "0F B6 80 C8 4F 00 00 83 E8 03 74 ? 48 74 ? 48 74 ? 8B 4D 08 68 ? ? ? ? 51 E8 ? ? ? ? 83 C4 08 EB ? 8B 55 08 68 ? ? ? ? 52 E8 ? ? ? ? 83 C4 08 EB ? 8B 45 08 68", &hit) == 1
        && rd32(hit + 0x16) == G.kickRoutine) {
        uptr wk = rd32(hit + 0x29), kr = rd32(hit + 0x3C);
        const char* pro = "8B 86 C0 03 00 00 8B 88 80 03 00 00 6A 1E 89 8E 80 03 00 00 8D 8E 28 03 00 00 6A 00 E8";
        uptr m;
        /* second handler: Krauser -> same krRoutine (cross-check) */
        int krOk = InRange(g_text, kr) && Scan(kr, kr + 0x40, pro, &m) == 1 &&
                   Scan(g_text.start, g_text.end, "80 B8 C8 4F 00 00 04 75 10 8B 4D 08 68 ? ? ? ? 51 E8", &m) == 1 && rd32(m + 13) == kr &&
                   Scan(kr, kr + 0x80, "8B 86 80 03 00 00 D9 EE 8B 90 ? ? 00 00 6A 00 51 8B 88 ? ? 00 00", &m) == 1;
        if (krOk) { G.krRoutine = kr; G.krOfs[0] = rd32(m + 19); G.krOfs[1] = rd32(m + 10); }
        int wkOk = InRange(g_text, wk) && Scan(wk, wk + 0x40, pro, &m) == 1 &&
                   Scan(wk, wk + 0x80, "D9 EE 8B 86 80 03 00 00 8B 90 ? ? 00 00 6A 00", &m) == 1;
        if (wkOk) { G.wkRoutine = wk; G.wkOfs = rd32(m + 10); }
        Log("Krauser melee rva %08X (+%X/+%X)  Wesker melee rva %08X (+%X)", G.krRoutine ? RVA(G.krRoutine) : 0, G.krOfs[0], G.krOfs[1],
            G.wkRoutine ? RVA(G.wkRoutine) : 0, G.wkOfs);
    } else Log("WARN: kick prompt handler not found; Krauser and Wesker get no hotkey melee.");

    /* 9b. move slot of every other playable class (all lead to the same cPlayer::move) */
    {
        static const struct { int type; const char* rtti; } cls[] = {
            { 2, ".?AVcPlAda@@" }, { 3, ".?AVcPlHunk@@" }, { 4, ".?AVcPlKlauser@@" }, { 5, ".?AVcPlWesker@@" } };
        for (int i = 0; i < 4; i++) {
            uptr v = FindVtableByRtti(cls[i].rtti);
            if (!v) { Log("WARN: %s vtable not found; that character is left alone.", cls[i].rtti); continue; }
            uptr s = v + 4 * 4, c2 = rd32(s), f = FollowThunk(c2);
            /* Krauser's class has its own move: "push esi; mov esi, ecx; call cPlayer::move; ..." (his arm timer) */
            if (FollowThunk(f) != plMove && f != plMove && *(u8*)(f + 3) == 0xE8 && rd32(f) == 0xE8F18B56u &&
                FollowThunk(FollowThunk(f + 8 + rd32(f + 4))) == plMove) f = plMove;
            if (FollowThunk(f) != plMove && f != plMove) { Log("WARN: %s move slot doesn't lead to cPlayer::move; that character is left alone.", cls[i].rtti); continue; }
            G.vtSlot[cls[i].type] = s;
        }
        Log("Move slots: Leon %08X  Ada %08X  HUNK %08X  Krauser %08X  Wesker %08X",
            G.vtSlot[0] ? RVA(G.vtSlot[0]) : 0, G.vtSlot[2] ? RVA(G.vtSlot[2]) : 0, G.vtSlot[3] ? RVA(G.vtSlot[3]) : 0,
            G.vtSlot[4] ? RVA(G.vtSlot[4]) : 0, G.vtSlot[5] ? RVA(G.vtSlot[5]) : 0);
    }
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Game state checks                                                         */
/* ------------------------------------------------------------------------ */

static u8*  Player(void) { return (u8*)rd32(G.ppPlayer); }
static u8*  Global(void) { return (u8*)rd32(G.ppGlobal); }

static u32 g_lastEventTick;     /* last time an event, movie, input stop or pause was seen */

static int EventRunning(const u8* g)
{
    return (*(const u32*)(g + G_STA0) & STA0_BLOCK) || (*(const u32*)(g + G_STA2) & STA2_BLOCK & ~STA2_MOMENTARY) ||
           (*(const u32*)(g + G_STOP0) & STOP_BLOCK);
}

/* Returns why a kick can't start now, or NULL. *wait = 1 when the reason normally passes by itself
   within moments (end of a turn, a reload, a hit reaction, the previous kick ...). */
static const char* BlockReason(u8* pl, u8* g, u32 now, int* wait)
{
    *wait = 0;
    if (!g || !pl) return "no player";
    if (g[G_RNO0] != 3) return "not in gameplay (loading / door / menu)";
    if (g[G_PLTYPE] == 1) return "Ashley has no melee moves in the game";
    if (g[G_PLTYPE] > 5) return "unknown character";
    if (!cfg.allChars && g[G_PLTYPE] != 0) return "not playing as Leon (AllCharacters = 0)";
    if (*(s16*)(pl + O_HP) <= 0) return "the player is dead";
    if (*(u32*)(g + G_STA0) & STA0_BLOCK) return "cutscene / event / sub-screen active";
    if (*(u32*)(g + G_STA1) & STA1_BLOCK & ~STA1_MOMENTARY) return "item pickup / game suspended";
    if (*(u32*)(g + G_STA2) & STA2_BLOCK & ~STA2_MOMENTARY) return "event system / shop / typewriter";
    /* DIV_EVENT marks a cutscene made of several parts. The game's own melee prompts don't look at it, so it
       only counts close to a real event (the short gap between two parts), never on its own. */
    if ((*(u32*)(g + G_STA3) & STA3_BLOCK) && now - g_lastEventTick < DIV_EVENT_GRACE_MS) return "event in progress";
    if (*(u32*)(g + G_STOP0) & STOP_BLOCK) return "player input is stopped by the game";
    *wait = 1;
    if (pl[O_RNO0] != PL_R0_MOVE) return "the player is busy (action, damage, ladder, QTE, death or a kick already playing)";
    if (pl[O_RNO1] > PL_R1_MAX_FREE) return "the player is not standing, walking, running or turning (aiming, reloading, quick turn ...)";
    if (*(u32*)(g + G_STA1) & STA1_MOMENTARY) return "ladder / swimming / boat / grabbed";
    if (*(u32*)(g + G_STA2) & STA2_MOMENTARY) return "a contextual action is playing";
    *wait = 0;
    return NULL;
}

static int PromptShown(void) { return G.actBtnActive && *(volatile u8*)G.actBtnActive; }

static int EmValid(u8* em) { return (*(u32*)(em + O_BEFLAG) & 0x601) != 0; }

static int IsEnemyId(int id)  /* same idea as re4_tweaks IsEnemy() */
{
    if (id == 0x2A || id == 0x3B || id == 0x3D || id == 0x4E) return 0;
    return id > 0x10 - 1 && id < 0x4F;
}

/* walks the game's enemy array. cb returns nonzero to stop. */
static u8* ForEachEm(int (*cb)(u8* em, void* ctx), void* ctx)
{
    if (!G.emMgr) return NULL;
    u8* arr = (u8*)rd32(G.emMgr + 4);
    u32 n = rd32(G.emMgr + 8), sz = rd32(G.emMgr + 0xC);
    if (!arr || n == 0 || n > 4096 || sz < 0x408 || sz > 0x10000) return NULL;
    if (!Readable(arr, n * sz)) return NULL;
    for (u32 i = 0; i < n; i++) {
        u8* em = arr + i * sz;
        if (!EmValid(em)) continue;
        if (cb(em, ctx)) return em;
    }
    return NULL;
}

typedef struct { const u32* ofs; int n; } EmMotionCtx;

/* a Ganado (em10) whose data file holds every motion the chosen routine will read */
static int CbEm10WithMotion(u8* em, void* vctx)
{
    const EmMotionCtx* c = (const EmMotionCtx*)vctx;
    if (!G.em10Vtbl || rd32((uptr)em) != G.em10Vtbl) return 0;
    u8* file = (u8*)rd32((uptr)em + O_PFILE);
    for (int i = 0; i < c->n; i++) {
        if (!Readable(file, c->ofs[i] + 4)) return 0;
        u32 ofs = rd32((uptr)file + c->ofs[i]);
        if (ofs == 0 || ofs > 0x4000000 || !Readable(file + ofs, 16)) return 0;
    }
    return 1;
}

typedef struct { u8* pl; float maxDist2; int needStagger; } NearCtx;
static int CbNearbyEnemy(u8* em, void* vctx)
{
    NearCtx* c = (NearCtx*)vctx;
    if (em == c->pl) return 0;
    if (!IsEnemyId(em[O_EMID])) return 0;
    if (*(s16*)(em + O_HP) <= 0) return 0;
    if (c->needStagger && em[O_RNO0] != 2 /* cEm::Routine0::Damage */) return 0;
    float dx = *(float*)(em + O_POS) - *(float*)(c->pl + O_POS);
    float dy = *(float*)(em + O_POS + 4) - *(float*)(c->pl + O_POS + 4);
    float dz = *(float*)(em + O_POS + 8) - *(float*)(c->pl + O_POS + 8);
    if (f_abs(dy) > 2000.0f) return 0;
    return (dx * dx + dz * dz) <= c->maxDist2;
}

/* ------------------------------------------------------------------------ */
/* Kick start / per-frame management                                         */
/* ------------------------------------------------------------------------ */

enum { KICK_ROUNDHOUSE = 0, KICK_FRONT = 1 };
static const char* KickName(int k) { return k == KICK_ROUNDHOUSE ? "roundhouse kick" : "front kick"; }
static const char* CharName(int t)
{
    static const char* n[6] = { "Leon", "Ashley", "Ada", "HUNK", "Krauser", "Wesker" };
    return (t >= 0 && t < 6) ? n[t] : "?";
}

static int  g_ourKick;
static uptr g_curRoutine;
static u32  g_savedCatch;
static u32  g_kickStartTick;
static u32  g_savedDamage[16];
static int  g_frameTweaks;

enum { KICK_REFUSED = 0, KICK_STARTED = 1, KICK_WAIT = 2 };

/* Refused presses are always logged (up to a limit), so a player's log shows why "nothing happened". */
#define MAX_REFUSAL_LINES 200
static int g_refusalLines;

static int RefusalLogOk(void)
{
    if (g_verbose) return 1;
    if (g_refusalLines > MAX_REFUSAL_LINES) return 0;
    if (g_refusalLines++ == MAX_REFUSAL_LINES) { Log("More refused presses are not logged (set VerboseLog = 1 to log all)."); return 0; }
    return 1;
}

static void LogRefused(int kind, const char* why, u8* pl)
{
    u8* g = Global();
    if (!RefusalLogOk()) return;
    if (!g || !pl) { Log("%s ignored: %s.", KickName(kind), why); return; }
    Log("%s ignored: %s. [rno %d/%d prompt %d flags STA0=%08X STA1=%08X STA2=%08X STA3=%08X STOP=%08X]", KickName(kind), why,
        pl[O_RNO0], pl[O_RNO1], PromptShown(), *(u32*)(g + G_STA0), *(u32*)(g + G_STA1), *(u32*)(g + G_STA2),
        *(u32*)(g + G_STA3), *(u32*)(g + G_STOP0));
}

#define WHY_PROMPT "an action prompt (contextual melee, door, item ...) is on screen (AllowDuringActionPrompts = 0)"

/* KICK_WAIT / KICK_REFUSED: *why is the reason, or NULL if it was already logged here */
static int TryStartKick(u8* pl, int kind, u32 now, const char** why)
{
    u8* g = Global();
    int wait;
    *why = BlockReason(pl, g, now, &wait);
    if (*why) return wait ? KICK_WAIT : KICK_REFUSED;
    if (!cfg.allowDuringPrompts && PromptShown()) {
        /* a Kick / Suplex / Knee / door ... prompt is on screen: leave it to the game's own action button */
        *why = WHY_PROMPT;
        return KICK_REFUSED;
    }

    if (cfg.requireNearby || cfg.requireStagger) {
        NearCtx c; c.pl = pl; c.needStagger = cfg.requireStagger;
        float d = cfg.nearbyDistance * cfg.rangeMul; c.maxDist2 = d * d;
        if (!G.emMgr) { *why = "enemy list unavailable, cannot honour RequireNearbyEnemy/RequireEnemyStagger"; return KICK_REFUSED; }
        if (!ForEachEm(CbNearbyEnemy, &c)) { *why = cfg.requireStagger ? "no staggered enemy within range" : "no living enemy within range"; return KICK_REFUSED; }
    }

    /* Routine and motion source, exactly as the game's two kick-prompt handlers pick them per character:
         first prompt  (KICK_ROUNDHOUSE): Leon/Ada -> shared routine, motion from a Ganado file
                                          Wesker   -> his own routine, motion from a Ganado file
                                          Krauser  -> his own routine, motion from a Ganado file
                                          HUNK     -> neck snap: needs a real enemy, so not offered here
         second prompt (KICK_FRONT):      Krauser  -> same as his first
                                          others   -> shared routine with r_no_3 = 1, motion from the player's own pack */
    int type = g[G_PLTYPE];
    uptr routine = G.kickRoutine;
    const u32* ofs = &G.motionOfsA; int nOfs = 1;
    if (type == 4) {
        if (!G.krRoutine) { Log("Krauser's melee is unavailable (not found in this game build)."); return 0; }
        routine = G.krRoutine; ofs = G.krOfs; nOfs = 2; kind = KICK_ROUNDHOUSE;
    } else if (type == 5 && kind == KICK_ROUNDHOUSE) {
        if (G.wkRoutine) { routine = G.wkRoutine; ofs = &G.wkOfs; }
        else { Log("Wesker's strike is unavailable (not found in this game build); doing the kick instead."); kind = KICK_FRONT; }
    } else if (type == 3 && kind == KICK_ROUNDHOUSE) {
        VLog("HUNK's second melee (neck snap) needs a real enemy; doing his kick instead.");
        kind = KICK_FRONT;
    }

    u8* motionFile = NULL;
    if (kind == KICK_ROUNDHOUSE) {
        EmMotionCtx mc; mc.ofs = ofs; mc.n = nOfs;
        u8* em = ForEachEm(CbEm10WithMotion, &mc);
        if (!em) {
            if (type == 4) { Log("Krauser's melee unavailable here: no Ganado data is loaded in this area (the game keeps that animation in the Ganado files)."); return 0; }
            if (!cfg.roundhouseFallback) { Log("Second melee unavailable here: no Ganado data is loaded in this area (the game keeps that animation in the Ganado files)."); return 0; }
            Log("Second melee unavailable here (no Ganado data loaded); doing the front kick instead.");
            kind = KICK_FRONT; routine = G.kickRoutine;
        } else motionFile = (u8*)rd32((uptr)em + O_PFILE);
    }
    if (kind == KICK_FRONT) {
        u8* pack = (u8*)rd32((uptr)g + G.gMotionFieldB);
        if (!Readable(pack, G.motionOfsB + 4) || rd32((uptr)pack + G.motionOfsB) == 0) { Log("Front kick unavailable: motion pack not loaded."); return 0; }
        motionFile = (u8*)rd32((uptr)pl + O_PFILE2);   /* unchanged value: routine copies it and restores it */
    }

    /* dummy target straight ahead of the player, so the routine's "turn toward target" is a no-op */
    float ang = *(float*)(pl + O_ANGY);
    memset(g_fakeTarget, 0, sizeof(g_fakeTarget));
    *(float*)(g_fakeTarget + O_POS + 0) = *(float*)(pl + O_POS + 0) + f_sin(ang) * 800.0f;
    *(float*)(g_fakeTarget + O_POS + 4) = *(float*)(pl + O_POS + 4);
    *(float*)(g_fakeTarget + O_POS + 8) = *(float*)(pl + O_POS + 8) + f_cos(ang) * 800.0f;
    *(float*)(g_fakeTarget + O_ANGY) = ang;
    *(u32*)(g_fakeTarget + O_PFILE)  = (u32)motionFile;
    *(u32*)(g_fakeTarget + O_PFILE2) = (u32)motionFile;

    g_savedCatch = rd32((uptr)pl + O_CATCH);

    /* === identical to the game's own Kick prompt handler === */
    G.plSetEvtFunc(g_fakeTarget, (void*)routine);
    pl[O_RNO3] = (kind == KICK_FRONT && routine == G.kickRoutine) ? 1 : 0;
    if (cfg.invincible) {
        G.dmgInfoSet(pl + O_DMGINFO, 0, 0x1E);
        u8* ash = G.ppAshley ? (u8*)rd32(G.ppAshley) : NULL;
        if (ash && Readable(ash, 0x340) && ash[O_DMGINFO + 4] == 0 && ash[O_DMGINFO + 5] == 0)
            G.dmgInfoSet(ash + O_DMGINFO, 0, 0x1E);
    }
    /* ======================================================== */

    g_ourKick = 1;
    g_curRoutine = routine;
    g_kickStartTick = GetTickCount();
    Log("%s: %s started.", CharName(type), routine == G.kickRoutine ? KickName(kind) : (type == 4 ? "melee" : "strike"));
    return 1;
}

static int OurKickRunning(u8* pl)
{
    return g_ourKick && pl[O_RNO0] == PL_R0_ACTION && rd32(G.evtRoutineVar) == g_curRoutine &&
           rd32((uptr)pl + O_CATCH) == (u32)g_fakeTarget;
}

static void FinishKickIfDone(u8* pl)
{
    if (!g_ourKick || OurKickRunning(pl)) return;
    g_ourKick = 0;
    if (rd32((uptr)pl + O_CATCH) == (u32)g_fakeTarget)
        *(u32*)(pl + O_CATCH) = g_savedCatch;
    VLog("kick finished after %u ms.", GetTickCount() - g_kickStartTick);
}

static void ApplyFrameTweaks(void)
{
    g_frameTweaks = 0;
    if (g_radiusPatched) g_kickRadius = G.vanillaRadius * cfg.rangeMul;
    if (cfg.damageMul != 1.0f) {
        for (int i = 0; i < G.nDmgTables; i++) {
            u32* e = (u32*)(G.dmgTables[i] + WEP_KICK * 4);
            g_savedDamage[i] = *e;
            float v = (float)*e * cfg.damageMul + 0.5f;
            u32 nv = (u32)v;
            if (cfg.damageMul > 0 && nv == 0 && *e) nv = 1;
            *e = nv;
        }
        g_frameTweaks = 1;
    }
}

static void RestoreFrameTweaks(void)
{
    if (g_radiusPatched) g_kickRadius = G.vanillaRadius;
    if (g_frameTweaks) {
        for (int i = 0; i < G.nDmgTables; i++) *(u32*)(G.dmgTables[i] + WEP_KICK * 4) = g_savedDamage[i];
        g_frameTweaks = 0;
    }
}

/* ------------------------------------------------------------------------ */
/* Input                                                                     */
/* ------------------------------------------------------------------------ */

typedef struct { u32 packet; u16 buttons; u8 lt, rt; s16 lx, ly, rx, ry; } XINPUT_STATE_;
typedef DWORD (WINAPI *XInputGetState_t)(DWORD, XINPUT_STATE_*);
static XInputGetState_t g_xinput;
static int  g_xinputTried;
static int  g_padIndex = -1;
static u32  g_padProbeTick;

/* *tapped = the key was pressed AND released since the last frame. The 0x8000 bit alone misses such a quick tap;
   Windows reports it in bit 0. Only for single keys, where it is unambiguous. */
static int ComboDown(const KeyCombo* k, int* tapped)
{
    *tapped = 0;
    if (!k->n) return 0;
    if (k->n == 1) {
        int st = GetAsyncKeyState(k->vk[0]);
        if (st & 0x8000) return 1;
        *tapped = st & 1;
        return 0;
    }
    for (int i = 0; i < k->n; i++) if (!(GetAsyncKeyState(k->vk[i]) & 0x8000)) return 0;
    return 1;
}

static int PadDown(const PadCombo* p, const XINPUT_STATE_* s)
{
    if (!p->valid || !s) return 0;
    if ((s->buttons & p->buttons) != p->buttons) return 0;
    if (p->lt && s->lt < 100) return 0;
    if (p->rt && s->rt < 100) return 0;
    return 1;
}

static const XINPUT_STATE_* PollPad(void)
{
    static XINPUT_STATE_ st;
    if (!cfg.roundPad.valid && !cfg.frontPad.valid && !cfg.tapPad.valid) return NULL;
    if (!g_xinputTried) {
        g_xinputTried = 1;
        /* system XInput 1.4 directly, so we never go through another mod's xinput proxy */
        HMODULE h = LoadLibraryExW(L"xinput1_4.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (h) g_xinput = (XInputGetState_t)GetProcAddress(h, "XInputGetState");
        Log(g_xinput ? "Controller support: XInput 1.4 ready." : "Controller support unavailable (xinput1_4.dll not found).");
    }
    if (!g_xinput) return NULL;
    u32 now = GetTickCount();
    if (g_padIndex < 0) {
        if (now - g_padProbeTick < 2000) return NULL;     /* probing empty slots is slow; do it rarely */
        g_padProbeTick = now;
        for (int i = 0; i < 4; i++) if (g_xinput(i, &st) == 0) { g_padIndex = i; break; }
        if (g_padIndex < 0) return NULL;
        Log("Controller found on XInput slot %d.", g_padIndex);
    }
    if (g_xinput(g_padIndex, &st) != 0) { g_padIndex = -1; g_padProbeTick = now; return NULL; }
    return &st;
}

static int GameHasFocus(void)
{
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w) return 0;
    GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

static int  g_prevRound = 1, g_prevFront = 1, g_prevTap = 1;   /* start "held" so nothing fires on the first frame */
static int  g_tapPending;
static u32  g_tapTick;

/* true if ANY of the listed buttons / triggers is held */
static int PadAnyDown(const PadCombo* p, const XINPUT_STATE_* s)
{
    if (!p->valid || !s) return 0;
    if (s->buttons & p->buttons) return 1;
    if (p->lt && s->lt >= 100) return 1;
    if (p->rt && s->rt >= 100) return 1;
    return 0;
}
static u32  g_lastFrameTick;
static int  g_firstFrameLogged;

/* Controller kick button, called once per Leon frame.
   Returns -1 (nothing), KICK_ROUNDHOUSE or KICK_FRONT.
   A tap fires TapKick once the double-tap window passes without a second press;
   a second press inside the window fires DoubleTapKick at once. */
static int PadTapStep(int tapEdge, int padBlocked, int busy, u32 now)
{
    int tapKind = cfg.tapKick ? KICK_FRONT : KICK_ROUNDHOUSE;
    int dblKind = cfg.doubleTapKick ? KICK_FRONT : KICK_ROUNDHOUSE;
    if (busy) g_tapPending = 0;                 /* never queue presses across a pause */
    if (tapEdge) {
        if (padBlocked) { VLog("kick button ignored: aim button held."); g_tapPending = 0; return -1; }
        if (busy)       { VLog("kick button ignored: the game was paused."); return -1; }
        if (cfg.doubleTapMs == 0) return tapKind;
        if (g_tapPending && now - g_tapTick <= (u32)cfg.doubleTapMs) { g_tapPending = 0; return dblKind; }
        g_tapPending = 1; g_tapTick = now;
        return -1;
    }
    if (g_tapPending && now - g_tapTick > (u32)cfg.doubleTapMs) {
        g_tapPending = 0;
        if (padBlocked) { VLog("kick button ignored: aim button held."); return -1; }
        return tapKind;
    }
    return -1;
}

/* One remembered kick request. If the player can't kick for a moment (still turning, reloading, finishing the
   last kick ...), it is retried every frame for KickBufferMs instead of being thrown away. */
static int g_reqKind = -1;
static u32 g_reqTick;

static void ServiceRequest(u8* pl, u32 now)
{
    const char* why = NULL;
    if (g_reqKind < 0) return;
    int kind = g_reqKind;
    int res = TryStartKick(pl, kind, now, &why);
    if (res == KICK_WAIT && now - g_reqTick < (u32)cfg.bufferMs) return;
    g_reqKind = -1;
    if (res == KICK_STARTED) { if (now != g_reqTick) VLog("(the press was kept for %u ms)", now - g_reqTick); }
    else if (why) LogRefused(kind, why, pl);
}

static void PreMove(u8* self)
{
    static int prevFocus;
    u8* pl = Player();
    if (self != pl) return;
    if (!g_firstFrameLogged) { g_firstFrameLogged = 1; Log("Player update hook is live (first gameplay frame seen)."); }

    FinishKickIfDone(pl);

    u32 now = GetTickCount();
    int focus = GameHasFocus();
    /* game was paused / in a menu / in the background: don't fire on stale key-downs */
    int resync = (now - g_lastFrameTick) > 300 || (focus && !prevFocus);
    g_lastFrameTick = now;
    prevFocus = focus;

    u8* g = Global();
    if (resync || (g && EventRunning(g))) g_lastEventTick = now;

    int round = 0, front = 0, tap = 0, padBlocked = 0, roundTap = 0, frontTap = 0;
    if (!focus) g_tapPending = 0;
    if (focus) {
        const XINPUT_STATE_* ps = PollPad();
        round = ComboDown(&cfg.roundKey, &roundTap) || PadDown(&cfg.roundPad, ps);
        front = ComboDown(&cfg.frontKey, &frontTap) || PadDown(&cfg.frontPad, ps);
        tap   = PadDown(&cfg.tapPad, ps);
        padBlocked = PadAnyDown(&cfg.padBlock, ps);
    }
    int roundEdge = (round || roundTap) && !g_prevRound && !resync;
    int frontEdge = (front || frontTap) && !g_prevFront && !resync;
    int tapEdge   = tap && !g_prevTap && !resync;
    g_prevRound = round; g_prevFront = front; g_prevTap = tap;

    /* KickButton is usually the game's own action button too. If a prompt is up at the moment of the press, the press
       belongs to the game; decide that now, because the prompt is gone by the time the double-tap window ends. */
    if (tapEdge && !cfg.allowDuringPrompts && PromptShown()) {
        LogRefused(cfg.tapKick ? KICK_FRONT : KICK_ROUNDHOUSE, WHY_PROMPT, pl);
        tapEdge = 0; g_tapPending = 0; g_reqKind = -1;
    }

    int padKick = PadTapStep(tapEdge, padBlocked, resync, now);

    if (!focus || resync) g_reqKind = -1;
    if (padKick >= 0)                { g_reqKind = padKick; g_reqTick = now; }
    else if (roundEdge || frontEdge) { g_reqKind = roundEdge ? KICK_ROUNDHOUSE : KICK_FRONT; g_reqTick = now; }
    ServiceRequest(pl, now);
}

static Move_t g_origMoveT[6];

static void HookBody(void* self, int type)
{
    static int seen[6];
    if (!seen[type]) { seen[type] = 1; Log("%s update called for the first time (object %08X, player %08X).", CharName(type), (u32)self, (u32)Player()); }
    int tweak = 0;
    if (g_ready && cfg.enabled) {
        PreMove((u8*)self);
        if ((u8*)self == Player() && OurKickRunning((u8*)self)) { ApplyFrameTweaks(); tweak = 1; }
    }
    g_origMoveT[type](self);
    if (tweak) RestoreFrameTweaks();
}

/* one wrapper per player class, so each chains to its own original slot value */
static void __fastcall Hook_Move0(void* self, void* edx) { (void)edx; HookBody(self, 0); }
static void __fastcall Hook_Move2(void* self, void* edx) { (void)edx; HookBody(self, 2); }
static void __fastcall Hook_Move3(void* self, void* edx) { (void)edx; HookBody(self, 3); }
static void __fastcall Hook_Move4(void* self, void* edx) { (void)edx; HookBody(self, 4); }
static void __fastcall Hook_Move5(void* self, void* edx) { (void)edx; HookBody(self, 5); }
/* ------------------------------------------------------------------------ */
/* Entry                                                                     */
/* ------------------------------------------------------------------------ */

static void OpenLog(void)
{
    if (!g_logEnabled) return;
    wchar p[600]; wstr_cpy(p, g_dir); wstr_cat(p, L"RE4MeleeAnytime.log");
    g_log = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void Init(HMODULE self)
{
    DWORD n = GetModuleFileNameW(self, g_dir, 512);
    while (n > 0 && g_dir[n - 1] != '\\' && g_dir[n - 1] != '/') n--;
    g_dir[n] = 0;
    wstr_cpy(g_iniPath, g_dir); wstr_cat(g_iniPath, L"RE4MeleeAnytime.ini");

    LoadConfig();
    OpenLog();
    LoadConfig();   /* again, now that the log is open, so config warnings are written */
    Log(MOD_NAME " " MOD_VERSION " - vanilla melee on demand (Leon, Ada, HUNK, Krauser, Wesker)");
    if (GetFileAttributesW(g_iniPath) == 0xFFFFFFFFu) Log("NOTE: RE4MeleeAnytime.ini not found next to the DLL; using defaults.");
    {
        char a[32], b[32], c[32];
        Log("Config: Enabled=%d Roundhouse keys=%d Front keys=%d pad(R=%d F=%d) RequireEnemyStagger=%d RequireNearbyEnemy=%d Invincibility=%d",
            cfg.enabled, cfg.roundKey.n, cfg.frontKey.n, cfg.roundPad.valid, cfg.frontPad.valid, cfg.requireStagger, cfg.requireNearby, cfg.invincible);
        Log("Config: KickButton=%d (tap=%s, double tap=%s, window %d ms) IgnoreKickButtonWhileHolding=%d AllowDuringActionPrompts=%d RoundhouseFallbackToFront=%d",
            cfg.tapPad.valid, cfg.tapKick ? "front" : "roundhouse", cfg.doubleTapKick ? "front" : "roundhouse", cfg.doubleTapMs, cfg.padBlock.valid, cfg.allowDuringPrompts, cfg.roundhouseFallback);
        Log("Config: KickBufferMs=%d VerboseLog=%d", cfg.bufferMs, g_verbose);
        Log("Config: DamageMultiplier=%s RangeMultiplier=%s AnimationSpeedMultiplier=%s", fmt_f(a, cfg.damageMul), fmt_f(b, cfg.rangeMul), fmt_f(c, cfg.animMul));
    }
    if (!cfg.enabled) { Log("Disabled in INI (Enabled = 0). Nothing was hooked."); return; }
    if (cfg.animMul != 1.0f)
        Log("NOTE: AnimationSpeedMultiplier is not applied. The kick's hit frame, invincibility and recovery are timed by the game separately from the animation, so changing the speed would desync them. Vanilla speed is used.");

    g_base = (uptr)GetModuleHandleW(NULL);
    {
        wchar exe[520]; DWORD k = GetModuleFileNameW(NULL, exe, 512);
        const wchar* name = exe; for (DWORD i = 0; i < k; i++) if (exe[i] == '\\' || exe[i] == '/') name = exe + i + 1;
        char nm[64]; int j = 0; for (; name[j] && j < 63; j++) nm[j] = (char)name[j]; nm[j] = 0;
        if (!str_ieq(nm, "bio4.exe")) { Log("Host process is '%s', not bio4.exe. Doing nothing.", nm); return; }
    }
    if (!ParseSections()) { Log("FAIL: could not read bio4.exe sections. Doing nothing."); return; }
    u32 ts = rd32(g_base + rd32(g_base + 0x3C) + 8);
    Log("bio4.exe at %08X, PE timestamp %08X (Steam 1.1.0 = %08X)", (u32)g_base, ts, EXPECTED_TIMESTAMP);
    if (ts != EXPECTED_TIMESTAMP) { Log("Unsupported game version. This mod targets RE4 UHD Steam 1.1.0 only. Doing nothing."); return; }

    if (!Resolve()) { Log("Signature check failed; the game was NOT modified. Melee Anytime is inactive."); return; }

    if (cfg.rangeMul != 1.0f && G.radiusOp[0]) {
        g_kickRadius = G.vanillaRadius;
        if (PatchU32(G.radiusOp[0], (u32)&g_kickRadius) && PatchU32(G.radiusOp[1], (u32)&g_kickRadius)) {
            g_radiusPatched = 1;
            Log("RangeMultiplier active (applies to hotkey kicks only).");
        } else Log("WARN: could not patch the kick radius operands; RangeMultiplier ignored.");
    }
    if (cfg.damageMul != 1.0f && !G.nDmgTables) Log("WARN: DamageMultiplier ignored (tables not found).");

    {
        static void* const hooks[6] = { (void*)&Hook_Move0, 0, (void*)&Hook_Move2, (void*)&Hook_Move3, (void*)&Hook_Move4, (void*)&Hook_Move5 };
        int n = 0;
        for (int i = 0; i < 6; i++) {
            if (!G.vtSlot[i] || !hooks[i]) continue;
            if (i != 0 && !cfg.allChars) continue;
            g_origMoveT[i] = (Move_t)rd32(G.vtSlot[i]);
            if (!PatchU32(G.vtSlot[i], (u32)hooks[i])) {
                if (i == 0) { Log("FAIL: could not write the cPlLeon vtable slot. Inactive."); return; }
                Log("WARN: could not hook %s.", CharName(i)); continue;
            }
            n++;
        }
        g_ready = 1;
        Log("Ready. Hooked %d character update slot(s)%s. Waiting for gameplay.", n, cfg.allChars ? "" : " (Leon only: AllCharacters = 0)");
    }
}

BOOL WINAPI DllMain(HMODULE h, DWORD reason, void* reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        Init(h);
    }
    return TRUE;
}
