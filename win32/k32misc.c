/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Griffe, Prozess, Umgebung, Ereignisse, Dateien im
 * Speicher, Meldungen und was sonst dazugehoert. docs/WIN32S.md.
 */
#include "k32.h"

char win_dir[80], sys_dir[80];
static char *env;                       /* ANSI, "A=B\0C=D\0\0"           */
static char *cmdline;
static STARTUPINFOA sinfo;
static HANDLE std_h[3];

/* ---- Griffe ------------------------------------------------------------------ */
#define NHND 256
static struct hnd hnd[NHND];            /* Griff = (Platz + 4) * 4        */
HANDLE h_new(int type, u32 v)
{
    u32 i;
    for (i = 0; i < NHND; i++)
        if (!hnd[i].type) {
            mset(&hnd[i], 0, sizeof(hnd[i]));
            hnd[i].type = (u8)type;
            hnd[i].refs = 1;
            hnd[i].v = v;
            return (HANDLE)((i + 4) * 4);
        }
    err(ERROR_TOO_MANY_OPEN_FILES);
    return 0;
}
HANDLE h_put(HANDLE h, int type)
{
    u32 i = ((u32)h >> 2) - 4;
    if (((u32)h & 3) || i >= NHND || hnd[i].type)
        return 0;
    mset(&hnd[i], 0, sizeof(hnd[i]));
    hnd[i].type = (u8)type;
    hnd[i].refs = 1;
    return h;
}
struct hnd *h_get(HANDLE h, int type)
{
    u32 i = ((u32)h >> 2) - 4;
    if (!((u32)h & 3) && i < NHND && hnd[i].type && (!type || hnd[i].type == type))
        return &hnd[i];
    err(ERROR_INVALID_HANDLE);
    return 0;
}
struct map { HANDLE file; u32 size, prot; void *view; u32 views; char name[40]; u32 refs; };
static struct map *maps[16];
static void map_drop(struct map *m);

