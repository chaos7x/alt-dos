/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Nachrichten und Prozeduren zwischen 32 und 16 Bit
 * (docs/WIN32S.md). Zwei Richtungen:
 *
 *   send32   das Programm ruft (SendMessage, DefWindowProc ...): Nachricht
 *            nach 16 Bit, Strukturen und Texte in 16-Bit-Speicher
 *   W32_WP   die Oberflaeche ruft eine Prozedur des Programms: Nachricht
 *            nach 32 Bit, Strukturen und Texte ins Fenster (Stapel des
 *            Umschlags oder w32_xfer)
 *
 * Beide merken sich, was gerade unterwegs ist (struct xl, Kette ab
 * w32env.xl). Kommt dieselbe Nachricht in der Gegenrichtung an, gelten die
 * urspruenglichen Werte: ein Programm, das sich selbst eine Nachricht
 * schickt, sieht seine eigenen Zeiger, und DefWindowProc bekommt die
 * Struktur der Oberflaeche zurueck. Springt eine Ausnahme ueber Aufrufe
 * hinweg, stellt w32thk.asm die Kette wieder her (W_XL0).
 *
 * Nummern: die Nachrichten der Steuerelemente liegen bei Win16 alle ab
 * WM_USER und haengen von der Klasse ab, bei Win32 hat jede ihre eigene.
 */
#include "w32.h"

LONG API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
LONG API DefDlgProc(HWND h, WORD m, WORD wp, DWORD lp);
LONG API DefFrameProc(HWND h, HWND client, WORD msg, WORD wp, DWORD lp);
LONG API DefMDIChildProc(HWND h, WORD msg, WORD wp, DWORD lp);
LONG API CallWindowProc(WNDPROC p, HWND h, WORD m, WORD wp, DWORD lp);
LONG API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
HWND API GetDlgItem(HWND p, short id);
BOOL API GetMessage(MSG FAR *m, HWND h, WORD lo, WORD hi);
BOOL API PeekMessage(MSG FAR *m, HWND h, WORD lo, WORD hi, WORD rem);
BOOL API TranslateMessage(const MSG FAR *m);
LONG API DispatchMessage(const MSG FAR *m);
BOOL API IsDialogMessage(HWND d, MSG FAR *m);
short API TranslateAccelerator(HWND h, WORD acc, MSG FAR *msg);
LONG API TranslateMDISysAccel(HWND client, const MSG FAR *msg);
BOOL API CallMsgFilter(MSG FAR *m, short code);
short API GetClassName(HWND h, LPSTR s, short n);
LONG API GetWindowLong(HWND h, short i);
short API GetMenuItemCount(HMENU h);
HMENU API GetSubMenu(HMENU h, short pos);

/* ---- Umsetzen ------------------------------------------------------------ */
short w32_co(DWORD v)                   /* Koordinate, CW_USEDEFAULT      */
{
    long l = (long)v;
    if (v == 0x80000000UL)
        return (short)0x8000;
    return l > 32767 ? 32767 : l < -32767 ? -32767 : (short)l;
}
LPCSTR w32_text(DWORD off, char FAR *b, WORD n)
{
    if (off < 0x10000UL)
        return (LPCSTR)off;
    w32_str(ENV->dsel, off, b, n);
    return b;
}
DWORD w32_flen(DWORD off)
{
    char b[65];
    DWORD o = off;
    WORD n;
    do {
        n = w32_str(ENV->dsel, o, b, sizeof(b));
        o += n;
    } while (n == sizeof(b) - 1);
    return o - off;
}
WORD w32_cv(const char __far *d, void FAR *p16, void FAR *p32, int to16)
{
    BYTE FAR *a = p16, FAR *b = p32;
    for (; *d; d++)
        switch (*d) {
        case 'w':
            if (to16) *(WORD FAR *)a = *(WORD FAR *)b;
            else      *(DWORD FAR *)b = *(WORD FAR *)a;
            a += 2; b += 4;
            break;
        case 'c':
            if (to16) *(short FAR *)a = w32_co(*(DWORD FAR *)b);
            else      *(long FAR *)b = *(short FAR *)a;
            a += 2; b += 4;
            break;
        case 'l':
            if (to16) *(DWORD FAR *)a = *(DWORD FAR *)b;
            else      *(DWORD FAR *)b = *(DWORD FAR *)a;
            a += 4; b += 4;
            break;
        case 'x':
            if (to16) *a = *b;
            else      *(WORD FAR *)b = *a;
            a++; b += 2;
            break;
        case 'b':
            if (to16) *a = *b;
            else      *b = *a;
            a++; b++;
            break;
        }
    return OFFOF(b) - OFFOF(p32);
}
void w32_get(const char __far *d, void FAR *p16, DWORD off)
{
    BYTE b[128];
    WORD n = 0;
    const char __far *q;
    for (q = d; *q; q++)
        n += *q == 'x' ? 2 : *q == 'b' ? 1 : 4;
    GET(off, b, n);
    w32_cv(d, p16, b, 1);
}
void w32_put(const char __far *d, void FAR *p16, DWORD off)
{
    BYTE b[128];
    WORD n = w32_cv(d, p16, b, 0);
    PUT(off, b, n);
}

/* Platz im Fenster fuer die Dauer eines Aufrufs: der Rest der 64 KB mit den
   Stummeln von KERNEL32.DLL, wie ein Stapel (w32env.xf, zurueck mit xl) */
#define XF_LO 0x1000
#define XF_HI 0xFF00U
DWORD w32_xfer(const void FAR *p, DWORD n)
{
    struct w32env FAR *e = ENV;
    WORD o = e->xf < XF_LO ? XF_LO : e->xf, k;
    if (n > (DWORD)(XF_HI - o))
        return 0;
    k = o + (WORD)n;
    if (k > (e->xfc < XF_LO ? XF_LO : e->xfc)) {
        WORD c = e->xfc < XF_LO ? XF_LO : e->xfc;
        if (!w32_mem(e, W32M_COMMIT, e->xfb + c, k - c))
            return 0;
        e->xfc = (k + 0xFFF) & 0xF000;
    }
    e->xf = (k + 3) & ~3;
    if (p)
        w32_cpy(e->dsel, e->xfb + o, (void FAR *)p, (WORD)n, 1);
    return e->xfb + o;
}

