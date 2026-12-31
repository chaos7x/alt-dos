/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * atgui.c - Kundenbibliothek der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Verbindung zu GUI.EXE ueber die Warteschlange \QUEUES\ATGUI und ein
 * gemeinsames Segment (32 KB). Aufrufe sind Rahmen im Segment; Zeiger darin
 * zeigen mit dem Selektor des Servers auf kopierte Daten. Aufrufe ohne
 * Ergebnis werden gesammelt (Buendel) und mit dem naechsten Aufruf, der
 * eins braucht, geschickt. Waehrend auf eine Antwort gewartet wird, ruft
 * der Server Fenster-/Dialogprozeduren zurueck (GQ_PROC).
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

WORD guii_csel;                         /* gemeinsames Segment (atguiint.h) */
static WORD ssel, px, hinst, hq_own;
WORD guii_px, guii_srv, guii_pid;       /* guivid.c: Vertreter, Schlange, Prozess */
#define hq_srv guii_srv
static struct fapi_queue rq, wq;
static WORD csp = GN_CSTACK;            /* naechster freier Rahmen         */
static WORD bat = GN_BATCH;             /* Ende des Buendels               */
static BYTE flying;                     /* Buendel ist beim Server         */
static BYTE depth;                      /* verschachtelte Wartestellen    */
static GUIPROC procs[GN_NPROC];
static BYTE nproc;
static char qname[32];

/* laufender Rahmen */
static WORD fo, fd, fi, fnw;
static BYTE fbat;
WORD guii_room = 300;                   /* so viel hat ein Rahmen im Buendel */

#define FW(o)    ((WORD __far *)FP(o))
#define FR(o)    ((struct gnfr __far *)FP(o))

static void fcpy(BYTE __far *d, const BYTE __far *s, WORD n)
{
    while (n--)
        *d++ = *s++;
}
WORD slen(const char __far *s)
{
    WORD n = 0;
    while (s[n])
        n++;
    return n;
}

/* ---- Warteschlangen --------------------------------------------------- */
static void qsend(WORD code, DWORD data)
{
    wq.hq = hq_srv;
    wq.request = (px << 8) | code;
    wq.len = 0;
    wq.data = data;
    wq.prty = 0;
    while (DosQueue(QUEUE_WRITE, &wq, 0) == FAPI_ERR_FULL)
        DosSleep(10);
}

static void doproc(WORD off);
static void gflush(void);

/* auf die Antwort zum Rahmen off warten, Rueckrufe dabei bedienen */
static void gwait(WORD off)
{
    WORD r;
    depth++;
    for (;;) {
        if (FR(off)->done)                      /* Antwort kam schon, waehrend */
            break;                              /* ein innerer Rueckruf wartete */
        rq.hq = hq_own;
        rq.elem = 0;
        rq.ms = 3000;
        r = DosQueue(QUEUE_READ, &rq, 0);
        if (r) {
            /* Frist oder Signal; auch jeder andere Fehler beendet das
               Programm erst, wenn eine der beiden Schlangen wirklich weg
               ist (23.12.2026: der Kernel meldete hier "Laufwerk nicht
               bereit", und der Programm-Manager verschwand still) */
            struct fapi_queue t;
            t.hq = hq_srv;
            if (FAPI_FAILED(DosQueue(QUEUE_QUERY, &t, 0)))
                DosExit(1);                     /* Oberflaeche ist weg    */
            if (r != FAPI_ERR_TIMEOUT && r != FAPI_ERR_INTR) {
                t.hq = hq_own;
                if (FAPI_FAILED(DosQueue(QUEUE_QUERY, &t, 0))) {
                    qsend(GQ_BYE, r);           /* Fehler ins GUI.LOG     */
                    DosExit(1);
                }
                DosSleep(10);
            }
            continue;
        }
        if ((rq.request & 0xFF) == GQ_PROC) {
            doproc((WORD)rq.data);
            continue;
        }
        if ((rq.request & 0xFF) == GQ_REPLY) {
            /* Antworten kommen nicht immer in der Reihenfolge der Ebenen:
               verschachtelte Rueckrufe (WM_PAINT, darin WM_ENDSESSION ...)
               - die eines aeusseren Rahmens im Rahmen vermerken, sonst
               wartet dessen Aufruf ewig */
            WORD o = (WORD)rq.data;
            if (o == off)
                break;
            /* auch das Buendel: hat der Server zwischen dem Absenden und
               dem Abholen eine gesendete Nachricht zurueckgerufen, kommt
               seine Antwort in der inneren Wartestelle an - verworfen
               wartete gflush danach ewig (Office-Setup: DATEIEN und
               Programme hingen, ExitWindows wurde abgelehnt) */
            if (o == GN_BATCH || (o >= GN_CSTACK && o < GN_SAREA))
                FR(o)->done = 1;
            continue;
        }
        if ((rq.request & 0xFF) == GQ_QUIT)
            DosExit(0);                         /* Oberflaeche endet      */
    }
    depth--;
}

BOOL (*gui_hook)(HWND h, WORD m, WORD wp);

/* Fenster-/Dialogprozedur des Programms aufrufen */
static void doproc(WORD off)
{
    struct gnfr __far *f = FR(off);
    WORD id = f->fn, nw = f->nw;
    WORD sp = csp;
    long r = 0;
    if (off >= GN_SAREA && id < nproc && procs[id] && nw >= 3) {
        DWORD lp = 0;
        if (nw >= 5)
            lp = MAKELONG(f->w[4], f->w[3]);
        else if (nw == 4)
            lp = f->w[3];
        if (!(f->w[1] == WM_COMMAND && gui_hook && gui_hook(f->w[0], WM_COMMAND, f->w[2])))
            r = procs[id](f->w[0], f->w[1], f->w[2], lp);
    }
    gflush();
    csp = sp;
    f->res = r;
    qsend(GQ_PROCRET, off);
}

/* ---- Rahmen bauen ----------------------------------------------------- */
void gb(WORD fn, WORD nw, BYTE batch)
{
    if (batch && !flying && bat + GN_FRHDR + nw * 2 + guii_room <= GN_BATCHEND) {
        fbat = 1;
        fo = bat;
    } else {
        if (batch && !flying)
            gflush();                           /* Buendel voll           */
        if (!batch)
            gflush();                           /* Reihenfolge halten     */
        fbat = 0;
        fo = csp;
    }
    FR(fo)->fn = fn;
    FR(fo)->nw = nw;
    FR(fo)->done = 0;
    fnw = nw;
    fi = 0;
    fd = fo + GN_FRHDR + nw * 2;
}
void gw(WORD v)
{
    FR(fo)->w[fi++] = v;
}
static void gl(DWORD v)
{
    gw(HIWORD(v));
    gw(LOWORD(v));
}
static void gptr(WORD off)                      /* Zeiger beim Server     */
{
    gw(ssel);
    gw(off);
}
/* Daten mitnehmen. Nahe Zeiger: ein naher NULL-Zeiger wird beim Umwandeln
   in einen fernen zu DS:0000, nicht 0:0 - daher erst pruefen */