K32 BOOL WINAPI CloseHandle(HANDLE h)
{
    struct hnd *p;
    if (h == GetCurrentProcess() || h == GetCurrentThread())
        return TRUE;
    if (!(p = h_get(h, 0)))
        return FALSE;
    if (p->type == H_FILE)
        file_close(p);
    else if (p->type == H_PIPE)
        pipe_close(p);
    else if (p->type == H_FIND)
        HeapFree(heap0, 0, p->p);
    else if (p->type == H_MAP)
        map_drop(p->p);
    else if (p->type >= H_EVENT && p->type <= H_SEM)
        obj_unref(p->p);
    else if (p->type == H_THREAD && p->p)
        thr_unref(p->p);
    p->type = H_FREE;
    return TRUE;
}
K32 BOOL WINAPI DuplicateHandle(HANDLE sp, HANDLE h, HANDLE dp, LPHANDLE out, DWORD acc, BOOL inh, DWORD fl)
{
    struct hnd *p, *q;
    HANDLE n;
    (void)sp; (void)dp; (void)acc;
    if (h == GetCurrentThread()) {      /* daraus wird ein echter Griff   */
        if (!(n = h_new(H_THREAD, THR->id)))
            return FALSE;
        h_get(n, 0)->p = THR;
        THR->refs++;
        if (out)
            *out = n;
        return TRUE;
    }
    if (h == GetCurrentProcess()) {
        if (out)
            *out = h;
        return TRUE;
    }
    if (!(p = h_get(h, 0)))
        return FALSE;
    if (p->type == H_FIND)
        return fail(ERROR_INVALID_HANDLE);
    if (p->type == H_PIPE) {
        if (!(n = pipe_dup(p)))
            return FALSE;
    } else if (p->type == H_FILE) {
        if (!dos(0x4500, p->v, 0, 0) || !(n = h_new(H_FILE, REGS->ax)))
            return FALSE;
        q = h_get(n, 0);
        if (p->p && (q->p = HeapAlloc(heap0, 0, slen(p->p) + 1)) != 0)
            scpy(q->p, p->p, MAX_PATH);
    } else {
        if (!(n = h_new(p->type, p->v)))
            return FALSE;
        q = h_get(n, 0);
        *q = *p;
        if (p->type == H_MAP)
            ((struct map *)p->p)->refs++;
        else if (p->type >= H_EVENT && p->type <= H_SEM)
            obj_ref(p->p);
        else if (p->type == H_THREAD && p->p)
            ((struct thr *)p->p)->refs++;
        q->fl = inh ? q->fl | FL_INH : q->fl & ~FL_INH;
    }
    if (out)
        *out = n;
    if (fl & DUPLICATE_CLOSE_SOURCE)
        CloseHandle(h);
    return TRUE;
}
K32 UINT WINAPI SetHandleCount(UINT n) { return n; }
K32 HANDLE WINAPI GetStdHandle(DWORD n)
{
    n = (u32)STD_INPUT_HANDLE - n;
    if (n > 2) {
        err(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    return std_h[n];
}
K32 BOOL WINAPI SetStdHandle(DWORD n, HANDLE h)
{
    n = (u32)STD_INPUT_HANDLE - n;
    if (n > 2)
        return fail(ERROR_INVALID_HANDLE);
    std_h[n] = h;
    return TRUE;
}
/* keine Konsole */
#define NOCON(n, args) K32 BOOL WINAPI n args { return fail(ERROR_INVALID_HANDLE); }
NOCON(GetConsoleMode, (HANDLE h, LPDWORD m))
NOCON(SetConsoleMode, (HANDLE h, DWORD m))
NOCON(GetNumberOfConsoleInputEvents, (HANDLE h, LPDWORD n))
NOCON(PeekConsoleInputA, (HANDLE h, PINPUT_RECORD r, DWORD n, LPDWORD k))
NOCON(ReadConsoleInputA, (HANDLE h, PINPUT_RECORD r, DWORD n, LPDWORD k))
NOCON(ReadConsoleA, (HANDLE h, LPVOID b, DWORD n, LPDWORD k, PCONSOLE_READCONSOLE_CONTROL r))
NOCON(WriteConsoleA, (HANDLE h, const VOID *b, DWORD n, LPDWORD k, LPVOID r))
/* Dateien mit Unicode-Namen: wie bei Win32s und Windows 95 nur zum Binden da */
#define NOWIDE(t, bad, n, args) K32 t WINAPI n args { err(ERROR_CALL_NOT_IMPLEMENTED); return (t)(bad); }
NOWIDE(BOOL, 0, CreateDirectoryW, (LPCWSTR p, LPSECURITY_ATTRIBUTES s))
NOWIDE(HANDLE, -1, CreateFileW, (LPCWSTR p, DWORD a, DWORD m, LPSECURITY_ATTRIBUTES s, DWORD c, DWORD f, HANDLE t))
NOWIDE(BOOL, 0, CreateProcessW, (LPCWSTR p, LPWSTR c, LPSECURITY_ATTRIBUTES a, LPSECURITY_ATTRIBUTES t, BOOL i,
                                 DWORD f, LPVOID e, LPCWSTR d, LPSTARTUPINFOW s, LPPROCESS_INFORMATION o))
NOWIDE(BOOL, 0, DeleteFileW, (LPCWSTR p))
NOWIDE(HANDLE, -1, FindFirstFileW, (LPCWSTR p, LPWIN32_FIND_DATAW d))
NOWIDE(BOOL, 0, FindNextFileW, (HANDLE h, LPWIN32_FIND_DATAW d))
NOWIDE(DWORD, 0, GetCurrentDirectoryW, (DWORD n, LPWSTR b))
NOWIDE(UINT, 0, GetDriveTypeW, (LPCWSTR p))
NOWIDE(DWORD, -1, GetFileAttributesW, (LPCWSTR p))
NOWIDE(DWORD, 0, GetFullPathNameW, (LPCWSTR p, DWORD n, LPWSTR b, LPWSTR *f))
NOWIDE(BOOL, 0, MoveFileW, (LPCWSTR p, LPCWSTR q))
NOWIDE(BOOL, 0, RemoveDirectoryW, (LPCWSTR p))
NOWIDE(BOOL, 0, SetCurrentDirectoryW, (LPCWSTR p))
NOWIDE(BOOL, 0, SetEnvironmentVariableW, (LPCWSTR p, LPCWSTR v))
NOWIDE(BOOL, 0, SetFileAttributesW, (LPCWSTR p, DWORD a))
K32 BOOL WINAPI SetConsoleCtrlHandler(PHANDLER_ROUTINE f, BOOL add) { (void)f; (void)add; return TRUE; }
K32 BOOL WINAPI AllocConsole(void) { return fail(ERROR_ACCESS_DENIED); }
K32 BOOL WINAPI FreeConsole(void) { return fail(ERROR_INVALID_PARAMETER); }

/* ---- Prozess und Kleines (Threads, Warten: k32thr.c) ------------------------------ */
K32 LONG WINAPI InterlockedIncrement(LONG volatile *p) { return ++*p; }
K32 LONG WINAPI InterlockedDecrement(LONG volatile *p) { return --*p; }
K32 LONG WINAPI InterlockedExchange(LONG volatile *p, LONG v) { LONG o = *p; *p = v; return o; }

/* ---- Prozess --------------------------------------------------------------------- */
K32 HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)0xFFFFFFFFUL; }
K32 HANDLE WINAPI GetCurrentThread(void) { return (HANDLE)0xFFFFFFFEUL; }
K32 DWORD WINAPI GetCurrentProcessId(void) { return fs_get(0x20); }
K32 DWORD WINAPI GetCurrentThreadId(void) { return fs_get(0x24); }
static void map_end(void);
K32 VOID WINAPI ExitProcess(UINT rc)
{
    static BOOL done;
    if (!done) {
        done = TRUE;
        SysThr(W32T_STOP, 0, 1);        /* nur noch dieser Thread         */
        ldr_free();
        map_end();
        fs_set(0, 0xFFFFFFFFUL);
        ldr_exit();
    }
    SysExit(rc);
}
K32 BOOL WINAPI TerminateProcess(HANDLE h, UINT rc)
{
    struct hnd *p;
    if (h == GetCurrentProcess())
        SysExit(rc);
    if (!(p = h_get(h, H_PROC)))
        return FALSE;
    if (SysPipe(W32P_KILL, LOWORD(p->v), HIWORD(p->v) != 0))
        return TRUE;
    return fail(ERROR_ACCESS_DENIED);
}
/* Strg+C an ein Textprogramm (grp aus CreateProcess): es wird beendet, denn
   eine Konsole, an der es das Zeichen lesen koennte, hat es nicht */
