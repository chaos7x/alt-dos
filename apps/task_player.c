/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PLAYER - Medienplayer der Oberflaeche (6.10, docs/MEDIEN.md)
 *
 * Menueleiste, Bild, unten eine schmale Leiste mit Knoepfen, Stelle, Zeit
 * und Lautstaerke; im Vollbild nur das Bild, die Leiste kommt mit der Maus.
 * Alles Schwere macht die Medien-Bibliothek (medlib.h) in ihren Threads,
 * das Bild zeichnet die Oberflaeche (guivid.c) - hier steht nur die
 * Bedienung. Musik, MIDI-Dateien (medmidi.c) und Audio-CDs (medcd.c) spielt
 * er ebenso, dann ohne Bild. Aufruf: PLAYER [Datei | cdda:[Laufwerk]] - damit
 * spielt er gleich. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#include "medlib.h"
#include "../include/guiproto.h"
#include "../codec/muldiv.h"
#define MIXINI_PARSE
#include "../include/mixini.h"

#define ID_OPEN     1
#define ID_CLOSE    2
#define ID_EXIT     3
#define ID_CD       4
#define ID_PLAY     10
#define ID_STOP     11
#define ID_FWD      12
#define ID_BACK     13
#define ID_FWD5     14
#define ID_BACK5    15
#define ID_GOTO     16
#define ID_LOOP     17
#define ID_PREV     18                  /* Spur der CD                       */
#define ID_NEXT     19
#define ID_HALF     20
#define ID_ONE      21
#define ID_TWO      22
#define ID_FULL     23
#define ID_TC       24
#define ID_CINFO    25                  /* Codec-Informationen               */
#define ID_INFO     30

#define BH      26                      /* Hoehe der Leiste                  */
#define BW      24                      /* Breite eines Knopfs               */
#define VW      50                      /* Lautstaerke                       */
#define B_KEYS  1                       /* bar_draw: was neu                 */
#define B_TRACK 2
#define B_TIME  4
#define B_VOL   8

static const char app[] = "Medienplayer";
static HWND hmain, hpic, hbar, hinfo;  /* hinfo: Codec-Informationen        */
static HMENU hmenu, mplay, mview, mfile;
static HBRUSH bface, bdark;
static HFONT font;
static struct md med;
static const struct md_ext *const exts[] = { &md_midi, &md_cd, 0 };
static unsigned char item_;             /* angezeigte Spur                   */
static GUIVIDEO vid;
static char name[80];
static unsigned char open_, loop_, tc_, full_, drag_, hidden_, barup_, novol_;
static unsigned vol = 100, idle_;
static short pw, ph;                    /* Bild in Punkten mit Seitenverhaeltnis */
static short tw;                        /* Breite der Zeit                   */
static RECT rwin;                       /* Fenster vor dem Vollbild          */
static long wstyle;
static POINT mlast;
static unsigned long dragms;

/* ---- Zeit -------------------------------------------------------------- */
static char *two(char *p, unsigned v)
{
    *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    *p = 0;
    return p;
}
static char *hms(char *p, unsigned long ms, unsigned char hours)
{
    unsigned long s = muldiv(ms, 1, 1000);
    unsigned h = (unsigned)muldiv(s, 1, 3600), r = (unsigned)(s - muldiv(h, 3600, 1));
    if (h || hours) {
        if (h > 9)
            p = two(p, h);
        else
            *p++ = (char)('0' + h);
        *p++ = ':';
        p = two(p, r / 60);
    } else if (r / 60 > 9)
        p = two(p, r / 60);
    else
        *p++ = (char)('0' + r / 60);
    *p++ = ':';
    return two(p, r % 60);
}
static unsigned long now_ms(void)
{
    return drag_ == 1 ? dragms : !open_ ? 0 :
           med.state == MDS_END && med.total ? med.total : md_ms(&med);
}
static void time_text(char *t)
{
    unsigned char h = med.total >= 3600000UL;
    t[0] = 0;
    if (!open_)
        return;
    if (tc_ && med.hasv) {
        md_tctext(&med, drag_ == 1 ? md_msf(&med, dragms) : med.cur, t);
        return;
    }
    t = hms(t, now_ms(), h);
    if (med.total) {
        *t++ = ' '; *t++ = '/'; *t++ = ' ';
        hms(t, med.total, h);
    }
}

/* ---- Leiste ------------------------------------------------------------ */
static void fill(HDC dc, short l, short t, short r, short b, HBRUSH br)
{
    RECT q;
    if (l >= r || t >= b)
        return;
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
}
/* Dreieck nach rechts (d = 1) oder links */
static void tri(HDC dc, short x, short y, short n, short d)
{
    POINT p[3];
    p[0].x = d > 0 ? x : x + n;
    p[1].x = p[0].x;
    p[2].x = d > 0 ? x + n : x;
    p[0].y = y - n; p[1].y = y + n; p[2].y = y;
    GuiPolygon(dc, p, 3);
}
/* Bereich der Stelle in der Leiste: x bis x + Ergebnis */
static short track(short *x)
{
    RECT r;
    GuiGetClientRect(hbar, &r);
    *x = 4 * BW + 10;
    return r.right - *x - tw - 12 - (novol_ ? 0 : VW + 22);
}
static void bar_draw(HDC dc, unsigned what)
{
    HBRUSH blk = GuiGetStockObject(BLACK_BRUSH);
    RECT r, q;
    short x, n, k, i;
    char t[40];
    GuiGetClientRect(hbar, &r);
    n = track(&x);
    if (what & B_KEYS) {
        fill(dc, 0, 1, x - 6, BH, bface);
        GuiSelectObjectB(dc, open_ ? blk : bdark);
        GuiSelectObjectB(dc, GuiGetStockObject(NULL_PEN));
        if (med.state == MDS_PLAY) {
            fill(dc, 8, 8, 11, 19, blk);
            fill(dc, 14, 8, 17, 19, blk);
        } else
            tri(dc, 8, 13, 6, 1);
        fill(dc, BW + 7, 9, BW + 16, 18, open_ ? blk : bdark);
        k = open_ && (med.hasv || med.items);
        if (!k)
            GuiSelectObjectB(dc, bdark);
        tri(dc, 2 * BW + 6, 13, 6, -1);
        fill(dc, 2 * BW + 14, 8, 2 * BW + 16, 19, k ? blk : bdark);
        fill(dc, 3 * BW + 6, 8, 3 * BW + 8, 19, k ? blk : bdark);
        tri(dc, 3 * BW + 10, 13, 6, 1);
    }
    if ((what & B_TRACK) && n > 20) {
        k = 0;
        if (open_ && med.total)
            k = (short)muldiv(now_ms() > med.total ? med.total : now_ms(), n - 7, med.total);
        /* Stueck fuer Stueck, damit nichts flackert */
        fill(dc, x - 6, 1, x + n + 6, 8, bface);
        fill(dc, x - 6, 19, x + n + 6, BH, bface);
        fill(dc, x - 6, 8, x, 19, bface);
        fill(dc, x + n, 8, x + n + 6, 19, bface);
        fill(dc, x, 8, x + k, 12, bface);
        fill(dc, x, 12, x + k, 15, blk);
        fill(dc, x, 15, x + k, 19, bface);
        fill(dc, x + k, 8, x + k + 7, 19, open_ && med.total ? blk : bdark);
        fill(dc, x + k + 7, 8, x + n, 12, bface);
        fill(dc, x + k + 7, 12, x + n, 15, bdark);
        fill(dc, x + k + 7, 15, x + n, 19, bface);
    }
    if (what & B_TIME) {
        time_text(t);
        GuiSelectObjectB(dc, font);
        GuiSetTextColor(dc, GuiGetSysColor(18));        /* COLOR_BTNTEXT     */
        q.left = x + n + 6; q.right = q.left + tw;
        GuiSetBkColor(dc, GuiGetSysColor(15));          /* COLOR_BTNFACE     */
        {
            DWORD e = GuiGetTextExtent(dc, "0", 1);     /* leerer Text: Hoehe 0  */
            i = (short)HIWORD(e);
        }
        k = (short)LOWORD(GuiGetTextExtent(dc, t, slen(t)));
        q.top = (BH + 1 - i) / 2;
        fill(dc, q.left, 1, q.right, q.top, bface);
        fill(dc, q.left, q.top + i, q.right, BH, bface);
        fill(dc, q.left, q.top, q.right - k, q.top + i, bface);
        GuiTextOut(dc, q.right - k, q.top, t, slen(t));
        fill(dc, q.right, 1, novol_ ? r.right : q.right + 6, BH, bface);
    }
    if ((what & B_VOL) && !novol_) {
        x = r.right - VW - 22;
        fill(dc, x, 1, r.right, BH, bface);
        fill(dc, x + 3, 11, x + 6, 16, blk);            /* Lautsprecher      */
        GuiSelectObjectB(dc, blk);
        GuiSelectObjectB(dc, GuiGetStockObject(NULL_PEN));
        tri(dc, x + 5, 13, 6, -1);
        for (i = 0; i < 10; i++)
            fill(dc, x + 16 + i * 5, 17 - i, x + 20 + i * 5, 19,
                 vol >= (unsigned)i * 10 + 5 ? blk : bdark);
    }
}
static void bar(unsigned what)
{
    HDC dc;
    if (full_ && !barup_)
        return;
    dc = GuiGetDC(hbar);
    bar_draw(dc, what);
    GuiReleaseDC(hbar, dc);
}

