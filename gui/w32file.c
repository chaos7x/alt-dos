/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - lange Dateinamen fuer KERNEL32.DLL (win32/k32file.c,
 * docs/WIN32S.md "Stand C2"). INT 21h der Win16-Schicht liefert Namen nur
 * als 8.3; Suchen, aktuelles Verzeichnis, Laufwerksangaben und Zeiten einer
 * offenen Datei gehen daher hier direkt an die FAPI, mit dem Umschlag als
 * DS. Oeffnen, Anlegen, Loeschen und Umbenennen bleiben bei INT 21h (dort
 * haengen Freigabe und Aufraeumen), Pfade reicht es unveraendert weiter.
 */
#include "w32.h"

WORD API WinExec(LPCSTR cmd, WORD show);

/* OEM, wie im Kernel ohne Gross/klein; Umlaute in CP437/850 */
static BYTE up_o(BYTE c)
{
    static const BYTE __far t[] = { 0x84,0x8E, 0x94,0x99, 0x81,0x9A, 0x82,0x90, 0x86,0x8F,
                                    0x91,0x92, 0x87,0x80, 0xA4,0xA5, 0 };
    WORD i;
    if (c >= 'a' && c <= 'z')
        return c - 32;
    if (c >= 0x80)
        for (i = 0; t[i]; i += 2)
            if (t[i] == c)
                return t[i + 1];
    return c;
}
/* Muster von Win32: "*" passt auf alles, "*.*" ebenso, "name.*" auch ohne
   Endung, "*." nur ohne */
static int fits(LPCSTR p, LPCSTR n)
{
    LPCSTR ps = 0, ns = 0;
    for (;;) {
        if (*p == '*') {
            ps = ++p;
            ns = n;
            continue;
        }
        if (*n && (*p == '?' || (*p && up_o(*p) == up_o(*n)))) {
            p++;
            n++;
            continue;
        }
        if (!*n) {
            while (*p == '*' || *p == '?' || (*p == '.' && (!p[1] || (p[1] == '*' && !p[2]))))
                p++;
            if (!*p)
                return 1;
        }
        if (!ps || !*ns)
            return 0;
        p = ps;
        n = ++ns;
    }
}
/* Verzeichnis (OEM, "" = aktuelles) bei P0 + 400h, Muster oder Name bei
   P0 + 600h, ab Eintrag n. Treffer: struct fapi_dirent_s bei P0, Ergebnis
   seine Nummer + 1. Sonst 80000000h | DOS-Fehler (18 zu Ende, 21 nicht
   bereit) */
DWORD __far __cdecl w32_Ent(DWORD n0)
{
    WORD env = wt[cur_task].hinst, n = LOWORD(n0), x;
    struct fapi_dirent_s FAR *d = MKFP(env, W32E_IO);
    LPCSTR dir = MKFP(env, W32E_IO + 0x400), pat = MKFP(env, W32E_IO + 0x600), q;
    int noext = 0;
    for (q = pat; *q; q++)
        ;
    if (q > pat + 1 && q[-1] == '.' && q[-2] == '*')    /* "*."           */
        noext = 1;
    if (!fstrcmp(pat, "*.*"))
        pat = "*";
    for (;; n++) {
        d->sname[0] = 0;
        x = fapi_sel(NK_FINDENTRY, env, OFFOF(d), n | FIND_SNAME | FIND_LNAME, dir[0] ? OFFOF(dir) : 0);
        if (NK_FAILED(x))
            return 0x80000000UL | (x == NK_E_NOTREADY ? 21 : 18);
        if (noext) {
            for (q = d->name; *q && *q != '.'; q++)
                ;
            if (*q)
                continue;
        }
        if (fits(pat, d->name) || (d->sname[0] && fits(pat, d->sname)))
            return (DWORD)n + 1;
    }
}
/* aktuelles Verzeichnis von Laufwerk d (0 = A) mit "X:\" -> P0 */
DWORD __far __cdecl w32_CurDir(DWORD d)
{
    return !NK_FAILED(fapi_sel(FAPI_QCURDIR, wt[cur_task].hinst, W32E_IO, (LOWORD(d) + 1) | CURDIR_LNAME, 0));
}
/* Laufwerk d: struct fapi_fsinfo bei P0, struct fapi_label bei P0 + 40h */
DWORD __far __cdecl w32_Vol(DWORD d)
{
    WORD env = wt[cur_task].hinst;
    if (d & 0x100)                      /* neue Bezeichnung bei + 60h     */
        return !NK_FAILED(fapi_sel(NK_LABEL, env, LOWORD(d) & 0xFF, W32E_IO + 0x40, W32E_IO + 0x60));
    fmemset(MKFP(env, W32E_IO), 0, 0x80);
    if (NK_FAILED(fapi_sel(NK_QFSINFO, env, LOWORD(d), W32E_IO, 0)))
        return 0;
    if (((struct fapi_fsinfo FAR *)MKFP(env, W32E_IO))->flags & FSI_NOMEDIA)
        return 0;
    fapi_sel(NK_LABEL, env, LOWORD(d), W32E_IO + 0x40, 0);
    return 1;
}
/* WinExec: Befehlszeile bei P0 (ANSI), Programm darin als 8.3-Pfad      */
DWORD __far __cdecl w32_Exec(DWORD show)
{
    char b[400];
    fstrncpy(b, MKFP(wt[cur_task].hinst, W32E_IO), sizeof(b));
    return WinExec(b, LOWORD(show));
}
/* offene Datei h: struct fapi_fhinfo bei P0 lesen (set = 0) oder setzen */
DWORD __far __cdecl w32_HInfo(DWORD h, DWORD set)
{
    return !NK_FAILED(fapi_sel(NK_FHINFO, wt[cur_task].hinst, LOWORD(h), W32E_IO, LOWORD(set)));
}