static WORD gdat(const void *p, WORD n)
{
    WORD o = fd;
    if (!p) {
        gw(0);
        gw(0);
        return 0;
    }
    fcpy(FP(fd), (const BYTE __far *)p, n);
    fd = (fd + n + 1) & ~1u;
    gptr(o);
    return o;
}
static void gstr(const char *s)
{
    if (!s) {
        gw(0); gw(0);
        return;
    }
    gdat(s, slen(s) + 1);
}
WORD gbuf(WORD n)                        /* Platz fuer Ergebnisse  */
{
    WORD o = fd;
    fd = (fd + n + 1) & ~1u;
    gptr(o);
    return o;
}
DWORD gcall(void)
{
    WORD o = fo;
    FR(o)->size = fd - o;
    FR(o)->res = 0;
    csp = fd;
    qsend(GQ_CALL, o);
    gwait(o);
    csp = o;
    return FR(o)->res;
}
void gv(void)
{
    if (fbat) {
        FR(fo)->size = fd - fo;
        bat = fd;
    } else
        gcall();
}
static void gflush(void)
{
    WORD e = bat;
    if (flying || bat == GN_BATCH)
        return;
    flying = 1;
    qsend(GQ_BATCH, GN_BATCH | ((DWORD)e << 16));
    gwait(GN_BATCH);
    bat = GN_BATCH;
    flying = 0;
}
void GuiFlush(void)
{
    gflush();
}

/* ---- Zeichensaetze: die Oberflaeche zeichnet ANSI (Latin-1), das FAPI
   liefert Namen in der OEM-Codepage (437/850) ---- */
static const BYTE o437[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
    0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x3F, 0x3F,
    0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x3F, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F,
    0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F,
    0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F,
    0x3F, 0xDF, 0x3F, 0x3F, 0x3F, 0x3F, 0xB5, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F,
    0x3F, 0xB1, 0x3F, 0x3F, 0x3F, 0x3F, 0xF7, 0x3F, 0xB0, 0x3F, 0xB7, 0x3F, 0x3F, 0xB2, 0x3F, 0xA0,
};
static const BYTE o850[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5,
    0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xF8, 0xA3, 0xD8, 0xD7, 0x3F,
    0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0xAE, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0xC1, 0xC2, 0xC0, 0xA9, 0x3F, 0x3F, 0x3F, 0x3F, 0xA2, 0xA5, 0x3F,
    0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0xE3, 0xC3, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0xA4,
    0xF0, 0xD0, 0xCA, 0xCB, 0xC8, 0x3F, 0xCD, 0xCE, 0xCF, 0x3F, 0x3F, 0x3F, 0x3F, 0xA6, 0xCC, 0x3F,
    0xD3, 0xDF, 0xD4, 0xD2, 0xF5, 0xD5, 0xB5, 0xFE, 0xDE, 0xDA, 0xDB, 0xD9, 0xFD, 0xDD, 0xAF, 0xB4,
    0xAD, 0xB1, 0x3F, 0xBE, 0xB6, 0xA7, 0xF7, 0xB8, 0xB0, 0xA8, 0xB7, 0xB9, 0xB3, 0xB2, 0x3F, 0xA0,
};
static const BYTE *o2a;
static BYTE a2o[128];
static void cp_init(void)
{
    WORD i;
    o2a = DosGetCp() == 850 ? o850 : o437;
    for (i = 0; i < 128; i++)
        a2o[i] = '?';
    for (i = 127; i < 128; i--)
        if (o2a[i] >= 0x80)
            a2o[o2a[i] - 0x80] = (BYTE)(0x80 + i);
}
void GuiOemToAnsi(const char *s, char *d)
{
    if (!o2a)
        cp_init();
    for (; *s; s++, d++)
        *d = (BYTE)*s >= 0x80 ? (char)o2a[(BYTE)*s - 0x80] : *s;
    *d = 0;
}
void GuiAnsiToOem(const char *s, char *d)
{
    if (!o2a)
        cp_init();
    for (; *s; s++, d++)
        *d = (BYTE)*s >= 0x80 ? (char)a2o[(BYTE)*s - 0x80] : *s;
    *d = 0;
}

/* ---- Verbindung ------------------------------------------------------- */
BOOL GuiInit(const char *name)
{
    struct gnhdr __far *h;
    WORD me, i, gs;
    static const char hx[] = "0123456789ABCDEF";
    fapi_call(FAPI_SETSIGHANDLER, 0, SIG_IGNORE | SIG_BREAK, 0);  /* Strg+C = Taste */
    /* ueber SSH angemeldet: das Fenster erschiene am Bildschirm des Rechners */
    if (DosGetEnv("SSH_CLIENT", qname, sizeof(qname)) != FAPI_ERROR)
        return 0;
    rq.hq = 0;
    if (DosQueue(QUEUE_OPEN, &rq, GN_QUEUE))
        return 0;
    hq_srv = rq.hq;
    guii_pid = rq.pid;
    me = DosThreadSelf();
    for (i = 0; GN_QUEUE[i]; i++)
        qname[i] = GN_QUEUE[i];
    qname[i++] = '\\';
    qname[i++] = 'K';
    qname[i++] = hx[me >> 12 & 15]; qname[i++] = hx[me >> 8 & 15];
    qname[i++] = hx[me >> 4 & 15];  qname[i++] = hx[me & 15];
    qname[i] = 0;
    wq.order = QUE_FIFO;
    if (DosQueue(QUEUE_CREATE, &wq, qname))
        goto nomem;
    hq_own = wq.hq;
    guii_csel = DosAllocShrSeg(GN_SEGSIZE, 0);
    if (FAPI_FAILED(guii_csel))
        goto nomem;
    gs = DosGiveSeg(guii_csel, rq.pid);
    if (FAPI_FAILED(gs))
        goto nomem;
    h = (struct gnhdr __far *)FP(0);
    h->magic = GN_MAGIC;
    h->version = GN_VERSION;
    h->csel = guii_csel;
    for (i = 0; qname[i]; i++)
        h->queue[i] = qname[i];
    h->queue[i] = 0;
    for (i = 0; name && name[i] && i < 9; i++)
        h->name[i] = name[i];
    h->name[i] = 0;
    qsend(GQ_CONNECT, (DWORD)gs << 16);
    gwait(0);
    if (!h->ok)
        return 0;
    ssel = h->ssel;
    px = guii_px = h->px;
    hinst = h->hinst;
    return 1;
nomem:
    /* nicht still verschwinden: die Oberflaeche meldet es */
    qsend(GQ_NOMEM, 0);
    return 0;
}

void GuiTerm(void)
{
    gflush();
    qsend(GQ_BYE, 0);
}

WORD GuiInstance(void)
{
    return hinst;
}

DWORD GuiProc(GUIPROC f)
{
    BYTE i;
    for (i = 0; i < nproc; i++)
        if (procs[i] == f)
            break;
    if (i == nproc) {
        if (nproc == GN_NPROC)
            return 0;
        procs[nproc++] = f;
    }
    return ((DWORD)GN_PROCSEL << 16) | ((WORD)px << 8) | i;
}

int GuiRun(void)
{
    MSG m;
    while (GuiGetMessage(&m, 0, 0, 0)) {
        GuiTranslateMessage(&m);
        GuiDispatchMessage(&m);
    }
    return m.wParam;
}

/* ---- Hilfen fuer die Huellen ----------------------------------------- */
#define BATCH(n)  gb(GA_##n, GA_NW_##n, 1)
/* Texte: ins Buendel nur, was sicher noch hineinpasst (gb laesst 300 Byte
   Platz) - ein laengerer lief ueber das Ende, und der Server verwarf dann
   das ganze Buendel (px_batch). Lange gehen als einzelner Aufruf */
