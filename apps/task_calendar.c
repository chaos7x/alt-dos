/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CALENDAR - Terminkalender der Oberflaeche (docs/GUI-NATIV.md "Zubehoer")
 *
 * Eigener Entwurf nach dem Vorbild des Kalenders aus Windows 3.1: Tages- und
 * Monatsansicht, Notiz je Tag, Wecker mit Vorwarnzeit, Spezialzeiten,
 * Markierungen, Drucken. Dateiformat .CAL nach dem Windows-SDK 3.1
 * (Programmer's Reference, Band 4, Kapitel 9).
 *
 * Alle Tage mit Inhalt liegen hintereinander in einem Segment (st, nach
 * Datum sortiert, struct rec + Notiz + Termine wie in der Datei). Der
 * angezeigte Tag steht aufgefaltet in ap[]: je Zeile eine Uhrzeit, auch
 * leere; put_day() legt ihn zurueck.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"

#ifdef FAPI32
#define MK_FP(s, o) ((void *)((s) + (o)))
#else
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))
#endif
typedef unsigned short W16;             /* in Datei und Ablage; WORD hat in der 7.x 32 Bit */

#define ID_NEW   1
#define ID_OPEN  2
#define ID_SAVE  3
#define ID_SAVEAS 4
#define ID_PRINT 5
#define ID_EXIT  6
#define ID_CUT   10
#define ID_COPY  11
#define ID_PASTE 12
#define ID_DEL   13
#define ID_DAY   20
#define ID_MONTH 21
#define ID_TODAY 30
#define ID_PREV  31
#define ID_NEXT  32
#define ID_GOTO  33
#define ID_ALARM 40
#define ID_ALOPT 41
#define ID_MARK  50
#define ID_SPEC  51
#define ID_SETUP 52
#define ID_INFO  60
#define ID_EDIT  100
#define ID_NOTE  101
#define ID_BAR   102

#define TOPH     28                     /* Kopfzeile                      */
#define TIMEW    84                     /* Spalte der Uhrzeiten           */
#define TXT      80                     /* Zeichen je Termin              */
#define NOTE     500
#define NAP      170                    /* 96 Viertelstunden + Spezialzeiten */
#define STMAX    61000U
#define F_ALARM  1
#define F_SPEC   2

struct ap { WORD t; BYTE fl; char s[TXT + 1]; };
struct rec { W16 len, day, marks, cbn; };      /* + Notiz + Termine      */

static struct ap ap[NAP];
static short nap, cur, top, vis;
static WORD day, marks;                 /* angezeigter Tag                */
static char note[NOTE + 2];
static BYTE __far *st;                  /* Ablage aller Tage              */
static WORD stn;
static BYTE dirty, month, inalarm;
static HWND hmain, hed, hnote, hbar;
static HMENU medit, malarm, mview;
static short W, H, rh, noteh;
static char file[FAPI_PATHLEN], ofile[FAPI_PATHLEN], line[300];
static WORD al_day, al_min;             /* bis hierhin geweckt            */
static BYTE tpl[900];

/* Kopf der Datei hinter der Kennung */
static struct { W16 early, sound, iv, miniv, h24, start; } cf = { 0, 1, 2, 60, 1, 480 };
static const BYTE magic[8] = { 0xB5, 0xA2, 0xB0, 0xB3, 0xB3, 0xB0, 0xA2, 0xB5 };
static const WORD mbit[5] = { 128, 256, 512, 1024, 2048 };

static const char *const wdn[7] = { "Montag", "Dienstag", "Mittwoch\0", "Donnerstag", "Freitag",
                                    "Samstag\0", "Sonntag" };
static const char *const wds[7] = { "Mo", "Di", "Mi", "Do", "Fr", "Sa", "So" };
static const char *const mon[12] = { "Januar\0", "Februar\0", "M\xE4rz\0", "April", "Mai", "Juni", "Juli", "August",
                                     "September", "Oktober", "November", "Dezember" };

