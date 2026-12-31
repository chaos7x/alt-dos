/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Standarddialoge (COMMDLG): Datei oeffnen/speichern, Suchen;
 * Drucken: PrintDlg in print.c.
 * Schnittstelle wie COMMDLG.DLL von Windows 3.1 (OPENFILENAME, FINDREPLACE,
 * Nachricht "commdlg_FindReplace"); Aufbau und Aussehen eigener Entwurf.
 */
#include "gui.h"
#include "ttf.h"

HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL API DeleteObject(HGDIOBJ o);
HBRUSH API CreateSolidBrush(DWORD c);
DWORD API GetSysColor(short i);
DWORD API SetTextColor(HDC h, DWORD c);
HGDIOBJ API CreateFontIndirect(const void FAR *lf);
short API DrawText(HDC dc, LPCSTR s, short n, LPRECT r, WORD fmt);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
HGDIOBJ API GetStockObject(short i);
BOOL API TextOut(HDC h, short x, short y, LPCSTR s, short n);
DWORD API GetTextExtent(HDC h, LPCSTR s, short n);
short API AnsiToOem(LPCSTR a, LPSTR o);
BOOL API OemToAnsi(LPCSTR o, LPSTR a);
void sb_show(HWND h, WORD bar, int on);         /* user.c */
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC dc);
void  API GetClientRect(HWND h, LPRECT r);
static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }

#define WM_COMMAND  0x0111
#define IDOK        1
#define IDCANCEL    2
#define WS_BORDER   0x00800000UL
#define WS_VSCROLL  0x00200000UL
#define WS_GROUP    0x00020000UL
#define WS_TABSTOP  0x00010000UL
#define LBS_NOTIFY  0x0001
#define LBS_SORT    0x0002
#define ES_AUTOHSCROLL 0x0080
#define BS_DEFPUSH  0x0001
#define BS_AUTOCHECK 0x0003
#define BS_GROUPBOX 0x0007
#define BS_AUTORADIO 0x0009
#define LB_ADDSTRING 0x0401
#define LB_INSERTSTRING 0x0402
#define LB_RESETCONTENT 0x0405
#define LB_GETSEL    0x0408
#define LB_GETCURSEL 0x0409
#define LB_GETTEXT  0x040A
#define LB_GETCOUNT 0x040C
#define LB_GETSELCOUNT 0x0411
#define BM_GETCHECK 0x0400
#define BM_SETCHECK 0x0401

BOOL API ShowWindow(HWND h, short cmd);
WORD API RegisterWindowMessage(LPCSTR name);
void API PostQuitMessage(short code);
short API GetWindowTextLength(HWND h);
BOOL API IsWindowVisible(HWND h);
BOOL API EnableWindow(HWND h, BOOL on);

DWORD cderr;                            /* auch print.c */
DWORD API CommDlgExtendedError(void) { return cderr; }

short API GetFileTitle(LPCSTR path, LPSTR buf, WORD n)
{
    LPCSTR p = path, s = path;
    for (; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':')
            s = p + 1;
    if (fstrlen(s) + 1 > n)
        return fstrlen(s) + 1;
    fstrncpy(buf, s, n);
    return 0;
}

/* ---- Stand je Dialog ----
   Die Dialogprozeduren arbeiten mit statischen Feldern (fd, cl, cf, fr; in
   print.c pg). Mehrere Programme haben aber zugleich einen Standarddialog
   offen, und ein Programm oeffnet aus dem Haken des einen den naechsten.
   Jeder Dialog hat deshalb eine Ablage in einem eigenen Segment, und die
   Prozedur holt beim Eintritt die seine (st_use) - auch nach allem, was
   an andere Programme abgeben kann (Haken, Meldungen). */
static struct { struct stk FAR *k; HWND d; WORD sel; BYTE task; } __far stb[24];
static short st_find(struct stk FAR *k, HWND d)
{
    short i;
    for (i = 0; i < 24; i++)
        if (stb[i].sel && stb[i].k == k && stb[i].d == d)
            return i;
    return -1;
}
static void st_copy(struct stk FAR *k, short i, int rein)
{
    BYTE FAR *b = (BYTE FAR *)MKFP(stb[i].sel, 0);
    if (rein) {
        fmemcpy(k->p, b, k->n);
        if (k->n2) fmemcpy(k->p2, b + k->n, k->n2);
    } else {
        fmemcpy(b, k->p, k->n);
        if (k->n2) fmemcpy(b + k->n, k->p2, k->n2);
    }
}
/* neuer Dialog: Ablage anlegen, das Fenster dazu kommt mit seiner ersten
   Nachricht. 0 = kein Speicher */
int st_new(struct stk FAR *k)
{
    short i, f = -1;
    if (k->cur && (i = st_find(k, k->cur)) >= 0)
        st_copy(k, i, 0);
    k->cur = 0;
    for (i = 0; i < 24; i++)
        if (!stb[i].sel && f < 0)
            f = i;
    if (f < 0 || (stb[f].sel = seg_new(k->n + k->n2)) == 0) {
        cderr = 9;                              /* CDERR_MEMALLOCFAILURE */
        return 0;
    }
    stb[f].k = k;
    stb[f].task = (BYTE)(own_task() + 1);
    stb[f].d = k->cur = ST_PEND;
    return 1;
}
/* Stand des Dialogs d einsetzen; 0 = gehoert nicht (mehr) zu k */
int st_use(struct stk FAR *k, HWND d)
{
    short i, o;
    if (!d)
        return 0;
    if (k->cur == d)
        return 1;
    if ((i = st_find(k, d)) < 0) {
        if (d == ST_PEND || (i = st_find(k, ST_PEND)) < 0)
            return 0;
        stb[i].d = d;
        if (k->cur == ST_PEND) {
            k->cur = d;
            return 1;
        }
    }
    if (k->cur && (o = st_find(k, k->cur)) >= 0)
        st_copy(k, o, 0);
    st_copy(k, i, 1);
    k->cur = d;
    return 1;
}
void st_end(struct stk FAR *k, HWND d)
{
    short i = st_find(k, d);
    if (i >= 0) {
        seg_del(stb[i].sel);
        stb[i].sel = 0;
    }
    if (k->cur == d)
        k->cur = 0;
}

/* Programm t ist zu Ende (krnl.c), seine Dialoge gibt es nicht mehr */
void cd_task_end(int t)
{
    short i;
    for (i = 0; i < 24; i++)
        if (stb[i].sel && stb[i].task == (BYTE)(t + 1))
            st_end(stb[i].k, stb[i].d);
}

/* ---- Vorlagen (Wine, gui/res/commdlg.rc), Hooks ---- */
#include "cdlgtpl.h"

#define WM_INITDIALOG 0x0110
#define WM_PAINT 0x000F
#define SW_HIDE  0

/* Vorlage waehlen: eigene des Programms (ENABLETEMPLATE[HANDLE]) oder unsere */
const BYTE FAR *cd_tpl(DWORD fl, DWORD f_tpl, DWORD f_hnd, WORD hinst,
                              LPCSTR name, const BYTE FAR *ours, WORD FAR *sel)
{
    *sel = 0;
    if ((fl & f_hnd) && hinst)
        return (const BYTE FAR *)MKFP(hinst, 0);
    if ((fl & f_tpl) && hinst && name) {
        *sel = load_tpl(hinst, name);
        if (*sel)
            return (const BYTE FAR *)MKFP(*sel, 0);
    }
    return ours;
}

/* Hook des Programms (ENABLEHOOK): bekommt jede Nachricht zuerst */
static WORD hq[5];
/* Hook des Programms: zuerst, ausser WM_INITDIALOG - den bekommt er wie
   bei Windows erst, wenn der Dialog eingerichtet ist (MAIN.CPL liest dann
   die schon gefuellte Dateiliste). Rueckgabe != 0: Aufrufer gibt cd_ret
   zurueck. */
static BYTE cd_init;
BOOL cd_ret;
BOOL cd_hook(DWORD hook, WORD hinst, HWND d, WORD m, WORD wp, DWORD lp, IDLGPROC self)
{
    if (!hook)
        return 0;
    if (m == WM_INITDIALOG && !cd_init) {
        BOOL r;
        cd_init = 1;
        r = self(d, m, wp, lp);                 /* eigene Einrichtung    */
        cd_init = 0;
        hq[0] = d; hq[1] = m; hq[2] = wp; hq[3] = HIWORD(lp); hq[4] = LOWORD(lp);
        if ((short)call16((void FAR *)hook, hinst, 5, hq))
            r = 1;
        cd_ret = r;
        return 1;
    }
    if (m == WM_INITDIALOG)
        return 0;
    hq[0] = d; hq[1] = m; hq[2] = wp; hq[3] = HIWORD(lp); hq[4] = LOWORD(lp);
    /* den Wert selbst zurueckgeben: bei WM_CTLCOLOR ist es der Pinsel (im
       Access-Setup standen Texte sonst halb auf Weiss statt auf Grau) */
    cd_ret = (short)call16((void FAR *)hook, hinst, 5, hq);
    return cd_ret != 0;
}

#define ID_NAME  0x480          /* edt1 */
#define ID_FILES 0x460          /* lst1 */
#define ID_DIRS  0x461          /* lst2 */
#define ID_PATH  0x440          /* stc1 */
#define ID_TYPES 0x470          /* cmb1 */
#define ID_DRIVES 0x471         /* cmb2 */
/* Owner-Draw-Listen in fremden Vorlagen (MAIN.CPL: Verzeichnisse mit
   LBS_OWNERDRAWFIXED|LBS_HASSTRINGS) - bei Windows zeichnet COMMDLG sie
   selbst: Text, gewaehlt hervorgehoben. DRAWITEMSTRUCT (Win16): Art, Id,
   Eintrag, Aktion, Zustand, Fenster, DC, Rechteck, Daten */
static short cd_sym(WORD FAR *di, BYTE sel);
static BOOL cd_drawitem(DWORD lp)
{
    static char __far t[260];                   /* lange Dateinamen      */
    short x;
    HBRUSH br;
    WORD FAR *di = (WORD FAR *)lp;
    HWND h = di[5];
    HDC dc = di[6];
    RECT r;
    BYTE sel = (BYTE)(di[4] & 1);
    if ((short)di[2] < 0)
        return 1;
    t[0] = 0;
    if (di[0] == 2)                             /* ODT_LISTBOX           */
        send_msg(h, LB_GETTEXT, di[2], (DWORD)(void FAR *)t);
    else if (di[0] == 3)                        /* ODT_COMBOBOX          */
        send_msg(h, 0x0408, di[2], (DWORD)(void FAR *)t);   /* CB_GETLBTEXT (Win16:
                                                   WM_USER+8, nicht 148h)    */
    else
        return 0;
    if (di[1] == ID_DIRS && GetFocus() != h)    /* wie Windows 3.1       */
        sel = 0;
    r.left = di[7]; r.top = di[8]; r.right = di[9]; r.bottom = di[10];
    br = CreateSolidBrush(GetSysColor(sel ? 13 : 5));   /* COLOR_HIGHLIGHT, _WINDOW */
    FillRect(dc, (const RECT FAR *)&r, br);
    DeleteObject(br);
    x = cd_sym(di, sel);
    SetBkMode(dc, 1);
    SetTextColor(dc, GetSysColor(sel ? 14 : 8));        /* ..TEXT        */
    TextOut(dc, r.left + x, r.top, t, fstrlen(t));
    return 1;
}

static void hide(HWND d, short id)
{
    HWND c = GetDlgItem(d, id);
    if (c) ShowWindow(c, SW_HIDE);
}

/* ---- Datei oeffnen / speichern ---- */
#define ID_RO    0x410          /* chx1 */
#define ID_HELP  0x40E          /* pshHelp */
#define LB_SETCURSEL  0x0407
#define CB_ADDSTRING  0x0403
#define CB_SETITEMDATA 0x0411
#define CB_GETCURSEL  0x0407
#define CB_GETLBTEXT  0x0408
#define CB_RESETCONTENT 0x040B
#define CB_SETCURSEL  0x040E
#define OFN_READONLY  0x0001UL
#define OFN_HIDEREADONLY 0x0004UL
#define OFN_NOCHANGEDIR 0x0008UL
#define OFN_SHOWHELP  0x0010UL
#define OFN_ENABLEHOOK 0x0020UL
#define OFN_ENABLETEMPLATE 0x0040UL
#define OFN_ENABLETEMPLATEHANDLE 0x0080UL
#define OFN_NOVALIDATE 0x0100UL
#define OFN_ALLOWMULTISELECT 0x0200UL
#define OFN_EXTENSIONDIFFERENT 0x0400UL
#define OFN_PATHMUSTEXIST 0x0800UL
#define OFN_FILEMUSTEXIST 0x1000UL
#define OFN_CREATEPROMPT 0x2000UL
#define OFN_NOREADONLYRETURN 0x8000UL
#define OFN_EXPLORER  0x00080000UL      /* nur: Namen durch 0 getrennt   */
#define OFN_NOLONGNAMES 0x00040000UL    /* wie Windows 95                */
#define OFN_LONGNAMES 0x00200000UL

LONG API GetWindowLong(HWND h, short i);
LONG API SetWindowLong(HWND h, short i, LONG v);
static struct {
    BYTE FAR *ofn;
    BYTE  save;
    BYTE  lng;                  /* FD_*                                  */
    DWORD hook;
    WORD  hinst;
    char  cur[FAPI_PATHLEN + 2];
    char  buf[FAPI_PATHLEN + 2];
    HWND  list;
    BYTE  multi;                /* mehrere Dateien in der Liste gewaehlt */
    BYTE  up;                   /* Eintraege des Pfads vorn in lst2      */
    char  home[FAPI_PATHLEN];   /* Verzeichnis beim Aufruf               */
    DWORD (*x)(HWND d, WORD ev, WORD wp, DWORD lp);     /* fd_set32      */
} fd;
static char __far fd_pat[256];          /* "*.MP3;*.M4A;...": Medien haben ueber
                                           20 Endungen                   */