/* ---- Prozeduren ---------------------------------------------------------- */
DWORD w32_mkproc(DWORD proc, BYTE kind)
{
    struct w32env FAR *e = PENV;
    BYTE FAR *q = MKFP(e->cs16, 0);
    WORD i;
    if (!proc)
        return 0;
    if (HIWORD(proc) == 0xFFFF) {       /* war einmal eine Win16-Prozedur */
        q += LOWORD(proc);
        return LOWORD(proc) < W32_CSEG && q[11] == P_OLD ? *(DWORD FAR *)(q + 2) : 0;
    }
    for (i = 0; i < e->ncls; i++, q += 16)
        if (*(DWORD FAR *)(q + (kind >= P_HOOK ? 12 : 2)) == proc && q[11] == kind)
            return MAKELONG(i * 16, e->cs16x);
    if (i >= W32_CSEG / 16) {
        glogfn("W32: Stummel der Prozeduren voll ", i);
        return 0;
    }
    e->ncls++;
    q[0] = 0x66; q[1] = 0x68;           /* push dword proc                */
    *(DWORD FAR *)(q + 2) = kind >= P_HOOK ? i * 16 : proc;
    if (kind >= P_HOOK)                 /* Haken: Art und Prozedur        */
        *(DWORD FAR *)(q + 12) = proc;
    q[6] = 0xEA;                        /* jmp far                        */
    *(DWORD FAR *)(q + 7) = (DWORD)(void FAR *)(kind >= P_HOOK ? w32_hproc :
                                                kind == P_TIMER ? w32_tproc :
                                                kind == P_MM ? w32_mproc :
                                                kind == P_UT ? w32_uproc :
                                                kind == P_DDE ? w32_xproc :
                                                kind == P_ENUM ? w32_eproc :
                                                kind == P_DDA ? w32_dproc :
                                                kind == P_FONT ? w32_fproc :
                                                kind == P_ABORT ? w32_aproc : w32_wproc);
    q[11] = kind;
    return MAKELONG(i * 16, e->cs16x);
}
/* Prozedur, wie sie das Programm sieht: seine eigene Adresse oder, fuer eine
   Win16-Prozedur (BUTTON ...), eine Kennung FFFFxxxxh fuer CallWindowProc
   und SetWindowLong */
DWORD w32_unproc(DWORD proc)
{
    struct w32env FAR *e = PENV;
    BYTE FAR *q = MKFP(e->cs16, 0);
    WORD i;
    if (!proc)
        return 0;
    if (HIWORD(proc) == e->cs16x)
        return *(DWORD FAR *)(q + LOWORD(proc) + 2);
    for (i = 0; i < e->ncls; i++, q += 16)
        if (*(DWORD FAR *)(q + 2) == proc && q[11] == P_OLD)
            return 0xFFFF0000UL | i * 16;
    if (i >= W32_CSEG / 16)
        return 0;
    e->ncls++;
    *(DWORD FAR *)(q + 2) = proc;
    q[11] = P_OLD;
    return 0xFFFF0000UL | i * 16;
}

/* ---- Nummern und Worte ---------------------------------------------------- */
#define WM_CREATE_        0x0001
#define WM_ACTIVATE_      0x0006
#define WM_SETTEXT_       0x000C
#define WM_GETTEXT_       0x000D
#define WM_CTLCOLOR_      0x0019
#define WM_VKEYTOITEM_    0x002E
#define WM_CHARTOITEM_    0x002F
#define WM_NCCREATE_      0x0081
#define WM_NCCALCSIZE_    0x0083
#define WM_COMMAND_       0x0111
#define WM_TIMER_         0x0113
#define WM_HSCROLL_       0x0114
#define WM_VSCROLL_       0x0115
#define WM_MENUSELECT_    0x011F
#define WM_MENUCHAR_      0x0120
#define WM_PARENTNOTIFY_  0x0210
#define WM_MDICREATE_     0x0220
#define WM_MDIACTIVATE_   0x0222
#define WM_MDIGETACTIVE_  0x0229
#define WM_MDISETMENU_    0x0230

/* Nachrichten der Steuerelemente bei Win32 */
#define EM32   0x00B0
#define BM32   0x00F0
#define CB32   0x0140
#define STM32  0x0170
#define LB32   0x0180

/* Win32-Nummern -> Win16 */
static WORD m16of(WORD m)
{
    if (m >= EM32 && m <= EM32 + 34)
        return m - EM32 + 0x400;
    if (m >= BM32 && m <= BM32 + 7)
        return m - BM32 + 0x400;
    if (m >= CB32 && m <= CB32 + 24)
        return m - CB32 + 0x400;
    if (m >= STM32 && m <= STM32 + 3)
        return m - STM32 + 0x400;
    if (m >= LB32 && m <= LB32 + 34)
        return m - LB32 + 0x401;
    if (m >= 0x132 && m <= 0x138)
        return WM_CTLCOLOR_;
    return m;
}
static WORD m32of(HWND h, WORD m, DWORD lp)
{
    char c[16];
    if (m == WM_CTLCOLOR_)
        return 0x132 + (HIWORD(lp) > 6 ? 0 : HIWORD(lp));
    if (m < 0x400 || m > 0x423 || !GetClassName(h, c, sizeof(c)))
        return m;
    m -= 0x400;
    if (!fstricmp(c, "EDIT") || !fstricmp(c, "RICHEDIT"))
        return m <= 34 ? EM32 + m : m + 0x400;
    if (!fstricmp(c, "BUTTON"))
        return m <= 7 ? BM32 + m : m + 0x400;
    if (!fstricmp(c, "COMBOBOX"))
        return m <= 24 ? CB32 + m : m + 0x400;
    if (!fstricmp(c, "LISTBOX") || !fstricmp(c, "COMBOLBOX"))
        return m ? LB32 + m - 1 : 0x400;
    if (!fstricmp(c, "STATIC"))
        return m <= 3 ? STM32 + m : m + 0x400;
    return m + 0x400;
}

