/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Eingaben aufzeichnen und abspielen (6.8, docs/GUI-NATIV.md
 * "Makrorecorder"): fuer WH_JOURNALRECORD der Win16-Programme (u16x.c) und
 * den Makrorecorder RECORDER.EXE (GnJrn*, apps/atgui.h).
 *
 * Aufgezeichnet wird an der Quelle, in der Hauptschleife: user_input meldet
 * jede Maus- und Tasteneingabe, bevor es sie verteilt. Ein Ring haelt sie,
 * bis die Abnehmer sie holen: das FX-Programm in Buendeln (Nachricht
 * WM_JOURNAL), der Haken als EVENTMSG in der Task, die ihn angemeldet hat.
 *
 * Abgespielt wird denselben Weg zurueck: die Hauptschleife gibt faellige
 * Ereignisse an mouse_event/key_event, wenn das aktive Programm seine
 * Nachrichten verarbeitet hat. Solange gilt der Umschaltzustand der
 * Aufzeichnung (kb_shift), echte Eingaben verfallen; Strg+Untbr bricht ab.
 *
 * Kosten: ohne Recorder und Haken ein Vergleich je Eingabe; der Ring liegt
 * fern (5 KB, nichts in DGROUP).
 */
#include "gui.h"
#include "journal.h"

DWORD API GetTickCount(void);
BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
HWND  API GetActiveWindow(void);
HWND  API SetActiveWindow(HWND h);
BOOL  API BringWindowToTop(HWND h);
HWND  API GetCapture(void);
HWND  API WindowFromPoint(POINT p);
void  API GetCursorPos(POINT FAR *p);
WORD  API GetWindowTask(HWND h);
short API GetClassName(HWND h, LPSTR s, short n);
WORD  user_wtext(HWND h, LPSTR b, WORD n);

#define NJR 128                         /* Ring, 2er-Potenz               */
#define NJP 128
BYTE FAR jnl_on = 0;                    /* J_*                            */
static struct jnl_ev rq[NJR], pq[NJP];
static WORD rw, rf, rh;                 /* geschrieben, geholt (FX, Haken) */
static WORD pw, pr;
static HWND r_h, p_h;                   /* Fenster des Recorders          */
static BYTE r_note, p_note;             /* WM_JOURNAL steht noch aus      */
static WORD p_sh;                       /* Umschalttasten beim Abspielen  */
static DWORD p_t;                       /* Zeit des vorigen Ereignisses   */

/* ---- Tastatur: Scancode -> virtuelle Taste, deutsche Lage ------------- */
static const BYTE scvk[0x59] = {
    0, 0x1B, 0,0,0,0,0,0,0,0,0,0,0,0, 0x08, 0x09,
    0,0,0,0,0,0,0,0,0,0,0,0, 0x0D, 0x11, 0,0,
    0,0,0,0,0,0,0,0,0,0, 0x10, 0,0,0,0,0,
    0,0,0,0,0,0, 0x10, 0x6A, 0x12, 0x20, 0x14, 0x70,0x71,0x72,0x73,0x74,
    0x75,0x76,0x77,0x78,0x79, 0x90, 0x91, 0x24, 0x26, 0x21, 0x6D, 0x25, 0x0C, 0x27, 0x6B, 0x23,
    0x28, 0x22, 0x2D, 0x2E, 0,0,0, 0x7A, 0x7B
};
/* Alt+Buchstabe liefert die Tastatur nur als Scancode (deutsche Lage) */
const char FAR altkey[ALTKEYN] = "qwertzuiop\0\0\0\0asdfghjkl\0\0\0\0\0yxcvbnm";

/* Satzzeichen: VK_OEM_* nach deutscher Lage, nie ASCII ('.' = 2Eh waere
   VK_DELETE); dazu die Zeichen (ANSI) ohne, mit Umschalt, mit AltGr */