static struct stk __far sfd = { &fd, sizeof(fd), fd_pat, sizeof(fd_pat), 0 };
static short fd_box(HWND d, LPCSTR t, LPCSTR cap, WORD fl)
{
    short r = MessageBox(d, t, cap, fl);
    st_use(&sfd, d);                            /* andere liefen inzwischen */
    return r;
}
struct fapi_dirent_s fd_e;     /* auch pdi.c */

/* Lange Dateinamen (6.8/5.8, docs/GUI-WIN16.md "Lange Dateinamen"): die
   Listen zeigen sie, ein Win16-Programm bekommt den 8.3-Namen. Wer
   OFN_LONGNAMES setzt (Windows 95, GuiFileDialog), bekommt den langen. Mit
   Hook bleibt alles bei 8.3: Hooks lesen die Listen in Puffer fuer 13
   Zeichen. Namen sind im Dialog ANSI, im Dateisystem OEM. */
#define FD_83    0
#define FD_SHOW  1              /* zeigen, 8.3 liefern                   */
#define FD_LONG  2              /* zeigen und liefern                    */

/* Eintrag i von dir (0 = aktuelles) -> fd_e; sname "" = Name ist 8.3 */
static int fd_ent(WORD i, char *dir)
{
    if (NK_FAILED(fapi_call(NK_FINDENTRY, (WORD)&fd_e,
                            i | FIND_SNAME | (fd.lng ? FIND_LNAME : 0), (WORD)dir)))
        return 0;
    if (!fd.lng)
        fd_e.sname[0] = 0;
    return 1;
}
/* Name fuer die Listen: 8.3 klein wie Windows, lange Namen im Original */
static void fd_show(LPSTR o)
{
    OemToAnsi(fd_e.name, o);
    if (fd_e.sname[0])
        return;
    for (; *o; o++)
        if (*o >= 'A' && *o <= 'Z')             /* Umlaute nicht: FAT    */
            *o += 32;                           /* vergleicht sie genau  */
}
/* Eintrag mit diesem langen oder kurzen Namen (OEM) in dir suchen */
static int fd_look(char *dir, LPCSTR name)
{
    WORD i;
    for (i = 0; fd_ent(i, dir); i++)
        if (!fstricmp(fd_e.name, name) || (fd_e.sname[0] && !fstricmp(fd_e.sname, name)))
            return 1;
    return 0;
}
/* Laenge n: gueltiger 8.3-Name? */
static int fd_is83(LPCSTR s, WORD n)
{
    WORD i, dot = 0xFFFF;
    for (i = 0; i < n; i++) {
        if (s[i] == '.') {
            if (!i || dot != 0xFFFF)
                return 0;
            dot = i;
        } else if (s[i] == ' ' || s[i] == '+' || s[i] == ',' || s[i] == ';' ||
                   s[i] == '=' || s[i] == '[' || s[i] == ']')
            return 0;
    }
    return dot == 0xFFFF ? n <= 8 : dot <= 8 && n - dot <= 4;
}
/* voller Pfad zum Namen in fd.buf, Schreibung bleibt (full_path macht
   alles gross) */
static void fd_full(void)
{
    static char __far nm[FAPI_PATHLEN + 2];
    WORD dr = 0, k = 0;
    LPCSTR n = nm;
    if (fd.buf[0] && fd.buf[1] == ':' && fd.buf[2] == '\\')
        return;
    fstrncpy(nm, fd.buf, sizeof(nm));
    if (n[0] && n[1] == ':') {
        dr = (n[0] | 32) - 'a' + 1;
        n += 2;
    }
    if (NK_FAILED(fapi_call(FAPI_QCURDIR, (WORD)fd.buf, dr | CURDIR_LNAME, 0))) {
        fd.buf[0] = nm[0]; fd.buf[1] = ':'; fd.buf[2] = '\\'; fd.buf[3] = 0;
    }
    if (n[0] == '\\')
        k = 2;
    else {
        k = fstrlen(fd.buf);
        if (fd.buf[k - 1] != '\\' && k < sizeof(fd.buf) - 1)
            fd.buf[k++] = '\\';
    }
    fstrncpy(fd.buf + k, n, sizeof(fd.buf) - k);
}
/* Pfad in fd.buf (OEM, voll) in 8.3-Namen umsetzen, soweit es die Teile
   gibt; fd.cur ist Arbeitspuffer */
static void fd_short(void)
{
    static char __far rest[FAPI_PATHLEN + 2];
    WORD a = 3, e, l;
    char c;
    BYTE lng = fd.lng;
    if (fd.buf[1] != ':')
        return;
    fd.lng = FD_SHOW;                           /* fd_ent: beide Namen   */
    while (fd.buf[a]) {
        for (e = a; fd.buf[e] && fd.buf[e] != '\\'; e++)
            ;
        if (!fd_is83(fd.buf + a, e - a)) {
            fstrncpy(fd.cur, fd.buf, a > 3 ? a : a + 1);        /* ohne '\' */
            c = fd.buf[e];
            fd.buf[e] = 0;
            l = fd_look(fd.cur, fd.buf + a) && fd_e.sname[0];
            fd.buf[e] = c;
            if (l) {
                fstrncpy(rest, fd.buf + e, sizeof(rest));
                fstrncpy(fd.buf + a, fd_e.sname, sizeof(fd.buf) - a);
                e = a + fstrlen(fd_e.sname);
                fstrncpy(fd.buf + e, rest, sizeof(fd.buf) - e);
            }
        }
        a = fd.buf[e] ? e + 1 : e;
    }
    fd.lng = lng;
}

/* breitester Eintrag: Leiste unten, wenn er nicht in die Liste passt */
static void fd_ext(HWND l, WORD w)
{
    static RECT r;
    GetClientRect(l, &r);
    w += 4;                                     /* cd_drawitem: 2 links  */
    if ((short)w <= r.right)
        w = 0;
    sb_show(l, 0, w);
    send_msg(l, 0x0415, w, 0);                  /* LB_SETHORIZONTALEXTENT */
}
/* ---- Symbole der Verzeichnis- und Laufwerksliste ----
   Eigene Zeichnungen, 16 x 12: # schwarz, y gelb/weiss gerastert, b Rueckseite
   (beim aktuellen Verzeichnis dunkel), w weiss, g grau, r gruen */
#define SYM_W 16
#define SYM_H 12
static const char __far sy_dir[] =              /* Verzeichnis           */
    "  ####          "
    " #yyyy#         "
    "#############   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#yyyyyyyyyyy#   "
    "#ggggggggggg#   "
    "#############   ";
static const char __far sy_open[] =             /* auf dem Weg dorthin   */
    "  ####          "
    " #bbbb#         "
    "#bbbbbb#####    "
    "#bbbbbbbbbb#    "
    "#bbb########### "
    "#bb#yyyyyyyyyy# "
    "#bb#yyyyyyyyyy# "
    "#b#yyyyyyyyyy#  "
    "#b#yyyyyyyyyy#  "
    "##yyyyyyyyyy#   "
    "##gggggggggg#   "
    "############    ";
static const char __far sy_fdd[] =
    "                "
    "                "
    " ############## "
    " #wwwwwwwwwwww# "
    " #gggggggggggg# "
    " #gg########gg# "
    " #ggggg##ggggg# "
    " #gggggggggggg# "
    " #grrggggggggg# "
    " ############## "
    "                "
    "                ";
static const char __far sy_hdd[] =
    "                "
    "                "
    "                "
    " ############## "
    " #wwwwwwwwwwww# "
    " #gggggggggggg# "
    " #gggggggggrrg# "
    " #gggggggggggg# "
    " ############## "
    "                "
    "                "
    "                ";
static const char __far sy_cd[] =
    "     ######     "
    "   ##wwwwww##   "
    "  #wwww##wwww#  "
    "  #wwww##wwww#  "
    "   ##wwwwww##   "
    " ############## "
    " #wwwwwwwwwwww# "
    " #gggggggggrrg# "
    " #gggggggggggg# "
    " ############## "
    "                "
    "                ";
static const char __far sy_net[] =
    " ############## "
    " #wwwwwwwwwwww# "
    " #gggggggggrrg# "
    " #gggggggggggg# "
    " ############## "
    "       ##       "
    "       ##       "
    "   ##########   "
    "   #gggggggg#   "
    "################"
    "   #gggggggg#   "
    "   ##########   ";
#define SY_FDD 3                /* Elementdaten der Laufwerksliste: 3, 4 */
#define SY_HDD 4                /* wie Windows 3.1 (gemessen)            */
#define SY_CD  5
#define SY_NET 6

short API SetDIBitsToDevice(HDC hd, short x, short y, short w, short h,
                            short xs, short ys, WORD start, WORD n,
                            const void FAR *bits, const void FAR *bi, WORD use);

/* Symbol vor den Text zeichnen -> Abstand des Texts vom linken Rand */
static short cd_sym(WORD FAR *di, BYTE sel)
{
    static const DWORD __far pal[8] = {         /* 0 = Hintergrund       */
        0x00FFFFFFUL, 0, 0x00FFFF00UL, 0x00FFFFFFUL, 0x00C0C0C0UL, 0x00008000UL, 0, 0
    };
    static struct {
        DWORD sz, w, h;
        WORD  planes, bpp;
        DWORD comp, isz, xp, yp, used, imp;
        DWORD pal[16];
        BYTE  bits[SYM_H * SYM_W / 2];
    } __far b;
    const char __far *s;
    WORD i = di[2], x, y;
    short in = 2;                               /* Einzug                */
    BYTE c, now = 0;
    DWORD bg;

    if (di[1] == ID_DIRS) {
        s = i < fd.up ? sy_open : sy_dir;
        now = i + 1 == fd.up;
        in += 4 * (i < fd.up ? i : fd.up);
    } else if (di[1] == ID_DRIVES && di[0] == 3)
        switch (di[11]) {
        case SY_FDD: s = sy_fdd; break;
        case SY_CD:  s = sy_cd; break;
        case SY_NET: s = sy_net; break;
        default:     s = sy_hdd;
        }
    else
        return 2;
    fmemset((void FAR *)&b, 0, sizeof(b));
    b.sz = 40; b.w = SYM_W; b.h = SYM_H; b.planes = 1; b.bpp = 4;
    for (x = 0; x < 8; x++)
        b.pal[x] = pal[x];
    bg = GetSysColor(sel ? 13 : 5);             /* COLORREF -> RGBQUAD   */
    b.pal[0] = (bg & 0xFF00UL) | (DWORD)(BYTE)bg << 16 | (BYTE)(bg >> 16);
    for (y = SYM_H; y-- > 0; )                  /* DIB: unten zuerst     */
        for (x = 0; x < SYM_W; x++) {
            switch (*s++) {
            case '#': c = 1; break;
            case 'b': if (now) { c = (x + y) & 1 ? 1 : 3; break; }
            case 'y': c = (x + y) & 1 ? 2 : 3; break;
            case 'w': c = 3; break;
            case 'g': c = 4; break;
            case 'r': c = 5; break;
            default:  c = 0;
            }
            b.bits[y * (SYM_W / 2) + (x >> 1)] |= x & 1 ? c : c << 4;
        }
    SetDIBitsToDevice(di[6], di[7] + in, di[8] + ((short)(di[10] - di[8]) - SYM_H) / 2,
                      SYM_W, SYM_H, 0, 0, 0, SYM_H, (void FAR *)b.bits, (void FAR *)&b, 0);
    return in + SYM_W + 4;
}

/* Laufwerk i -> Symbol. Leere Disketten nicht ansehen (0,3 s) */
static WORD fd_drv(WORD i)
{
    struct fapi_fsinfo *fi = (struct fapi_fsinfo *)fd.buf;
    if (i < 2)
        return SY_FDD;
    if (NK_FAILED(DosQFSInfo(i | QFS_NOPROBE, fi)))
        return SY_HDD;
    if (fi->flags & FSI_REMOTE)
        return SY_NET;
    return fi->bsize == 2048 ? SY_CD : fi->flags & FSI_REMDISK ? SY_FDD : SY_HDD;
}

/* Wie Windows 3.1 (gemessen): vorn der Weg vom Stamm bis zum aktuellen
   Verzeichnis (fd.cur), das letzte Stueck gewaehlt, dahinter sortiert die
   Unterverzeichnisse (schon in der Liste, w breit), alles ohne Klammern
   -> Breite der Liste samt Symbolen (nur mit dc) */
static WORD fd_path(HWND ld, HDC dc, WORD w)
{
    WORD a = 0, e, x;
    char c;
    fd.up = 0;
    while (fd.cur[a]) {
        for (e = a; fd.cur[e] && fd.cur[e] != '\\'; e++)
            ;
        if (!fd.up && fd.cur[e])
            e++;                                /* "c:\"                 */
        c = fd.cur[e];
        fd.cur[e] = 0;
        send_msg(ld, LB_INSERTSTRING, fd.up, (DWORD)(void FAR *)(fd.cur + a));
        if (dc && (x = LOWORD(GetTextExtent(dc, fd.cur + a, e - a)) + 4 * fd.up) > w)
            w = x;
        fd.up++;
        fd.cur[e] = c;
        a = c == '\\' ? e + 1 : e;
    }
    send_msg(ld, LB_SETCURSEL, fd.up - 1, 0);
    return w + SYM_W + 4;
}