static void err(const char *t)
{
    GuiMessageBox(hmain, t, "Kalender", MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Datum und Uhrzeit --------------------------------------------------- */
static char *ftime(char *p, WORD t)
{
    WORD h = t / 60;
    p = cf.h24 ? acc_num(p, h, 0) : acc_num(p, h % 12 ? h % 12 : 12, 0);
    *p++ = ':';
    p = acc_num(p, t % 60, 1);
    if (!cf.h24) {
        *p++ = ' ';
        *p++ = h >= 12 ? 'P' : 'A';
        *p++ = 'M';
        *p = 0;
    }
    return p;
}

/* langes Datum nach Muster: %w Wochentag, %d Tag, %m Monat, %y Jahr */
static void ldate(char *p, WORD dn, const char *f)
{
    WORD y, m, d;
    const char *s;
    acc_date(dn, &y, &m, &d);
    for (; *f; f++) {
        if (*f != '%') {
            *p++ = *f;
            continue;
        }
        f++;
        if (*f == 'd') p = acc_num(p, d, 0);
        else if (*f == 'y') p = acc_num(p, y, 0);
        else
            for (s = *f == 'w' ? wdn[acc_wday(dn)] : mon[m - 1]; *s; )
                *p++ = *s++;
    }
    *p = 0;
}
/* englisch (nls/en) steht der Monat vorn; nls.py uebersetzt reine Muster nicht,
   daher am Wochentag erkannt: Mon-t-ag / Mon-d-ay */
#define LONGDATE (wdn[0][3] == 'd' ? "%w, %m %d, %y" : "%w, %d. %m %y")

static const char *num(const char *s, WORD *v)
{
    WORD n = 0;
    while (*s == ' ') s++;
    if (*s < '0' || *s > '9')
        return 0;
    while (*s >= '0' && *s <= '9' && n < 3000)
        n = n * 10 + (*s++ - '0');
    *v = n;
    return s;
}

/* 9:30, 9.30, 930, 9, 9:30 pm -> Minuten; FFFFh = falsch */
static WORD ptime(const char *s)
{
    WORD h, m = 0;
    if (!(s = num(s, &h)))
        return 0xFFFF;
    if (*s == ':' || *s == '.') {
        if (!(s = num(s + 1, &m)))
            return 0xFFFF;
    } else if (h > 24) {
        m = h % 100;
        h /= 100;
    }
    while (*s == ' ') s++;
    if ((*s == 'p' || *s == 'P') && h < 12) h += 12;
    else if ((*s == 'a' || *s == 'A') && h == 12) h = 0;
    return h > 23 || m > 59 ? 0xFFFF : h * 60 + m;
}

/* Datum in der Reihenfolge von [intl] iDate; fehlende Teile wie heute */
static WORD pdate(const char *s)
{
    WORD v[3], n, y, m, d, o = GuiGetProfileInt("WIN.INI", "intl", "iDate", 1), dn, mi;
    acc_now(&dn, &mi);
    acc_date(dn, &y, &m, &d);
    for (n = 0; n < 3; n++) {
        if (!(s = num(s, &v[n])))
            break;
        while (*s && (*s < '0' || *s > '9')) s++;
    }
    if (!n)
        return 0xFFFF;
    if (n == 1) d = v[0];
    else if (o == 2 && n == 3) { y = v[0]; m = v[1]; d = v[2]; }
    else if (o == 1) { d = v[0]; m = v[1]; }
    else { m = v[0]; d = v[1]; }
    if (n == 3 && o != 2) y = v[2];
    if (y < 80) y += 2000;
    else if (y < 100) y += 1900;
    if (y < 1980 || y > 2099 || !m || m > 12 || !d || d > acc_mdays(y, m))
        return 0xFFFF;
    return acc_days(y, m, d);
}

/* ---- Ablage --------------------------------------------------------------- */
#define REC(o) ((struct rec __far *)(st + (o)))

/* Platz des Tages (oder des naechsten) */
static WORD find(WORD d)
{
    WORD o = 0;
    while (o < stn && REC(o)->day < d)
        o += REC(o)->len;
    return o;
}
static BOOL has(WORD o, WORD d) { return o < stn && REC(o)->day == d; }

/* n Byte ab o durch m ersetzen (Inhalt schreibt der Aufrufer) */
static BOOL room(WORD o, WORD n, WORD m)
{
    WORD k = stn - o - n, i;
    BYTE __far *a = st + o + n, __far *b = st + o + m;
    if (m > n && stn > STMAX - (m - n)) {
        err("Der Kalender ist voll.");
        return 0;
    }
    if (m < n)
        for (i = 0; i < k; i++) b[i] = a[i];
    else if (m > n)
        for (i = k; i--; ) b[i] = a[i];
    stn = stn - n + m;
    return 1;
}

/* angezeigten Tag aufbauen: Termine aus der Ablage, dazu die leeren Zeiten */
static void add(WORD t, BYTE fl, const char __far *s)
{
    short i, k;
    for (i = 0; i < nap && ap[i].t < t; i++)
        ;
    if (i < nap && ap[i].t == t && !*s && !fl)
        return;                         /* schon da                       */
    if (nap >= NAP)
        return;
    for (k = nap; k > i; k--) {
        ap[k].t = ap[k - 1].t;
        ap[k].fl = ap[k - 1].fl;
        scopy(ap[k].s, ap[k - 1].s, TXT + 1);
    }
    nap++;
    ap[i].t = t;
    ap[i].fl = fl;
    for (k = 0; k < TXT && s[k]; k++)
        ap[i].s[k] = s[k];
    ap[i].s[k] = 0;
}
static WORD step(void) { return cf.iv == 0 ? 15 : cf.iv == 1 ? 30 : 60; }

static void get_day(void)
{
    WORD o = find(day), e, i, t;
    struct rec __far *r = REC(o);
    nap = 0;
    marks = 0;
    note[0] = 0;
    if (has(o, day)) {
        marks = r->marks;
        for (i = 0; i < r->cbn && i < NOTE; i++)
            note[i] = st[o + sizeof(struct rec) + i];
        note[i] = 0;
        e = o + r->len;
        for (o += sizeof(struct rec) + r->cbn; o < e && st[o] > 4; o += st[o])
            add(*(W16 __far *)(st + o + 2), st[o + 1], (const char __far *)st + o + 4);
    }
    for (t = 0; t < 1440; t += step())
        add(t, 0, "");
}

static BOOL used(const struct ap *a) { return a->s[0] || a->fl; }

static void put_day(void)
{
    WORD o = find(day), n = sizeof(struct rec), cbn = slen(note), old, k;
    short i;
    BYTE __far *p;
    if (cbn) cbn++;
    n += cbn;
    for (i = 0; i < nap; i++)
        if (used(&ap[i])) n += 5 + slen(ap[i].s);
    old = has(o, day) ? REC(o)->len : 0;
    if (n == sizeof(struct rec) && !marks)
        n = 0;
    if (!room(o, old, n) || !n)
        return;
    REC(o)->len = n;
    REC(o)->day = day;
    REC(o)->marks = marks;
    REC(o)->cbn = cbn;
    p = st + o + sizeof(struct rec);
    for (k = 0; k < cbn; k++) *p++ = note[k];
    for (i = 0; i < nap; i++)
        if (used(&ap[i])) {
            k = slen(ap[i].s);
            *p++ = (BYTE)(k + 5);
            *p++ = ap[i].fl;
            *(W16 __far *)p = ap[i].t;
            p += 2;
            for (k = 0; (*p++ = ap[i].s[k]) != 0; k++)
                ;
        }
}

/* Eingabefelder uebernehmen */
static BOOL differ(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a != *b;
}
static void commit(void)
{
    if (!month && cur < nap) {
        GuiGetWindowText(hed, line, TXT + 1);
        if (differ(line, ap[cur].s)) {
            scopy(ap[cur].s, line, TXT + 1);
            dirty = 1;
        }
    }
    if (GuiSendMessage(hnote, EM_GETMODIFY, 0, 0)) {
        GuiGetWindowText(hnote, note, NOTE + 1);
        GuiSendMessage(hnote, EM_SETMODIFY, 0, 0);
        dirty = 1;
    }
    put_day();
}

/* ---- Anzeige ---------------------------------------------------------------- */
static void title(void)
{
    const char *b = file, *p;
    static char t[90];
    for (p = file; *p; p++)
        if (*p == '\\' || *p == ':') b = p + 1;
    scopy(t, "Kalender - ", 80);
    scat(t, *b ? b : "Unbenannt", 80);
    GuiSetWindowText(hmain, t);
}

static void bar(void)
{
    short m = nap - vis;
    if (m < 0) m = 0;
    GuiSetScrollRange(hbar, SB_CTL, 0, m, 0);
    GuiSetScrollPos(hbar, SB_CTL, top, 1);
}

static void place(void)                 /* Eingabefeld auf die Zeile      */
{
    if (month || cur < top || cur >= top + vis) {
        GuiShowWindow(hed, SW_HIDE);
        return;
    }
    GuiMoveWindow(hed, TIMEW + 6, TOPH + 4 + (cur - top) * rh, W - TIMEW - 28, rh - 2, 1);
    GuiShowWindow(hed, SW_SHOW);
}

static void rows_rect(RECT *r)
{
    r->left = 0;
    r->top = TOPH;
    r->right = W;
    r->bottom = H - noteh;
}
static void redraw(BOOL head)
{
    RECT r;
    rows_rect(&r);
    if (head) r.top = 0;
    GuiInvalidateRect(hmain, &r, 1);
}

static void show_cur(void)
{
    GuiSetWindowText(hed, ap[cur].s);
    place();
}
static void go_row(short n)
{
    short t = top;
    if (n < 0) n = 0;
    if (n >= nap) n = nap - 1;
    commit();
    cur = n;
    if (cur < top) top = cur;
    if (cur >= top + vis) top = cur - vis + 1;
    show_cur();
    if (top != t) bar();
    redraw(0);
    GuiSetFocus(hed);
}

static void fix_top(void)
{
    if (top > nap - vis) top = nap - vis;
    if (top < 0) top = 0;
}

/* anderen Tag zeigen; der alte ist schon abgelegt */
static void show_day(WORD d, BOOL first)
{
    short i;
    day = d;
    get_day();
    if (first) {
        for (i = 0; i < nap - 1 && ap[i].t < cf.start; i++)
            ;
        cur = top = i;
    } else if (cur >= nap) cur = nap - 1;
    fix_top();
    GuiSetWindowText(hnote, note);
    GuiSendMessage(hnote, EM_SETMODIFY, 0, 0);
    show_cur();
    bar();
    redraw(1);
}
static void go_day(WORD d)
{
    if (d > 43829U) return;             /* 1980 bis 2099                  */
    commit();
    show_day(d, 1);
}
static void set_view(BYTE m)
{
    commit();
    month = m;
    GuiShowWindow(hbar, m ? SW_HIDE : SW_SHOW);
    if (m) {
        GuiShowWindow(hed, SW_HIDE);
        GuiSetFocus(hmain);
    }
    show_day(day, 1);
    if (!m) GuiSetFocus(hed);
}
static void go_month(short n)
{
    WORD y, m, d;
    acc_date(day, &y, &m, &d);
    m += n;
    if (m < 1) { m = 12; y--; }
    if (m > 12) { m = 1; y++; }
    if (y < 1980 || y > 2099) return;
    if (d > acc_mdays(y, m)) d = acc_mdays(y, m);
    go_day(acc_days(y, m, d));
}

static void rect(RECT *r, short a, short b, short c, short d)
{
    r->left = a; r->top = b; r->right = c; r->bottom = d;
}
static void text(HDC dc, const char *s, short a, short b, short c, short d, WORD f)
{
    RECT r;
    rect(&r, a, b, c, d);
    GuiDrawTextB(dc, s, -1, &r, f | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void arrow(HDC dc, short x, BOOL right)
{
    POINT p[3];
    RECT r;
    rect(&r, x, 4, x + 20, 24);
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    p[0].x = x + (right ? 14 : 5); p[0].y = 14;
    p[1].x = p[2].x = x + (right ? 6 : 13);
    p[1].y = 9; p[2].y = 19;
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_BRUSH));
    GuiPolygon(dc, p, 3);
}

static void bell(HDC dc, short x, short y)
{
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_BRUSH));
    GuiEllipse(dc, x + 1, y, x + 8, y + 8);
    GuiRectangle(dc, x + 1, y + 4, x + 8, y + 8);
    GuiMoveTo(dc, x - 1, y + 8);
    GuiLineTo(dc, x + 10, y + 8);
    GuiRectangle(dc, x + 3, y + 9, x + 6, y + 11);
}

