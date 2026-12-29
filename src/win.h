/* finding the game, patching, log */
#define WINAPI __stdcall
#define IMPORT __declspec(dllimport)
typedef struct { void *BaseAddress, *AllocationBase; u32 AllocationProtect; u16 PartitionId; SIZE_T RegionSize; u32 State, Protect, Type; } MBI;
IMPORT SIZE_T WINAPI VirtualQuery(const void *, MBI *, SIZE_T);
IMPORT void *WINAPI VirtualAlloc(void *, SIZE_T, u32, u32);
IMPORT BOOL WINAPI VirtualProtect(void *, SIZE_T, u32, u32 *);
IMPORT BOOL WINAPI ReadProcessMemory(HANDLE, const void *, void *, SIZE_T, SIZE_T *);
IMPORT HANDLE WINAPI GetCurrentProcess(void);
IMPORT BOOL WINAPI FlushInstructionCache(HANDLE, const void *, SIZE_T);
IMPORT HANDLE WINAPI CreateThread(void *, SIZE_T, u32(WINAPI *)(void *), void *, u32, u32 *);
IMPORT void WINAPI Sleep(u32);
IMPORT u64 WINAPI GetTickCount64(void);
IMPORT u32 WINAPI GetModuleFileNameW(HANDLE, WCHAR *, u32);
IMPORT HANDLE WINAPI GetModuleHandleW(const WCHAR *);
IMPORT HANDLE WINAPI CreateFileW(const WCHAR *, u32, u32, void *, u32, u32, HANDLE);
IMPORT BOOL WINAPI WriteFile(HANDLE, const void *, u32, u32 *, void *);
IMPORT BOOL WINAPI CloseHandle(HANDLE);
IMPORT u32 WINAPI GetPrivateProfileIntW(const WCHAR *, const WCHAR *, int, const WCHAR *);
IMPORT BOOL WINAPI DisableThreadLibraryCalls(HANDLE);
int _fltused = 0;
void *memcpy(void *d, const void *s, SIZE_T n) { volatile u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, SIZE_T n) { volatile u8 *a = d; while (n--) *a++ = (u8)c; return d; }

#define GAME_STAMP 0x6AF783D4u
#define GAME_SIZE 0xB06D000u
static HANDLE g_self, g_logf = (HANDLE)-1;
static WCHAR g_ini[600], g_log[600];
static char lb[2048]; static u32 ln;
static void flush(void) { u32 w; if (ln && g_logf != (HANDLE)-1) WriteFile(g_logf, lb, ln, &w, 0); ln = 0; }
static void logs(const char *s) { while (*s) { if (ln == sizeof lb) flush(); lb[ln++] = *s; if (*s++ == '\n') flush(); } }
static void logx(u64 v) { char b[19], *p = b + 18; *p = 0; do { *--p = "0123456789ABCDEF"[v & 15]; v >>= 4; } while (v); *--p = 'x'; *--p = '0'; logs(p); }
static void logd(u64 v) { char b[21], *p = b + 20; *p = 0; do { *--p = (char)('0' + v % 10); v /= 10; } while (v); logs(p); }
static u64 t0;
static void stamp(u32 t) { u32 d = t - (u32)t0; logs("  t="); logd(d / 1000); logs("."); logd(d / 100 % 10); logs("s "); }
static int peek(u64 at, void *out, SIZE_T n) { SIZE_T got = 0; return ReadProcessMemory(GetCurrentProcess(), (const void *)at, out, n, &got) && got == n; }

/* Tequila native: the program that loads this mod is the game itself (a copy of the game's exe with two sections added at its end, so a
   larger SizeOfImage; nothing in it has moved). Elsewhere the game is an image that the program loads. */
static u64 own_game(void) {
    u64 b = (u64)GetModuleHandleW(0); u8 h[2]; u32 pe, id[2];
    if (b && peek(b, h, 2) && h[0] == 'M' && h[1] == 'Z' && peek(b + 0x3c, &pe, 4) && pe < 0x1000 &&
        peek(b + pe + 8, &id[0], 4) && peek(b + pe + 0x50, &id[1], 4) && id[0] == GAME_STAMP && id[1] >= GAME_SIZE && id[1] < GAME_SIZE + 0x1000000u) return b;
    return 0;
}
/* There this runs while the mod is being loaded, before the game's first instruction and before Tequila makes its own changes, so nobody else is
   writing to the code. What has to go on during play gets a thread of its own. */
