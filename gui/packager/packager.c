/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PACKAGER - Objekt-Manager der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild von Windows 3.1: verpackt eine Datei
 * oder eine Befehlszeile als Symbol mit Beschriftung, das sich in jedes
 * Dokument eines OLE-2-Programms einfuegen laesst. Doppelklick auf das
 * Paket oeffnet die Datei mit ihrem Programm bzw. startet den Befehl.
 *
 * OLE-2-Server (EXE, "/Embedding"): Klasse "Package"
 * {0003000C-0000-0000-C000-000000000046}, Verben 0 aktivieren und
 * 1 bearbeiten, IPersistFile fuer OleCreateFromFile (gui/oledh.c). Die
 * Klasse traegt gui/reg.c in die Registrierung ein.
 *
 * Dazu OLE-1-Server ueber DDE ("-Embedding"): So sprechen die OLE-2-DLLs
 * von Microsoft (Delphi 1.0, Office) die Klasse Package immer an, siehe
 * "OLE 1" weiter unten.
 *
 * Daten im Strom "\1Ole10Native" ([MS-OLEDS] OLENativeStream), darin der
 * Aufbau wie bei Windows 3.11 (Format Native, dort mitgelesen): Laenge,
 * Wort 2, Beschriftung, Symboldatei, Nummer des Symbols, Art (3 Datei,
 * 1 Befehl), dann Name und Inhalt der Datei bzw. die Befehlszeile.
 *
 * Win16-Programm, kleines Modell ohne Watcom-Bibliotheken
 * (osfree/w16libc.c).
 */
#include <windows.h>
#include "../../osfree/athelp16.h"
#include <commdlg.h>
#include <dde.h>
#include <shellapi.h>
#include <string.h>

#pragma disable_message(309)

/* ---- OLE ---- */
typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
typedef void FAR *PU;
#define METH FAR __cdecl __loadds
DWORD FAR PASCAL OleInitialize(PU);
void  FAR PASCAL OleUninitialize(void);
DWORD FAR PASCAL OleSetClipboard(PU);
DWORD FAR PASCAL OleFlushClipboard(void);
DWORD FAR PASCAL WriteClassStg(PU, const void FAR *);
HGLOBAL FAR PASCAL OleMetafilePictFromIconAndLabel(HICON, LPCSTR, LPCSTR, UINT);
DWORD FAR PASCAL CoRegisterClassObject(const void FAR *, PU, DWORD, DWORD, DWORD FAR *);
DWORD FAR PASCAL CoRevokeClassObject(DWORD);
HICON FAR PASCAL ExtractAssociatedIcon(HINSTANCE, LPSTR, WORD FAR *);

#define E_NOINTERFACE 0x80000004UL
#define E_NOTIMPL     0x80000001UL
#define E_OUTOFMEMORY 0x80000002UL
#define E_FAIL        0x80000008UL
#define DV_E_FORMATETC 0x80040064UL
#define T_HGLOBAL 1
#define T_ISTORAGE 8
#define T_MFPICT 32

