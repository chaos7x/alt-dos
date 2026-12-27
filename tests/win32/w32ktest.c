/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Stufe W1 (docs/WIN32S.md): KERNEL32, PE-Lader, Ausnahmen, TLS.
 * Mit der C-Laufzeit von Open Watcom gebunden. Schreibt W32KTEST.LOG ins
 * aktuelle Verzeichnis, eine Zeile je Ergebnis; tests/win32/soll.txt ist
 * dieselbe Datei aus Wine 9.0 (vergleich.py). Zeilen mit # davor haengen vom System ab.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <excpt.h>
#include <setjmp.h>

static FILE *lg;
static void out(const char *n, long v) { fprintf(lg, "%s = %ld\n", n, v); fflush(lg); }
static void outx(const char *n, DWORD v) { fprintf(lg, "%s = %08lX\n", n, v); fflush(lg); }
static void outs(const char *n, const char *s) { fprintf(lg, "%s = [%s]\n", n, s ? s : "(0)"); fflush(lg); }

/* ---- Ausnahmen ------------------------------------------------------------- */
static volatile int null_;
static volatile DWORD x_code, x_n, x_i0, x_i1;
static int filter(EXCEPTION_POINTERS *p, int r)
{
    x_code = p->ExceptionRecord->ExceptionCode;
    x_n = p->ExceptionRecord->NumberParameters;
    x_i0 = p->ExceptionRecord->ExceptionInformation[0];
    x_i1 = p->ExceptionRecord->ExceptionInformation[1];
    return r;
}
static void xout(const char *n)
{
    char b[80];
    sprintf(b, "%s.code", n);
    outx(b, x_code);
    sprintf(b, "%s.info", n);
    fprintf(lg, "%s%s = %lu %lu %08lX\n", x_code == EXCEPTION_BREAKPOINT ? "# " : "", b, x_n, x_n ? x_i0 : 0, x_n > 1 ? x_i1 : 0);
    x_code = 0;                         /* int3: # - je nach System       */
}
static char spur[200];
static void tr(const char *s) { strcat(spur, s); strcat(spur, " "); }