/* ---- Bild -------------------------------------------------------------- */
static void on_show(struct md *m)
{
    GuiVideoShow(&vid, m->pic.cur);
}
/* groesstes Rechteck mit dem Seitenverhaeltnis des Films */
static void place(RECT *t)
{
    RECT r;
    long w, h;
    GuiGetClientRect(hpic, &r);
    t->left = t->top = t->right = t->bottom = 0;
    if (!pw || !ph || r.right <= 0 || r.bottom <= 0)
        return;
    w = r.right;
    h = (long)muldiv(w, ph, pw);
    if (h > r.bottom) {
        h = r.bottom;
        w = (long)muldiv(h, pw, ph);
    }
    /* drei Punkte daneben: lieber genau, das spart das Strecken */
    if (w - pw < 4 && pw - w < 4 && h - ph < 4 && ph - h < 4 && pw <= r.right && ph <= r.bottom) {
        w = pw;
        h = ph;
    }
    t->left = (r.right - (short)w) / 2;
    t->top = (r.bottom - (short)h) / 2;
    t->right = (short)w;                /* Breite und Hoehe                  */
    t->bottom = (short)h;
}
static void vid_close(void)
{
    GuiVideoClose(&vid);
}
/* groesser als der Schirm muessen die Bilder nie werden: das rechnet der
   Dekoder beim Umwandeln gleich mit, und es spart Speicher */
