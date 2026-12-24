/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_SHR.EXE (docs/WIN16-TEST.md):
 * Freigabe geoeffneter Dateien (SHARE). Eine Datei wird mit jeder
 * Zugriffsart ein erstes und dann ein zweites Mal geoeffnet, ueber
 * INT 21h 3Dh, OpenFile und (mit OLE 2) StgOpenStorage. Je erste Oeffnung
 * eine Zeile: Ergebnisse aller zweiten Oeffnungen, "+" = geht, sonst der
 * Fehler. Sollwerte: Windows 3.1 auf MS-DOS 6.22 mit SHARE.
 */
#include "w16log.h"
#pragma disable_message(309)

static WORD dosopen(LPCSTR n, BYTE mode);
#pragma aux dosopen = \
    "push ds" "mov ds, cx" "mov ah, 3Dh" "int 21h" "pop ds" \
    "jnc short l1" "mov ah, 80h" "l1:" \
    __parm [__cx __dx] [__al] __value [__ax] __modify [__bx __cx __dx]
static WORD doserr(void);
#pragma aux doserr = \
    "push ds" "push si" "push di" "push bp" "mov ah, 59h" "xor bx, bx" "int 21h" \
    "pop bp" "pop di" "pop si" "pop ds" \
    __value [__ax] __modify [__bx __cx __dx __es]

typedef DWORD (FAR PASCAL *T_CREATE)(LPCSTR, DWORD, DWORD, void FAR * FAR *);
typedef DWORD (FAR PASCAL *T_OPEN)(LPCSTR, void FAR *, DWORD, void FAR *, DWORD, void FAR * FAR *);
typedef DWORD (FAR PASCAL *T_INIT)(void FAR *);
typedef DWORD (FAR __cdecl *MF)();
#define REL(p) ((*(MF FAR * FAR *)(p))[2](p))

static char fn[144], ln[256], one[16], key[32];
static OFSTRUCT of;
static const BYTE md[] = { 0x00, 0x02, 0x10, 0x12, 0x20, 0x22, 0x30, 0x32, 0x40, 0x42 };

static void t_dos(void)
{
    int i, j;
    WORD h, k;
    lg_group("SHARE.Dos");
    for (i = 0; i < sizeof(md); i++) {
        ln[0] = 0;
        h = dosopen(fn, md[i]);
        for (j = 0; j < sizeof(md) && !(h & 0x8000); j++) {
            k = dosopen(fn, md[j]);
            if (k & 0x8000)
                wsprintf(one, "%d/%d ", k & 255, doserr());
            else {
                lstrcpy(one, "+ ");
                _lclose(k);
            }
            lstrcat(ln, one);
        }
        if (!(h & 0x8000))
            _lclose(h);
        wsprintf(key, "%02X", md[i]);
        lg_str(key, ln);
    }
    lg_group("SHARE.OpenFile");
    for (i = 0; i < sizeof(md); i++) {
        ln[0] = 0;
        h = OpenFile(fn, &of, md[i]);
        for (j = 0; j < sizeof(md) && h != 0xFFFF; j++) {
            k = OpenFile(fn, &of, md[j]);
            if (k == 0xFFFF)
                wsprintf(one, "%d ", of.nErrCode);
            else {
                lstrcpy(one, "+ ");
                _lclose(k);
            }
            lstrcat(ln, one);
        }
        if (h != 0xFFFF) {
            wsprintf(one, "E%d", OpenFile(fn, &of, OF_EXIST) != 0xFFFF);
            lstrcat(ln, one);
            _lclose(h);
        }
        wsprintf(key, "%02X", md[i]);
        lg_str(key, ln);
    }
}

static void t_stg(void)
{
    HINSTANCE hc = LoadLibrary("COMPOBJ.DLL"), hs = LoadLibrary("STORAGE.DLL");
    T_CREATE mk;
    T_OPEN op;
    T_INIT in;
    void FAR *p, FAR *q;
    int i, j, n, tr;
    DWORD r;
    lg_group("SHARE.Stg");
    if (hc < 32 || hs < 32)
        return;
    in = (T_INIT)GetProcAddress(hc, "CoInitialize");
    mk = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
    op = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    in(0);
    r = mk(fn, 0x1012UL, 0, &p);
    lg_hex("anlegen", r);
    if (r)
        return;
    REL(p);
    for (tr = 0; tr < 2; tr++)
        for (i = 0; i < sizeof(md); i++) {
            ln[0] = 0;
            p = 0;
            r = op(fn, 0, md[i] | (tr ? 0x10000UL : 0), 0, 0, &p);
            wsprintf(ln, "%lX:", r);
            for (j = 0; j < sizeof(md) && !r; j++) {
                q = 0;
                if ((r = op(fn, 0, md[j] | (tr ? 0x10000UL : 0), 0, 0, &q)) == 0)
                    REL(q);
                wsprintf(one, r ? "%X " : "+ ", (WORD)r);
                lstrcat(ln, one);
                r = 0;
            }
            if (p) {
                for (n = 0; n < sizeof(md); n++) {  /* roh daneben       */
                    WORD k = dosopen(fn, md[n]);
                    lstrcat(ln, k & 0x8000 ? "-" : "o");
                    if (!(k & 0x8000))
                        _lclose(k);
                }
                REL(p);
            }
            wsprintf(key, "%s%02X", (LPSTR)(tr ? "T" : ""), md[i]);
            lg_str(key, ln);
        }
}