static void fd_fill(HWND d)
{
    WORD i, x;
    HWND lf = GetDlgItem(d, ID_FILES), ld = GetDlgItem(d, ID_DIRS), cd = GetDlgItem(d, ID_DRIVES);
    static char __far line[262];
    HDC dc = 0;
    HGDIOBJ of = 0;
    WORD wmax = 0, wdir = 0;
    send_msg(lf, LB_RESETCONTENT, 0, 0);
    send_msg(ld, LB_RESETCONTENT, 0, 0);
    if (fd.lng && (dc = GetDC(lf)) != 0 && (x = (WORD)send_msg(lf, 0x0031, 0, 0)) != 0)
        of = SelectObject(dc, x);               /* WM_GETFONT            */
    for (i = 0; fd_ent(i, 0); i++) {
        if (fd_e.attr & 0x06)                   /* versteckt, System     */
            continue;
        if (fd_e.attr & 0x10) {
            if (fd_e.name[0] == '.' && (!fd_e.name[1] || (fd_e.name[1] == '.' && !fd_e.name[2])))
                continue;
            fd_show(line);
            if (dc && (x = LOWORD(GetTextExtent(dc, line, fstrlen(line)))) > wdir)
                wdir = x;
            send_msg(ld, LB_ADDSTRING, 0, (DWORD)(void FAR *)line);
        } else if (fd_pat[0]) {
            LPCSTR p = fd_pat;
            char *q;
            static char one[80];
            while (*p) {                        /* "*.TXT;*.INI"         */
                for (q = one; *p && *p != ';'; p++)
                    if (q < one + sizeof(one) - 1)
                        *q++ = *p;
                *q = 0;
                if (*p) p++;
                if (wmatch(one, fd_e.name) || (fd_e.sname[0] && wmatch(one, fd_e.sname))) {
                    fd_show(line);
                    if (dc && (x = LOWORD(GetTextExtent(dc, line, fstrlen(line)))) > wmax)
                        wmax = x;
                    send_msg(lf, LB_ADDSTRING, 0, (DWORD)(void FAR *)line);
                    break;
                }
            }
        }
    }
    send_msg(cd, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < 26; i++) {
        static char dummy[FAPI_PATHLEN];
        if (NK_FAILED(DosQCurDirD(i, dummy)))
            continue;
        line[0] = (char)('a' + i); line[1] = ':'; line[2] = 0;
        x = (WORD)send_msg(cd, CB_ADDSTRING, 0, (DWORD)(void FAR *)line);
        send_msg(cd, CB_SETITEMDATA, x, fd_drv(i));
        if (i == DosQCurDisk())
            send_msg(cd, CB_SETCURSEL, x, 0);
    }
    fapi_call(FAPI_QCURDIR, (WORD)fd.cur, fd.lng ? CURDIR_LNAME : 0, 0);
    OemToAnsi(fd.cur, fd.cur);
    for (x = i = 0; fd.cur[x]; x = i) {         /* 8.3-Teile klein       */
        for (i = x; fd.cur[i] && fd.cur[i] != '\\'; i++)
            ;
        if (fd_is83(fd.cur + x, i - x))
            for (; x < i; x++)
                if (fd.cur[x] >= 'A' && fd.cur[x] <= 'Z')
                    fd.cur[x] += 32;
        if (fd.cur[i])
            i++;
    }
    SetDlgItemText(d, ID_PATH, fd.cur);
    for (i = x = 0; fd.cur[i]; i++)             /* Tiefe fuer den Einzug */
        if (fd.cur[i] == '\\' && fd.cur[i + 1])
            x++;
    wdir = fd_path(ld, dc, wdir + 4 * (x + 1));
    if (dc) {
        if (of)
            SelectObject(dc, of);
        ReleaseDC(lf, dc);
        fd_ext(lf, wmax);
        fd_ext(ld, wdir);
    }
}
/* gewaehlten Eintrag der Verzeichnisliste oeffnen */
static void fd_notify(HWND d, WORD ctl, short idx);
static void fd_godir(HWND d)
{
    HWND l = GetDlgItem(d, ID_DIRS);
    short s = (short)send_msg(l, LB_GETCURSEL, 0, 0);
    WORD a, n;
    if (s < 0)
        return;
    if ((WORD)s < fd.up) {                      /* Stueck des Pfads      */
        DosQCurDir(fd.buf);
        for (a = 2, n = 0; fd.buf[a]; a++)
            if (fd.buf[a] == '\\' && n++ == (WORD)s)
                break;
        if (!s)
            a++;                                /* "C:\\" bleibt         */
        fd.buf[a] = 0;
    } else {
        send_msg(l, LB_GETTEXT, s, (DWORD)(void FAR *)fd.buf);
        AnsiToOem(fd.buf, fd.buf);
    }
    DosChDir(fd.buf);
    cd_note();
    SetDlgItemText(d, ID_NAME, fd_pat);         /* wie Windows: Muster   */
    fd_fill(d);
    fd_notify(d, ID_DIRS, s);
}

/* Typ k der Liste -> Muster nach fd_pat. Vorn steht, wenn es eines gibt,
   das eigene Filter des Programms (lpstrCustomFilter, nFilterIndex 0) */
#define FD_CUST (*(LPSTR FAR *)(fd.ofn + 12))
static int fd_type(short k, LPCSTR FAR *desc)
{
    LPCSTR f = *(LPCSTR FAR *)(fd.ofn + 8), t;
    if (FD_CUST && !k--)
        f = FD_CUST;
    else
        while (k-- > 0 && f && *f) {
            f += fstrlen(f) + 1;
            f += fstrlen(f) + 1;
        }
    if (!f || (!*f && f != (LPCSTR)FD_CUST))
        return 0;
    t = f + fstrlen(f) + 1;
    if (!*t && f != (LPCSTR)FD_CUST)
        return 0;
    if (desc)
        *desc = f;
    if (*t)
        fstrncpy(fd_pat, t, sizeof(fd_pat));
    return 1;
}
/* Filter nFilterIndex: Liste der Typen fuellen, Muster setzen */
static void fd_types(HWND d)
{
    static LPCSTR __far ds;
    DWORD FAR *ix = (DWORD FAR *)(fd.ofn + 20);
    WORD k, c0 = FD_CUST ? 0 : 1, sel;
    HWND c = GetDlgItem(d, ID_TYPES);
    send_msg(c, CB_RESETCONTENT, 0, 0);
    for (k = 0; fd_type(k, &ds); k++)
        send_msg(c, CB_ADDSTRING, 0, (DWORD)ds);
    fstrncpy(fd_pat, "*.*", sizeof(fd_pat));
    if (!k) {
        send_msg(c, CB_ADDSTRING, 0, (DWORD)(void FAR *)"Alle Dateien (*.*)");
        sel = 0;
    } else {
        /* ohne eigenes Filter heisst 0 "das erste", und so steht es danach
           auch da (R_PR2) - HTML Notepad haelt 0 fuer einen Abbruch */
        if (!*ix && c0)
            *ix = 1;
        sel = *ix > k ? 0 : (WORD)*ix - c0;
        fd_type(sel, 0);
    }
    send_msg(c, CB_SETCURSEL, sel, 0);
}

static int has_wild(LPCSTR s);
static void fd_type_sel(HWND d)                 /* anderer Typ gewaehlt  */
{
    short s = (short)SendDlgItemMessage(d, ID_TYPES, CB_GETCURSEL, 0, 0);
    if (s >= 0 && fd_type(s, 0))
        *(DWORD FAR *)(fd.ofn + 20) = (DWORD)(s + (FD_CUST ? 0 : 1));
    GetDlgItemText(d, ID_NAME, fd.buf, sizeof(fd.buf));
    if (has_wild(fd.buf))                       /* ein Name bleibt stehen */
        SetDlgItemText(d, ID_NAME, fd_pat);
    fd_fill(d);
}
static int has_wild(LPCSTR s)
{
    for (; *s; s++)
        if (*s == '*' || *s == '?')
            return 1;
    return 0;
}

/* OFN_ALLOWMULTISELECT, mehr als eine Datei: "Verzeichnis Name Name ..."
   mit 8.3-Namen; mit OFN_EXPLORER durch 0 getrennt, zwei Nullen am Ende
   und lange Namen wie bei Windows 95 */
static int fd_mok(void)
{
    BYTE FAR *o = fd.ofn;
    LPSTR file = *(LPSTR FAR *)(o + 24), title = *(LPSTR FAR *)(o + 32);
    WORD nmax = *(WORD FAR *)(o + 28), k, n, i;
    char sep = (*(DWORD FAR *)(o + 48) & OFN_EXPLORER) ? 0 : ' ';
    int lng = !sep && fd.lng == FD_LONG;
    HWND l = fd.list;
    if (NK_FAILED(fapi_call(FAPI_QCURDIR, (WORD)fd.buf, CURDIR_LNAME, 0)))
        return 0;
    if (!lng)
        fd_short();
    k = fstrlen(fd.buf);
    if (k + 2 > nmax)
        goto full;
    OemToAnsi(fd.buf, fd.buf);
    fstrncpy(file, fd.buf, nmax);
    *(WORD FAR *)(o + 52) = k + 1;
    *(WORD FAR *)(o + 54) = 0;
    n = (WORD)send_msg(l, LB_GETCOUNT, 0, 0);
    for (i = 0; i < n; i++) {
        if (!send_msg(l, LB_GETSEL, i, 0))
            continue;
        send_msg(l, LB_GETTEXT, i, (DWORD)(void FAR *)fd.buf);
        if (!lng) {
            AnsiToOem(fd.buf, fd.buf);
            if (fd_look(0, fd.buf) && fd_e.sname[0])
                fstrncpy(fd.buf, fd_e.sname, sizeof(fd.buf));
            OemToAnsi(fd.buf, fd.buf);
        }
        if (k + fstrlen(fd.buf) + 3 > nmax)
            goto full;
        file[k++] = sep;
        fstrncpy(file + k, fd.buf, nmax - k);
        k += fstrlen(fd.buf);
    }
    file[k] = file[k + 1] = 0;
    if (title && *(WORD FAR *)(o + 36))
        title[0] = 0;
    return 1;
full:
    cderr = 0x3003;                             /* FNERR_BUFFERTOOSMALL  */
    return -1;
}

/* Meldungen (fern: DGROUP ist knapp) */
static const char __far fm_name[] = "\nDieser Dateiname ist ung\xFC" "ltig.";
static const char __far fm_pfad[] = "\nDer Pfad ist nicht vorhanden.";
static const char __far fm_neu[] = "\nDiese Datei gibt es nicht. Neu anlegen?";
static const char __far fm_weg[] = "\nDatei nicht gefunden.";
static const char __far fm_ro[] = "\nDiese Datei ist schreibgesch\xFCtzt.";
static const char __far fm_an[] = "\nDie Datei l\xE4\xDFt sich nicht anlegen.";
static const char __far fm_da[] = " ist schon vorhanden.\nErsetzen?";
/* Laufwerk und Verzeichnis t (OEM) einstellen */
static int fd_cd(char *p)
{
    if (NK_FAILED(DosChDir(p)))
        return 0;
    if (p[1] == ':')
        DosSelectDisk((p[0] | 32) - 'a');
    cd_note();
    return 1;
}
/* gibt es den Ordner, in dem fd.buf (voller Pfad, Name ab off) liegt? */
static int fd_dir_da(WORD off)
{
    WORD dr = (fd.buf[0] | 32) - 'a', a = off > 3 ? off - 1 : off;
    char c = fd.buf[a];
    int da;
    if (NK_FAILED(DosQCurDirD(dr, fd.cur)))
        return 0;
    fd.buf[a] = 0;
    da = !NK_FAILED(DosChDir(fd.buf));
    fd.buf[a] = c;
    DosChDir(fd.cur);
    return da;
}
/* neues Muster bzw. Verzeichnis: Listen fuellen, das Muster steht markiert
   im Namensfeld (R_PR2). WordStar fuer Windows setzt beim Oeffnen "*.wsd"
   und schickt IDOK, der getippte Name landete sonst davor (27.12.2026) */
static void fd_neu(HWND d)
{
    SetDlgItemText(d, ID_NAME, fd_pat);
    fd_fill(d);
    SendDlgItemMessage(d, ID_NAME, 0x0401, 0, MAKELONG(0, 0x7FFF));
}
/* Name mit einer Meldung ablehnen bzw. fragen; Pfad in fd.buf ab off */
static short fd_frage(HWND d, WORD off, LPCSTR t, WORD fl)
{
    static char __far m[FAPI_PATHLEN + 60];
    OemToAnsi(fd.buf + off, m);
    fstrncpy(m + fstrlen(m), t, 58);
    return fd_box(d, m, fd.save ? (LPCSTR)"Speichern unter" : (LPCSTR)"\xD6" "ffnen", fl);
}