static const BYTE oem[][5] = {
    { 0x02, '1',  '1', '!', 0 },      { 0x03, '2',  '2', '"', 0xB2 },
    { 0x04, '3',  '3', 0xA7, 0xB3 },  { 0x05, '4',  '4', '$', 0 },
    { 0x06, '5',  '5', '%', 0 },      { 0x07, '6',  '6', '&', 0 },
    { 0x08, '7',  '7', '/', '{' },    { 0x09, '8',  '8', '(', '[' },
    { 0x0A, '9',  '9', ')', ']' },    { 0x0B, '0',  '0', '=', '}' },
    { 0x0C, 0xDB, 0xDF, '?', '\\' },  { 0x0D, 0xDD, 0xB4, '`', 0 },
    { 0x1A, 0xBA, 0xFC, 0xDC, 0 },    { 0x1B, 0xBB, '+', '*', '~' },
    { 0x27, 0xC0, 0xF6, 0xD6, 0 },    { 0x28, 0xDE, 0xE4, 0xC4, 0 },
    { 0x29, 0xDC, '^', 0xB0, 0 },     { 0x2B, 0xBF, '#', '\'', 0 },
    { 0x33, 0xBC, ',', ';', 0 },      { 0x34, 0xBE, '.', ':', 0 },
    { 0x35, 0xBD, '-', '_', 0 },      { 0x56, 0xE2, '<', '>', '|' },
    { 0x10, 'Q',  0, 0, '@' }
};
#define NOEM (sizeof(oem) / sizeof(oem[0]))

BYTE key_vk(WORD k, WORD sh)
{
    BYTE ch = (BYTE)k, scn = k >> 8, vk = 0;
    int ext = KEY_EXT(ch, scn);
    WORD i;
    if (ch >= 'a' && ch <= 'z' && !ext)
        vk = ch - 32;
    else if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))
        vk = ext ? 0 : ch;
    if (!vk && (sh & KBDSHIFT_CTRL) && ch < ' ' && scn >= 0x10 && scn < 0x10 + ALTKEYN
        && altkey[scn - 0x10])
        vk = altkey[scn - 0x10] - 32;           /* Strg+Buchstabe: VK wie Windows */
    if (scn == 0x53 && ch && !ext)
        vk = 0x6E;                              /* Ziffernblock , = VK_DECIMAL */
    if (!vk && scn < sizeof(scvk))
        vk = scvk[scn];
    if (!vk) {
        for (i = 0; i < NOEM; i++)
            if (oem[i][0] == scn && scn != 0x10)
                vk = oem[i][1];
        if (!vk && ch < ' ')
            vk = ch;
    }
    return vk;
}
/* Zeichen (ANSI) eines Satzzeichens oder einer Ziffer mit Umschalt zur
   virtuellen Taste, 0 = keins (keybd_event, ToAscii: die Taste kommt nicht
   vom Kernel, der die Belegung kennt) */
BYTE vk_oem(BYTE vk, int shift, int altgr)
{
    WORD i;
    for (i = 0; i < NOEM; i++)
        if (oem[i][1] == vk)
            return oem[i][altgr ? 4 : shift ? 3 : 2];
    return 0;
}

/* ---- Hilfen ----------------------------------------------------------- */
/* Umschalttasten jetzt (was = 0) bzw. beim Druecken der zuletzt gelesenen
   Taste (1): beim Abspielen die der Aufzeichnung */
WORD kb_shift(WORD was)
{
    return jnl_on & J_PLAY ? p_sh : fapi_call(NKD_KBDSHIFT, was, 0, 0);
}
static int own_win(HWND h, HWND rec)    /* Fenster des Recorders selbst?  */
{
    return h && rec && GetWindowTask(h) == GetWindowTask(rec);
}
/* Hauptfenster zu einem getroffenen Fenster; Menues und Aufklapplisten
   (ohne Titel, nicht aktiv) zaehlen zum aktiven Fenster */
static HWND top_win(HWND h)
{
    struct wnd FAR *w = wptr(h);
    HWND a;
    while (w && (w->style & 0x40000000UL) && w->parent) {     /* WS_CHILD */
        h = w->parent;
        w = wptr(h);
    }
    a = GetActiveWindow();
    if (w && a && h != a && (w->style & 0x00C00000UL) != 0x00C00000UL &&
        (w->internal || GetWindowTask(h) == GetWindowTask(a)))
        return a;
    return w ? h : 0;
}

