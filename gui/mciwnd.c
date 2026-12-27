/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MCIWnd: Fensterklasse "MCIWndClass" von Video fuer Windows
 * (MCIWndCreate, MCIWndRegisterClass in MSVIDEO; docs/MULTIMEDIA.md
 * Stufe 7). Oben das Bild (nur Video), unten die Leiste: Wiedergabe/Pause,
 * mit MCIWNDF_RECORD Aufnahme, Menue, Schieber.
 *
 * Eigener Code; Nachrichten und Schalter nach der Doku des VfW-SDK,
 * Zahlenwerte und Einzelheiten (Meldungen an den Besitzer, Ergebnis ohne
 * Geraet) nachgelesen in Wine (dlls/msvfw32/mciwnd.c, include/vfw.h, LGPL).
 *
 * Die Leiste zeichnet das Fenster selbst (keine Kindfenster). Zustand je
 * Fenster in mw[]; was ein beendetes Programm liegen laesst, wird beim
 * naechsten Anlegen frei (IsWindow).
 */
#include "gui.h"

DWORD API mciSendCommand(WORD id, WORD msg, DWORD fl, DWORD parm);
DWORD API mciSendString(LPCSTR cmd, LPSTR ret, WORD rn, WORD wnd);
BOOL  API mciGetErrorString(DWORD err, LPSTR buf, WORD n);
WORD  API RegisterClass(void FAR *wcp);
BOOL  API GetClassInfo(WORD hinst, LPCSTR nm, void FAR *p);
HWND  API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                       short w, short h, HWND parent, HMENU menu, WORD hinst, LPVOID parm);
BOOL  API IsWindow(HWND h);
BOOL  API IsWindowVisible(HWND h);
void  API GetClientRect(HWND h, LPRECT r);
void  API AdjustWindowRect(RECT FAR *r, DWORD style, BOOL menu);
BOOL  API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD f);
void  API InvalidateRect(HWND h, const RECT FAR *r, BOOL e);
LONG  API GetWindowLong(HWND h, short i);
HWND  API GetParent(HWND h);
WORD  API SetTimer(HWND h, WORD id, WORD ms, DWORD proc);
BOOL  API KillTimer(HWND h, WORD id);
HWND  API SetCapture(HWND h);
void  API ReleaseCapture(void);
HWND  API SetFocus(HWND h);
LONG  API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
LONG  API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
HDC   API BeginPaint(HWND h, void FAR *pv);
BOOL  API EndPaint(HWND h, void FAR *pv);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND h, HDC d);
short API FillRect(HDC dc, const RECT FAR *r, HBRUSH b);
HBRUSH API GetSysColorBrush(WORD i);
HGDIOBJ API GetStockObject(short i);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API Polygon(HDC h, POINT FAR *p, short n);
BOOL  API Ellipse(HDC h, short l, short t, short r, short b);
HMENU API CreatePopupMenu(void);
BOOL  API AppendMenu(HMENU h, WORD fl, WORD id, LPCSTR s);
BOOL  API DestroyMenu(HMENU h);
BOOL  API TrackPopupMenu(HMENU hm, WORD fl, short x, short y, short r, HWND h, const RECT FAR *rc);
void  API ClientToScreen(HWND h, POINT FAR *p);
short API MessageBox(HWND owner, LPCSTR text, LPCSTR cap, WORD type);
WORD  API LoadCursor(WORD hinst, LPCSTR id);
WORD  API SetCursor(WORD c);
BOOL  API GetOpenFileName(BYTE FAR *o);
short APIC _wsprintf(LPSTR o, LPCSTR f, ...);
#define wsprintf _wsprintf

#define WS_POPUP    0x80000000UL
#define WS_CHILD    0x40000000UL
#define WS_VISIBLE  0x10000000UL
#define WS_CLIPSIBLINGS 0x04000000UL
#define WS_CLIPCHILDREN 0x02000000UL
#define WS_BORDER   0x00800000UL
#define WS_CAPTION  0x00C00000UL
#define WS_MAINWND  0x00CF0000UL        /* WS_OVERLAPPEDWINDOW           */

#define WM_CREATE        0x0001
#define WM_DESTROY       0x0002
#define WM_SIZE          0x0005
#define WM_PAINT         0x000F
#define WM_ERASEBKGND    0x0014
#define WM_NCACTIVATE    0x0086
#define WM_GETDLGCODE    0x0087
#define WM_KEYDOWN       0x0100
#define WM_COMMAND       0x0111
#define WM_TIMER         0x0113
#define WM_MOUSEMOVE     0x0200
#define WM_LBUTTONDOWN   0x0201
#define WM_LBUTTONUP     0x0202
#define WM_RBUTTONDOWN   0x0204
#define MM_MCINOTIFY     0x03B9
#define WU               0x0400

/* Schalter im unteren Wort des Stils */
#define F_NOAUTOWIN  0x0001
#define F_NOPLAYBAR  0x0002
#define F_NOAUTOMOV  0x0004
#define F_NOMENU     0x0008
#define F_SHOWNAME   0x0010
#define F_SHOWPOS    0x0020
#define F_SHOWMODE   0x0040
#define F_NMODE      0x0100
#define F_NPOS       0x0200
#define F_NSIZE      0x0400
#define F_NMEDIA     0x0800
#define F_NERROR     0x1000
#define F_RECORD     0x2000
#define F_NOERRDLG   0x4000
#define F_NOOPEN     0x8000