static const BYTE clsid[16] = { 0x0C, 0, 3, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static const char s_native[] = "\1Ole10Native";

#define ID_NEW    1
#define ID_UPDATE 2
#define ID_IMPORT 3
#define ID_EXPORT 4
#define ID_EXIT   5
#define ID_COPY   10
#define ID_LABEL  11
#define ID_CMD    12
#define ID_ICON   13
#define ID_RUN    14
#define ID_INFO   20
#define WM_DOVERB (WM_USER + 1)         /* Inhalt aktivieren              */
#define WM_ENDSRV (WM_USER + 2)
#define T_WATCH   1
#define T_END     2                     /* Ende ohne Antwort des Kunden   */

#define PK_NONE 0
#define PK_CMD  1
#define PK_FILE 3
#define PATHLEN 144
#define PIECE   0x4000                  /* je Aufruf, 64 KB ohne Rest     */

#define T(de, en) ((LPCSTR)(g_en ? (en) : (de)))
#define TITLE T("Objekt-Manager", "Object Packager")

long FAR PASCAL WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
BOOL FAR PASCAL InputProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
BOOL FAR PASCAL IconProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
long FAR PASCAL DdeProc(HWND h, UINT m, WPARAM wp, LPARAM lp);

HINSTANCE g_inst;
HWND g_wnd, g_bi, g_bf;
BOOL g_en, g_embed;                     /* Server eines Containers        */
/* das Paket */
WORD g_type;
char g_label[80], g_src[PATHLEN];       /* Beschriftung, Herkunft         */
char g_cmd[200];
char g_ifile[PATHLEN];                  /* gewaehltes Symbol, "" = von selbst */
WORD g_iidx;
HGLOBAL g_data;
DWORD g_len;
HICON g_icon;
BOOL g_dirty;
/* Aktivieren */
char g_tmp[PATHLEN];
HINSTANCE g_run;                        /* gestartetes Programm           */
DWORD g_stamp, g_seen;
static char g_line[300], g_path[PATHLEN];
static BYTE g_buf[512];

static BOOL IsEnglish(void)
{
    LPSTR p = GetDOSEnvironment();
    for (; *p; p += lstrlen(p) + 1)
        if (p[0] == 'L' && p[1] == 'A' && p[2] == 'N' && p[3] == 'G' && p[4] == '=')
            return (p[5] | 32) == 'e' && (p[6] | 32) == 'n';
    return FALSE;
}

static int Box(LPCSTR s, UINT f) { return MessageBox(IsWindowVisible(g_wnd) ? g_wnd : 0, s, TITLE, f); }

static LPSTR Base(LPSTR p)
{
    LPSTR b = p;
    for (; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            b = p + 1;
    return b;
}
static LPSTR Ext(LPSTR p)               /* hinter dem Punkt, sonst ""     */
{
    LPSTR e = 0;
    for (p = Base(p); *p; p++)
        if (*p == '.')
            e = p + 1;
    return e ? e : p;
}
/* Stelle in einem Block ueber 64 KB (Bloecke liegen auf 64-KB-Grenzen) */
static LPSTR At(LPSTR p, DWORD o)
{
    return (LPSTR)MAKELONG(LOWORD(o), HIWORD((DWORD)p) + (HIWORD(o) << 3));
}

/* ---- Paket ---- */
static void NewIcon(void)
{
    WORD i = 0;
    if (g_icon)
        DestroyIcon(g_icon);
    g_icon = 0;
    if (g_ifile[0]) {
        g_icon = ExtractIcon(g_inst, g_ifile, g_iidx);
        if (g_icon == (HICON)1)
            g_icon = 0;
    }
    if (!g_icon && g_type == PK_FILE) {
        lstrcpy(g_path, g_src);
        g_icon = ExtractAssociatedIcon(g_inst, g_path, (WORD FAR *)&i);
    }
    if (!g_icon && g_type == PK_CMD) {  /* Programm der Befehlszeile      */
        WORD k;
        for (k = 0; g_cmd[k] && g_cmd[k] != ' ' && k < sizeof(g_path) - 1; k++)
            g_path[k] = g_cmd[k];
        g_path[k] = 0;
        g_icon = ExtractAssociatedIcon(g_inst, g_path, (WORD FAR *)&i);
    }
    if (!g_icon)
        g_icon = LoadIcon(g_inst, MAKEINTRESOURCE(1));
}

static void Clear(void)
{
    if (g_data)
        GlobalFree(g_data);
    g_data = 0;
    g_len = 0;
    g_type = PK_NONE;
    g_label[0] = g_src[0] = g_cmd[0] = g_ifile[0] = 0;
    g_iidx = 0;
    NewIcon();
}

static HGLOBAL ReadAll(LPCSTR fn, DWORD FAR *len)
{
    HFILE f = _lopen(fn, OF_READ | OF_SHARE_DENY_NONE);
    HGLOBAL h;
    LPSTR p;
    DWORD n, o;
    WORD k;
    if (f == HFILE_ERROR)
        return 0;
    n = _llseek(f, 0L, 2);
    _llseek(f, 0L, 0);
    h = GlobalAlloc(GMEM_MOVEABLE, n ? n : 1);
    p = h ? GlobalLock(h) : 0;
    for (o = 0; p && o < n; o += k) {
        k = n - o > PIECE ? PIECE : (WORD)(n - o);
        if (_lread(f, At(p, o), k) != k)
            break;
    }
    _lclose(f);
    if (p)
        GlobalUnlock(h);
    if (h && (!p || o < n)) {
        GlobalFree(h);
        h = 0;
    }
    *len = n;
    return h;
}

static BOOL WriteAll(LPCSTR fn)
{
    HFILE f = _lcreat(fn, 0);
    LPSTR p;
    DWORD o;
    WORD k;
    if (f == HFILE_ERROR)
        return FALSE;
    p = GlobalLock(g_data);
    for (o = 0; o < g_len; o += k) {
        k = g_len - o > PIECE ? PIECE : (WORD)(g_len - o);
        if (_lwrite(f, At(p, o), k) != k)
            break;
    }
    GlobalUnlock(g_data);
    _lclose(f);
    return o >= g_len;
}

static BOOL Import(LPCSTR fn)
{
    OFSTRUCT of;
    DWORD n;
    HGLOBAL h = ReadAll(fn, (DWORD FAR *)&n);
    if (!h)
        return FALSE;
    Clear();
    g_data = h;
    g_len = n;
    g_type = PK_FILE;
    if (OpenFile(fn, &of, OF_PARSE) != HFILE_ERROR)     /* voller Pfad    */
        lstrcpyn(g_src, of.szPathName, sizeof(g_src));
    else
        lstrcpyn(g_src, fn, sizeof(g_src));
    AnsiUpper(g_src);
    lstrcpyn(g_label, Base(g_src), sizeof(g_label));
    NewIcon();
    return TRUE;
}

/* Bild: Symbol mit Beschriftung als Metadatei */
static HGLOBAL Pict(void)
{
    return OleMetafilePictFromIconAndLabel(g_icon, g_type ? (LPCSTR)g_label : T("Leeres Paket", "Empty Package"),
                                           0, 0);
}
static void FreePict(HGLOBAL h)
{
    METAFILEPICT FAR *m = h ? (METAFILEPICT FAR *)GlobalLock(h) : 0;
    if (m) {
        DeleteMetaFile(m->hMF);
        GlobalUnlock(h);
        GlobalFree(h);
    }
}

/* ---- Speichern und Laden ---- */
static void Edit(void);
static DWORD s_err;
static LPSTR s_mem;                     /* st = 0: Speicher statt Strom   */
static DWORD s_pos;
static void Put(PU st, const void FAR *p, WORD n)
{
    DWORD got = 0;
    if (s_err || !n)
        return;
    if (!st) {
        hmemcpy(At(s_mem, s_pos), p, n);
        s_pos += n;
        return;
    }
    s_err = M(st, 4)(st, p, (DWORD)n, (DWORD FAR *)&got);
    if (!s_err && got != n)
        s_err = E_FAIL;
}
static void PutD(PU st, DWORD d) { Put(st, (void FAR *)&d, 4); }
static void PutW(PU st, WORD d) { Put(st, (void FAR *)&d, 2); }
static void PutZ(PU st, LPCSTR s) { Put(st, s, lstrlen(s) + 1); }

/* Laenge des Pakets ohne das Laengenfeld davor */
static DWORD BodySize(void)
{
    LPCSTR ic = g_ifile[0] ? g_ifile : g_src;
    DWORD n = 2 + lstrlen(g_label) + 1 + lstrlen(ic) + 1 + 4;
    if (g_type == PK_FILE)
        n += 4 + lstrlen(g_src) + 1 + 4 + g_len;
    else if (g_type == PK_CMD)
        n += 4 + lstrlen(g_cmd) + 1;
    return n;
}
static void PutBody(PU st)
{
    LPCSTR ic = g_ifile[0] ? g_ifile : g_src;
    LPSTR p;
    DWORD o;
    WORD k;
    PutW(st, 2);
    PutZ(st, g_label);
    PutZ(st, ic);
    PutW(st, g_iidx);
    PutW(st, g_type);
    if (g_type == PK_FILE) {
        PutD(st, lstrlen(g_src) + 1);
        PutZ(st, g_src);
        PutD(st, g_len);
        p = GlobalLock(g_data);
        for (o = 0; o < g_len && !s_err; o += k) {
            k = g_len - o > PIECE ? PIECE : (WORD)(g_len - o);
            Put(st, At(p, o), k);
        }
        GlobalUnlock(g_data);
    } else if (g_type == PK_CMD) {
        PutD(st, lstrlen(g_cmd) + 1);
        PutZ(st, g_cmd);
    }
}
static DWORD SaveTo(PU stg)
{
    PU st = 0;
    DWORD r;
    if ((r = M(stg, 3)(stg, (LPCSTR)s_native, 0x1012L, 0L, 0L, (PU FAR *)&st)) != 0)
        return r;
    s_err = 0;
    PutD(st, BodySize());
    PutBody(st);
    M(st, 2)(st);
    return s_err;
}

static DWORD s_left;                    /* noch im Strom laut Kopf        */
static void Get(PU st, void FAR *p, WORD n)
{
    DWORD got = 0;
    if (s_err)
        return;
    if (n > s_left) {
        s_err = E_FAIL;
        return;
    }
    if (!st) {
        hmemcpy(p, At(s_mem, s_pos), n);
        s_pos += n;
        s_left -= n;
        return;
    }
    s_err = M(st, 3)(st, p, (DWORD)n, (DWORD FAR *)&got);
    if (got != n)
        s_err = E_FAIL;
    else
        s_err = 0;
    s_left -= n;
}
static DWORD GetD(PU st) { DWORD d = 0; Get(st, (void FAR *)&d, 4); return d; }
static WORD GetW(PU st) { WORD d = 0; Get(st, (void FAR *)&d, 2); return d; }
static void GetZ(PU st, LPSTR s, WORD n)        /* zu lang: abschneiden   */
{
    WORD i = 0;
    char c;
    do {
        c = 0;
        Get(st, (void FAR *)&c, 1);
        if (i < n - 1)
            s[i++] = c;
    } while (c && !s_err);
    s[i < n ? i : n - 1] = 0;
}
static void GetN(PU st, LPSTR s, WORD n)        /* Laenge davor           */
{
    DWORD l = GetD(st);
    WORD i;
    char c;
    for (i = 0; l && !s_err; l--) {
        Get(st, (void FAR *)&c, 1);
        if (i < n - 1)
            s[i++] = c;
    }
    s[i] = 0;
}

static DWORD GetBody(PU st)
{
    DWORD o;
    LPSTR p;
    WORD k, ty, ix;
    if (GetW(st) != 2)
        s_err = E_FAIL;
    GetZ(st, g_label, sizeof(g_label));
    GetZ(st, g_ifile, sizeof(g_ifile));
    ix = GetW(st);
    ty = GetW(st);
    if (!s_err && ty == PK_FILE) {
        GetN(st, g_src, sizeof(g_src));
        g_len = GetD(st);
        if (!s_err && g_len <= s_left && (g_data = GlobalAlloc(GMEM_MOVEABLE, g_len ? g_len : 1)) != 0) {
            p = GlobalLock(g_data);
            for (o = 0; o < g_len && !s_err; o += k) {
                k = g_len - o > PIECE ? PIECE : (WORD)(g_len - o);
                Get(st, At(p, o), k);
            }
            GlobalUnlock(g_data);
        } else if (!s_err)
            s_err = E_OUTOFMEMORY;
        if (!g_src[0])
            lstrcpy(g_src, g_ifile);
    } else if (!s_err && ty == PK_CMD)
        GetN(st, g_cmd, sizeof(g_cmd));
    if (s_err) {
        o = s_err;
        Clear();
        return o;
    }
    g_type = ty;
    g_iidx = ix;
    if (!lstrcmpi(g_ifile, g_src) && !ix)       /* Symbol kam von selbst  */
        g_ifile[0] = 0;
    NewIcon();
    g_dirty = FALSE;
    return 0;
}
static DWORD LoadFrom(PU stg)
{
    PU st = 0;
    DWORD r;
    Clear();
    if ((r = M(stg, 4)(stg, (LPCSTR)s_native, 0L, 0x10L, 0L, (PU FAR *)&st)) != 0)
        return r;
    s_err = 0;
    s_left = 4;
    s_left = GetD(st);
    r = GetBody(st);
    M(st, 2)(st);
    return r;
}

/* ---- das Objekt ---- */
static struct {
    const void FAR *vt_oo, FAR *vt_ps, FAR *vt_do, FAR *vt_pf;
    WORD refs;
    PU site, sink;
} ob;
static DWORD regno;
static int cf_src, cf_desc;

static int is_iid(const BYTE FAR *r, WORD n)
{
    WORD i;
    if (r[0] != (BYTE)n || r[1] != (BYTE)(n >> 8) || r[2] || r[3] || r[8] != 0xC0 || r[15] != 0x46)
        return 0;
    for (i = 4; i < 8; i++)
        if (r[i])
            return 0;
    for (i = 9; i < 15; i++)
        if (r[i])
            return 0;
    return 1;
}

static DWORD METH qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    (void)t;
    *pv = 0;
    if (is_iid(r, 0) || is_iid(r, 0x112))
        *pv = (PU)&ob.vt_oo;
    else if (is_iid(r, 0x10A) || is_iid(r, 0x10C))
        *pv = (PU)&ob.vt_ps;
    else if (is_iid(r, 0x10E))
        *pv = (PU)&ob.vt_do;
    else if (is_iid(r, 0x10B))
        *pv = (PU)&ob.vt_pf;
    else
        return E_NOINTERFACE;
    ob.refs++;
    return 0;
}
static DWORD METH addref(PU t) { (void)t; return ++ob.refs; }
static DWORD METH release(PU t)
{
    (void)t;
    if (ob.refs)
        ob.refs--;
    if (!ob.refs && g_embed)
        PostMessage(g_wnd, WM_ENDSRV, 0, 0);
    return ob.refs;
}
static DWORD METH notimpl(PU t) { (void)t; return E_NOTIMPL; }
static DWORD METH ok0(PU t) { (void)t; return 0; }

/* ---- OLE 1 (DDE) ------------------------------------------------------
   Ablauf unter Windows 3.11 mitgelesen (OLE2.DLL und PACKAGER.EXE dort,
   docs/GUI-WIN16.md "OLE 1"): Der Kunde startet "PACKAGER.EXE -Embedding"
   und spricht erst mit dem Dienst "Package", Thema "OLEsystem"
   ([StdNewDocument("Package","Name")] oder [StdEditDocument("Name")]),
   dann mit dem Thema "Name": Inhalt per WM_DDE_POKE, Bild per
   WM_DDE_REQUEST, [StdDoVerbItem("",Verb,...)] bzw. [StdShowItem("")].
   Geaendertes geht an die Anmeldungen (WM_DDE_ADVISE) auf "/Save" und
   "/Close". Steht eine Datei hinter -Embedding, ist sie das Thema.
   Ein Dokument je Programm, der naechste Kunde startet ein weiteres. */
#define A_SNAT 1                        /* angemeldet: /Save Native ...   */
#define A_SPIC 2
#define A_CNAT 4                        /* /Close Native ...              */
#define A_CPIC 8
#define O1_GONE 0x8000                  /* TERMINATE geschickt            */
static HWND o1_wnd, o1_sys, o1_cli;     /* wir, die beiden Kunden         */
static WORD o1_adv;
static char o1_doc[PATHLEN];            /* Thema, "" = noch kein Dokument */
static int cf_native;

/* Block fuer WM_DDE_DATA; bei cf_native das Paket, sonst das Bild */
static HGLOBAL DdeData(int fmt, BOOL req)
{
    HGLOBAL h, m = 0;
    DDEDATA FAR *d;
    HMETAFILE mf;
    METAFILEPICT FAR *mp;
    if (fmt == CF_METAFILEPICT) {
        if (!(m = Pict()))
            return 0;
        /* die Metadatei gehoert ab jetzt dem System, nicht diesem Programm */
        mp = (METAFILEPICT FAR *)GlobalLock(m);
        if ((mf = SetMetaFileBitsBetter(GetMetaFileBits(mp->hMF))) != 0)
            mp->hMF = mf;
        GlobalUnlock(m);
        GlobalReAlloc(m, 0, GMEM_MODIFY | GMEM_MOVEABLE | GMEM_DDESHARE);
    }
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE | GMEM_ZEROINIT, m ? 6L : BodySize() + 4);
    d = h ? (DDEDATA FAR *)GlobalLock(h) : 0;
    if (!d) {
        if (h)
            GlobalFree(h);
        if (m)
            FreePict(m);
        return 0;
    }
    d->fRelease = 1;
    d->fResponse = req;
    d->cfFormat = fmt;
    if (m)
        *(HGLOBAL FAR *)d->Value = m;
    else {
        s_err = 0;
        s_mem = (LPSTR)d;
        s_pos = 4;
        PutBody(0);
    }
    GlobalUnlock(h);
    return h;
}
static void DropData(HGLOBAL h)
{
    DDEDATA FAR *d = (DDEDATA FAR *)GlobalLock(h);
    HGLOBAL m = d->cfFormat == CF_METAFILEPICT ? *(HGLOBAL FAR *)d->Value : 0;
    GlobalUnlock(h);
    GlobalFree(h);
    if (m)
        FreePict(m);
}
static void DdeSend(LPCSTR item, int fmt)
{
    HGLOBAL h = DdeData(fmt, FALSE);
    ATOM a;
    if (!h)
        return;
    a = GlobalAddAtom(item);
    if (!PostMessage(o1_cli, WM_DDE_DATA, (WPARAM)o1_wnd, MAKELPARAM(h, a))) {
        GlobalDeleteAtom(a);
        DropData(h);
    }
}
/* Geaendertes an den Kunden; end: das Paket wird geschlossen */
static void DdeUpdate(BOOL end)
{
    if (!o1_cli || (o1_adv & O1_GONE))
        return;
    if (end && (o1_adv & (A_CNAT | A_CPIC))) {
        if (o1_adv & A_CNAT)
            DdeSend("/Close", cf_native);
        if (o1_adv & A_CPIC)
            DdeSend("/Close", CF_METAFILEPICT);
        return;
    }
    if (o1_adv & A_SNAT)
        DdeSend("/Save", cf_native);
    if (o1_adv & A_SPIC)
        DdeSend("/Save", CF_METAFILEPICT);
}
static void DdeDrop(void)
{
    if (o1_cli && !(o1_adv & O1_GONE)) {
        o1_adv |= O1_GONE;
        if (!PostMessage(o1_cli, WM_DDE_TERMINATE, (WPARAM)o1_wnd, 0L))
            o1_cli = 0;
    }
}
/* Programmende: erst, wenn der Kunde TERMINATE beantwortet und damit alle
   Daten abgeholt hat - mit dem Programm verschwinden seine Bloecke */