#define BATCHT(n, len)  gb(GA_##n, GA_NW_##n, (len) < 280)
static WORD tlen(const char *s)
{
    return s ? slen(s) : 0;
}

static void out(void *d, WORD o, WORD n)        /* Ergebnis zurueck       */
{
    fcpy((BYTE __far *)d, FP(o), n);
}

/* ---- Fenster ---------------------------------------------------------- */
WORD GuiRegisterClass(const char *name, GUIPROC proc, WORD style, HBRUSH bg,
                      HICON icon, WORD cbwnd)
{
    WORD o, n;
    BYTE __far *c;
    CALL(RegisterClass);
    o = gbuf(26);
    c = FP(o);
    n = slen(name) + 1;
    fcpy(FP(fd), name, n);
    *(WORD __far *)c = style;
    *(DWORD __far *)(c + 2) = GuiProc(proc);
    *(WORD __far *)(c + 6) = 0;
    *(WORD __far *)(c + 8) = cbwnd;
    *(WORD __far *)(c + 10) = hinst;
    *(WORD __far *)(c + 12) = icon;
    *(WORD __far *)(c + 14) = 0;
    *(WORD __far *)(c + 16) = bg;
    *(DWORD __far *)(c + 18) = 0;
    *(DWORD __far *)(c + 22) = ((DWORD)ssel << 16) | fd;
    fd = (fd + n + 1) & ~1u;
    return RW();
}

/* Klasse der eigenen Instanz abmelden; 0 = unbekannt oder es gibt noch ein
   Fenster davon. Die Prozedur bleibt eingetragen (GuiProc) */
BOOL GuiUnregisterClass(const char *name)
{
    CALL(UnregisterClass); gstr(name); gw(hinst);
    return RW();
}

HWND GuiCreateWindow(DWORD ex, const char *cls, const char *title, DWORD style,
                     short x, short y, short cx, short cy, HWND parent,
                     WORD menu_or_id, DWORD param)
{
    CALL(CreateWindowEx);
    gl(ex); gstr(cls); gstr(title ? title : ""); gl(style);
    gw(x); gw(y); gw(cx); gw(cy); gw(parent); gw(menu_or_id); gw(hinst);
    gl(param);
    return RW();
}
/* Kindfenster ohne Rueckgabe im Buendel (viele Knoepfe: ein Umlauf statt
   einer je Fenster); das Handle holt GuiGetDlgItem bei Bedarf */
void GuiCreateChild(const char *cls, const char *title, DWORD style,
                    short x, short y, short cx, short cy, HWND parent, WORD id)
{
    BATCHT(CreateWindowEx, slen(cls) + tlen(title));
    gl(0); gstr(cls); gstr(title ? title : ""); gl(style);
    gw(x); gw(y); gw(cx); gw(cy); gw(parent); gw(id); gw(hinst);
    gl(0);
    gv();
}
BOOL GuiDestroyWindow(HWND h) { CALL(DestroyWindow); gw(h); return RW(); }
BOOL GuiShowWindow(HWND h, short c) { CALL(ShowWindow); gw(h); gw(c); return RW(); }
void GuiUpdateWindow(HWND h) { BATCH(UpdateWindow); gw(h); gv(); }
void GuiMoveWindow(HWND h, short x, short y, short cx, short cy, BOOL rp)
{
    BATCH(MoveWindow); gw(h); gw(x); gw(y); gw(cx); gw(cy); gw(rp); gv();
}
void GuiSetWindowPos(HWND h, HWND a, short x, short y, short cx, short cy, WORD fl)
{
    BATCH(SetWindowPos); gw(h); gw(a); gw(x); gw(y); gw(cx); gw(cy); gw(fl); gv();
}
void GuiGetClientRect(HWND h, RECT *r)
{
    WORD o;
    CALL(GetClientRect); gw(h); o = gbuf(sizeof(RECT)); gcall();
    out(r, o, sizeof(RECT));
}
void GuiGetWindowRect(HWND h, RECT *r)
{
    WORD o;
    CALL(GetWindowRect); gw(h); o = gbuf(sizeof(RECT)); gcall();
    out(r, o, sizeof(RECT));
}
void GuiInvalidateRect(HWND h, const RECT *r, BOOL e)
{
    BATCH(InvalidateRect); gw(h); gdat(r, sizeof(RECT)); gw(e); gv();
}
void GuiScrollWindow(HWND h, short dx, short dy, const RECT *r, const RECT *clip)
{
    BATCH(ScrollWindow); gw(h); gw(dx); gw(dy);
    gdat(r, sizeof(RECT)); gdat(clip, sizeof(RECT)); gv();
}
void GuiSetWindowText(HWND h, const char *s)
{
    BATCHT(SetWindowText, tlen(s)); gw(h); gstr(s); gv();
}
short GuiGetWindowText(HWND h, char *b, short n)
{
    WORD o;
    short r;
    if (n > 2048) n = 2048;
    CALL(GetWindowText); gw(h); o = gbuf(n); gw(n);
    r = (short)gcall();
    out(b, o, n);
    if (n) b[n - 1] = 0;
    return r;
}
short GuiGetWindowTextLength(HWND h) { CALL(GetWindowTextLength); gw(h); return RW(); }
HWND GuiSetFocus(HWND h) { CALL(SetFocus); gw(h); return RW(); }
HWND GuiGetFocus(void) { CALL(GetFocus); return RW(); }
BOOL GuiEnableWindow(HWND h, BOOL on) { CALL(EnableWindow); gw(h); gw(on); return RW(); }
BOOL GuiIsWindow(HWND h) { CALL(IsWindow); gw(h); return RW(); }
BOOL GuiIsWindowVisible(HWND h) { CALL(IsWindowVisible); gw(h); return RW(); }
BOOL GuiIsIconic(HWND h) { CALL(IsIconic); gw(h); return RW(); }
BOOL GuiIsZoomed(HWND h) { CALL(IsZoomed); gw(h); return RW(); }
HWND GuiGetParent(HWND h) { CALL(GetParent); gw(h); return RW(); }
HWND GuiGetDlgItem(HWND h, short id) { CALL(GetDlgItem); gw(h); gw(id); return RW(); }
void GuiSetDlgItemText(HWND h, short id, const char *s)
{
    BATCHT(SetDlgItemText, tlen(s)); gw(h); gw(id); gstr(s); gv();
}
short GuiGetDlgItemText(HWND h, short id, char *b, short n)
{
    WORD o;
    short r;
    if (n > 2048) n = 2048;
    CALL(GetDlgItemText); gw(h); gw(id); o = gbuf(n); gw(n);
    r = (short)gcall();
    out(b, o, n);
    if (n) b[n - 1] = 0;
    return r;
}
void GuiCheckDlgButton(HWND h, short id, WORD c) { BATCH(CheckDlgButton); gw(h); gw(id); gw(c); gv(); }
WORD GuiIsDlgButtonChecked(HWND h, short id) { CALL(IsDlgButtonChecked); gw(h); gw(id); return RW(); }
long GuiSendDlgItemMessage(HWND h, short id, WORD m, WORD wp, DWORD lp)
{
    CALL(SendDlgItemMessage); gw(h); gw(id); gw(m); gw(wp); gl(lp); return (long)gcall();
}
HWND GuiGetActiveWindow(void) { CALL(GetActiveWindow); return RW(); }
HWND GuiSetActiveWindow(HWND h) { CALL(SetActiveWindow); gw(h); return RW(); }
void GuiBringWindowToTop(HWND h) { BATCH(BringWindowToTop); gw(h); gv(); }
HWND GuiGetDesktopWindow(void) { CALL(GetDesktopWindow); return RW(); }
void GuiScreenToClient(HWND h, POINT *p)
{
    WORD o;
    CALL(ScreenToClient); gw(h); o = gdat(p, sizeof(POINT)); gcall();
    out(p, o, sizeof(POINT));
}
void GuiClientToScreen(HWND h, POINT *p)
{
    WORD o;
    CALL(ClientToScreen); gw(h); o = gdat(p, sizeof(POINT)); gcall();
    out(p, o, sizeof(POINT));
}
HWND GuiSetCapture(HWND h) { CALL(SetCapture); gw(h); return RW(); }
void GuiReleaseCapture(void) { BATCH(ReleaseCapture); gv(); }
void GuiGetCursorPos(POINT *p)
{
    WORD o;
    CALL(GetCursorPos); o = gbuf(sizeof(POINT)); gcall();
    out(p, o, sizeof(POINT));
}
short GuiGetKeyState(short vk) { CALL(GetKeyState); gw(vk); return RW(); }
short GuiGetSystemMetrics(short i) { CALL(GetSystemMetrics); gw(i); return RW(); }
DWORD GuiGetSysColor(short i) { CALL(GetSysColor); gw(i); return gcall(); }
void GuiSetSysColors(short n, const short *idx, const DWORD *val)
{
    BATCH(SetSysColors); gw(n); gdat(idx, n * 2); gdat(val, n * 4); gv();
}
void GuiSetDoubleClickTime(WORD ms) { BATCH(SetDoubleClickTime); gw(ms); gv(); }
WORD GuiGetDoubleClickTime(void) { CALL(GetDoubleClickTime); return RW(); }
BOOL GuiSysParam(WORD act, WORD p, const void *pv, WORD n, WORD ini)
{
    CALL(SystemParametersInfo); gw(act); gw(p); gdat(pv, n); gw(ini);
    return RW();
}
void GuiSetCaretBlinkTime(WORD ms) { BATCH(SetCaretBlinkTime); gw(ms); gv(); }
BOOL GuiSwapMouseButton(BOOL on) { CALL(SwapMouseButton); gw(on); return RW(); }
long GuiRegSetDword(const char *path, const char *name, DWORD v)
{
    CALL(RegSetDword); gstr(path); gstr(name); gl(v); return (long)gcall();
}
DWORD GuiRegGetDword(const char *path, const char *name, DWORD def)
{
    CALL(RegGetDword); gstr(path); gstr(name); gl(def); return gcall();
}
short GuiChangeDisplay(WORD colors, WORD cx, WORD cy)
{
    CALL(ChangeDisplay); gw(colors); gw(cx); gw(cy); return (short)RW();
}
void GuiSetScrollRange(HWND h, short bar, short lo, short hi, BOOL r) { BATCH(SetScrollRange); gw(h); gw(bar); gw(lo); gw(hi); gw(r); gv(); }
short GuiSetScrollPos(HWND h, short bar, short pos, BOOL r) { CALL(SetScrollPos); gw(h); gw(bar); gw(pos); gw(r); return RW(); }
short GuiGetScrollPos(HWND h, short bar) { CALL(GetScrollPos); gw(h); gw(bar); return RW(); }
long GuiSetWindowLong(HWND h, short i, long v) { CALL(SetWindowLong); gw(h); gw(i); gl(v); return (long)gcall(); }
long GuiGetWindowLong(HWND h, short i) { CALL(GetWindowLong); gw(h); gw(i); return (long)gcall(); }
WORD GuiSetWindowWord(HWND h, short i, WORD v) { CALL(SetWindowWord); gw(h); gw(i); gw(v); return RW(); }
WORD GuiGetWindowWord(HWND h, short i) { CALL(GetWindowWord); gw(h); gw(i); return RW(); }
/* lParam einer Fernprozedur zeigt mit dem eigenen Selektor ins gemeinsame
   Segment - weitergereicht an den Server muss es dessen Selektor sein */