/* Monatsansicht: Lage der Felder */
static short mx, my, mcw, mch, mfirst, mlen;
static WORD mday0;
static void mlay(void)
{
    WORD y, m, d;
    acc_date(day, &y, &m, &d);
    mday0 = day - d + 1;
    mfirst = acc_wday(mday0);
    mlen = acc_mdays(y, m);
    mx = 10;
    my = TOPH + 50;
    mcw = (W - 20) / 7;
    mch = (H - noteh - my - 8) / 6;
}

static void paint_month(HDC dc)
{
    static char t[12];
    WORD y, m, d, today, mi, mk, o;
    short i, x, yy, x0;
    RECT r;
    mlay();
    acc_now(&today, &mi);
    acc_date(day, &y, &m, &d);
    scopy(line, mon[m - 1], 40);
    scat(line, " ", 40);
    acc_num(t, y, 0);
    scat(line, t, 40);
    text(dc, line, 0, TOPH + 4, W, TOPH + 24, DT_CENTER);
    for (i = 0; i < 7; i++)
        text(dc, wds[i], mx + i * mcw, TOPH + 28, mx + (i + 1) * mcw, my, DT_CENTER);
    GuiSelectObjectB(dc, GuiGetStockObject(NULL_BRUSH));
    for (i = 0; i <= 7; i++) {
        GuiMoveTo(dc, mx + i * mcw, my);
        GuiLineTo(dc, mx + i * mcw, my + 6 * mch + 1);
    }
    for (i = 0; i <= 6; i++) {
        GuiMoveTo(dc, mx, my + i * mch);
        GuiLineTo(dc, mx + 7 * mcw, my + i * mch);
    }
    for (i = 0; i < mlen; i++) {
        x = mx + (i + mfirst) % 7 * mcw;
        yy = my + (i + mfirst) / 7 * mch;
        o = find(mday0 + i);
        mk = has(o, mday0 + i) ? REC(o)->marks : 0;
        t[0] = 0;
        if (mday0 + i == today) scat(t, "> ", 12);
        acc_num(t + slen(t), i + 1, 0);
        if (mday0 + i == today) scat(t, " <", 12);
        rect(&r, x + 1, yy + 1, x + mcw, yy + mch);
        text(dc, t, r.left, r.top, r.right, r.bottom, DT_CENTER);
        x0 = x + mcw / 2;
        GuiSelectObjectB(dc, GuiGetStockObject(NULL_BRUSH));
        if (mk & 128) GuiRectangle(dc, x0 - 22, yy + mch / 2 - 10, x0 + 23, yy + mch / 2 + 11);
        if (mk & 256) {
            text(dc, "(", x0 - 30, yy, x0 - 22, yy + mch, DT_CENTER);
            text(dc, ")", x0 + 22, yy, x0 + 30, yy + mch, DT_CENTER);
        }
        if (mk & 512) GuiEllipse(dc, x + 5, yy + 4, x + 17, yy + 16);
        if (mk & 1024) {
            GuiMoveTo(dc, x + 6, yy + mch - 13); GuiLineTo(dc, x + 15, yy + mch - 4);
            GuiMoveTo(dc, x + 14, yy + mch - 13); GuiLineTo(dc, x + 5, yy + mch - 4);
        }
        if (mk & 2048) {
            GuiMoveTo(dc, x0 - 14, yy + mch - 5); GuiLineTo(dc, x0 + 15, yy + mch - 5);
        }
        if (mday0 + i == day)
            GuiInvertRect(dc, &r);
    }
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    short i, y;
    WORD d, m;
    RECT r;
    GuiSetBkMode(dc, TRANSPARENT);
    acc_now(&d, &m);
    ftime(line, m);
    text(dc, line, 8, 0, TIMEW, TOPH, DT_LEFT);
    arrow(dc, TIMEW + 4, 0);
    arrow(dc, TIMEW + 28, 1);
    ldate(line, day, LONGDATE);
    text(dc, line, TIMEW + 60, 0, W - 4, TOPH, DT_LEFT);
    GuiMoveTo(dc, 0, TOPH);
    GuiLineTo(dc, W, TOPH);
    if (month)
        paint_month(dc);
    else
        for (i = top; i < nap && i < top + vis; i++) {
            y = TOPH + 3 + (i - top) * rh;
            if (ap[i].fl & F_ALARM) bell(dc, 6, y + rh / 2 - 6);
            ftime(line, ap[i].t);
            text(dc, line, 16, y, TIMEW, y + rh, DT_RIGHT);
            if (i != cur) text(dc, ap[i].s, TIMEW + 8, y, W - 20, y + rh, DT_LEFT);
        }
    rect(&r, 0, H - noteh, W, H - noteh + 2);
    GuiFillRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    GuiEndPaint(h, &ps);
}