K32 BOOL WINAPI GenerateConsoleCtrlEvent(DWORD ev, DWORD grp)
{
    (void)ev;
    return HIWORD(grp) && SysPipe(W32P_KILL, LOWORD(grp), 1) || fail(ERROR_INVALID_PARAMETER);
}
K32 BOOL WINAPI GetExitCodeProcess(HANDLE h, LPDWORD rc)
{
    struct hnd *p;
    if (h == GetCurrentProcess()) {
        *rc = STILL_ACTIVE;
        return TRUE;
    }
    if (!(p = h_get(h, H_PROC)))
        return FALSE;
    *rc = proc_rc(p->v);
    if (*rc == STILL_ACTIVE)            /* wird gern in Schleifen gefragt */
        SysThr(W32T_WAIT, 0, 0);
    return TRUE;
}
/* Programm vorn in einer Befehlszeile: Laenge ohne Anfuehrungszeichen, *rest
   dahinter. Ohne Anfuehrungszeichen gilt wie bei Windows der kuerzeste
   Anfang bis zu einem Leerzeichen, den es als Datei gibt */
static u32 prog_word(const char *c, const char **rest)
{
    char b[MAX_PATH + 4];
    u32 i, n, first = 0;
    if (*c == '"') {
        for (i = 1; c[i] && c[i] != '"'; i++)
            ;
        *rest = c[i] ? c + i + 1 : c + i;
        return i - 1;
    }
    for (i = 0; ; i++)
        if (!c[i] || c[i] == ' ') {
            if (!first && i)
                first = i;
            if (!c[i] && i == first)
                break;                  /* nur ein Wort                   */
            n = i < MAX_PATH ? i : MAX_PATH - 1;
            scpy(b, c, n + 1);
            if (SearchPathA(0, b, ".EXE", 0, b, 0) && !(GetFileAttributesA(b) != 0xFFFFFFFFUL &&
                                                       (GetFileAttributesA(b) & 0x10))) {
                *rest = c + i;
                return i;
            }
            if (!c[i])
                break;
        }
    *rest = c + first;
    return first;
}
/* Befehlszeile nach IOBUF: langer Name des Programms als 8.3, die Argumente
   bleiben */
static void prog_line(char *prog, const char *arg)
{
    char s[MAX_PATH], *o = IOBUF;
    u32 n;
    if (!GetShortPathNameA(prog, s, sizeof(s))) {
        scpy(s, prog, sizeof(s));       /* ohne Endung?                   */
        n = slen(s);
        if (n + 5 < sizeof(s)) {
            scpy(s + n, ".EXE", 5);
            if (!GetShortPathNameA(s, s, sizeof(s)))
                scpy(s, prog, sizeof(s));
        }
    }
    scpy(o, s, 400);
    n = slen(o);
    if (*arg && *arg != ' ')
        o[n++] = ' ';
    scpy(o + n, arg, 400 - n);
}
static u32 prog_run(char *prog, const char *arg, u32 show)
{
    prog_line(prog, arg);
    return SysExec(show);
}
K32 UINT WINAPI WinExec(LPCSTR cmd, UINT show)
{
    char b[MAX_PATH + 1];
    const char *a;
    u32 n = prog_word(cmd, &a);
    scpy(b, *cmd == '"' ? cmd + 1 : cmd, n + 1 > sizeof(b) ? sizeof(b) : n + 1);
    return prog_run(b, a, show);
}
K32 BOOL WINAPI CreateProcessA(LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
                               BOOL inh, DWORD fl, LPVOID ev, LPCSTR dir, LPSTARTUPINFOA si,
                               LPPROCESS_INFORMATION pi)
{
    char b[MAX_PATH + 1], old[MAX_PATH], *fp;
    const char *a = cmd ? cmd : "";
    HANDLE h[3];
    u32 r;
    BOOL cd = FALSE;
    (void)pa; (void)ta;
    if (app) {
        scpy(b, app, sizeof(b));
        prog_word(a, &a);               /* erstes Wort ist das Programm   */
    } else {
        u32 n = prog_word(a, &a);
        scpy(b, *cmd == '"' ? cmd + 1 : cmd, n + 1 > sizeof(b) ? sizeof(b) : n + 1);
    }
    if (dir && *dir && GetCurrentDirectoryA(sizeof(old), old)) {
        /* das Programm gilt ab dem Verzeichnis des Rufers                */
        if ((r = SearchPathA(0, b, ".EXE", sizeof(old), old, &fp)) != 0 && r < sizeof(old))
            scpy(b, old, sizeof(b));
        GetCurrentDirectoryA(sizeof(old), old);
        cd = SetCurrentDirectoryA(dir);
    }
    if (si && (si->dwFlags & STARTF_USESTDHANDLES)) {
        h[0] = si->hStdInput;
        h[1] = si->hStdOutput;
        h[2] = si->hStdError;
    } else
        mcpy(h, std_h, sizeof(h));
    prog_line(b, a);
    r = pipe_run(h, ev && !(fl & CREATE_UNICODE_ENVIRONMENT) ? (const char *)ev : env, inh);
    if (!r)                             /* nichts umgeleitet, Fenster     */
        r = prog_run(b, a, si && (si->dwFlags & STARTF_USESHOWWINDOW) ? si->wShowWindow : SW_SHOWNORMAL);
    if (cd)
        SetCurrentDirectoryA(old);
    if (r < 32)
        return fail(r ? r : ERROR_NOT_ENOUGH_MEMORY);
    if (pi) {
        pi->hProcess = h_new(H_PROC, r);
        pi->hThread = h_new(H_THREAD, r);
        pi->dwProcessId = pi->dwThreadId = r;
    }
    return TRUE;
}
K32 DWORD WINAPI LoadModule(LPCSTR name, LPVOID par)
{
    struct { char *env, *cmd; u16 *show; } *p = par;
    char b[260];
    u32 k, n;
    scpy(b, name, sizeof(b));
    k = slen(b);
    b[k++] = ' ';
    n = p->cmd ? (u8)p->cmd[0] : 0;     /* Laenge voran wie bei DOS       */
    if (k + n < sizeof(b)) {
        mcpy(b + k, p->cmd + 1, n);
        k += n;
    }
    b[k] = 0;
    return WinExec(b, p->show ? p->show[1] : SW_SHOWNORMAL);
}
K32 VOID WINAPI GetStartupInfoA(LPSTARTUPINFOA s) { *s = sinfo; }
K32 LPSTR WINAPI GetCommandLineA(void) { return cmdline; }
K32 LPWSTR WINAPI GetCommandLineW(void)
{
    static LPWSTR w;
    int n = slen(cmdline) + 1;
    if (!w && (w = HeapAlloc(heap0, 0, n * 2)) != 0)
        MultiByteToWideChar(CP_ACP, 0, cmdline, n, w, n);
    return w;
}
/* Windows 95, wenn das Programm dafuer gebunden ist (Subsystem ab 4.0), sonst
   Win32s. Ausnahmen je Dateiname in der Registry unter SOFTWARE\AT-DOS\
   Windows-Version: 400h bzw. 0 (docs/WIN32S.md "Gemeldete Windows-Version") */