/* ---- Aufzeichnen ------------------------------------------------------ */
static WORD r_left(void)                /* hoechster Rueckstand           */
{
    WORD a = jnl_on & J_REC ? rw - rf : 0, b = jnl_on & J_HOOK ? rw - rh : 0;
    return a > b ? a : b;
}
static void put(WORD msg, WORD pl, WORD ph, WORD k, WORD sh, HWND top)
{
    struct jnl_ev FAR *e;
    struct wnd FAR *w = wptr(top);
    WORD n = r_left();
    if (!(jnl_on & (J_REC | J_HOOK)))
        return;
    e = &rq[(rw - 1) & (NJR - 1)];
    /* Rueckstand: Bewegungen zusammenfassen, dann verwerfen */
    if (msg != 0x0200 || n < NJR / 4 || e->msg != 0x0200 || e->k != k || e->top != top) {
        if (n >= NJR - (msg == 0x0200 ? 16 : 0))
            return;
        e = &rq[rw++ & (NJR - 1)];
    }
    e->msg = msg;
    e->pl = pl;
    e->ph = ph;
    e->t = GetTickCount();
    e->k = k;
    e->sh = sh;
    e->top = top;
    e->ox = w ? w->wr.left : 0;
    e->oy = w ? w->wr.top : 0;
    if ((jnl_on & J_REC) && !r_note) {
        r_note = 1;
        PostMessage(r_h, WM_JOURNAL, JN_DATA, 0);
    }
}
static void rec_end(void)
{
    jnl_on &= ~J_REC;
    r_h = 0;
}
/* Maus vom Treiber (Tasten ungetauscht), vor mouse_event */
void jnl_mouse(short x, short y, BYTE btn)
{
    POINT p;
    BYTE b = btn, d;
    WORD m;
    HWND h;
    if (!(jnl_on & (J_REC | J_HOOK)))
        return;
    if ((jnl_on & J_REC) && !wptr(r_h))
        rec_end();
    if (mswap)
        b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
    d = b ^ mbtn;
    m = d & 1 ? (b & 1 ? 0x0201 : 0x0202) : d & 2 ? (b & 2 ? 0x0204 : 0x0205) :
        d & 4 ? (b & 4 ? 0x0207 : 0x0208) : 0x0200;
    GetCursorPos((POINT FAR *)&p);
    if (m == 0x0200 && p.x == x && p.y == y)
        return;
    p.x = x;
    p.y = y;
    h = GetCapture();
    h = top_win(h ? h : WindowFromPoint(p));
    if (jnl_on & J_REC && own_win(h, r_h) && !(jnl_on & J_HOOK))
        return;
    put(m, x, y, b, fapi_call(NKD_KBDSHIFT, 0, 0, 0), h);
}
/* Taste aus dem Kernelpuffer, vor key_event; 1 = verbraucht */
int jnl_key(WORD k)
{
    HWND a;
    if (!(jnl_on & (J_REC | J_HOOK)))
        return 0;
    if ((jnl_on & J_REC) && !wptr(r_h))
        rec_end();
    if (k == KEY_BREAK && (jnl_on & J_REC)) {
        PostMessage(r_h, WM_JOURNAL, JN_STOP, 0);
        return 1;
    }
    if ((BYTE)k == 0xFF && k != KEY_BREAK)      /* Task-Manager, Druck ... */
        return 0;
    a = GetActiveWindow();
    if (jnl_on & J_REC && own_win(a, r_h) && !(jnl_on & J_HOOK))
        return 0;
    put(0x0100, 0, 0, k, fapi_call(NKD_KBDSHIFT, 1, 0, 0), a);
    return 0;
}

/* ---- WH_JOURNALRECORD: naechstes Ereignis als EVENTMSG ----------------
   Der Kernel meldet Umschalttasten nicht einzeln: sie stehen als eigene
   Tasten davor und, sobald ein Ereignis ohne sie kommt, danach */