static void layout(void)
{
    RECT r;
    GuiGetClientRect(hmain, &r);
    W = r.right;
    H = r.bottom;
    vis = (H - noteh - TOPH - 4) / rh;
    if (vis < 1) vis = 1;
    fix_top();
    if (cur >= top + vis) top = cur - vis + 1;
    GuiMoveWindow(hbar, W - 17, TOPH + 1, 17, H - noteh - TOPH - 1, 1);
    GuiMoveWindow(hnote, 6, H - noteh + 5, W - 12, noteh - 8, 1);
    bar();
    place();
    GuiInvalidateRect(hmain, 0, 1);
}

/* ---- Wecker ----------------------------------------------------------------- */
static BYTE rung[180];                  /* je Minute des Tages: gemeldet */
static WORD rungn;                      /* ... 0:00-0:10 des naechsten Tags */
#define RUNG(t) (rung[(t) >> 3] & (1 << ((t) & 7)))

static void al_reset(void)
{
    WORD i;
    acc_now(&al_day, &al_min);
    for (i = 0; i < sizeof(rung); i++) rung[i] = 0;
    rungn = 0;
}

static void check(void)
{
    WORD d, m, o, e, t, k, from, n;
    BYTE next;
    RECT r;
    static char msg[TXT + 60];
    if (inalarm) return;
    acc_now(&d, &m);
    if (d == al_day && m == al_min) return;
    inalarm = 1;
    rect(&r, 0, 0, TIMEW, TOPH);
    GuiInvalidateRect(hmain, &r, 1);            /* Uhr im Kopf            */
    if (d != al_day || m < al_min) {    /* Mitternacht, Uhr gestellt      */
        n = d == (WORD)(al_day + 1) ? rungn : 0;
        al_reset();
        rung[0] = (BYTE)n;              /* gestern schon vorgewarnt       */
        rung[1] = (BYTE)(n >> 8);
    }
    from = al_min;                      /* auch was seit der letzten Runde war */
    al_min = m;
    if (day == d || day == (WORD)(d + 1)) commit();
again:
    /* reicht die Vorwarnzeit ueber Mitternacht, auch der naechste Tag */
    for (next = 0; next <= (m + cf.early >= 1440); next++) {
        o = find(d + next);
        if (!has(o, d + next)) continue;
        e = o + REC(o)->len;
        for (o += sizeof(struct rec) + REC(o)->cbn; o < e && st[o] > 4; o += st[o]) {
            t = *(W16 __far *)(st + o + 2);
            if (!(st[o + 1] & F_ALARM) || t >= 1440) continue;
            if (next) {
                if (t > m + cf.early - 1440 || t > 15 || (rungn & (1 << t))) continue;
                rungn |= 1 << t;
            } else {
                if (t < from || t > m + cf.early || RUNG(t)) continue;
                rung[t >> 3] |= 1 << (t & 7);
            }
            ftime(msg, t);
            scat(msg, "  ", sizeof(msg));
            for (k = slen(msg), t = 4; k < sizeof(msg) - 1 && st[o + t]; t++)
                msg[k++] = st[o + t];
            msg[k] = 0;
            if (cf.sound) GuiMessageBeep(MB_ICONEXCLAMATION);
            GuiMessageBox(hmain, msg, "Bitte denken Sie an...", MB_OK | MB_ICONEXCLAMATION);
            goto again;                 /* die Ablage kann sich geaendert haben */
        }
    }
    inalarm = 0;
}

/* ---- Datei -------------------------------------------------------------------- */
static BYTE fb[512];
static WORD fbn;
static BYTE ferr;
static void fput(WORD h, const void __far *p, WORD n)
{
    const BYTE __far *s = p;
    while (n--) {
        fb[fbn++] = *s++;
        if (fbn == sizeof(fb)) {
            if (DosWrite(h, fb, sizeof(fb)) != sizeof(fb)) ferr = 1;
            fbn = 0;
        }
    }
}
static void fpad(WORD h, WORD n)
{
    static const BYTE z = 0;
    while (n--) fput(h, &z, 1);
}

static BOOL write_cal(void)
{
    WORD h, o, blk, e, i, k;
    W16 n = 0, d[6];
    struct rec __far *r;
    GuiAnsiToOem(file, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) return 0;
    for (o = 0; o < stn; o += REC(o)->len) n++;
    fbn = ferr = 0;
    fput(h, magic, 8);
    fput(h, &n, 2);
    fput(h, &cf, sizeof(cf));
    fpad(h, 64 - 10 - sizeof(cf));
    blk = 1 + (n * 12 + 63) / 64;
    for (o = 0; o < stn; o += r->len) {
        r = REC(o);
        d[0] = r->day;
        d[1] = r->marks;
        d[2] = 0;
        for (i = o + sizeof(struct rec) + r->cbn; i < o + r->len && st[i] > 4; i += st[i])
            d[2] += st[i + 1] & F_ALARM;
        d[3] = blk;
        d[4] = d[5] = 0xFFFF;
        fput(h, d, 12);
        blk += (r->len - sizeof(struct rec) + 10 + 63) / 64;
    }
    fpad(h, (0 - n * 12) & 63);
    for (o = 0; o < stn; o += r->len) {
        r = REC(o);
        e = r->len - sizeof(struct rec);
        d[0] = 0;
        d[1] = r->day;
        d[2] = 1;
        d[3] = r->cbn;
        d[4] = e - r->cbn;
        fput(h, d, 10);
        fput(h, st + o + sizeof(struct rec), e);
        k = (e + 10) & 63;
        if (k) fpad(h, 64 - k);
    }
    if (fbn && DosWrite(h, fb, fbn) != fbn) ferr = 1;
    if (FAPI_FAILED(DosClose(h))) ferr = 1;
    return !ferr;
}

static BOOL rd(WORD h, unsigned long pos, void *p, WORD n)
{
    return !DosSeek(h, &pos) && DosRead(h, p, n) == n;
}

/* -> 0 gelesen, 1 nicht zu oeffnen, 2 kein Kalender (beide: der offene
   bleibt), 3 beschaedigt, 4 zu gross (beide: jetzt leer) */