static void screen(void)
{
    med.maxw = GuiGetSystemMetrics(SM_CXSCREEN);
    med.maxh = GuiGetSystemMetrics(1);
}
static void vid_open(void)
{
    RECT r;
    if (!open_ || !med.hasv)
        return;
    if (!GuiVideoOpen(&vid, hpic, med.pic.w, med.pic.h, med.pic.fmt, med.pic.pitch,
                      med.pic.rps, med.pic.nseg, med.pic.nbuf, (const WORD *)med.pic.sel,
                      med.pic.nseg))
        return;
    place(&r);
    GuiVideoRect(&vid, r.left, r.top, r.right, r.bottom);
    GuiVideoShow(&vid, med.pic.cur);
}
static void put(char *t, unsigned v, unsigned n)
{
    char b[3], *p = b;
    if (v > 9)
        *p++ = (char)('0' + v / 10 % 10);
    *p++ = (char)('0' + v % 10);
    *p = 0;
    scat(t, b, n);
}
static void pic_paint(HDC dc)
{
    static char t[120];
    HBRUSH blk = GuiGetStockObject(BLACK_BRUSH);
    RECT r, p;
    WORD id, f;
    GuiGetClientRect(hpic, &r);
    if (open_ && med.hasv) {
        f = GuiVideoFormat(&id);
        if (vid.slot && f && id != vid.id) {    /* Aufloesung oder Farben neu */
            vid_close();
            screen();
            md_format(&med, f);
            vid_open();
        }
    }
    if (vid.slot) {
        place(&p);
        fill(dc, 0, 0, r.right, p.top, blk);
        fill(dc, 0, p.top + p.bottom, r.right, r.bottom, blk);
        fill(dc, 0, p.top, p.left, p.top + p.bottom, blk);
        fill(dc, p.left + p.right, p.top, r.right, p.top + p.bottom, blk);
        if (GuiVideoPaint(&vid, dc))
            return;
    }
    GuiFillRect(dc, &r, blk);
    GuiSelectObjectB(dc, font);
    GuiSetBkMode(dc, TRANSPARENT);
    GuiSetTextColor(dc, RGB(192, 192, 192));
    if (!open_)
        scopy(t, "Datei hierher ziehen oder Strg+O", sizeof(t));
    else
        scopy(t, name, sizeof(t));
    if (open_ && med.items) {           /* "Audio-CD - Spur 3 von 12"        */
        scat(t, " - Spur ", sizeof(t));
        put(t, med.item, sizeof(t));
        scat(t, " von ", sizeof(t));
        put(t, med.items, sizeof(t));
    }
    GuiDrawTextB(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

/* ---- Fenster ----------------------------------------------------------- */
static void layout(void)
{
    RECT r;
    if (!hpic || !hbar)
        return;
    GuiGetClientRect(hmain, &r);
    if (r.right <= 0)                   /* Symbol                            */
        return;
    GuiMoveWindow(hpic, 0, 0, r.right, full_ ? r.bottom : r.bottom - BH, 1);
    GuiMoveWindow(hbar, 0, r.bottom - BH, r.right, BH, 1);
}
static void menus(void)
{
    WORD g = open_ ? 0 : MF_GRAYED, v = open_ && med.hasv ? 0 : MF_GRAYED, i;
    WORD k = open_ && med.items ? 0 : MF_GRAYED;
    GuiEnableMenuItem(hmenu, ID_CLOSE, g);
    for (i = ID_PLAY; i <= ID_GOTO; i++)
        GuiEnableMenuItem(hmenu, i, i == ID_FWD || i == ID_BACK ? v : g);
    GuiEnableMenuItem(hmenu, ID_PREV, k);
    GuiEnableMenuItem(hmenu, ID_NEXT, k);
    for (i = ID_HALF; i <= ID_TWO; i++)
        GuiEnableMenuItem(hmenu, i, full_ ? MF_GRAYED : v);
    GuiEnableMenuItem(hmenu, ID_TC, v);
    GuiCheckMenuItem(hmenu, ID_LOOP, loop_ ? MF_CHECKED : 0);
    GuiCheckMenuItem(hmenu, ID_TC, tc_ ? MF_CHECKED : 0);
    GuiCheckMenuItem(hmenu, ID_FULL, full_ ? MF_CHECKED : 0);
}
static void measure(void)
{
    static const char *t[] = { "00:00:00:00", "0:00:00 / 0:00:00", "00:00 / 00:00" };
    HDC dc = GuiGetDC(hbar);
    GuiSelectObjectB(dc, font);
    tw = (short)LOWORD(GuiGetTextExtent(dc, t[tc_ && med.hasv ? 0 : med.total >= 3600000UL ? 1 : 2],
                                        tc_ && med.hasv ? 11 : med.total >= 3600000UL ? 17 : 13)) + 6;
    GuiReleaseDC(hbar, dc);
}
/* Fenster so gross, dass der Film mit n/2 erscheint, hoechstens der Schirm */
static void size(unsigned n)
{
    RECT w, c;
    short dx, dy, cx, cy, sx = GuiGetSystemMetrics(SM_CXSCREEN), sy = GuiGetSystemMetrics(1), k;
    if (full_ || !pw)
        return;
    if (GuiIsZoomed(hmain))
        GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiGetWindowRect(hmain, &w);
    GuiGetClientRect(hmain, &c);
    dx = w.right - w.left - c.right;
    dy = w.bottom - w.top - c.bottom + BH;
    cx = (short)muldiv(pw, n, 2);
    cy = (short)muldiv(ph, n, 2);
    if (cx > sx - dx || cy > sy - dy) {
        k = (short)muldiv(sx - dx, ph, pw);
        if (k <= sy - dy) {
            cx = sx - dx;
            cy = k;
        } else {
            cy = sy - dy;
            cx = (short)muldiv(cy, pw, ph);
        }
    }
    if (cx < 300)
        cx = 300;
    cx += dx;
    cy += dy;
    if (w.left + cx > sx)
        w.left = sx - cx;
    if (w.top + cy > sy)
        w.top = sy - cy;
    if (w.left < 0) w.left = 0;
    if (w.top < 0) w.top = 0;
    GuiMoveWindow(hmain, w.left, w.top, cx, cy, 1);
}
static void cursor(unsigned char on)
{
    if (on == !hidden_)
        return;
    hidden_ = !on;
    GuiShowCursor(on);
}
static void bar_show(unsigned char on)
{
    if (barup_ == on)
        return;
    barup_ = on;
    GuiShowWindow(hbar, on ? SW_SHOWNA : SW_HIDE);
}
static void fullscreen(void)
{
    if (!full_) {
        if (hinfo)
            GuiDestroyWindow(hinfo);
        GuiGetWindowRect(hmain, &rwin);
        wstyle = GuiGetWindowLong(hmain, GWL_STYLE);
        full_ = 1;
        barup_ = 1;
        bar_show(0);
        GuiSetMenu(hmain, 0);
        GuiSetWindowLong(hmain, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
        GuiSetWindowPos(hmain, 0, 0, 0, GuiGetSystemMetrics(SM_CXSCREEN), GuiGetSystemMetrics(1),
                        SWP_FRAMECHANGED);
        idle_ = 0;
        GuiGetCursorPos(&mlast);
        cursor(0);
    } else {
        full_ = 0;
        cursor(1);
        GuiSetWindowLong(hmain, GWL_STYLE, wstyle | WS_VISIBLE);
        GuiSetMenu(hmain, hmenu);
#ifdef FAPI32
        if (!(wstyle & WS_MAXIMIZE))    /* das macht hier der Anzeigedienst */
#endif
        GuiSetWindowPos(hmain, 0, rwin.left, rwin.top, rwin.right - rwin.left,
                        rwin.bottom - rwin.top, SWP_FRAMECHANGED);
        barup_ = 0;
        bar_show(1);
    }
    layout();
    menus();
}

/* ---- Abspielen --------------------------------------------------------- */
static void err_box(unsigned e)
{
    static char t[240], a[FAPI_PATHLEN];
    scopy(t, e == CS_FILE ? "Die Datei l\xE4sst sich nicht \xF6" "ffnen." :
             e == CS_EMPTY || e == MDE_NONE || e == CS_UNKNOWN ?
                 "In der Datei ist nichts, was sich hier spielen l\xE4sst." :
             e == CS_NODEC ? "F\xFC" "r dieses Format ist kein Dekoder angemeldet." :
             e == CS_NORDR ? "Der Dateileser fehlt:\n" :
             e == CB_NOFILE ? "Der Dekoder fehlt:\n" :
             e == CB_NOCPU ? "Dieses Format braucht mindestens einen 486." :
             e == CB_NOFPU ? "Dieses Format braucht einen Koprozessor." :
             e == CB_NOMEM ? "Der Speicher reicht nicht." :
             e == MDE_NOAUD ? "Die Soundkarte fehlt oder ist belegt." :
             e == MDE_NOCD ? "Keine Audio-CD eingelegt." :
             e == MDE_SIZE ? "Das Bild ist zu gro\xDF." :
             "Der Dekoder nimmt die Datei nicht an.", sizeof(t));
    if (e == CS_NORDR || e == CB_NOFILE) {
        GuiOemToAnsi(cs_mod_path, a);
        scat(t, a, sizeof(t));
    }
    GuiMessageBox(hmain, t, app, MB_OK | MB_ICONEXCLAMATION);
}
static void update(void)
{
    menus();
    bar(B_KEYS | B_TRACK | B_TIME);
}
static void do_close(void)
{
    vid_close();
    md_close(&med);
    open_ = drag_ = 0;
    pw = ph = 0;
    name[0] = 0;
    GuiSetWindowText(hmain, app);
}
/* Regler der Quelle: Musik und Film, MIDI oder CD haben je einen eigenen */
static void vol_get(void)
{
    unsigned v = AudMixer(open_ ? med.chan : AUDMIX_WAVE, 0xFFFF);
    novol_ = v > 100;
    vol = novol_ ? 0 : v;
}
/* Sound Blaster 16 und andere beginnen mit stummem CD-Eingang. Hat nie jemand den
   Regler gestellt (MIXER.INI), ist das keine Absicht */
static void unmute(void)
{
    static char b[MIX_MAX];
    unsigned char v[MIX_N];
    unsigned h, n;
    v[med.chan] = MIX_NONE;
    cs_path(cs_mod_path, "MIXER.INI");
    h = DosOpen(cs_mod_path);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, b, sizeof(b));
        DosClose(h);
        if (!FAPI_FAILED(n))
            mix_parse(b, n, v);
    }
    if (v[med.chan] == MIX_NONE)
        AudMixer(med.chan, 75);
}
static void do_open(const char *path)
{
    static char o[FAPI_PATHLEN], t[120];
    unsigned e;
    WORD f;
    do_close();
    GuiAnsiToOem(path, o);
    f = GuiVideoFormat(0);
    med.fmt = f ? f : CVF_PAL;
    screen();
    med.show = on_show;
    med.exts = exts;
    e = md_open(&med, o);
    if (!e) {
        open_ = 1;
        scopy(name, med.items ? "Audio-CD" : base_name((char *)path), sizeof(name));
        item_ = med.item;
        scopy(t, name, sizeof(t));
        scat(t, " - ", sizeof(t));
        scat(t, app, sizeof(t));
        GuiSetWindowText(hmain, t);
        if (med.hasv) {
            pw = (short)med.vt.width;
            ph = (short)med.vt.height;
            if (med.vt.anum && med.vt.aden)     /* Punkte nicht quadratisch  */
                pw = (short)muldiv(pw, med.vt.anum, med.vt.aden);
            if (pw <= 0)
                pw = (short)med.vt.width;
        }
        vol_get();
        if (!novol_ && !vol) {
            unmute();
            vol_get();
        }
        measure();
        size(2);
        vid_open();
        e = md_play(&med);
    }
    GuiInvalidateRect(hpic, 0, 0);
    GuiInvalidateRect(hbar, 0, 0);
    menus();
    if (e)
        err_box(e);
    else if (med.verr)                  /* Ton spielt, Bild geht nicht       */
        err_box(med.verr);
}
static void toggle(void)
{
    unsigned e;
    if (!open_)
        return;
    if (med.state == MDS_PLAY)
        md_pause(&med);
    else if ((e = md_play(&med)) != 0)
        err_box(e);
    update();
}
static void go(unsigned long ms)
{
    unsigned e;
    if (!open_)
        return;
    if (med.total && ms > med.total)
        ms = med.total;
    if ((e = md_seek(&med, ms)) != 0)
        err_box(e);
    update();
}
/* Spur davor (nach zwei Sekunden: an ihren Anfang) oder dahinter */
static void skip_item(short n)
{
    unsigned e;
    if (!open_ || !med.items)
        return;
    if (n < 0 && (md_ms(&med) >= 2000 || med.item <= med.first))
        n = 0;
    if ((e = md_item(&med, med.item + n)) != 0)
        err_box(e);
    update();
}
static void set_vol(short v)
{
    if (novol_)
        return;
    vol = v < 0 ? 0 : v > 100 ? 100 : v;
    AudMixer(open_ ? med.chan : AUDMIX_WAVE, vol);
    bar(B_VOL);
}
/* "1:23", "1:02:03", "12,5" (Sekunden) oder Timecode "hh:mm:ss:bb" */
static void ask_goto(void)
{
    static char b[40];
    unsigned long f, ms = 0, v = 0;
    unsigned n = 0;
    char *p;
    if (!open_)
        return;
    time_text(b);
    for (p = b; *p && *p != ' '; p++)
        ;
    *p = 0;
    if (!GuiInputBox(hmain, "Gehe zu", med.hasv ? "Zeit (m:ss) oder Timecode (hh:mm:ss:bb):" :
                                                  "Zeit (m:ss):", b, sizeof(b)) || !b[0])
        return;
    for (p = b; *p; p++)
        if (*p == ':' || *p == ';')
            n++;
    if (n == 3 && med.hasv) {
        if (md_tcframe(&med, b, &f)) {
            unsigned e = md_goto(&med, f);
            if (e)
                err_box(e);
            update();
            return;
        }
        n = 4;
    }
    for (p = b; *p >= '0' && *p <= '9' || *p == ':'; p++)
        if (*p == ':') {
            ms = muldiv(ms + v, 60, 1);
            v = 0;
        } else
            v = muldiv(v, 10, 1) + (*p - '0');
    ms = muldiv(ms + v, 1000, 1);
    if (*p == ',' || *p == '.')
        for (v = 100, p++; *p >= '0' && *p <= '9'; p++) {
            ms += muldiv(v, *p - '0', 1);
            v = muldiv(v, 1, 10);
        }
    if (*p || n > 2 || med.total && ms > med.total) {
        GuiMessageBox(hmain, "Diese Stelle gibt es nicht.", app, MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    go(ms);
}
/* ---- Codec-Informationen -------------------------------------------------
   Eigenes Fenster neben dem Film. Zweimal in der Sekunde neu zusammengestellt,
   gezeichnet werden nur die Zeilen, die sich geaendert haben */
#define IW      400                     /* Fenster innen                     */
#define IX      130                     /* zweite Spalte                     */
#define NROW    30
struct row { const char *l; char v[72]; };      /* v leer: Ueberschrift      */
static struct row rows[NROW], nrow_;
static unsigned char nrows;
static HFONT fbold;
static short lh;                        /* Zeilenhoehe                       */

static const struct { char id[5]; const char *name; } cnames[] = {
    { "mpg1", "MPEG-1 Video" }, { "div3", "DivX 3 (MS-MPEG-4 v3)" },
    { "mp42", "MS-MPEG-4 v2" }, { "cvid", "Cinepak" }, { "cram", "Microsoft Video 1" },
    { "mrle", "Microsoft RLE" }, { "dib ", "unkomprimiert\0" },
    { "mp01", "MPEG Layer 1" }, { "mp02", "MPEG Layer 2 (MP2)" },
    { "mp03", "MPEG Layer 3 (MP3)" }, { "mp1 ", "MPEG Layer 1" },
    { "mp2 ", "MPEG Layer 2 (MP2)" }, { "mp3 ", "MPEG Layer 3 (MP3)" },
    { "mpa ", "MPEG Audio" }, { "aac ", "AAC" }, { "alac", "Apple Lossless (ALAC)" },
    { "flac", "FLAC" }, { "vorb", "Vorbis" }, { "opus", "Opus" }, { "ac3 ", "Dolby Digital (AC-3)" },
    { "wma ", "Windows Media Audio" }, { "wma1", "Windows Media Audio 1" },
    { "wma2", "Windows Media Audio 2" }, { "pcm ", "PCM" }, { "pcmb", "PCM (Big Endian)" },
    { "msad", "Microsoft ADPCM" }, { "imaw", "IMA ADPCM" }, { "alaw", "G.711 A-law" },
    { "ulaw", "G.711 \xB5-law" },
    { "h264", "H.264 (AVC)" }, { "hevc", "H.265 (HEVC)" }, { "vp8 ", "VP8" },
    { "vp9 ", "VP9" }, { "theo", "Theora" }, { "mp4v", "MPEG-4 (DivX, Xvid)" },
    { "mpg2", "MPEG-1/2 Video" }, { "wmv1", "Windows Media Video 7" },
    { "wmv2", "Windows Media Video 8" }, { "wmv3", "Windows Media Video 9" },
    { "wvc1", "VC-1" }, { "pror", "Apple ProRes" }, { "mjpg", "Motion JPEG" },
    { "flv1", "Sorenson Spark" }, { "rv10", "RealVideo 1" }, { "rv20", "RealVideo G2" },
    { "rv30", "RealVideo 8" }, { "rv40", "RealVideo 9/10" }, { "adts", "AAC (ADTS)" },
    { "latm", "AAC (LATM)" }, { "eac3", "Dolby Digital Plus (E-AC-3)" },
    { "dts ", "DTS" }, { "trhd", "Dolby TrueHD" }, { "wmap", "Windows Media Audio Pro" },
    { "cook", "RealAudio Cook" }, { "wvpk", "WavPack" }, { "spx ", "Speex" },
    { "ape ", "Monkey's Audio (APE)" }, { "mpc7", "Musepack SV7" }, { "mpc8", "Musepack SV8" },
    { "ralf", "RealAudio Lossless" }, { "", 0 }
};
static void num(char *d, unsigned long v)
{
    char b[12];
    unsigned i = 11;
    b[i] = 0;
    do {
        unsigned long q = muldiv(v, 1, 10);
        b[--i] = (char)('0' + (unsigned)(v - muldiv(q, 10, 1)));
        v = q;
    } while (v);
    scat(d, b + i, sizeof(rows[0].v));
}
/* v / 10^k mit k Stellen hinter dem Komma */
static void frac(char *d, unsigned long v, unsigned k)
{
    unsigned p = k == 2 ? 100 : 10, r;
    unsigned long q = muldiv(v, 1, p);
    char b[4];
    num(d, q);
    r = (unsigned)(v - muldiv(q, p, 1));
    b[0] = ',';
    if (k == 2)
        two(b + 1, r);
    else {
        b[1] = (char)('0' + r);
        b[2] = 0;
    }
    scat(d, b, sizeof(rows[0].v));
}
static void add(char *d, const char *s)
{
    scat(d, s, sizeof(rows[0].v));
}
static char *line_(const char *l)       /* naechste Zeile beginnen           */
{
    nrow_.l = l;
    nrow_.v[0] = 0;
    return nrow_.v;
}
/* fertige Zeile einsetzen; Ueberschriften und Zeilen mit Inhalt */
static void put_row(unsigned *n, unsigned char head)
{
    struct row *r = &rows[*n];
    RECT q;
    unsigned i;
    if (*n >= NROW || !head && !nrow_.v[0])
        return;
    for (i = 0; r->v[i] && r->v[i] == nrow_.v[i]; i++)
        ;
    if (r->l != nrow_.l || r->v[i] != nrow_.v[i]) {
        r->l = nrow_.l;
        scopy(r->v, nrow_.v, sizeof(r->v));
        q.left = 0;
        q.right = IW;
        q.top = 6 + *n * lh;
        q.bottom = q.top + lh;
        if (hinfo)
            GuiInvalidateRect(hinfo, &q, 0);
    }
    ++*n;
}
static void codec_name(unsigned *n, unsigned long f)
{
    char id[5], *d = line_("Codec");
    unsigned i, k;
    for (i = 0; i < 4; i++)
        id[i] = ((char *)&f)[i];
    id[4] = 0;
    for (i = 0; cnames[i].name; i++) {
        for (k = 0; k < 4 && cnames[i].id[k] == id[k]; k++)
            ;
        if (k == 4)
            break;
    }
    if (cnames[i].name) {
        add(d, cnames[i].name);
        add(d, ", ");
    }
    for (k = 3; k && id[k] == ' '; k--)
        id[k] = 0;
    add(d, id);
    put_row(n, 0);
}
static void kbit(unsigned *n, unsigned long b)
{
    char *d = line_("Bitrate");
    if (!b)
        return;
    num(d, muldiv(b + 500, 1, 1000));
    add(d, " kbit/s");
    put_row(n, 0);
}
static void module(unsigned *n, const char *l, const char *name, unsigned mod)
{
    char *d = line_(l);
    add(d, name);
    if (mod < cs_nmod) {
        add(d, " (");
        add(d, cs_mods[mod].file);
        add(d, ")");
    }
    put_row(n, 0);
}
static void info_rows(void)
{
    static unsigned long bps;           /* Ton: weiss manchmal erst der Dekoder */
    unsigned n = 0, w, h;
    unsigned long r;
    char *d;
    if (!open_) {
        line_("Keine Datei ge\xF6" "ffnet.");
        put_row(&n, 1);
    } else {
        line_("Datei");
        put_row(&n, 1);
        d = line_("Name");
        add(d, name);
        put_row(&n, 0);
        if (med.rname[0])
            module(&n, "Dateileser", med.rname, med.rmod);
        d = line_("L\xE4nge");
        if (med.total) {
            hms(d, med.total, med.total >= 3600000UL);
            put_row(&n, 0);
        }
        d = line_("Gr\xF6\xDF" "e");
        if (med.fkb) {
            if (med.fkb < 1024) {
                num(d, med.fkb);
                add(d, " KB");
            } else if (med.fkb < 10485760UL) {
                frac(d, muldiv(med.fkb, 10, 1024), 1);
                add(d, " MB");
            } else {
                frac(d, muldiv(med.fkb, 10, 1048576UL), 1);
                add(d, " GB");
            }
            if (med.total) {
                add(d, ", ");
                num(d, muldiv(med.fkb, 8192, med.total));
                add(d, " kbit/s");
            }
            put_row(&n, 0);
        }
        if (med.ntracks > 1) {
            d = line_("Spuren");
            num(d, med.ntracks);
            put_row(&n, 0);
        }
        if (med.vt.kind == RK_VIDEO) {
            line_("Bild\0");
            put_row(&n, 1);
            codec_name(&n, med.vt.format);
            if (med.verr) {
                d = line_("Dekoder");
                add(d, "fehlt oder nimmt den Film nicht an");
                put_row(&n, 0);
            } else
                module(&n, "Dekoder", med.va.head.name, med.vmod);
            w = med.vt.width ? (unsigned)med.vt.width : med.pic.w;
            h = med.vt.height ? (unsigned)med.vt.height : med.pic.h;
            d = line_("Aufl\xF6sung");
            num(d, w);
            add(d, "\xD7");
            num(d, h);
            if (pw && (unsigned)pw != w) {
                add(d, ", gezeigt als ");
                num(d, pw);
                add(d, "\xD7");
                num(d, ph);
            }
            put_row(&n, 0);
            d = line_("Bildrate");
            if (med.vt.fnum && med.vt.fden) {
                r = muldiv(med.vt.fnum, 100, med.vt.fden);
                if (r == muldiv(muldiv(r, 1, 100), 100, 1))
                    num(d, muldiv(r, 1, 100));
                else
                    frac(d, r, 2);
                add(d, " Bilder/s");
            } else
                add(d, "wechselnd");
            put_row(&n, 0);
            kbit(&n, med.vt.bitrate);
        }
        if (med.at.kind == RK_AUDIO || !med.rname[0]) {
            line_("Ton\0\0");
            put_row(&n, 1);
            if (!med.rname[0]) {
                d = line_("Codec");
                add(d, med.items ? "Audio-CD" : "MIDI");
                put_row(&n, 0);
                if (med.items) {
                    d = line_("Format");
                    add(d, "44100 Hz, Stereo, 16 Bit");
                    put_row(&n, 0);
                }
            } else {
                codec_name(&n, med.at.format);
                if (med.aerr) {
                    d = line_("Dekoder");
                    add(d, "fehlt oder nimmt den Ton nicht an");
                    put_row(&n, 0);
                } else
                    module(&n, "Dekoder", med.aa.head.name, med.amod);
                d = line_("Format");
                r = med.at.rate;
                w = (unsigned)med.at.chans;
                if (!med.heard)
                    bps = 0;
                else if (med.hasa) {
                    if (!w)
                        w = (unsigned)med.aa.req->chans;
                    if (!bps)
                        bps = med.aa.req->bitrate;
                }
                if (r) {
                    num(d, r);
                    add(d, " Hz");
                }
                if (w) {
                    add(d, ", ");
                    if (w > 2) {
                        num(d, w);
                        add(d, " Kan\xE4le");
                    } else
                        add(d, w == 1 ? "Mono" : "Stereo");
                }
                if (med.at.bits) {
                    add(d, ", ");
                    num(d, med.at.bits);
                    add(d, " Bit");
                }
                put_row(&n, 0);
                d = line_("Sprache");
                add(d, med.at.lang);
                put_row(&n, 0);
                kbit(&n, med.at.bitrate ? med.at.bitrate : bps);
            }
        }
        if (med.hasv || med.hasa) {
            line_("Wiedergabe");
            put_row(&n, 1);
            if (med.hasv) {
                d = line_("Bild Nr.");
                num(d, med.cur + 1);
                add(d, " von ");
                num(d, med.frames);
                put_row(&n, 0);
                d = line_("Ausgelassen");
                num(d, med.dropped);
                put_row(&n, 0);
            }
            if (med.hasa) {
                d = line_("Tonl\xFC" "cken");
                num(d, med.gaps);
                put_row(&n, 0);
            }
        }
    }
    if (n != nrows) {                   /* andere Datei: Hoehe anpassen      */
        nrows = (unsigned char)n;
        if (hinfo) {
            RECT a, c;
            GuiGetWindowRect(hinfo, &a);
            GuiGetClientRect(hinfo, &c);
            GuiSetWindowPos(hinfo, 0, 0, 0, a.right - a.left,
                            a.bottom - a.top - c.bottom + n * lh + 12, SWP_NOMOVE | SWP_NOZORDER);
            GuiInvalidateRect(hinfo, 0, 1);
        }
    }
}
static void info_paint(HDC dc, const RECT *u)
{
    unsigned i;
    RECT r;
    GuiSetTextColor(dc, GuiGetSysColor(18));
    GuiSetBkMode(dc, 1);                /* TRANSPARENT                       */
    for (i = 0; i < nrows; i++) {
        unsigned char head = !rows[i].v[0];
        r.top = 6 + i * lh;
        r.bottom = r.top + lh;
        if (r.bottom <= u->top || r.top >= u->bottom)
            continue;
        r.left = 0;
        r.right = IW;
        GuiFillRect(dc, &r, bface);
        GuiSelectObjectB(dc, head ? fbold : font);
        GuiTextOut(dc, head ? 8 : 20, r.top + 1, rows[i].l, slen(rows[i].l));
        r.left = IX;
        r.right = IW - 8;
        if (!head) {
            r.top++;
            GuiDrawTextB(dc, rows[i].v, -1, &r, DT_SINGLELINE | DT_NOPREFIX);
        }
    }
    GuiSelectObjectB(dc, font);
}
static long infoproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        r = ps.rcPaint;
        info_paint(dc, &r);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_ERASEBKGND:
        GuiGetClientRect(h, &r);
        GuiFillRect(wp, &r, bface);
        return 1;
    case WM_KEYDOWN:                    /* alles andere bedient den Film     */
        if (wp == VK_ESCAPE)
            GuiDestroyWindow(h);
        else
            GuiSendMessage(hmain, m, wp, lp);
        return 0;
    case WM_DESTROY:
        hinfo = 0;
        GuiCheckMenuItem(hmenu, ID_CINFO, 0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static void info_toggle(void)
{
    RECT w;
    TEXTMETRIC tm;
    LOGFONT lf;
    HDC dc;
    short x, y, cx, cy, sx = GuiGetSystemMetrics(SM_CXSCREEN), sy = GuiGetSystemMetrics(1);
    if (hinfo) {
        GuiDestroyWindow(hinfo);
        return;
    }
    if (full_)
        return;
    if (!lh) {
        dc = GuiGetDC(hmain);
        GuiSelectObjectB(dc, font);
        GuiGetTextMetrics(dc, &tm);
        GuiReleaseDC(hmain, dc);
        lh = tm.tmHeight + 3;
        for (cx = 0; cx < sizeof(lf); cx++)
            ((char *)&lf)[cx] = 0;
        lf.lfHeight = tm.tmHeight;
        lf.lfWeight = 700;
        scopy(lf.lfFaceName, "MS Sans Serif", sizeof(lf.lfFaceName));
        fbold = GuiCreateFontIndirect(&lf);
    }
    info_rows();
    cx = IW + 2;
    cy = nrows * lh + 12 + GuiGetSystemMetrics(SM_CYCAPTION) + 2;
    GuiGetWindowRect(hmain, &w);
    x = w.right + 4;                    /* rechts, links oder darueber       */
    if (x + cx > sx)
        x = w.left - cx - 4;
    if (x < 0)
        x = sx - cx;
    y = w.top;
    if (y + cy > sy)
        y = sy - cy;
    if (y < 0)
        y = 0;
    hinfo = GuiCreateWindow(0, "FilmInfo", "Codec-Informationen",
                            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_BORDER,
                            x, y, cx, cy, hmain, 0, 0);
    if (!hinfo)
        return;
    nrows = 0;                          /* genaue Hoehe                      */
    info_rows();
    GuiCheckMenuItem(hmenu, ID_CINFO, MF_CHECKED);
    GuiShowWindow(hinfo, SW_SHOWNORMAL);
}

static void tick(void)
{
    static unsigned char was, half;
    static unsigned long wasf;
    POINT p;
    if (open_) {
        unsigned s = md_poll(&med), e = med.err;
        unsigned char w = was;
        was = (unsigned char)s;         /* die Meldung unten laesst tick weiterlaufen */
        if (s == MDS_END) {
            med.err = 0;                /* nur einmal melden                 */
            if (e == MDE_NOAUD || e == MDE_NOCD) {
                update();
                err_box(e);
            } else if (loop_ && w == MDS_PLAY)
                md_play(&med);
        }
        if (med.item != item_) {        /* die CD ist in der naechsten Spur  */
            item_ = med.item;
            measure();
            GuiInvalidateRect(hpic, 0, 0);
            GuiInvalidateRect(hbar, 0, 0);
        }
        if (med.state != w)
            update();
        else if ((s == MDS_PLAY || med.cur != wasf) && !drag_)
            bar(B_TRACK | B_TIME);      /* angehalten: Einzelbild kam an     */
        was = med.state;
        wasf = med.cur;
    }
    if (hinfo && (half ^= 1) != 0)
        info_rows();
    if (full_ && (barup_ || !hidden_) && ++idle_ > 8 && !drag_) {       /* 2 s  */
        GuiGetCursorPos(&p);
        if (barup_ && p.y >= GuiGetSystemMetrics(1) - BH)
            return;
        cursor(0);
        bar_show(0);
    }
}

static void command(HWND h, WORD id)
{
    static char file[FAPI_PATHLEN], ex[240], fl[540], e[12];
    const char *l;
    unsigned i;
    switch (id) {
    case ID_OPEN:
        file[0] = 0;
        cs_exts(ex, sizeof(ex));
        scat(ex, ";*.WAV", sizeof(ex));
        for (i = 0; exts[i]; i++)
            for (l = exts[i]->what; *l; ) {
                l = cs_tok(l, e, sizeof(e));
                scat(ex, ";*.", sizeof(ex));
                scat(ex, e, sizeof(ex));
            }
        scopy(fl, "Filme und Musik|", sizeof(fl));
        scat(fl, ex, sizeof(fl));
        scat(fl, "|Alle Dateien|*.*", sizeof(fl));
        if (GuiFileDialog(h, 0, "\xD6" "ffnen", fl, file, sizeof(file)) && file[0])
            do_open(file);
        break;
    case ID_CD:
        do_open("cdda:");
        break;
    case ID_PREV:
        skip_item(-1);
        break;
    case ID_NEXT:
        skip_item(1);
        break;
    case ID_CLOSE:
        do_close();
        vol_get();
        GuiInvalidateRect(hbar, 0, 0);
        GuiInvalidateRect(hpic, 0, 0);
        update();
        break;
    case ID_EXIT:
        GuiSendMessage(hmain, WM_CLOSE, 0, 0);
        break;
    case ID_PLAY:
        toggle();
        break;
    case ID_STOP:
        if (open_) {
            md_pause(&med);
            go(0);
        }
        break;
    case ID_FWD:
    case ID_BACK:
        /* gehaltene Taste: nichts anstauen */
        if (open_ && med.hasv && (id == ID_BACK || med.steps < 2)) {
            md_step(&med, id == ID_FWD ? 1 : -1);
            update();
        }
        break;
    case ID_FWD5:
        go(now_ms() + 5000);
        break;
    case ID_BACK5:
        go(now_ms() > 5000 ? now_ms() - 5000 : 0);
        break;
    case ID_GOTO:
        ask_goto();
        break;
    case ID_LOOP:
        loop_ = !loop_;
        menus();
        break;
    case ID_HALF: size(1); break;
    case ID_ONE:  size(2); break;
    case ID_TWO:  size(4); break;
    case ID_FULL:
        fullscreen();
        break;
    case ID_TC:
        tc_ = !tc_;
        measure();
        menus();
        GuiInvalidateRect(hbar, 0, 0);
        break;
    case ID_CINFO:
        info_toggle();
        break;
    case ID_INFO:
        GuiAbout(h, app, "Spielt Filme, Musik, MIDI-Dateien\nund Audio-CDs.\nAufruf auch als PLAYER Datei.", 0);
        break;
    }
}
/* ans Ende und stehen bleiben: beim Film auf dem letzten Bild */
static void to_end(void)
{
    if (!open_)
        return;
    md_pause(&med);
    if (med.hasv && med.frames) {
        md_goto(&med, med.frames - 1);
        update();
    } else
        go(med.total);
}
/* Tasten; J, K, L und die mit Alt (syskey) nach dem Vorbild von QuickTime */
static WORD key(WORD vk)
{
    unsigned char ctrl = GuiGetKeyState(VK_CONTROL) < 0;
    switch (vk) {
    case VK_SPACE:  return ID_PLAY;
    case VK_LEFT:                       /* angehalten: ein Bild; mit Strg immer
                                           5 Sekunden                        */
    case VK_RIGHT:
        if (!ctrl && open_ && med.hasv && med.state != MDS_PLAY)
            return vk == VK_LEFT ? ID_BACK : ID_FWD;
        return vk == VK_LEFT ? ID_BACK5 : ID_FWD5;
    case VK_UP:     set_vol(vol + 5); return 0;
    case VK_DOWN:   set_vol(vol - 5); return 0;
    case VK_HOME:   go(0); return 0;
    case VK_END:    to_end(); return 0;
    case 'K':
        if (open_ && med.state == MDS_PLAY)
            return ID_PLAY;
        return 0;
    case 'J':                           /* K gehalten: bildweise             */
        return GuiGetKeyState('K') < 0 ? ID_BACK : ID_BACK5;
    case 'L':
        if (ctrl)
            return ID_LOOP;
        if (GuiGetKeyState('K') < 0)
            return ID_FWD;
        return open_ && med.state != MDS_PLAY ? ID_PLAY : ID_FWD5;
    case VK_PRIOR:  return ID_PREV;
    case VK_NEXT:   return ID_NEXT;
    case VK_ESCAPE: return full_ ? ID_FULL : 0;
    case 0x7A:      return ID_FULL;     /* F11                               */
    case 0xBC:      return ID_BACK;     /* Komma und Punkt: Einzelbild       */
    case 0xBE:      return ID_FWD;
    case 'O':       return ctrl ? ID_OPEN : 0;
    case 'G':       return ctrl ? ID_GOTO : 0;
    case 'F':       return ID_FULL;
    case 'T':       return ID_TC;
    case 'I':       return ID_CINFO;
    case 'S':       return ID_STOP;
    case 'W':       return ID_LOOP;
    case '1':       return ID_HALF;
    case '2':       return ID_ONE;
    case '3':       return ID_TWO;
    }
    return 0;
}

static long picproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT r;
    POINT p;
    switch (m) {
    case WM_PAINT:
        pic_paint(GuiBeginPaint(h, &ps));
        GuiEndPaint(h, &ps);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:                   /* ein Klick gibt ihn dem Kind; Tasten */
        GuiSetFocus(hmain);             /* nimmt nur das Hauptfenster        */
        return 0;
    case WM_SIZE:
        if (vid.slot) {
            place(&r);
            GuiVideoRect(&vid, r.left, r.top, r.right, r.bottom);
        }
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_LBUTTONDBLCLK:
        fullscreen();
        return 0;
    case WM_CONTEXTMENU:
        GuiContextMenu(hmain, 1, lp);
        return 0;
    case WM_MOUSEMOVE:
        if (full_) {
            GuiGetCursorPos(&p);
            if (p.x - mlast.x > 2 || mlast.x - p.x > 2 || p.y - mlast.y > 2 || mlast.y - p.y > 2) {
                mlast = p;
                idle_ = 0;
                cursor(1);
                bar_show(1);
            }
        }
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static unsigned long at(short x)
{
    short t, n = track(&t);
    x -= t + 3;
    if (x < 0 || n <= 20)
        x = 0;
    if (x > n - 7)
        x = n - 7;
    return n <= 20 ? 0 : muldiv(med.total, x, n - 7);
}
static long barproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    short x = (short)LOWORD(lp), t, n;
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiGetClientRect(h, &r);
        fill(dc, 0, 0, r.right, 1, GuiGetStockObject(WHITE_BRUSH));
        bar_draw(dc, B_KEYS | B_TRACK | B_TIME | B_VOL);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:                   /* ein Klick gibt ihn dem Kind; Tasten */
        GuiSetFocus(hmain);             /* nimmt nur das Hauptfenster        */
        return 0;
    case WM_SIZE:
        GuiInvalidateRect(h, 0, 0);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        GuiGetClientRect(h, &r);
        n = track(&t);
        if (x < 4 * BW) {
            static const unsigned char id[4] = { ID_PLAY, ID_STOP, ID_BACK, ID_FWD };
            WORD c = id[x / BW];
            if (med.items && c == ID_BACK)
                c = ID_PREV;
            if (med.items && c == ID_FWD)
                c = ID_NEXT;
            command(hmain, c);
        } else if (!novol_ && x >= r.right - VW - 10) {
            drag_ = 2;
            GuiSetCapture(h);
            set_vol((x - (r.right - VW - 6)) * 2 + 4);
        } else if (x >= t - 4 && x < t + n + 4 && open_ && med.total && med.seek) {
            drag_ = 1;
            dragms = at(x);
            GuiSetCapture(h);
            bar(B_TRACK | B_TIME);
        } else if (x >= t + n + 4 && x < t + n + tw + 6 && open_ && med.hasv)
            command(hmain, ID_TC);      /* Klick auf die Zeit                */
        return 0;
    case WM_MOUSEMOVE:
        idle_ = 0;
        if (drag_ == 1) {
            dragms = at(x);
            bar(B_TRACK | B_TIME);
        } else if (drag_ == 2) {
            GuiGetClientRect(h, &r);
            set_vol((x - (r.right - VW - 6)) * 2 + 4);
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag_) {
            unsigned char d = drag_;
            drag_ = 0;
            GuiReleaseCapture();
            if (d == 1)
                go(dragms);
        }
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char file[FAPI_PATHLEN];
    switch (m) {
    case WM_SIZE:
        layout();
        return 0;
    case WM_ERASEBKGND:
        return 1;                       /* die beiden Kinder decken alles    */
    case WM_TIMER:
        tick();
        return 0;
    case WM_COMMAND:
        command(h, wp);
        return 0;
    case WM_KEYDOWN:
        if ((wp = key(wp)) != 0)
            command(h, wp);
        return 0;
    case WM_SYSKEYDOWN:
        switch (wp) {
        case VK_RETURN: fullscreen(); return 0;
        case VK_LEFT:   go(0); return 0;
        case VK_RIGHT:  to_end(); return 0;
        case VK_UP:     set_vol(100); return 0;
        case VK_DOWN:   set_vol(0); return 0;
        }
        break;
    case WM_MOUSEWHEEL:
        set_vol(vol + ((short)wp > 0 ? 5 : -5));
        return 0;
    case WM_SYSCOMMAND:                 /* kein Bildschirmschoner im Film    */
        if ((wp & 0xFFF0) == 0xF140 && med.state == MDS_PLAY && med.hasv)
            return 0;
        break;
    case WM_DROPFILES:
        if (GuiDropGet(wp, file, sizeof(file)))
            do_open(file);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        cursor(1);
        do_close();
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static int is_cd(const char *s)
{
    static const char c[] = "cdda:";
    unsigned i;
    for (i = 0; c[i] && (s[i] | 32) == (c[i] | 32); i++)
        ;
    return !c[i];
}

void main(void)
{
    static char args[FAPI_ARGLEN], path[260], line[260], mapini[260];
    HMENU m;
    char *a;
    if (!GuiInit("PLAYER")) {
        puts("PLAYER l\x84uft nur in der Oberfl\x84" "che (GUI). Ohne Oberfl\x84" "che: PLAY.\r\n");
        DosExit(1);
    }
    bface = GuiCreateSolidBrush(GuiGetSysColor(15));
    bdark = GuiCreateSolidBrush(GuiGetSysColor(16));    /* COLOR_BTNSHADOW   */
    font = GuiGetStockObject(ANSI_VAR_FONT);
    vol_get();
    GuiGetWindowsDirectory(path, sizeof(path) - 16);
    if (path[0] && path[slen(path) - 1] != '\\')
        scat(path, "\\", sizeof(path));
    scat(path, "MIDIMAP.INI", sizeof(path));
    GuiAnsiToOem(path, mapini);
    md_midimap = mapini;
    GuiRegisterClass("FilmFenster", mainproc, 0, GuiGetStockObject(NULL_BRUSH), 0, 0);
    GuiRegisterClass("FilmBild", picproc, CS_DBLCLKS, GuiGetStockObject(NULL_BRUSH), 0, 0);
    GuiRegisterClass("FilmLeiste", barproc, 0, GuiGetStockObject(NULL_BRUSH), 0, 0);
    GuiRegisterClass("FilmInfo", infoproc, 0, GuiGetStockObject(NULL_BRUSH), 0, 0);
    hmenu = GuiCreateMenu();
    mfile = GuiCreatePopupMenu();
    GuiAppendMenu(mfile, MF_STRING, ID_OPEN, "\xD6" "&ffnen...\tStrg+O");
    GuiAppendMenu(mfile, MF_STRING, ID_CD, "&Audio-CD\0");
    GuiAppendMenu(mfile, MF_STRING, ID_CLOSE, "&Schlie\xDF" "en");
    GuiAppendMenu(mfile, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mfile, MF_STRING, ID_EXIT, "&Beenden");
    mplay = GuiCreatePopupMenu();
    GuiAppendMenu(mplay, MF_STRING, ID_PLAY, "&Abspielen/Pause\tLeertaste");
    GuiAppendMenu(mplay, MF_STRING, ID_STOP, "&Stopp\tS");
    GuiAppendMenu(mplay, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mplay, MF_STRING, ID_BACK5, "5 Sekunden &zur\xFC" "ck\tLinks");
    GuiAppendMenu(mplay, MF_STRING, ID_FWD5, "5 Sekunden &vor\tRechts\0\0\0");
    GuiAppendMenu(mplay, MF_STRING, ID_BACK, "Ein Bild z&ur\xFC" "ck\t,");
    GuiAppendMenu(mplay, MF_STRING, ID_FWD, "Ein Bild v&or\t.\0\0\0\0\0");
    GuiAppendMenu(mplay, MF_STRING, ID_PREV, "Vor&ige Spur\tBild auf\0\0\0\0");
    GuiAppendMenu(mplay, MF_STRING, ID_NEXT, "&N\xE4" "chste Spur\tBild ab\0\0\0");
    GuiAppendMenu(mplay, MF_STRING, ID_GOTO, "&Gehe zu...\tStrg+G");
    GuiAppendMenu(mplay, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mplay, MF_STRING, ID_LOOP, "&Wiederholen\tW");
    mview = GuiCreatePopupMenu();
    GuiAppendMenu(mview, MF_STRING, ID_HALF, "&Halbe Gr\xF6\xDF" "e\t1");
    GuiAppendMenu(mview, MF_STRING, ID_ONE, "&Originalgr\xF6\xDF" "e\t2");
    GuiAppendMenu(mview, MF_STRING, ID_TWO, "&Doppelte Gr\xF6\xDF" "e\t3");
    GuiAppendMenu(mview, MF_STRING, ID_FULL, "&Vollbild\tF11\0\0\0");
    GuiAppendMenu(mview, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(mview, MF_STRING, ID_TC, "&Timecode\tT");
    GuiAppendMenu(mview, MF_STRING, ID_CINFO, "&Codec-Informationen\tI");
    m = GuiCreatePopupMenu();
    GuiHelpMenu(m, HLP_PLAYER, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m, MF_STRING, ID_INFO, "I&nfo...\0");
    GuiAppendMenu(hmenu, MF_POPUP, mfile, "&Datei");
    GuiAppendMenu(hmenu, MF_POPUP, mplay, "&Wiedergabe");
    GuiAppendMenu(hmenu, MF_POPUP, mview, "&Ansicht");
    GuiAppendMenu(hmenu, MF_POPUP, m, "&Hilfe");
    hmain = GuiCreateWindow(0, "FilmFenster", app, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
                            (short)0x8000, 0, 360, 320, 0, hmenu, 0);  /* CW_USEDEFAULT */
    hbar = GuiCreateWindow(0, "FilmLeiste", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                           0, 0, 10, 10, hmain, 2, 0);
    hpic = GuiCreateWindow(0, "FilmBild", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                           0, 0, 10, 10, hmain, 1, 0);
    GuiBringWindowToTop(hbar);
    measure();
    layout();
    menus();
    GuiDropAccept(hmain, 1);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetTimer(hmain, 1, 250);
    DosGetArgs(args);
    a = skip(args);
    if (*a == '"')
        word(a, a, FAPI_ARGLEN);
    if (*a) {
        if (is_cd(a))
            scopy(path, a, sizeof(path));
        else if (abs_path(a, path))          /* der Server hat ein anderes        */
            scopy(path, a, sizeof(path));       /* aktuelles Verzeichnis     */
        GuiOemToAnsi(path, line);
        do_open(line);
    }
    GuiRun();
    GuiTerm();
    DosExit(0);
}
