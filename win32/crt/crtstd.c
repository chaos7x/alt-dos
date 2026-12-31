/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CRTDLL.DLL (Win32s): Start und Ende, Speicher, Umgebung, Rest von
   stdlib - crt.h */
#include "crt.h"

static struct per per0 = { 0, 0, 1 };   /* der erste Thread               */
static DWORD tid0, tls;
struct per *per(void)
{
    struct per *p;
    DWORD e;
    if (GetCurrentThreadId() == tid0)
        return &per0;
    e = GetLastError();
    if (!(p = TlsGetValue(tls))) {
        p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*p));
        if (!p)
            return &per0;
        p->seed = 1;
        TlsSetValue(tls, p);
    }
    SetLastError(e);
    return p;
}
int os_ver, os_major, os_minor;
void C crt_err(int e) { crt_errno = e; }  /* crtasm.asm                     */
CRT int *C _errno(void) { return &crt_errno; }
CRT u32 *C __doserrno(void) { return &crt_doserr; }

CRTD int _osver_dll, _winver_dll, _winmajor_dll, _winminor_dll, _osmajor_dll, _osminor_dll;
CRTD int _osversion_dll, _baseversion_dll = 0x030A, _basemajor_dll = 3, _baseminor_dll = 10;
CRTD int _osmode_dll = 1, _cpumode_dll = 1;
CRTD int _fmode_dll = 0x4000, _commode_dll;
CRTD char *_acmdln_dll, *_pgmptr_dll;
CRTD int __argc_dll;
CRTD char **__argv_dll, **_environ_dll;
CRTD int _aexit_rtn_dll;
CRTD u32 _HUGE_dll[2] = { 0, 0x7FF00000UL };

static HANDLE hp;

int oserr(void)
{
    static const u16 t[] = {
        2, ENOENT, 3, ENOENT, 4, EMFILE, 5, EACCES, 6, EBADF, 8, ENOMEM, 11, ENOEXEC, 15, ENOENT,
        16, EACCES, 17, EXDEV, 18, ENOENT, 19, EACCES, 32, EACCES, 33, EACCES, 53, ENOENT,
        80, EEXIST, 82, EACCES, 109, 32, 112, ENOSPC, 145, ENOTEMPTY, 161, ENOENT, 183, EEXIST,
        206, ENOENT, 267, ENOENT, 0
    };
    int i;
    crt_doserr = GetLastError();
    crt_errno = EINVAL;
    for (i = 0; t[i]; i += 2)
        if (t[i] == crt_doserr)
            crt_errno = t[i + 1];
    return -1;
}

/* ---- Speicher ------------------------------------------------------------------------- */
typedef int (C *NEWH)(unsigned);
static NEWH newh;
CRT void *C malloc(unsigned n)
{
    void *p = HeapAlloc(hp, 0, n ? n : 1);
    if (!p)
        crt_errno = ENOMEM;
    return p;
}
CRT void *C calloc(unsigned n, unsigned m)
{
    void *p = 0;
    if (!m || n <= 0xFFFFFFFFUL / m)
        p = HeapAlloc(hp, HEAP_ZERO_MEMORY, n * m ? n * m : 1);
    if (!p)
        crt_errno = ENOMEM;
    return p;
}
CRT void C free(void *p)
{
    if (p)
        HeapFree(hp, 0, p);
}
CRT void *C realloc(void *p, unsigned n)
{
    if (!p)
        return malloc(n);
    if (!n) {
        free(p);
        return 0;
    }
    if (!(p = HeapReAlloc(hp, 0, p, n)))
        crt_errno = ENOMEM;
    return p;
}
CRT void *C _expand(void *p, unsigned n) { return HeapReAlloc(hp, HEAP_REALLOC_IN_PLACE_ONLY, p, n); }
CRT unsigned C _msize(void *p) { return HeapSize(hp, 0, p); }
CRT int C _heapchk(void) { return HeapValidate(hp, 0, 0) ? -2 : -4; }   /* _HEAPOK, _HEAPBADNODE */
CRT int C _heapmin(void) { HeapCompact(hp, 0); return 0; }
CRT int C _heapset(unsigned c) { (void)c; return _heapchk(); }
/* CRT ??2@YAPAXI@Z op_new
   CRT ??3@YAXPAX@Z op_delete
   CRT ?_set_new_handler@@YAP6AHI@ZP6AHI@Z@Z set_newh */
