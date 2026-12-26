/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - der Teil von KERNEL32, der nicht in KERNEL32.DLL (win32/)
 * steht, und das Verzeichnis aller Funktionen (w32_find): USER32 in
 * w32msg.c und w32user.c, GDI32 in w32gdi.c, COMDLG32 und ADVAPI32 in
 * w32dlg.c, was nur Argumente umsetzt in w32sig.h. Argumente kommen als
 * DWORD (w32thk.asm), Zeiger des Programms sind Offsets im Fenster und
 * werden nur kopiert (GET, PUT, w32_text). docs/WIN32S.md.
 *
 * Modell large mit -zc -zt0 (GXFLAGS): nichts in DGROUP.
 */
#include "w32.h"

void API OutputDebugString(LPCSTR s);
WORD API WinExec(LPCSTR cmd, WORD show);
void task_yield_to_main(void);
void API MessageBeep(WORD t);
WORD API SetErrorMode(WORD m);
WORD API GlobalAddAtom(LPCSTR s);
WORD API GlobalFindAtom(LPCSTR s);
WORD API GlobalDeleteAtom(WORD a);
WORD API GlobalGetAtomName(WORD a, LPSTR buf, short n);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
BOOL API WriteProfileString(LPCSTR sec, LPCSTR key, LPCSTR val);
short API GetPrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n, LPCSTR f);
BOOL API WritePrivateProfileString(LPCSTR sec, LPCSTR key, LPCSTR val, LPCSTR f);
WORD API GetPrivateProfileSectionNames(LPSTR buf, WORD n, LPCSTR f);
WORD API GetProfileSectionNames(LPSTR buf, WORD n);
WORD API GetWindowsDirectory(LPSTR buf, WORD n);
WORD API GetSystemDirectory(LPSTR buf, WORD n);

/* ---- KERNEL32: was am System haengt (der Rest in win32/) ----------------- */
static DWORD __far __cdecl k_GetTickCount(void) { return GetTickCount(); }
static DWORD __far __cdecl k_OutputDebugString(DWORD s)
{
    char b[256];
    OutputDebugString(w32_text(s, b, sizeof(b)));
    return 0;
}
static DWORD __far __cdecl k_WinExec(DWORD cmd, DWORD show)
{
    char b[260];
    return WinExec(w32_text(cmd, b, sizeof(b)), LOWORD(show));
}
/* andere Programme laufen lassen, bis die Zeit um ist */
static DWORD __far __cdecl k_Sleep(DWORD ms)
{
    DWORD t = GetTickCount();
    do {
        w32_mmsync();
        task_yield_to_main();
        if (ms > 55 && GetTickCount() - t < ms)
            DosSleep(1);
    } while (GetTickCount() - t < ms);
    return 0;
}
static DWORD __far __cdecl k_Beep(DWORD f, DWORD ms)
{
    (void)f; (void)ms;
    MessageBeep(0);
    return 1;
}
static DWORD __far __cdecl k_SetErrorMode(DWORD m) { return SetErrorMode(LOWORD(m)); }
static DWORD __far __cdecl k_GlobalAddAtom(DWORD s)
{
    char b[256];
    return GlobalAddAtom(w32_text(s, b, sizeof(b)));
}
static DWORD __far __cdecl k_GlobalFindAtom(DWORD s)
{
    char b[256];
    return GlobalFindAtom(w32_text(s, b, sizeof(b)));
}
static DWORD __far __cdecl k_GlobalDeleteAtom(DWORD a) { return GlobalDeleteAtom(LOWORD(a)); }
static DWORD __far __cdecl k_GlobalGetAtomName(DWORD a, DWORD p, DWORD n)
{
    char b[256];
    WORD r;
    if (n > sizeof(b))
        n = sizeof(b);
    if (!n || !(r = GlobalGetAtomName(LOWORD(a), b, (short)n)))
        return 0;
    PUT(p, b, r + 1);
    return r;
}
/* INI-Dateien: Datei 0 = WIN.INI. Ohne Schluessel kommt eine Liste mit 0
   zwischen den Namen, daher immer das ganze Ergebnis kopieren */