/* Nachrichten an das Fenster: WM_USER + n */
#define GETDEVICEID   100
#define SENDSTRING    101
#define GETPOSITION   102
#define GETSTART      103
#define GETLENGTH     104
#define GETEND        105
#define GETMODE       106
#define EJECT         107
#define SETZOOM       108
#define GETZOOM       109
#define SETVOLUME     110
#define GETVOLUME     111
#define SETSPEED      112
#define GETSPEED      113
#define SETREPEAT     114
#define GETREPEAT     115
#define REALIZE       118
#define SETTIMEFORMAT 119
#define GETTIMEFORMAT 120
#define VALIDATEMEDIA 121
#define PLAYFROM      122
#define PLAYTO        123
#define GETFILENAME   124
#define GETDEVICE     125
#define GETPALETTE    126
#define SETPALETTE    127
#define GETERROR      128
#define SETTIMERS     129
#define SETACTIVE     130
#define SETINACTIVE   131
#define GETACTIVE     132
#define GETINACTIVE   133
#define NEW           134
#define CHANGESTYLES  135
#define GETSTYLES     136
#define GETALIAS      137
#define RETURNSTRING  138
#define PLAYREVERSE   139
#define GET_SOURCE    140
#define PUT_SOURCE    141
#define GET_DEST      142
#define PUT_DEST      143
#define CAN_PLAY      144
#define CAN_WINDOW    145
#define CAN_RECORD    146
#define CAN_SAVE      147
#define CAN_EJECT     148
#define CAN_CONFIG    149
#define PALETTEKICK   150
#define OPENINTERFACE 151
#define SETOWNER      152
#define OPEN          153
#define NOTIFYMODE    (WU + 200)
#define NOTIFYPOS     (WU + 201)
#define NOTIFYSIZE    (WU + 202)
#define NOTIFYMEDIA   (WU + 203)
#define NOTIFYERROR   (WU + 205)

#define MCI_OPEN      0x0803
#define MCI_CLOSE     0x0804
#define MCI_PLAY      0x0806
#define MCI_SEEK      0x0807
#define MCI_STOP      0x0808
#define MCI_PAUSE     0x0809
#define MCI_GETDEVCAPS 0x080B
#define MCI_SET       0x080D
#define MCI_STEP      0x080E
#define MCI_RECORD    0x080F
#define MCI_SYSINFO   0x0810
#define MCI_SAVE      0x0813
#define MCI_STATUS    0x0814
#define MCI_REALIZE   0x0840
#define MCI_WINDOW    0x0841
#define MCI_PUT       0x0842
#define MCI_WHERE     0x0843
#define MCI_UPDATE    0x0854
#define MCI_RESUME    0x0855
#define MCI_NOTIFY    0x0001UL
#define MCI_WAIT      0x0002UL
#define MCI_FROM      0x0004UL
#define MCI_TO        0x0008UL
#define MCIERR_INVALID_DEVICE_ID   257
#define MCIERR_UNSUPPORTED_FUNCTION 274
#define MCIERR_PARAM_OVERFLOW      268
#define MODE_NOT_READY 524
#define MODE_PLAY     526
#define MODE_RECORD   527
#define MODE_PAUSE    529
#define DEV_VIDEO     515

#define BARH    26                      /* Hoehe der Leiste              */
#define BTW     24                      /* Knopf                         */
#define NMW     8
#define MW_ID   66                      /* Nummer als Kindfenster        */

struct mwin {
    HWND  h, owner;
    WORD  fl;                           /* MCIWNDF_*                     */
    WORD  dev;                          /* MCI-Geraet, 0 = keins         */
    WORD  type;                         /* MCI_DEVTYPE_*                 */
    WORD  mode;                         /* zuletzt gemeldet              */
    LONG  pos;                          /* zuletzt gemeldet              */
    LONG  start, len;
    WORD  mw, mh;                       /* Bild in Originalgroesse       */
    RECT  dst;                          /* Bild im Fenster (Ecken)       */
    WORD  zoom;
    WORD  tact, tina;
    BYTE  rep, video, active, down;     /* down: gedrueckter Knopf + 1   */
    BYTE  drag, resume;                 /* Schieber gezogen; danach weiter */
    LONG  dpos;                         /* Stelle beim Ziehen            */
    DWORD err;
    char  name[128];
};
static struct mwin mw[NMW];
static char buf[260];
static const char __far k_mwcls[] = "MCIWndClass";

static struct mwin FAR *mwp(HWND h)
{
    WORD i;
    for (i = 0; i < NMW; i++)
        if (mw[i].h == h)
            return &mw[i];
    return 0;
}

/* ---- MCI --------------------------------------------------------------- */
/* Befehl mit bis zu vier Parametern hinter dwCallback; Fehler merken und
   dem Besitzer melden */
static DWORD parm[8];
static DWORD cmd(struct mwin FAR *M, WORD msg, DWORD fl)
{
    M->err = M->dev ? mciSendCommand(M->dev, msg, fl, (DWORD)(void FAR *)parm) :
             MCIERR_INVALID_DEVICE_ID;
    if (M->err && (M->fl & F_NERROR) && M->owner)
        SendMessage(M->owner, NOTIFYERROR, M->h, M->err);
    return M->err;
}
static LONG status(struct mwin FAR *M, WORD item, DWORD fl)
{
    if (!M->dev)
        return 0;
    fmemset(parm, 0, sizeof(parm));
    parm[2] = item;                     /* dwCallback, dwReturn, dwItem   */
    return cmd(M, MCI_STATUS, 0x100 | fl) ? 0 : (LONG)parm[1];
}
static BOOL caps(struct mwin FAR *M, WORD item)
{
    if (!M->dev)
        return 0;
    fmemset(parm, 0, sizeof(parm));
    parm[2] = item;
    M->err = mciSendCommand(M->dev, MCI_GETDEVCAPS, 0x100, (DWORD)(void FAR *)parm);
    return M->err ? 0 : (WORD)parm[1];
}
/* Befehl als Text: davor Wort und Alias */
static DWORD text(struct mwin FAR *M, LPCSTR verb, LPCSTR rest, LPSTR o, WORD n)
{
    if (o && n)
        *o = 0;
    if (!M->dev)
        return M->err = MCIERR_INVALID_DEVICE_ID;
    if (fstrlen(rest) > sizeof(buf) - 30)       /* passt nicht in buf     */
        return M->err = MCIERR_PARAM_OVERFLOW;
    wsprintf(buf, "%s %u %s", verb, (WORD)(M - mw) + 0x4D00, rest);
    return M->err = mciSendString(buf, o, o ? n : 0, M->h);
}
static WORD getmode(struct mwin FAR *M)
{
    WORD m = M->dev ? (WORD)status(M, 4, 0) : 0;
    return m ? m : MODE_NOT_READY;
}