static void run(u32(WINAPI *f)(void *), void *arg) { HANDLE t = CreateThread(0, 0, f, arg, 0, 0); if (t) CloseHandle(t); }

static u64 find_game(void) {
    u64 mine = own_game(); if (mine) return mine;
    u64 own = (u64)GetModuleHandleW(0), me = (u64)g_self, a = 0x10000; MBI m;
    while (a < 0x7FFFFFFF0000ull && VirtualQuery((void *)a, &m, sizeof m)) {
        u64 b = (u64)m.BaseAddress, sz = m.RegionSize ? m.RegionSize : 0x1000;
        if (m.State == 0x1000 && b == (u64)m.AllocationBase && b != own && b != me) {
            u8 h[2]; u32 pe, id[2];
            if (peek(b, h, 2) && h[0] == 'M' && h[1] == 'Z' && peek(b + 0x3c, &pe, 4) && pe < 0x1000 &&
                peek(b + pe + 8, &id[0], 4) && peek(b + pe + 0x50, &id[1], 4) && id[0] == GAME_STAMP && id[1] == GAME_SIZE) return b;
        }
        a = b + sz;
    }
    return 0;
}
static u8 *alloc_near(u64 base) {
    u64 above = (base + GAME_SIZE + 0xFFFF) & ~0xFFFFull, below = base & ~0xFFFFull;
    for (u64 i = 0; i < 0x4000; i++) {
        void *p = VirtualAlloc((void *)(above + i * 0x10000), 0x1000, 0x3000, 0x40);
        if (p) return p;
        if (below > (i + 1) * 0x10000 + 0x10000) { p = VirtualAlloc((void *)(below - (i + 1) * 0x10000), 0x1000, 0x3000, 0x40); if (p) return p; }
    }
    return 0;
}
static void write_code(u64 at, const u8 *src, u32 n) {
    u32 old, tmp;
    if (!VirtualProtect((void *)at, n, 0x40, &old)) return;
    memcpy((void *)at, src, n);
    VirtualProtect((void *)at, n, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), (void *)at, n);
}
static void put4(u8 *p, u64 v) { for (int i = 0; i < 4; i++) p[i] = (u8)(v >> (8 * i)); }
static void put8(u8 *p, u64 v) { for (int i = 0; i < 8; i++) p[i] = (u8)(v >> (8 * i)); }
static int same(const u8 *a, const u8 *b, u32 n) { while (n--) if (*a++ != *b++) return 0; return 1; }

/* 0 = every place is as the game has it; else the first place that differs */
static u32 check(u64 base) {
    u8 cur[8], want[5];
    for (u32 i = 0; i < NS; i++) {
        want[0] = 0xE8; put4(want + 1, SITES[i].real - (SITES[i].at + 5));
        if (!peek(base + SITES[i].at, cur, 5) || !same(cur, want, 5)) return SITES[i].at;
    }
    return 0;
}
static int patch(u64 base) {
    u8 *cave = alloc_near(base), b[16]; u32 n = 0;
    if (!cave) { logs("no free memory near the game; nothing patched\r\n"); return 0; }
    g_base = base; g_now = (u32)GetTickCount64();
    for (u32 i = 0; i < NS; i++) g_real[SITES[i].q] = base + SITES[i].real;
    u8 *c = cave;
    for (u32 i = 0; i < NS; i++) {
        if (SITES[i].hurt && !g_hurt) continue;
        c[0] = 0x48; c[1] = 0xB8; put8(c + 2, (u64)SITES[i].fn); c[10] = 0xFF; c[11] = 0xE0;               /* mov rax, fn; jmp rax */
        FlushInstructionCache(GetCurrentProcess(), c, 12);
        put4(b, (u64)c - (base + SITES[i].at + 5));
        write_code(base + SITES[i].at + 1, b, 4);
        c += 16; n++;
    }
    return (int)n;
}