static int tief(int n)                  /* frisst Stapel                  */
{
    volatile char b[1000];
    b[0] = (char)n;
    return tief(n + 1) + b[0];
}
static int schritt(int n)               /* 300 KB, geht                   */
{
    volatile char b[3000];
    b[0] = (char)n;
    b[2999] = 1;
    return n ? schritt(n - 1) + b[2999] : 0;
}
static void innen(void)
{
    __try {
        tr("a");
        RaiseException(0xE0001234, 0, 0, 0);
        tr("nie");
    } __finally {
        tr("b");
    }
}
static int weiter_filter(EXCEPTION_POINTERS *p, int *q)
{
    if (p->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
        return EXCEPTION_CONTINUE_SEARCH;
    VirtualAlloc(q, 4, MEM_COMMIT, PAGE_READWRITE);
    return EXCEPTION_CONTINUE_EXECUTION;
}
static LRESULT CALLBACK wproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER + 1) {
        if (w)
            return SendMessage(h, WM_USER + 1, w - 1, l);
        RaiseException(0xE0000077, 0, 0, 0);
    }
    if (m == WM_USER + 2)
        return w + l;
    return DefWindowProc(h, m, w, l);
}
static void voll(void)                  /* eigene Funktion: ESP bleibt nach
                                           dem Handler unten (wcc386)     */
{
    volatile int z;
    __try {
        z = tief(0);
    } __except (filter(GetExceptionInformation(), EXCEPTION_EXECUTE_HANDLER)) {
        outx("stapel.voll", x_code);
    }
}
static int sende(HWND h, int i)
{
    volatile int r = 0;
    __try {
        SendMessage(h, WM_USER + 1, i & 3, 0);
    } __except (GetExceptionCode() == 0xE0000077) {
        r = 1;
    }
    return r;
}
static void eins(void)
{
    __try {
        RaiseException(0xE0000001, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        tr("eins");
    }
}
/* Behandler von Hand: Delphi raeumt den Stapel selbst ab (stdcall) und
   kehrt mit anderem ESP zurueck als ein C-Behandler */
static volatile int h_n;
static LONG __stdcall h_std(EXCEPTION_RECORD *r, void *f, CONTEXT *c, void *d)
{
    (void)f; (void)c; (void)d;
    if (r->ExceptionCode != 0xE0000077)
        return 1;                       /* ExceptionContinueSearch        */
    h_n++;
    return 0;                           /* ExceptionContinueExecution     */
}
extern DWORD fs_get(void);
#pragma aux fs_get = "mov eax, fs:[0]" value [eax]
extern void fs_set(void *);
#pragma aux fs_set = "mov fs:[0], eax" parm [eax]
static int von_hand(void)
{
    struct { DWORD vor; void *fn; } r;
    r.vor = fs_get();
    r.fn = (void *)h_std;
    fs_set(&r);
    RaiseException(0xE0000077, 0, 0, 0);
    RaiseException(0xE0000077, 0, 0, 0);
    fs_set((void *)r.vor);
    return h_n;
}
static void t_seh(HINSTANCE inst)
{
    static const char *nm[] = { "seh.lesen0", "seh.schreiben0", "seh.div0", "seh.int3", "seh.priv", "seh.raise" };
    int i, k, *q;
    volatile int z = 0;
    DWORD a[3];
    HWND h;
    WNDCLASS wc;
    jmp_buf jb;
    for (i = 0; i < 6; i++) {
        __try {
            switch (i) {
            case 0: z = *(volatile int *)(null_ + 0x10); break;
            case 1: *(volatile int *)(null_ + 0x24) = 1; break;
            case 2: z = 5 / null_; break;
            case 3: DebugBreak(); break;
            case 4: _asm { hlt } break;
            case 5: a[0] = 7; a[1] = 8; RaiseException(0xC0FFEE01, 0, 2, a); break;
            }
        } __except (filter(GetExceptionInformation(), EXCEPTION_EXECUTE_HANDLER)) {
            xout(nm[i]);
        }
    }
    out("seh.stdcall", von_hand());
    /* Reihenfolge: Filter, dann __finally, dann __except */
    spur[0] = 0;
    __try {
        __try {
            innen();
        } __finally {
            tr("c");
        }
    } __except (tr("filter"), EXCEPTION_EXECUTE_HANDLER) {
        tr("d");
    }
    outs("seh.folge", spur);
    /* zwei nacheinander (eine Ausnahme im __except-Zweig selbst ruft mit
       wcc386 denselben Handler immer wieder, auch unter Wine) */
    spur[0] = 0;
    __try {
        eins();
        RaiseException(0xE0000002, 0, 0, 0);
    } __except (GetExceptionCode() == 0xE0000002 ? 1 : 0) {
        tr("zwei");
    }
    outs("seh.innen", spur);
    /* nach dem Filter weitermachen */
    q = VirtualAlloc(0, 0x10000, MEM_RESERVE, PAGE_READWRITE);
    __try {
        q[3] = 99;
        out("seh.weiter", q[3]);
    } __except (weiter_filter(GetExceptionInformation(), q)) {
        out("seh.weiter", -1);
    }
    VirtualFree(q, 0, MEM_RELEASE);
    /* Stapel */
    out("stapel.300k", schritt(100));
    voll();
    out("stapel.danach", schritt(50));
    /* ueber eine Fensterprozedur (16 Bit) hinweg */
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wproc;
    wc.hInstance = inst;
    wc.lpszClassName = "W32KTest";
    RegisterClass(&wc);
    h = CreateWindow("W32KTest", "W32KTEST", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, 0, 0, inst, 0);
    out("fenster", h != 0);
    for (i = z = k = 0; i < 2000; i++) {
        z += sende(h, i);
        if (SendMessage(h, WM_USER + 2, i, 1) != i + 1)
            k++;
    }
    out("fenster.ausnahmen", z);
    out("fenster.falsch", k);
    for (i = 0; i < 50; i++)
        if (setjmp(jb) == 0)
            longjmp(jb, 1);
    out("longjmp", i);
    DestroyWindow(h);
}

/* ---- Speicher ---------------------------------------------------------------- */
static DWORD rnd = 1;
static DWORD zufall(void) { return (rnd = rnd * 1103515245UL + 12345) >> 8; }
static void t_mem(void)
{
    static BYTE *p[200];
    static DWORD n[200];
    HANDLE hp;
    HGLOBAL g;
    MEMORY_BASIC_INFORMATION m;
    MEMORYSTATUS ms;
    BYTE *a, *b;
    DWORD i, k, j, old;
    long bad = 0;
    for (hp = GetProcessHeap(), j = 0; j < 2; j++, hp = HeapCreate(0, 0, 0)) {
        for (i = 0; i < 20000; i++) {
            k = zufall() % 200;
            if (p[k]) {
                for (old = 0; old < n[k]; old += 1 + n[k] / 16)
                    bad += p[k][old] != (BYTE)k;
                bad += HeapSize(hp, 0, p[k]) != n[k];
                if (zufall() & 1) {
                    old = n[k];
                    n[k] = zufall() % 3000;
                    p[k] = HeapReAlloc(hp, 0, p[k], n[k]);
                    if (n[k] < old)
                        old = n[k];
                    if (old)
                        bad += p[k][old - 1] != (BYTE)k;
                    memset(p[k], k, n[k]);
                    continue;
                }
                HeapFree(hp, 0, p[k]);
                p[k] = 0;
            } else {
                n[k] = zufall() % 2000;
                p[k] = HeapAlloc(hp, 0, n[k]);
                memset(p[k], k, n[k]);
            }
        }
        out("heap.fehler", bad);
        out("heap.pruefen", HeapValidate(hp, 0, 0));
        for (k = 0; k < 200; k++)
            if (p[k])
                HeapFree(hp, 0, p[k]), p[k] = 0;
        a = HeapAlloc(hp, HEAP_ZERO_MEMORY, 1500000);
        for (i = bad = 0; i < 1500000; i += 4096)
            bad += a[i];
        out("heap.gross", a ? bad : -1);
        a[1499999] = 1;
        out("heap.gross.frei", HeapFree(hp, 0, a));
        out("heap.pruefen", HeapValidate(hp, 0, 0));
        if (j)
            out("heap.weg", HeapDestroy(hp));
    }
    a = VirtualAlloc(0, 100000, MEM_RESERVE, PAGE_READWRITE);
    out("va.vormerken", a && !((DWORD)a & 0xFFFF));
    b = VirtualAlloc(a + 5000, 100, MEM_COMMIT, PAGE_READWRITE);
    out("va.belegen", b - a);
    b[4095] = 7;
    VirtualQuery(a + 4096, &m, sizeof(m));
    out("va.query.base", (BYTE *)m.BaseAddress - a);
    out("va.query.alloc", (BYTE *)m.AllocationBase - a);
    outx("va.query.state", m.State);
    outx("va.query.prot", m.Protect);
    out("va.query.len", m.RegionSize);
    VirtualQuery(a + 8192, &m, sizeof(m));
    outx("va.query2.state", m.State);
    out("va.query2.len", m.RegionSize);
    out("va.badread", IsBadReadPtr(a, 1));
    out("va.badread2", IsBadReadPtr(b, 4096));
    out("va.badwrite", IsBadWritePtr(b, 4097));
    out("va.schutz", VirtualProtect(b, 4096, PAGE_READONLY, &old));
    outx("va.alt", old);
    out("va.lesen", b[4095]);
    __try {
        b[0] = 1;
        out("va.schreiben", 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outx("va.schreiben", GetExceptionCode());
    }
    VirtualProtect(b, 4096, PAGE_NOACCESS, &old);
    __try {
        out("va.noaccess", b[0]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outx("va.noaccess", GetExceptionCode());
    }
    VirtualProtect(b, 4096, PAGE_READWRITE, &old);
    b[1] = 3;
    out("va.wieder", b[4095] + b[1]);
    out("va.decommit", VirtualFree(b, 4096, MEM_DECOMMIT));
    b = VirtualAlloc(b, 4096, MEM_COMMIT, PAGE_READWRITE);
    out("va.genullt", b[4095]);
    out("va.falschfrei", VirtualFree(a, 100, MEM_RELEASE));
    out("va.falschfrei.err", GetLastError());
    out("va.frei", VirtualFree(a, 0, MEM_RELEASE));

    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 100);
    a = GlobalLock(g);
    out("ga.null", a[99]);
    out("ga.size", GlobalSize(g));
    out("ga.flags", GlobalFlags(g));
    out("ga.handle", GlobalHandle(a) == g);
    strcpy((char *)a, "hallo");
    out("ga.unlock", GlobalUnlock(g));
    out("ga.unlock.err", GetLastError());
    g = GlobalReAlloc(g, 50000, GMEM_MOVEABLE | GMEM_ZEROINIT);
    a = GlobalLock(g);
    outs("ga.realloc", (char *)a);
    out("ga.realloc.null", a[49999]);
    GlobalUnlock(g);
    out("ga.free", GlobalFree(g) == 0);
    g = GlobalAlloc(GPTR, 10);
    out("ga.fest", GlobalLock(g) == (LPVOID)g);
    out("ga.fest.free", GlobalFree(g) == 0);
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
    fprintf(lg, "# RAM %lu KB, frei %lu KB, virtuell %lu KB, Last %lu\n", ms.dwTotalPhys >> 10,
            ms.dwAvailPhys >> 10, ms.dwAvailVirtual >> 10, ms.dwMemoryLoad);
}

/* ---- Lader, TLS, Ressourcen ----------------------------------------------------- */
static LONG gemeldet(DWORD w) { fprintf(lg, "dll.ende = %lu\n", w); fflush(lg); return 0; }
static void t_ldr(HINSTANCE inst)
{
    HMODULE m, n;
    int (WINAPI *w)(void);
    int (WINAPI *add)(int, int);
    void (WINAPI *mel)(LONG (*)(DWORD));
    HRSRC r;
    char b[260], *q;
    DWORD i, k, t[70];
    out("inst", (long)(inst == GetModuleHandle(0)));
    m = LoadLibrary("W32KDLL");
    out("dll.da", m != 0);
    out("dll.verschoben", m != inst);
    w = (void *)GetProcAddress(m, "DllWert");
    add = (void *)GetProcAddress(m, (LPCSTR)7);
    mel = (void *)GetProcAddress(m, "DllMelder");
    out("dll.wert", w ? w() : -1);
    out("dll.add", add ? add(3, 4) : -1);
    if (mel)
        mel(gemeldet);
    n = LoadLibrary("w32kdll.dll");
    out("dll.zweimal", m == n);
    FreeLibrary(n);
    out("dll.wert2", w ? w() : -1);
    FreeLibrary(m);
    out("dll.weg", GetModuleHandle("W32KDLL") == 0);
    out("dll.fehlt", LoadLibrary("GIBTSNIC.DLL") == 0);
    out("dll.fehlt.err", GetLastError());
    out("proc.fehlt", GetProcAddress(GetModuleHandle("KERNEL32"), "GibtsNicht") == 0);
    out("proc.fehlt.err", GetLastError());
    out("proc.k32", GetProcAddress(GetModuleHandle("kernel32.dll"), "GetTickCount") != 0);
    GetModuleFileName(0, b, sizeof(b));
    q = strrchr(b, '\\');
    outs("name", q ? strupr(q + 1) : b);
    for (i = 0; i < 40; i++) {
        t[i] = TlsAlloc();
        TlsSetValue(t[i], (LPVOID)(i * 3));
    }
    for (i = k = 0; i < 40; i++) {
        k += TlsGetValue(t[i]) == (LPVOID)(i * 3);
        TlsFree(t[i]);
    }
    out("tls", k);
    out("tls.falsch", TlsSetValue(5000, 0));
    r = FindResource(0, "TEXT1", RT_RCDATA);
    out("res", r != 0);
    if (r) {
        out("res.len", SizeofResource(0, r));
        q = LockResource(LoadResource(0, r));
        memcpy(b, q, 5);
        b[5] = 0;
        outs("res.text", b);
    }
    out("res.nummer", FindResource(0, MAKEINTRESOURCE(42), RT_RCDATA) != 0);
    out("res.#", FindResource(0, "#42", "#10") != 0);
    out("res.fehlt", FindResource(0, "NIX", RT_RCDATA) != 0);
    out("res.fehlt.err", GetLastError());
}

/* ---- Dateien ---------------------------------------------------------------------- */
/* lange Namen (Stufe C2): anlegen, suchen, 8.3-Name, umbenennen, Zeit */
static void lange_namen(void)
{
    static const char ln[] = "Langer Name mit Umlaut \xE4\xF6\xFC.Dokument";
    char b[MAX_PATH], c[MAX_PATH], *q;
    WIN32_FIND_DATA fd;
    FILETIME ft, f2;
    HANDLE h;
    DWORD n, m, fl;
    int i;
    out("lang.dir", CreateDirectory("Ein langes Verzeichnis", 0));
    out("lang.dir2", CreateDirectory("ein LANGES verzeichnis", 0));
    out("lang.dir2.err", GetLastError());
    out("lang.cd", SetCurrentDirectory("Ein langes Verzeichnis"));
    n = GetCurrentDirectory(sizeof(b), b);
    out("lang.cwd", n == strlen(b) && !strcmp(strrchr(b, '\\'), "\\Ein langes Verzeichnis"));
    h = CreateFile(ln, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
    out("lang.neu", h != INVALID_HANDLE_VALUE);
    out("lang.schreib", WriteFile(h, "0123456789", 10, &n, 0));
    ft.dwLowDateTime = 0x3B5F6000; ft.dwHighDateTime = 0x01B9A3C5;
    out("lang.zeit", SetFileTime(h, 0, 0, &ft));
    out("lang.zeit.l", GetFileTime(h, 0, 0, &f2));
    CloseHandle(h);
    h = CreateFile(ln, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    GetFileTime(h, 0, 0, &f2);
    CloseHandle(h);
    FileTimeToDosDateTime(&ft, (LPWORD)&n, (LPWORD)&m);
    FileTimeToDosDateTime(&f2, (LPWORD)&fl, (LPWORD)&i);
    out("lang.zeit.gleich", LOWORD(n) == LOWORD(fl) && LOWORD(m) == LOWORD(i));
    h = CreateFile(ln, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
    out("lang.neu2", h != INVALID_HANDLE_VALUE);
    out("lang.neu2.err", GetLastError());
    out("lang.attr", GetFileAttributes("LANGER name MIT umlaut \xC4\xD6\xDC.dokument") != 0xFFFFFFFF);
    h = FindFirstFile("*.Dokument", &fd);
    out("lang.find", h != INVALID_HANDLE_VALUE);
    out("lang.find.name", !strcmp(fd.cFileName, ln));
    out("lang.find.kurz", fd.cAlternateFileName[0] && strlen(fd.cAlternateFileName) <= 12);
    out("lang.find.groesse", fd.nFileSizeLow);
    FindClose(h);
    strcpy(c, fd.cAlternateFileName);
    out("lang.kurz.attr", GetFileAttributes(c) != 0xFFFFFFFF);
    out("lang.kurz", GetShortPathName(ln, b, sizeof(b)) == strlen(c) && !lstrcmpi(b, c));
    out("lang.kurz.fehlt", GetShortPathName("Gibt es hier nicht.txt", b, sizeof(b)));
    out("lang.kurz.err", GetLastError());
    n = GetFullPathName(ln, sizeof(b), b, &q);
    out("lang.voll", n == strlen(b) && !strcmp(q, ln));
    n = GetShortPathName(b, c, sizeof(c));
    out("lang.voll.kurz", n && !strchr(c, ' ') && GetFileAttributes(c) != 0xFFFFFFFF);
    out("lang.ren", MoveFile(ln, "Neuer langer Name.txt"));
    out("lang.ren.alt", GetFileAttributes(ln));
    out("lang.ren.gross", MoveFile("Neuer langer Name.txt", "neuer LANGER name.TXT"));
    h = FindFirstFile("*", &fd);
    for (n = m = 0; h != INVALID_HANDLE_VALUE; ) {
        n++;
        m |= !strcmp(fd.cFileName, "neuer LANGER name.TXT");
        if (!FindNextFile(h, &fd))
            break;
    }
    FindClose(h);
    out("lang.ren.name", m);
    out("lang.anzahl", n);
    /* loeschen waehrend der Suche */
    for (i = 0; i < 5; i++) {
        wsprintf(b, "Probe Nummer %d.lange", i);
        CloseHandle(CreateFile(b, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
    }
    h = FindFirstFile("*.lange", &fd);
    for (n = 0; h != INVALID_HANDLE_VALUE; ) {
        n += DeleteFile(fd.cFileName);
        if (!FindNextFile(h, &fd))
            break;
    }
    FindClose(h);
    out("lang.loesch", n);
    CloseHandle(CreateFile("Zweite Datei.txt", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
    out("lang.ex0", MoveFileEx("neuer LANGER name.TXT", "Zweite Datei.txt", 0));
    out("lang.ex0.err", GetLastError());
    out("lang.ex1", MoveFileEx("neuer LANGER name.TXT", "Zweite Datei.txt", MOVEFILE_REPLACE_EXISTING));
    h = FindFirstFile("zweite datei.TXT", &fd);
    out("lang.ex1.groesse", h != INVALID_HANDLE_VALUE ? fd.nFileSizeLow : 0xFFFFFFFF);
    FindClose(h);
    out("lang.such", SearchPath(".", "Zweite Datei", ".txt", sizeof(b), b, &q) == strlen(b) && !lstrcmpi(q, "Zweite Datei.txt"));
    out("lang.del", DeleteFile("Zweite Datei.txt"));
    SetCurrentDirectory("..");
    out("lang.rd", RemoveDirectory("Ein langes Verzeichnis"));
    out("lang.pfad", CreateFile("Kein Verzeichnis hier\\x.txt", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0) == INVALID_HANDLE_VALUE);
    out("lang.pfad.err", GetLastError());
    out("lang.pfad.find", FindFirstFile("Kein Verzeichnis hier\\*.*", &fd) == INVALID_HANDLE_VALUE);
    out("lang.pfad.find.err", GetLastError());
    out("lang.vol", GetVolumeInformation(0, b, sizeof(b), &n, &m, &fl, c, sizeof(c)));
    out("lang.vol.len", m);
    out("lang.vol.fl", (fl & FS_CASE_IS_PRESERVED) != 0);
}

static void t_file(void)
{
    HANDLE h, h2, mp;
    DWORD n, i, k, f;
    char b[300], c[300], *q;
    static BYTE big[50000];
    WIN32_FIND_DATA fd;
    SYSTEMTIME st, st2;
    FILETIME ft, ft2;
    WORD d, t;
    OFSTRUCT of;
    HFILE hf;
    RemoveDirectory("KT1");
    out("mkdir", CreateDirectory("KT1", 0));
    out("mkdir2", CreateDirectory("KT1", 0));
    out("mkdir2.err", GetLastError());
    out("cd", SetCurrentDirectory("KT1"));
    GetCurrentDirectory(sizeof(b), b);
    outs("cwd", strrchr(b, '\\'));
    h = CreateFile("A.DAT", GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
    out("neu", h != INVALID_HANDLE_VALUE);
    for (i = 0; i < sizeof(big); i++)
        big[i] = (BYTE)(i * 7);
    out("schreiben", WriteFile(h, big, sizeof(big), &n, 0));
    out("schreiben.n", n);
    out("size", GetFileSize(h, 0));
    out("seek", SetFilePointer(h, -10, 0, FILE_END));
    out("seek.neg", SetFilePointer(h, -10, 0, FILE_BEGIN));
    out("seek.neg.err", GetLastError());
    memset(big, 0, sizeof(big));
    out("lesen", ReadFile(h, big, 100, &n, 0));
    out("lesen.n", n);
    SetFilePointer(h, 0, 0, FILE_BEGIN);
    ReadFile(h, big, sizeof(big), &n, 0);
    for (i = k = 0; i < n; i++)
        k += big[i] != (BYTE)(i * 7);
    out("lesen.fehler", k);
    out("lesen.eof", ReadFile(h, big, 10, &n, 0));
    out("lesen.eof.n", n);
    SetFilePointer(h, 1234, 0, FILE_BEGIN);
    out("kuerzen", SetEndOfFile(h));
    out("size2", GetFileSize(h, 0));
    out("type", GetFileType(h));
    out("dup", DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &h2, 0, 0, DUPLICATE_SAME_ACCESS));
    CloseHandle(h);
    out("dup.size", GetFileSize(h2, 0));
    CloseHandle(h2);
    out("close2", CloseHandle(h2));
    out("close2.err", GetLastError());
    h = CreateFile("A.DAT", GENERIC_READ, 0, 0, CREATE_NEW, 0, 0);
    out("neu2", h != INVALID_HANDLE_VALUE);
    out("neu2.err", GetLastError());
    h = CreateFile("FEHLT.DAT", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    out("fehlt.err", GetLastError());
    h = CreateFile("GIBTS\\FEHLT.DAT", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    out("fehlt2.err", GetLastError());
    out("copy", CopyFile("A.DAT", "B.DAT", TRUE));
    out("copy2", CopyFile("A.DAT", "B.DAT", TRUE));
    out("copy2.err", GetLastError());
    out("move", MoveFile("B.DAT", "C.TXT"));
    out("attr", GetFileAttributes("C.TXT") & 0x17);
    out("attr.set", SetFileAttributes("C.TXT", FILE_ATTRIBUTE_READONLY));
    out("attr2", GetFileAttributes("C.TXT") & 0x17);
    out("del.ro", DeleteFile("C.TXT"));
    out("del.ro.err", GetLastError());
    SetFileAttributes("C.TXT", FILE_ATTRIBUTE_NORMAL);
    out("attr.fehlt", GetFileAttributes("NIX"));
    out("attr.dir", GetFileAttributes(".") & 0x10);
    h = FindFirstFile("*.*", &fd);
    for (n = k = f = 0; h != INVALID_HANDLE_VALUE; ) {
        n++;
        if (fd.dwFileAttributes & 0x10)
            f++;
        else
            k += fd.nFileSizeLow;
        if (!FindNextFile(h, &fd))
            break;
    }
    out("find.n", n);
    out("find.dirs", f);
    out("find.bytes", k);
    out("find.err", GetLastError());
    out("find.close", FindClose(h));
    h = FindFirstFile("*.XYZ", &fd);
    out("find.nix", h == INVALID_HANDLE_VALUE);
    out("find.nix.err", GetLastError());
    lange_namen();
    /* Zeit */
    memset(&st, 0, sizeof(st));
    st.wYear = 1994; st.wMonth = 2; st.wDay = 28; st.wHour = 23; st.wMinute = 59; st.wSecond = 58;
    out("st2ft", SystemTimeToFileTime(&st, &ft));
    outx("st2ft.h", ft.dwHighDateTime);
    outx("st2ft.l", ft.dwLowDateTime);
    out("ft2st", FileTimeToSystemTime(&ft, &st2));
    out("ft2st.tag", st2.wDayOfWeek);
    out("ft2st.gleich", st2.wYear == 1994 && st2.wMonth == 2 && st2.wDay == 28 && st2.wSecond == 58);
    ft.dwLowDateTime = 0x12345678; ft.dwHighDateTime = 0x01D94321;
    FileTimeToSystemTime(&ft, &st2);
    fprintf(lg, "ft2st.neu = %u-%u-%u %u:%u:%u.%u %u\n", st2.wYear, st2.wMonth, st2.wDay, st2.wHour,
            st2.wMinute, st2.wSecond, st2.wMilliseconds, st2.wDayOfWeek);
    st.wMonth = 13;
    out("st2ft.falsch", SystemTimeToFileTime(&st, &ft2));
    st.wMonth = 2;
    SystemTimeToFileTime(&st, &ft);
    out("dosdate", FileTimeToDosDateTime(&ft, &d, &t));
    outx("dosdate.wert", (DWORD)d << 16 | t);
    h = CreateFile("C.TXT", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    out("ftime.set", SetFileTime(h, 0, 0, &ft));
    out("ftime.get", GetFileTime(h, 0, 0, &ft2));
    out("ftime.gleich", CompareFileTime(&ft, &ft2));
    /* Datei im Speicher */
    mp = CreateFileMapping(h, 0, PAGE_READWRITE, 0, 0, 0);
    out("map", mp != 0);
    q = MapViewOfFile(mp, FILE_MAP_WRITE, 0, 0, 0);
    out("map.da", q != 0);
    if (q) {
        out("map.wert", (BYTE)q[100]);
        memcpy(q, "MAPPE", 5);
        out("map.weg", UnmapViewOfFile(q));
    }
    CloseHandle(mp);
    SetFilePointer(h, 0, 0, FILE_BEGIN);
    memset(b, 0, 10);
    ReadFile(h, b, 5, &n, 0);
    outs("map.datei", b);
    CloseHandle(h);
    /* Pfade */
    n = GetFullPathName("..\\KT1\\.\\X\\..\\A.DAT", sizeof(b), b, &q);
    outs("fullpath", strstr(b, "\\KT1"));
    outs("fullpath.datei", q);
    out("fullpath.len", GetFullPathName("C:\\X", 2, c, &q));
    n = SearchPath(".", "A", ".DAT", sizeof(b), b, &q);
    outs("searchpath", n ? q : 0);
    out("tempname", GetTempFileName(".", "abcd", 0, b) != 0);
    out("tempname.da", GetFileAttributes(b) != 0xFFFFFFFF);
    outs("tempname.vorn", (b[5] = 0, strupr(b)));
    hf = OpenFile("A.DAT", &of, OF_READ);
    out("openfile", hf != HFILE_ERROR);
    out("lread", _lread(hf, b, 100));
    out("llseek", _llseek(hf, 0, 2));
    out("lclose", _lclose(hf));
    out("openfile.nix", OpenFile("NIX.DAT", &of, OF_EXIST));
    out("openfile.nix.err", of.nErrCode);
    hf = _lcreat("L.DAT", 0);
    out("lwrite", _lwrite(hf, "abc", 3));
    _lclose(hf);
    out("crt.fopen", (lg != 0));
    /* aufraeumen */
    h = FindFirstFile("*.*", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do
            if (!(fd.dwFileAttributes & 0x10))
                fprintf(lg, "# weg %s %d %lu\n", fd.cFileName, DeleteFile(fd.cFileName), GetLastError());
        while (FindNextFile(h, &fd));
        FindClose(h);
    }
    SetCurrentDirectory("..");
    out("rmdir", RemoveDirectory("KT1"));
    out("rmdir2", RemoveDirectory("KT1"));
    out("rmdir2.err", GetLastError());
    out("drive.nix", GetDriveType("Q:\\"));
    out("diskfree", GetDiskFreeSpace(0, &n, &i, &k, &f) && n && i == 512 && f >= k);
    out("logdrives", (GetLogicalDrives() & 4) != 0);
    GetLocalTime(&st);
    fprintf(lg, "# %u-%02u-%02u %02u:%02u\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
}

/* ---- Zeichen, Sprache, Umgebung ------------------------------------------------------ */
static void t_nls(void)
{
    static const char *cmp[][2] = {
        { "abc", "ABC" }, { "abc", "abd" }, { "a", "B" }, { "\xE4", "a" }, { "\xE4", "b" }, { "\xC4", "\xE4" },
        { "Stra\xDF" "e", "Strasse" }, { "a1", "aa" }, { "a b", "ab" }, { "", "a" }, { "z", "\xF6" }, { "_", "0" },
        { "co\xF6p", "coop" }, { "\xE9t\xE9", "etes" }, { "10", "9" }, { "a.b", "a0" }
    };
    char b[200], n[40];
    WCHAR w[40];
    WORD ct[8];
    BOOL used;
    int i;
    SYSTEMTIME st;
    LPSTR p;
    DWORD args[3];
    for (i = 0; i < sizeof(cmp) / sizeof(cmp[0]); i++) {
        sprintf(n, "cmp%d", i);
        fprintf(lg, "%s = %d %d %d\n", n, lstrcmp(cmp[i][0], cmp[i][1]) < 0 ? -1 : lstrcmp(cmp[i][0], cmp[i][1]) > 0,
                lstrcmpi(cmp[i][0], cmp[i][1]) < 0 ? -1 : lstrcmpi(cmp[i][0], cmp[i][1]) > 0,
                CompareString(0x407, NORM_IGNORECASE | NORM_IGNORENONSPACE, cmp[i][0], -1, cmp[i][1], -1));
    }
    out("a2w", MultiByteToWideChar(CP_ACP, 0, "\x80\xE4\xDF", -1, w, 40));
    fprintf(lg, "a2w.z = %04X %04X %04X %04X\n", w[0], w[1], w[2], w[3]);
    w[0] = 0xE4; w[1] = 0x20AC; w[2] = 0x0416; w[3] = 0;
    out("w2a", WideCharToMultiByte(CP_ACP, 0, w, -1, b, 40, 0, &used));
    outs("w2a.z", b);
    out("w2a.ersatz", used);
    out("w2a.klein", WideCharToMultiByte(CP_ACP, 0, w, -1, b, 2, 0, 0));
    out("w2a.klein.err", GetLastError());
    WideCharToMultiByte(437, 0, w, 1, b, 40, 0, 0);
    outx("w2a.437", (BYTE)b[0]);
    WideCharToMultiByte(850, 0, L"\xDF\xC1", 2, b, 40, 0, 0);
    outx("w2a.850", *(WORD *)b);
    b[LCMapString(0x407, LCMAP_UPPERCASE, "\xE4" "bc\xFF\xF7", -1, b, 40)] = 0;
    outs("gross", b);
    LCMapString(0x407, LCMAP_LOWERCASE, "\xC4" "BC\xD7", -1, b, 40);
    outs("klein", b);
    GetStringTypeA(0x409, CT_CTYPE1, "aZ5 .\xE4\n", 7, ct);
    fprintf(lg, "ctype = %X %X %X %X %X %X %X\n", ct[0] & 0x1FF, ct[1] & 0x1FF, ct[2] & 0x1FF, ct[3] & 0x1FF,
            ct[4] & 0x1FF, ct[5] & 0x1FF, ct[6] & 0x1FF);
    memset(&st, 0, sizeof(st));
    st.wYear = 1995; st.wMonth = 3; st.wDay = 5; st.wHour = 14; st.wMinute = 7; st.wSecond = 9;
    GetDateFormat(0x409, 0, &st, "ddd, dd MMMM yyyy 'um' d.M.yy", b, sizeof(b));
    outs("datum.en", b);
    GetDateFormat(0x407, 0, &st, "dddd, d. MMMM yyyy", b, sizeof(b));
    outs("datum.de", b);
    GetTimeFormat(0x409, 0, &st, "hh:mm:ss tt H", b, sizeof(b));
    outs("zeit.en", b);
    out("muldiv", MulDiv(100000, 100000, 30000));
    out("muldiv.neg", MulDiv(-7, 3, 2));
    out("muldiv.null", MulDiv(1, 1, 0));
    out("env.set", SetEnvironmentVariable("KTEST", "Wert 1"));
    out("env.get", GetEnvironmentVariable("ktest", b, sizeof(b)));
    outs("env", b);
    SetEnvironmentVariable("KTEST", "x");
    out("env.klein", GetEnvironmentVariable("KTEST", b, 1));
    ExpandEnvironmentStrings("a%KTEST%b%NIX%", b, sizeof(b));
    outs("env.expand", b);
    out("env.weg", SetEnvironmentVariable("KTEST", 0));
    out("env.weg2", GetEnvironmentVariable("KTEST", b, sizeof(b)));
    out("env.weg2.err", GetLastError());
    args[0] = (DWORD)"eins"; args[1] = 25; args[2] = 0xAB;
    i = FormatMessage(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_ARGUMENT_ARRAY,
                      "%1 und %2!d! %3!x! 100%%%0 nie", 0, 0, (LPSTR)&p, 0, (va_list *)args);
    out("fmt", i);
    outs("fmt.text", i ? p : 0);
    LocalFree(p);
    out("fmt.sys", FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM, 0, 2, 0x409, b, sizeof(b), 0) > 0);
    WritePrivateProfileString("Abschnitt", "Zahl", "-17", ".\\KTEST.INI");
    WritePrivateProfileString("Abschnitt", "Text", "Hallo Welt", ".\\KTEST.INI");
    out("ini.zahl", GetPrivateProfileInt("Abschnitt", "Zahl", 5, ".\\KTEST.INI"));
    out("ini.fehlt", GetPrivateProfileInt("Abschnitt", "Nix", 5, ".\\KTEST.INI"));
    GetPrivateProfileString("Abschnitt", "Text", "-", b, sizeof(b), ".\\KTEST.INI");
    outs("ini.text", b);
    memset(b, '.', sizeof(b));
    i = GetPrivateProfileString("Abschnitt", 0, "", b, sizeof(b), ".\\KTEST.INI");
    out("ini.liste", i);
    outs("ini.liste2", b + 5);
    DeleteFile(".\\KTEST.INI");
}

static void t_sync(void)
{
    HANDLE e = CreateEvent(0, FALSE, FALSE, 0), m = CreateMutex(0, FALSE, 0), s = CreateSemaphore(0, 1, 3, 0), a[2];
    LONG l = 5;
    DWORD t;
    CRITICAL_SECTION c;
    out("ev.wartet", WaitForSingleObject(e, 0));
    SetEvent(e);
    out("ev.da", WaitForSingleObject(e, INFINITE));
    out("ev.auto", WaitForSingleObject(e, 20));
    out("mutex", WaitForSingleObject(m, 0));
    out("mutex2", WaitForSingleObject(m, 0));
    out("mutex.frei", ReleaseMutex(m) + ReleaseMutex(m));
    out("mutex.frei2", ReleaseMutex(m));
    out("mutex.err", GetLastError());
    out("sem", WaitForSingleObject(s, 0));
    out("sem2", WaitForSingleObject(s, 0));
    out("sem.frei", ReleaseSemaphore(s, 2, &l));
    out("sem.alt", l);
    out("sem.zuviel", ReleaseSemaphore(s, 5, 0));
    a[0] = e; a[1] = s;
    out("multi", WaitForMultipleObjects(2, a, FALSE, 0));
    out("multi.alle", WaitForMultipleObjects(2, a, TRUE, 0));
    CloseHandle(e); CloseHandle(m); CloseHandle(s);
    out("warten.falsch", WaitForSingleObject((HANDLE)0x7770, 0));
    l = 5;
    out("inc", InterlockedIncrement(&l) == 6 && InterlockedDecrement(&l) == 5);
    out("xchg", InterlockedExchange(&l, 9) + l);
    InitializeCriticalSection(&c);
    EnterCriticalSection(&c);
    EnterCriticalSection(&c);
    LeaveCriticalSection(&c);
    LeaveCriticalSection(&c);
    DeleteCriticalSection(&c);
    t = GetTickCount();
    Sleep(200);
    t = GetTickCount() - t;
    out("sleep", t >= 180 && t < 700);
}

/* Funde aus den Beispielen von Visual C++ (docs/WIN32S.md) */
static int nform;
static BOOL CALLBACK form(LPSTR s) { nform++; return s && *s; }
static void t_vc(void)
{
    HGLOBAL h;
    HKEY k;
    ATOM a;
    char b[80];
    DWORD t, n;
    long l;
    void *p;
    h = GlobalAlloc(GMEM_MOVEABLE, 40);
    p = GlobalLock(h);
    out("griff.zeigt", *(void **)h == p);
    GlobalUnlock(h);
    GlobalFree(h);
    a = AddAtomA("AT-DOS Atom");
    out("atom", a != 0 && FindAtomA("at-dos atom") == a);
    out("atom.name", GetAtomNameA(a, b, sizeof(b)));
    outs("atom.text", b);
    DeleteAtom(a);
    out("atom.weg", FindAtomA("AT-DOS Atom"));
    out("datum.formate", EnumDateFormatsA(form, 0x409, DATE_SHORTDATE) && nform > 0);
    nform = 0;
    out("zeit.formate", EnumTimeFormatsA(form, 0x409, 0) && nform > 0);
    /* Texte: geschrieben mit ...Ex, gelesen auf dem alten Weg und zurueck */
    out("reg.neu", RegCreateKeyA(HKEY_CLASSES_ROOT, "ATDOSVC", &k));
    out("reg.set", RegSetValueExA(k, 0, 0, REG_SZ, (BYTE *)"Gr\xFC\xDF" "e aus Ex", 13));
    l = sizeof(b);
    out("reg.alt", RegQueryValueA(HKEY_CLASSES_ROOT, "ATDOSVC", b, &l));
    outs("reg.alt.text", b);
    out("reg.alt.len", l);
    RegSetValueA(HKEY_CLASSES_ROOT, "ATDOSVC", REG_SZ, "alter Weg", 9);
    n = sizeof(b);
    out("reg.ex", RegQueryValueExA(k, 0, 0, &t, (BYTE *)b, &n));
    outs("reg.ex.text", b);
    out("reg.ex.len", n);
    out("reg.ex.art", t);
    out("reg.multi", RegSetValueExA(k, "M", 0, REG_MULTI_SZ, (BYTE *)"a\0bc\0", 6));
    n = 0;
    out("reg.multi.len", RegQueryValueExA(k, "M", 0, &t, 0, &n) ? -1 : (long)n);
    n = 3;
    out("reg.klein", RegQueryValueExA(k, "M", 0, &t, (BYTE *)b, &n));
    out("reg.klein.len", n);
    RegCloseKey(k);
    out("reg.weg", RegDeleteKeyA(HKEY_CLASSES_ROOT, "ATDOSVC"));
}

static LONG WINAPI letzter(EXCEPTION_POINTERS *p)
{
    outx("filter.letzter", p->ExceptionRecord->ExceptionCode);
    out("ende", 1);
    fclose(lg);
    ExitProcess(3);
    return 1;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)show;
    if (*cmd == 'E')                    /* Ausnahme ohne Behandlung       */
        *(volatile int *)null_ = 1;
    lg = fopen("W32KTEST.LOG", "w");
    if (!lg)
        return 1;
    outs("cmd", cmd);
    out("prev", (long)prev);
    outx("# Version", GetVersion());
    fprintf(lg, "# Befehl %s\n", GetCommandLine());
    t_ldr(inst);
    t_mem();
    t_nls();
    t_file();
    t_sync();
    t_vc();
    t_seh(inst);
    SetUnhandledExceptionFilter(letzter);
    *(volatile int *)null_ = 1;
    return 0;
}