/* ---- Leiste -------------------------------------------------------------- */
#define B_PLAY 0
#define B_REC  1
#define B_MENU 2
static short bar_y(struct mwin FAR *M, RECT FAR *c)
{
    GetClientRect(M->h, c);
    return (M->fl & F_NOPLAYBAR) ? c->bottom : c->bottom - BARH;
}
/* Rechteck des Knopfs b; 0 = gibt es hier nicht */
static int btn(struct mwin FAR *M, WORD b, RECT FAR *r)
{
    short x = 1;
    RECT c;
    if ((M->fl & F_NOPLAYBAR) || (b == B_REC && !(M->fl & F_RECORD)) ||
        (b == B_MENU && (M->fl & F_NOMENU)))
        return 0;
    if (b == B_MENU)
        x += BTW + ((M->fl & F_RECORD) ? BTW : 0);
    else if (b == B_REC)
        x += BTW;
    r->top = bar_y(M, &c) + 1;
    r->bottom = r->top + BTW;
    r->left = x;
    r->right = x + BTW;
    return 1;
}
static void slider(struct mwin FAR *M, RECT FAR *r)     /* Bahn des Schiebers */
{
    RECT b, c;
    if (!btn(M, B_MENU, &b) && !btn(M, B_REC, &b))
        btn(M, B_PLAY, &b);
    r->top = bar_y(M, &c) + 3;
    r->bottom = r->top + 20;
    r->left = b.right + 10;
    r->right = c.right - 10;
}
static void fill(HDC d, short l, short t, short r, short b, WORD col)
{
    RECT q;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    if (r > l && b > t)
        FillRect(d, &q, GetSysColorBrush(col));
}
#define C_FACE  15                      /* COLOR_BTNFACE                  */
#define C_SHAD  16
#define C_TEXT  18
#define C_HIGH  20
#define C_FRAME 6
static void frame3d(HDC d, const RECT FAR *r, int in)
{
    fill(d, r->left, r->top, r->right, r->bottom, C_FRAME);
    fill(d, r->left + 1, r->top + 1, r->right - 1, r->bottom - 1, in ? C_FACE : C_SHAD);
    fill(d, r->left + 1, r->top + 1, r->right - 2, r->bottom - 2, in ? C_SHAD : C_HIGH);
    fill(d, r->left + 2, r->top + 2, r->right - (in ? 1 : 2), r->bottom - (in ? 1 : 2), C_FACE);
}
static short thumb(struct mwin FAR *M, const RECT FAR *r, LONG p)
{
    short w = r->right - r->left;
    DWORD n = (DWORD)M->len, q = p > M->start ? (DWORD)(p - M->start) : 0;
    if (w <= 0 || !n)
        return r->left;
    if (q > n)
        q = n;
    while (n > 0xFFFFUL) {              /* 16-Bit-Division reicht         */
        n >>= 1;
        q >>= 1;
    }
    return r->left + (short)(((DWORD)(WORD)w * (WORD)q) / (WORD)n);
}
static void draw_slider(struct mwin FAR *M, HDC d)
{
    RECT r, t;
    short y, x;
    slider(M, &r);
    fill(d, r.left - 8, r.top, r.right + 8, r.bottom, C_FACE);
    if (r.right - r.left < 16)
        return;
    y = (r.top + r.bottom) / 2;
    fill(d, r.left - 6, y - 2, r.right + 6, y + 2, C_SHAD);
    fill(d, r.left - 5, y - 1, r.right + 6, y + 2, C_HIGH);
    fill(d, r.left - 5, y - 1, r.right + 5, y + 1, C_FRAME);
    if (M->dev && M->len) {
        x = thumb(M, &r, M->drag ? M->dpos : M->pos);
        t.left = x - 5; t.right = x + 6;
        t.top = r.top; t.bottom = r.bottom;
        frame3d(d, &t, 0);
    }
}
static void draw_btn(struct mwin FAR *M, HDC d, WORD b)
{
    RECT r;
    POINT p[3];
    short x, y;
    WORD col;
    HGDIOBJ ob, op;
    if (!btn(M, b, &r))
        return;
    frame3d(d, &r, M->down == b + 1);
    x = r.left + (M->down == b + 1);
    y = r.top + (M->down == b + 1);
    col = M->dev || b == B_MENU ? C_TEXT : C_SHAD;
    if (b == B_MENU) {                  /* drei Zeilen                    */
        fill(d, x + 7, y + 7, x + 17, y + 9, col);
        fill(d, x + 7, y + 11, x + 17, y + 13, col);
        fill(d, x + 7, y + 15, x + 17, y + 17, col);
        return;
    }
    if (b == B_PLAY && (M->mode == MODE_PLAY || M->mode == MODE_RECORD)) {
        fill(d, x + 8, y + 7, x + 11, y + 17, col);     /* Pause          */
        fill(d, x + 13, y + 7, x + 16, y + 17, col);
        return;
    }
    ob = SelectObject(d, GetSysColorBrush(col));
    op = SelectObject(d, GetStockObject(8));            /* NULL_PEN       */
    if (b == B_PLAY) {
        p[0].x = x + 9;  p[0].y = y + 6;
        p[1].x = x + 9;  p[1].y = y + 18;
        p[2].x = x + 16; p[2].y = y + 12;
        Polygon(d, p, 3);
    } else
        Ellipse(d, x + 7, y + 7, x + 18, y + 18);
    SelectObject(d, op);
    SelectObject(d, ob);
}
static void draw_bar(struct mwin FAR *M, HDC d)
{
    RECT c;
    short y = bar_y(M, &c);
    if (M->fl & F_NOPLAYBAR)
        return;
    fill(d, 0, y, c.right, c.bottom, C_FACE);
    draw_btn(M, d, B_PLAY);
    draw_btn(M, d, B_REC);
    draw_btn(M, d, B_MENU);
    draw_slider(M, d);
}
static void redraw(struct mwin FAR *M, int all)         /* Leiste         */
{
    HDC d;
    if ((M->fl & F_NOPLAYBAR) || !IsWindowVisible(M->h))
        return;
    if ((d = GetDC(M->h)) == 0)
        return;
    if (all)
        draw_btn(M, d, B_PLAY);
    draw_slider(M, d);
    ReleaseDC(M->h, d);
}
static void title(struct mwin FAR *M)
{
    static char t[220];
    LPSTR p = t, n;
    if (!(M->fl & (F_SHOWNAME | F_SHOWPOS | F_SHOWMODE)))
        return;
    *t = 0;
    if ((M->fl & F_SHOWNAME) && M->dev) {
        for (n = p = M->name; *p; p++)
            if (*p == '\\' || *p == ':')
                n = p + 1;
        fstrncpy(t, n, sizeof(t));
    }
    if (M->dev && (M->fl & (F_SHOWPOS | F_SHOWMODE))) {
        p = t + fstrlen(t);
        if (p != (LPSTR)t)
            *p++ = ' ';
        *p++ = '(';
        *p = 0;
        if (M->fl & F_SHOWPOS)
            text(M, "status", "position", p, 40);
        if (M->fl & F_SHOWMODE) {
            p += fstrlen(p);
            if (M->fl & F_SHOWPOS) {
                *p++ = ' '; *p++ = '-'; *p++ = ' ';
            }
            text(M, "status", "mode", p, 40);
        }
        p += fstrlen(p);
        *p++ = ')';
        *p = 0;
    }
    SetWindowText(M->h, t);
}
/* Stelle und Zustand nachsehen, melden, zeichnen */
static void update(struct mwin FAR *M)
{
    WORD m = getmode(M);
    LONG p = status(M, 2, 0);
    HWND h = M->h;
    int md = m != M->mode, pd = p != M->pos;
    if (!md && !pd)
        return;
    M->mode = m;
    M->pos = p;
    if (!M->drag)
        redraw(M, md);
    title(M);
    if (md && (M->fl & F_NMODE) && M->owner)
        SendMessage(M->owner, NOTIFYMODE, h, m);
    if (pd && M->h == h && (M->fl & F_NPOS) && M->owner)
        SendMessage(M->owner, NOTIFYPOS, h, p);
}