/* 1 = fertig, 0 = Dialog bleibt, -1 = Dialog endet mit Fehler (cderr) */
static int fd_ok(HWND d)
{
    BYTE FAR *o = fd.ofn;
    LPSTR file = *(LPSTR FAR *)(o + 24);
    WORD nmax = *(WORD FAR *)(o + 28), i, off = 0, ext = 0;
    LPSTR title = *(LPSTR FAR *)(o + 32);
    WORD tmax = *(WORD FAR *)(o + 36);
    DWORD fl = *(DWORD FAR *)(o + 48);
    LPCSTR defext = *(LPCSTR FAR *)(o + 56);
    WORD h, there, own = 0;
    BYTE nix = 0;                               /* "NAME.": ohne Endung  */
    static char __far lname[FAPI_PATHLEN + 2];  /* langer Name (OEM)     */
    if (fd.multi)
        return fd_mok();
    GetDlgItemText(d, ID_NAME, fd.buf, sizeof(fd.buf));
    for (i = 0; fd.buf[i] == ' '; i++)          /* Leerzeichen am Rand   */
        ;
    if (i)
        fstrncpy(fd.buf, fd.buf + i, sizeof(fd.buf));
    for (i = fstrlen(fd.buf); i && fd.buf[i - 1] == ' '; )
        fd.buf[--i] = 0;
    if (!fd.buf[0])
        return 0;
    AnsiToOem(fd.buf, fd.buf);
    if (fd.buf[1] == ':') {                     /* a:\*.txt, Laufwerk leer */
        h = DosOpen(fd.buf);
        if (h == NK_E_NOTREADY) {
            fd_box(d, "Laufwerk nicht bereit.", "Laufwerke", 0x30);
            return 0;
        }
        if (!NK_FAILED(h))
            DosClose(h);
    }
    if (has_wild(fd.buf)) {                     /* Muster, auch mit Pfad */
        for (i = 0; fd.buf[i]; i++)
            if (fd.buf[i] == '\\' || (fd.buf[i] == ':' && i == 1)) off = i + 1;
        OemToAnsi(fd.buf + off, fd_pat);
        if (off) {
            fd.buf[off > 1 && fd.buf[off - 1] == '\\' && off != 3 ? off - 1 : off] = 0;
            fd_cd(fd.buf[0] ? fd.buf : "\\");
        }
        if (FD_CUST) {                          /* das Programm merkt es sich */
            LPSTR c = FD_CUST;
            i = fstrlen(c) + 1;
            if (i + fstrlen(fd_pat) + 2 <= *(WORD FAR *)(o + 16)) {
                fstrncpy(c + i, fd_pat, 256);
                c[i + fstrlen(fd_pat) + 1] = 0;
            }
        }
        fd_neu(d);
        return 0;
    }
    if (fd_cd(fd.buf)) {                        /* Verzeichnis           */
        fd_neu(d);
        return 0;
    }
    if (!(fl & OFN_NOVALIDATE))
        for (i = 0; fd.buf[i]; i++)
            if ((BYTE)fd.buf[i] < ' ' || fd.buf[i] == '<' || fd.buf[i] == '>' ||
                fd.buf[i] == '|' || fd.buf[i] == '"' || (fd.buf[i] == ':' && i != 1)) {
                fd_frage(d, 0, fm_name, 0x30);
                return 0;
            }
    fd_full();
    for (i = 0; fd.buf[i]; i++) {
        if (fd.buf[i] == '\\') { off = i + 1; ext = 0; }
        if (fd.buf[i] == '.') ext = i + 1;
        if (ext && fd.buf[i] == ' ') ext = 0;   /* "Dr. Weber Brief"     */
    }
    if (ext == i && i > off + 1) {              /* "NEU." heisst NEU     */
        fd.buf[--i] = 0;
        ext = 0;
        nix = 1;
    } else if (!ext && defext && *defext && i + 1 + fstrlen(defext) < sizeof(fd.buf)) {
        fd.buf[i] = '.';
        fstrncpy(fd.buf + i + 1, defext, sizeof(fd.buf) - i - 1);
        ext = i + 1;
        for (i = ext; fd.buf[i]; i++)           /* langer Name: klein    */
            if (fd.buf[i] >= 'A' && fd.buf[i] <= 'Z') fd.buf[i] += 32;
    }
    for (h = 3; fd.buf[h]; h = fd.buf[i] ? i + 1 : i) { /* 8.3-Teile: gross */
        for (i = h; fd.buf[i] && fd.buf[i] != '\\'; i++)
            ;
        if (fd_is83(fd.buf + h, i - h))
            for (; h < i; h++)
                fd.buf[h] = up(fd.buf[h]);
    }
    fd.buf[0] = up(fd.buf[0]);
    h = DosOpen(fd.buf);
    if (!NK_FAILED(h))
        DosClose(h);
    there = !NK_FAILED(h) || h == NK_E_INUSE;
    if (!there && (fl & OFN_PATHMUSTEXIST) && !fd_dir_da(off)) {
        fd_frage(d, 0, fm_pfad, 0x30);
        return 0;
    }
    if (!fd.save && !there && (fl & OFN_CREATEPROMPT)) {
        if (fd_frage(d, off, fm_neu, 0x24) != 6)
            return 0;
    } else if (!fd.save && NK_FAILED(h) && (fl & OFN_FILEMUSTEXIST)) {
        fd_frage(d, off, fm_weg, 0x30);
        return 0;
    }
    if (there && (fl & OFN_NOREADONLYRETURN)) {
        fstrncpy(fd.cur, fd.buf, off > 3 ? off : off + 1);
        if (fd_look(fd.cur, fd.buf + off) && (fd_e.attr & 1)) {
            fd_frage(d, off, fm_ro, 0x30);
            return 0;
        }
    }
    if (fd.save && there && (fl & 2) &&         /* OVERWRITEPROMPT       */
        fd_frage(d, off, fm_da, 0x34) != 6)
        return 0;
    fl &= ~(DWORD)OFN_EXTENSIONDIFFERENT;       /* andere als lpstrDefExt? */
    if (defext && *defext && ext) {
        for (i = 0; i < 3 && defext[i] && up(defext[i]) == up(fd.buf[ext + i]); i++)
            ;
        if (i < 3 && (defext[i] || fd.buf[ext + i]))
            fl |= OFN_EXTENSIONDIFFERENT;
    }
    *(DWORD FAR *)(o + 48) = fl;
    if (fd.lng != FD_LONG || fstrlen(fd.buf) + 1 > nmax ||
        (fl & (OFN_ALLOWMULTISELECT | OFN_EXPLORER)) == OFN_ALLOWMULTISELECT) {
        /* 8.3-Pfad fuer das Programm. Eine neue Datei mit langem Namen
           hat noch keinen Kurznamen: kurz anlegen, Kurznamen holen,
           loeschen; f_lnote merkt den langen Namen, und das Programm legt
           die Datei unter dem Kurznamen damit an (krnl.c) */
        for (i = 3; fd.buf[i]; i++)
            if (fd.buf[i] == '\\') off = i + 1;
        fstrncpy(lname, fd.buf, sizeof(lname));
        if (!there && !fd_is83(fd.buf + off, fstrlen(fd.buf + off))) {
            h = DosCreate(fd.buf);
            if (NK_FAILED(h)) {
                fd_frage(d, off, fm_an, 0x30);
                return 0;
            }
            DosClose(h);
            own = 1;
        }
        fd_short();
        if (own)
            DosDelete(fd.buf);
        if (fstrlen(fd.buf) + 1 <= nmax && fstricmp(fd.buf, lname))
            f_lnote(fd.buf, lname);
        for (off = ext = i = 0; fd.buf[i]; i++) {
            if (fd.buf[i] == '\\') { off = i + 1; ext = 0; }
            if (fd.buf[i] == '.') ext = i + 1;
        }
    }
    if (!ext && !nix)                           /* ohne Punkt: das Ende  */
        ext = fstrlen(fd.buf);
    if (fstrlen(fd.buf) + 1 > nmax) {           /* vorn steht die noetige Laenge */
        if (nmax >= 2)
            *(WORD FAR *)file = fstrlen(fd.buf);
        cderr = 0x3003;                         /* FNERR_BUFFERTOOSMALL  */
        return -1;
    }
    OemToAnsi(fd.buf, fd.buf);
    fstrncpy(file, fd.buf, nmax);
    if ((fl & OFN_EXPLORER) && (i = fstrlen(file) + 1) < nmax)
        file[i] = 0;                            /* nur ein Name          */
    *(WORD FAR *)(o + 52) = off;
    *(WORD FAR *)(o + 54) = ext;
    if (title && tmax)
        fstrncpy(title, fd.buf + off, tmax);
    return 1;
}

/* Win32-Programm mit OFN_EXPLORER: Haken und eigene Felder stehen in einem
   Kinddialog, den WIN32S.DLL anlegt (gui/w32dlg.c). ev = CDN_* bzw. CDM_* */
static DWORD (*fd_x32)(HWND d, WORD ev, WORD wp, DWORD lp);     /* fuer den naechsten */
void fd_set32(DWORD (*fn)(HWND d, WORD ev, WORD wp, DWORD lp)) { fd_x32 = fn; }
static DWORD fd_xc(HWND d, WORD ev, WORD wp, DWORD lp)
{
    DWORD r = fd.x(d, ev, wp, lp);
    st_use(&sfd, d);
    return r;
}
#define CDN(n) (0u - (n))

/* registrierte Nachrichten an den Hook wie Windows: nach Verzeichnis-/
   Laufwerkswechsel und Auswahl in der Dateiliste LBSELCHSTRING (wParam =
   Liste, lParam = Eintrag | CD_LBSELCHANGE << 16), vor OK FILEOKSTRING -
   MAIN.CPL fuellt daraufhin seine Schriftliste */
static BOOL fd_proc(HWND d, WORD m, WORD wp, DWORD lp);
static void fd_notify(HWND d, WORD ctl, short idx)
{
    if (fd.x)
        fd_xc(d, ctl == ID_FILES ? CDN(602) : CDN(603), 0, 0);
    if (fd.hook)
        cd_hook(fd.hook, fd.hinst, d, RegisterWindowMessage("commdlg_LBSelChangedNotify"),
                ctl, MAKELONG(idx, 0), (IDLGPROC)fd_proc);
    st_use(&sfd, d);
}
/* mehrere gewaehlt: Namen anzeigen, die mit Leerzeichen in "" */
static void fd_names(HWND d)
{
    WORD i, k = 0, j, n = (WORD)send_msg(fd.list, LB_GETCOUNT, 0, 0);
    char q;
    for (i = 0; i < n; i++) {
        if (!send_msg(fd.list, LB_GETSEL, i, 0))
            continue;
        send_msg(fd.list, LB_GETTEXT, i, (DWORD)(void FAR *)fd.cur);
        if (k + fstrlen(fd.cur) + 4 > sizeof(fd.buf))
            break;
        for (q = j = 0; fd.cur[j]; j++)
            if (fd.cur[j] == ' ')
                q = '"';
        if (k)
            fd.buf[k++] = ' ';
        if (q)
            fd.buf[k++] = q;
        fstrncpy(fd.buf + k, fd.cur, sizeof(fd.buf) - k);
        k += j;
        if (q)
            fd.buf[k++] = q;
    }
    fd.buf[k] = 0;
    SetDlgItemText(d, ID_NAME, fd.buf);
    fd.multi = 1;                               /* nach EN_CHANGE        */
}
static BOOL fd_fileok(HWND d)                   /* TRUE: Hook lehnt ab   */
{
    if (fd.x)
        return fd_xc(d, CDN(606), 0, 0) != 0;
    if (fd.hook && cd_hook(fd.hook, fd.hinst, d, RegisterWindowMessage("commdlg_FileNameOK"),
                           0, (DWORD)fd.ofn, (IDLGPROC)fd_proc) && cd_ret)
        return 1;
    return !st_use(&sfd, d);
}
/* OK bzw. Doppelklick auf eine Datei */
static void fd_fertig(HWND d)
{
    int r = fd_ok(d);
    if (r > 0 && !fd_fileok(d)) {
        DWORD FAR *fl = (DWORD FAR *)(fd.ofn + 48);
        if (IsWindowVisible(GetDlgItem(d, ID_RO))) {
            if (SendDlgItemMessage(d, ID_RO, BM_GETCHECK, 0, 0)) *fl |= OFN_READONLY;
            else *fl &= ~OFN_READONLY;
        }
        EndDialog(d, 1);
    } else if (r < 0)
        EndDialog(d, 0);
}

/* Vorgabe des Programms ins Namensfeld: einen Kurznamen lang zeigen */
static void fd_init(HWND d, LPCSTR file)
{
    WORD i, n, off = 0;
    fstrncpy(fd.buf, file, sizeof(fd.buf));
    if (fd.lng) {
        AnsiToOem(fd.buf, fd.buf);
        fd_full();
        for (i = 0; fd.buf[i]; i++)
            if (fd.buf[i] == '\\') off = i + 1;
        fstrncpy(fd.cur, fd.buf, off > 3 ? off : off + 1);
        i = fd_look(fd.cur, fd.buf + off) && fd_e.sname[0];
        DosQCurDir(fd.buf);
        off = !fstricmp(fd.buf, fd.cur);        /* aktuelles Verzeichnis */
        fstrncpy(fd.buf, file, sizeof(fd.buf));
        if (i || off) {
            WORD k = off;
            for (n = off = 0; fd.buf[n]; n++)
                if (fd.buf[n] == '\\' || fd.buf[n] == ':') off = n + 1;
            if (k) {                            /* nur der Name          */
                fstrncpy(fd.cur, fd.buf + off, sizeof(fd.cur));
                fstrncpy(fd.buf, fd.cur, sizeof(fd.buf));
                off = 0;
            }
            if (i && off + fstrlen(fd_e.name) < sizeof(fd.buf))
                OemToAnsi(fd_e.name, fd.buf + off);
        }
    }
    SetDlgItemText(d, ID_NAME, fd.buf);
}