/* Worte 16 -> 32 (m = Win32-Nummer); Zeiger bleiben, wie sie sind */
static void to32(WORD m, WORD wp, DWORD lp, DWORD FAR *w, DWORD FAR *l)
{
    *w = wp;
    *l = lp;
    switch (m) {
    case WM_COMMAND_:                   /* lp = Fenster, Meldung          */
    case WM_ACTIVATE_:                  /* lp = Fenster, verkleinert      */
    case WM_VKEYTOITEM_: case WM_CHARTOITEM_:   /* lp = Fenster, Stelle   */
        *w = MAKELONG(wp, HIWORD(lp));
        *l = LOWORD(lp);
        break;
    case WM_HSCROLL_: case WM_VSCROLL_: /* lp = Stelle, Fenster           */
    case WM_MENUCHAR_:                  /* lp = Art, Menue                */
        *w = MAKELONG(wp, LOWORD(lp));
        *l = HIWORD(lp);
        break;
    case WM_MENUSELECT_:                /* Untermenue: Win32 nennt die
                                           Stelle statt des Griffs        */
        *w = MAKELONG(wp, LOWORD(lp));
        *l = HIWORD(lp);
        if ((LOWORD(lp) & MF_POPUP) && LOWORD(lp) != 0xFFFF) {
            short i, n = GetMenuItemCount(HIWORD(lp));
            for (i = 0; i < n; i++)
                if (GetSubMenu(HIWORD(lp), i) == wp)
                    *w = MAKELONG(i, LOWORD(lp));
        }
        break;
    case WM_PARENTNOTIFY_:
        if (wp == 1 || wp == 2) {       /* WM_CREATE, WM_DESTROY          */
            *w = MAKELONG(wp, HIWORD(lp));
            *l = LOWORD(lp);
        }
        break;
    case WM_MDIACTIVATE_:               /* an ein Kind: wp = wird aktiv,
                                           lp = aktiv, nicht mehr aktiv   */
        if (lp) {
            *w = HIWORD(lp);
            *l = LOWORD(lp);
        }
        break;
    case WM_MDISETMENU_:
        *w = LOWORD(lp);
        *l = HIWORD(lp);
        break;
    case WM_TIMER_:
        *l = w32_unproc(lp);
        break;
    case 0x20A:                         /* WM_MOUSEWHEEL: Weg oben        */
        *w = MAKELONG(0, wp);
        break;
    case 0x3BD: case 0x3C9:             /* MM_WOM_DONE, MM_MOM_DONE       */
        *l = w32_mmhdr(m, lp);
        break;
    case EM32 + 1:                      /* EM_SETSEL                      */
        *w = (long)(short)LOWORD(lp);
        *l = (long)(short)HIWORD(lp);
        break;
    case EM32 + 6:                      /* EM_LINESCROLL                  */
        *w = (long)(short)HIWORD(lp);
        *l = (long)(short)LOWORD(lp);
        break;
    default:
        if (m >= 0x132 && m <= 0x138)
            *l = LOWORD(lp);
    }
}
static void to16(HWND h, WORD m, DWORD w, DWORD l, WORD FAR *wp, DWORD FAR *lp)
{
    *wp = LOWORD(w);
    *lp = l;
    switch (m) {
    case WM_COMMAND_: case WM_ACTIVATE_:
    case WM_VKEYTOITEM_: case WM_CHARTOITEM_:
        *lp = MAKELONG(LOWORD(l), HIWORD(w));
        break;
    case WM_HSCROLL_: case WM_VSCROLL_: case WM_MENUCHAR_:
        *lp = MAKELONG(HIWORD(w), LOWORD(l));
        break;
    case WM_MENUSELECT_:
        *lp = MAKELONG(HIWORD(w), LOWORD(l));
        if ((HIWORD(w) & MF_POPUP) && HIWORD(w) != 0xFFFF)
            *wp = GetSubMenu(LOWORD(l), LOWORD(w));
        break;
    case WM_PARENTNOTIFY_:
        if (LOWORD(w) == 1 || LOWORD(w) == 2)
            *lp = MAKELONG(LOWORD(l), HIWORD(w));
        break;
    case WM_MDIACTIVATE_:
        if (l || !w) {
            *wp = LOWORD(l) == h;
            *lp = MAKELONG(LOWORD(l), LOWORD(w));
        }
        break;
    case WM_MDISETMENU_:
        *wp = 0;
        *lp = MAKELONG(LOWORD(w), LOWORD(l));
        break;
    case WM_TIMER_:
        *lp = w32_mkproc(l, P_TIMER);
        break;
    case 0x20A:
        *wp = HIWORD(w);
        break;
    case EM32 + 1:
        *wp = 0;                        /* hinter 64 KB gibt es nichts    */
        *lp = MAKELONG((long)w > 0xFFFEL ? 0xFFFE : LOWORD(w), (long)l > 0xFFFEL ? 0xFFFF : LOWORD(l));
        break;
    case EM32 + 21: case CB32 + 1:      /* EM_, CB_LIMITTEXT: 0 = so viel wie geht */
        if (HIWORD(w))
            *wp = 0;
        break;
    case EM32 + 6:
        *wp = 0;
        *lp = MAKELONG(LOWORD(l), LOWORD(w));
        break;
    default:
        if (m >= 0x132 && m <= 0x138)
            *lp = MAKELONG(LOWORD(l), m - 0x132);
    }
}

/* ---- Zeiger ---------------------------------------------------------------- */
/* Art des Zeigers in lParam: S Struktur (Beschreibung wie w32_cv), T Text
   hinein, G Text heraus (wParam = Platz), L Text heraus (Laenge fragt
   m16 + 1), N Zeile eines Eingabefelds (erstes Wort = Platz), A Zahlen
   hinein, I Zahlen heraus (wParam = Anzahl), C CREATESTRUCT, M
   MDICREATESTRUCT, D COPYDATASTRUCT (Zahl, Laenge, Zeiger - mit 16 Bit
   ebenso, nur ist der Zeiger dort fern) */
#define S_RECT  "cccc"
#define S_WPOS  "wwccccw"
struct mk { WORD m; char k; const char __far *d; };
static const struct mk __far mks[] = {      /* nach m aufsteigend (kind)  */
    { WM_CREATE_,      'C', 0 },
    { WM_SETTEXT_,     'T', 0 },
    { WM_GETTEXT_,     'G', 0 },
    { 0x001A,          'T', 0 },                /* WM_WININICHANGE        */
    { 0x001B,          'T', 0 },                /* WM_DEVMODECHANGE       */
    { 0x0024,          'S', "cccccccccc" },     /* WM_GETMINMAXINFO       */
    { 0x002B,          'S', "wwcwwwwccccl" },   /* WM_DRAWITEM            */
    { 0x002C,          'S', "wwcwwl" },         /* WM_MEASUREITEM         */
    { 0x002D,          'S', "wwcwl" },          /* WM_DELETEITEM          */
    { 0x0039,          'S', "wwwclcl" },        /* WM_COMPAREITEM         */
    { 0x0046,          'S', S_WPOS },           /* WM_WINDOWPOSCHANGING   */
    { 0x0047,          'S', S_WPOS },
    { 0x004A,          'D', 0 },                /* WM_COPYDATA            */
    { WM_NCCREATE_,    'C', 0 },
    { WM_NCCALCSIZE_,  'S', S_RECT },
    { EM32 + 2,        'S', S_RECT },           /* EM_GETRECT, SETRECT... */
    { EM32 + 3,        'S', S_RECT },
    { EM32 + 4,        'S', S_RECT },
    { EM32 + 18,       'T', 0 },                /* EM_REPLACESEL          */
    { EM32 + 20,       'N', 0 },                /* EM_GETLINE             */
    { EM32 + 27,       'A', 0 },                /* EM_SETTABSTOPS         */
    { CB32 + 3,        't', 0 },                /* CB_ADDSTRING           */
    { CB32 + 5,        'T', 0 },                /* CB_DIR                 */
    { CB32 + 8,        'L', 0 },                /* CB_GETLBTEXT           */
    { CB32 + 10,       't', 0 },
    { CB32 + 12,       't', 0 },
    { CB32 + 13,       't', 0 },
    { CB32 + 18,       'S', S_RECT },           /* GETDROPPEDCONTROLRECT  */
    { CB32 + 24,       't', 0 },
    { LB32,            't', 0 },                /* LB_ADDSTRING           */
    { LB32 + 1,        't', 0 },
    { LB32 + 9,        'L', 0 },                /* LB_GETTEXT             */
    { LB32 + 12,       't', 0 },                /* LB_SELECTSTRING        */
    { LB32 + 13,       'T', 0 },                /* LB_DIR                 */
    { LB32 + 15,       't', 0 },
    { LB32 + 17,       'I', 0 },                /* LB_GETSELITEMS         */
    { LB32 + 18,       'A', 0 },                /* LB_SETTABSTOPS         */
    { LB32 + 22,       'T', 0 },                /* LB_ADDFILE             */
    { LB32 + 24,       'S', S_RECT },           /* LB_GETITEMRECT         */
    { LB32 + 34,       't', 0 },
    { WM_MDICREATE_,   'M', 0 }
};
/* selbst gezeichnete Listen ohne Texte: lParam ist eine Zahl */
static int nostr(HWND h, WORD m)
{
    WORD st = LOWORD(GetWindowLong(h, -16));
    if (!(st & 0x30))                   /* OWNERDRAWFIXED, VARIABLE       */
        return 0;
    return !(st & (m >= LB32 ? 0x40 : 0x200));
}
static char kind(HWND h, WORD m, DWORD wp, DWORD lp, const char __far * FAR *d)
{
    const struct mk __far *k;
    WORD a = 0, b = sizeof(mks) / sizeof(mks[0]), i;
    if (!lp || m > WM_MDICREATE_)
        return 0;
    while (a < b) {
        i = (a + b) >> 1;
        k = mks + i;
        if (k->m < m)
            a = i + 1;
        else if (k->m > m)
            b = i;
        else {
            *d = k->d;
            if (m == WM_NCCALCSIZE_ && wp)
                *d = "cccccccccccc";
            if (k->k == 't')
                return nostr(h, m) ? 0 : 'T';
            if (k->k == 'L' && nostr(h, m))
                return 'W';             /* DWORD heraus                   */
            return k->k;
        }
    }
    return 0;
}