/* ---- Groesse --------------------------------------------------------- */
static void put_dest(struct mwin FAR *M, const RECT FAR *r)
{
    short FAR *w = (short FAR *)parm;
    M->dst = *r;
    if (!M->video)
        return;
    fmemset(parm, 0, sizeof(parm));
    w[2] = r->left; w[3] = r->top;
    w[4] = r->right - r->left; w[5] = r->bottom - r->top;
    cmd(M, MCI_PUT, 0x00050000UL);      /* DGV_RECT | DESTINATION         */
    InvalidateRect(M->h, 0, 1);
}
static short zoomed(WORD v, WORD z)
{
    return (short)(((DWORD)v * z) / 100);
}
/* Fenster passend zum Bild */
static void fit(struct mwin FAR *M)
{
    RECT r, c;
    if (M->fl & F_NOAUTOWIN)
        return;
    GetClientRect(M->h, &c);
    r.left = r.top = 0;
    r.right = M->video ? zoomed(M->mw, M->zoom) : c.right > 100 ? c.right : 300;
    r.bottom = M->video ? zoomed(M->mh, M->zoom) : 0;
    if (!(M->fl & F_NOPLAYBAR))
        r.bottom += BARH;
    AdjustWindowRect(&r, GetWindowLong(M->h, -16), 0);
    SetWindowPos(M->h, 0, 0, 0, r.right - r.left, r.bottom - r.top, 0x16);
}                                       /* NOMOVE | NOZORDER | NOACTIVATE */
static void sized(struct mwin FAR *M)
{
    RECT c, r;
    r.left = r.top = 0;
    r.bottom = bar_y(M, &c);
    r.right = c.right;
    if (r.bottom < 0)
        r.bottom = 0;
    if (M->fl & F_NOAUTOMOV) {
        r.right = zoomed(M->mw, M->zoom);
        r.bottom = zoomed(M->mh, M->zoom);
    }
    put_dest(M, &r);
    InvalidateRect(M->h, 0, 1);
}