void *C op_new(unsigned n)
{
    void *p;
    while (!(p = HeapAlloc(hp, 0, n ? n : 1)) && newh && newh(n))
        ;
    return p;
}
void C op_delete(void *p) { free(p); }
NEWH C set_newh(NEWH h) { NEWH o = newh; newh = h; return o; }

/* ---- Ende ------------------------------------------------------------------------------- */
typedef void (C *VFN)(void);
static VFN *ex_fn;
static unsigned ex_n, ex_max;
static int ex_done;
CRT void C _initterm(VFN *a, VFN *e)
{
    for (; a < e; a++)
        if (*a)
            (*a)();
}
CRT int C atexit(VFN f)
{
    if (ex_n == ex_max) {
        VFN *p = realloc(ex_fn, (ex_max + 32) * sizeof(*p));
        if (!p)
            return -1;
        ex_fn = p;
        ex_max += 32;
    }
    ex_fn[ex_n++] = f;
    return 0;
}
CRT VFN C _onexit(VFN f) { return atexit(f) ? 0 : f; }
/* Liste einer DLL: *a Anfang, *e Ende */
CRT VFN C __dllonexit(VFN f, VFN **a, VFN **e)
{
    unsigned n = *e - *a;
    VFN *p;
    if (!f || !*a || !(p = realloc(*a, (n + 1) * sizeof(*p))))
        return 0;
    p[n] = f;
    *a = p;
    *e = p + n + 1;
    return f;
}
void run_exit(int full)
{
    if (ex_done)
        return;
    ex_done = 1;
    if (full)
        while (ex_n)
            if (ex_fn[--ex_n])
                ex_fn[ex_n]();
    io_exit();
}
CRT void C _cexit(void) { run_exit(1); ex_done = 0; }
CRT void C _c_exit(void) { }
CRT void C exit(int rc) { run_exit(1); ExitProcess(rc); }
CRT void C _exit(int rc) { ex_done = 1; ExitProcess(rc); }

static int say(const char *t)           /* 0 = kein Fenster: Meldung      */
{
    int (WINAPI *mb)(HWND, LPCSTR, LPCSTR, UINT);
    HMODULE u = LoadLibraryA("USER32");
    if (!(mb = (void *)GetProcAddress(u, "MessageBoxA")))
        return 0;
    return mb(0, t, _pgmptr_dll, MB_OK | MB_ICONHAND | MB_TASKMODAL);
}
CRT void C _amsg_exit(int n)
{
    char b[80];
    sprintf(b, "runtime error R6%03d", n);
    say(b);
    _exit(255);
}
CRT void C _purecall(void) { _amsg_exit(25); }
CRT void C _assert(const char *x, const char *f, unsigned l)
{
    char b[400];
    _snprintf(b, sizeof(b) - 1, "Assertion failed: %.150s, file %.150s, line %u", x, f, l);
    b[sizeof(b) - 1] = 0;
    say(b);
    abort();
}