static void Quit(void)
{
    if (o1_cli && !IsWindow(o1_cli))
        o1_cli = 0;
    if (o1_cli) {
        ShowWindow(g_wnd, SW_HIDE);
        SetTimer(g_wnd, T_END, 10000, NULL);
        return;
    }
    DestroyWindow(g_wnd);
}

/* Befehl [Name("a","b",...)] zerlegen: name und Parameter ohne "" */
static WORD CmdPart(LPSTR FAR *pp, LPSTR out, WORD n)
{
    LPSTR p = *pp;
    WORD i = 0;
    BOOL q = FALSE;
    while (*p == ' ' || *p == ',' || *p == '(' || *p == '[')
        p++;
    if (*p == '"') {
        q = TRUE;
        p++;
    }
    for (; *p; p++) {
        if (q ? *p == '"' : *p == ',' || *p == '(' || *p == ')' || *p == ']')
            break;
        if (i < n - 1)
            out[i++] = *p;
    }
    if (q && *p)
        p++;
    out[i] = 0;
    *pp = p;
    return i;
}
static BOOL Execute(LPSTR p, BOOL sys)
{
    static char w[PATHLEN];
    CmdPart(&p, w, sizeof(w));
    if (sys) {
        BOOL neu = !lstrcmpi(w, "StdNewDocument"), tpl = !lstrcmpi(w, "StdNewFromTemplate");
        if (!lstrcmpi(w, "StdExit"))
            return TRUE;                        /* Ende mit TERMINATE     */
        if (o1_doc[0])
            return FALSE;
        if (neu || tpl) {
            CmdPart(&p, w, sizeof(w));
            if (lstrcmpi(w, "Package"))
                return FALSE;
        } else if (lstrcmpi(w, "StdEditDocument"))
            return FALSE;                       /* StdOpenDocument: keine
                                                   Verknuepfungen         */
        if (!CmdPart(&p, w, sizeof(w)))
            return FALSE;
        if (tpl) {
            CmdPart(&p, g_line, PATHLEN);
            if (!Import(g_line))
                return FALSE;
        } else
            Clear();
        lstrcpy(o1_doc, w);
        g_dirty = neu || tpl;
        return TRUE;
    }
    if (!lstrcmpi(w, "StdDoVerbItem")) {
        CmdPart(&p, w, sizeof(w));              /* Gegenstand: das Paket  */
        CmdPart(&p, w, sizeof(w));
        /* zeigen vor der Antwort, sonst holt der Kunde sich danach nach
           vorn; starten danach, es kann eine Rueckfrage kommen */
        if (w[0] != '0')
            Edit();
        else
            PostMessage(g_wnd, WM_DOVERB, 0, 0);
        return TRUE;
    }
    if (!lstrcmpi(w, "StdShowItem")) {
        Edit();
        return TRUE;
    }
    return !lstrcmpi(w, "StdCloseDocument") || !lstrcmpi(w, "StdExit");
}
/* StdHostNames: zwei Abstaende, dahinter Programm und Dokument */
static void HostNames(LPSTR p, DWORD n)
{
    WORD o;
    if (n < 6)
        return;
    o = ((WORD FAR *)p)[1];
    if ((DWORD)o + 4 >= n || !p[o + 4])
        o = *(WORD FAR *)p;
    if ((DWORD)o + 4 >= n)
        return;
    lstrcpyn(g_path, p + o + 4, 80);
    wsprintf(g_line, T("Objekt-Manager - Paket in %s", "Object Packager - Package in %s"), (LPSTR)g_path);
    SetWindowText(g_wnd, g_line);
}
static BOOL Poke(HGLOBAL h, LPCSTR item)
{
    DDEPOKE FAR *d = h ? (DDEPOKE FAR *)GlobalLock(h) : 0;
    DWORD n;
    BOOL ok = FALSE, rel;
    if (!d)
        return FALSE;
    n = GlobalSize(h);
    rel = d->fRelease;
    if (!lstrcmpi(item, "StdHostNames")) {
        HostNames((LPSTR)d->Value, n > 4 ? n - 4 : 0);
        ok = TRUE;
    } else if (!item[0] && d->cfFormat == cf_native && n > 4) {
        Clear();
        s_mem = (LPSTR)d;
        s_pos = 4;
        s_left = n - 4;
        s_err = 0;
        ok = !GetBody(0);
        InvalidateRect(g_wnd, NULL, TRUE);
    } else                      /* Zielgeraet, Farben, Groesse: egal      */
        ok = !lstrcmpi(item, "StdTargetDevice") || !lstrcmpi(item, "StdDocDimensions") ||
             !lstrcmpi(item, "StdColorScheme");
    GlobalUnlock(h);
    if (ok && rel)
        GlobalFree(h);
    return ok;
}
static void ItemName(ATOM a, LPSTR s)
{
    s[0] = 0;
    if (a)
        GlobalGetAtomName(a, s, 40);
}
/* Anmeldung: welche Bits? 0 = kennen wir nicht */
static WORD AdvBits(LPCSTR item, int fmt)
{
    WORD b = !lstrcmpi(item, "/Save") ? A_SNAT | A_SPIC : !lstrcmpi(item, "/Close") ? A_CNAT | A_CPIC : 0;
    return fmt == cf_native ? b & (A_SNAT | A_CNAT) : fmt == CF_METAFILEPICT ? b & (A_SPIC | A_CPIC) : 0;
}
static void Ack(HWND to, BOOL ok, WORD what)
{
    PostMessage(to, WM_DDE_ACK, (WPARAM)o1_wnd, MAKELPARAM(ok ? 0x8000 : 0, what));
}