/* ---- Geraet ------------------------------------------------------------ */
static void timer(struct mwin FAR *M)
{
    SetTimer(M->h, 1, M->active ? M->tact : M->tina, 0);
}
static void media(struct mwin FAR *M)
{
    if ((M->fl & F_NMEDIA) && M->owner)
        SendMessage(M->owner, NOTIFYMEDIA, M->h, (DWORD)(LPSTR)M->name);
}
static void range(struct mwin FAR *M)
{
    M->start = status(M, 2, 0x200);     /* MCI_STATUS_START               */
    if (M->err)
        M->start = 0;
    M->len = status(M, 1, 0);
}
static void mw_close(struct mwin FAR *M)
{
    WORD d = M->dev;
    KillTimer(M->h, 1);
    M->dev = 0;
    M->video = M->drag = 0;
    M->len = M->start = 0;
    M->type = 0;
    M->mw = M->mh = 0;
    M->name[0] = 0;
    if (d)
        mciSendCommand(d, MCI_CLOSE, 0, 0);
}
static DWORD opened(struct mwin FAR *M, DWORD e, LPCSTR name)
{
    static char t[128];
    WORD FAR *w = (WORD FAR *)parm;
    if (e) {
        M->err = e;
        mciGetErrorString(e, t, sizeof(t));
        if (!(M->fl & F_NOERRDLG))
            MessageBox(M->h, t, "MCI", 0x30);
        if ((M->fl & F_NERROR) && M->owner)
            SendMessage(M->owner, NOTIFYERROR, M->h, e);
        M->err = e;
        InvalidateRect(M->h, 0, 1);
        return e;
    }
    M->dev = LOWORD(parm[1]);
    fstrncpy(M->name, name, sizeof(M->name));
    M->type = caps(M, 4);               /* MCI_GETDEVCAPS_DEVICE_TYPE     */
    M->video = M->type == DEV_VIDEO;
    if (M->video) {
        fmemset(parm, 0, sizeof(parm));
        w[2] = M->h;
        cmd(M, MCI_WINDOW, 0x00010000UL);               /* DGV_WINDOW_HWND */
        fmemset(parm, 0, sizeof(parm));
        if (!cmd(M, MCI_WHERE, 0x00020000UL)) {         /* Quelle          */
            M->mw = w[4];
            M->mh = w[5];
        }
    }
    range(M);
    M->mode = 0;
    M->pos = -1;
    fit(M);
    sized(M);
    update(M);
    timer(M);
    media(M);
    M->err = 0;
    return 0;
}
static DWORD mw_open(struct mwin FAR *M, LPCSTR name, int neu)
{
    static char al[8], f[128];
    WORD c;
    DWORD e;
    mw_close(M);
    if (!name || !*name)
        return 0;
    fstrncpy(f, name, sizeof(f));
    c = SetCursor(LoadCursor(0, (LPCSTR)32514L));       /* IDC_WAIT        */
    wsprintf(al, "%u", (WORD)(M - mw) + 0x4D00);
    fmemset(parm, 0, sizeof(parm));     /* dwCallback, Geraet, Art, Element, Alias */
    if (neu)
        parm[2] = (DWORD)(LPSTR)f;
    else
        parm[3] = (DWORD)(LPSTR)f;
    parm[4] = (DWORD)(LPSTR)al;
    e = mciSendCommand(0, MCI_OPEN, (neu ? 0x2000 : 0x0200) | 0x0400 | MCI_WAIT,
                       (DWORD)(void FAR *)parm);
    if (e && !neu) {                    /* Endung unbekannt: Video?       */
        DWORD e2;
        parm[2] = (DWORD)(LPSTR)"avivideo";
        e2 = mciSendCommand(0, MCI_OPEN, 0x2600 | MCI_WAIT, (DWORD)(void FAR *)parm);
        if (!e2)
            e = 0;
    }
    SetCursor(c);
    return opened(M, e, neu ? (LPCSTR)"" : (LPCSTR)f);
}
static LONG ask_open(struct mwin FAR *M)
{
    static BYTE o[72];
    static char f[128];
    fmemset(o, 0, sizeof(o));
    *f = 0;
    *(DWORD FAR *)o = 72;
    *(WORD FAR *)(o + 4) = M->h;
    *(LPCSTR FAR *)(o + 8) = "Medien (*.avi;*.wav;*.mid)\0*.AVI;*.WAV;*.MID;*.RMI\0"
                             "Alle Dateien (*.*)\0*.*\0";
    *(DWORD FAR *)(o + 20) = 1;
    *(LPSTR FAR *)(o + 24) = f;
    *(DWORD FAR *)(o + 28) = sizeof(f);
    *(DWORD FAR *)(o + 48) = 0x1004;    /* FILEMUSTEXIST, HIDEREADONLY     */
    if (!GetOpenFileName(o))
        return -1;
    return mw_open(M, f, 0);
}
static DWORD play(struct mwin FAR *M, DWORD fl, LONG from, LONG to)
{
    fmemset(parm, 0, sizeof(parm));
    parm[0] = M->h;
    parm[1] = from;
    parm[2] = to;
    if (M->rep && M->video)
        fl |= 0x00010000UL;             /* MCI_DGV_PLAY_REPEAT             */
    cmd(M, MCI_PLAY, fl | MCI_NOTIFY);
    fl = M->err;
    update(M);
    return M->err = fl;
}
static DWORD start(struct mwin FAR *M)  /* am Ende wieder von vorn        */
{
    LONG p = status(M, 2, 0);
    return M->len && p >= M->start + M->len ? play(M, MCI_FROM, M->start, 0) : play(M, 0, 0, 0);
}
static DWORD plain(struct mwin FAR *M, WORD msg)
{
    DWORD e;
    fmemset(parm, 0, sizeof(parm));
    parm[0] = M->h;
    e = cmd(M, msg, 0);
    update(M);
    return M->err = e;
}
static DWORD seek(struct mwin FAR *M, LONG p)
{
    DWORD e;
    fmemset(parm, 0, sizeof(parm));
    parm[1] = p;
    e = cmd(M, MCI_SEEK, p == -1 ? 0x100 : p == -2 ? 0x200 : MCI_TO);
    update(M);
    return M->err = e;
}
static void toggle(struct mwin FAR *M)
{
    WORD m = getmode(M);
    if (m == MODE_PLAY)
        plain(M, MCI_PAUSE);
    else if (m == MODE_RECORD)
        plain(M, MCI_STOP);
    else if (m == MODE_PAUSE && plain(M, MCI_RESUME) == 0)
        ;
    else if (M->dev)
        start(M);
}
static DWORD record(struct mwin FAR *M)
{
    DWORD e = plain(M, MCI_RECORD);
    range(M);
    return M->err = e;
}