static BOOL fd_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    cd_sync();                                  /* andere Programme liefen
                                                   inzwischen            */
    if (cd_hook(fd.hook, fd.hinst, d, m, wp, m == WM_INITDIALOG ? (DWORD)fd.ofn : lp, (IDLGPROC)fd_proc))
        return cd_ret;
    if (!st_use(&sfd, d))
        return 0;
    if (m == 0x002B)                            /* WM_DRAWITEM           */
        return cd_drawitem(lp);
    if (m == WM_INITDIALOG) {
        DWORD fl = *(DWORD FAR *)(fd.ofn + 48);
        LPSTR file = *(LPSTR FAR *)(fd.ofn + 24);
        LPCSTR tt = *(LPCSTR FAR *)(fd.ofn + 44);
        if (tt && *tt)
            SetWindowText(d, tt);
        if (fl & OFN_HIDEREADONLY)
            hide(d, ID_RO);
        else
            SendDlgItemMessage(d, ID_RO, BM_SETCHECK, (fl & OFN_READONLY) ? 1 : 0, 0);
        if (!(fl & OFN_SHOWHELP))
            hide(d, ID_HELP);
        fd.multi = 0;
        fd.list = GetDlgItem(d, ID_FILES);
        if ((fl & OFN_ALLOWMULTISELECT) && !fd.save)    /* LBS_EXTENDEDSEL */
            SetWindowLong(fd.list, -16, GetWindowLong(fd.list, -16) | 0x0800UL);
        fd_types(d);
        if (file && *file) {
            if (has_wild(file))
                fstrncpy(fd_pat, file, sizeof(fd_pat));
            else
                fd_init(d, file);
        }
        if (!GetWindowTextLength(GetDlgItem(d, ID_NAME)))
            SetDlgItemText(d, ID_NAME, fd_pat);
        fd_fill(d);
        SetFocus(GetDlgItem(d, ID_NAME));
        SendDlgItemMessage(d, ID_NAME, 0x0401, 0, MAKELONG(0, 0x7FFF));
        if (fd.x)
            fd_xc(d, CDN(601), 0, 0);
        return 0;
    }
    if (fd.x && m >= 0x0464 && m <= 0x046A) {   /* CDM_*                 */
        SetWindowLong(d, 0, fd_xc(d, m, wp, lp));
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    switch (wp) {
    case ID_NAME:
        if (HIWORD(lp) == 0x0300)               /* EN_CHANGE: das gilt   */
            fd.multi = 0;
        break;
    case ID_FILES:
        if (HIWORD(lp) == 1 || HIWORD(lp) == 2) {
            short s = (short)SendDlgItemMessage(d, ID_FILES, LB_GETCURSEL, 0, 0);
            if ((short)send_msg(fd.list, LB_GETSELCOUNT, 0, 0) > 1) {
                fd_names(d);
                fd_notify(d, ID_FILES, s);
            } else if (s >= 0) {
                SendDlgItemMessage(d, ID_FILES, LB_GETTEXT, s, (DWORD)(void FAR *)fd.buf);
                SetDlgItemText(d, ID_NAME, fd.buf);
                fd_notify(d, ID_FILES, s);
            }
            if (HIWORD(lp) == 2)
                fd_fertig(d);
        }
        return 1;
    case ID_DIRS:
        if (HIWORD(lp) == 2)
            fd_godir(d);
        return 1;
    case ID_DRIVES:
        if (HIWORD(lp) == 1) {                  /* CBN_SELCHANGE         */
            short s = (short)SendDlgItemMessage(d, ID_DRIVES, CB_GETCURSEL, 0, 0);
            if (s >= 0) {
                SendDlgItemMessage(d, ID_DRIVES, CB_GETLBTEXT, s, (DWORD)(void FAR *)fd.buf);
                if (NK_FAILED(DosSelectDisk(fd.buf[0] - 'a')))
                    fd_box(d, "Laufwerk nicht bereit.", "Laufwerke", 0x30);
                else
                    cd_note();
            }
            SetDlgItemText(d, ID_NAME, fd_pat);
            fd_fill(d);
            fd_notify(d, ID_DRIVES, s);
        }
        return 1;
    case ID_TYPES:
        if (HIWORD(lp) == 1) {
            fd_type_sel(d);
            if (fd.x)
                fd_xc(d, CDN(607), 0, 0);
        }
        return 1;
    case ID_HELP:
        if (fd.x)
            fd_xc(d, CDN(605), 0, 0);
        return 1;
    case IDOK:
        if (GetFocus() == GetDlgItem(d, ID_DIRS)) {     /* EINGABE dort  */
            fd_godir(d);
            return 1;
        }
        fd_fertig(d);
        return 1;
    case IDCANCEL:
        EndDialog(d, 0);
        return 1;
    }
    return 0;
}

static BOOL fd_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = sfd.cur;
    BOOL r;
    if (!st_use(&sfd, d))
        return 0;
    r = fd_pr(d, m, wp, lp);
    if (alt != d)
        st_use(&sfd, alt);
    return r;
}

static BOOL file_dlg(BYTE FAR *o, int save)
{
    HWND owner = *(WORD FAR *)(o + 4), d;
    LPCSTR idir = *(LPCSTR FAR *)(o + 40);
    DWORD fl = *(DWORD FAR *)(o + 48);
    const BYTE FAR *tpl;
    WORD hd;
    static WORD sel;               /* static: SS != DS */
    short r;
    cd_sync();
    hd = DosQCurDisk();
    cderr = 0;
    if (*(DWORD FAR *)o != 72) {
        cderr = 1;                              /* CDERR_STRUCTSIZE      */
        return 0;
    }
    if (!st_new(&sfd))
        return 0;
    if (!save && (fl & OFN_CREATEPROMPT))       /* wie Windows (R_PR2)   */
        fl |= OFN_FILEMUSTEXIST;
    if (fl & OFN_FILEMUSTEXIST)
        fl |= OFN_PATHMUSTEXIST;
    *(DWORD FAR *)(o + 48) = fl;
    fd.x = fd_x32;
    fd_x32 = 0;
    fd.ofn = o;
    fd.save = (BYTE)save;
    fd.hinst = *(WORD FAR *)(o + 6);
    fd.hook = (fl & OFN_ENABLEHOOK) ? *(DWORD FAR *)(o + 64) : 0;
    fd.lng = (fl & OFN_NOLONGNAMES) ? FD_83 : (fl & OFN_LONGNAMES) ? FD_LONG :
             fd.hook ? FD_83 : FD_SHOW;
    DosQCurDir(fd.home);
    if (idir && *idir) {
        if (idir[1] == ':')
            DosSelectDisk((idir[0] | 32) - 'a');
        fstrncpy(fd.buf, idir, sizeof(fd.buf));
        AnsiToOem(fd.buf, fd.buf);
        DosChDir(fd.buf);
        cd_note();
    }
    tpl = cd_tpl(fl, OFN_ENABLETEMPLATE, OFN_ENABLETEMPLATEHANDLE, fd.hinst,
                 *(LPCSTR FAR *)(o + 68), save ? dlg_SAVE_FILE : dlg_OPEN_FILE, &sel);
    d = dlg_tpl(tpl, tpl == dlg_OPEN_FILE || tpl == dlg_SAVE_FILE ? 0 : fd.hinst,
                owner, (IDLGPROC)fd_proc, (DWORD)o);
    if (sel)
        seg_del(sel);
    if (!d) {
        st_end(&sfd, ST_PEND);
        cderr = 2;                              /* CDERR_INITIALIZATION  */
        return 0;
    }
    r = dlg_run(d, owner);
    st_use(&sfd, d);
    if (fl & OFN_NOCHANGEDIR) {
        DosSelectDisk(hd);
        DosChDir(fd.home);
        cd_note();
    }
    st_end(&sfd, d);
    return r == 1;
}

BOOL API GetOpenFileName(BYTE FAR *o) { return file_dlg(o, 0); }
BOOL API GetSaveFileName(BYTE FAR *o) { return file_dlg(o, 1); }

/* ---- Suchen und Ersetzen (nicht modal) ---- */
#define ID_WHAT  0x480          /* edt1 */
#define ID_WITH  0x481          /* edt2 */
#define ID_WORD  0x410          /* chx1 */
#define ID_CASE  0x411          /* chx2 */
#define ID_UP    0x420          /* rad1 */
#define ID_DOWN  0x421          /* rad2 */
#define ID_REPL  0x400          /* psh1 */
#define ID_REPLALL 0x401        /* psh2 */
#define FR_DOWN       0x00000001UL
#define FR_WHOLEWORD  0x00000002UL
#define FR_MATCHCASE  0x00000004UL
#define FR_SHOWHELP   0x00000080UL
#define FR_ENABLEHOOK 0x00000100UL
#define FR_ENABLETEMPLATE 0x00000200UL
#define FR_NOUPDOWN   0x00000400UL
#define FR_NOMATCHCASE 0x00000800UL
#define FR_NOWHOLEWORD 0x00001000UL
#define FR_ENABLETEMPLATEHANDLE 0x00002000UL
#define FR_HIDEUPDOWN 0x00004000UL
#define FR_HIDEMATCHCASE 0x00008000UL
#define FR_HIDEWHOLEWORD 0x00010000UL

static struct {
    BYTE FAR *f;                /* FINDREPLACE                           */
    DWORD hook;
    BYTE  rep;                  /* Ersetzen                              */
    /* Win32s: Felder in die FINDREPLACE des Programms legen -> deren Adresse */
    DWORD (*out)(void);
} frs;
#define fr      frs.f
#define fr_rep  frs.rep
#define fr_hook frs.hook
static struct stk __far sfr = { &frs, sizeof(frs), 0, 0, 0 };
static WORD fr_msg;
void fr_set32(DWORD (*out)(void)) { frs.out = out; }
static BOOL fr_proc(HWND d, WORD m, WORD wp, DWORD lp);
/* leeres Suchfeld: nichts zu suchen (R_PR2) */
static void fr_leer(HWND d)
{
    BOOL an = GetWindowTextLength(GetDlgItem(d, ID_WHAT)) != 0;
    EnableWindow(GetDlgItem(d, IDOK), an);
    if (fr_rep) {
        EnableWindow(GetDlgItem(d, ID_REPL), an);
        EnableWindow(GetDlgItem(d, ID_REPLALL), an);
    }
}

static void fr_send(HWND d, WORD flags)
{
    HWND owner = *(WORD FAR *)(fr + 4);
    DWORD fl = *(DWORD FAR *)(fr + 8) & ~0x0078UL;
    if (flags & 0x38) {                         /* Felder zurueckschreiben */
        GetDlgItemText(d, ID_WHAT, *(LPSTR FAR *)(fr + 12), *(WORD FAR *)(fr + 20));
        if (fr_rep)
            GetDlgItemText(d, ID_WITH, *(LPSTR FAR *)(fr + 16), *(WORD FAR *)(fr + 22));
        if (SendDlgItemMessage(d, ID_CASE, BM_GETCHECK, 0, 0)) fl |= FR_MATCHCASE;
        else fl &= ~FR_MATCHCASE;
        if (SendDlgItemMessage(d, ID_WORD, BM_GETCHECK, 0, 0)) fl |= FR_WHOLEWORD;
        else fl &= ~FR_WHOLEWORD;
        if (!fr_rep) {
            if (SendDlgItemMessage(d, ID_DOWN, BM_GETCHECK, 0, 0)) fl |= FR_DOWN;
            else fl &= ~FR_DOWN;
        } else
            fl |= FR_DOWN;                      /* Ersetzen: nach unten  */
    }
    fl |= flags;
    *(DWORD FAR *)(fr + 8) = fl;
    send_msg(owner, fr_msg, 0, frs.out ? frs.out() : (DWORD)(void FAR *)fr);
    st_use(&sfr, d);
}

static BOOL fr_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    if (cd_hook(fr_hook, *(WORD FAR *)(fr + 6), d, m, wp, m == WM_INITDIALOG ? (DWORD)fr : lp, (IDLGPROC)fr_proc))
        return cd_ret;
    if (!st_use(&sfr, d))
        return 0;
    if (m == WM_INITDIALOG) {
        DWORD fl = *(DWORD FAR *)(fr + 8);
        SetDlgItemText(d, ID_WHAT, *(LPSTR FAR *)(fr + 12));
        if (fr_rep)
            SetDlgItemText(d, ID_WITH, *(LPSTR FAR *)(fr + 16));
        SendDlgItemMessage(d, ID_CASE, BM_SETCHECK, (fl & FR_MATCHCASE) ? 1 : 0, 0);
        SendDlgItemMessage(d, ID_WORD, BM_SETCHECK, (fl & FR_WHOLEWORD) ? 1 : 0, 0);
        if (!fr_rep)
            SendDlgItemMessage(d, (fl & FR_DOWN) ? ID_DOWN : ID_UP, BM_SETCHECK, 1, 0);
        if (fl & FR_HIDEMATCHCASE) hide(d, ID_CASE);
        else if (fl & FR_NOMATCHCASE) EnableWindow(GetDlgItem(d, ID_CASE), 0);
        if (fl & FR_HIDEWHOLEWORD) hide(d, ID_WORD);
        else if (fl & FR_NOWHOLEWORD) EnableWindow(GetDlgItem(d, ID_WORD), 0);
        if (!fr_rep) {
            if (fl & FR_HIDEUPDOWN) {
                hide(d, ID_UP); hide(d, ID_DOWN); hide(d, 0x430);
            } else if (fl & FR_NOUPDOWN) {
                EnableWindow(GetDlgItem(d, ID_UP), 0);
                EnableWindow(GetDlgItem(d, ID_DOWN), 0);
            }
        }
        if (!(fl & FR_SHOWHELP))
            hide(d, ID_HELP);
        fr_leer(d);
        SetFocus(GetDlgItem(d, ID_WHAT));
        SendDlgItemMessage(d, ID_WHAT, 0x0401, 0, MAKELONG(0, 0x7FFF));
        return 0;
    }
    if (m != WM_COMMAND)
        return 0;
    switch (wp) {
    case ID_WHAT:                               /* EN_CHANGE             */
        if (HIWORD(lp) == 0x0300)
            fr_leer(d);
        return 0;
    case IDOK:       fr_send(d, 0x08); return 1;           /* FR_FINDNEXT   */
    case ID_REPL:    fr_send(d, 0x10); return 1;           /* FR_REPLACE    */
    case ID_REPLALL: fr_send(d, 0x20); return 1;           /* FR_REPLACEALL */
    case IDCANCEL:
        fr_send(d, 0x40);                       /* FR_DIALOGTERM         */
        DestroyWindow(d);
        st_end(&sfr, d);
        return 1;
    }
    return 0;
}

static BOOL fr_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = sfr.cur;
    BOOL r;
    if (!st_use(&sfr, d))
        return 0;
    r = fr_pr(d, m, wp, lp);
    if (m == 0x0002)                            /* WM_DESTROY: auch, wenn */
        st_end(&sfr, d);                        /* das Programm ihn schliesst */
    if (alt != d)
        st_use(&sfr, alt);
    return r;
}

static HWND find_dlg(BYTE FAR *f, int rep)
{
    HWND owner = *(WORD FAR *)(f + 4), d;
    DWORD fl = *(DWORD FAR *)(f + 8);
    WORD hinst = *(WORD FAR *)(f + 6);
    static WORD sel;
    const BYTE FAR *ours = rep ? dlg_REPLACEDLGORD : dlg_FINDDLGORD, FAR *tpl;
    cderr = 0;
    if (*(DWORD FAR *)f != 36)
        cderr = 1;                              /* CDERR_STRUCTSIZE      */
    else if (!*(LPSTR FAR *)(f + 12) || !*(WORD FAR *)(f + 20) ||
             (rep && (!*(LPSTR FAR *)(f + 16) || !*(WORD FAR *)(f + 22))))
        cderr = 0x4001;                         /* FRERR_BUFFERLENGTHZERO */
    if (cderr || !st_new(&sfr))
        return 0;
    fr = f;
    frs.out = 0;
    fr_rep = (BYTE)rep;
    fr_hook = (fl & FR_ENABLEHOOK) ? *(DWORD FAR *)(f + 28) : 0;
    fr_msg = RegisterWindowMessage("commdlg_FindReplace");
    tpl = cd_tpl(fl, FR_ENABLETEMPLATE, FR_ENABLETEMPLATEHANDLE, hinst,
                 *(LPCSTR FAR *)(f + 32), ours, &sel);
    d = dlg_tpl(tpl, tpl == ours ? 0 : hinst, owner, (IDLGPROC)fr_proc, (DWORD)f);
    if (sel)
        seg_del(sel);
    if (!d) {
        st_end(&sfr, ST_PEND);
        cderr = 2;
        return 0;
    }
    ShowWindow(d, 1);
    st_use(&sfr, d);                            /* fr_set32 meint diesen */
    return d;
}
HWND API FindText(BYTE FAR *f) { return find_dlg(f, 0); }
HWND API ReplaceText(BYTE FAR *f) { return find_dlg(f, 1); }