static DWORD lpfix(DWORD lp)
{
    return HIWORD(lp) == guii_csel && guii_csel ? MAKELONG(LOWORD(lp), ssel) : lp;
}

long GuiCallWindowProc(DWORD p, HWND h, WORD m, WORD wp, DWORD lp)
{
    CALL(CallWindowProc); gl(p); gw(h); gw(m); gw(wp); gl(lpfix(lp)); return (long)gcall();
}
long GuiDefWindowProc(HWND h, WORD m, WORD wp, DWORD lp)
{
    CALL(DefWindowProc); gw(h); gw(m); gw(wp); gl(lpfix(lp)); return (long)gcall();
}
long GuiDefFrameProc(HWND h, HWND c, WORD m, WORD wp, DWORD lp)
{
    CALL(DefFrameProc); gw(h); gw(c); gw(m); gw(wp); gl(lpfix(lp)); return (long)gcall();
}
long GuiDefMDIChildProc(HWND h, WORD m, WORD wp, DWORD lp)
{
    CALL(DefMDIChildProc); gw(h); gw(m); gw(wp); gl(lpfix(lp)); return (long)gcall();
}

/* ---- Nachrichten ------------------------------------------------------ */
BOOL GuiGetMessage(MSG *m, HWND h, WORD lo, WORD hi)
{
    WORD o;
    BOOL r;
    CALL(GetMessage); o = gbuf(sizeof(MSG)); gw(h); gw(lo); gw(hi);
    r = RW();
    out(m, o, sizeof(MSG));
    if (gui_hook && m->message == WM_KEYDOWN && gui_hook(m->hwnd, WM_KEYDOWN, m->wParam))
        m->message = 0;                         /* WM_NULL                */
    return r;
}
BOOL GuiPeekMessage(MSG *m, HWND h, WORD lo, WORD hi, WORD rem)
{
    WORD o;
    BOOL r;
    CALL(PeekMessage); o = gbuf(sizeof(MSG)); gw(h); gw(lo); gw(hi); gw(rem);
    r = RW();
    out(m, o, sizeof(MSG));
    return r;
}
BOOL GuiTranslateMessage(const MSG *m)
{
    if (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN)
        return 0;
    BATCH(TranslateMessage); gdat(m, sizeof(MSG)); gv();
    return 1;
}
long GuiDispatchMessage(const MSG *m)
{
    CALL(DispatchMessage); gdat(m, sizeof(MSG)); return (long)gcall();
}
long GuiSendMessage(HWND h, WORD m, WORD wp, DWORD lp)
{
    CALL(SendMessage); gw(h); gw(m); gw(wp); gl(lpfix(lp)); return (long)gcall();
}
long GuiSendMessageStr(HWND h, WORD m, WORD wp, const char *s)
{
    CALL(SendMessage); gw(h); gw(m); gw(wp); gstr(s); return (long)gcall();
}
long GuiSendMessageBuf(HWND h, WORD m, WORD wp, void *b, WORD n, BOOL back)
{
    WORD o;
    long r;
    CALL(SendMessage); gw(h); gw(m); gw(wp); o = gdat(b, n);
    r = (long)gcall();
    if (back)
        out(b, o, n);
    return r;
}
BOOL GuiPostMessage(HWND h, WORD m, WORD wp, DWORD lp)
{
    BATCH(PostMessage); gw(h); gw(m); gw(wp); gl(lpfix(lp)); gv();
    return 1;
}
void GuiPostQuitMessage(short c) { BATCH(PostQuitMessage); gw(c); gv(); }
WORD GuiSetTimer(HWND h, WORD id, WORD ms) { CALL(SetTimer); gw(h); gw(id); gw(ms); gl(0); return RW(); }
BOOL GuiKillTimer(HWND h, WORD id) { CALL(KillTimer); gw(h); gw(id); return RW(); }
short GuiMessageBox(HWND o, const char *t, const char *c, WORD ty)
{
    CALL(MessageBox); gw(o); gstr(t); gstr(c); gw(ty); return RW();
}
void GuiMessageBeep(WORD t) { BATCH(MessageBeep); gw(t); gv(); }
BOOL GuiPlaySound(const char *name, WORD fl)
{
    CALL(sndPlaySound); gstr(name); gw(fl); return RW();
}
DWORD GuiMciSend(const char *cmd, char *ret, WORD n)
{
    WORD o;
    DWORD r;
    CALL(mciSendString); gstr(cmd); o = gbuf(n); gw(n); gw(0);
    r = gcall();
    if (n)
        out(ret, o, n);
    return r;
}
BOOL GuiMciError(DWORD err, char *buf, WORD n)
{
    WORD o, r;
    CALL(mciGetErrorString); gl(err); o = gbuf(n); gw(n);
    r = RW();
    if (n)
        out(buf, o, n);
    return r;
}
BOOL GuiExitWindows(void) { CALL(ExitWindows); gl(0); gw(0); return RW(); }
BOOL GuiExitWindowsRc(WORD rc) { CALL(ExitWindows); gl(rc); gw(0); return RW(); }

