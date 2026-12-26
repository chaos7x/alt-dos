/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - was die Systemsteuerung (CONTROL.EXE und die .CPL-Module
 * aus Windows 3.1) ausser den Grundmodulen braucht (docs/GUI-WIN16.md
 * „Stand: Systemsteuerung“): LZEXPAND (mit Entpacken des SZDD-Formats von
 * COMPRESS/EXPAND), VER (Dateien installieren), Comm- und WNet-Stummel,
 * installierbare Treiber (OpenDriver & Co. - es gibt keine), DlgDirList.
 * Eigener Code nach dem Verhalten, das die Windows-3.1-SDK beschreibt.
 */
#include "gui.h"

WORD  API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API f_shut(WORD h);
WORD  API _lread(WORD h, LPVOID p, WORD n);
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
WORD  API GetSystemDirectory(LPSTR buf, WORD n);
void  API GetWindowRect(HWND h, LPRECT r);
void  API GetClientRect(HWND h, LPRECT r);
void  API ScreenToClient(HWND h, POINT FAR *p);
void  API ClientToScreen(HWND h, POINT FAR *p);
BOOL  API IsWindowVisible(HWND h);
HWND  API GetWindow(HWND h, WORD cmd);
HWND  API GetDlgItem(HWND d, short id);
BOOL  API SetDlgItemText(HWND d, short id, LPCSTR s);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);

/* ---- LZEXPAND --------------------------------------------------------
   Dateien sind gewoehnliche Handles; gepackt (SZDD: "SZDD" 88 F0 27 33,
   'A', letztes Zeichen des Namens, Groesse) entpackt nur LZCopy/
   CopyLZFile - so installieren die Systemsteuerung und SETUP von Disketten.
   LZRead liest roh (gepackte Dateien liest kein Programm der Systemsteuerung
   stueckweise). */