struct xl {
    WORD  prev, xf;                     /* Kette, w32env.xf davor         */
    BYTE  dir, direct;                  /* 1 = send32, 2 = W32_WP; direct:
                                           das Programm sah l32 selbst    */
    char  k;
    HWND  h;
    WORD  m16, w16, m32;
    DWORD l16, w32, l32;
    const char __far *d;
};
static struct xl FAR *xl_find(BYTE dir)
{
    struct xl FAR *x;
    WORD sel = w32_tenv[cur_task], o = ((struct w32env FAR *)MKFP(sel, 0))->xl;
    while (o) {
        x = MKFP(sel, o);
        if (x->dir == dir)
            return x;
        o = x->prev;
    }
    return 0;
}
/* was Thread t desselben Programms gerade sendet */
static struct xl FAR *xl_from(int t)
{
    struct w32env FAR *e;
    struct xl FAR *x;
    if (PROG(t) != own_task() || !(e = MKFP(w32_tenv[t], 0))->xl)
        return 0;
    x = MKFP(SELOF(e), e->xl);
    return x->dir == 1 ? x : 0;
}
static void xl_push(struct xl FAR *x, BYTE dir)
{
    struct w32env FAR *e = ENV;
    x->prev = e->xl;
    x->xf = e->xf;
    x->dir = dir;
    x->direct = 0;
    e->xl = OFFOF(x);
}
static void xl_pop(struct xl FAR *x)
{
    struct w32env FAR *e = ENV;
    e->xl = x->prev;
    e->xf = x->xf;
}

/* CREATESTRUCT: 16 Bit (Win 3.1) und 32 Bit */
#define S_CS "lwwwccccl"                /* param, inst, menu, parent, cy, cx,
                                           y, x, style; name, cls, ex     */
struct cs16 {
    DWORD param; WORD hinst, menu, parent; short cy, cx, y, x;
    DWORD style; LPCSTR name, cls; DWORD ex;
};
struct cs32 {
    DWORD param, hinst, menu, parent; long cy, cx, y, x;
    DWORD style, name, cls, ex;
};
/* MDICREATESTRUCT: Klasse, Titel, hOwner, x, y, cx, cy, Stil, lParam */
struct md16 { LPCSTR cls, title; WORD owner; short x, y, cx, cy; DWORD style, lp; };
struct md32 { DWORD cls, title, owner; long x, y, cx, cy; DWORD style, lp; };

static DWORD txt32(LPCSTR s)            /* Text ins Fenster               */
{
    if (!SELOF(s))
        return (DWORD)s;
    if (SELOF(s) == SELOF(ENV))
        return ENV->flat + OFFOF(s);
    return w32_xfer(s, (DWORD)fstrlen(s) + 1);
}

static void md_32(struct md16 FAR *s, struct md32 FAR *c)
{
    w32_cv("llwccccll", s, c, 0);
    c->owner = START->exe_base;
    c->title = txt32(s->title);
    c->cls = txt32(s->cls);
}
/* Kind eines MDI-Clients, angelegt mit WM_MDICREATE? */
static int mdikid(struct cs16 FAR *s)
{
    char c[12];
    return s->parent && (s->style & 0x40000000UL) && SELOF(s->param) &&
           GetClassName(s->parent, c, sizeof(c)) && !fstricmp(c, "MDICLIENT");
}

/* ---- Oberflaeche -> Programm (w32thk.asm) -------------------------------- */
/* Nachricht x (h, m16, w16, l16) nach 32 Bit. b[92] auf dem Stapel, also im
   Umschlag; her schreibt nach dem Aufruf zurueck, was sich geaendert hat */