/* ---- Menue ------------------------------------------------------------- */
#define ID_PLAY   1
#define ID_STOP   2
#define ID_REP    3
#define ID_Z50    4
#define ID_Z100   5
#define ID_Z200   6
#define ID_OPEN   7
#define ID_CLOSE  8
static void popup(struct mwin FAR *M, short x, short y)
{
    HMENU m;
    POINT p;
    WORD g = M->dev ? 0 : 1;            /* MF_GRAYED                      */
    if ((M->fl & F_NOMENU) || (m = CreatePopupMenu()) == 0)
        return;
    AppendMenu(m, g, ID_PLAY, M->mode == MODE_PLAY ? "&Pause" : "&Wiedergabe");
    AppendMenu(m, g, ID_STOP, "&Stop");
    AppendMenu(m, g | (M->rep ? 8 : 0), ID_REP, "W&iederholen");
    if (M->video) {
        AppendMenu(m, 0x0800, 0, 0);
        AppendMenu(m, M->zoom == 50 ? 8 : 0, ID_Z50, "&Halbe Gr\xF6\xDF" "e");
        AppendMenu(m, M->zoom == 100 ? 8 : 0, ID_Z100, "&Normale Gr\xF6\xDF" "e");
        AppendMenu(m, M->zoom == 200 ? 8 : 0, ID_Z200, "&Doppelte Gr\xF6\xDF" "e");
    }
    if (!(M->fl & F_NOOPEN)) {
        AppendMenu(m, 0x0800, 0, 0);
        AppendMenu(m, 0, ID_OPEN, "\xD6&ffnen...");
        AppendMenu(m, g, ID_CLOSE, "S&chlie\xDF" "en");
    }
    p.x = x;
    p.y = y;
    ClientToScreen(M->h, &p);
    TrackPopupMenu(m, 0, p.x, p.y, 0, M->h, 0);
    DestroyMenu(m);
}
static void zoom(struct mwin FAR *M, WORD z)
{
    if (z < 10 || z > 1000)
        return;
    M->zoom = z;
    if (!M->dev)
        return;
    fit(M);
    sized(M);
}
static void command(struct mwin FAR *M, WORD id)
{
    switch (id) {
    case ID_PLAY:  toggle(M); break;
    case ID_STOP:  plain(M, MCI_STOP); break;
    case ID_REP:   M->rep ^= 1; break;
    case ID_Z50:   zoom(M, 50); break;
    case ID_Z100:  zoom(M, 100); break;
    case ID_Z200:  zoom(M, 200); break;
    case ID_OPEN:  ask_open(M); break;
    case ID_CLOSE: mw_close(M); fit(M); InvalidateRect(M->h, 0, 1); title(M); media(M); break;
    }
}

/* ---- Maus -------------------------------------------------------------- */
static LONG at(struct mwin FAR *M, short x)     /* Stelle unter der Maus  */
{
    RECT r;
    DWORD n = (DWORD)M->len;
    WORD w, s = 0;
    slider(M, &r);
    if (x < r.left) x = r.left;
    if (x > r.right) x = r.right;
    w = r.right - r.left;
    if (!w)
        return M->start;
    x -= r.left;
    while (n > 0x1FFFFUL) {             /* n * x bleibt unter 32 Bit       */
        n >>= 1;
        s++;
    }
    return M->start + (LONG)(((n * (WORD)x) / w) << s);
}
static void mouse_down(struct mwin FAR *M, short x, short y)
{
    RECT r;
    WORD b;
    HDC d;
    for (b = 0; b < 3; b++)
        if (btn(M, b, &r) && x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            if (b != B_MENU && !M->dev)
                return;
            M->down = (BYTE)(b + 1);
            if ((d = GetDC(M->h)) != 0) {
                draw_btn(M, d, b);
                ReleaseDC(M->h, d);
            }
            if (b == B_MENU) {
                popup(M, r.left, r.bottom);
                if (!IsWindow(M->h))
                    return;
                M->down = 0;
                InvalidateRect(M->h, &r, 0);
            } else
                SetCapture(M->h);
            return;
        }
    if ((M->fl & F_NOPLAYBAR) || !M->dev || !M->len)
        return;
    slider(M, &r);
    if (y >= r.top && y < r.bottom && x >= r.left - 6 && x < r.right + 6) {
        M->resume = getmode(M) == MODE_PLAY;
        if (M->resume)
            plain(M, MCI_PAUSE);
        M->drag = 1;
        M->dpos = at(M, x);
        SetCapture(M->h);
        redraw(M, 0);
        if (M->video)
            seek(M, M->dpos);
    }
}
static void mouse_up(struct mwin FAR *M, short x, short y)
{
    RECT r;
    WORD b = M->down;
    if (b) {
        M->down = 0;
        ReleaseCapture();
        btn(M, b - 1, &r);
        InvalidateRect(M->h, &r, 0);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            if (b - 1 == B_PLAY)
                toggle(M);
            else
                record(M);
        }
    } else if (M->drag) {
        M->drag = 0;
        ReleaseCapture();
        seek(M, at(M, x));
        redraw(M, 0);
        if (M->resume)
            play(M, 0, 0, 0);
    }
}