static BOOL win95(void)
{
    static int v = -1;
    char b[MAX_PATH];
    u32 i, k = 0;
    if (v < 0) {
        GetModuleFileNameA(0, b, sizeof(b));
        for (i = 0; b[i]; i++)
            if (b[i] == '\\' || b[i] == ':')
                k = i + 1;
        scpy(IOBUF, b + k, 64);
        k = SysVer();
        v = k != 0xFFFFFFFFUL ? k >= 0x400 : HIWORD(GetProcessVersion(0)) >= 4;
    }
    return v;
}
/* MSVCRT20/40.DLL gibt es zweimal, fuer Win32s und fuer Windows 95/NT; jede
   verweigert den Start, wenn sie die andere Version gemeldet bekommt. Welche
   im Verzeichnis liegt, hat das Setup nach der Version fuer 16-Bit-Programme
   (Windows 3.10) entschieden, nicht nach dem Kopf der EXE. Also bekommt sie
   die, fuer die sie gebaut ist: ihre Meldung endet auf "for Win32s." bzw.
   "with Win32s." */
static int crt_for(u32 ret)
{
    static struct mod *crt;
    static int v = -1;
    struct mod *m = mod_at(ret);
    const char *p, *e, *q;
    if (!m || (m->flags & (MF_BRIDGE | MF_EXE)) || *(u32 *)m->name != 0x4356534DUL)       /* "MSVC" */
        return -1;
    if (m == crt)
        return v;
    crt = m;
    v = -1;
    for (p = (const char *)m->base, e = p + m->size - 16; p < e; p++)
        if (*p == 'W' && *(u32 *)p == 0x336E6957UL && *(u32 *)(p + 4) == 0x002E7332UL) {  /* "Win32s." */
            q = p - 5;
            v = q[1] == 'f' && q[2] == 'o' ? 0 : q[0] == 'w' && q[1] == 'i' ? 1 : v;
            if (v >= 0)
                break;
        }
    return v;
}
DWORD __cdecl ver_for(u32 ret)          /* GetVersion, k32asm.asm         */
{
    int v = crt_for(ret);
    return (v < 0 ? win95() : v) ? 0xC3B60004UL : 0x80AC0A03UL;     /* 4.0.950, Win32s 1.30.172 */
}
K32 BOOL WINAPI GetVersionExA(LPOSVERSIONINFOA v)
{
    if (v->dwOSVersionInfoSize < sizeof(OSVERSIONINFOA))
        return fail(ERROR_INSUFFICIENT_BUFFER);
    if (win95()) {
        v->dwMajorVersion = 4;
        v->dwMinorVersion = 0;
        v->dwBuildNumber = 0x040003B6UL;
        v->dwPlatformId = VER_PLATFORM_WIN32_WINDOWS;
        v->szCSDVersion[0] = 0;
        return TRUE;
    }
    v->dwMajorVersion = 3;
    v->dwMinorVersion = 10;
    v->dwBuildNumber = 172;
    v->dwPlatformId = VER_PLATFORM_WIN32s;
    scpy(v->szCSDVersion, "Win32s 1.30", sizeof(v->szCSDVersion));
    return TRUE;
}
K32 VOID WINAPI GetSystemInfo(LPSYSTEM_INFO s)
{
    mset(s, 0, sizeof(*s));
    SysInfo();
    s->dwPageSize = 0x1000;
    s->lpMinimumApplicationAddress = (LPVOID)0x10000UL;
    s->lpMaximumApplicationAddress = (LPVOID)(W32_WIN - 0x10001UL);
    s->dwActiveProcessorMask = s->dwNumberOfProcessors = 1;
    s->dwProcessorType = INFO->cpu >= 4 ? PROCESSOR_INTEL_486 : PROCESSOR_INTEL_386;
    s->wProcessorLevel = (WORD)INFO->cpu;
    s->dwAllocationGranularity = 0x10000UL;
}
K32 BOOL WINAPI IsProcessorFeaturePresent(DWORD f) { (void)f; return FALSE; }
K32 BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *f) { f->u.HighPart = 0; f->u.LowPart = 1000; return TRUE; }
K32 BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *c)
{
    c->u.HighPart = 0;
    c->u.LowPart = GetTickCount();
    return TRUE;
}
K32 BOOL WINAPI GetComputerNameA(LPSTR p, LPDWORD n)
{
    const char *s = env_get("COMPUTERNAME");
    u32 k;
    if (!s)
        s = "AT-DOS";
    k = slen(s);
    if (*n <= k) {
        *n = k + 1;
        return fail(ERROR_BUFFER_OVERFLOW);
    }
    scpy(p, s, *n);
    *n = k;
    return TRUE;
}