/* ---- Signale: nur Ablage, raise ruft ---------------------------------------------------- */
typedef void (C *SIGFN)(int);
static SIGFN sigs[32];
CRT SIGFN C signal(int s, SIGFN f)
{
    SIGFN o;
    if ((unsigned)s >= 32) {
        crt_errno = EINVAL;
        return (SIGFN)-1;
    }
    o = sigs[s];
    sigs[s] = f;
    return o;
}
CRT int C raise(int s)
{
    SIGFN f;
    if ((unsigned)s >= 32)
        return -1;
    f = sigs[s];
    if (f == (SIGFN)1)                  /* SIG_IGN                        */
        return 0;
    if (!f)
        _exit(3);
    sigs[s] = 0;
    f(s);
    return 0;
}
CRT void C abort(void)
{
    say("abnormal program termination");
    raise(22);
    _exit(3);
}
/* Filter um main: Ausnahmen, fuer die es ein Signal gibt */
static void *xp;
CRT void **C __pxcptinfoptrs(void) { return &xp; }
CRT int C _XcptFilter(u32 code, EXCEPTION_POINTERS *p)
{
    int s = code == EXCEPTION_ACCESS_VIOLATION ? 11 :
            code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_PRIV_INSTRUCTION ? 4 :
            code >= EXCEPTION_FLT_DENORMAL_OPERAND && code <= EXCEPTION_FLT_UNDERFLOW ? 8 : 0;
    SIGFN f = s ? sigs[s] : 0;
    if (!f)
        return UnhandledExceptionFilter(p);
    if (f == (SIGFN)1)
        return EXCEPTION_CONTINUE_EXECUTION;
    sigs[s] = 0;
    xp = p;
    f(s);
    xp = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* ---- Argumente ---------------------------------------------------------------------------- */
/* Zerlegen wie bei Visual C++: \" ist ein Anfuehrungszeichen, "" darin auch.
   v = 0: nur zaehlen */
static int split(const char *s, char **v, char *d)
{
    int n = 0;
    for (; ; ) {
        int q = 0;
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s)
            break;
        if (v)
            v[n] = d;
        if (!n++) {                     /* Programmname: ohne Sonderregeln */
            for (; *s && (q || (*s != ' ' && *s != '\t')); s++)
                if (*s == '"')
                    q = !q;
                else
                    *d++ = *s;
        } else
            for (; *s && (q || (*s != ' ' && *s != '\t')); ) {
                int k = 0;
                while (*s == '\\')
                    k++, s++;
                if (*s == '"') {
                    int i;
                    for (i = 0; i < k / 2; i++)
                        *d++ = '\\';
                    if (k & 1)
                        *d++ = '"';
                    else if (q && s[1] == '"') {
                        *d++ = '"';
                        s++;
                    } else
                        q = !q;
                    s++;
                } else {
                    while (k--)
                        *d++ = '\\';
                    if (*s && (q || (*s != ' ' && *s != '\t')))
                        *d++ = *s++;
                }
            }
        *d++ = 0;
    }
    if (v)
        v[n] = 0;
    return n;
}
static char **expand(int *pn, char **v)
{
    char **r = 0;
    int i, n = 0, k;
    for (i = 0; i < *pn; i++) {
        WIN32_FIND_DATAA fd;
        HANDLE h = INVALID_HANDLE_VALUE;
        int dir = 0;
        if (i && (strchr(v[i], '*') || strchr(v[i], '?')))
            h = FindFirstFileA(v[i], &fd);
        for (k = 0; v[i][k]; k++)
            if (v[i][k] == '\\' || v[i][k] == '/' || v[i][k] == ':')
                dir = k + 1;
        do {
            char *s = v[i];
            if (h != INVALID_HANDLE_VALUE) {
                if (fd.cFileName[0] == '.' && (!fd.cFileName[1] || fd.cFileName[1] == '.'))
                    continue;
                if (!(s = malloc(dir + strlen(fd.cFileName) + 1)))
                    break;
                memcpy(s, v[i], dir);
                strcpy(s + dir, fd.cFileName);
            }
            r = realloc(r, (n + 2) * sizeof(*r));
            if (!r)
                _amsg_exit(8);
            r[n++] = s;
        } while (h != INVALID_HANDLE_VALUE && FindNextFileA(h, &fd));
        if (h != INVALID_HANDLE_VALUE)
            FindClose(h);
    }
    r[n] = 0;
    *pn = n;
    return r;
}
CRT void C __GetMainArgs(int *argc, char ***argv, char ***env, int wild)
{
    if (wild)
        __argv_dll = expand(&__argc_dll, __argv_dll);
    *argc = __argc_dll;
    *argv = __argv_dll;
    *env = _environ_dll;
}

/* ---- Umgebung ------------------------------------------------------------------------------ */
static int env_n;
static int env_at(const char *n, int l)
{
    int i;
    for (i = 0; i < env_n; i++)
        if (!_strnicmp(_environ_dll[i], n, l) && _environ_dll[i][l] == '=')
            return i;
    return -1;
}
CRT char *C getenv(const char *n)
{
    int l = strlen(n), i = env_at(n, l);
    return i < 0 ? 0 : _environ_dll[i] + l + 1;
}
CRT int C _putenv(const char *s)
{
    const char *e = strchr(s, '=');
    char nm[128];
    int i, l;
    if (!e || (l = e - s) >= (int)sizeof(nm))
        return -1;
    memcpy(nm, s, l);
    nm[l] = 0;
    i = env_at(nm, l);
    if (!e[1]) {
        SetEnvironmentVariableA(nm, 0);
        if (i >= 0) {
            memmove(_environ_dll + i, _environ_dll + i + 1, (env_n - i) * sizeof(char *));
            env_n--;
        }
        return 0;
    }
    if (i < 0) {
        char **p = realloc(_environ_dll, (env_n + 2) * sizeof(*p));
        if (!p)
            return -1;
        _environ_dll = p;
        i = env_n++;
        p[i + 1] = 0;
    }
    _environ_dll[i] = _strdup(s);
    return SetEnvironmentVariableA(nm, e + 1) ? 0 : -1;
}
CRT void C _searchenv(const char *f, const char *var, char *d)
{
    char *p;
    *d = 0;
    if (GetFileAttributesA(f) != 0xFFFFFFFFUL) {
        GetFullPathNameA(f, 260, d, &p);
        return;
    }
    if ((var = getenv(var)) != 0)       /* ohne die Variable nicht im PATH */
        SearchPathA(var, f, 0, 260, d, &p);
}