#define INI_MAX 2048
static DWORD __far __cdecl k_GetPrivateProfileString(DWORD sec, DWORD key, DWORD def, DWORD p,
                                                     DWORD n, DWORD f)
{
    char s[80], k[80], d[256], fn[160];
    char FAR *b;
    WORD bs;
    short r;
    if (!n)
        return 0;
    if (n > INI_MAX)
        n = INI_MAX;
    if (!(bs = seg_new((WORD)n + 2)))
        return 0;
    b = MKFP(bs, 0);
    fmemset(b, 0, (WORD)n + 2);
    d[0] = 0;
    if (def)
        w32_text(def, d, sizeof(d));
    w32_text(f, fn, sizeof(fn));
    if (!sec)
        r = f ? GetPrivateProfileSectionNames(b, (WORD)n, fn) : GetProfileSectionNames(b, (WORD)n);
    else if (f)
        r = GetPrivateProfileString(w32_text(sec, s, sizeof(s)), w32_text(key, k, sizeof(k)), d, b, (short)n, fn);
    else
        r = GetProfileString(w32_text(sec, s, sizeof(s)), w32_text(key, k, sizeof(k)), d, b, (short)n);
    PUT(p, b, (sec && key) || r + 2 > (short)n ? r + 1 : r + 2);
    seg_del(bs);
    return (WORD)r;
}
static DWORD __far __cdecl k_GetProfileString(DWORD sec, DWORD key, DWORD def, DWORD p, DWORD n)
{
    return k_GetPrivateProfileString(sec, key, def, p, n, 0);
}
/* Zahl wie Win16, aber 32 Bit */
static DWORD __far __cdecl k_GetPrivateProfileInt(DWORD sec, DWORD key, DWORD def, DWORD f)
{
    char s[80], k[80], b[32], fn[160];
    DWORD v = 0;
    WORD i = 0, neg;
    b[0] = 0;
    if (f)
        GetPrivateProfileString(w32_text(sec, s, sizeof(s)), w32_text(key, k, sizeof(k)), "", b, sizeof(b),
                                w32_text(f, fn, sizeof(fn)));
    else
        GetProfileString(w32_text(sec, s, sizeof(s)), w32_text(key, k, sizeof(k)), "", b, sizeof(b));
    if (!b[0])
        return def;
    neg = b[0] == '-';
    for (i = neg; b[i] >= '0' && b[i] <= '9'; i++)
        v = (v << 3) + (v << 1) + (b[i] - '0');
    return neg ? 0 - v : v;
}
static DWORD __far __cdecl k_GetProfileInt(DWORD sec, DWORD key, DWORD def)
{
    return k_GetPrivateProfileInt(sec, key, def, 0);
}
static DWORD __far __cdecl k_WritePrivateProfileString(DWORD sec, DWORD key, DWORD v, DWORD f)
{
    char s[80], k[80], fn[160], b[512];
    LPCSTR a = w32_text(sec, s, sizeof(s)), c = w32_text(key, k, sizeof(k)), d = w32_text(v, b, sizeof(b));
    return f ? WritePrivateProfileString(a, c, d, w32_text(f, fn, sizeof(fn))) : WriteProfileString(a, c, d);
}
static DWORD __far __cdecl k_WriteProfileString(DWORD sec, DWORD key, DWORD v)
{
    return k_WritePrivateProfileString(sec, key, v, 0);
}
static DWORD __far __cdecl k_GetWindowsDirectory(DWORD p, DWORD n)
{
    char b[144];
    WORD r = GetWindowsDirectory(b, sizeof(b));
    if (r >= n)
        return r + 1;
    PUT(p, b, r + 1);
    return r;
}
static DWORD __far __cdecl k_GetSystemDirectory(DWORD p, DWORD n)
{
    char b[144];
    WORD r = GetSystemDirectory(b, sizeof(b));
    if (r >= n)
        return r + 1;
    PUT(p, b, r + 1);
    return r;
}