/* ---- Farbe (CHOOSE_COLOR) ---- */
/* 48 Grundfarben wie Windows 3.1 (Werte aus Wine colordlg.c) */
static const DWORD basic[48] = {
    0x8080FFL, 0x80FFFFL, 0x80FF80L, 0x80FF00L, 0xFFFF80L, 0xFF8000L, 0xC080FFL, 0xFF80FFL,
    0x0000FFL, 0x00FFFFL, 0x00FF80L, 0x40FF00L, 0xFFFF00L, 0xC08000L, 0xC08080L, 0xFF00FFL,
    0x404080L, 0x4080FFL, 0x00FF00L, 0x808000L, 0x804000L, 0xFF8080L, 0x400080L, 0x8000FFL,
    0x000080L, 0x0080FFL, 0x008000L, 0x408000L, 0xFF0000L, 0xA00000L, 0x800080L, 0xFF0080L,
    0x000040L, 0x004080L, 0x004000L, 0x404000L, 0x800000L, 0x400000L, 0x400040L, 0x800040L,
    0x000000L, 0x008080L, 0x408080L, 0x808080L, 0x808040L, 0xC0C0C0L, 0x400040L, 0xFFFFFFL };
extern DWORD vga_rgb[16];
BYTE rgb2c(DWORD rgb);
struct paintst { HDC hdc; BOOL erase; RECT rc; BOOL res, inc; BYTE rgb[16]; };
BOOL API MoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rep);
void API SetDlgItemInt(HWND d, short id, WORD v, BOOL sgn);
WORD API GetDlgItemInt(HWND d, short id, BOOL FAR *ok, BOOL sgn);
void API InvalidateRect(HWND h, const RECT FAR *r, BOOL e);

#define CC_RGBINIT    0x01UL
#define CC_FULLOPEN   0x02UL
#define CC_PREVENTFULLOPEN 0x04UL
#define CC_SHOWHELP   0x08UL
#define CC_ENABLEHOOK 0x10UL
#define CC_ENABLETEMPLATE 0x20UL
#define CC_ENABLETEMPLATEHANDLE 0x40UL
#define ID_C_HUE   703
#define ID_C_SAT   704
#define ID_C_LUM   705
#define ID_C_RED   706
#define ID_C_GREEN 707
#define ID_C_BLUE  708
#define ID_C_ADD   712
#define ID_C_MIX   719

/* Bereiche im Client des Dialogs (Vorlage in Dialogeinheiten x 2) */
#define BX_L 8                  /* Grundfarben 8 x 6                    */
#define BX_T 28
#define CU_T 232                /* eigene 8 x 2                         */
#define CW   35
#define CH   28
#define RB_L 304                /* Farbfeld (Farbton waagerecht, Saettigung senkrecht) */
#define RB_T 8
#define RB_W 236
#define RB_H 232
#define LB_L 556                /* Helligkeit                           */
#define CUR_T 248               /* aktuelle Farbe                       */

static struct {
    BYTE FAR *cc;
    DWORD hook, rgb, cust[16];
    short h, s, l;
    short sel;                  /* 0..47 Grund, 48..63 eigene, -1       */
    BYTE full, busy;
} cl;
static struct stk __far scl = { &cl, sizeof(cl), 0, 0, 0 };

static void rgb2hsl(DWORD c, short *h, short *s, short *l)
{
    short r = (BYTE)c, g = (BYTE)(c >> 8), b = (BYTE)(c >> 16);
    short mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    short mn = r < g ? (r < b ? r : b) : (g < b ? g : b), d = mx - mn;
    long sum = (long)mx + mn, hh;
    *l = (short)((sum * 240 + 255) / 510);
    if (!d) {
        *s = 0;
        *h = 160;
        return;
    }
    *s = (short)(*l <= 120 ? ((long)d * 240 + sum / 2) / sum
                           : ((long)d * 240 + (510 - sum) / 2) / (510 - sum));
    if (r == mx)
        hh = (long)(g - b) * 40 / d;
    else if (g == mx)
        hh = 80 + (long)(b - r) * 40 / d;
    else
        hh = 160 + (long)(r - g) * 40 / d;
    if (hh < 0) hh += 240;
    *h = (short)hh;
}
static short hue2c(long m1, long m2, long h)    /* Teilwert 0..255        */
{
    long v;
    if (h < 0) h += 240;
    if (h > 240) h -= 240;
    if (h < 40) v = m1 + ((m2 - m1) * h + 20) / 40;
    else if (h < 120) v = m2;
    else if (h < 160) v = m1 + ((m2 - m1) * (160 - h) + 20) / 40;
    else v = m1;
    return (short)((v * 255 + 120) / 240);
}
static DWORD hsl2rgb(short h, short s, short l)
{
    long m1, m2;
    short r, g, b;
    if (!s) {
        r = g = b = (short)(((long)l * 255 + 120) / 240);
    } else {
        m2 = l <= 120 ? ((long)l * (240 + s) + 120) / 240 : l + s - ((long)l * s + 120) / 240;
        m1 = 2L * l - m2;
        r = hue2c(m1, m2, (long)h + 80);
        g = hue2c(m1, m2, h);
        b = hue2c(m1, m2, (long)h - 80);
    }
    return (DWORD)(BYTE)r | ((DWORD)(BYTE)g << 8) | ((DWORD)(BYTE)b << 16);
}

/* Farbe mit 16 VGA-Farben: Zeilen abwechselnd naechste und Ausgleich */
static void swatch(HDC dc, short l, short t, short r, short b, DWORD rgb)
{
    BYTE c1 = rgb2c(rgb), c2;
    DWORD v = pal_rgb(c1);
    short k, cr = 2 * (short)(BYTE)rgb - (short)(BYTE)v;
    short cg = 2 * (short)(BYTE)(rgb >> 8) - (short)(BYTE)(v >> 8);
    short cb = 2 * (short)(BYTE)(rgb >> 16) - (short)(BYTE)(v >> 16);
    if (cr < 0) cr = 0; if (cr > 255) cr = 255;
    if (cg < 0) cg = 0; if (cg > 255) cg = 255;
    if (cb < 0) cb = 0; if (cb > 255) cb = 255;
    c2 = rgb2c((DWORD)cr | ((DWORD)cg << 8) | ((DWORD)cb << 16));
    for (k = t; k < b; k++)
        dc_rawfill(dc, l, k, r, k + 1, ((k ^ (k >> 1)) & 1) ? c2 : c1);
}
static void box(HDC dc, short l, short t, short r, short b, BYTE c)
{
    dc_rawfill(dc, l, t, r, t + 1, c);
    dc_rawfill(dc, l, b - 1, r, b, c);
    dc_rawfill(dc, l, t, l + 1, b, c);
    dc_rawfill(dc, r - 1, t, r, b, c);
}

static void cc_paint(HWND d)
{
    struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
    struct wnd FAR *w = wptr(d);
    HDC dc = BeginPaint(d, (void FAR *)&ps);
    short x0 = w->cr.left, y0 = w->cr.top, i;
    for (i = 0; i < 64; i++) {
        short cx = x0 + BX_L + (i & 7) * CW, cy = y0 + (i < 48 ? BX_T + (i >> 3) * CH : CU_T + ((i - 48) >> 3) * CH);
        swatch(dc, cx + 4, cy + 4, cx + CW - 4, cy + CH - 4, i < 48 ? basic[i] : cl.cust[i - 48]);
        box(dc, cx + 3, cy + 3, cx + CW - 3, cy + CH - 3, 0);
        box(dc, cx + 1, cy + 1, cx + CW - 1, cy + CH - 1, i == cl.sel ? 0 : 15);
    }
    if (cl.full) {
        short hx, sy, k;
        for (sy = 0; sy < RB_H; sy += 8)        /* grob: 8 x 8 Bloecke   */
            for (hx = 0; hx < RB_W; hx += 8) {
                short e = hx + 8 > RB_W ? RB_W : hx + 8, f = sy + 8 > RB_H ? RB_H : sy + 8;
                swatch(dc, x0 + RB_L + hx, y0 + RB_T + sy, x0 + RB_L + e, y0 + RB_T + f,
                       hsl2rgb((short)((long)hx * 239 / RB_W), (short)(240 - (long)sy * 240 / RB_H), 120));
            }
        box(dc, x0 + RB_L - 1, y0 + RB_T - 1, x0 + RB_L + RB_W + 1, y0 + RB_T + RB_H + 1, 0);
        hx = x0 + RB_L + (short)((long)cl.h * RB_W / 240);
        sy = y0 + RB_T + (short)((long)(240 - cl.s) * (RB_H - 1) / 240);
        dc_rawfill(dc, hx - 6, sy, hx - 1, sy + 1, 0);
        dc_rawfill(dc, hx + 2, sy, hx + 7, sy + 1, 0);
        dc_rawfill(dc, hx, sy - 6, hx + 1, sy - 1, 0);
        dc_rawfill(dc, hx, sy + 2, hx + 1, sy + 7, 0);
        for (k = 0; k < RB_H; k += 8)
            swatch(dc, x0 + LB_L, y0 + RB_T + k, x0 + LB_L + 16, y0 + RB_T + (k + 8 > RB_H ? RB_H : k + 8),
                   hsl2rgb(cl.h, cl.s, (short)(240 - (long)k * 240 / RB_H)));
        box(dc, x0 + LB_L - 1, y0 + RB_T - 1, x0 + LB_L + 17, y0 + RB_T + RB_H + 1, 0);
        dc_rawfill(dc, x0 + LB_L + 18, y0 + RB_T - 6, x0 + LB_L + 30, y0 + RB_T + RB_H + 6, 15);
        k = y0 + RB_T + (short)((long)(240 - cl.l) * (RB_H - 1) / 240);
        for (i = 0; i < 5; i++)
            dc_rawfill(dc, x0 + LB_L + 19 + i, k - i, x0 + LB_L + 20 + i, k + i + 1, 0);
        swatch(dc, x0 + RB_L, y0 + CUR_T, x0 + RB_L + 40, y0 + CUR_T + 52, cl.rgb);
        dc_rawfill(dc, x0 + RB_L + 40, y0 + CUR_T, x0 + RB_L + 80, y0 + CUR_T + 52, rgb2c(cl.rgb));
        box(dc, x0 + RB_L - 1, y0 + CUR_T - 1, x0 + RB_L + 81, y0 + CUR_T + 53, 0);
    }
    EndPaint(d, (void FAR *)&ps);
}

static void cc_fields(HWND d, int from_rgb)
{
    cl.busy = 1;
    if (from_rgb)
        rgb2hsl(cl.rgb, &cl.h, &cl.s, &cl.l);
    SetDlgItemInt(d, ID_C_RED, (BYTE)cl.rgb, 0);
    SetDlgItemInt(d, ID_C_GREEN, (BYTE)(cl.rgb >> 8), 0);
    SetDlgItemInt(d, ID_C_BLUE, (BYTE)(cl.rgb >> 16), 0);
    SetDlgItemInt(d, ID_C_HUE, cl.h, 0);
    SetDlgItemInt(d, ID_C_SAT, cl.s, 0);
    SetDlgItemInt(d, ID_C_LUM, cl.l, 0);
    cl.busy = 0;
    InvalidateRect(d, 0, 0);
}

static void cc_full(HWND d, int on)
{
    struct wnd FAR *w = wptr(d);
    static const short ids[] = { ID_C_HUE, ID_C_SAT, ID_C_LUM, ID_C_RED, ID_C_GREEN, ID_C_BLUE,
                                 ID_C_ADD, 723, 724, 725, 726, 727, 728, 0 };
    short i;
    cl.full = (BYTE)on;
    for (i = 0; ids[i]; i++)
        ShowWindow(GetDlgItem(d, ids[i]), on ? 5 : 0);
    if (!on) {                                  /* schmal wie Windows    */
        struct wnd FAR *o = wptr(w->owner);
        MoveWindow(d, w->wr.left, w->wr.top, 2 * 152 + 6, w->wr.bottom - w->wr.top, 1);
        (void)o;
    } else {
        MoveWindow(d, w->wr.left, w->wr.top, 2 * 300 + 6, w->wr.bottom - w->wr.top, 1);
        EnableWindow(GetDlgItem(d, ID_C_MIX), 0);
    }
}