static LONG where(struct mwin FAR *M, DWORD what, RECT FAR *r)
{
    short FAR *w = (short FAR *)parm;
    if (!r)
        return M->err = MCIERR_UNSUPPORTED_FUNCTION;
    if (!M->video)
        return M->err = MCIERR_UNSUPPORTED_FUNCTION;
    fmemset(parm, 0, sizeof(parm));
    if (cmd(M, MCI_WHERE, what))
        return M->err;
    r->left = w[2];
    r->top = w[3];
    r->right = w[2] + w[4];
    r->bottom = w[3] + w[5];
    return 0;
}
static void copys(LPSTR d, LPCSTR s, WORD n)
{
    if (d && n)
        fstrncpy(d, s, n);
}
static LPCSTR num(LPCSTR f, LONG v)     /* "volume to 500"                */
{
    static char t[40];
    wsprintf(t, f, v);
    return t;
}
static WORD getnum(struct mwin FAR *M, LPCSTR what, WORD def)
{
    static char t[32];
    LPSTR p = t;
    WORD v = 0;
    if (text(M, "status", what, t, sizeof(t)) || *p < '0' || *p > '9')
        return def;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (*p++ - '0');
    return v;
}
static LONG user_msg(struct mwin FAR *M, WORD m, WORD wp, DWORD lp)
{
    static char ret[128];               /* Antwort auf SENDSTRING         */
    LPSTR s = (LPSTR)lp;
    RECT r;
    DWORD e;
    switch (m) {
    case GETDEVICEID:  return M->dev;
    case GETALIAS:     return M->dev ? (WORD)(M - mw) + 0x4D00 : 0;
    case SENDSTRING: {                  /* "play" -> "play ALIAS"; mit Rest dahinter */
        static char v[16];
        WORD i;
        for (i = 0; i < 15 && s[i] && s[i] != ' '; i++)
            v[i] = s[i];
        v[i] = 0;
        e = text(M, v, s[i] == ' ' ? s + i + 1 : s + i, ret, sizeof(ret));
        update(M);
        return M->err = e;
    }
    case RETURNSTRING: copys(s, ret, wp); return 0;
    case GETPOSITION:
        if (wp && s)
            text(M, "status", "position", s, wp);
        return status(M, 2, 0);
    case GETSTART:     range(M); return M->start;
    case GETLENGTH:    range(M); return M->len;
    case GETEND:       range(M); return M->start + M->len;
    case GETMODE:
        if (wp && s) {
            if (text(M, "status", "mode", s, wp))
                copys(s, "not ready", wp);
        }
        return getmode(M);
    case EJECT:        e = text(M, "set", "door open", 0, 0); update(M); return M->err = e;
    case SETZOOM:      zoom(M, LOWORD(lp)); return 0;
    case GETZOOM:      return M->zoom;
    case SETVOLUME:    return text(M, "setaudio", num("volume to %ld", (LONG)lp), 0, 0);
    case GETVOLUME:    return getnum(M, "volume", 1000);
    case SETSPEED:     return text(M, "set", num("speed %ld", (LONG)lp), 0, 0);
    case GETSPEED:     return getnum(M, "speed", 1000);
    case SETREPEAT:    M->rep = (BYTE)(lp != 0); return 0;
    case GETREPEAT:    return M->rep;
    case REALIZE:
    case PALETTEKICK:
        fmemset(parm, 0, sizeof(parm));
        return M->video ? cmd(M, MCI_REALIZE, wp && m == REALIZE ? 0x20000UL : 0x10000UL) : 0;
    case GETPALETTE:   return M->video ? status(M, 0x4004, 0) : 0;
    case SETPALETTE:   return M->err = MCIERR_UNSUPPORTED_FUNCTION;
    case SETTIMEFORMAT:
        if (!s || fstrlen(s) > sizeof(buf) - 30)
            return M->err = MCIERR_PARAM_OVERFLOW;
        wsprintf(buf, "set %u time format %s", (WORD)(M - mw) + 0x4D00, s);
        e = M->dev ? mciSendString(buf, 0, 0, 0) : MCIERR_INVALID_DEVICE_ID;
        range(M);
        M->pos = -1;
        update(M);
        return M->err = e;
    case GETTIMEFORMAT:
        if (wp && s)
            text(M, "status", "time format", s, wp);
        return status(M, 6, 0);
    case VALIDATEMEDIA: range(M); M->pos = -1; update(M); return 0;
    case PLAYFROM:     return play(M, MCI_FROM, lp, 0);
    case PLAYTO:       return play(M, MCI_TO, 0, lp);
    case PLAYREVERSE:  return play(M, 0x00020000UL, 0, 0);
    case GETFILENAME:  copys(s, M->name, wp); return M->name[0] ? 0 : 1;
    case GETDEVICE:
        copys(s, "", wp);
        if (!s || !wp)
            return 0;
        fmemset(parm, 0, sizeof(parm));
        parm[1] = lp;
        parm[2] = wp;
        return cmd(M, MCI_SYSINFO, 0x800);              /* INSTALLNAME    */
    case GETERROR:
        if (wp && s)
            mciGetErrorString(M->err, s, wp);
        return M->err;
    case SETTIMERS:    M->tact = wp; M->tina = LOWORD(lp); if (M->dev) timer(M); return 0;
    case SETACTIVE:    M->tact = wp; if (M->dev) timer(M); return 0;
    case SETINACTIVE:  M->tina = wp; if (M->dev) timer(M); return 0;
    case GETACTIVE:    return M->tact;
    case GETINACTIVE:  return M->tina;
    case NEW:          return mw_open(M, s, 1);
    case OPEN:         return lp == 0xFFFFFFFFUL ? ask_open(M) : mw_open(M, s, wp & 1);
    case CHANGESTYLES:
        M->fl = (M->fl & ~wp) | (LOWORD(lp) & wp);
        if (wp & (F_NOPLAYBAR | F_NOAUTOWIN | F_NOAUTOMOV | F_RECORD | F_NOMENU)) {
            fit(M);
            sized(M);
        }
        title(M);
        return 0;
    case GETSTYLES:    return M->fl;
    case GET_SOURCE:   return where(M, 0x00020000UL, (RECT FAR *)lp);
    case GET_DEST:     return where(M, 0x00040000UL, (RECT FAR *)lp);
    case PUT_DEST:
        if (!s || !M->video)
            return M->err = MCIERR_UNSUPPORTED_FUNCTION;
        r = *(RECT FAR *)lp;
        put_dest(M, &r);
        return M->err;
    case PUT_SOURCE: {
        short FAR *w = (short FAR *)parm;
        if (!s || !M->video)
            return M->err = MCIERR_UNSUPPORTED_FUNCTION;
        r = *(RECT FAR *)lp;
        fmemset(parm, 0, sizeof(parm));
        w[2] = r.left; w[3] = r.top;
        w[4] = r.right - r.left; w[5] = r.bottom - r.top;
        return cmd(M, MCI_PUT, 0x00030000UL);
    }
    case CAN_PLAY:     return caps(M, 8);
    case CAN_RECORD:   return caps(M, 1);
    case CAN_SAVE:     return caps(M, 9);
    case CAN_EJECT:    return caps(M, 7);
    case CAN_WINDOW:   return M->video;
    case CAN_CONFIG:   return 0;
    case SETOWNER:     M->owner = wp; return 0;
    }
    return 0;                           /* OPENINTERFACE: AVIFile fehlt   */
}