long FAR PASCAL DdeProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    static char item[PATHLEN];
    HWND from = (HWND)wp;
    WORD lo = LOWORD(lp), hi = HIWORD(lp);
    HGLOBAL g;
    LPSTR p;
    BOOL ok;
    if (m == WM_DDE_INITIATE) {
        item[0] = 0;
        if (!lo || !hi || from == h || !GlobalGetAtomName(lo, item, 40) || lstrcmpi(item, "Package"))
            return 0;
        GlobalGetAtomName(hi, item, sizeof(item));
        if (!o1_doc[0] && !ob.refs && !o1_sys &&
            (!lstrcmpi(item, "OLEsystem") || !lstrcmpi(item, "System")))
            o1_sys = from;
        else if (o1_doc[0] && !o1_cli && !lstrcmpi(item, o1_doc)) {
            o1_cli = from;
            o1_adv = 0;
        } else
            return 0;
        SendMessage(from, WM_DDE_ACK, (WPARAM)h, MAKELPARAM(GlobalAddAtom("Package"), GlobalAddAtom(item)));
        return 0;
    }
    if (m < WM_DDE_FIRST || m > WM_DDE_LAST)
        return DefWindowProc(h, m, wp, lp);
    if (!from || (from != o1_sys && from != o1_cli))
        return 0;
    switch (m) {
    case WM_DDE_TERMINATE:
        if (from == o1_sys) {
            o1_sys = 0;
            PostMessage(from, m, (WPARAM)h, 0L);
            if (!o1_doc[0])                     /* nichts bestellt        */
                PostMessage(g_wnd, WM_ENDSRV, 0, 0);
            return 0;
        }
        if (!(o1_adv & O1_GONE))
            PostMessage(from, m, (WPARAM)h, 0L);
        o1_cli = 0;
        o1_adv = 0;
        PostMessage(g_wnd, WM_ENDSRV, 0, 0);
        return 0;
    case WM_DDE_EXECUTE:
        p = hi ? GlobalLock(hi) : 0;
        ok = p && Execute(p, from == o1_sys);
        if (p)
            GlobalUnlock(hi);
        Ack(from, ok, hi);
        return 0;
    case WM_DDE_POKE:
        ItemName(hi, item);
        Ack(from, from == o1_cli && Poke(lo, item), hi);
        return 0;
    case WM_DDE_ADVISE: {
        DDEADVISE FAR *d = lo ? (DDEADVISE FAR *)GlobalLock(lo) : 0;
        WORD b = 0;
        ItemName(hi, item);
        if (d) {
            if (from == o1_cli)
                b = AdvBits(item, d->cfFormat);
            GlobalUnlock(lo);
        }
        o1_adv |= b;
        if (b)
            GlobalFree(lo);
        Ack(from, b != 0, hi);
        return 0;
    }
    case WM_DDE_UNADVISE:
        ItemName(hi, item);
        if (from == o1_cli)
            o1_adv &= ~(lo ? AdvBits(item, lo) : AdvBits(item, cf_native) | AdvBits(item, CF_METAFILEPICT));
        Ack(from, TRUE, hi);
        return 0;
    case WM_DDE_REQUEST:
        ItemName(hi, item);
        g = from == o1_cli && !item[0] && (lo == cf_native || lo == CF_METAFILEPICT) ? DdeData(lo, TRUE) : 0;
        if (!g)
            Ack(from, FALSE, hi);
        else if (!PostMessage(from, WM_DDE_DATA, (WPARAM)h, MAKELPARAM(g, hi)))
            DropData(g);
        return 0;
    case WM_DDE_ACK:                            /* wir verlangen keine    */
        if (hi)
            GlobalDeleteAtom(hi);
        return 0;
    }
    return 0;
}

/* Aenderung an den Container: speichern lassen, Bild neu holen */
static BOOL HasClient(void) { return ob.site || (o1_cli && !(o1_adv & O1_GONE)); }
static void SaveObject(BOOL end)
{
    DdeUpdate(end);
    if (ob.site)
        M(ob.site, 3)(ob.site);
    g_dirty = FALSE;
    if (ob.sink)
        M(ob.sink, 6)(ob.sink);                 /* OnSave                 */
}
static void DropRefs(void)
{
    PU s;
    DdeDrop();
    if ((s = ob.sink) != 0) {
        ob.sink = 0;
        M(s, 7)(s);                             /* OnClose                */
        M(s, 2)(s);
    }
    if ((s = ob.site) != 0) {
        ob.site = 0;
        M(s, 2)(s);
    }
}

/* IOleObject */
static DWORD METH oo_setsite(PU t, PU site)
{
    PU o = ob.site;
    (void)t;
    ob.site = site;
    if (site)
        M(site, 1)(site);
    if (o)
        M(o, 2)(o);
    return 0;
}
static DWORD METH oo_getsite(PU t, PU FAR *pp)
{
    (void)t;
    if ((*pp = ob.site) != 0)
        M(ob.site, 1)(ob.site);
    return 0;
}
static DWORD METH oo_hostnames(PU t, LPCSTR a, LPCSTR b)
{
    (void)t; (void)b;
    if (a && *a) {
        wsprintf(g_line, T("Objekt-Manager - Paket in %s", "Object Packager - Package in %s"), a);
        SetWindowText(g_wnd, g_line);
    }
    return 0;
}
static DWORD METH oo_close(PU t, DWORD how)
{
    (void)t;
    if (how != 1 && g_dirty)                    /* nicht OLECLOSE_NOSAVE  */
        SaveObject(TRUE);
    DropRefs();
    PostMessage(g_wnd, WM_ENDSRV, 0, 0);
    return 0;
}
/* zeigen gleich, sonst holt sich der Container nach dem Aufruf wieder nach
   vorn; starten erst, wenn der Aufruf zurueck ist */