/* ---- Zeichnen --------------------------------------------------------- */
HDC GuiBeginPaint(HWND h, PAINTSTRUCT *ps)
{
    WORD o;
    HDC r;
    CALL(BeginPaint); gw(h); o = gbuf(sizeof(PAINTSTRUCT));
    r = RW();
    out(ps, o, sizeof(PAINTSTRUCT));
    return r;
}
void GuiEndPaint(HWND h, const PAINTSTRUCT *ps)
{
    BATCH(EndPaint); gw(h); gdat(ps, sizeof(PAINTSTRUCT)); gv();
}
HDC GuiGetDC(HWND h) { CALL(GetDC); gw(h); return RW(); }
void GuiReleaseDC(HWND h, HDC dc) { BATCH(ReleaseDC); gw(h); gw(dc); gv(); }
void GuiFillRect(HDC dc, const RECT *r, HBRUSH b)
{
    BATCH(FillRect); gw(dc); gdat(r, sizeof(RECT)); gw(b); gv();
}
void GuiFrameRect(HDC dc, const RECT *r, HBRUSH b)
{
    BATCH(FrameRect); gw(dc); gdat(r, sizeof(RECT)); gw(b); gv();
}
void GuiInvertRect(HDC dc, const RECT *r) { BATCH(InvertRect); gw(dc); gdat(r, sizeof(RECT)); gv(); }
short GuiDrawText(HDC dc, const char *s, short n, RECT *r, WORD fmt)
{
    WORD o;
    short res;
    if (n < 0) n = slen(s);
    CALL(DrawText); gw(dc); gdat(s, n + 1); gw(n); o = gdat(r, sizeof(RECT)); gw(fmt);
    res = RW();
    out(r, o, sizeof(RECT));
    return res;
}
void GuiDrawTextB(HDC dc, const char *s, short n, const RECT *r, WORD fmt)
{
    if (n < 0) n = slen(s);
    BATCHT(DrawText, n); gw(dc); gdat(s, n + 1); gw(n); gdat(r, sizeof(RECT)); gw(fmt); gv();
}
void GuiDrawFocusRect(HDC dc, const RECT *r) { BATCH(DrawFocusRect); gw(dc); gdat(r, sizeof(RECT)); gv(); }
void GuiTextOut(HDC dc, short x, short y, const char *s, short n)
{
    if (n < 0) n = slen(s);
    BATCHT(TextOut, n); gw(dc); gw(x); gw(y); gdat(s, n + 1); gw(n); gv();
}
DWORD GuiGetTextExtent(HDC dc, const char *s, short n)
{
    if (n < 0) n = slen(s);
    CALL(GetTextExtent); gw(dc); gdat(s, n + 1); gw(n); return gcall();
}
void GuiGetTextMetrics(HDC dc, TEXTMETRIC *tm)
{
    WORD o;
    CALL(GetTextMetrics); gw(dc); o = gbuf(sizeof(TEXTMETRIC)); gcall();
    out(tm, o, sizeof(TEXTMETRIC));
}
void GuiSetTextColor(HDC dc, DWORD c) { BATCH(SetTextColor); gw(dc); gl(c); gv(); }
void GuiSetBkColor(HDC dc, DWORD c) { BATCH(SetBkColor); gw(dc); gl(c); gv(); }
void GuiSetBkMode(HDC dc, short m) { BATCH(SetBkMode); gw(dc); gw(m); gv(); }
HGDIOBJ GuiSelectObject(HDC dc, HGDIOBJ o) { CALL(SelectObject); gw(dc); gw(o); return RW(); }
/* ohne Rueckgabe des alten Objekts: gebuendelt, kein Warten auf den Server */
void GuiSelectObjectB(HDC dc, HGDIOBJ o) { BATCH(SelectObject); gw(dc); gw(o); gv(); }
void GuiDeleteObject(HGDIOBJ o) { BATCH(DeleteObject); gw(o); gv(); }
HGDIOBJ GuiGetStockObject(short i) { CALL(GetStockObject); gw(i); return RW(); }
HPEN GuiCreatePen(short st, short w, DWORD c) { CALL(CreatePen); gw(st); gw(w); gl(c); return RW(); }
HBRUSH GuiCreateSolidBrush(DWORD c) { CALL(CreateSolidBrush); gl(c); return RW(); }
short GuiGetDeviceCaps(HDC dc, short i) { CALL(GetDeviceCaps); gw(dc); gw(i); return RW(); }
HFONT GuiCreateFontIndirect(const LOGFONT *lf)
{
    CALL(CreateFontIndirect); gdat(lf, sizeof(LOGFONT)); return RW();
}
void GuiMoveTo(HDC dc, short x, short y) { BATCH(MoveTo); gw(dc); gw(x); gw(y); gv(); }
void GuiLineTo(HDC dc, short x, short y) { BATCH(LineTo); gw(dc); gw(x); gw(y); gv(); }
void GuiRectangle(HDC dc, short l, short t, short r, short b)
{
    BATCH(Rectangle); gw(dc); gw(l); gw(t); gw(r); gw(b); gv();
}
void GuiRoundRect(HDC dc, short l, short t, short r, short b, short w, short h)
{
    BATCH(RoundRect); gw(dc); gw(l); gw(t); gw(r); gw(b); gw(w); gw(h); gv();
}
void GuiEllipse(HDC dc, short l, short t, short r, short b)
{
    BATCH(Ellipse); gw(dc); gw(l); gw(t); gw(r); gw(b); gv();
}
void GuiPolygon(HDC dc, const POINT *p, short n)
{
    if (n > 64) n = 64;
    BATCH(Polygon); gw(dc); gdat(p, n * sizeof(POINT)); gw(n); gv();
}
void GuiSetPixel(HDC dc, short x, short y, DWORD c) { BATCH(SetPixel); gw(dc); gw(x); gw(y); gl(c); gv(); }
void GuiPatBlt(HDC dc, short x, short y, short w, short h, DWORD rop)
{
    BATCH(PatBlt); gw(dc); gw(x); gw(y); gw(w); gw(h); gl(rop); gv();
}
void GuiBitBlt(HDC d, short x, short y, short w, short h, HDC s, short sx, short sy, DWORD rop)
{
    BATCH(BitBlt); gw(d); gw(x); gw(y); gw(w); gw(h); gw(s); gw(sx); gw(sy); gl(rop); gv();
}
HDC GuiCreateCompatibleDC(HDC dc) { CALL(CreateCompatibleDC); gw(dc); return RW(); }
HBITMAP GuiCreateCompatibleBitmap(HDC dc, short w, short h)
{
    CALL(CreateCompatibleBitmap); gw(dc); gw(w); gw(h); return RW();
}
void GuiDeleteDC(HDC dc) { BATCH(DeleteDC); gw(dc); gv(); }