static const char *const WHY[] = { "HIDDEN from the mission", "told to the mission (the player character did not do it)", "told to the mission (an enemy)" };
static const char *const WHOS[] = { "nobody", "player", "himself", "other person", "thing" };
static void report(void) {
    static u32 done; static u64 last; static u32 lines, seen;
    u32 n = nline; if (n > NLINE) n = NLINE;
    while (done < n && line[done].ready) {
        LINE *l = &line[done++];
        stamp(l->t); logs(l->partner ? "PARTNER " : "mission character "); logx(l->id); logs(l->ko ? " is down but not dead yet: " : " is dead: "); logs(WHY[l->why]);
        logs(" | feels "); logd(l->rel); logs("/"); logd(l->relp); logs(l->fought ? " was fighting us" : ""); logs(l->hurt ? " shot before" : "");
        logs(l->known ? "" : " (not seen alive)"); logs(" | by "); logs(WHOS[l->k1]); logs("/"); logs(WHOS[l->k2]); logs("/"); logs(WHOS[l->k3]);
        logs(" | origin "); logd(l->origin); logs(" health was "); logd((u64)(u32)l->health); logs(" | asked with ");
        const char *nm = "?"; for (u32 i = 0; i < NS; i++) if (SITES[i].q == l->q) { nm = SITES[i].name; break; }
        logs(nm); logs("\r\n");
    }
    u64 now = GetTickCount64(); u32 sum = 0;
    for (u32 i = 0; i < 32; i++) sum += g_lies[i];
    if (now - last > 30000 && lines < 240 && (sum != seen || !last || lines < 6)) {
        last = now; lines++; seen = sum;
        stamp((u32)now); logs("asked/hidden:");
        for (u32 q = 0; q < 32; q++) if (g_asks[q]) { const char *nm = "?"; for (u32 i = 0; i < NS; i++) if (SITES[i].q == q) { nm = SITES[i].name; break; } logs(" "); logs(nm); logs(" "); logd(g_asks[q]); logs("/"); logd(g_lies[q]); logs(","); }
        logs("\r\n");
    }
}

static void loop(void) { for (u32 i = 0;; i++) { g_now = (u32)GetTickCount64(); if (i % 25 == 0) report(); Sleep(10); } }
static u32 WINAPI later(void *arg) { (void)arg; loop(); return 0; }
static u32 WINAPI worker(void *arg) {
    int now = arg != 0;
    WCHAR m[600]; u32 n = GetModuleFileNameW(g_self, m, 590), dot = n;
    for (u32 i = n; i > 0; i--) { if (m[i - 1] == '.') { dot = i - 1; break; } if (m[i - 1] == '\\' || m[i - 1] == '/') break; }
    const WCHAR *ei = L".ini", *el = L".log";
    for (u32 i = 0; i < dot; i++) g_ini[i] = g_log[i] = m[i];
    for (u32 i = 0; i < 5; i++) { g_ini[dot + i] = ei[i]; g_log[dot + i] = el[i]; }
    g_logf = CreateFileW(g_log, 0x40000000, 1, 0, 2, 0x80, 0);
    logs("VI No Mission Fail " VERSION " for VODKA and Tequila (GTA VI Xbox Series 1.0.2.1)\r\n");
    const WCHAR *S = L"NoMissionFail";
    g_on = GetPrivateProfileIntW(S, L"enabled", 1, g_ini) != 0;
    g_any = GetPrivateProfileIntW(S, L"any_killer", 0, g_ini) != 0;
    g_hurt = GetPrivateProfileIntW(S, L"hide_hits", 1, g_ini) != 0;
    logs("any_killer "); logd((u64)g_any); logs(", hide_hits "); logd((u64)g_hurt); logs("\r\n");
    if (!g_on) { logs("switched off in the ini\r\n"); CloseHandle(g_logf); return 0; }
    u64 base = 0; u32 bad = 0, told = 0; t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 30ull * 60 * 1000) {
        if (!base) base = find_game();
        if (base && !(bad = check(base))) {
            logs("game at "); logx(base); if (now) logs(" (Tequila native: the program is the game)"); logs("\r\n");
            int k = patch(base);
            logs("patched ("); logd((u64)k); logs(" questions)\r\n");
            if (!k) break;
            if (now) { run(later, 0); return 0; }
            loop();
        }
        if (now) { CloseHandle(g_logf); run(worker, 0); return 0; }   /* the code is not the original yet: wait for it as elsewhere */
        if (base && bad != told && GetTickCount64() - t0 > 20000) {
            told = bad; logs("code differs at +"); logx(bad); logs("; still waiting. A different game build is not supported.\r\n");
        }
        Sleep(1);
    }
    logs("nothing patched\r\n"); CloseHandle(g_logf);
    return 0;
}
BOOL WINAPI DllMain(HANDLE inst, u32 reason, void *res) {
    (void)res;
    if (reason == 1) {
        g_self = inst; DisableThreadLibraryCalls(inst);
        if (own_game()) worker((void *)1); else run(worker, 0);
    }
    return 1;
}