static struct jnl_em xq[12];
static BYTE xn, xr;
static BYTE h_mod;                      /* gemeldet: gedrueckte KBDSHIFT_* */
static void xput(WORD m, BYTE vk, BYTE scn, int ext, DWORD t)
{
    struct jnl_em FAR *e = &xq[xn++];
    e->msg = m;
    e->pl = vk | (WORD)scn << 8;
    e->ph = 1 | (ext ? 0x8000 : 0);
    e->time = t;
}
static void mods(WORD sh, DWORD t)
{
    static const BYTE md[3][3] = {
        { KBDSHIFT_SHIFT, 0x10, 0x2A }, { KBDSHIFT_CTRL, 0x11, 0x1D }, { KBDSHIFT_ALT, 0x12, 0x38 }
    };
    WORD i;
    BYTE b;
    if (sh & KBDSHIFT_ALTGR)            /* AltGr = Strg+Alt wie Windows   */
        sh |= KBDSHIFT_CTRL | KBDSHIFT_ALT;
    for (i = 0; i < 3; i++) {
        b = md[i][0];
        if ((sh & b) && !(h_mod & b))
            xput(b == KBDSHIFT_ALT && !(sh & KBDSHIFT_CTRL) ? 0x0104 : 0x0100, md[i][1], md[i][2], 0, t);
        else if (!(sh & b) && (h_mod & b))
            xput(0x0101, md[i][1], md[i][2], 0, t);
    }
    h_mod = (BYTE)(sh & 7);
}
int jnl_hook_more(void)
{
    return (jnl_on & J_HOOK) && (xr < xn || rh != rw);
}
int jnl_hook_next(struct jnl_em FAR *o)
{
    if (!jnl_hook_more())
        return 0;
    if (xr >= xn) {
        struct jnl_ev FAR *e = &rq[rh++ & (NJR - 1)];
        xr = xn = 0;
        mods(e->sh, e->t);
        if (e->msg == 0x0100) {
            BYTE ch = (BYTE)e->k, scn = e->k >> 8, vk = key_vk(e->k, e->sh);
            WORD sy = (e->sh & (KBDSHIFT_ALT | KBDSHIFT_CTRL)) == KBDSHIFT_ALT || vk == 0x79 ? 4 : 0;
            if (e->k == KEY_BREAK) {    /* VK_CANCEL                      */
                vk = 3;
                scn = 0x46;
                ch = 0;
            }
            if (e->k == KEY_ALT) {      /* Alt allein                     */
                vk = 0x12;
                sy = 4;
            }
            if (vk) {
                xput(0x0100 + sy, vk, scn, ch == 0xE0, e->t);
                xput(0x0101 + (e->k == KEY_ALT ? 0 : sy), vk, scn, ch == 0xE0, e->t);
            }
            mods(0, e->t);
        } else {
            xq[xn].msg = e->msg;
            xq[xn].pl = e->pl;
            xq[xn].ph = e->ph;
            xq[xn++].time = e->t;
        }
        if (!xn)
            return 0;
    }
    fmemcpy(o, (void FAR *)&xq[xr++], sizeof(*o));
    return 1;
}
void jnl_hook_set(int on)               /* erster/letzter Haken           */
{
    if (on && !(jnl_on & J_HOOK)) {
        rh = rw;
        xr = xn = h_mod = 0;
        jnl_on |= J_HOOK;
    } else if (!on)
        jnl_on &= ~J_HOOK;
}

/* ---- Abspielen (Hauptschleife, vor der echten Eingabe) ---------------- */
static int idle(void)                   /* aktives Programm wartet        */
{
    HWND a = GetActiveWindow();
    int t = a ? (int)GetWindowTask(a) - 1 : -1;
    return t < 0 || !wt[t].used ||
           (wt[t].waiting && !px_waiting(t) && !user_task_has_work(t));
}
static void play_end(WORD why)
{
    jnl_on &= ~J_PLAY;
    pr = pw;
    if (wptr(p_h))
        PostMessage(p_h, WM_JOURNAL, why, 0);
    p_h = 0;
}
void jnl_play(void)
{
    static struct fapi_mouevtime me;
    struct jnl_ev FAR *e;
    struct wnd FAR *w;
    DWORD now;
    WORD k, n;
    short x, y;
    BYTE b;
    if (!(jnl_on & J_PLAY))
        return;
    while (MouReadEvent(&me, MOU_XY | MOU_TIME) == 0)
        ;
    while (KbdPeek()) {
        k = KbdCharIn();
        if (k == KEY_BREAK) {
            menu_abort(0);
            play_end(JN_BREAK);
            return;
        }
        if ((BYTE)k == 0xFF)
            sys_key(k);
    }
    if (!wptr(p_h)) {                   /* Recorder ist weg               */
        play_end(0);
        return;
    }
    for (n = 0; n < 8; n++) {
        if (pr == pw) {
            if (!p_note && idle()) {
                p_note = 1;
                PostMessage(p_h, WM_JOURNAL, JN_EMPTY, 0);
            }
            return;
        }
        e = &pq[pr & (NJP - 1)];
        now = GetTickCount();
        if (now - p_t < e->t || (!idle() && now - p_t < e->t + 3000))
            return;                     /* 3 s: es rechnet nur            */
        p_sh = e->sh & 0xFF;
        if (cs_on && !(p_sh & KBDSHIFT_ALT))
            return;                     /* Alt+Tab: Alt los, erst wechseln */
        p_t = now;
        pr++;
        dsk_in = 1;
        if (e->msg == 0x0100) {
            key_event(e->k);
            return;
        }
        x = (short)e->pl;
        y = (short)e->ph;
        if ((e->sh & JE_REL) && (w = wptr(e->top)) != 0) {
            x += w->wr.left;
            y += w->wr.top;
        }
        x = x < 0 ? 0 : x >= SCR_W ? SCR_W - 1 : x;
        y = y < 0 ? 0 : y >= SCR_H ? SCR_H - 1 : y;
        b = (BYTE)e->k;
        if (mswap)                      /* mouse_event tauscht zurueck    */
            b = (b & ~3) | ((b & 1) << 1) | ((b & 2) >> 1);
        mouse_event(x, y, b);
        if (e->msg != 0x0200)
            return;
    }
}