/* ---- Menues ----------------------------------------------------------- */
HMENU GuiCreateMenu(void) { CALL(CreateMenu); return RW(); }
HMENU GuiCreatePopupMenu(void) { CALL(CreatePopupMenu); return RW(); }
void GuiAppendMenu(HMENU m, WORD fl, WORD id, const char *s)
{
    BATCHT(AppendMenu, tlen(s)); gw(m); gw(fl); gw(id); gstr(s); gv();
}
void GuiInsertMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s)
{
    BATCHT(InsertMenu, tlen(s)); gw(m); gw(pos); gw(fl); gw(id); gstr(s); gv();
}
void GuiModifyMenu(HMENU m, WORD pos, WORD fl, WORD id, const char *s)
{
    BATCHT(ModifyMenu, tlen(s)); gw(m); gw(pos); gw(fl); gw(id); gstr(s); gv();
}
void GuiDeleteMenu(HMENU m, WORD pos, WORD fl) { BATCH(DeleteMenu); gw(m); gw(pos); gw(fl); gv(); }
void GuiDestroyMenu(HMENU m) { BATCH(DestroyMenu); gw(m); gv(); }
void GuiSetMenu(HWND h, HMENU m) { BATCH(SetMenu); gw(h); gw(m); gv(); }
HMENU GuiGetSubMenu(HMENU m, short p) { CALL(GetSubMenu); gw(m); gw(p); return RW(); }
short GuiGetMenuItemCount(HMENU m) { CALL(GetMenuItemCount); gw(m); return RW(); }
void GuiCheckMenuItem(HMENU m, WORD id, WORD fl) { BATCH(CheckMenuItem); gw(m); gw(id); gw(fl); gv(); }
void GuiEnableMenuItem(HMENU m, WORD id, WORD fl) { BATCH(EnableMenuItem); gw(m); gw(id); gw(fl); gv(); }
void GuiDrawMenuBar(HWND h) { BATCH(DrawMenuBar); gw(h); gv(); }
BOOL GuiTrackPopupMenu(HMENU m, WORD fl, short x, short y, HWND h)
{
    CALL(TrackPopupMenu); gw(m); gw(fl); gw(x); gw(y); gw(0); gw(h); gw(0); gw(0);
    return RW();
}
/* bei WM_CONTEXTMENU: Untermenue pos der Menueleiste von h als Kontextmenue */
BOOL GuiContextMenu(HWND h, short pos, DWORD lp)
{
    HMENU m = GuiGetSubMenu(GuiGetMenu(h), pos);
    return m ? GuiTrackPopupMenu(m, 2, LOWORD(lp), HIWORD(lp), h) : 0;
}

/* ---- Symbole, Zeiger ---------------------------------------------------- */
HCURSOR GuiLoadCursor(WORD id) { CALL(LoadCursor); gw(0); gw(0); gw(id); return RW(); }
void GuiShowCursor(BOOL on) { BATCH(ShowCursor); gw(on); gv(); }
void GuiSetCursor(HCURSOR c) { BATCH(SetCursor); gw(c); gv(); }
HICON GuiLoadIcon(WORD id) { CALL(LoadIcon); gw(0); gw(0); gw(id); return RW(); }
HICON GuiExtractIcon(const char *f, WORD idx)
{
    CALL(ExtractIcon); gw(hinst); gstr(f); gw(idx); return RW();
}
short GuiAbout(HWND h, const char *app, const char *text, HICON i)
{
    CALL(ShellAbout); gw(h); gstr(app); gstr(text); gw(i); return RW();
}
HICON GuiCmdIcon(const char *cmd) { CALL(GnCmdIcon); gstr(cmd); return RW(); }
void GuiDrawIcon(HDC dc, short x, short y, HICON i) { BATCH(DrawIcon); gw(dc); gw(x); gw(y); gw(i); gv(); }
void GuiDestroyIcon(HICON i) { BATCH(DestroyIcon); gw(i); gv(); }

/* ---- Dialoge ----------------------------------------------------------- */
short GuiDialogBox(const void *tpl, WORD len, HWND owner, GUIPROC proc, DWORD param)
{
    CALL(GnDialogBox); gw(hinst); gdat(tpl, len); gw(len); gw(owner);
    gl(GuiProc(proc)); gl(param);
    return RW();
}
void GuiEndDialog(HWND h, short r) { BATCH(EndDialog); gw(h); gw(r); gv(); }
BOOL GuiIsDialogMessage(HWND h, MSG *m) { CALL(IsDialogMessage); gw(h); gdat(m, sizeof(MSG)); return RW(); }

static void db_put(struct dlgb *d, const void *s, WORD n)
{
    const BYTE *p = s;
    while (n-- && d->n < d->max)
        d->p[d->n++] = *p++;
}
static void db_str(struct dlgb *d, const char *s)
{
    db_put(d, s ? s : "", (s ? slen(s) : 0) + 1);
}
void DlgBegin(struct dlgb *d, BYTE *buf, WORD max, DWORD style, short x, short y,
              short cx, short cy, const char *title)
{
    d->p = buf;
    d->n = 0;
    d->max = max;
    db_put(d, &style, 4);
    d->cnt = buf + 4;
    db_put(d, "", 1);
    db_put(d, &x, 2); db_put(d, &y, 2); db_put(d, &cx, 2); db_put(d, &cy, 2);
    db_put(d, "", 1);                           /* kein Menue            */
    db_put(d, "", 1);                           /* Standardklasse        */
    db_str(d, title);
}
void DlgItem(struct dlgb *d, short x, short y, short cx, short cy, WORD id,
             DWORD style, const char *cls, const char *text)
{
    static const char *pc[] = { "BUTTON", "EDIT", "STATIC", "LISTBOX", "SCROLLBAR", "COMBOBOX" };
    BYTE i;
    db_put(d, &x, 2); db_put(d, &y, 2); db_put(d, &cx, 2); db_put(d, &cy, 2);
    db_put(d, &id, 2);
    style |= WS_CHILD | WS_VISIBLE;
    db_put(d, &style, 4);
    for (i = 0; i < 6; i++) {
        const char *a = pc[i], *b = cls;
        while (*a && (*b & 0xDF) == *a) a++, b++;
        if (!*a && !*b)
            break;
    }
    if (i < 6) {
        i |= 0x80;
        db_put(d, &i, 1);
    } else
        db_str(d, cls);
    db_str(d, text);
    db_put(d, "", 1);                           /* keine Zusatzdaten     */
    (*d->cnt)++;
}