static void hin(struct xl FAR *x, BYTE FAR *b)
{
    DWORD flat = ENV->flat + OFFOF(b);
    WORD i, n;
    x->m32 = m32of(x->h, x->m16, x->l16);
    to32(x->m32, x->w16, x->l16, &x->w32, &x->l32);
    x->k = kind(x->h, x->m32, x->w16, x->l16, &x->d);
    xl_push(x, 2);
    switch (x->k) {
    case 'S':
        n = w32_cv(x->d, (void FAR *)x->l16, b, 0);
        if (x->m16 == WM_NCCALCSIZE_ && x->w16) {        /* dazu WINDOWPOS         */
            void FAR *wpos = *(void FAR * FAR *)((BYTE FAR *)x->l16 + 24);
            *(DWORD FAR *)(b + n) = wpos ? flat + n + 4 : 0;
            if (wpos)
                w32_cv(S_WPOS, wpos, b + n + 4, 0);
        } else
            *(DWORD FAR *)(b + n) = 0;          /* COMPAREITEM: Sprache   */
        x->l32 = flat;
        break;
    case 'T':
        x->l32 = txt32((LPCSTR)x->l16);
        break;
    case 'D': {
        DWORD FAR *c = (DWORD FAR *)x->l16, FAR *z = (DWORD FAR *)b;
        z[0] = c[0];
        z[1] = c[1];
        z[2] = c[2] && c[1] ? w32_xfer((void FAR *)c[2], c[1]) : 0;
        if (c[2] && !z[2])              /* zu gross fuer das Fenster      */
            z[1] = 0;
        x->l32 = flat;
        break; }
    case 'G':
        if (SELOF(x->l16) == SELOF(ENV))
            x->l32 = ENV->flat + OFFOF(x->l16);
        else {
            if (x->w32 > 0x8000UL)
                x->w32 = 0x8000UL;
            x->l32 = w32_xfer(0, x->w32 + 1);
            i = 0;
            if (x->l32)
                PUT(x->l32, &i, 1);
        }
        break;
    case 'N':
        x->l32 = w32_xfer(0, (DWORD)*(WORD FAR *)x->l16 + 2);
        if (x->l32)
            PUT(x->l32, (void FAR *)x->l16, 2);
        break;
    case 'L':
        x->l32 = w32_xfer(0, 1024);
        break;
    case 'W':
        x->l32 = flat;
        break;
    case 'A': case 'I':
        x->l32 = w32_xfer(0, (DWORD)x->w16 * 4 + 4);
        if (x->k == 'A' && x->l32)
            for (i = 0; i < x->w16; i++) {
                long v = ((short FAR *)x->l16)[i];
                PUT(x->l32 + 4 * i, &v, 4);
            }
        break;
    case 'C': {
        struct cs16 FAR *s = (struct cs16 FAR *)x->l16;
        struct cs32 FAR *c = (struct cs32 FAR *)b;
        w32_cv(S_CS, s, c, 0);
        c->hinst = START->exe_base;
        c->name = txt32(s->name);
        c->cls = txt32(s->cls);
        c->ex = s->ex;
        x->l32 = flat;
        if (mdikid(s)) {                /* param = MDICREATESTRUCT        */
            md_32((struct md16 FAR *)s->param, (struct md32 FAR *)(c + 1));
            c->param = flat + sizeof(*c);
        }
        break; }
    case 'M':
        md_32((struct md16 FAR *)x->l16, (struct md32 FAR *)b);
        x->l32 = flat;
        break;
    }
}
static void her(struct xl FAR *x, BYTE FAR *b, long r)
{
    WORD i;
    if (x->l32)
        switch (x->k) {
        case 'S': w32_cv(x->d, (void FAR *)x->l16, b, 1); break;
        case 'W': *(DWORD FAR *)x->l16 = *(DWORD FAR *)b; break;
        case 'C': {
            struct cs16 FAR *s = (struct cs16 FAR *)x->l16;
            DWORD o = mdikid(s) ? s->param : 0;
            w32_cv("lwwwccccl", s, b, 1);
            s->hinst = wt[cur_task].hinst;
            if (o)
                s->param = o;
            break; }
        case 'G':
            if (SELOF(x->l16) != SELOF(ENV) && x->w16)
                w32_str(ENV->dsel, x->l32, (void FAR *)x->l16, x->w16 > 0x8000U ? 0x8000U : x->w16);
            break;
        case 'L': w32_str(ENV->dsel, x->l32, (void FAR *)x->l16, 1024); break;
        case 'N':
            if (r > 0)
                GET(x->l32, (void FAR *)x->l16, (WORD)r);
            break;
        case 'I':
            for (i = 0; i < x->w16 && (long)i < r; i++)
                GET(x->l32 + 4 * i, (short FAR *)x->l16 + i, 2);
            break;
        }
    xl_pop(x);
}
long __far __pascal __loadds W32_WP(HWND h, WORD m, WORD wp, DWORD lp, DWORD proc)
{
    DWORD a[4];
    struct xl x, FAR *u = xl_find(1);
    BYTE b[92];
    long r;
    a[0] = h;
    if (u && u->h == h && u->m16 == m && u->w16 == wp && u->l16 == lp) {
        u->direct = 1;
        a[1] = u->m32; a[2] = u->w32; a[3] = u->l32;
        return w32_call(proc, 4, a);
    }
    if (w32_nthr && wt[cur_task].in_s && (u = xl_from(wt[cur_task].in_s - 1)) != 0 &&
        u->h == h && u->m16 == m && u->w16 == wp && u->l16 == lp) {
        u->direct = 1;                  /* von einem anderen Thread       */
        a[1] = u->m32; a[2] = u->w32; a[3] = u->l32;
        return w32_call(proc, 4, a);
    }
    x.h = h; x.m16 = m; x.w16 = wp; x.l16 = lp;
    hin(&x, b);
    a[1] = x.m32; a[2] = x.w32; a[3] = x.l32;
    r = w32_call(proc, 4, a);
    her(&x, b, r);
    return r;
}
/* Zeitgeber: wie eine Fensterprozedur, nichts umzusetzen */
long __far __pascal __loadds W32_TP(HWND h, WORD m, WORD id, DWORD t, DWORD proc)
{
    DWORD a[4];
    a[0] = h; a[1] = m; a[2] = id; a[3] = t;
    return w32_call(proc, 4, a);
}
long __far __pascal __loadds W32_EP(HWND h, DWORD lp, DWORD proc)
{
    DWORD a[2];
    a[0] = h; a[1] = lp;
    return w32_call(proc, 2, a) != 0;
}

void __far __pascal __loadds W32_DP(short x, short y, DWORD lp, DWORD proc)
{
    DWORD a[3];
    a[0] = (long)x; a[1] = (long)y; a[2] = lp;
    w32_call(proc, 3, a);
}
short __far __pascal __loadds W32_AP(HDC dc, short code, DWORD proc)
{
    DWORD a[2];
    a[0] = dc; a[1] = (long)code;
    return w32_call(proc, 2, a) != 0;
}

/* Multimedia: Rueckruf von waveOutOpen, midiOutOpen und timeSetEvent */
void __far __pascal __loadds W32_MP(WORD h, WORD m, DWORD inst, DWORD p1, DWORD p2, DWORD proc)
{
    DWORD a[5];
    a[0] = h; a[1] = m; a[2] = inst; a[3] = w32_mmhdr(m, p1); a[4] = p2;
    w32_call(proc, 5, a);
}

/* DDEML: Rueckruf aus DdeInitialize */
DWORD __far __pascal __loadds W32_XP(WORD type, WORD fmt, DWORD hc, DWORD h1, DWORD h2, DWORD hd,
                                     DWORD d1, DWORD d2, DWORD proc)
{
    DWORD a[8];
    a[0] = type; a[1] = fmt; a[2] = hc; a[3] = h1; a[4] = h2; a[5] = hd; a[6] = d1; a[7] = d2;
    return w32_call(proc, 8, a);
}