static WORD read_cal(const char *f)
{
    static BYTE hd[64];
    static W16 d[6], q[5];
    WORD h, i, j, n, o, k, m, r = 0;
    unsigned long pos;
    struct rec __far *p;
    GuiAnsiToOem(f, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) return 1;
    if (DosRead(h, hd, 64) != 64) r = 2;
    for (i = 0; i < 8 && !r; i++)
        if (hd[i] != magic[i]) r = 2;
    if (!r) {
        stn = 0;
        n = *(W16 *)(hd + 8);
        for (i = 0; i < sizeof(cf); i++) ((BYTE *)&cf)[i] = hd[10 + i];
        if (cf.iv > 2) cf.iv = 2;
        if (cf.start >= 1440) cf.start = 480;
        if (cf.early > 10) cf.early = 10;
        for (i = 0; i < n && !r; i++) {
            if (!rd(h, 64UL + (unsigned long)i * 12, d, 12)) { r = 3; break; }
            pos = (unsigned long)(d[3] & 0x7FFF) << 6;
            if (!rd(h, pos, q, 10) || q[1] != d[0]) { r = 3; break; }
            pos += 10;
            m = q[3] + q[4];
            if (m < q[3] || m > STMAX || stn > STMAX - m - sizeof(struct rec)) { r = 4; break; }
            o = find(d[0]);
            if (has(o, d[0])) continue;
            room(o, 0, m + sizeof(struct rec));
            p = REC(o);
            p->len = m + sizeof(struct rec);
            p->day = d[0];
            p->marks = d[1];
            p->cbn = q[3];
            o += sizeof(struct rec);
            while (m) {
                k = m > sizeof(fb) ? sizeof(fb) : m;
                if (!rd(h, pos, fb, k)) { r = 3; break; }
                pos += k;
                m -= k;
                for (j = 0; j < k; j++) st[o++] = fb[j];
            }
        }
        if (r) stn = 0;
    }
    DosClose(h);
    return r;
}

static BOOL save_file(BYTE as)
{
    static char f[FAPI_PATHLEN], old[FAPI_PATHLEN];
    scopy(f, file, sizeof(f));
    if (as || !f[0])
        if (!GuiFileDialog(hmain, 1, "Kalender speichern", "Kalender|*.CAL|Alle Dateien|*.*", f, sizeof(f)))
            return 0;
    commit();
    scopy(old, file, sizeof(old));
    scopy(file, f, sizeof(file));
    if (!write_cal()) {
        scopy(file, old, sizeof(file));
        err("Die Datei l\xE4\xDFt sich nicht schreiben.");
        return 0;
    }
    dirty = 0;
    title();
    return 1;
}

static BOOL ask_save(void)              /* 0 = Abbrechen                  */
{
    short k;
    commit();
    if (!dirty) return 1;
    k = GuiMessageBox(hmain, "Die \xC4nderungen speichern?", "Kalender", MB_YESNOCANCEL | MB_ICONQUESTION);
    return k == IDNO || (k == IDYES && save_file(0));
}

static void open_file(const char *f)
{
    WORD e, d, m;
    static char g[FAPI_PATHLEN];
    scopy(g, f, sizeof(g));
    e = read_cal(g);
    if (e == 1) {
        err("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.");
        return;
    }
    if (e == 2) {
        err("Die Datei ist kein Kalender.");
        return;
    }
    if (e) err(e == 3 ? "Der Kalender ist besch\xE4" "digt." : "Der Kalender ist zu gro\xDF.");
    scopy(file, e ? "" : g, sizeof(file));
    dirty = 0;
    acc_now(&d, &m);
    al_reset();
    title();
    show_day(d, 1);
}

/* ---- Dialoge -------------------------------------------------------------------- */
static void okcancel(struct dlgb *d, short x, short y)
{
    DlgItem(d, x, y, 44, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(d, x, y + 18, 44, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
}
#define DLG (WS_POPUP | WS_CAPTION | WS_SYSMENU)
#define RB (BS_AUTORADIOBUTTON)
#define CK (BS_AUTOCHECKBOX | WS_TABSTOP)

static void beepsel(HWND h, WORD id)
{
    GuiMessageBeep(0);
    GuiSetFocus(GuiGetDlgItem(h, id));
    GuiSendMessage(GuiGetDlgItem(h, id), EM_SETSEL, 0, 0x7FFF0000UL);
}

/* von/bis (Drucken, Entfernen) */
static WORD d_from, d_to;
static long rangeproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[24];
    WORD a, b;
    (void)lp;
    if (m == WM_INITDIALOG) {
        acc_sdate(t, day);
        GuiSetDlgItemText(h, 20, t);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        GuiGetDlgItemText(h, 20, t, sizeof(t));
        a = pdate(t);
        if (a == 0xFFFF) { beepsel(h, 20); return 1; }
        GuiGetDlgItemText(h, 21, t, sizeof(t));
        b = t[0] ? pdate(t) : a;
        if (b == 0xFFFF || b < a) { beepsel(h, 21); return 1; }
        d_from = a;
        d_to = b;
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) {
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static BOOL dlg_range(const char *t)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 160, 52, t);
    DlgItem(&d, 8, 11, 30, 9, 0xFFFF, SS_LEFT, "STATIC", "&Von:");
    DlgItem(&d, 40, 9, 60, 12, 20, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 29, 30, 9, 0xFFFF, SS_LEFT, "STATIC", "&Bis:");
    DlgItem(&d, 40, 27, 60, 12, 21, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    okcancel(&d, 108, 8);
    return GuiDialogBox(tpl, d.n, hmain, rangeproc, 0) == 1;
}

static long alproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[8];
    WORD v;
    (void)lp;
    if (m == WM_INITDIALOG) {
        acc_num(t, cf.early, 0);
        GuiSetDlgItemText(h, 20, t);
        GuiCheckDlgButton(h, 21, cf.sound != 0);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        GuiGetDlgItemText(h, 20, t, sizeof(t));
        if (!num(t, &v) || v > 10) { beepsel(h, 20); return 1; }
        cf.early = v;
        cf.sound = GuiIsDlgButtonChecked(h, 21) != 0;
        dirty = 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_alarm(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 184, 48, "Wecker");
    DlgItem(&d, 8, 10, 92, 9, 0xFFFF, SS_LEFT, "STATIC", "&Vorwarnzeit (0-10 Min.):");
    DlgItem(&d, 102, 8, 22, 12, 20, WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 28, 80, 11, 21, CK, "BUTTON", "&Signalton");
    okcancel(&d, 132, 7);
    GuiDialogBox(tpl, d.n, hmain, alproc, 0);
}

static long markproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < 5; i++) GuiCheckDlgButton(h, 20 + i, (marks & mbit[i]) != 0);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK) {
            for (i = marks = 0; i < 5; i++)
                if (GuiIsDlgButtonChecked(h, 20 + i)) marks |= mbit[i];
            dirty = 1;
        }
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_mark(void)
{
    static const char *const t[5] = { "[ ]  &Rechteck", "( )  &Klammern", "o  K&reis\0", "x  K&reuz", "__  &Unterstrich" };
    struct dlgb d;
    short i;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 150, 76, "Tag markieren");
    for (i = 0; i < 5; i++)
        DlgItem(&d, 8, 6 + i * 13, 84, 11, 20 + i, CK, "BUTTON", t[i]);
    okcancel(&d, 98, 7);
    GuiDialogBox(tpl, d.n, hmain, markproc, 0);
}