/* Elemente einer lesend geoeffneten Datei mit Schreibrecht verlangen
   (Excel 5: _VBA_PROJECT einer schreibgeschuetzten Mappe) */
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
static void t_kind(void)
{
    HINSTANCE hs = LoadLibrary("STORAGE.DLL");
    T_CREATE mk;
    T_OPEN op;
    static const DWORD par[] = { 0x10040UL, 0x20UL, 0x10000UL, 0x10042UL, 0x12UL };
    static const DWORD kid[] = { 0x10UL, 0x12UL, 0x11UL, 0x10010UL, 0x10012UL };
    void FAR *p, FAR *q, FAR *x;
    int i, j;
    DWORD r, n;
    lg_group("SHARE.Kind");
    if (hs < 32)
        return;
    mk = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
    op = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    if (mk(fn, 0x1012UL, 0, &p))
        return;
    M(p, 3)(p, (LPCSTR)"Strom", 0x1012UL, 0UL, 0UL, (void FAR * FAR *)&q);
    M(q, 4)(q, (LPCSTR)"Hallo", 5UL, (DWORD FAR *)&n);
    REL(q);
    M(p, 5)(p, (LPCSTR)"Ordner", 0x1012UL, 0UL, 0UL, (void FAR * FAR *)&q);
    REL(q);
    REL(p);
    for (i = 0; i < 5; i++) {
        r = op(fn, 0, par[i], 0, 0, &p);
        wsprintf(key, "%lX", par[i]);
        if (r) {
            lg_hex(key, r);
            continue;
        }
        ln[0] = 0;
        for (j = 0; j < 5; j++) {               /* Strom oeffnen, schreiben */
            q = 0;
            r = M(p, 4)(p, (LPCSTR)"Strom", (void FAR *)0, kid[j], 0UL, (void FAR * FAR *)&q);
            wsprintf(one, "%X", (WORD)r);
            lstrcat(ln, one);
            if (!r) {
                r = M(q, 4)(q, (LPCSTR)"Welt", 4UL, (DWORD FAR *)&n);
                wsprintf(one, "/%X", (WORD)r);
                lstrcat(ln, one);
                REL(q);
            }
            lstrcat(ln, " ");
        }
        lstrcat(ln, "| ");
        for (j = 0; j < 5; j++) {               /* Ordner oeffnen, darin anlegen */
            q = 0;
            r = M(p, 6)(p, (LPCSTR)"Ordner", (void FAR *)0, kid[j], (void FAR *)0, 0UL,
                        (void FAR * FAR *)&q);
            wsprintf(one, "%X", (WORD)r);
            lstrcat(ln, one);
            if (!r) {
                r = M(q, 3)(q, (LPCSTR)"Neu", 0x1012UL, 0UL, 0UL, (void FAR * FAR *)&x);
                wsprintf(one, "/%X", (WORD)r);
                lstrcat(ln, one);
                if (!r)
                    REL(x);
                REL(q);
            }
            lstrcat(ln, " ");
        }
        r = M(p, 3)(p, (LPCSTR)"Neu", 0x1012UL, 0UL, 0UL, (void FAR * FAR *)&q);
        wsprintf(one, "| %X", (WORD)r);         /* oben anlegen          */
        lstrcat(ln, one);
        if (!r)
            REL(q);
        r = M(p, 9)(p, 0UL);                    /* Commit                */
        wsprintf(one, " C%X", (WORD)r);
        lstrcat(ln, one);
        lg_str(key, ln);
        REL(p);
    }
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WORD h;
    (void)hp; (void)cmd; (void)show;
    SetErrorMode(1);                            /* kein "Freigabefehler"-  */
    lg_open(hi, "R_SHR");                       /* Dialog (INT 24h)        */
    lg_dir(fn, "SHR.STG");
    h = _lcreat(fn, 0);
    _lwrite(h, "Hallo", 5);
    _lclose(h);
    t_dos();
    t_stg();
    t_kind();
    h = OpenFile(fn, &of, OF_DELETE);
    lg_close();
    return 0;
}