/* ---- Programm -> Oberflaeche ---------------------------------------------- */
enum { BY_SEND, BY_DEF, BY_DLG, BY_FRAME, BY_MDI, BY_PROC };
static long go16(BYTE how, DWORD extra, HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (how) {
    case BY_SEND:  return SendMessage(h, m, wp, lp);
    case BY_DEF:   return DefWindowProc(h, m, wp, lp);
    case BY_DLG:   return DefDlgProc(h, m, wp, lp);
    case BY_FRAME: return DefFrameProc(h, LOWORD(extra), m, wp, lp);
    case BY_MDI:   return DefMDIChildProc(h, m, wp, lp);
    }
    return CallWindowProc((WNDPROC)extra, h, m, wp, lp);
}
/* Win16 gibt manche Fehler der Listen als FFFFh im unteren Wort zurueck */
static DWORD fixr(WORD m, long r)
{
    if ((m >= CB32 && m <= CB32 + 24 && m != CB32 + 16 ||
         m >= LB32 && m <= LB32 + 34 && m != LB32 + 25) && !HIWORD(r) && LOWORD(r) >= 0xFFFEU)
        return 0xFFFF0000UL | LOWORD(r);
    return r;
}
static DWORD send32(BYTE how, DWORD extra, HWND h, DWORD m, DWORD w, DWORD l)
{
    struct xl x, FAR *u = xl_find(2);
    char t[256];
    WORD seg = 0, n = 0, i;
    void FAR *p = t;
    long r;
    if (how != BY_SEND && u && u->h == h && u->m32 == (WORD)m && u->w32 == w && u->l32 == l) {
        /* zurueck an die Oberflaeche: ihre eigenen Werte */
        BYTE b[92];
        if (u->k == 'S') {
            for (n = 0; u->d[n]; n++)
                ;
            GET(l, b, n * 4);           /* nur Beschreibungen mit w c l   */
            w32_cv(u->d, (void FAR *)u->l16, b, 1);
        }
        r = go16(how, extra, h, u->m16, u->w16, u->l16);
        if (l)
            switch (u->k) {
            case 'S':
                w32_cv(u->d, (void FAR *)u->l16, b, 0);
                PUT(l, b, n * 4);
                break;
            case 'G':
                if (SELOF(u->l16) != SELOF(ENV) && u->w16)
                    PUT(l, (void FAR *)u->l16, fstrlen((LPCSTR)u->l16) + 1);
                break;
            case 'L':
                PUT(l, (void FAR *)u->l16, fstrlen((LPCSTR)u->l16) + 1);
                break;
            case 'W':
                PUT(l, (void FAR *)u->l16, 4);
                break;
            case 'N':
                if (r > 0)
                    PUT(l, (void FAR *)u->l16, (WORD)r);
                break;
            }
        return fixr((WORD)m, r);
    }
    x.h = h;
    x.m32 = (WORD)m;
    x.w32 = w;
    x.l32 = l;
    x.m16 = m16of((WORD)m);
    to16(h, (WORD)m, w, l, &x.w16, &x.l16);
    x.k = kind(h, (WORD)m, w, l, &x.d);
    if (m > 0xFFFFUL)
        return 0;
    switch (x.k) {                      /* wie viel Platz?                */
    case 'T': {
        DWORD k = w32_flen(l) + 1;
        n = k > 0xFFF0UL ? 0xFFF0 : (WORD)k;
        break; }
    case 'G': n = x.w16 = w > 0x7FFFUL ? 0x7FFF : (WORD)w; break;
    case 'N': GET(l, &n, 2); if (n < 2) n = 2; break;
    case 'L': {
        long k = go16(BY_SEND, 0, h, x.m16 + 1, x.w16, 0);
        if ((short)k < 0)
            return 0xFFFFFFFFUL;
        n = LOWORD(k) + 1;
        break; }
    case 'A': case 'I': n = x.w16 > 0x4000 ? 0x8000U : x.w16 * 2; break;
    case 'D': {
        DWORD c[3];
        GET(l, c, 12);
        if (c[1] > 0xFFE0UL)            /* sieht nur ein eigenes Fenster  */
            x.k = 0;
        else
            n = (WORD)c[1] + 12;
        break; }
    }
    if (n > sizeof(t)) {
        if (!(seg = seg_new(n)))
            return 0;
        p = MKFP(seg, 0);
    }
    if (x.k)
        x.l16 = (DWORD)p;
    else if ((WORD)m == 0x4A)
        x.l16 = 0;                      /* zu lang fuer 16 Bit            */
    switch (x.k) {
    case 'S':
        w32_get(x.d, p, l);
        break;
    case 'T':
        w32_str(ENV->dsel, l, p, n);
        break;
    case 'G':
        *(char FAR *)p = 0;
        break;
    case 'D': {                         /* Daten gleich hinter der Struktur */
        DWORD FAR *c = p;
        GET(l, c, 12);
        if (c[2] && n > 12)
            GET(c[2], c + 3, n - 12);
        c[2] = c[2] ? (DWORD)(void FAR *)(c + 3) : 0;
        break; }
    case 'N':
        *(WORD FAR *)p = n;
        break;
    case 'A':
        for (i = 0; i < n / 2; i++)
            GET(l + 4UL * i, (short FAR *)p + i, 2);
        break;
    case 'M': {
        struct md32 c;
        struct md16 FAR *s = p;
        GET(l, &c, sizeof(c));
        w32_cv("llwccccll", s, &c, 1);
        s->owner = wt[cur_task].hinst;
        s->cls = w32_text(c.cls, t + 40, 64);
        s->title = w32_text(c.title, t + 104, 152);
        break; }
    case 'C':                           /* nur aus W32_WP sinnvoll        */
        x.l16 = 0;
        break;
    }
    xl_push(&x, 1);
    r = go16(how, extra, h, x.m16, x.w16, x.l16);
    xl_pop(&x);
    if (!x.direct)
        switch (x.k) {
        case 'S': w32_put(x.d, p, l); break;
        case 'G':
            if (n)
                PUT(l, p, fstrlen(p) + 1);
            break;
        case 'L': PUT(l, p, fstrlen(p) + 1); break;
        case 'W': PUT(l, p, 4); break;
        case 'N':
            if (r > 0)
                PUT(l, p, (WORD)r > n ? n : (WORD)r);
            break;
        case 'I':
            for (i = 0; i < n / 2 && (long)i < r; i++) {
                long v = ((short FAR *)p)[i];
                PUT(l + 4UL * i, &v, 4);
            }
            break;
        }
    if (seg)
        seg_del(seg);
    if (x.direct)
        return r;
    switch ((WORD)m) {
    case EM32:                          /* EM_GETSEL, CB_GETEDITSEL: auch */
    case CB32: {                        /* ueber Zeiger                   */
        DWORD v = LOWORD(r);
        if (w)
            PUT(w, &v, 4);
        v = HIWORD(r);
        if (l)
            PUT(l, &v, 4);
        break; }
    case WM_MDIGETACTIVE_: {
        DWORD v = HIWORD(r) != 0;
        if (l)
            PUT(l, &v, 4);
        r = LOWORD(r);
        break; }
    }
    return fixr((WORD)m, r);
}