#define ID_SDEL 30
static WORD s_time;
static long specproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[12];
    (void)lp;
    if (m == WM_INITDIALOG) {
        ftime(t, ap[cur].t);
        GuiSetDlgItemText(h, 20, t);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == ID_SDEL)) {
        GuiGetDlgItemText(h, 20, t, sizeof(t));
        s_time = ptime(t);
        if (s_time == 0xFFFF) { beepsel(h, 20); return 1; }
        GuiEndDialog(h, wp == IDOK ? 1 : 2);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) {
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_spec(void)
{
    struct dlgb d;
    short r, i;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 160, 64, "Spezialzeit\0");
    DlgItem(&d, 8, 11, 40, 9, 0xFFFF, SS_LEFT, "STATIC", "&Uhrzeit:");
    DlgItem(&d, 48, 9, 44, 12, 20, WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 104, 7, 48, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "&Einf\xFCgen");
    DlgItem(&d, 104, 24, 48, 14, ID_SDEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&L\xF6schen");
    DlgItem(&d, 104, 41, 48, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    r = GuiDialogBox(tpl, d.n, hmain, specproc, 0);
    if (r < 1) return;
    commit();
    for (i = 0; i < nap && ap[i].t != s_time; i++)
        ;
    if (r == 1) {
        if (i < nap && s_time % step() == 0) {
            go_row(i);                  /* gibt es schon                  */
            return;
        }
        if (i == nap) add(s_time, F_SPEC, "");
    } else {
        if (i == nap || !(ap[i].fl & F_SPEC)) {
            err("Zu dieser Uhrzeit gibt es keine Spezialzeit.");
            return;
        }
        ap[i].fl = 0;
        ap[i].s[0] = 0;
    }
    dirty = 1;
    put_day();
    show_day(day, 0);
    for (i = 0; i < nap - 1 && ap[i].t < s_time; i++)
        ;
    cur = i;                            /* Feld neu fuellen, ohne zu uebernehmen */
    if (cur < top || cur >= top + vis) top = cur;
    fix_top();
    show_cur();
    bar();
    redraw(0);
}

static long setproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[12];
    WORD v, i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiCheckDlgButton(h, 20 + cf.iv, 1);
        GuiCheckDlgButton(h, cf.h24 ? 26 : 25, 1);
        ftime(t, cf.start);
        GuiSetDlgItemText(h, 30, t);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        GuiGetDlgItemText(h, 30, t, sizeof(t));
        if ((v = ptime(t)) == 0xFFFF) { beepsel(h, 30); return 1; }
        cf.start = v;
        for (i = 0; i < 3; i++)
            if (GuiIsDlgButtonChecked(h, 20 + i)) cf.iv = i;
        cf.h24 = GuiIsDlgButtonChecked(h, 26) != 0;
        dirty = 1;
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) {
        GuiEndDialog(h, 0);
        return 1;
    }
    return 0;
}
static void dlg_setup(void)
{
    struct dlgb d;
    DlgBegin(&d, tpl, sizeof(tpl), DLG, 30, 30, 206, 86, "Tageseinstellungen");
    DlgItem(&d, 8, 4, 66, 52, 0xFFFF, BS_GROUPBOX, "BUTTON", "Abstand");
    DlgItem(&d, 14, 15, 56, 11, 20, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&15 Minuten");
    DlgItem(&d, 14, 28, 56, 11, 21, RB, "BUTTON", "&30 Minuten");
    DlgItem(&d, 14, 41, 56, 11, 22, RB, "BUTTON", "&60 Minuten");
    DlgItem(&d, 80, 4, 66, 52, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Uhrzeit");
    DlgItem(&d, 86, 15, 56, 11, 25, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "1&2 Stunden");
    DlgItem(&d, 86, 28, 56, 11, 26, RB, "BUTTON", "2&4 Stunden");
    DlgItem(&d, 8, 66, 60, 9, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Beginn des Tages:");
    DlgItem(&d, 80, 64, 44, 12, 30, WS_BORDER | WS_TABSTOP, "EDIT", "");
    okcancel(&d, 154, 7);
    if (GuiDialogBox(tpl, d.n, hmain, setproc, 0) == 1) {
        put_day();
        show_day(day, 1);
    }
}

/* ---- Drucken ----------------------------------------------------------------------- */
static void print(void)
{
    static struct accpr p;
    HFONT f, fb2;
    WORD d, n = 0;
    short y = 0, lh, x, i, bot;
    const char *s;
    static char t[24];
    WORD keep = day;
    commit();
    if (!dlg_range("Drucken")) return;
    for (d = find(d_from); d < stn && REC(d)->day <= d_to; d += REC(d)->len)
        if (REC(d)->len > sizeof(struct rec)) n = 1;
    if (!n) {
        err("In diesem Zeitraum gibt es keine Termine.");
        return;
    }
    if (!acc_popen(&p, hmain, "Kalender")) return;
    f = acc_font("Arial", 110, p.dpiy, 0, 0, 0);
    fb2 = acc_font("Arial", 130, p.dpiy, 1, 0, 0);
    lh = p.dpiy / 5;
    x = p.dpix * 3 / 4;
    bot = p.h - p.dpiy * 3 / 4;
    for (d = d_from; d <= d_to && !p.err; d++) {
        n = find(d);
        if (n >= stn) break;
        if (REC(n)->day != d || REC(n)->len == sizeof(struct rec))
            continue;
        day = d;
        get_day();                      /* ap[] nur zum Drucken geliehen  */
        if (p.open && y + 5 * lh > bot) acc_pend(&p);
        if (!p.open) {
            acc_ppage(&p);
            y = p.dpiy * 3 / 4;
        }
        GuiSelectObjectB(p.dc, fb2);
        ldate(line, d, LONGDATE);
        GuiTextOut(p.dc, x, y, line, slen(line));
        y += lh + lh / 2;
        GuiSelectObjectB(p.dc, f);
        for (i = 0; i < nap && !p.err; i++) {
            if (!ap[i].s[0]) continue;
            if (y + lh > bot) {
                acc_pend(&p);
                acc_ppage(&p);
                y = p.dpiy * 3 / 4;
                GuiSelectObjectB(p.dc, f);
            }
            ftime(t, ap[i].t);
            GuiTextOut(p.dc, x, y, t, slen(t));
            GuiTextOut(p.dc, x + p.dpix, y, ap[i].s, slen(ap[i].s));
            y += lh;
        }
        for (s = note; *s && !p.err; ) {        /* Notiz Zeile fuer Zeile */
            for (i = 0; s[i] && s[i] != '\r' && i < 100; i++)
                ;
            if (y + lh > bot) {
                acc_pend(&p);
                acc_ppage(&p);
                y = p.dpiy * 3 / 4;
                GuiSelectObjectB(p.dc, f);
            }
            GuiTextOut(p.dc, x + p.dpix / 4, y, s, i);
            y += lh;
            s += i;
            if (*s == '\r') s++;
            if (*s == '\n') s++;
        }
        y += lh;
    }
    show_day(keep, 1);                  /* vor einer Meldung: der Zeitgeber
                                           laeuft darin weiter (commit)   */
    acc_pclose(&p, hmain);
    GuiDeleteObject(f);
    GuiDeleteObject(fb2);
}

static void remove_days(void)
{
    WORD o, e;
    commit();
    if (!dlg_range("Tage entfernen")) return;
    o = find(d_from);
    for (e = o; e < stn && REC(e)->day <= d_to; e += REC(e)->len)
        ;
    if (e == o) return;
    room(o, e - o, 0);
    dirty = 1;
    show_day(day, 1);
}

static void command(WORD id)
{
    static char f[FAPI_PATHLEN];
    WORD d, m;
    HWND fo;
    switch (id) {
    case ID_NEW:
        if (!ask_save()) return;
        stn = 0;
        al_reset();
        file[0] = dirty = 0;
        title();
        acc_now(&d, &m);
        show_day(d, 1);
        break;
    case ID_OPEN:
        if (!ask_save()) return;
        f[0] = 0;
        if (GuiFileDialog(hmain, 0, "\xD6" "ffnen", "Kalender|*.CAL|Alle Dateien|*.*", f, sizeof(f)))
            open_file(f);
        break;
    case ID_SAVE: save_file(0); break;
    case ID_SAVEAS: save_file(1); break;
    case ID_PRINT: print(); break;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_CUT: case ID_COPY: case ID_PASTE:
        fo = GuiGetFocus();
        if (fo == hed || fo == hnote)
            GuiSendMessage(fo, id == ID_CUT ? WM_CUT : id == ID_COPY ? WM_COPY : WM_PASTE, 0, 0);
        break;
    case ID_DEL: remove_days(); break;
    case ID_DAY: set_view(0); break;
    case ID_MONTH: set_view(1); break;
    case ID_TODAY:
        acc_now(&d, &m);
        go_day(d);
        break;
    case ID_PREV: if (month) go_month(-1); else go_day(day - 1); break;
    case ID_NEXT: if (month) go_month(1); else go_day(day + 1); break;
    case ID_GOTO:
        f[0] = 0;
        if (!GuiInputBox(hmain, "Zum Datum gehen", "&Datum:", f, 20)) break;
        d = pdate(f);
        if (d == 0xFFFF) err("Das ist kein Datum zwischen 1980 und 2099.");
        else go_day(d);
        break;
    case ID_ALARM:
        if (month) return;
        commit();
        ap[cur].fl ^= F_ALARM;
        rung[ap[cur].t >> 3] &= ~(1 << (ap[cur].t & 7));
        if (ap[cur].t < 16) rungn &= ~(1 << ap[cur].t);
        dirty = 1;
        put_day();
        redraw(0);
        break;
    case ID_ALOPT: dlg_alarm(); break;
    case ID_MARK:
        commit();
        dlg_mark();
        put_day();
        redraw(0);
        break;
    case ID_SPEC: if (!month) dlg_spec(); break;
    case ID_SETUP: commit(); dlg_setup(); break;
    case ID_INFO:
        GuiAbout(hmain, "Kalender", "Termine, Wecker und Notizen", GuiExtractIcon("CALENDAR.EXE", 0));
        break;
    }
}

/* Tasten vor den Eingabefeldern; -> 1 = verbraucht */
static BOOL key(const MSG *m)
{
    WORD k = m->wParam;
    BOOL ctrl = GuiGetKeyState(VK_CONTROL) < 0, shift = GuiGetKeyState(VK_SHIFT) < 0;
    if (m->hwnd != hed && m->hwnd != hnote && m->hwnd != hmain)
        return 0;
    switch (k) {
    case VK_F4: command(ID_GOTO); return 1;
    case VK_F5: command(ID_ALARM); return 1;
    case VK_F6: command(ID_MARK); return 1;
    case VK_F7: command(ID_SPEC); return 1;
    case VK_F8: command(ID_DAY); return 1;
    case VK_F8 + 1: command(ID_MONTH); return 1;
    case VK_TAB:
        if (m->hwnd == hnote) GuiSetFocus(month ? hmain : hed);
        else GuiSetFocus(hnote);
        return 1;
    case VK_PRIOR: case VK_NEXT:
        if (ctrl) command(k == VK_PRIOR ? ID_PREV : ID_NEXT);
        else if (m->hwnd == hnote) return 0;
        else if (month) go_month(k == VK_PRIOR ? -1 : 1);
        else {
            short t = k == VK_PRIOR ? -vis : vis;
            top += t;
            fix_top();
            go_row(cur + t);
            bar();
        }
        return 1;
    }
    if (m->hwnd == hmain && month) {
        switch (k) {
        case VK_LEFT: go_day(day - 1); return 1;
        case VK_RIGHT: go_day(day + 1); return 1;
        case VK_UP: go_day(day - 7); return 1;
        case VK_DOWN: go_day(day + 7); return 1;
        case VK_RETURN: command(ID_DAY); return 1;
        }
    }
    if (m->hwnd == hed && !shift) {
        if (k == VK_UP) { go_row(cur - 1); return 1; }
        if (k == VK_DOWN || k == VK_RETURN) { go_row(cur + 1); return 1; }
        if (ctrl && k == VK_HOME) {
            for (k = 0; k < nap - 1 && ap[k].t < cf.start; k++)
                ;
            go_row(k);
            return 1;
        }
    }
    return 0;
}

static void click(short x, short y, BOOL dbl)
{
    short i;
    if (y < TOPH) {
        if (x >= TIMEW + 4 && x < TIMEW + 24) command(ID_PREV);
        else if (x >= TIMEW + 28 && x < TIMEW + 48) command(ID_NEXT);
        return;
    }
    if (y >= H - noteh) return;
    if (month) {
        mlay();
        if (x < mx || y < my || x >= mx + 7 * mcw || y >= my + 6 * mch) return;
        i = (y - my) / mch * 7 + (x - mx) / mcw - mfirst;
        if (i < 0 || i >= mlen) return;
        if (mday0 + i != day) go_day(mday0 + i);
        GuiSetFocus(hmain);
        if (dbl) command(ID_DAY);
        return;
    }
    i = top + (y - TOPH - 3) / rh;
    if (i < nap && i < top + vis) go_row(i);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short t;
    switch (m) {
    case WM_PAINT: paint(h); return 0;
    case WM_SIZE:
        if (hbar && wp != 1) layout();
        return 0;
    case WM_SETFOCUS:
        if (!month && hed) GuiSetFocus(hed);
        return 0;
    case WM_CONTEXTMENU: GuiContextMenu(h, 2, lp); return 0;    /* Ansicht */
    case WM_LBUTTONDOWN: click((short)LOWORD(lp), (short)HIWORD(lp), 0); return 0;
    case WM_LBUTTONDBLCLK: click((short)LOWORD(lp), (short)HIWORD(lp), 1); return 0;
    case WM_VSCROLL:
        t = top;
        if (wp == SB_LINEUP) t--;
        else if (wp == SB_LINEDOWN) t++;
        else if (wp == SB_PAGEUP) t -= vis;
        else if (wp == SB_PAGEDOWN) t += vis;
        else if (wp == SB_THUMBPOSITION || wp == SB_THUMBTRACK) t = (short)LOWORD(lp);
        else return 0;
        m = top;
        top = t;
        fix_top();
        if (top != (short)m) {
            commit();
            bar();
            place();
            redraw(0);
        }
        return 0;
    case WM_TIMER: check(); return 0;
    case WM_INITMENUPOPUP:
        if (wp == medit) {
            HWND f = GuiGetFocus();
            DWORD s = f == hed || f == hnote ? GuiSendMessage(f, EM_GETSEL, 0, 0) : 0;
            WORD g = LOWORD(s) != HIWORD(s) ? MF_ENABLED : MF_GRAYED;
            GuiEnableMenuItem(medit, ID_CUT, g);
            GuiEnableMenuItem(medit, ID_COPY, g);
            GuiEnableMenuItem(medit, ID_PASTE, GuiIsClipboardFormatAvailable(CF_TEXT) ? MF_ENABLED : MF_GRAYED);
        } else if (wp == malarm) {
            GuiEnableMenuItem(malarm, ID_ALARM, month ? MF_GRAYED : MF_ENABLED);
            GuiCheckMenuItem(malarm, ID_ALARM, !month && (ap[cur].fl & F_ALARM) ? MF_CHECKED : 0);
        } else if (wp == mview) {
            GuiCheckMenuItem(mview, ID_DAY, month ? 0 : MF_CHECKED);
            GuiCheckMenuItem(mview, ID_MONTH, month ? MF_CHECKED : 0);
        }
        return 0;
    case WM_COMMAND:
        if (wp < ID_EDIT) command(wp);
        return 0;
    case WM_QUERYENDSESSION: return ask_save();
    case WM_CLOSE:
        if (!ask_save()) return 0;
        break;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static HMENU popup(HMENU mb, const char *name)
{
    HMENU m = GuiCreatePopupMenu();
    GuiAppendMenu(mb, MF_POPUP, m, name);
    return m;
}
#define MI(m, id, t) GuiAppendMenu(m, MF_STRING, id, t)
#define MS(m) GuiAppendMenu(m, MF_SEPARATOR, 0, 0)

void main(void)
{
    static char args[FAPI_ARGLEN], a1[128];
    HMENU mb, m;
    MSG msg;
    WORD d, mi;
    if (!GuiInit("CALENDAR")) {
        puts("CALENDAR l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    d = DosAllocSeg(STMAX + 256);
    if (FAPI_FAILED(d)) {
        err("Zu wenig Speicher.");
        DosExit(1);
    }
    st = (BYTE __far *)MK_FP(d, 0);
    cf.h24 = GuiGetProfileInt("WIN.INI", "intl", "iTime", 1);
    DosGetArgs(args);
    if (*skip(args) == '"')
        word(skip(args), a1, sizeof(a1));
    else                                /* ein Name, auch mit Leerzeichen */
        scopy(a1, skip(args), sizeof(a1));
    rh = 20;
    noteh = 3 * 16 + 14;
    GuiRegisterClass("Kalender", mainproc, 8, 6, 0, 0);         /* 8: Doppelklick */
    mb = GuiCreateMenu();
    m = popup(mb, "&Datei");
    MI(m, ID_NEW, "&Neu");
    MI(m, ID_OPEN, "&\xD6" "ffnen...");
    MI(m, ID_SAVE, "&Speichern");
    MI(m, ID_SAVEAS, "Speichern &unter...");
    MI(m, ID_PRINT, "&Drucken...");
    MS(m);
    MI(m, ID_EXIT, "&Beenden");
    m = medit = popup(mb, "&Bearbeiten");
    MI(m, ID_CUT, "&Ausschneiden\tStrg+X");
    MI(m, ID_COPY, "&Kopieren\tStrg+C");
    MI(m, ID_PASTE, "&Einf\xFCgen\tStrg+V");
    MS(m);
    MI(m, ID_DEL, "&Tage entfernen...");
    m = mview = popup(mb, "&Ansicht");
    MI(m, ID_DAY, "&Tag\tF8");
    MI(m, ID_MONTH, "&Monat\tF9");
    m = popup(mb, "&Zeigen");
    MI(m, ID_TODAY, "&Heute");
    MI(m, ID_PREV, "&Zur\xFC" "ck\tStrg+Bild auf");
    MI(m, ID_NEXT, "&Vor\tStrg+Bild ab");
    MI(m, ID_GOTO, "&Datum...\tF4");
    m = malarm = popup(mb, "&Wecker");
    MI(m, ID_ALARM, "&Stellen\tF5");
    MI(m, ID_ALOPT, "&Einstellungen...");
    m = popup(mb, "&Optionen");
    MI(m, ID_MARK, "&Markieren...\tF6");
    MI(m, ID_SPEC, "&Spezialzeit...\tF7");
    MI(m, ID_SETUP, "&Tageseinstellungen...");
    m = popup(mb, "&Hilfe");
    GuiHelpMenu(m, HLP_CALENDAR, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    MI(m, ID_INFO, "I&nfo...");
    hmain = GuiCreateWindow(0, "Kalender", "Kalender", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            50, 20, 510, 400, 0, mb, 0);
    hed = GuiCreateWindow(0, "EDIT", "", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 100, rh - 2, hmain, ID_EDIT, 0);
    hnote = GuiCreateWindow(0, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL,
                            0, 0, 100, 50, hmain, ID_NOTE, 0);
    hbar = GuiCreateWindow(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | 1L, 0, 0, 17, 100, hmain, ID_BAR, 0);
    GuiSendMessage(hed, EM_LIMITTEXT, TXT, 0);
    GuiSendMessage(hnote, EM_LIMITTEXT, NOTE - 1, 0);
    acc_now(&d, &mi);
    al_reset();
    day = d;
    get_day();
    layout();
    title();
    if (a1[0]) {
        show_day(d, 1);                 /* bleibt, wenn die Datei fehlt  */
        GuiOemToAnsi(a1, line);
        open_file(line);
    } else
        show_day(d, 1);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hed);
    GuiSetTimer(hmain, 1, 5000);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && key(&msg))
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}