static DWORD METH oo_doverb(PU t, long verb, void FAR *msg, PU act, long li, WORD hwnd, void FAR *rc)
{
    (void)t; (void)msg; (void)act; (void)li; (void)hwnd; (void)rc;
    if (verb == -3) {                           /* OLEIVERB_HIDE          */
        ShowWindow(g_wnd, SW_HIDE);
        return 0;
    }
    if (verb < -2 || verb > 1)
        return verb < 0 ? E_NOTIMPL : 0x00040180UL;     /* S_INVALIDVERB  */
    if (verb)
        Edit();
    else
        PostMessage(g_wnd, WM_DOVERB, 0, 0);
    return 0;
}
static DWORD METH oo_userclsid(PU t, BYTE FAR *c) { (void)t; _fmemcpy(c, clsid, 16); return 0; }
static DWORD METH oo_usertype(PU t, DWORD f, LPSTR FAR *p)
{
    (void)t; (void)f;
    *p = 0;
    return 0x00040000UL;                        /* OLE_S_USEREG           */
}
static DWORD METH oo_getextent(PU t, DWORD asp, long FAR *sz)
{
    HGLOBAL h = Pict();
    METAFILEPICT FAR *m = h ? (METAFILEPICT FAR *)GlobalLock(h) : 0;
    (void)t; (void)asp;
    if (!m)
        return E_FAIL;
    sz[0] = m->xExt;
    sz[1] = m->yExt;
    GlobalUnlock(h);
    FreePict(h);
    return 0;
}
static DWORD METH oo_advise(PU t, PU sink, DWORD FAR *conn)
{
    (void)t;
    if (ob.sink)
        M(ob.sink, 2)(ob.sink);
    ob.sink = sink;
    M(sink, 1)(sink);
    *conn = 1;
    return 0;
}
static DWORD METH oo_unadvise(PU t, DWORD c)
{
    PU s = ob.sink;
    (void)t; (void)c;
    ob.sink = 0;
    if (s)
        M(s, 2)(s);
    return 0;
}
static DWORD METH oo_misc(PU t, DWORD asp, DWORD FAR *st) { (void)t; (void)asp; *st = 0; return 0; }

static const MF vt_oo[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)oo_setsite, (MF)oo_getsite, (MF)oo_hostnames,
    (MF)oo_close, (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)notimpl, (MF)oo_doverb,
    (MF)notimpl, (MF)ok0, (MF)ok0, (MF)oo_userclsid, (MF)oo_usertype, (MF)notimpl,
    (MF)oo_getextent, (MF)oo_advise, (MF)oo_unadvise, (MF)notimpl, (MF)oo_misc, (MF)notimpl
};

/* IPersistStorage */
static DWORD METH ps_isdirty(PU t) { (void)t; return g_dirty ? 0 : 1; }
static DWORD METH ps_initnew(PU t, PU stg) { (void)t; (void)stg; Clear(); g_dirty = TRUE; return 0; }
static DWORD METH ps_load(PU t, PU stg) { (void)t; return LoadFrom(stg); }
static DWORD METH ps_save(PU t, PU stg, BOOL same) { (void)t; (void)same; return SaveTo(stg); }
static DWORD METH ps_done(PU t, PU stg) { (void)t; (void)stg; g_dirty = FALSE; return 0; }
static const MF vt_ps[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)oo_userclsid, (MF)ps_isdirty, (MF)ps_initnew,
    (MF)ps_load, (MF)ps_save, (MF)ps_done, (MF)ok0
};

/* IPersistFile: OleCreateFromFile verpackt die Datei */
static DWORD METH pf_load(PU t, LPCSTR fn, DWORD mode)
{
    (void)t; (void)mode;
    if (!Import(fn))
        return 0x80030002UL;                    /* STG_E_FILENOTFOUND     */
    g_dirty = TRUE;
    return 0;
}
static const MF vt_pf[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)oo_userclsid, (MF)ps_isdirty, (MF)pf_load, (MF)notimpl,
    (MF)ok0, (MF)notimpl
};

/* IDataObject: Bild; fuer die Ablage dazu das Paket selbst */
struct fe { WORD cf; void FAR *ptd; DWORD asp; long li; DWORD tymed; };
static struct fe fes[3] = {
    { 0, 0, 1, -1, T_ISTORAGE }, { 0, 0, 1, -1, T_HGLOBAL }, { CF_METAFILEPICT, 0, 1, -1, T_MFPICT }
};
static DWORD METH do_getdata(PU t, struct fe FAR *f, DWORD FAR *md)
{
    HGLOBAL h;
    BYTE FAR *p;
    (void)t;
    md[0] = md[1] = md[2] = 0;
    if (f->cf == CF_METAFILEPICT && (f->tymed & T_MFPICT)) {
        if (!(h = Pict()))
            return E_OUTOFMEMORY;
        md[0] = T_MFPICT;
        md[1] = h;
        return 0;
    }
    if (f->cf == cf_desc && (f->tymed & T_HGLOBAL)) {   /* OBJECTDESCRIPTOR */
        LPCSTR nm = T("Paket", "Package");
        WORD n = lstrlen(nm) + 1;
        if (!(h = GlobalAlloc(GHND | GMEM_SHARE, 52 + n)))
            return E_OUTOFMEMORY;
        p = (BYTE FAR *)GlobalLock(h);
        *(DWORD FAR *)p = 52 + n;
        _fmemcpy(p + 4, clsid, 16);
        *(DWORD FAR *)(p + 20) = 1;             /* DVASPECT_CONTENT       */
        oo_getextent(0, 1, (long FAR *)(p + 24));
        *(DWORD FAR *)(p + 44) = 52;            /* Name der Klasse        */
        lstrcpy((LPSTR)p + 52, nm);
        GlobalUnlock(h);
        md[0] = T_HGLOBAL;
        md[1] = h;
        return 0;
    }
    return DV_E_FORMATETC;
}
static DWORD METH do_gethere(PU t, struct fe FAR *f, DWORD FAR *md)
{
    (void)t;
    if (f->cf != cf_src || !(f->tymed & T_ISTORAGE) || !md[1])
        return DV_E_FORMATETC;
    WriteClassStg((PU)md[1], clsid);
    return SaveTo((PU)md[1]);
}
static DWORD METH do_query(PU t, struct fe FAR *f)
{
    WORD i;
    (void)t;
    for (i = 0; i < 3; i++)
        if (fes[i].cf == f->cf && (fes[i].tymed & f->tymed))
            return 0;
    return DV_E_FORMATETC;
}
static struct { const void FAR *vt; WORD refs, pos; } en;
static DWORD METH en_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    *pv = 0;
    if (!is_iid(r, 0) && !is_iid(r, 0x103))
        return E_NOINTERFACE;
    *pv = t;
    en.refs++;
    return 0;
}
static DWORD METH en_add(PU t) { (void)t; return ++en.refs; }
static DWORD METH en_rel(PU t) { (void)t; return --en.refs; }
static DWORD METH en_next(PU t, DWORD n, struct fe FAR *a, DWORD FAR *got)
{
    DWORD k = 0;
    (void)t;
    for (; k < n && en.pos < 3; k++)
        _fmemcpy(a + k, (void FAR *)&fes[en.pos++], sizeof(struct fe));
    if (got)
        *got = k;
    return k == n ? 0 : 1;
}
static DWORD METH en_skip(PU t, DWORD n)
{
    (void)t;
    if (n > (DWORD)(3 - en.pos)) {
        en.pos = 3;
        return 1;
    }
    en.pos += (WORD)n;
    return 0;
}
static DWORD METH en_reset(PU t) { (void)t; en.pos = 0; return 0; }
static const MF vt_en[] = {
    (MF)en_qi, (MF)en_add, (MF)en_rel, (MF)en_next, (MF)en_skip, (MF)en_reset, (MF)notimpl
};
static DWORD METH do_enum(PU t, DWORD dir, PU FAR *pp)
{
    (void)t;
    *pp = 0;
    if (dir != 1)
        return E_NOTIMPL;
    en.pos = 0;
    en.refs++;
    *pp = (PU)&en;
    return 0;
}
static const MF vt_do[] = {
    (MF)qi, (MF)addref, (MF)release, (MF)do_getdata, (MF)do_gethere, (MF)do_query, (MF)notimpl,
    (MF)notimpl, (MF)do_enum, (MF)notimpl, (MF)notimpl, (MF)notimpl
};