/* ---- stdlib -------------------------------------------------------------------------------- */
CRT void C srand(unsigned s) { per()->seed = s; }
CRT int C rand(void)
{
    struct per *p = per();
    p->seed = p->seed * 214013UL + 2531011UL;
    return p->seed >> 16 & 0x7FFF;
}
CRT int C abs(int v) { return v < 0 ? -v : v; }
CRT long C labs(long v) { return v < 0 ? -v : v; }
extern u32 rol_(u32 v, u8 n);
#pragma aux rol_ = "rol eax,cl" __parm [__eax] [__cl] __value [__eax];
CRT unsigned long C _lrotl(unsigned long v, int n) { return rol_(v, (u8)n); }
CRT unsigned long C _lrotr(unsigned long v, int n) { return rol_(v, (u8)-n); }
CRT unsigned C _rotl(unsigned v, int n) { return rol_(v, (u8)n); }
CRT unsigned C _rotr(unsigned v, int n) { return rol_(v, (u8)-n); }

typedef int (C *CMP)(const void *, const void *);
CRT void *C bsearch(const void *k, const void *a, unsigned n, unsigned w, CMP c)
{
    unsigned lo = 0, hi = n;
    while (lo < hi) {
        unsigned m = (lo + hi) >> 1;
        const char *p = (const char *)a + m * w;
        int r = c(k, p);
        if (!r)
            return (void *)p;
        if (r < 0)
            hi = m;
        else
            lo = m + 1;
    }
    return 0;
}
CRT void *C _lfind(const void *k, const void *a, unsigned *n, unsigned w, CMP c)
{
    const char *p = a;
    unsigned i;
    for (i = *n; i--; p += w)
        if (!c(k, p))
            return (void *)p;
    return 0;
}
CRT void *C _lsearch(const void *k, void *a, unsigned *n, unsigned w, CMP c)
{
    void *p = _lfind(k, a, n, w, c);
    return p ? p : memcpy((char *)a + (*n)++ * w, k, w);
}
/* Haldensortierung: ohne Rekursion und ohne schlechten Fall */
static void swp(char *a, char *b, unsigned n)
{
    for (; n >= 4; n -= 4, a += 4, b += 4) {
        u32 t = *(u32 *)a;
        *(u32 *)a = *(u32 *)b;
        *(u32 *)b = t;
    }
    while (n--) {
        char t = *a;
        *a++ = *b;
        *b++ = t;
    }
}
CRT void C qsort(void *base, unsigned n, unsigned w, CMP c)
{
    char *a = base;
    unsigned s, e, r, k;
    if (n < 2)
        return;
    for (s = n / 2, e = n; ; ) {
        if (s)
            s--;
        else {
            if (!--e)
                break;
            swp(a, a + e * w, w);
        }
        for (r = s; (k = 2 * r + 1) < e; r = k) {
            if (k + 1 < e && c(a + k * w, a + (k + 1) * w) < 0)
                k++;
            if (c(a + r * w, a + k * w) >= 0)
                break;
            swp(a + r * w, a + k * w, w);
        }
    }
}

/* ---- Bereiche (locale): nur "C" ---------------------------------------------------------------- */
CRT char *C setlocale(int cat, const char *l)
{
    (void)cat;
    return !l || !*l || !strcmp(l, "C") ? "C" : 0;
}
CRT void *C localeconv(void)
{
    static char *lc[12];
    int i;
    lc[0] = ".";
    for (i = 1; i < 10; i++)
        lc[i] = "";
    memset(lc + 10, 127, 8);
    return lc;
}