static BOOL cc_proc(HWND d, WORD m, WORD wp, DWORD lp);
static BOOL cc_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    if (cd_hook(cl.hook, *(WORD FAR *)(cl.cc + 6), d, m, wp, m == WM_INITDIALOG ? (DWORD)cl.cc : lp, (IDLGPROC)cc_proc))
        return cd_ret;
    if (!st_use(&scl, d))
        return 0;
    switch (m) {
    case WM_INITDIALOG: {
        DWORD fl = *(DWORD FAR *)(cl.cc + 16);
        short i;
        static const short hidden[] = { 720, 721, 710, 702, 709, 713, 730, 731, 0 };
        for (i = 0; hidden[i]; i++)
            ShowWindow(GetDlgItem(d, hidden[i]), 0);
        if (!(fl & CC_SHOWHELP))
            hide(d, ID_HELP);
        if (fl & CC_PREVENTFULLOPEN)
            EnableWindow(GetDlgItem(d, ID_C_MIX), 0);
        cc_full(d, (fl & CC_FULLOPEN) && !(fl & CC_PREVENTFULLOPEN));
        cc_fields(d, 1);
        return 1;
    }
    case WM_PAINT:
        cc_paint(d);
        return 1;
    case 0x0201: case 0x0203: {                 /* WM_LBUTTONDOWN/DBLCLK */
        short x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (x >= BX_L && x < BX_L + 8 * CW) {
            short k = -1;
            if (y >= BX_T && y < BX_T + 6 * CH)
                k = (x - BX_L) / CW + ((y - BX_T) / CH) * 8;
            else if (y >= CU_T && y < CU_T + 2 * CH)
                k = 48 + (x - BX_L) / CW + ((y - CU_T) / CH) * 8;
            if (k >= 0) {
                cl.sel = k;
                cl.rgb = k < 48 ? basic[k] : cl.cust[k - 48];
                cc_fields(d, 1);
                if (m == 0x0203)
                    post_msg(d, WM_COMMAND, IDOK, 0);
            }
        } else if (cl.full && y >= RB_T && y < RB_T + RB_H) {
            if (x >= RB_L && x < RB_L + RB_W) {
                cl.h = (short)((long)(x - RB_L) * 239 / RB_W);
                cl.s = (short)(240 - (long)(y - RB_T) * 240 / RB_H);
            } else if (x >= LB_L && x < LB_L + 30)
                cl.l = (short)(240 - (long)(y - RB_T) * 240 / RB_H);
            else
                return 1;
            cl.rgb = hsl2rgb(cl.h, cl.s, cl.l);
            cc_fields(d, 0);
        }
        return 1;
    }
    case WM_COMMAND:
        switch (wp) {
        case ID_C_RED: case ID_C_GREEN: case ID_C_BLUE:
            if (HIWORD(lp) == 0x0300 && !cl.busy) {     /* EN_CHANGE     */
                WORD r = GetDlgItemInt(d, ID_C_RED, 0, 0), g = GetDlgItemInt(d, ID_C_GREEN, 0, 0);
                WORD b = GetDlgItemInt(d, ID_C_BLUE, 0, 0);
                cl.rgb = (DWORD)(r > 255 ? 255 : r) | ((DWORD)(g > 255 ? 255 : g) << 8) |
                         ((DWORD)(b > 255 ? 255 : b) << 16);
                rgb2hsl(cl.rgb, &cl.h, &cl.s, &cl.l);
                cl.busy = 1;
                SetDlgItemInt(d, ID_C_HUE, cl.h, 0);
                SetDlgItemInt(d, ID_C_SAT, cl.s, 0);
                SetDlgItemInt(d, ID_C_LUM, cl.l, 0);
                cl.busy = 0;
                InvalidateRect(d, 0, 0);
            }
            return 1;
        case ID_C_HUE: case ID_C_SAT: case ID_C_LUM:
            if (HIWORD(lp) == 0x0300 && !cl.busy) {
                WORD h = GetDlgItemInt(d, ID_C_HUE, 0, 0), sa = GetDlgItemInt(d, ID_C_SAT, 0, 0);
                WORD l = GetDlgItemInt(d, ID_C_LUM, 0, 0);
                cl.h = h > 239 ? 239 : h; cl.s = sa > 240 ? 240 : sa; cl.l = l > 240 ? 240 : l;
                cl.rgb = hsl2rgb(cl.h, cl.s, cl.l);
                cl.busy = 1;
                SetDlgItemInt(d, ID_C_RED, (BYTE)cl.rgb, 0);
                SetDlgItemInt(d, ID_C_GREEN, (BYTE)(cl.rgb >> 8), 0);
                SetDlgItemInt(d, ID_C_BLUE, (BYTE)(cl.rgb >> 16), 0);
                cl.busy = 0;
                InvalidateRect(d, 0, 0);
            }
            return 1;
        case ID_C_MIX:
            cc_full(d, 1);
            return 1;
        case ID_C_ADD: {                        /* in das gewaehlte bzw. naechste Feld */
            short k = cl.sel >= 48 ? cl.sel - 48 : 0;
            cl.cust[k] = cl.rgb;
            cl.sel = 48 + (k + 1) % 16;
            InvalidateRect(d, 0, 0);
            return 1;
        }
        case IDOK:
        case IDCANCEL: {                        /* eigene Farben bleiben */
            DWORD FAR *cu = *(DWORD FAR * FAR *)(cl.cc + 12);   /* auch bei */
            short i;                            /* Abbrechen (R_PR2)     */
            if (wp == IDOK)
                *(DWORD FAR *)(cl.cc + 8) = cl.rgb;
            if (cu)
                for (i = 0; i < 16; i++) cu[i] = cl.cust[i];
            EndDialog(d, wp == IDOK);
            return 1;
        }
        }
    }
    return 0;
}

static BOOL cc_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = scl.cur;
    BOOL r;
    if (!st_use(&scl, d))
        return 0;
    r = cc_pr(d, m, wp, lp);
    if (alt != d)
        st_use(&scl, alt);
    return r;
}

BOOL API ChooseColor(BYTE FAR *p)
{
    HWND owner = *(WORD FAR *)(p + 4), d;
    DWORD fl = *(DWORD FAR *)(p + 16);
    DWORD FAR *cu = *(DWORD FAR * FAR *)(p + 12);
    WORD hinst = *(WORD FAR *)(p + 6);
    static WORD sel;
    const BYTE FAR *tpl;
    short i;
    cderr = *(DWORD FAR *)p != 32;              /* CDERR_STRUCTSIZE      */
    if (cderr || !st_new(&scl))
        return 0;
    cl.cc = p;
    cl.hook = (fl & CC_ENABLEHOOK) ? *(DWORD FAR *)(p + 24) : 0;
    cl.rgb = (fl & CC_RGBINIT) ? *(DWORD FAR *)(p + 8) & 0xFFFFFFL : 0;
    cl.sel = -1;
    for (i = 0; i < 16; i++)
        cl.cust[i] = cu ? cu[i] : 0xFFFFFFL;
    for (i = 0; i < 48; i++)
        if (basic[i] == cl.rgb) { cl.sel = i; break; }
    tpl = cd_tpl(fl, CC_ENABLETEMPLATE, CC_ENABLETEMPLATEHANDLE, hinst,
                 *(LPCSTR FAR *)(p + 28), dlg_CHOOSE_COLOR, &sel);
    d = dlg_tpl(tpl, tpl == dlg_CHOOSE_COLOR ? 0 : hinst, owner, (IDLGPROC)cc_proc, (DWORD)p);
    if (sel)
        seg_del(sel);
    if (!d) {
        st_end(&scl, ST_PEND);
        cderr = 2;
        return 0;
    }
    i = dlg_run(d, owner);
    st_end(&scl, d);
    return i == 1;
}

/* ---- Schriftart (CHOOSE_FONT) - es gibt nur die Systemschrift ---- */
#define CF_SHOWHELP   0x00000004UL
#define CF_ENABLEHOOK 0x00000008UL
#define CF_ENABLETEMPLATE 0x00000010UL
#define CF_ENABLETEMPLATEHANDLE 0x00000020UL
#define CF_INITTOLOGFONTSTRUCT 0x00000040UL
#define CF_EFFECTS    0x00000100UL
#define CF_APPLY      0x00000200UL
#define CF_LIMITSIZE  0x00002000UL
#define ID_F_FACE  0x470        /* cmb1 */
#define ID_F_STYLE 0x471        /* cmb2 */
#define ID_F_SIZE  0x472        /* cmb3 */
#define ID_F_COLOR 0x473        /* cmb4 */
#define ID_F_SCRIPT 0x474       /* cmb5 */
#define ID_F_STRIKE 0x410
#define ID_F_UNDER 0x411
#define ID_F_APPLY 0x402        /* psh3 */
#define CB_FINDSTRINGEXACT 0x0418
#define CB_SETITEMDATA 0x0411
#define CB_GETITEMDATA 0x0410
#define WM_CHOOSEFONT_GETLOGFONT 0x0401

static const char *fstyle[] = { "Standard", "Kursiv", "Fett", "Fett Kursiv" };
static const BYTE fsizes[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72, 0 };
static const char *cname[16] = { "Schwarz", "Dunkelrot", "Dunkelgr\xFCn", "Oliv\0", "Dunkelblau",
    "Violett", "Blaugr\xFCn", "Grau", "Silber", "Rot", "Hellgr\xFCn", "Gelb\0\0", "Blau",
    "Magenta", "T\xFCrkis", "Wei\xDF\0" };
static const DWORD crgb[16] = { 0x000000L, 0x000080L, 0x008000L, 0x008080L, 0x800000L,
    0x800080L, 0x808000L, 0x808080L, 0xC0C0C0L, 0x0000FFL, 0x00FF00L, 0x00FFFFL, 0xFF0000L,
    0xFF00FFL, 0xFFFF00L, 0xFFFFFFL };

static struct {
    BYTE FAR *cf;
    DWORD hook;
    char face[32];              /* Name des Programms: gilt, solange keine
                                   Schrift der Liste gewaehlt ist        */
} cf;
static struct stk __far scf = { &cf, sizeof(cf), 0, 0, 0 };
#define CF_BOTH       0x00000003UL
#define CF_USESTYLE   0x00000080UL
#define CF_ANSIONLY   0x00000400UL
#define CF_FIXEDPITCHONLY 0x00004000UL
#define CF_FORCEFONTEXIST 0x00010000UL
#define CF_SCALABLEONLY 0x00020000UL
#define CF_TTONLY     0x00040000UL

static short cf_get(HWND d, short id)
{
    return (short)SendDlgItemMessage(d, id, CB_GETCURSEL, 0, 0);
}

/* Familie ins LOGFONT -> 1 = TrueType */
static int cf_face(HWND d, BYTE FAR *lf)
{
    static char fn[32];
    short i, n = tt_nface();
    GetDlgItemText(d, ID_F_FACE, fn, sizeof(fn));
    if (!fn[0] || (short)SendDlgItemMessage(d, ID_F_FACE, CB_FINDSTRINGEXACT, (WORD)-1,
                                            (DWORD)(void FAR *)fn) < 0)
        fstrncpy(fn, cf.face[0] ? cf.face : "System", sizeof(fn));
    fstrncpy((LPSTR)(lf + 18), fn, 32);
    lf[17] = 0x22;                              /* VARIABLE_PITCH|FF_SWISS */
    lf[13] = 0;                                 /* ANSI_CHARSET          */
    for (i = 0; i < n; i++)
        if (!fstricmp(tt_facename(i), fn)) {
            BYTE s = tt_facestyle(i);
            if (s & 0x10) lf[17] = 0x31;        /* FIXED_PITCH|FF_MODERN */
            if (s & 0x20) lf[13] = 2;           /* SYMBOL_CHARSET        */
            lf[16] = 4;                         /* PROOF_QUALITY         */
            return !(s & 0x40);                 /* TrueType, nicht .FON  */
        }
    n = tt_find(fn, 0);                         /* Ersatz (Courier New)? */
    return (short)n >= 0 && !(tt_facestyle(n) & 0x40);
}

/* Groesse im Feld, leer = 10; -1 = keine Zahl */
static short cf_pt(HWND d)
{
    static char t[8];
    short i, pt = 0;
    GetDlgItemText(d, ID_F_SIZE, t, sizeof(t));
    for (i = 0; t[i] == ' '; i++)
        ;
    if (!t[i])
        return 10;
    for (; t[i] >= '0' && t[i] <= '9' && pt < 1000; i++)
        pt = pt * 10 + (t[i] - '0');
    while (t[i] == ' ')
        i++;
    return t[i] ? -1 : pt ? pt : 10;
}
static const char __far cm_zahl[] = "Die Schriftgr\xF6\xDF" "e mu\xDF eine Zahl sein.";
static const char __far cm_gr[] = "Diese Schriftgr\xF6\xDF" "e l\xE4\xDFt das Programm nicht zu.";
static const char __far cm_art[] = "Diese Schriftart gibt es nicht.";
/* OK: Eingaben brauchbar? (Meldungen wie Windows, R_PR2) */
static int cf_gut(HWND d)
{
    DWORD fl = *(DWORD FAR *)(cf.cf + 14);
    short pt = cf_pt(d);
    static char fn[32];
    LPCSTR t = 0;
    GetDlgItemText(d, ID_F_FACE, fn, sizeof(fn));
    if (pt < 0)
        t = cm_zahl;
    else if ((fl & CF_LIMITSIZE) && (pt < *(short FAR *)(cf.cf + 42) || pt > *(short FAR *)(cf.cf + 44)))
        t = cm_gr;
    else if ((fl & CF_FORCEFONTEXIST) &&
             (short)SendDlgItemMessage(d, ID_F_FACE, CB_FINDSTRINGEXACT, (WORD)-1,
                                       (DWORD)(void FAR *)fn) < 0)
        t = cm_art;
    if (!t)
        return 1;
    MessageBox(d, t, "Schriftart", 0x30);
    st_use(&scf, d);
    return 0;
}