/* ---- Fenster mit Daten fuer lpCreateParams, MDI ------------------------ */
HWND GuiCreateWindowD(DWORD ex, const char *cls, const char *title, DWORD style,
                      short x, short y, short cx, short cy, HWND parent,
                      WORD menu_or_id, const void *data, WORD n)
{
    CALL(CreateWindowEx);
    gl(ex); gstr(cls); gstr(title ? title : ""); gl(style);
    gw(x); gw(y); gw(cx); gw(cy); gw(parent); gw(menu_or_id); gw(hinst);
    gdat(data, n);
    return RW();
}

HWND GuiCreateMDIClient(HWND frame, HMENU winmenu, WORD first, WORD id)
{
    WORD ccs[2];
    RECT r;
    ccs[0] = winmenu;
    ccs[1] = first;
    GuiGetClientRect(frame, &r);
    return GuiCreateWindowD(0, "MDICLIENT", 0, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE |
                            WS_VSCROLL | WS_HSCROLL, 0, 0, r.right, r.bottom,
                            frame, id, ccs, sizeof(ccs));
}

HWND GuiMDICreate(HWND client, const char *cls, const char *title, short x, short y,
                  short cx, short cy, DWORD style, DWORD lparam)
{
    WORD o, nc, nt;
    BYTE __far *c;
    CALL(SendMessage); gw(client); gw(WM_MDICREATE); gw(0);
    o = gbuf(26);
    c = FP(o);
    nc = slen(cls) + 1;
    nt = slen(title) + 1;
    fcpy(FP(fd), (const BYTE __far *)cls, nc);
    *(DWORD __far *)c = ((DWORD)ssel << 16) | fd;
    fd = (fd + nc + 1) & ~1u;
    fcpy(FP(fd), (const BYTE __far *)title, nt);
    *(DWORD __far *)(c + 4) = ((DWORD)ssel << 16) | fd;
    fd = (fd + nt + 1) & ~1u;
    *(WORD __far *)(c + 8) = hinst;
    *(short __far *)(c + 10) = x;
    *(short __far *)(c + 12) = y;
    *(short __far *)(c + 14) = cx;
    *(short __far *)(c + 16) = cy;
    *(DWORD __far *)(c + 18) = style;
    *(DWORD __far *)(c + 22) = lparam;
    return RW();
}

/* ---- Programme, INI, Fensterliste -------------------------------------- */
WORD GuiWinExec(const char *cmd, WORD show) { CALL(WinExec); gstr(cmd); gw(show); return RW(); }
WORD GuiExecDir(const char *cmd, WORD show, const char *dir) { CALL(GnExecDir); gstr(cmd); gw(show); gstr(dir); return RW(); }
HWND GuiGetWindow(HWND h, WORD cmd) { CALL(GetWindow); gw(h); gw(cmd); return RW(); }
HMENU GuiGetMenu(HWND h) { CALL(GetMenu); gw(h); return RW(); }
short GuiGetProfile(const char *file, const char *sec, const char *key, const char *def,
                    char *buf, short n)
{
    WORD o;
    short r;
    if (n > 8192) n = 8192;             /* Schluessellisten, z. B. [fonts] */
    CALL(GetPrivateProfileString); gstr(sec); gstr(key); gstr(def ? def : "");
    o = gbuf(n); gw(n); gstr(file);
    r = (short)gcall();
    out(buf, o, n);
    if (n) buf[n - 1] = 0;
    return r;
}
WORD GuiGetProfileInt(const char *file, const char *sec, const char *key, short def)
{
    CALL(GetPrivateProfileInt); gstr(sec); gstr(key); gw(def); gstr(file); return RW();
}
BOOL GuiWriteProfile(const char *file, const char *sec, const char *key, const char *val)
{
    CALL(WritePrivateProfileString); gstr(sec); gstr(key); gstr(val); gstr(file); return RW();
}
WORD GuiGetWindowsDirectory(char *buf, WORD n)
{
    WORD o, r;
    if (n > 260) n = 260;
    CALL(GetWindowsDirectory); o = gbuf(n); gw(n);
    r = RW();
    out(buf, o, n);
    return r;
}
short GuiGetClassName(HWND h, char *buf, short n)
{
    WORD o;
    short r;
    if (n > 64) n = 64;
    CALL(GetClassName); gw(h); o = gbuf(n); gw(n);
    r = (short)gcall();
    out(buf, o, n);
    return r;
}
BOOL GuiIsWindowEnabled(HWND h) { CALL(IsWindowEnabled); gw(h); return RW(); }
BOOL GuiOpenIcon(HWND h) { CALL(OpenIcon); gw(h); return RW(); }