/* ---- Programme, Rest ------------------------------------------------------------------------- */
/* mode 0 warten, 1 und 3 nicht warten, 2 ersetzen, 4 ohne Griff */
static int spawn(int mode, const char *f, const char *const *v, int path)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char cmd[512], b[260], *fp;
    DWORD rc = 0;
    int i, n;
    if (path && SearchPathA(0, f, ".EXE", sizeof(b), b, &fp))
        f = b;
    cmd[sizeof(cmd) - 1] = 0;           /* passt es genau, fehlt die 0    */
    n = _snprintf(cmd, sizeof(cmd) - 1, "%s", f);
    for (i = 1; n >= 0 && v[0] && v[i]; i++) {
        int k = _snprintf(cmd + n, sizeof(cmd) - 1 - n, " %s", v[i]);
        n = k < 0 ? -1 : n + k;
    }
    if (n < 0) {
        crt_errno = E2BIG;
        return -1;
    }
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessA(0, cmd, 0, 0, FALSE, 0, 0, 0, &si, &pi))
        return oserr();
    CloseHandle(pi.hThread);
    if (mode == 1 || mode == 3)
        return (int)pi.hProcess;
    if (mode == 4) {
        CloseHandle(pi.hProcess);
        return 0;
    }
    if (mode == 2)
        exit(0);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &rc);
    CloseHandle(pi.hProcess);
    return rc;
}
CRT int C _spawnv(int m, const char *f, const char *const *v) { return spawn(m, f, v, 0); }
CRT int C _spawnvp(int m, const char *f, const char *const *v) { return spawn(m, f, v, 1); }
CRT int C _spawnve(int m, const char *f, const char *const *v, const char *const *e) { (void)e; return spawn(m, f, v, 0); }
CRT int C _spawnl(int m, const char *f, const char *a, ...) { return spawn(m, f, &a, 0); }
CRT int C _spawnlp(int m, const char *f, const char *a, ...) { return spawn(m, f, &a, 1); }
CRT int C _execv(const char *f, const char *const *v) { return spawn(2, f, v, 0); }
CRT int C _execvp(const char *f, const char *const *v) { return spawn(2, f, v, 1); }
CRT int C _execl(const char *f, const char *a, ...) { return spawn(2, f, &a, 0); }
CRT int C _execlp(const char *f, const char *a, ...) { return spawn(2, f, &a, 1); }
CRT int C system(const char *c)
{
    const char *v[4], *sh = getenv("COMSPEC");
    if (!c)
        return sh != 0;
    v[0] = "cmd";
    v[1] = "/c";
    v[2] = c;
    v[3] = 0;
    return spawn(0, sh ? sh : "CMD.EXE", v, 1);
}
CRT int C _cwait(int *st, int h, int act)
{
    DWORD rc;
    (void)act;
    if (WaitForSingleObject((HANDLE)h, INFINITE) || !GetExitCodeProcess((HANDLE)h, &rc)) {
        crt_errno = ECHILD;
        return -1;
    }
    CloseHandle((HANDLE)h);
    if (st)
        *st = rc;
    return h;
}
struct thr_arg {
    void (C *f)(void *);
    void *a;
    HANDLE h;
};
static DWORD hthr;                      /* TLS: Griff, den _endthread schliesst */
CRT void C _endthread(void)
{
    HANDLE h = TlsGetValue(hthr);
    if (h)
        CloseHandle(h);
    ExitThread(0);
}
static DWORD WINAPI thr_go(LPVOID p)
{
    struct thr_arg a = *(struct thr_arg *)p;
    free(p);
    TlsSetValue(hthr, a.h);
    a.f(a.a);
    _endthread();
    return 0;
}
CRT u32 C _beginthread(void (C *f)(void *), unsigned st, void *a)
{
    struct thr_arg *p = malloc(sizeof(*p));
    HANDLE h = 0;
    DWORD id;
    if (p) {
        p->f = f;
        p->a = a;
        if ((h = CreateThread(0, st, thr_go, p, CREATE_SUSPENDED, &id)) != 0) {
            p->h = h;
            ResumeThread(h);
            return (u32)h;
        }
        free(p);
    }
    crt_errno = EAGAIN;
    return (u32)-1;
}
CRT int C _getpid(void) { return GetCurrentProcessId(); }
CRT void C _sleep(u32 ms) { Sleep(ms ? ms : 1); }
CRT void C _beep(unsigned f, unsigned ms) { Beep(f, ms); }
CRT void C _seterrormode(int m) { SetErrorMode(m); }
CRT int C _loaddll(const char *n) { return (int)LoadLibraryA(n); }
CRT int C _unloaddll(int h) { return FreeLibrary((HMODULE)h) ? 0 : GetLastError(); }
CRT void *C _getdllprocaddr(int h, const char *n, int o)
{
    return (void *)GetProcAddress((HMODULE)h, n ? n : (LPCSTR)(o & 0xFFFF));
}
static int fpe;
CRT int *C __fpecode(void) { return &fpe; }
CRT int C _matherr(void *e) { (void)e; return 0; }