/* ---- Tabelle: Name, Funktion, Zahl der Argumente (tools/w32cov.py) ------- */
#define F(name, fn, n) { name, (W32FN)fn, n }
static const struct w32imp __far w32_tab[] = {
    F("GetTickCount", k_GetTickCount, 0),
    F("OutputDebugStringA", k_OutputDebugString, 1),
    F("WinExec", k_WinExec, 2),
    F("Sleep", k_Sleep, 1),
    F("Beep", k_Beep, 2),
    F("SetErrorMode", k_SetErrorMode, 1),
    F("GlobalAddAtomA", k_GlobalAddAtom, 1),
    F("GlobalFindAtomA", k_GlobalFindAtom, 1),
    F("GlobalDeleteAtom", k_GlobalDeleteAtom, 1),
    F("GlobalGetAtomNameA", k_GlobalGetAtomName, 3),
    F("GetProfileStringA", k_GetProfileString, 5),
    F("GetProfileIntA", k_GetProfileInt, 3),
    F("WriteProfileStringA", k_WriteProfileString, 3),
    F("GetPrivateProfileStringA", k_GetPrivateProfileString, 6),
    F("GetPrivateProfileIntA", k_GetPrivateProfileInt, 4),
    F("WritePrivateProfileStringA", k_WritePrivateProfileString, 4),
    F("GetWindowsDirectoryA", k_GetWindowsDirectory, 2),
    F("GetSystemDirectoryA", k_GetSystemDirectory, 2),
    { 0, 0, 0 }
};
/* je DLL: Tabellen, name = 0: ein Teil mehr zur DLL davor */
static const struct { const char __far *name; const struct w32imp __far *t; } __far dlls[] = {
    { "KERNEL32", w32_tab },
    { "USER32", w32_msgtab },
    { 0, w32_usrtab },
    { 0, w32_ddetab },
    { "GDI32", w32_gditab },
    { "SHELL32", w32_shltab },
    { "LZ32", 0 },                      /* win32/k32lz.c                  */
    { "COMDLG32", w32_dlgtab },
    { "ADVAPI32", w32_advtab },
    { "WINMM", w32_mmtab },
    { "MPR", w32_mprtab },
    { "WINSPOOL.DRV", w32_spltab },
    { "W32OLE", w32_oletab },           /* nur fuer OLE32.DLL             */
    { "W32SOCK", w32_socktab },         /* nur fuer WSOCK32.DLL           */
};

void __far __cdecl w32_trace(DWORD a0)
{
    struct w32env FAR *e = MKFP(SELOF(&a0), 0);         /* SS = Umschlag  */
    const struct w32imp __far *t;
    const char __far *s = 0;
    static char __far b[120];
    DWORD ret;
    WORD i;
    if (w16_trace != 2)                 /* F11 schaltet um                */
        return;
    for (i = 0; !s && i < sizeof(dlls) / sizeof(dlls[0]); i++)
        for (t = dlls[i].t; t && t->name; t++)
            if ((DWORD)t->fn == e->fn) {
                s = t->name;
                break;
            }
    if (!s)                             /* sonst ein Eintrag aus w32tab.c */
        s = ((const struct w32sig __far *)e->fn)->name;
    w32_cpy(e->dsel, e->esp + 8, &ret, 4, 0);
    _wsprintf(b, "%lX: %s %lX %lX %lX %lX %lX %lX", ret, s, a0, (&a0)[1], (&a0)[2], (&a0)[3], (&a0)[4], (&a0)[5]);
    glogfs("W32 ", b);
}
int w32_find(LPCSTR dll, LPCSTR name, struct w32imp FAR *out)
{
    const struct w32imp __far *t;
    const struct w32sig __far *g;
    WORD i, on = 0, hit = 0, n;
    for (i = 0; i < sizeof(dlls) / sizeof(dlls[0]); i++) {
        if (dlls[i].name)
            on = !fstricmp(dlls[i].name, dll);
        if (!on)
            continue;
        hit = 1;
        if (!name[0])
            return 1;
        for (t = dlls[i].t; t && t->name; t++)
            if (!fstrcmp(t->name, name)) {
                *out = *t;
                return 1;
            }
    }
    if (!hit)
        return 2;
    if ((g = w32_sfind(dll, name)) != 0) {
        for (n = 0, i = 1; g->sig[i]; i++)
            n += g->sig[i] == 'q' ? 2 : 1;
        out->name = g->name;
        out->fn = (W32FN)g;             /* w32_entry: Bit 15 -> w32_sig   */
        out->n = 0x8000U | n;
        return 1;
    }
    return 0;
}