static const BYTE __far szdd[8] = { 'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33 };

static int is_szdd(const BYTE *h)
{
    WORD i;
    for (i = 0; i < 8; i++)
        if (h[i] != szdd[i])
            return 0;
    return 1;
}

WORD API LZOpenFile(LPSTR name, BYTE FAR *of, WORD st) { return OpenFile(name, of, st); }
WORD API LZInit(WORD h) { return h; }
DWORD API LZSeek(WORD h, DWORD pos, short how) { return _llseek(h, pos, how); }
short API LZRead(WORD h, LPSTR p, short n) { return _lread(h, p, n); }
void API LZClose(WORD h) { f_shut(h); }
short API LZStart(void) { return 1; }
void API LZDone(void) { }

/* SZDD entpacken: Ring 4 KB mit Leerzeichen, Start 4096 - 16; je
   Merkerbyte 8 Schritte: 1 = Zeichen, 0 = Stelle (12 Bit) + Laenge (4 + 3) */
#define LZ_IN   4096
#define LZ_OUT  4608
static WORD lz_sel, lz_ip, lz_in, lz_op, lz_src, lz_dst;
static long lz_tot;
static int lz_get(void)
{
    BYTE FAR *b = MKFP(lz_sel, 0);
    if (lz_ip >= lz_in) {
        lz_in = _lread(lz_src, b + LZ_IN, 512);
        lz_ip = 0;
        if (!lz_in || lz_in == 0xFFFF) {
            lz_in = 0;
            return -1;
        }
    }
    return b[LZ_IN + lz_ip++];
}
static int lz_flush(void)
{
    BYTE FAR *b = MKFP(lz_sel, 0);
    if (lz_op && _lwrite(lz_dst, (LPCSTR)(b + LZ_OUT), lz_op) != lz_op)
        return -1;
    lz_tot += lz_op;
    lz_op = 0;
    return 0;
}
static int lz_put(BYTE c)
{
    BYTE FAR *b = MKFP(lz_sel, 0);
    b[LZ_OUT + lz_op++] = c;
    return lz_op < 512 ? 0 : lz_flush();
}
long API LZCopy(WORD src, WORD dst)
{
    BYTE FAR *b;
    WORD i, r, n;
    int c, f, k, lo, hi;
    static BYTE hd[14];
    lz_sel = seg_new(LZ_OUT + 512);
    if (!lz_sel)
        return -5;                              /* LZERROR_GLOBALLOC     */
    b = MKFP(lz_sel, 0);
    lz_src = src; lz_dst = dst; lz_ip = lz_in = lz_op = 0; lz_tot = 0;
    n = _lread(src, (LPVOID)hd, 14);
    if (n == 14 && is_szdd(hd) && hd[8] == 'A') {
        for (i = 0; i < 4096; i++)
            b[i] = ' ';
        r = 4096 - 16;
        for (;;) {
            if ((f = lz_get()) < 0)
                break;
            for (k = 0; k < 8; k++, f >>= 1) {
                if (f & 1) {
                    if ((c = lz_get()) < 0)
                        goto done;
                    b[r] = (BYTE)c;
                    r = (r + 1) & 4095;
                    if (lz_put((BYTE)c))
                        goto err;
                } else {
                    if ((lo = lz_get()) < 0 || (hi = lz_get()) < 0)
                        goto done;
                    i = lo | ((hi & 0xF0) << 4);
                    for (c = (hi & 15) + 3; c > 0; c--) {
                        BYTE x = b[i];
                        i = (i + 1) & 4095;
                        b[r] = x;
                        r = (r + 1) & 4095;
                        if (lz_put(x))
                            goto err;
                    }
                }
            }
        }
    } else {                                    /* ungepackt: kopieren  */
        _llseek(src, 0, 0);
        while ((n = _lread(src, b + LZ_IN, 512)) != 0 && n != 0xFFFF)
            if (_lwrite(dst, (LPCSTR)(b + LZ_IN), n) != n)
                goto err;
            else
                lz_tot += n;
    }
done:
    if (lz_flush())
        goto err;
    seg_del(lz_sel);
    return lz_tot;
err:
    seg_del(lz_sel);
    return -4;                                  /* LZERROR_WRITE         */
}
long API CopyLZFile(WORD src, WORD dst) { return LZCopy(src, dst); }

/* Name nach dem Entpacken: endet er auf '_', steht das Zeichen im Kopf */
short API GetExpandedName(LPCSTR src, LPSTR dst)
{
    static BYTE hd[10];
    WORD h, n = fstrlen(src);
    fstrncpy(dst, src, 128);
    if (!n || src[n - 1] != '_')
        return 1;
    h = _lopen(src, 0);
    if (h == 0xFFFF)
        return 1;
    if (_lread(h, (LPVOID)hd, 10) == 10 && is_szdd(hd) && hd[9])
        dst[n - 1] = hd[9];
    f_shut(h);
    return 1;
}

/* ---- VER -------------------------------------------------------------
   Ressourcen einer NE-Datei ohne sie zu laden (GetFileResource): die
   Systemsteuerung holt so aus einer .FOT den Namen der TTF-Datei
   (Typ 0CCh) - ohne ihn gilt eine TrueType-Schrift als Raster- oder
   Plotterschrift. Versionsdaten (Typ 16, VS_VERSION_INFO im Win16-
   Aufbau: Wort Blockgroesse, Wort Wertgroesse, Schluessel mit 0 auf 4
   Byte aufgefuellt, Wert auf 4 aufgefuellt, Kinder) liest VerQueryValue.
   VerFindFile schlaegt das Systemverzeichnis vor, VerInstallFile kopiert
   (und entpackt) Quelle -> Ziel. */

/* Ressource in einer NE-Datei suchen -> Stelle in der Datei, 0 = fehlt;
   *len = Groesse. Typ/Kennung: Zahl (Selektor 0), Name oder "#nnn". */
static int rid_eq(const BYTE FAR *rt, WORD rtl, WORD id, LPCSTR want)
{
    WORD v = 0, i, l;
    if (!SELOF(want))
        return id == (OFFOF(want) | 0x8000u);
    if (want[0] == '#') {
        for (i = 1; want[i] >= '0' && want[i] <= '9'; i++)
            v = v * 10 + (want[i] - '0');
        return id == (v | 0x8000u);
    }
    if ((id & 0x8000u) || id >= rtl)
        return 0;
    l = rt[id];
    if (id + 1 + l > rtl)
        return 0;
    for (i = 0; i < l; i++) {
        char a = rt[id + 1 + i], c = want[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (a != c)
            return 0;
    }
    return want[l] == 0;
}
static DWORD ne_res(LPCSTR f, LPCSTR t, LPCSTR id, DWORD FAR *len)
{
    static BYTE hd[64];
    static BYTE of[136];
    WORD h, ne, rtl, sel, o, cnt, k, sh;
    DWORD r = 0;
    BYTE FAR *rt;
    h = OpenFile(f, (BYTE FAR *)of, 0);         /* sucht wie Windows     */
    if (h == 0xFFFF)
        return 0;
    if (_lread(h, (LPVOID)hd, 64) != 64 || hd[0] != 'M' || hd[1] != 'Z')
        goto out;
    ne = *(WORD *)(hd + 0x3C);
    if (_llseek(h, ne, 0) != ne || _lread(h, (LPVOID)hd, 64) != 64 || hd[0] != 'N' || hd[1] != 'E')
        goto out;
    o = *(WORD *)(hd + 0x24);                   /* Ressourcentabelle     */
    rtl = *(WORD *)(hd + 0x26) - o;             /* bis residente Namen   */
    if (!rtl || rtl > 0xF000u || !(sel = seg_new(rtl)))
        goto out;
    rt = (BYTE FAR *)MKFP(sel, 0);
    if (_llseek(h, (DWORD)ne + o, 0) == (DWORD)ne + o && _lread(h, rt, rtl) == rtl) {
        sh = *(WORD FAR *)rt;
        for (o = 2; o + 8 <= rtl && *(WORD FAR *)(rt + o); o += 8 + cnt * 12) {
            cnt = *(WORD FAR *)(rt + o + 2);
            if (!rid_eq(rt, rtl, *(WORD FAR *)(rt + o), t))
                continue;
            for (k = 0; k < cnt && o + 8 + k * 12 + 12 <= rtl; k++) {
                BYTE FAR *e = rt + o + 8 + k * 12;
                if (rid_eq(rt, rtl, *(WORD FAR *)(e + 6), id)) {
                    r = (DWORD)*(WORD FAR *)e << sh;
                    if (len)
                        *len = (DWORD)*(WORD FAR *)(e + 2) << sh;
                    break;
                }
            }
            break;
        }
    }
    seg_del(sel);
out:
    f_shut(h);
    return r;
}

DWORD API GetFileResourceSize(LPCSTR f, LPCSTR t, LPCSTR id, DWORD FAR *off)
{
    DWORD n = 0, o = ne_res(f, t, id, (DWORD FAR *)&n);
    if (off)
        *off = o;
    return o ? n : 0;
}
BOOL API GetFileResource(LPCSTR f, LPCSTR t, LPCSTR id, DWORD off, DWORD n, LPVOID p)
{
    static BYTE of[136];
    DWORD len = 0;
    WORD h, k;
    if (!off) {
        off = ne_res(f, t, id, (DWORD FAR *)&len);
        if (!off)
            return 0;
        if (n > len)
            n = len;
    }
    h = OpenFile(f, (BYTE FAR *)of, 0);
    if (h == 0xFFFF)
        return 0;
    k = n > 0xFFF0u ? 0xFFF0u : (WORD)n;
    if (_llseek(h, off, 0) != off || _lread(h, p, k) != k) {
        f_shut(h);
        return 0;
    }
    f_shut(h);
    return 1;
}
/* Versionsdaten eingebauter Module (COMMDLG, DDEML ...), die es nicht
   als Datei gibt (bmod_sys): VS_VERSION_INFO nur mit VS_FIXEDFILEINFO,
   Dateiversion 3.11.0.1000 - neuer als alles, was Setups von Windows-
   3.1-Programmen mitbringen; die eingebauten bleiben ohnehin in Kraft */
static const BYTE __far bm_ver[72] = {
    72, 0, 52, 0, 'V','S','_','V','E','R','S','I','O','N','_','I','N','F','O',0,
    0xBD, 0x04, 0xEF, 0xFE,  0, 0, 1, 0,        /* Kennung, Aufbau 1.0     */
    11, 0, 3, 0,  0xE8, 3, 0, 0,                /* Datei 3.11.0.1000       */
    11, 0, 3, 0,  0xE8, 3, 0, 0,                /* Produkt                 */
    0x3F, 0, 0, 0,  0, 0, 0, 0,                 /* Merkmale                */
    1, 0, 1, 0,  2, 0, 0, 0,                    /* VOS_DOS_WINDOWS16, DLL  */
    0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0
};
/* Versionsdaten = Ressource Typ 16 (RT_VERSION), Kennung 1 */
DWORD API GetFileVersionInfoSize(LPCSTR f, DWORD FAR *hdl)
{
    DWORD o, n;
    if (hdl)
        *hdl = 0;
    n = GetFileResourceSize(f, MKFP(0, 16), MKFP(0, 1), (DWORD FAR *)&o);
    return !o && f && bmod_sys(f, 1) ? sizeof(bm_ver) : n;
}
BOOL API GetFileVersionInfo(LPCSTR f, DWORD hdl, DWORD n, LPVOID p)
{
    WORD i;
    (void)hdl;
    if (GetFileResource(f, MKFP(0, 16), MKFP(0, 1), 0, n, p))
        return 1;
    if (!f || !p || !bmod_sys(f, 1))
        return 0;
    for (i = 0; i < sizeof(bm_ver) && i < n; i++)
        ((BYTE FAR *)p)[i] = bm_ver[i];
    return 1;
}
/* Pfad "\StringFileInfo\040704E4\FileVersion" in den Bloecken suchen.
   Block: +0 Groesse, +2 Wertgroesse, +4 Schluessel, Wert auf 4 Byte. */
static WORD vq_pad(WORD o) { return (o + 3) & ~3; }
BOOL API VerQueryValue(const void FAR *b, LPCSTR s, LPVOID FAR *p, WORD FAR *n)
{
    const BYTE FAR *base = (const BYTE FAR *)b;
    WORD o = 0, end, kl, vo, i;
    if (p) *p = 0;
    if (n) *n = 0;
    if (!b || !s)
        return 0;
    end = *(const WORD FAR *)base;              /* Wurzelblock           */
    for (;;) {
        LPCSTR key;
        while (*s == '\\')
            s++;
        kl = fstrlen((LPCSTR)(base + o + 4));
        vo = vq_pad(o + 4 + kl + 1);
        if (!*s) {                              /* Ziel erreicht         */
            if (p) *p = (LPVOID)(base + vo);
            if (n) *n = *(const WORD FAR *)(base + o + 2);
            return *(const WORD FAR *)(base + o + 2) != 0;
        }
        /* Kinder hinter dem Wert */
        end = o + *(const WORD FAR *)(base + o);
        o = vq_pad(vo + *(const WORD FAR *)(base + o + 2));
        for (i = 0; s[i] && s[i] != '\\'; i++)
            ;
        while (o + 4 < end) {
            WORD bl = *(const WORD FAR *)(base + o), j;
            key = (LPCSTR)(base + o + 4);
            for (j = 0; j < i; j++) {
                char a = key[j], c = s[j];
                if (a >= 'a' && a <= 'z') a -= 32;
                if (c >= 'a' && c <= 'z') c -= 32;
                if (a != c)
                    break;
            }
            if (j == i && !key[i])
                break;
            if (!bl)
                return 0;
            o = vq_pad(o + bl);
        }
        if (o + 4 >= end)
            return 0;
        s += i;
    }
}
WORD API VerLanguageName(WORD lang, LPSTR p, WORD n) { (void)lang; if (n) p[0] = 0; return 0; }

static void dir_put(LPSTR d, WORD FAR *n, LPCSTR s)
{
    WORD l = fstrlen(s);
    if (l + 1 > *n) {
        *n = l + 1;
        return;
    }
    fstrncpy(d, s, *n);
    *n = l + 1;
}
WORD API VerFindFile(WORD fl, LPCSTR file, LPCSTR win, LPCSTR app, LPSTR cur,
                     WORD FAR *curn, LPSTR dst, WORD FAR *dstn)
{
    static char sys[80];
    (void)fl; (void)file; (void)win; (void)app;
    GetSystemDirectory(sys, sizeof(sys));
    dir_put(cur, curn, "");                     /* nicht vorhanden       */
    dir_put(dst, dstn, sys);
    return 0;
}

static char vi_a[FAPI_PATHLEN], vi_b[FAPI_PATHLEN];
static void cat_path(char *o, LPCSTR dir, LPCSTR name)
{
    WORD n;
    fstrncpy(o, dir, FAPI_PATHLEN - 14);
    n = fstrlen(o);
    if (n && o[n - 1] != '\\' && o[n - 1] != ':')
        o[n++] = '\\';
    fstrncpy(o + n, name, FAPI_PATHLEN - n);
}
/* Ist die Datei ein FX-Programm von AT-DOS? Unsere PROGMAN, NOTEPAD,
   CONTROL, WINHELP ... heissen wie die von Windows und liegen im
   Windows-Verzeichnis \DOS (docs/SYSTEM-DATEN.md "Systemverzeichnisse") -
   ein Setup, das "neuere" Fassungen dorthin kopiert, soll sie nicht
   ersetzen. FX: MZ-Kopf, e_lfanew -> "CH" (include/fx.h). */
static WORD vi_w[2];                    /* statisch: SS ist der Stapel
                                           des Win16-Programms */
static int vi_ours(LPCSTR p)
{
    WORD h, *w = vi_w;
    int r = 0;
    h = _lopen(p, 0);
    if (h == 0xFFFF)
        return 0;
    if (_lread(h, (LPVOID)w, 2) == 2 && w[0] == 0x5A4D
        && _llseek(h, 0x3CL, 0) == 0x3CL && _lread(h, (LPVOID)w, 4) == 4
        && w[0] >= 64 && _llseek(h, *(DWORD *)w, 0) == *(DWORD *)w
        && _lread(h, (LPVOID)w, 2) == 2)
        r = w[0] == 0x4843;                     /* "CH"                  */
    f_shut(h);
    return r;
}

DWORD API VerInstallFile(WORD fl, LPCSTR sf, LPCSTR df, LPCSTR sd, LPCSTR dd,
                         LPCSTR cd, LPSTR tmp, WORD FAR *tmpn)
{
    WORD s, d;
    long r;
    (void)cd;
    if (tmpn && *tmpn)
        tmp[0] = 0;
    cat_path(vi_a, sd, sf);
    cat_path(vi_b, dd, df);
    if (vi_ours(vi_b))                  /* eigenes Programm bleibt: wie
                                           Windows bei neuerer Zieldatei;
                                           mit VIFF_FORCEINSTALL still */
        return (fl & 1) ? 0 : 0x0004UL;         /* VIF_SRCOLD            */
    s = _lopen(vi_a, 0);
    if (s == 0xFFFF)
        return 0x00010000UL;                    /* VIF_CANNOTREADSRC     */
    d = _lcreat(vi_b, 0);
    if (d == 0xFFFF) {
        f_shut(s);
        return 0x0800;                          /* VIF_CANNOTCREATE      */
    }
    r = LZCopy(s, d);
    f_shut(s);
    f_shut(d);
    return r < 0 ? 0x0100 : 0;                  /* VIF_OUTOFSPACE        */
}

/* ---- Comm, WNet, installierbare Treiber ----------------------------- */
LONG API EscapeCommFunction(short id, short fn) { (void)id; (void)fn; return -1; }

WORD API WNetGetCaps(WORD idx) { (void)idx; return 0; }       /* kein Netz */
WORD API WNetGetConnection(LPSTR l, LPSTR r, WORD FAR *n) { (void)l; (void)r; (void)n; return 1; }
WORD API WNetDeviceMode(HWND h) { (void)h; return 1; }
WORD API WNetBrowseDialog(HWND h, WORD t, LPSTR p) { (void)h; (void)t; (void)p; return 1; }
WORD API WNetAddConnection(LPSTR r, LPSTR pw, LPSTR l) { (void)r; (void)pw; (void)l; return 1; }
WORD API WNetCancelConnection(LPSTR n, BOOL f) { (void)n; (void)f; return 1; }
WORD API WNetGetError(WORD FAR *e) { if (e) *e = 0; return 1; }
WORD API WNetGetErrorText(WORD e, LPSTR p, WORD FAR *n) { (void)e; if (n && *n) p[0] = 0; return 1; }
WORD API WNetConnectionDialog(HWND h, WORD t) { (void)h; (void)t; return 1; }

WORD API OpenDriver(LPCSTR n, LPCSTR s, DWORD lp) { (void)n; (void)s; (void)lp; return 0; }
LONG API CloseDriver(WORD h, DWORD a, DWORD b) { (void)h; (void)a; (void)b; return 0; }
LONG API SendDriverMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return 0; }
WORD API GetDriverModuleHandle(WORD h) { (void)h; return 0; }
WORD API GetNextDriver(WORD h, DWORD fl) { (void)h; (void)fl; return 0; }

/* ---- kleine USER-Reste ---------------------------------------------- */
void API ClipCursor(const RECT FAR *r) { (void)r; }
BOOL API EqualRect(const RECT FAR *a, const RECT FAR *b)
{
    return a->left == b->left && a->top == b->top &&
           a->right == b->right && a->bottom == b->bottom;
}

/* Kind an einer Stelle (Client-Koordinaten des Elternfensters), auch
   unsichtbare/gesperrte wie Windows; sonst das Fenster selbst oder 0 */
HWND API ChildWindowFromPoint(HWND h, POINT p)
{
    HWND c;
    RECT r;
    POINT a, b;
    GetClientRect(h, &r);
    if (p.x < r.left || p.y < r.top || p.x >= r.right || p.y >= r.bottom)
        return 0;
    for (c = GetWindow(h, 5); c; c = GetWindow(c, 2)) {     /* GW_CHILD, NEXT */
        GetWindowRect(c, &r);
        a.x = r.left; a.y = r.top; b.x = r.right; b.y = r.bottom;
        ScreenToClient(h, &a);
        ScreenToClient(h, &b);
        if (p.x >= a.x && p.y >= a.y && p.x < b.x && p.y < b.y)
            return c;
    }
    return h;
}

/* LB_DIR/CB_DIR: Dateien des Musters (auch mit Verzeichnis davor),
   [Verzeichnisse] und [-x-] Laufwerke nach attr -> Nummer des letzten
   Eintrags oder -1. Win32-Programme bekommen lange Namen, wie sie sind,
   Win16-Programme den DOS-Namen in Kleinbuchstaben. */
#define LB_RESETCONTENT 0x0405
#define LB_ADDSTRING    0x0401
#define LB_GETCURSEL    0x0409
#define LB_GETTEXT      0x040A
#define CB_RESETCONTENT 0x040B
#define CB_ADDSTRING    0x0403
static struct fapi_dirent dd_e;
static char dd_pat[80];
static char __far dd_ln[260], __far dd_dir[FAPI_PATHLEN];
BOOL API OemToAnsi(LPCSTR s, LPSTR d);
LPSTR API AnsiLower(LPSTR s);
static WORD dd_split(LPCSTR spec)               /* -> Laenge des Verzeichnisses */
{
    WORD i, k = 0;
    for (i = 0; spec && spec[i]; i++)
        if (spec[i] == '\\' || spec[i] == ':')
            k = i + 1;
    return k;
}
short dir_fill(HWND l, WORD attr, LPCSTR spec, int combo)
{
    WORD i, x, k = dd_split(spec), ln = w32_task(cur_task) ? FIND_LNAME : 0;
    WORD add = combo ? CB_ADDSTRING : LB_ADDSTRING;
    short r = -1;
    fstrncpy(dd_dir, spec ? spec : "", FAPI_PATHLEN);
    if (k < FAPI_PATHLEN)
        dd_dir[k > 1 && dd_dir[k - 1] == '\\' && dd_dir[k - 2] != ':' ? k - 1 : k] = 0;
    fstrncpy(dd_pat, spec && spec[k] ? spec + k : "*.*", sizeof(dd_pat));
    for (i = 0; ; i++) {
        fstrncpy(vi_a, dd_dir, FAPI_PATHLEN);   /* das Einfuegen kann ihn */
        x = fapi_call(NK_FINDENTRY, (WORD)&dd_e, i | ln,        /* aendern */
                      vi_a[0] ? (WORD)vi_a : 0);
        if (NK_FAILED(x))
            break;
        x = 0;
        if (dd_e.attr & 0x10) {
            if (!(attr & 0x10) || (dd_e.name[0] == '.' && !dd_e.name[1]))
                continue;
            dd_ln[x++] = '[';
        } else if ((attr & 0x8000u) || (dd_e.attr & 0x06 & ~attr) ||
                   !wmatch(dd_pat, dd_e.name))
            continue;
        dd_e.name[250] = 0;
        OemToAnsi(dd_e.name, dd_ln + x);
        if (!ln)
            AnsiLower(dd_ln);
        if (x) {
            x = fstrlen(dd_ln);
            dd_ln[x] = ']'; dd_ln[x + 1] = 0;
        }
        r = (short)SendMessage(l, add, 0, (DWORD)(void FAR *)dd_ln);
        if (r < 0)
            return r;
    }
    if (attr & 0x4000)                          /* DDL_DRIVES           */
        for (i = 0; i < 26; i++) {
            if (NK_FAILED(DosQCurDirD(i, vi_b)))
                continue;
            dd_ln[0] = '['; dd_ln[1] = '-'; dd_ln[2] = (char)('a' + i);
            dd_ln[3] = '-'; dd_ln[4] = ']'; dd_ln[5] = 0;
            r = (short)SendMessage(l, add, 0, (DWORD)(void FAR *)dd_ln);
        }
    return r;
}
/* DlgDirList/DlgDirListComboBox: ein Verzeichnis im Muster wird das
   aktuelle, ids zeigt es an */
short dir_list(HWND d, LPSTR spec, short id, short ids, WORD attr, int combo)
{
    HWND lb = id ? GetDlgItem(d, id) : 0;
    WORD x, k = dd_split(spec);
    if (k) {
        fstrncpy(vi_a, spec, FAPI_PATHLEN);
        vi_a[k > 1 && vi_a[k - 1] == '\\' && vi_a[k - 2] != ':' ? k - 1 : k] = 0;
        if (NK_FAILED(DosChDir(vi_a)))
            return 0;
        fstrncpy(dd_pat, spec[k] ? spec + k : "*.*", sizeof(dd_pat));
        fstrncpy(spec, dd_pat, 80);
    }
    if (lb) {
        SendMessage(lb, combo ? CB_RESETCONTENT : LB_RESETCONTENT, 0, 0);
        dir_fill(lb, attr, spec, combo);
    }
    if (ids) {
        DosQCurDir(vi_b);                       /* mit Laufwerk          */
        for (x = 0; vi_b[x]; x++)
            if (vi_b[x] >= 'A' && vi_b[x] <= 'Z') vi_b[x] += 32;
        SetDlgItemText(d, ids, vi_b);
    }
    return 1;
}
short API DlgDirList(HWND d, LPSTR spec, short idl, short ids, WORD attr)
{
    return dir_list(d, spec, idl, ids, attr, 0);
}

/* Auswahl der Liste -> Name (Verzeichnis mit '\', Laufwerk mit ':');
   TRUE, wenn es ein Verzeichnis oder Laufwerk war */
BOOL API DlgDirSelect(HWND d, LPSTR out, short idl)
{
    HWND lb = GetDlgItem(d, idl);
    short i = (short)SendMessage(lb, LB_GETCURSEL, 0, 0);
    WORD n;
    out[0] = 0;
    if (i < 0)
        return 0;
    SendMessage(lb, LB_GETTEXT, i, (DWORD)(void FAR *)dd_ln);
    if (dd_ln[0] == '[' && dd_ln[1] == '-') {
        out[0] = dd_ln[2]; out[1] = ':'; out[2] = 0;
        return 1;
    }
    if (dd_ln[0] == '[') {
        n = fstrlen(dd_ln);
        fstrncpy(out, dd_ln + 1, 20);
        out[n - 2] = '\\'; out[n - 1] = 0;
        return 1;
    }
    fstrncpy(out, dd_ln, 20);
    return 0;
}

/* fuer den Datei-Manager: Netzfunktionen ohne Netz (WN_NOT_SUPPORTED = 1) */
WORD API WNetErrorText(WORD e, LPSTR p, WORD n) { (void)e; if (p && n) p[0] = 0; return 0; }
WORD API WNetRestoreConnection(HWND h, LPSTR d) { (void)h; (void)d; return 1; }
WORD API WNetConnectDialog(HWND h, WORD t) { (void)h; (void)t; return 1; }
WORD API WNetDisconnectDialog(HWND h, WORD t) { (void)h; (void)t; return 1; }
WORD API WNetPropertyDialog(HWND h, WORD b, WORD s, LPSTR n, WORD t)
{ (void)h; (void)b; (void)s; (void)n; (void)t; return 1; }
WORD API WNetGetDirectoryType(LPSTR n, short FAR *t) { (void)n; if (t) *t = 0; return 0; }
WORD API WNetDirectoryNotify(HWND h, LPSTR d, WORD o) { (void)h; (void)d; (void)o; return 0; }
WORD API WNetGetPropertyText(WORD b, WORD s, LPSTR n, LPSTR bn, WORD cb, WORD t)
{ (void)b; (void)s; (void)n; (void)cb; (void)t; if (bn && cb) bn[0] = 0; return 1; }