/* ---- Funktionen fuer RECORDER.EXE (apps/atgui.h, GuiJournal*) --------- */
/* Aufzeichnen fuer Fenster h beginnen, 0 = beenden */
WORD API GnJrnRec(HWND h)
{
    if (!h) {
        rec_end();
        menu_abort(0);
        return 1;
    }
    if (!wptr(h) || ((jnl_on & J_REC) && wptr(r_h) && r_h != h))
        return 0;
    rf = rw;
    r_note = 0;
    r_h = h;
    jnl_on |= J_REC;
    return 1;
}
/* bis zu n Ereignisse holen -> Anzahl */
WORD API GnJrnRead(struct jnl_ev FAR *b, WORD n)
{
    WORD i;
    for (i = 0; i < n && rf != rw && (jnl_on & J_REC); i++)
        fmemcpy(b + i, (void FAR *)&rq[rf++ & (NJR - 1)], sizeof(*b));
    if (rf == rw)
        r_note = 0;
    return i;
}
/* n Ereignisse abspielen (t = ms nach dem vorigen); Meldungen an h.
   n = 0 haelt an -> angenommene Anzahl */
WORD API GnJrnPlay(HWND h, const struct jnl_ev FAR *b, WORD n)
{
    WORD i;
    if (!n) {
        if (jnl_on & J_PLAY)
            play_end(0);
        return 0;
    }
    if (!wptr(h) || ((jnl_on & J_PLAY) && wptr(p_h) && p_h != h))
        return 0;
    if (!(jnl_on & J_PLAY)) {
        pr = pw;
        p_sh = 0;
        p_t = GetTickCount();
    }
    for (i = 0; i < n && (WORD)(pw - pr) < NJP; i++)
        fmemcpy((void FAR *)&pq[pw++ & (NJP - 1)], b + i, sizeof(*b));
    p_h = h;
    p_note = 0;
    jnl_on |= J_PLAY;
    return i;
}
/* Fenster beschreiben: Programm, Klasse, Titel, je mit 0 -> Laenge */
#define JW_NAME 9
WORD API GnJrnWin(HWND h, LPSTR b, WORD n)
{
    struct wnd FAR *w = wptr(h);
    WORD i, o;
    if (!w || n < 60)
        return 0;
    fmemset(b, 0, n);
    if (w->task >= 0)
        fstrncpy(b, wt[w->task].name, JW_NAME);
    o = fstrlen(b) + 1;
    GetClassName(h, b + o, 32);
    o += fstrlen(b + o) + 1;
    i = n - o;
    fstrncpy(b + o, w_text(w), i > 80 ? 80 : i);
    return o + fstrlen(b + o) + 1;
}
/* Fenster zu einer Beschreibung: Programm und Klasse gleich, moeglichst
   auch der Titel, sonst das oberste; nach vorn holen. 0 = keins offen */
HWND API GnJrnFind(LPCSTR b, WORD n)
{
    char cl[32];
    WORD i, best = 0, bz = 0;
    struct wnd FAR *w;
    LPCSTR c, t;
    HWND h;
    if (n < 3 || b[n - 1])
        return 0;
    c = b + fstrlen(b) + 1;
    if (c >= b + n)
        return 0;
    t = c + fstrlen(c) + 1;
    if (t >= b + n)
        t = "";
    for (i = 0; i < ww_top; i++) {
        WORD z;
        w = &ww[i];
        if (!w->used || !w->visible || (w->style & 0x40000000UL))
            continue;
        if (fstricmp(w->task >= 0 ? (LPCSTR)wt[w->task].name : (LPCSTR)"", b))
            continue;
        GetClassName(HW(i), cl, sizeof(cl));
        if (fstricmp(cl, c))
            continue;
        z = (w->z >> 1) + 1 + (fstricmp(w_text(w), t) ? 0 : 0x8000);
        if (z > bz) {
            bz = z;
            best = HW(i);
        }
    }
    h = best;
    if (h && GetActiveWindow() != h && !(wptr(h)->style & 0x08000000UL)) {  /* WS_DISABLED */
        SetActiveWindow(h);
        BringWindowToTop(h);
    }
    return h;
}