CRTD const char *_sys_errlist[] = {
    "No error", "Operation not permitted", "No such file or directory", "No such process",
    "Interrupted function call", "Input/output error", "No such device or address", "Arg list too long",
    "Exec format error", "Bad file descriptor", "No child processes", "Resource temporarily unavailable",
    "Not enough space", "Permission denied", "Bad address", "Unknown error", "Resource device",
    "File exists", "Improper link", "No such device", "Not a directory", "Is a directory",
    "Invalid argument", "Too many open files in system", "Too many open files",
    "Inappropriate I/O control operation", "Unknown error", "File too large", "No space left on device",
    "Invalid seek", "Read-only file system", "Too many links", "Broken pipe", "Domain error",
    "Result too large", "Unknown error", "Resource deadlock avoided", "Unknown error",
    "Filename too long", "No locks available", "Function not implemented", "Directory not empty",
    "Illegal byte sequence", "Unknown error"
};
#define NERR 43
CRTD int _sys_nerr_dll = NERR;
CRT char *C strerror(int n) { return (char *)_sys_errlist[(unsigned)n < NERR ? n : NERR]; }
CRT char *C _strerror(const char *s)
{
    static char b[160];
    b[0] = 0;
    if (s && *s)
        _snprintf(b, 100, "%.90s: ", s);
    strcat(b, strerror(crt_errno));
    return strcat(b, "\n");
}
CRT void C perror(const char *s)
{
    if (s && *s) {
        _write(2, s, strlen(s));
        _write(2, ": ", 2);
    }
    s = strerror(crt_errno);
    _write(2, s, strlen(s));
    _write(2, "\n", 1);
}

/* ---- Start -------------------------------------------------------------------------------------- */
void std_init(void)
{
    static char name[260];
    OSVERSIONINFOA v;
    char *e, *p;
    int n = 0;
    hp = GetProcessHeap();
    v.dwOSVersionInfoSize = sizeof(v);
    GetVersionExA(&v);
    _osver_dll = v.dwBuildNumber & 0xFFFF;
    _winmajor_dll = _osmajor_dll = v.dwMajorVersion;
    _winminor_dll = _osminor_dll = v.dwMinorVersion;
    _winver_dll = _osversion_dll = _winmajor_dll << 8 | _winminor_dll;
    GetModuleFileNameA(0, name, sizeof(name));
    _pgmptr_dll = name;
    _acmdln_dll = _strdup(GetCommandLineA());
    __argc_dll = split(_acmdln_dll, 0, p = malloc(strlen(_acmdln_dll) + 2));
    __argv_dll = malloc((__argc_dll + 1) * sizeof(char *));
    split(_acmdln_dll, __argv_dll, p);
    e = GetEnvironmentStringsA();
    for (p = e; *p; p += strlen(p) + 1)
        n++;
    _environ_dll = malloc((n + 1) * sizeof(char *));
    for (p = e, env_n = 0; *p; p += strlen(p) + 1)
        if (*p != '=')
            _environ_dll[env_n++] = _strdup(p);
    _environ_dll[env_n] = 0;
    FreeEnvironmentStringsA(e);
}
BOOL WINAPI CrtMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)h; (void)r;
    if (why == DLL_PROCESS_ATTACH) {
        _fpreset();
        str_init();
        tid0 = GetCurrentThreadId();
        tls = TlsAlloc();
        hthr = TlsAlloc();
        std_init();
        io_init();
    } else if (why == DLL_THREAD_DETACH) {
        HeapFree(GetProcessHeap(), 0, TlsGetValue(tls));
    } else if (why == DLL_PROCESS_DETACH)
        run_exit(0);
    return TRUE;
}