/* ---- Umgebung ---------------------------------------------------------------------- */
static u32 env_len(const char *e)       /* mit der letzten Null           */
{
    const char *p = e;
    while (*p)
        p += slen(p) + 1;
    return p - e + 1;
}
static char *env_find(const char *n)
{
    char *p;
    u32 i;
    for (p = env; *p; p += slen(p) + 1) {
        for (i = 0; n[i] && up_w((u8)p[i]) == up_w((u8)n[i]); i++)
            ;
        if (!n[i] && p[i] == '=' && i)
            return p;
    }
    return 0;
}
const char *env_get(const char *n)
{
    char *p = env_find(n);
    return p ? p + slen(n) + 1 : 0;
}
K32 DWORD WINAPI GetEnvironmentVariableA(LPCSTR n, LPSTR p, DWORD max)
{
    const char *v = env_get(n);
    u32 k;
    if (!v) {
        err(ERROR_ENVVAR_NOT_FOUND);
        return 0;
    }
    k = slen(v);
    if (k >= max)
        return k + 1;
    scpy(p, v, max);
    return k;
}
K32 BOOL WINAPI SetEnvironmentVariableA(LPCSTR n, LPCSTR v)
{
    char *p = env_find(n), *e;
    u32 l = env_len(env), k, m;
    if (p) {
        k = slen(p) + 1;
        RtlMoveMemory(p, p + k, env + l - (p + k));
        l -= k;
    } else if (!v)
        return fail(ERROR_ENVVAR_NOT_FOUND);
    if (!v)
        return TRUE;
    k = slen(n);
    m = slen(v);
    if (!(e = HeapReAlloc(heap0, 0, env, l + k + m + 2)))
        return FALSE;
    env = e;
    e += l - 1;
    scpy(e, n, k + 1);
    e[k] = '=';
    scpy(e + k + 1, v, m + 1);
    e[k + m + 2] = 0;
    return TRUE;
}
K32 LPSTR WINAPI GetEnvironmentStrings(void) { return env; }
K32 LPSTR WINAPI GetEnvironmentStringsA(void)
{
    u32 n = env_len(env);
    char *p = HeapAlloc(heap0, 0, n);
    if (p)
        mcpy(p, env, n);
    return p;
}
K32 LPWSTR WINAPI GetEnvironmentStringsW(void)
{
    u32 n = env_len(env);
    LPWSTR p = HeapAlloc(heap0, 0, n * 2);
    if (p)
        MultiByteToWideChar(CP_ACP, 0, env, n, p, n);
    return p;
}
K32 BOOL WINAPI FreeEnvironmentStringsA(LPSTR p) { return p == env || HeapFree(heap0, 0, p); }
K32 BOOL WINAPI FreeEnvironmentStringsW(LPWSTR p) { return HeapFree(heap0, 0, p); }
K32 DWORD WINAPI ExpandEnvironmentStringsA(LPCSTR s, LPSTR d, DWORD n)
{
    char v[64];
    const char *e, *q;
    u32 k = 0, i;
    while (*s) {
        if (*s == '%') {
            for (i = 1; s[i] && s[i] != '%'; i++)
                ;
            if (s[i] && i > 1 && i < sizeof(v)) {
                mcpy(v, s + 1, i - 1);
                v[i - 1] = 0;
                if ((e = env_get(v)) != 0) {
                    for (q = e; *q; q++, k++)
                        if (k < n)
                            d[k] = *q;
                    s += i + 1;
                    continue;
                }
            }
        }
        if (k < n)
            d[k] = *s;
        k++;
        s++;
    }
    if (k < n)
        d[k] = 0;
    return k + 1;
}

/* ---- Dateien im Speicher ------------------------------------------------------------- */
/* Ohne Seitenwechsel aus der Datei: MapViewOfFile liest sie ganz ein,
   geschrieben wird beim Freigeben der letzten Ansicht. Namen gelten nur
   im selben Programm */