static void cf_store(HWND d)                    /* Auswahl -> LOGFONT usw. */
{
    BYTE FAR *p = cf.cf;
    BYTE FAR *lf = *(BYTE FAR * FAR *)(p + 8);
    DWORD fl = *(DWORD FAR *)(p + 14);
    short st = cf_get(d, ID_F_STYLE), pt = cf_pt(d), tt = 0;
    if (pt < 0) pt = 10;
    if (st < 0) st = 0;
    *(short FAR *)(p + 12) = pt * 10;
    if (lf) {
        fmemset(lf, 0, 50);
        *(short FAR *)lf = -(short)(((long)pt * 96 + 36) / 72);
        *(short FAR *)(lf + 8) = (st & 2) ? 700 : 400;
        lf[10] = (BYTE)(st & 1);
        if (fl & CF_EFFECTS) {
            lf[11] = (BYTE)SendDlgItemMessage(d, ID_F_UNDER, BM_GETCHECK, 0, 0);
            lf[12] = (BYTE)SendDlgItemMessage(d, ID_F_STRIKE, BM_GETCHECK, 0, 0);
        }
        tt = cf_face(d, lf);
    }
    if ((fl & CF_EFFECTS) && cf_get(d, ID_F_COLOR) >= 0)
        *(DWORD FAR *)(p + 18) = crgb[cf_get(d, ID_F_COLOR)];
    if ((fl & CF_USESTYLE) && *(LPSTR FAR *)(p + 36))
        fstrncpy(*(LPSTR FAR *)(p + 36), fstyle[st], 32);       /* LF_FACESIZE */
    *(WORD FAR *)(p + 40) = 0x2000 | ((st & 2) ? 0x100 : 0x400) | ((st & 1) ? 0x200 : 0) |
                            (tt ? 4 : 0);       /* TRUETYPE_FONTTYPE     */
}

static void cf_paint(HWND d)
{
    struct paintst ps;                  /* nicht static: BeginPaint kann an andere Tasks abgeben */
    struct wnd FAR *w = wptr(d);
    HDC dc = BeginPaint(d, (void FAR *)&ps);
    short x = w->cr.left + 206, y = w->cr.top + 206, c = cf_get(d, ID_F_COLOR);
    BYTE fg = c >= 0 ? rgb2c(crgb[c]) : 0;
    static BYTE lf[50];
    static char t[8];
    short st = cf_get(d, ID_F_STYLE), pt = 0, i;
    HFONT f, of;
    RECT r;
    dc_rawfill(dc, x, y, x + 218, y + 44, 15);
    GetDlgItemText(d, ID_F_SIZE, t, sizeof(t));
    for (i = 0; t[i] >= '0' && t[i] <= '9'; i++)
        pt = pt * 10 + (t[i] - '0');
    if (pt <= 0 || pt > 36) pt = pt > 36 ? 36 : 10;  /* passt ins Musterfeld */
    fmemset(lf, 0, 50);
    *(short FAR *)lf = -(short)(((long)pt * 96 + 36) / 72);
    *(short FAR *)(lf + 8) = (st > 0 && (st & 2)) ? 700 : 400;
    lf[10] = (BYTE)(st > 0 && (st & 1));
    lf[11] = (BYTE)SendDlgItemMessage(d, ID_F_UNDER, BM_GETCHECK, 0, 0);
    lf[12] = (BYTE)SendDlgItemMessage(d, ID_F_STRIKE, BM_GETCHECK, 0, 0);
    cf_face(d, lf);
    f = CreateFontIndirect((void FAR *)lf);
    of = SelectObject(dc, f);
    SetTextColor(dc, c >= 0 ? crgb[c] : 0);
    SetBkMode(dc, 1);                           /* TRANSPARENT */
    r.left = 206; r.top = 206; r.right = 206 + 218; r.bottom = 206 + 44;
    DrawText(dc, "AaBbYyZz", 8, (void FAR *)&r, 0x25);  /* CENTER|VCENTER|SINGLELINE */
    SelectObject(dc, of);
    DeleteObject(f);
    (void)fg;
    EndPaint(d, (void FAR *)&ps);
}

static BOOL cf_proc(HWND d, WORD m, WORD wp, DWORD lp);
static BOOL cf_pr(HWND d, WORD m, WORD wp, DWORD lp)
{
    BYTE FAR *p = cf.cf;
    if (cd_hook(cf.hook, *(WORD FAR *)(p + 34), d, m, wp, m == WM_INITDIALOG ? (DWORD)p : lp, (IDLGPROC)cf_proc))
        return cd_ret;
    if (!st_use(&scf, d))
        return 0;
    switch (m) {
    case WM_INITDIALOG: {
        DWORD fl = *(DWORD FAR *)(p + 14);
        BYTE FAR *lf = *(BYTE FAR * FAR *)(p + 8);
        short i, st = 0, pt = *(short FAR *)(p + 12) / 10, lo = 0, hi = 999;
        static char t[8];
        if (fl & CF_LIMITSIZE) {
            lo = *(short FAR *)(p + 42);
            hi = *(short FAR *)(p + 44);
        }
        if (!(fl & (CF_FIXEDPITCHONLY | CF_TTONLY | CF_SCALABLEONLY)))
            SendDlgItemMessage(d, ID_F_FACE, CB_ADDSTRING, 0, (DWORD)(void FAR *)"System");
        for (i = 0; i < tt_nface(); i++)        /* Familien, jede einmal */
            if (tt_facename(i)[0] && !((fl & CF_FIXEDPITCHONLY) && !(tt_facestyle(i) & 0x10)) &&
                !((fl & CF_ANSIONLY) && (tt_facestyle(i) & 0x20)) &&
                !((fl & (CF_TTONLY | CF_SCALABLEONLY)) && (tt_facestyle(i) & 0x40)) && (short)SendDlgItemMessage(d, ID_F_FACE, CB_FINDSTRINGEXACT, (WORD)-1,
                    (DWORD)tt_facename(i)) < 0)
                SendDlgItemMessage(d, ID_F_FACE, CB_ADDSTRING, 0, (DWORD)tt_facename(i));
        i = -1;
        if ((fl & CF_INITTOLOGFONTSTRUCT) && lf && lf[18])
            i = (short)SendDlgItemMessage(d, ID_F_FACE, CB_FINDSTRINGEXACT, (WORD)-1,
                    (DWORD)(void FAR *)(lf + 18));
        cf.face[0] = 0;
        if (i < 0 && (fl & CF_INITTOLOGFONTSTRUCT) && lf && lf[18]) {
            /* gibt es hier nicht: der Name bleibt stehen und gilt weiter,
               bis eine andere gewaehlt wird */
            fstrncpy(cf.face, (LPCSTR)(lf + 18), sizeof(cf.face));
            SetDlgItemText(d, ID_F_FACE, cf.face);
        } else {
            if (i < 0)
                i = (short)SendDlgItemMessage(d, ID_F_FACE, CB_FINDSTRINGEXACT, (WORD)-1,
                        (DWORD)(void FAR *)"System");
            if (i < 0)
                i = 0;
            SendDlgItemMessage(d, ID_F_FACE, CB_GETLBTEXT, i, (DWORD)(void FAR *)cf.face);
            SendDlgItemMessage(d, ID_F_FACE, CB_SETCURSEL, i, 0);
        }
        for (i = 0; i < 4; i++)
            SendDlgItemMessage(d, ID_F_STYLE, CB_ADDSTRING, 0, (DWORD)(void FAR *)fstyle[i]);
        {                                       /* Groessen nach Zahl, nicht als Text */
            struct wnd FAR *sw = wptr(GetDlgItem(d, ID_F_SIZE));
            if (sw) sw->style &= ~0x0100UL;    /* CBS_SORT              */
        }
        for (i = 0; fsizes[i]; i++) {
            short v = fsizes[i], k = 0;
            if (v < lo || v > hi)
                continue;
            if (v >= 10) t[k++] = (char)('0' + v / 10);
            t[k++] = (char)('0' + v % 10);
            t[k] = 0;
            SendDlgItemMessage(d, ID_F_SIZE, CB_ADDSTRING, 0, (DWORD)(void FAR *)t);
        }
        for (i = 0; i < 16; i++)
            SendDlgItemMessage(d, ID_F_COLOR, CB_ADDSTRING, 0, (DWORD)(void FAR *)cname[i]);
        SendDlgItemMessage(d, ID_F_SCRIPT, CB_ADDSTRING, 0, (DWORD)(void FAR *)"Westlich");
        SendDlgItemMessage(d, ID_F_SCRIPT, CB_SETCURSEL, 0, 0);
        if ((fl & CF_INITTOLOGFONTSTRUCT) && lf) {
            short hgt = *(short FAR *)lf;
            if (hgt < 0) pt = (short)(((long)-hgt * 72 + 48) / 96);
            st = (*(short FAR *)(lf + 8) >= 600 ? 2 : 0) | (lf[10] ? 1 : 0);
            SendDlgItemMessage(d, ID_F_UNDER, BM_SETCHECK, lf[11] != 0, 0);
            SendDlgItemMessage(d, ID_F_STRIKE, BM_SETCHECK, lf[12] != 0, 0);
        }
        if (pt <= 0) pt = 10;
        if ((fl & CF_USESTYLE) && *(LPCSTR FAR *)(p + 36))      /* Stil mit Namen */
            for (i = 0; i < 4; i++)
                if (!fstricmp(*(LPCSTR FAR *)(p + 36), fstyle[i]))
                    st = i;
        SendDlgItemMessage(d, ID_F_STYLE, CB_SETCURSEL, st, 0);
        SetDlgItemInt(d, ID_F_SIZE, pt, 0);
        GetDlgItemText(d, ID_F_SIZE, t, sizeof(t));
        if (SendDlgItemMessage(d, ID_F_SIZE, CB_FINDSTRINGEXACT, (WORD)-1, (DWORD)(void FAR *)t) >= 0)
            SendDlgItemMessage(d, ID_F_SIZE, CB_SETCURSEL,
                (WORD)SendDlgItemMessage(d, ID_F_SIZE, CB_FINDSTRINGEXACT, (WORD)-1, (DWORD)(void FAR *)t), 0);
        for (i = 0; i < 16; i++)
            if (crgb[i] == (*(DWORD FAR *)(p + 18) & 0xFFFFFFL)) break;
        SendDlgItemMessage(d, ID_F_COLOR, CB_SETCURSEL, i < 16 ? i : 0, 0);
        if (!(fl & CF_EFFECTS)) {
            static const short e[] = { 0x430, ID_F_STRIKE, ID_F_UNDER, 0x443, ID_F_COLOR, 0 };
            for (i = 0; e[i]; i++) hide(d, e[i]);
        }
        if (!(fl & CF_APPLY)) hide(d, ID_F_APPLY);
        if (!(fl & CF_SHOWHELP)) hide(d, ID_HELP);
        return 1;
    }
    case WM_PAINT:
        cf_paint(d);
        return 1;
    case WM_CHOOSEFONT_GETLOGFONT:
        cf_store(d);
        if (lp && *(DWORD FAR *)(p + 8))
            fmemcpy((void FAR *)lp, *(void FAR * FAR *)(p + 8), 50);
        return 1;
    case WM_COMMAND:
        switch (wp) {
        case ID_F_COLOR: case ID_F_UNDER: case ID_F_STRIKE: case ID_F_STYLE: case ID_F_SIZE:
        case ID_F_FACE:
            InvalidateRect(d, 0, 0);
            return 1;
        case ID_F_APPLY:
            if (cf_gut(d))
                cf_store(d);
            return 1;
        case IDOK:
            if (cf_gut(d)) {
                cf_store(d);
                EndDialog(d, 1);
            }
            return 1;
        case IDCANCEL:
            EndDialog(d, 0);
            return 1;
        }
    }
    return 0;
}

static BOOL cf_proc(HWND d, WORD m, WORD wp, DWORD lp)
{
    HWND alt = scf.cur;
    BOOL r;
    if (!st_use(&scf, d))
        return 0;
    r = cf_pr(d, m, wp, lp);
    if (alt != d)
        st_use(&scf, alt);
    return r;
}

BOOL API ChooseFont(BYTE FAR *p)
{
    HWND owner = *(WORD FAR *)(p + 4), d;
    DWORD fl = *(DWORD FAR *)(p + 14);
    WORD hinst = *(WORD FAR *)(p + 34);
    static WORD sel;
    const BYTE FAR *tpl;
    short i;
    cderr = *(DWORD FAR *)p != 46 ? 1 :         /* CDERR_STRUCTSIZE      */
            !(fl & CF_BOTH) ? 0x2001 :          /* CFERR_NOFONTS         */
            (fl & CF_LIMITSIZE) && *(short FAR *)(p + 42) > *(short FAR *)(p + 44) ?
            0x2002 : 0;                         /* CFERR_MAXLESSTHANMIN  */
    if (cderr || !st_new(&scf))
        return 0;
    cf.cf = p;
    cf.hook = (fl & CF_ENABLEHOOK) ? *(DWORD FAR *)(p + 26) : 0;
    tpl = cd_tpl(fl, CF_ENABLETEMPLATE, CF_ENABLETEMPLATEHANDLE, hinst,
                 *(LPCSTR FAR *)(p + 30), dlg_CHOOSE_FONT, &sel);
    d = dlg_tpl(tpl, tpl == dlg_CHOOSE_FONT ? 0 : hinst, owner, (IDLGPROC)cf_proc, (DWORD)p);
    if (sel)
        seg_del(sel);
    if (!d) {
        st_end(&scf, ST_PEND);
        cderr = 2;
        return 0;
    }
    i = dlg_run(d, owner);
    st_end(&scf, d);
    return i == 1;
}

/* ---- Drucken: PrintDlg und die Druckdialoge stehen in print.c ---- */

/* Dialogprozeduren von COMMDLG als Exporte (wie Wine): Programme, die
   eigene Vorlagen mit einer fremden Prozedur verbinden, rufen sie direkt.
   Die Druckdialoge (PrintDlgProc, PrintSetupDlgProc) stehen in print.c. */
BOOL API FileOpenDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return fd_proc(d, m, wp, lp); }
BOOL API FileSaveDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return fd_proc(d, m, wp, lp); }
BOOL API ColorDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return cc_proc(d, m, wp, lp); }
BOOL API FindTextDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return fr_proc(d, m, wp, lp); }
BOOL API ReplaceTextDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return fr_proc(d, m, wp, lp); }
BOOL API FormatCharDlgProc(HWND d, WORD m, WORD wp, DWORD lp) { return cf_proc(d, m, wp, lp); }
short API FontStyleEnumProc(DWORD lf, DWORD tm, short type, DWORD lp)
{ (void)lf; (void)tm; (void)type; (void)lp; return 1; }
short API FontFamilyEnumProc(DWORD lf, DWORD tm, short type, DWORD lp)
{ (void)lf; (void)tm; (void)type; (void)lp; return 1; }