DWORD w32_send(HWND h, DWORD m, DWORD w, DWORD l)       /* fuer w32user.c */
{
    return send32(BY_SEND, 0, h, m, w, l);
}
static DWORD __far __cdecl u_SendMessage(DWORD h, DWORD m, DWORD w, DWORD l)
{
    if (m >= 0x400 && m <= 0xFFFFUL) {  /* eigene Nachrichten: nichts umzusetzen */
        struct xl x;
        x.h = LOWORD(h);
        x.m32 = x.m16 = LOWORD(m);
        x.w32 = w;
        x.w16 = LOWORD(w);
        x.l32 = x.l16 = l;
        x.k = 0;
        xl_push(&x, 1);
        l = SendMessage(x.h, x.m16, x.w16, l);
        xl_pop(&x);
        return l;
    }
    return send32(BY_SEND, 0, LOWORD(h), m, w, l);
}
static DWORD __far __cdecl u_SendDlgItemMessage(DWORD d, DWORD id, DWORD m, DWORD w, DWORD l)
{
    HWND h = GetDlgItem(LOWORD(d), LOWORD(id));
    return h ? send32(BY_SEND, 0, h, m, w, l) : 0;
}
static DWORD __far __cdecl u_DefWindowProc(DWORD h, DWORD m, DWORD w, DWORD l)
{
    return send32(BY_DEF, 0, LOWORD(h), m, w, l);
}
static DWORD __far __cdecl u_DefDlgProc(DWORD h, DWORD m, DWORD w, DWORD l)
{
    return send32(BY_DLG, 0, LOWORD(h), m, w, l);
}
static DWORD __far __cdecl u_DefFrameProc(DWORD h, DWORD c, DWORD m, DWORD w, DWORD l)
{
    return send32(BY_FRAME, c, LOWORD(h), m, w, l);
}
static DWORD __far __cdecl u_DefMDIChildProc(DWORD h, DWORD m, DWORD w, DWORD l)
{
    return send32(BY_MDI, 0, LOWORD(h), m, w, l);
}
static DWORD __far __cdecl u_CallWindowProc(DWORD p, DWORD h, DWORD m, DWORD w, DWORD l)
{
    DWORD a[4];
    if (HIWORD(p) == 0xFFFF)
        return send32(BY_PROC, w32_mkproc(p, P_WND), LOWORD(h), m, w, l);
    a[0] = h; a[1] = m; a[2] = w; a[3] = l;
    return p ? w32_call(p, 4, a) : 0;
}
static DWORD __far __cdecl u_PostMessage(DWORD h, DWORD m, DWORD w, DWORD l)
{
    WORD wp;
    DWORD lp;
    to16(LOWORD(h), LOWORD(m), w, l, &wp, &lp);
    if (!PostMessage(LOWORD(h), m16of(LOWORD(m)), wp, lp))
        return 0;
    w32_wpost(LOWORD(h), LOWORD(m), w, l);
    return 1;
}

/* ---- Schlange ---------------------------------------------------------------- */
struct msg32 { DWORD hwnd, msg, wp, lp, time; long x, y; };
static void mput(DWORD pm, const MSG FAR *m, int del)
{
    struct msg32 q;
    q.hwnd = m->hwnd;
    q.msg = m32of(m->hwnd, m->message, m->lParam);
    to32((WORD)q.msg, m->wParam, m->lParam, &q.wp, &q.lp);
    if (m->message == 0x0012)           /* WM_QUIT: volle 32 Bit          */
        q.wp = w32_wide(m->wParam, ENV->quit, ENV->quitv);
    else if (q.msg >= 0x0400)
        q.wp = w32_wtake(m->hwnd, (WORD)q.msg, m->wParam, q.lp, del);
    q.time = m->time;
    q.x = m->pt.x;
    q.y = m->pt.y;
    PUT(pm, &q, sizeof(q));
}
static void mget(DWORD pm, MSG FAR *m)
{
    struct msg32 q;
    GET(pm, &q, sizeof(q));
    m->hwnd = LOWORD(q.hwnd);
    m->message = m16of(LOWORD(q.msg));
    to16(m->hwnd, LOWORD(q.msg), q.wp, q.lp, &m->wParam, &m->lParam);
    m->time = q.time;
    m->pt.x = (short)q.x;
    m->pt.y = (short)q.y;
}
static DWORD __far __cdecl u_GetMessage(DWORD pm, DWORD h, DWORD lo, DWORD hi)
{
    MSG m;
    BOOL r;
    w32_mmsync();
    r = GetMessage(&m, LOWORD(h), LOWORD(lo), LOWORD(hi));
    mput(pm, &m, 1);
    return r;
}
static DWORD __far __cdecl u_PeekMessage(DWORD pm, DWORD h, DWORD lo, DWORD hi, DWORD rem)
{
    MSG m;
    w32_mmsync();
    if (!PeekMessage(&m, LOWORD(h), LOWORD(lo), LOWORD(hi), LOWORD(rem)))
        return 0;
    mput(pm, &m, LOWORD(rem) & 1);
    return 1;
}
static DWORD __far __cdecl u_TranslateMessage(DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return TranslateMessage(&m);
}
static DWORD __far __cdecl u_DispatchMessage(DWORD pm)
{
    MSG m;
    struct msg32 q;
    struct xl x;
    long r;
    mget(pm, &m);
    GET(pm, &q, sizeof(q));
    if (!HIWORD(q.wp) || LOWORD(q.msg) < 0x0400)
        return DispatchMessage(&m);
    /* eigene Nachricht mit 32 Bit in wParam: wie beim Senden zeigt xl der
       Fensterprozedur die vollen Werte */
    x.h = m.hwnd; x.k = 0;
    x.m16 = m.message; x.w16 = m.wParam; x.l16 = m.lParam;
    x.m32 = LOWORD(q.msg); x.w32 = q.wp; x.l32 = q.lp;
    xl_push(&x, 1);
    r = DispatchMessage(&m);
    xl_pop(&x);
    return r;
}
static DWORD __far __cdecl u_IsDialogMessage(DWORD d, DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return IsDialogMessage(LOWORD(d), &m);
}
static DWORD __far __cdecl u_TranslateAccelerator(DWORD h, DWORD acc, DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return TranslateAccelerator(LOWORD(h), LOWORD(acc), &m) != 0;
}
static DWORD __far __cdecl u_TranslateMDISysAccel(DWORD h, DWORD pm)
{
    MSG m;
    mget(pm, &m);
    return TranslateMDISysAccel(LOWORD(h), &m) != 0;
}
static DWORD __far __cdecl u_CallMsgFilter(DWORD pm, DWORD code)
{
    MSG m;
    mget(pm, &m);
    return CallMsgFilter(&m, (short)code);
}

/* ---- Haken ------------------------------------------------------------------- */
/* Der Stummel (w32_mkproc) traegt die Art des Haekens, W32_HP bekommt seine
   Lage. Haken gelten immer nur fuer das eigene Programm: die Prozedur laeuft
   in seinem Fenster, und Haken in DLLs fuer alle gibt es bei Win32s nur ueber
   gemeinsame Module. xl mit dir 3 merkt sich die urspruenglichen Werte fuer
   CallNextHookEx */