/* IClassFactory */
static DWORD METH cf_qi(PU t, const BYTE FAR *r, PU FAR *pv)
{
    *pv = is_iid(r, 0) || is_iid(r, 1) ? t : (PU)0;
    return *pv ? 0 : E_NOINTERFACE;
}
static DWORD METH cf_one(PU t) { (void)t; return 1; }
static DWORD METH cf_create(PU t, PU outer, const BYTE FAR *riid, PU FAR *pv)
{
    (void)t;
    if (outer)
        return 0x80040110UL;                    /* CLASS_E_NOAGGREGATION  */
    return qi(0, riid, pv);
}
static DWORD METH cf_lock(PU t, BOOL l) { (void)t; (void)l; return 0; }
static const MF vt_cf[] = { (MF)cf_qi, (MF)cf_one, (MF)cf_one, (MF)cf_create, (MF)cf_lock };
static const void FAR *cf = (const void FAR *)vt_cf;

/* ---- Aktivieren ---- */
/* Groesse und Zeit der Arbeitsdatei als eine Zahl, 0 = gerade gesperrt */
extern DWORD FileTime(HFILE f);
#pragma aux FileTime = "mov ax,5700h" "int 21h" "mov ax,cx" parm [bx] value [dx ax] modify [cx];
static DWORD Stamp(void)
{
    HFILE f = _lopen(g_tmp, OF_READ | OF_SHARE_DENY_NONE);
    DWORD s;
    if (f == HFILE_ERROR)
        return 0;
    s = FileTime(f) + ((DWORD)_llseek(f, 0L, 2) << 5);
    _lclose(f);
    return s ? s : 1;
}
static void Watch(BOOL last)
{
    DWORD s, n;
    HGLOBAL h;
    if (!g_tmp[0] || !(s = Stamp()))
        return;
    /* erst, wenn sie eine Runde lang gleich blieb: sonst schreibt das
       Programm vielleicht noch */
    if (s != g_stamp && (last || s == g_seen) && (h = ReadAll(g_tmp, (DWORD FAR *)&n)) != 0) {
        GlobalFree(g_data);
        g_data = h;
        g_len = n;
        g_stamp = s;
        g_dirty = TRUE;
        InvalidateRect(g_wnd, NULL, TRUE);
        if (g_embed)
            SaveObject(last);
    }
    g_seen = s;
}
static void EndRun(void)
{
    OFSTRUCT of;
    if (g_tmp[0]) {
        Watch(TRUE);
        KillTimer(g_wnd, T_WATCH);
        OpenFile(g_tmp, &of, OF_DELETE);
        g_tmp[0] = 0;
    }
    g_run = 0;
}

static BOOL IsProg(LPCSTR e)
{
    static const char l[] = "EXE\0COM\0BAT\0CMD\0PIF\0SCR\0";
    const char *p;
    for (p = l; *p; p += 4)
        if (!lstrcmpi(e, p))
            return TRUE;
    return FALSE;
}

/* Name der Arbeitsdatei: wie das Original, solange er in TEMP frei ist */
static BOOL TempName(void)
{
    OFSTRUCT of;
    LPSTR b = Base(g_src), e = Ext(g_src);
    WORD i, n;
    GetTempFileName(0, "pkg", 0, g_tmp);        /* legt die Datei an      */
    OpenFile(g_tmp, &of, OF_DELETE);
    n = (WORD)(Base(g_tmp) - (LPSTR)g_tmp);
    if (*b && lstrlen(b) < 13) {
        lstrcpy(g_path, g_tmp);
        lstrcpy(g_path + n, b);
        if (OpenFile(g_path, &of, OF_EXIST) == HFILE_ERROR) {
            lstrcpy(g_tmp, g_path);
            return TRUE;
        }
    }
    i = (WORD)(Ext(g_tmp) - (LPSTR)g_tmp);
    if (!g_tmp[i] || lstrlen(e) > 3)
        return g_tmp[i] != 0;
    lstrcpy(g_tmp + i, e);
    return TRUE;
}

static void Edit(void)
{
    ShowWindow(g_wnd, SW_SHOWNORMAL);
    BringWindowToTop(g_wnd);
    if (ob.site)
        M(ob.site, 7)(ob.site, TRUE);           /* OnShowWindow           */
}

static void Activate(void)
{
    UINT r;
    LPCSTR what = g_type == PK_CMD ? (LPCSTR)g_cmd : Base(g_src);
    if (g_tmp[0]) {                             /* schon offen            */
        if (g_run && GetModuleUsage(g_run))
            return;
        EndRun();
    }
    if (g_type == PK_NONE) {
        Edit();
        return;
    }
    /* ein Dokument kann von Fremden stammen: Programme nur auf Nachfrage */
    if (g_type == PK_CMD || IsProg(Ext(g_src))) {
        wsprintf(g_line, T("Dieses Paket startet ein Programm:\n\n%s\n\nJetzt starten?",
                           "This package starts a program:\n\n%s\n\nStart it now?"), what);
        if (Box(g_line, MB_YESNO | MB_ICONQUESTION) != IDYES)
            goto ende;
    }
    if (g_type == PK_CMD) {
        r = WinExec(g_cmd, SW_SHOWNORMAL);
    } else {
        if (!TempName() || !WriteAll(g_tmp)) {
            g_tmp[0] = 0;
            Box(T("Die Datei l\xE4\xDFt sich nicht anlegen (TEMP voll?).",
                  "The file cannot be created (TEMP full?)."), MB_OK | MB_ICONEXCLAMATION);
            goto ende;
        }
        g_stamp = g_seen = Stamp();
        r = (UINT)ShellExecute(g_wnd, NULL, g_tmp, NULL, NULL, SW_SHOWNORMAL);
    }
    if (r <= 32) {
        if (r == 31)
            wsprintf(g_line, T("F\xFCr %s ist kein Programm zugeordnet.",
                               "No application is associated with %s."), what);
        else
            wsprintf(g_line, T("%s l\xE4\xDFt sich nicht starten.", "Cannot start %s."), what);
        EndRun();
        Box(g_line, MB_OK | MB_ICONEXCLAMATION);
        goto ende;
    }
    if (g_type == PK_FILE) {
        g_run = GetModuleUsage((HINSTANCE)r) ? (HINSTANCE)r : 0;
        SetTimer(g_wnd, T_WATCH, 1000, NULL);
        return;                                 /* weiter in WM_TIMER     */
    }
ende:
    if (g_embed && !IsWindowVisible(g_wnd))
        PostMessage(g_wnd, WM_ENDSRV, 0, 0);
}

/* ---- Dialoge ---- */
static LPCSTR in_title, in_text;
static LPSTR in_buf;
static WORD in_max;
static void Center(HWND h)
{
    RECT r, q;
    GetWindowRect(h, &r);
    GetWindowRect(g_wnd, &q);
    r.right -= r.left;
    r.bottom -= r.top;
    r.left = (q.left + q.right - r.right) / 2;
    r.top = (q.top + q.bottom - r.bottom) / 2;
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    SetWindowPos(h, NULL, r.left, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}
BOOL FAR PASCAL InputProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        SetWindowText(h, in_title);
        SetDlgItemText(h, 10, in_text);
        SetDlgItemText(h, IDCANCEL, T("Abbrechen", "Cancel"));
        SendDlgItemMessage(h, 11, EM_LIMITTEXT, in_max - 1, 0);
        SetDlgItemText(h, 11, in_buf);
        Center(h);
        return TRUE;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            GetDlgItemText(h, 11, in_buf, in_max);
        EndDialog(h, wp == IDOK);
        return TRUE;
    }
    return FALSE;
}
static BOOL Dialog(LPCSTR name, DLGPROC fn)
{
    DLGPROC p = (DLGPROC)MakeProcInstance((FARPROC)fn, g_inst);
    int r = DialogBox(g_inst, name, g_wnd, p);
    FreeProcInstance((FARPROC)p);
    return r == 1;
}
static BOOL Input(LPCSTR title, LPCSTR text, LPSTR buf, WORD max)
{
    in_title = title;
    in_text = text;
    in_buf = buf;
    in_max = max;
    return Dialog("INPUTDLG", InputProc);
}

static BOOL FileDlg(BOOL save, LPSTR f, int n, LPCSTR title, BOOL icons)
{
    static OPENFILENAME o;
    static char flt[100];
    int i;
    lstrcpy(flt, icons ? T("Symbole (*.EXE;*.DLL;*.ICO)|*.EXE;*.DLL;*.ICO|", "Icons (*.EXE;*.DLL;*.ICO)|*.EXE;*.DLL;*.ICO|")
                       : (LPCSTR)"");
    lstrcat(flt, T("Alle Dateien (*.*)|*.*|", "All Files (*.*)|*.*|"));
    for (i = 0; flt[i]; i++)
        if (flt[i] == '|')
            flt[i] = 0;
    flt[i + 1] = 0;
    memset(&o, 0, sizeof(o));
    o.lStructSize = sizeof(o);
    o.hwndOwner = GetActiveWindow();      /* auch ueber dem Symboldialog */
    o.lpstrFilter = flt;
    o.nFilterIndex = 1;
    o.lpstrFile = f;
    o.nMaxFile = n;
    o.lpstrTitle = title;
    o.Flags = OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileName(&o) : GetOpenFileName(&o);
}