static void map_flush(struct map *m)
{
    DWORD k;
    u32 pos;
    if (m->file && m->view && (m->prot & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))) {
        pos = SetFilePointer(m->file, 0, 0, FILE_CURRENT);
        SetFilePointer(m->file, 0, 0, FILE_BEGIN);
        WriteFile(m->file, m->view, m->size, &k, 0);
        SetFilePointer(m->file, pos, 0, FILE_BEGIN);
    }
}
static void map_end(void)               /* Ansichten, die offen blieben   */
{
    u32 i;
    for (i = 0; i < 16; i++)
        if (maps[i] && maps[i]->views)
            map_flush(maps[i]);
}
static void map_drop(struct map *m)
{
    u32 i;
    if (--m->refs || m->views)
        return;
    if (m->file)
        CloseHandle(m->file);
    for (i = 0; i < 16; i++)
        if (maps[i] == m)
            maps[i] = 0;
    if (m->view)
        VirtualFree(m->view, 0, MEM_RELEASE);
    HeapFree(heap0, 0, m);
}
static HANDLE map_open(const char *n)
{
    u32 i;
    HANDLE h;
    for (i = 0; n && i < 16; i++)
        if (maps[i] && maps[i]->name[0] && !sicmp(maps[i]->name, n)) {
            if ((h = h_new(H_MAP, 0)) != 0) {
                h_get(h, 0)->p = maps[i];
                maps[i]->refs++;
            }
            return h;
        }
    err(ERROR_FILE_NOT_FOUND);
    return 0;
}
K32 HANDLE WINAPI CreateFileMappingA(HANDLE f, LPSECURITY_ATTRIBUTES sa, DWORD prot, DWORD hi, DWORD lo, LPCSTR n)
{
    struct map *m;
    HANDLE h;
    u32 i, sz = 0;
    (void)sa; (void)hi;
    if (n && (h = map_open(n)) != 0) {
        err(ERROR_ALREADY_EXISTS);
        return h;
    }
    if (f != INVALID_HANDLE_VALUE && (sz = GetFileSize(f, 0)) == 0xFFFFFFFFUL)
        return 0;
    if (!lo && !sz) {
        err(f == INVALID_HANDLE_VALUE ? ERROR_INVALID_PARAMETER : ERROR_FILE_INVALID);
        return 0;
    }
    for (i = 0; i < 16 && maps[i]; i++)
        ;
    if (i == 16 || !(m = zalloc(sizeof(*m)))) {
        err(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    m->size = lo ? lo : sz;
    m->prot = prot & 0xFF;
    m->refs = 1;
    if (n)
        scpy(m->name, n, sizeof(m->name));
    if (f != INVALID_HANDLE_VALUE) {
        if (!DuplicateHandle(0, f, 0, &m->file, 0, FALSE, 0)) {
            HeapFree(heap0, 0, m);
            return 0;
        }
        if (m->size > sz && (m->prot & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) &&
            (SetFilePointer(m->file, m->size, 0, FILE_BEGIN) != m->size || !SetEndOfFile(m->file))) {
            CloseHandle(m->file);
            HeapFree(heap0, 0, m);
            err(ERROR_DISK_FULL);
            return 0;
        }
    }
    if (!(h = h_new(H_MAP, 0))) {
        if (m->file)
            CloseHandle(m->file);
        HeapFree(heap0, 0, m);
        return 0;
    }
    h_get(h, 0)->p = maps[i] = m;
    err(0);
    return h;
}
K32 HANDLE WINAPI OpenFileMappingA(DWORD acc, BOOL inh, LPCSTR n) { (void)acc; (void)inh; return map_open(n); }
K32 LPVOID WINAPI MapViewOfFileEx(HANDLE h, DWORD acc, DWORD hi, DWORD off, SIZE_T n, LPVOID at)
{
    struct hnd *p = h_get(h, H_MAP);
    struct map *m;
    DWORD k;
    u32 pos;
    (void)acc; (void)hi; (void)at;
    if (!p)
        return 0;
    m = p->p;
    if (off > m->size || n > m->size - off || (off & 0xFFFF)) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!m->view) {
        if (!(m->view = VirtualAlloc(0, m->size, MEM_COMMIT, PAGE_READWRITE)))
            return 0;
        if (m->file) {
            pos = SetFilePointer(m->file, 0, 0, FILE_CURRENT);
            SetFilePointer(m->file, 0, 0, FILE_BEGIN);
            if (!ReadFile(m->file, m->view, m->size, &k, 0)) {
                VirtualFree(m->view, 0, MEM_RELEASE);
                m->view = 0;
                return 0;
            }
            SetFilePointer(m->file, pos, 0, FILE_BEGIN);
        }
    }
    m->views++;
    return (u8 *)m->view + off;
}
K32 LPVOID WINAPI MapViewOfFile(HANDLE h, DWORD acc, DWORD hi, DWORD off, SIZE_T n)
{
    return MapViewOfFileEx(h, acc, hi, off, n, 0);
}
static struct map *map_at(LPCVOID p)
{
    u32 i;
    for (i = 0; i < 16; i++)
        if (maps[i] && maps[i]->view && (u32)p - (u32)maps[i]->view < maps[i]->size)
            return maps[i];
    err(ERROR_INVALID_ADDRESS);
    return 0;
}
K32 BOOL WINAPI UnmapViewOfFile(LPCVOID p)
{
    struct map *m = map_at(p);
    if (!m)
        return FALSE;
    if (!--m->views) {
        map_flush(m);
        if (!m->refs) {
            m->refs = 1;
            map_drop(m);
        }
    }
    return TRUE;
}
K32 BOOL WINAPI FlushViewOfFile(LPCVOID p, SIZE_T n)
{
    struct map *m = map_at(p);
    (void)n;
    if (m)
        map_flush(m);
    return m != 0;
}

/* ---- Meldungen ------------------------------------------------------------------------- */
static const struct { u16 n; const char *de, *en; } emsg[] = {
    { 0, "Kein Fehler.", "The operation completed successfully." },
    { 1, "Unzul\xE4ssige Funktion.", "Incorrect function." },
    { 2, "Datei nicht gefunden.", "The system cannot find the file specified." },
    { 3, "Pfad nicht gefunden.", "The system cannot find the path specified." },
    { 4, "Zu viele offene Dateien.", "The system cannot open the file." },
    { 5, "Zugriff verweigert.", "Access is denied." },
    { 6, "Ung\xFCltiger Griff.", "The handle is invalid." },
    { 8, "Zu wenig Speicher.", "Not enough storage is available to process this command." },
    { 11, "Ung\xFCltiges Dateiformat.", "An attempt was made to load a program with an incorrect format." },
    { 15, "Laufwerk nicht gefunden.", "The system cannot find the drive specified." },
    { 18, "Keine weiteren Dateien.", "There are no more files." },
    { 19, "Datentr\xE4ger ist schreibgesch\xFCtzt.", "The media is write protected." },
    { 21, "Laufwerk ist nicht bereit.", "The device is not ready." },
    { 32, "Datei wird von einem anderen Programm benutzt.",
      "The process cannot access the file because it is being used by another process." },
    { 80, "Datei ist schon vorhanden.", "The file exists." },
    { 87, "Falscher Parameter.", "The parameter is incorrect." },
    { 112, "Datentr\xE4ger ist voll.", "There is not enough space on the disk." },
    { 123, "Falscher Dateiname.", "The filename, directory name, or volume label syntax is incorrect." },
    { 126, "Modul nicht gefunden.", "The specified module could not be found." },
    { 127, "Funktion nicht gefunden.", "The specified procedure could not be found." },
    { 183, "Datei ist schon vorhanden.", "Cannot create a file when that file already exists." },
};
K32 DWORD WINAPI FormatMessageA(DWORD fl, LPCVOID src, DWORD id, DWORD lang, LPSTR buf, DWORD n, va_list *ap)
{
    const char *s = 0, *q;
    char t[48], *o, *out;
    u32 k = 0, max, i, v;
    u32 *args = !ap ? 0 : fl & FORMAT_MESSAGE_ARGUMENT_ARRAY ? (u32 *)ap : *(u32 **)ap;
    (void)lang;
    if (fl & FORMAT_MESSAGE_FROM_STRING)
        s = src;
    else if (fl & FORMAT_MESSAGE_FROM_SYSTEM) {
        for (i = 0; i < sizeof(emsg) / sizeof(emsg[0]); i++)
            if (emsg[i].n == id)
                s = (GetUserDefaultLangID() & 0x3FF) == 7 ? emsg[i].de : emsg[i].en;
        if (s) {
            scpy(t, "\r\n", 3);
        }
    }
    if (!s) {
        err(ERROR_MR_MID_NOT_FOUND);
        return 0;
    }
    max = fl & FORMAT_MESSAGE_ALLOCATE_BUFFER ? 0x4000 : n;
    if (!(o = HeapAlloc(heap0, 0, max + 1)))
        return 0;
#define PUTC(c) { if (k + 1 >= max) goto full; o[k++] = (c); }
    for (; *s; s++) {
        if (*s != '%') {
            PUTC(*s);
            continue;
        }
        s++;
        if (*s == '0')
            goto done;
        if (*s >= '1' && *s <= '9' && !(fl & FORMAT_MESSAGE_IGNORE_INSERTS)) {
            char spec = 's';
            i = *s - '0';
            if (s[1] >= '0' && s[1] <= '9')
                i = i * 10 + *++s - '0';
            if (s[1] == '!') {          /* %1!d!: nur die Art, ohne Breite */
                for (s += 2; *s && *s != '!'; s++)
                    spec = *s;
                if (!*s)
                    s--;
            }
            if (!args) {
                err(ERROR_INVALID_PARAMETER);
                goto bad;
            }
            v = args[i - 1];
            if (spec == 's')
                q = v ? (const char *)v : "(null)";
            else if (spec == 'c') {
                t[0] = (char)v;
                t[1] = 0;
                q = t;
            } else if (spec == 'x' || spec == 'X') {
                int z = 9;
                t[z] = 0;
                do
                    t[--z] = (spec == 'x' ? "0123456789abcdef" : "0123456789ABCDEF")[v & 15];
                while ((v >>= 4) != 0);
                q = t + z;
            } else {
                BOOL neg = spec != 'u' && (v & 0x80000000UL);
                ord_name(t, neg ? 0 - v : v);
                t[0] = '-';
                q = neg ? t : t + 1;
            }
            while (*q)
                PUTC(*q++);
        } else if (*s == 'n') {
            PUTC('\r');
            PUTC('\n');
        } else if (*s >= '1' && *s <= '9') {
            PUTC('%');
            PUTC(*s);
        } else if (*s) {
            PUTC(*s);
        } else
            break;
    }
    if (fl & FORMAT_MESSAGE_FROM_SYSTEM) {
        PUTC('\r');
        PUTC('\n');
    }
done:
    o[k] = 0;
    if (fl & FORMAT_MESSAGE_ALLOCATE_BUFFER) {
        if (!(out = LocalAlloc(LMEM_FIXED, k + 1 > n ? k + 1 : n)))
            goto bad;
        *(char **)buf = out;
    } else
        out = buf;
    mcpy(out, o, k + 1);
    HeapFree(heap0, 0, o);
    return k;
full:
    err(ERROR_INSUFFICIENT_BUFFER);
bad:
    HeapFree(heap0, 0, o);
    return 0;
}
K32 VOID WINAPI FatalAppExitA(UINT a, LPCSTR s) { (void)a; SysFail(s); }
K32 VOID WINAPI FatalExit(int rc) { ExitProcess(rc); }
K32 VOID WINAPI DebugBreak(void)
{
    extern void int3(void);
#pragma aux int3 = "int 3";
    int3();
}
K32 BOOL WINAPI DeviceIoControl(HANDLE h, DWORD c, LPVOID in, DWORD ni, LPVOID o, DWORD no,
                                LPDWORD r, LPOVERLAPPED ov)
{
    (void)h; (void)c; (void)in; (void)ni; (void)o; (void)no; (void)r; (void)ov;
    return fail(ERROR_NOT_SUPPORTED);
}
K32 HANDLE WINAPI FindFirstChangeNotificationA(LPCSTR p, BOOL sub, DWORD f)
{
    (void)p; (void)sub; (void)f;
    err(ERROR_CALL_NOT_IMPLEMENTED);
    return INVALID_HANDLE_VALUE;
}
K32 BOOL WINAPI FindNextChangeNotification(HANDLE h) { (void)h; return fail(ERROR_INVALID_HANDLE); }
K32 BOOL WINAPI FindCloseChangeNotification(HANDLE h) { (void)h; return fail(ERROR_INVALID_HANDLE); }

/* ---- ganze Abschnitte einer INI-Datei: "Name=Wert\0...\0\0" -------------------- */
#define INI_K 0x7FF0                    /* alle Namen eines Abschnitts    */
#define INI_N 2048
static DWORD ini(LPCSTR sec, LPCSTR key, LPSTR b, DWORD n, LPCSTR f)
{
    return f ? GetPrivateProfileStringA(sec, key, "", b, n, f) : GetProfileStringA(sec, key, "", b, n);
}
static BOOL ini_put(LPCSTR sec, LPCSTR key, LPCSTR v, LPCSTR f)
{
    return f ? WritePrivateProfileStringA(sec, key, v, f) : WriteProfileStringA(sec, key, v);
}
K32 DWORD WINAPI GetPrivateProfileSectionA(LPCSTR sec, LPSTR b, DWORD n, LPCSTR f)
{
    char *k, *v = 0, *p;
    u32 o = 0, a, l;
    if (n < 2)
        return 0;
    if (!sec || (k = HeapAlloc(heap0, HEAP_ZERO_MEMORY, INI_K + INI_N)) == 0) {
        b[0] = b[1] = 0;
        return 0;
    }
    v = k + INI_K;
    ini(sec, 0, k, INI_K, f);
    for (p = k; *p; p += slen(p) + 1) {
        ini(sec, p, v, INI_N, f);
        a = slen(p);
        l = slen(v);
        if (o + a + l + 3 > n) {        /* zu klein: n - 2 wie Windows    */
            o = n - 1;
            break;
        }
        mcpy(b + o, p, a);
        b[o + a] = '=';
        mcpy(b + o + a + 1, v, l + 1);
        o += a + l + 2;
    }
    b[o] = 0;
    if (o < 2)
        b[1] = 0;
    HeapFree(heap0, 0, k);
    if (o == n - 1)
        b[--o] = 0;
    return o;
}
K32 BOOL WINAPI WritePrivateProfileSectionA(LPCSTR sec, LPCSTR s, LPCSTR f)
{
    char k[128];
    u32 i;
    BOOL ok;
    if (!sec)
        return ini_put(0, 0, 0, f);
    ok = ini_put(sec, 0, 0, f);
    for (; s && *s; s += slen(s) + 1) {
        for (i = 0; s[i] && s[i] != '=' && i < sizeof(k) - 1; i++)
            k[i] = s[i];
        k[i] = 0;
        if (i)
            ok &= ini_put(sec, k, s[i] == '=' ? s + i + 1 : "", f);
    }
    return ok;
}
K32 DWORD WINAPI GetProfileSectionA(LPCSTR sec, LPSTR b, DWORD n) { return GetPrivateProfileSectionA(sec, b, n, 0); }
K32 BOOL WINAPI WriteProfileSectionA(LPCSTR sec, LPCSTR s) { return WritePrivateProfileSectionA(sec, s, 0); }

void misc_init(void)
{
    u32 n, k;
    const char *p = SPATH;
    char *q;
    BOOL quote = FALSE;
    if (!(k = n = SysPipe(W32P_INH, 3, 0)))
        n = SysEnv();
    if (!(env = HeapAlloc(heap0, 0, n)))
        SysFail("Zu wenig Speicher.");
    mcpy(env, IOBUF, n);
    if (k) {                            /* vererbte Griffe behalten ihre
                                           Nummer: das Kind bekommt sie in
                                           der Befehlszeile (pipe_run)    */
        for (q = env; *q; q += slen(q) + 1)
            ;
        for (q++; q + 8 <= env + n; q += 8) {
            u16 r[4];
            mcpy(r, q, 8);
            obj_take(r);
        }
        for (k = 0; k < 3; k++)
            std_h[k] = pipe_inh(k);
    }
    nls_init();                         /* Codepage, dann umsetzen        */
    if (!k)
        for (q = env; *q; q += slen(q) + 1)
            o2a(q);
    GetWindowsDirectoryA(win_dir, sizeof(win_dir));
    GetSystemDirectoryA(sys_dir, sizeof(sys_dir));
    k = slen(p);
    if (!(cmdline = HeapAlloc(heap0, 0, k + slen(SCMD) + 4)))
        SysFail("Zu wenig Speicher.");
    for (n = 0; n < k; n++)
        quote |= p[n] == ' ';
    n = 0;
    if (quote)
        cmdline[n++] = '"';
    mcpy(cmdline + n, p, k);
    n += k;
    if (quote)
        cmdline[n++] = '"';
    if (SCMD[0])
        cmdline[n++] = ' ';
    scpy(cmdline + n, SCMD, sizeof(START->cmd));
    sinfo.cb = sizeof(sinfo);
    sinfo.lpTitle = SPATH;
    sinfo.dwFlags = STARTF_USESHOWWINDOW;
    sinfo.wShowWindow = START->show;
}