DWORD API SetWindowsHookEx(short id, DWORD proc, WORD hinst, WORD task);
BOOL  API UnhookWindowsHook(short id, DWORD proc);
DWORD API CallNextHookEx(DWORD hh, short code, WORD wp, DWORD lp);
#define WH_MSGFILTER_   (-1)
#define WH_JOURNALREC_  0
#define WH_JOURNALPLAY_ 1
#define WH_GETMESSAGE_  3
#define WH_CALLWNDPROC_ 4
#define WH_CBT_         5
#define WH_SYSMSGFILT_  6
#define WH_MOUSE_       7
#define S_MOUSE "ccwwl"                 /* pt, hwnd, hit, extra           */

long __far __pascal __loadds W32_HP(short code, WORD wp, DWORD lp, DWORD stub)
{
    BYTE FAR *q = MKFP(PENV->cs16, LOWORD(stub));
    DWORD proc = *(DWORD FAR *)(q + 12), a[3], flat;
    short id = q[11] - P_HOOK - 1;
    struct xl x, y;
    BYTE b[48], v[48], cb[92];
    const char __far *d = 0;
    MSG FAR *pm = 0;
    WORD n = 0, i;
    long r;
    flat = ENV->flat + OFFOF((void FAR *)b);
    x.h = 0; x.k = 0; x.m16 = (WORD)code; x.w16 = wp; x.l16 = lp;
    y.k = 0;
    a[0] = (long)code; a[1] = wp; a[2] = lp;
    xl_push(&x, 3);
    if (lp && code >= 0)
        switch (id) {
        case WH_MSGFILTER_: case WH_GETMESSAGE_: case WH_SYSMSGFILT_:
            pm = (MSG FAR *)lp;
            mput(flat, pm, 0);
            n = sizeof(struct msg32);
            break;
        case WH_JOURNALREC_: case WH_JOURNALPLAY_:
            d = "wwwl";
            break;
        case WH_MOUSE_:
            d = S_MOUSE;
            break;
        case WH_CBT_:
            if (code == 5)              /* HCBT_ACTIVATE                  */
                d = "ww";
            else if (code == 0)         /* HCBT_MOVESIZE                  */
                d = S_RECT;
            else if (code == 6)         /* HCBT_CLICKSKIPPED              */
                d = S_MOUSE;
            break;
        }
    if (d)
        n = w32_cv(d, (void FAR *)lp, b, 0);
    if (id == WH_CBT_ && code == 3 && lp) {     /* HCBT_CREATEWND: Zeiger
                                                   auf CREATESTRUCT, Fenster
                                                   davor                  */
        y.h = wp; y.m16 = WM_NCCREATE_; y.w16 = 0; y.l16 = *(DWORD FAR *)lp;
        hin(&y, cb);
        *(DWORD FAR *)b = y.l32;
        *(DWORD FAR *)(b + 4) = *(WORD FAR *)(lp + 4);
        a[2] = flat;
    } else if (id == WH_CALLWNDPROC_ && lp) {   /* lParam, wParam, message,
                                                   hwnd                   */
        y.l16 = *(DWORD FAR *)lp;
        y.w16 = *(WORD FAR *)(lp + 4);
        y.m16 = *(WORD FAR *)(lp + 6);
        y.h = *(WORD FAR *)(lp + 8);
        hin(&y, cb);
        ((DWORD FAR *)b)[0] = y.l32;
        ((DWORD FAR *)b)[1] = y.w32;
        ((DWORD FAR *)b)[2] = y.m32;
        ((DWORD FAR *)b)[3] = y.h;
        a[2] = flat;
    } else {
        y.h = 0xFFFF;
        if (n)
            a[2] = flat;
    }
    fmemcpy(v, b, sizeof(v));
    x.w32 = a[1]; x.l32 = a[2];
    r = w32_call(proc, 3, a);
    if (y.h != 0xFFFF)
        her(&y, cb, r);
    for (i = 0; i < n && v[i] == b[i]; i++)
        ;
    if (i < n) {                        /* der Haken hat etwas geaendert  */
        if (pm)
            mget(flat, pm);
        else
            w32_cv(d, (void FAR *)lp, b, 1);
    }
    xl_pop(&x);
    return r;
}
static DWORD __far __cdecl u_SetWindowsHookEx(DWORD id, DWORD proc, DWORD inst, DWORD thr)
{
    (void)inst; (void)thr;
    if (!proc || (long)id < -1 || (long)id > 11)
        return 0;
    return SetWindowsHookEx((short)id, w32_mkproc(proc, (BYTE)(P_HOOK + 1 + (short)id)), 0, cur_task + 1);
}
static DWORD __far __cdecl u_SetWindowsHook(DWORD id, DWORD proc)
{
    return u_SetWindowsHookEx(id, proc, 0, 0);
}
static DWORD __far __cdecl u_UnhookWindowsHook(DWORD id, DWORD proc)
{
    if (!proc || (long)id < -1 || (long)id > 11)
        return 0;
    return UnhookWindowsHook((short)id, w32_mkproc(proc, (BYTE)(P_HOOK + 1 + (short)id)));
}
/* weiter an den naechsten Haken: mit den Werten der Oberflaeche */
static DWORD __far __cdecl u_CallNextHookEx(DWORD hh, DWORD code, DWORD w, DWORD l)
{
    struct xl FAR *u = xl_find(3);
    if (u && u->l32 == l)
        return CallNextHookEx(hh, (short)code, LOWORD(w), u->l16);
    return CallNextHookEx(hh, (short)code, LOWORD(w), l);
}

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_msgtab[] = {      /* USER32                 */
    F("SendMessageA", u_SendMessage, 4),
    F("SendNotifyMessageA", u_SendMessage, 4),
    F("SendDlgItemMessageA", u_SendDlgItemMessage, 5),
    F("PostMessageA", u_PostMessage, 4),
    F("DefWindowProcA", u_DefWindowProc, 4),
    F("DefDlgProcA", u_DefDlgProc, 4),
    F("DefFrameProcA", u_DefFrameProc, 5),
    F("DefMDIChildProcA", u_DefMDIChildProc, 4),
    F("CallWindowProcA", u_CallWindowProc, 5),
    F("GetMessageA", u_GetMessage, 4),
    F("PeekMessageA", u_PeekMessage, 5),
    F("TranslateMessage", u_TranslateMessage, 1),
    F("DispatchMessageA", u_DispatchMessage, 1),
    F("IsDialogMessageA", u_IsDialogMessage, 2),
    F("TranslateAcceleratorA", u_TranslateAccelerator, 3),
    F("TranslateMDISysAccel", u_TranslateMDISysAccel, 2),
    F("CallMsgFilterA", u_CallMsgFilter, 2),
    F("SetWindowsHookExA", u_SetWindowsHookEx, 4),
    F("SetWindowsHookA", u_SetWindowsHook, 2),
    F("UnhookWindowsHook", u_UnhookWindowsHook, 2),
    F("CallNextHookEx", u_CallNextHookEx, 4),
    { 0, 0, 0 }
};