/* Symbol waehlen: Liste aller Symbole einer Datei */
static char ic_file[PATHLEN], ic_new[PATHLEN];
static WORD ic_idx;
static void IconClear(HWND l)
{
    int i, n = (int)SendMessage(l, LB_GETCOUNT, 0, 0);
    for (i = 0; i < n; i++)
        DestroyIcon((HICON)SendMessage(l, LB_GETITEMDATA, i, 0));
    SendMessage(l, LB_RESETCONTENT, 0, 0);
}
static BOOL IconFill(HWND h)
{
    HWND l = GetDlgItem(h, 12);
    WORD i, n;
    HICON c;
    GetDlgItemText(h, 11, ic_new, sizeof(ic_new));
    AnsiUpper(ic_new);
    if (!lstrcmp(ic_new, ic_file))
        return TRUE;
    n = (WORD)ExtractIcon(g_inst, ic_new, (UINT)-1);
    if (!n) {
        wsprintf(g_line, T("%s enth\xE4lt keine Symbole.", "%s contains no icons."), (LPSTR)ic_new);
        MessageBox(h, g_line, TITLE, MB_OK | MB_ICONEXCLAMATION);
        SetDlgItemText(h, 11, ic_file);
        return FALSE;
    }
    lstrcpy(ic_file, ic_new);
    IconClear(l);
    for (i = 0; i < n && i < 100; i++) {
        c = ExtractIcon(g_inst, ic_file, i);
        if (c > (HICON)1)
            SendMessage(l, LB_ADDSTRING, 0, (LPARAM)(DWORD)(WORD)c);
    }
    SendMessage(l, LB_SETCURSEL, 0, 0);
    return TRUE;
}
BOOL FAR PASCAL IconProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_INITDIALOG:
        SetWindowText(h, T("Symbol einf\xFCgen", "Insert Icon"));
        SetDlgItemText(h, 10, T("&Datei:", "&File Name:"));
        SetDlgItemText(h, IDCANCEL, T("Abbrechen", "Cancel"));
        SetDlgItemText(h, 13, T("D&urchsuchen", "&Browse..."));
        SetDlgItemText(h, 11, ic_file);
        SendDlgItemMessage(h, 12, LB_SETCOLUMNWIDTH, GetSystemMetrics(SM_CXICON) + 12, 0);
        ic_file[0] = 0;
        IconFill(h);
        SendDlgItemMessage(h, 12, LB_SETCURSEL, ic_idx, 0);
        Center(h);
        return TRUE;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT FAR *)lp)->itemHeight = GetSystemMetrics(SM_CYICON) + 8;
        return TRUE;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT FAR *d = (DRAWITEMSTRUCT FAR *)lp;
        HBRUSH b = CreateSolidBrush(GetSysColor(d->itemState & ODS_SELECTED ? COLOR_HIGHLIGHT : COLOR_WINDOW));
        FillRect(d->hDC, &d->rcItem, b);
        DeleteObject(b);
        if ((int)d->itemID >= 0)
            DrawIcon(d->hDC, d->rcItem.left + 6, d->rcItem.top + 4, (HICON)LOWORD(d->itemData));
        if (d->itemState & ODS_FOCUS)
            DrawFocusRect(d->hDC, &d->rcItem);
        return TRUE;
    }
    case WM_COMMAND:
        if (wp == 13) {
            lstrcpy(ic_new, ic_file);
            if (FileDlg(FALSE, ic_new, sizeof(ic_new), T("Symbol suchen", "Browse"), TRUE)) {
                SetDlgItemText(h, 11, ic_new);
                IconFill(h);
            }
            return TRUE;
        }
        if (wp == 12 && HIWORD(lp) == LBN_DBLCLK)
            wp = IDOK;
        if (wp == IDOK) {
            GetDlgItemText(h, 11, ic_new, sizeof(ic_new));
            if (lstrcmpi(ic_new, ic_file)) {    /* erst zeigen            */
                IconFill(h);
                return TRUE;
            }
            ic_idx = (WORD)SendDlgItemMessage(h, 12, LB_GETCURSEL, 0, 0);
        }
        if (wp == IDOK || wp == IDCANCEL) {
            IconClear(GetDlgItem(h, 12));
            EndDialog(h, wp == IDOK);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/* ---- Fenster ---- */
static void Changed(void)
{
    g_dirty = TRUE;
    NewIcon();
    InvalidateRect(g_wnd, NULL, TRUE);
}

static void Paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r, a, b;
    WORD bh = HIWORD(GetDialogBaseUnits()) + 10, top = bh + 8;
    HBRUSH w = CreateSolidBrush(GetSysColor(COLOR_WINDOW));
    HGDIOBJ op, ob2;
    int cx = GetSystemMetrics(SM_CXICON), cy = GetSystemMetrics(SM_CYICON), y;
    GetClientRect(h, &r);
    a = r;
    a.left = 6; a.top = top; a.right = r.right / 2 - 3; a.bottom -= 6;
    b = a;
    b.left = r.right / 2 + 3; b.right = r.right - 6;
    op = SelectObject(dc, GetStockObject(BLACK_PEN));
    ob2 = SelectObject(dc, w);
    Rectangle(dc, a.left, a.top, a.right, a.bottom);
    Rectangle(dc, b.left, b.top, b.right, b.bottom);
    SelectObject(dc, op);
    SelectObject(dc, ob2);
    DeleteObject(w);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    TextOut(dc, 8, 9, T("Darstellung", "Appearance"), lstrlen(T("Darstellung", "Appearance")));
    TextOut(dc, b.left + 2, 9, T("Inhalt", "Content"), lstrlen(T("Inhalt", "Content")));
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    if (g_type) {
        y = (a.top + a.bottom - cy - 20) / 2;
        if (y < a.top + 4)
            y = a.top + 4;
        IntersectClipRect(dc, a.left + 1, a.top + 1, b.right - 1, a.bottom - 1);
        if (g_icon)
            DrawIcon(dc, (a.left + a.right - cx) / 2, y, g_icon);
        a.left += 4; a.right -= 4;
        a.top = y + cy + 4;
        DrawText(dc, g_label, -1, &a, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
        if (g_type == PK_FILE)
            wsprintf(g_line, T("Kopie von %s\n%ld Byte", "Copy of %s\n%ld bytes"), Base(g_src), g_len);
        else
            wsprintf(g_line, T("Befehlszeile:\n%s", "Command line:\n%s"), (LPSTR)g_cmd);
        b.left += 6; b.right -= 6;
        b.top = y;
        DrawText(dc, g_line, -1, &b, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    EndPaint(h, &ps);
}

/* Fenster schliessen: im Dokument aktualisieren? FALSE = doch nicht */
static BOOL Leave(void)
{
    int r;
    if (g_embed && g_dirty && HasClient()) {
        r = Box(T("Das Paket wurde ge\xE4ndert.\n\nIm Dokument aktualisieren?",
                  "The package has been changed.\n\nUpdate it in the document?"),
                MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL)
            return FALSE;
        if (r == IDYES)
            SaveObject(TRUE);
    }
    return TRUE;
}

static void Command(HWND h, WORD id)
{
    static char old[PATHLEN];
    switch (id) {
    case ID_NEW:
        Clear();
        Changed();
        break;
    case ID_UPDATE:
        SaveObject(FALSE);
        break;
    case ID_IMPORT:
        g_path[0] = 0;
        if (FileDlg(FALSE, g_path, sizeof(g_path), T("Datei importieren", "Import File"), FALSE)) {
            SetCursor(LoadCursor(NULL, IDC_WAIT));
            lstrcpy(old, g_path);
            if (!Import(old))
                Box(T("Die Datei l\xE4\xDFt sich nicht lesen oder ist zu gro\xDF.",
                      "The file cannot be read or is too large."), MB_OK | MB_ICONEXCLAMATION);
            else
                Changed();
        }
        break;
    case ID_EXPORT:
        lstrcpy(old, Base(g_src));
        if (FileDlg(TRUE, old, sizeof(old), T("Inhalt speichern", "Save Contents"), FALSE) && !WriteAll(old))
            Box(T("Fehler beim Schreiben (Datentr\xE4ger voll?).", "Error writing the file (disk full?)."),
                MB_OK | MB_ICONEXCLAMATION);
        break;
    case ID_EXIT:
        PostMessage(h, WM_CLOSE, 0, 0);
        break;
    case ID_COPY:
        if (!OleSetClipboard((PU)&ob.vt_do))
            OleFlushClipboard();                /* spaetere Aenderungen nicht */
        else
            Box(T("Die Zwischenablage ist belegt.", "The clipboard is in use."), MB_OK | MB_ICONEXCLAMATION);
        break;
    case ID_LABEL:
        if (Input(T("Beschriftung", "Label"), T("&Beschriftung:", "&Label:"), g_label, sizeof(g_label)))
            Changed();
        break;
    case ID_CMD:
        lstrcpy(g_line, g_type == PK_CMD ? (LPSTR)g_cmd : (LPSTR)"");
        if (Input(T("Befehlszeile", "Command Line"), T("&Befehl:", "&Command:"), g_line, sizeof(g_cmd)) &&
            g_line[0]) {
            static char cmd[sizeof(g_cmd)];
            BOOL first = g_type != PK_CMD;
            lstrcpy(cmd, g_line);
            if (first) {
                Clear();
                lstrcpyn(g_label, cmd, sizeof(g_label));
            }
            lstrcpy(g_cmd, cmd);
            g_type = PK_CMD;
            Changed();
        }
        break;
    case ID_ICON:
        lstrcpy(ic_file, g_ifile[0] ? g_ifile : "PROGMAN.EXE");
        ic_idx = g_ifile[0] ? g_iidx : 0;
        if (Dialog("ICONDLG", IconProc)) {
            lstrcpy(g_ifile, ic_file);
            g_iidx = ic_idx;
            Changed();
        }
        break;
    case ID_RUN:
        Activate();
        break;
    case AT_IDHELP:
        AtHelp(h, HLP_PACKAGER);
        break;
    case ID_INFO:
        MessageBox(h, T("Objekt-Manager - verpackt eine Datei oder einen Befehl als\n"
                        "Symbol, das sich in ein Dokument einf\xFCgen l\xE4\xDFt.",
                        "Object Packager - wraps a file or a command in an icon\n"
                        "that can be inserted into a document."), "Info", MB_OK | MB_ICONINFORMATION);
        break;
    }
}

long FAR PASCAL WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_SIZE: {
        int w = LOWORD(lp), bh = HIWORD(GetDialogBaseUnits()) + 10;
        MoveWindow(g_bi, w / 2 - 3 - 80, 4, 80, bh, TRUE);
        MoveWindow(g_bf, w - 6 - 100, 4, 100, bh, TRUE);
        InvalidateRect(h, NULL, TRUE);
        return 0;
    }
    case WM_PAINT:
        Paint(h);
        return 0;
    case WM_INITMENUPOPUP: {
        UINT any = g_type ? MF_ENABLED : MF_GRAYED;
        HMENU p = (HMENU)wp;
        EnableMenuItem(p, ID_UPDATE, HasClient() ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(p, ID_EXPORT, g_type == PK_FILE ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(p, ID_COPY, any);
        EnableMenuItem(p, ID_LABEL, any);
        EnableMenuItem(p, ID_ICON, any);
        EnableMenuItem(p, ID_RUN, any);
        return 0;
    }
    case WM_COMMAND:
        if ((wp == ID_ICON && !g_type))
            return 0;
        Command(h, wp);
        return 0;
    case WM_DOVERB:
        Activate();
        return 0;
    case WM_TIMER:
        if (wp == T_END) {                      /* Kunde schweigt         */
            DestroyWindow(h);
            return 0;
        }
        Watch(FALSE);
        if (g_run && !GetModuleUsage(g_run)) {  /* Programm beendet       */
            EndRun();
            if (g_embed && !IsWindowVisible(h)) {
                DropRefs();
                PostMessage(h, WM_ENDSRV, 0, 0);
            }
        }
        return 0;
    case WM_QUERYENDSESSION:
        return Leave();
    case WM_CLOSE:
        if (!Leave())
            return 0;
        if (g_embed) {
            ShowWindow(h, SW_HIDE);
            if (g_tmp[0])                       /* laeuft noch: im Hintergrund */
                return 0;
            DropRefs();
        }
        Quit();
        return 0;
    case WM_ENDSRV:
        if (!g_embed || (IsWindowVisible(h) && HasClient()))
            return 0;
        EndRun();
        DropRefs();
        Quit();
        return 0;
    case WM_DESTROY:
        EndRun();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG msg;
    HMENU mb, p;
    HWND h;
    LPSTR s, file = 0;
    g_inst = inst;
    g_en = IsEnglish();
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = (WNDPROC)WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "PackagerWndClass";
    if (!prev && !RegisterClass(&wc))
        return 1;
    wc.lpfnWndProc = (WNDPROC)DdeProc;
    wc.lpszClassName = "PackagerDdeClass";
    if (!prev && !RegisterClass(&wc))
        return 1;
    for (s = cmd; *s; s++)                      /* "/Embedding", "-Embedding" */
        if ((*s == '/' || *s == '-') && (s[1] | 32) == 'e' && (s[2] | 32) == 'm') {
            g_embed = TRUE;
            while (*s && *s != ' ')
                s++;
            while (*s == ' ')
                s++;
            file = s;                         /* OLE 1: verpacken       */
            break;
        }
    mb = CreateMenu();
    p = CreatePopupMenu();
    if (!g_embed)
        AppendMenu(p, MF_STRING, ID_NEW, T("&Neu", "&New"));
    else
        AppendMenu(p, MF_STRING, ID_UPDATE, T("&Aktualisieren", "&Update"));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_IMPORT, T("&Importieren...", "&Import..."));
    AppendMenu(p, MF_STRING, ID_EXPORT, T("Inhalt &speichern...", "&Save Contents..."));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_EXIT, T("&Beenden", "E&xit"));
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Datei", "&File"));
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, ID_COPY, T("Paket &kopieren", "&Copy Package"));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_LABEL, T("&Beschriftung...", "&Label..."));
    AppendMenu(p, MF_STRING, ID_CMD, T("Befehls&zeile...", "Command &Line..."));
    AppendMenu(p, MF_STRING, ID_ICON, T("&Symbol einf\xFCgen...", "&Insert Icon..."));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_RUN, T("Inhalt &aktivieren", "&Activate Contents"));
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Bearbeiten", "&Edit"));
    p = CreatePopupMenu();
    AppendMenu(p, MF_STRING, AT_IDHELP, T("&Inhalt\tF1", "&Index\tF1"));
    AppendMenu(p, MF_SEPARATOR, 0, 0);
    AppendMenu(p, MF_STRING, ID_INFO, "I&nfo...");
    AppendMenu(mb, MF_POPUP, (UINT)p, T("&Hilfe", "&Help"));
    h = g_wnd = CreateWindow("PackagerWndClass", TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, 0, 460, 230, NULL, mb, inst, NULL);
    if (!h)
        return 1;
    g_bi = CreateWindow("BUTTON", T("&Symbol...", "&Icon..."), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        0, 0, 80, 26, h, (HMENU)ID_ICON, inst, NULL);
    g_bf = CreateWindow("BUTTON", T("&Importieren", "I&mport"), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        0, 0, 100, 26, h, (HMENU)ID_IMPORT, inst, NULL);
    ob.vt_oo = (const void FAR *)vt_oo;
    ob.vt_ps = (const void FAR *)vt_ps;
    ob.vt_do = (const void FAR *)vt_do;
    ob.vt_pf = (const void FAR *)vt_pf;
    en.vt = (const void FAR *)vt_en;
    cf_src = fes[0].cf = RegisterClipboardFormat("Embed Source");
    cf_desc = fes[1].cf = RegisterClipboardFormat("Object Descriptor");
    Clear();
    OleInitialize(0);
    if (g_embed) {                              /* LOCAL_SERVER, SINGLEUSE */
        CoRegisterClassObject(clsid, (PU)&cf, 4L, 0L, (DWORD FAR *)&regno);
        cf_native = RegisterClipboardFormat("Native");
        if (*file && lstrlen(file) < PATHLEN && Import(file)) {
            lstrcpy(o1_doc, file);
            g_dirty = TRUE;
        }
        o1_wnd = CreateWindow("PackagerDdeClass", "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    } else {
        ob.refs = 1;
        ShowWindow(h, show);
        UpdateWindow(h);
        while (*cmd == ' ')
            cmd++;
        if (*cmd && Import(cmd))
            Changed();
    }
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1)
            AtHelp(h, HLP_PACKAGER);
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    if (regno)
        CoRevokeClassObject(regno);
    OleUninitialize();
    return msg.wParam;
}