/* ---- Eingabe eines Textes (kleiner Dialog) ------------------------------ */
static char *ib_buf;
static short ib_n;
static const char *ib_txt;
static long ib_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 10, ib_buf);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        if (wp == IDOK)
            GuiGetDlgItemText(h, 10, ib_buf, ib_n);
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
BOOL GuiInputBox(HWND owner, const char *title, const char *label, char *buf, short n)
{
    static BYTE t[400];
    struct dlgb d;
    ib_buf = buf;
    ib_n = n;
    ib_txt = label;
    DlgBegin(&d, t, sizeof(t), WS_POPUP | WS_CAPTION | WS_SYSMENU, 50, 60, 230, 64, title);
    DlgItem(&d, 8, 8, 214, 10, 0xFFFF, SS_LEFT, "STATIC", label);
    DlgItem(&d, 8, 20, 214, 12, 10, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 61, 42, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 119, 42, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    return GuiDialogBox(t, d.n, owner, ib_proc, 0) == IDOK;
}

/* ---- Text in Stuecken, Datei-Dialoge ----------------------------------- */
WORD GuiGetTextPart(HWND h, WORD off, char *buf, WORD n)
{
    WORD o, r;
    if (n > 8192) n = 8192;
    CALL(GnGetText); gw(h); gw(off); o = gbuf(n); gw(n);
    r = RW();
    out(buf, o, r);
    return r;
}

/* Task-Manager: Task i der Oberflaeche (struct gtask, 64 Byte) -> 0
   hinter dem letzten Platz; Task beenden (hart 0: WM_CLOSE) */
BOOL GuiTaskInfo(WORD i, void *g)
{
    WORD o, r;
    CALL(GnTaskInfo); gw(i); o = gbuf(64);
    r = RW();
    out(g, o, 64);
    return r;
}
BOOL GuiEndTask(WORD i, BOOL hart) { CALL(GnEndTask); gw(i); gw(hart); return RW(); }
BOOL GuiSetHotKey(HWND h, WORD id, WORD key) { CALL(GnSetHotKey); gw(h); gw(id); gw(key); return RW(); }

/* Zeichenbreiten first..last (hoechstens 256) der gewaehlten Schrift */
void GuiGetCharWidth(HDC dc, WORD first, WORD last, short *buf)
{
    WORD o, n = last - first + 1;
    CALL(GetCharWidth); gw(dc); gw(first); gw(last); o = gbuf(n * 2); gcall();
    out(buf, o, n * 2);
}
/* Bild (DIB) in Baendern: bits/bi fern, zusammen hoechstens ~16 KB */
WORD gfdat(const void __far *p, WORD n)
{
    WORD o = fd;
    fcpy(FP(fd), (const BYTE __far *)p, n);
    fd = (fd + n + 1) & ~1u;
    gptr(o);
    return o;
}
short GuiSetDIBitsToDevice(HDC dc, short x, short y, short w, short h, short xs, short ys,
                           WORD start, WORD n, const void __far *bits, WORD nbits,
                           const void __far *bi, WORD nbi)
{
    CALL(SetDIBitsToDevice); gw(dc); gw(x); gw(y); gw(w); gw(h); gw(xs); gw(ys);
    gw(start); gw(n); gfdat(bits, nbits); gfdat(bi, nbi); gw(0);
    return RW();
}
/* wie SetDIBitsToDevice, gestreckt (Drucken) */
short GuiStretchDIBits(HDC dc, short x, short y, short w, short h, short xs, short ys,
                       short ws, short hs, const void __far *bits, WORD nbits,
                       const void __far *bi, WORD nbi, DWORD rop)
{
    CALL(StretchDIBits); gw(dc); gw(x); gw(y); gw(w); gw(h); gw(xs); gw(ys);
    gw(ws); gw(hs); gfdat(bits, nbits); gfdat(bi, nbi); gw(0); gl(rop);
    return RW();
}
/* Drucker: Geraetename leer = Standarddrucker der Oberflaeche */
HDC GuiCreateDC(const char *drv, const char *dev, const char *port)
{
    CALL(CreateDC); gstr(drv); gstr(dev); gstr(port); gl(0); return RW();
}
short GuiStartDoc(HDC dc, const char *title)
{
    WORD t, d[5];
    CALL(StartDoc); gw(dc);
    t = fd;                                     /* Titel, dann DOCINFO   */
    fcpy(FP(fd), (const BYTE __far *)title, slen(title) + 1);
    fd = (fd + slen(title) + 2) & ~1u;
    d[0] = 10;                                  /* cbSize (3.1)          */
    d[1] = t; d[2] = ssel;                      /* lpszDocName           */
    d[3] = 0; d[4] = 0;                         /* lpszOutput            */
    gdat(d, sizeof(d));
    return RW();
}
short GuiStartPage(HDC dc) { CALL(StartPage); gw(dc); return RW(); }
short GuiEndPage(HDC dc) { CALL(EndPage); gw(dc); return RW(); }
short GuiEndDoc(HDC dc) { CALL(EndDoc); gw(dc); return RW(); }
/* Dateien ziehen (WM_DROPFILES) */
void GuiDropAccept(HWND h, BOOL on) { CALL(GnDropAccept); gw(h); gw(on); RW(); }
BOOL GuiDropFiles(const char *names, WORD n)
{
    CALL(GnDropFiles);
    if (n)
        gdat(names, n);
    else
        gl(0);
    gw(n);
    return RW();
}
WORD GuiDropGet(WORD hdrop, char *buf, WORD n)
{
    WORD o, r;
    CALL(GnDropGet); gw(hdrop); o = gbuf(n); gw(n);
    r = RW();
    if (r)
        out(buf, o, n);
    else if (n)
        buf[0] = 0;
    return r;
}
/* naechster Auftrag von WinHelp() (Hilfe, docs/WINHELP.md) -> 1 */
BOOL GuiHelpReq(void *buf, WORD n)
{
    WORD o, r;
    CALL(GnHelpReq); o = gbuf(n); gw(n);
    r = RW();
    if (r)
        out(buf, o, n);
    return r;
}

/* Oeffnen/Speichern unter (Standarddialoge des Kerns). filter wie
   "Texte|*.TXT|Alle Dateien|*.*", file: Vorgabe und Ergebnis (ANSI) */
BOOL GuiFileDialog(HWND owner, BOOL save, const char *title, const char *filter,
                   char *file, WORD n)
{
    WORD o, fo, i, nf;
    BYTE __far *c;
    BYTE __far *p;
    if (n > 260) n = 260;
    if (save & 1) CALL(GetSaveFileName); else CALL(GetOpenFileName);
    o = gbuf(72);
    c = FP(o);
    for (i = 0; i < 72; i++)
        c[i] = 0;
    *(DWORD __far *)c = 72;
    *(WORD __far *)(c + 4) = owner;
    *(WORD __far *)(c + 6) = hinst;
    nf = slen(filter);                          /* Filter: | -> 0, 00 am Ende */
    p = FP(fd);
    for (i = 0; i < nf; i++)
        p[i] = filter[i] == '|' ? 0 : (BYTE)filter[i];
    p[nf] = 0;
    p[nf + 1] = 0;
    *(DWORD __far *)(c + 8) = ((DWORD)ssel << 16) | fd;
    fd = (fd + nf + 3) & ~1u;
    *(DWORD __far *)(c + 20) = 1;               /* erster Filter           */
    if (save) {                                 /* Endung wie der 1. Filter */
        for (i = 0; filter[i] && filter[i] != '|'; i++)
            ;
        if (filter[i] && filter[i + 1] == '*' && filter[i + 2] == '.' && filter[i + 3] != '*') {
            p = FP(fd);
            for (nf = 0; filter[i + 3 + nf] && filter[i + 3 + nf] != '|'; nf++)
                p[nf] = (BYTE)filter[i + 3 + nf];
            p[nf] = 0;
            *(DWORD __far *)(c + 56) = ((DWORD)ssel << 16) | fd;
            fd = (fd + nf + 2) & ~1u;
        }
    }
    {                                           /* Pfad: Startverzeichnis  */
        WORD k, cut = 0, dl;
        for (k = 0; file[k]; k++)
            if (file[k] == '\\' || file[k] == ':')
                cut = k + 1;
        if (cut) {
            dl = cut > 3 && file[cut - 1] == '\\' ? cut - 1 : cut;   /* C:\DEMO */
            p = FP(fd);
            for (k = 0; k < dl; k++)
                p[k] = file[k];
            p[dl] = 0;
            *(DWORD __far *)(c + 40) = ((DWORD)ssel << 16) | fd;
            fd = (fd + dl + 2) & ~1u;
        }
        fo = fd;                                /* nur der Name ins Feld   */
        for (k = 0; file[cut + k]; k++)
            FP(fd)[k] = file[cut + k];
        FP(fd)[k] = 0;
    }
    *(DWORD __far *)(c + 24) = ((DWORD)ssel << 16) | fd;
    *(DWORD __far *)(c + 28) = n;
    fd = (fd + n + 1) & ~1u;
    if (title) {
        WORD k = slen(title) + 1;
        fcpy(FP(fd), (const BYTE __far *)title, k);
        *(DWORD __far *)(c + 44) = ((DWORD)ssel << 16) | fd;
        fd = (fd + k + 1) & ~1u;
    }
    *(DWORD __far *)(c + 48) = ((save & 1) ? 0x0806UL : 0x1804UL) |  /* HIDEREADONLY, ... */
        ((save & GFD_SHORTNAME) ? 0 : 0x00200000UL);        /* OFN_LONGNAMES     */
    if (!RW())
        return 0;
    out(file, fo, n);
    file[n - 1] = 0;
    return 1;
}