static LONG WPROC mciwnd_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct mwin FAR *M;
    RECT c;
    short y;
    if (m == WM_CREATE) {
        BYTE FAR *cs = (BYTE FAR *)lp;
        WORD i;
        for (i = 0; i < NMW && mw[i].h && IsWindow(mw[i].h); i++)
            ;
        if (i == NMW)
            return -1;
        M = &mw[i];
        fmemset(M, 0, sizeof(*M));
        M->h = h;
        M->fl = *(WORD FAR *)(cs + 18);
        M->owner = *(WORD FAR *)(cs + 8);
        M->zoom = 100;
        M->tact = 500;
        M->tina = 2000;
        M->active = 1;
        M->mode = MODE_NOT_READY;
        if ((*(DWORD FAR *)(cs + 18) & WS_CAPTION) != WS_CAPTION)
            M->fl &= ~(F_SHOWNAME | F_SHOWPOS | F_SHOWMODE);
        fit(M);
        if (*(LPSTR FAR *)cs)
            mw_open(M, *(LPSTR FAR *)cs, 0);
        return 0;
    }
    if ((M = mwp(h)) == 0)
        return DefWindowProc(h, m, wp, lp);
    if (m >= WU + GETDEVICEID && m <= WU + OPEN)
        return user_msg(M, m - WU, wp, lp);
    switch (m) {
    case WM_DESTROY:
        mw_close(M);
        M->h = 0;
        break;
    case WM_ERASEBKGND:                 /* nur, was das Bild freilaesst   */
        y = bar_y(M, &c);
        if (!M->video)
            fill((HDC)wp, 0, 0, c.right, y, C_FACE);
        else {
            fill((HDC)wp, M->dst.right, 0, c.right, y, C_FACE);
            fill((HDC)wp, 0, M->dst.bottom, M->dst.right, y, C_FACE);
            fill((HDC)wp, 0, 0, M->dst.right, M->dst.top, C_FACE);
            fill((HDC)wp, 0, M->dst.top, M->dst.left, M->dst.bottom, C_FACE);
        }
        return 1;
    case WM_PAINT: {
        BYTE ps[32];
        HDC d = BeginPaint(h, ps);
        if (M->video) {
            fmemset(parm, 0, sizeof(parm));
            ((WORD FAR *)parm)[6] = d;
            mciSendCommand(M->dev, MCI_UPDATE, 0x00020000UL, (DWORD)(void FAR *)parm);
        }
        draw_bar(M, d);
        EndPaint(h, ps);
        return 0;
    }
    case WM_SIZE:
        sized(M);
        if ((M->fl & F_NSIZE) && M->owner)
            SendMessage(M->owner, NOTIFYSIZE, h, 0);
        return 0;
    case WM_NCACTIVATE:
        M->active = wp != 0;
        if (M->dev)
            timer(M);
        break;
    case WM_TIMER:
        if (!M->drag)
            update(M);
        return 0;
    case MM_MCINOTIFY:
        if (wp == 1 && M->rep && !M->video && M->dev)   /* zu Ende: von vorn */
            play(M, MCI_FROM, M->start, 0);
        else
            update(M);
        return 0;
    case WM_COMMAND:
        command(M, wp);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(h);
        mouse_down(M, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_MOUSEMOVE:
        if (M->drag) {
            LONG p = at(M, (short)LOWORD(lp));
            if (p != M->dpos) {
                M->dpos = p;
                redraw(M, 0);
                if (M->video)
                    seek(M, p);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        mouse_up(M, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_RBUTTONDOWN:
        popup(M, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_GETDLGCODE:
        return 1;                       /* DLGC_WANTARROWS                */
    case WM_KEYDOWN:
        switch (wp) {
        case 0x20: toggle(M); return 0;
        case 0x1B: plain(M, MCI_STOP); return 0;
        case 0x24: seek(M, -1); return 0;
        case 0x23: seek(M, -2); return 0;
        case 0x25:
        case 0x27:
            if (M->dev) {
                LONG p = M->pos, s = M->video ? 1 : M->len / 100 + 1;
                p += wp == 0x25 ? -s : s;
                if (p < M->start) p = M->start;
                if (p > M->start + M->len) p = M->start + M->len;
                seek(M, p);
            }
            return 0;
        }
        break;
    /* MCIWndPlay, MCIWndStop ... schicken den MCI-Befehl als Nachricht */
    case MCI_PLAY:   return start(M);
    case MCI_STOP:
    case MCI_PAUSE:
    case MCI_RESUME: return plain(M, m);
    case MCI_RECORD: return record(M);
    case MCI_CLOSE:
        mw_close(M);
        fit(M);
        InvalidateRect(h, 0, 1);
        title(M);
        media(M);
        return 0;
    case MCI_SEEK:   return seek(M, (LONG)lp);
    case MCI_STEP: {
        LONG n = (LONG)lp;
        DWORD e;
        fmemset(parm, 0, sizeof(parm));
        parm[1] = n < 0 ? -n : n;
        e = cmd(M, MCI_STEP, 0x20000UL | (n < 0 ? 0x10000UL : 0));
        update(M);
        return M->err = e;
    }
    case MCI_SAVE:
        fmemset(parm, 0, sizeof(parm));
        parm[1] = lp;
        return cmd(M, MCI_SAVE, 0x100 | MCI_WAIT);
    }
    return DefWindowProc(h, m, wp, lp);
}

BOOL APIC MCIWndRegisterClass(void)
{
    static WORD wc[13];                 /* WNDCLASS                       */
    if (GetClassInfo(gui_ds, k_mwcls, wc))
        return 1;
    fmemset(wc, 0, sizeof(wc));
    wc[0] = 0x4003;                     /* GLOBALCLASS, H/VREDRAW          */
    *(void FAR * FAR *)&wc[1] = (void FAR *)mciwnd_proc;
    wc[5] = gui_ds;
    wc[7] = LoadCursor(0, (LPCSTR)32512L);
    *(LPCSTR FAR *)&wc[11] = k_mwcls;
    return RegisterClass(wc) != 0;
}
HWND APIC MCIWndCreate(HWND parent, WORD inst, DWORD style, LPCSTR file)
{
    if (!MCIWndRegisterClass())
        return 0;
    if (!(style & 0xFFFF0000UL))
        style |= parent ? WS_CHILD | WS_VISIBLE | WS_BORDER : WS_MAINWND | WS_VISIBLE;
    return CreateWindow(k_mwcls, "", style | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 300, BARH,
                        parent, (style & WS_CHILD) ? MW_ID : 0, inst, (LPVOID)file);
}
