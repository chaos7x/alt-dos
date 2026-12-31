/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Server fuer eigene FX-Programme (docs/GUI-NATIV.md).
 *
 * Die Oberflaeche nimmt ueber die Warteschlange \QUEUES\ATGUI Kunden an
 * (FX-Prozesse mit apps/atgui.c). Je Kunde ein Vertreter: ein Platz in
 * wt[] wie eine Win16-Task, mit eigenem Stapel und einem Instanzsegment
 * (lokale Halde fuer EDIT-Felder). Aufrufe des Kunden fuehrt der Vertreter
 * mit den Kernfunktionen aus (Tabelle gnat[] aus gui/native.txt), Fenster-
 * und Dialogprozeduren des Kunden ruft call16 als Fernprozedur zurueck.
 */
#include "gui.h"
#include "../include/guiproto.h"
#include "../include/fx.h"

struct gnat { void (__far __pascal *f)(void); unsigned char nw; unsigned short pm; };
extern const struct gnat __far gnat[];
extern const unsigned gnat_n;

long __cdecl call16a(void FAR *fn, WORD ds, WORD nw, WORD *w);
void user_sent(int t);
short API DialogBoxIndirectParam(WORD hinst, WORD tpl, HWND owner, DWORD proc, DWORD param);
LONG API SendMessage(HWND h, WORD m, WORD wp, DWORD lp);
DWORD API GetTickCount(void);
HGDIOBJ API GetStockObject(short i);
HBRUSH API GetSysColorBrush(WORD i);
BOOL API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
void API TerminateApp(WORD h, WORD fl);
int  user_task_hung(int t);

#define PX_STK   12288u                 /* Stapel eines Vertreters       */
#define NMB      8                      /* Briefkasten                   */

BOOL API DestroyIcon(WORD h);

struct px {
    BYTE  used, pw;                     /* pw: wartet in px_wait          */
    WORD  hq;                           /* Schlange des Kunden            */
    WORD  pid;                          /* Prozess des Kunden (Task-Manager) */
    BYTE  incall;                       /* Kunde steckt in einem Aufruf   */
    BYTE  inproc;                       /* wartet auf eine Fernprozedur   */
    DWORD act;                          /* letzter Aufruf des Kunden (ms) */
    WORD  ssel, csel;                   /* gemeinsames Segment            */
    WORD  stk;                          /* Stapel                         */
    WORD  ssp;                          /* freier Rahmen im Server-Teil   */
    BYTE  mh, mt;
    WORD  mb[NMB][3];                   /* Kennwort, Daten unten/oben     */
    WORD  icon;                         /* Programmsymbol (px_icon), 1 keins */
};
static WORD px_sel;
#define PX(t)     ((struct px FAR *)MKFP(px_sel, (t) * sizeof(struct px)))
#define FR(p, o)  ((struct gnfr FAR *)MKFP((p)->ssel, (o)))

static WORD srv_hq = 0xFFFF;
static struct fapi_queue sq, wq;
static WORD cw[32];
static char qn[34];
static WORD alive_cnt;
static WORD px_cpid;                    /* Schreiber des GQ_CONNECT       */
static WORD grace_end, grace_on;        /* gestartetes FX-Programm: warten */
BYTE fx_wait;                           /* WinExec wartet (user.c ShowWindow) */
BYTE fx_show;                           /* WinExec: Anzeige + 1 (wie nCmdShow) */
static BYTE fx_pshow;                   /* gilt fuer den naechsten Kunden  */

/* ---- Hilfen ----------------------------------------------------------- */
static int px_send(int t, WORD code, WORD off)
{
    fmemset((void FAR *)&wq, 0, sizeof(wq));
    wq.hq = PX(t)->hq;
    wq.request = ((WORD)t << 8) | code;
    wq.data = off;
    return DosQueue(QUEUE_WRITE, &wq, 0) == 0;
}

static void px_kill(int t)
{
    if (wt[t].used && wt[t].state != WT_DEAD) {
        if (w16_trace)
            glogn("Kunde weg, Vertreter ", t);
        wt[t].state = WT_DEAD;              /* Hauptschleife raeumt auf   */
        if (wt[t].show0)        /* endet, ohne ein Fenster zu zeigen      */
            fx_wait = 0;        /* (laeuft schon): WinExec darf zurueck   */
    }
}

int px_is(int t)
{
    return px_sel && PX(t)->used;
}
/* Fensterprozedur nach aussen: ein Win16-Programm darf die alte Prozedur
   auch ohne CallWindowProc rufen (WinSight von Borland, sonst #GP mit
   Selektor GN_PROCSEL) - auch aus einem Haken, der in der Task des
   Vertreters laeuft. Eigene Programme bekommen in px_exec wieder ihre
   Nummer. */
DWORD px_pout(DWORD p)
{
    return w16_on && SELOF((void FAR *)p) == GN_PROCSEL ? proc_out(p) : p;
}
DWORD px_pin(DWORD p)
{
    return w16_on ? proc_in(p) : p;
}
/* Symbol eines eigenen Programms: das erste aus seiner Datei (Ressourcen-
   teil), einmal geladen, je Programm eins; 0 = keins. Den Dateinamen
   kennt der Kernel (der Name aus GuiInit ist deutsch: NOTIZEN) */
WORD px_icon(int t)
{
    WORD API ExtractIcon(WORD hinst, LPCSTR file, WORD idx);
    static struct fapi_proc pi;
    if (!px_is(t))
        return 0;
    if (!PX(t)->icon) {
        WORD ic = 0;
        if (!NK_FAILED(fapi_call(FAPI_PROC, PROC_INFO, PX(t)->pid, (WORD)&pi)))
            ic = ExtractIcon(0, pi.name, 0);
        PX(t)->icon = ic ? ic : 1;
    }
    return PX(t)->icon > 1 ? PX(t)->icon : 0;
}
int px_is_inst(WORD hinst)
{
    int t = task_of_inst(hinst);
    return t >= 0 && px_is(t);
}

/* user_task_has_work: Vertreter, der auf seinen Kunden wartet */
int px_waiting(int t)
{
    return px_sel && PX(t)->used && PX(t)->pw;
}
WORD px_ssel(int t)
{
    return PX(t)->ssel;
}
static int px_hung(struct px FAR *p);
int px_ready(int t)
{
    struct px FAR *p = PX(t);
    return p->mh != p->mt || wt[t].sent == 1 ||
           (p->inproc && px_hung(p));   /* Frist um: px_wait gibt auf */
}

/* task_reap: Vertreter weg */
void px_reap(int t)
{
    struct px FAR *p;
    if (!px_sel || !(p = PX(t))->used)
        return;
    gv_reap(t);
    px_send(t, GQ_QUIT, 0);                     /* Programm soll enden  */
    sq.hq = p->hq;
    DosQueue(QUEUE_CLOSE, &sq, 0);
    seg_del(p->stk);
    seg_del(p->ssel);
    seg_del(wt[t].hinst);
    wt[t].hinst = 0;
    if (p->icon > 1)
        DestroyIcon(p->icon);
    p->used = 0;
}

LONG API GetWindowLong(HWND h, short i);
LONG API SetWindowLong(HWND h, short i, LONG v);
/* ---- Aufruf einer Kernfunktion ---------------------------------------- */
static long px_exec(struct px FAR *p, WORD off, WORD end)
{
    struct gnfr FAR *f = FR(p, off);
    WORD fn = f->fn, nw = f->nw, i, pm;
    if (off + GN_FRHDR > end || nw > 31 || off + GN_FRHDR + nw * 2 > end)
        return 0;
    if (!fn || fn > gnat_n || gnat[fn].nw != nw) {
        glogn("GN: falscher Aufruf ", fn);
        return 0;
    }
    pm = gnat[fn].pm;
    for (i = 0; i < nw; i++) {
        WORD v = f->w[i];
        if (i < 16 && (pm >> i & 1) && v && v != p->ssel) {
            glogn("GN: Zeiger ausserhalb, Aufruf ", fn);
            return 0;
        }
        cw[i] = v;
    }
    {
        void FAR *q = (void FAR *)gnat[fn].f;
        long r;
        /* LTGRAY_BRUSH ist bei eigenen Programmen die Flaeche grauer
           Fenster: folgt dem Farbschema (COLOR_BTNFACE)                 */
        if (q == (void FAR *)GetStockObject && cw[0] == 1)
            return GetSysColorBrush(15);
        r = call16a(q, gui_ds, nw, cw);
        return q == (void FAR *)GetWindowLong || q == (void FAR *)SetWindowLong ?
               (long)px_pin(r) : r;
    }
}

static void px_call(int t, WORD off)
{
    struct px FAR *p = PX(t);
    p->act = GetTickCount();
    p->incall++;
    if (off >= GN_CSTACK && off < GN_SAREA)
        FR(p, off)->res = px_exec(p, off, GN_SAREA);
    p->incall--;
    p->act = GetTickCount();
    px_send(t, GQ_REPLY, off);
}

static void px_batch(int t, WORD a, WORD e)
{
    struct px FAR *p = PX(t);
    WORD o = a, s;
    p->act = GetTickCount();
    p->incall++;                        /* Kunde wartet (px_proc: hold)  */
    if (a >= GN_BATCH && e <= GN_BATCHEND)
        while (o + GN_FRHDR <= e) {
            s = FR(p, o)->size;
            if (s < GN_FRHDR || (s & 1) || o + s > e)
                break;
            px_exec(p, o, o + s);
            o += s;
        }
    p->incall--;
    p->act = GetTickCount();
    px_send(t, GQ_REPLY, a);
}

/* Auf den Kunden warten: bis die Fernprozedur im Rahmen fo fertig ist
   (FFFFh: immer). Neue Aufrufe des Kunden werden dabei ausgefuehrt.
   hold: der Kunde steckte beim Absenden der Fernprozedur in keinem
   Aufruf - sein naechster Aufruf (GQ_CALL/GQ_BATCH) kam dann vor dem
   Abholen der Fernprozedur und gehoert nicht zu ihr; er bleibt im
   Briefkasten, bis die Fernprozedur fertig ist (s. px_proc).
   -> 0 fertig, 1 aufgegeben (Kunde 5 s still: haengt) */
static int px_wait(int t, WORD fo, BYTE hold)
{
    struct px FAR *p = PX(t);
    WORD c, lo, hi, old, hc = 0, hlo = 0, hhi = 0;
    int r;
    for (;;) {
        if (fo != 0xFFFF && FR(p, fo)->done) {
            r = 0;
            break;
        }
        if (p->mh != p->mt) {
            c = p->mb[p->mt][0]; lo = p->mb[p->mt][1]; hi = p->mb[p->mt][2];
            p->mt = (BYTE)((p->mt + 1) % NMB);
            if (hold && !hc && (c == GQ_CALL || c == GQ_BATCH)) {
                hc = c; hlo = lo; hhi = hi;     /* zurueckstellen        */
                continue;
            }
            if (c == GQ_CALL)
                px_call(t, lo);
            else if (c == GQ_BATCH)
                px_batch(t, lo, hi);
            else if (c == GQ_PROCRET && lo >= GN_SAREA && lo < GN_SEGSIZE - GN_FRHDR)
                FR(p, lo)->done = 1;
            continue;
        }
        /* erst aufgeben, wenn vom Kunden nichts mehr vorliegt: lief der
           Vertreter lange nicht (ein Win16-Programm hielt die GUI fest),
           ist die Frist schon um, obwohl die Antwort im Briefkasten liegt */
        if (fo != 0xFFFF && px_hung(p)) {
            r = 1;
            break;
        }
        if (wt[t].sent == 1) {
            user_sent(t);
            continue;
        }
        old = wt[t].waiting;
        wt[t].waiting = 1;
        p->pw = 1;
        task_yield_to_main();
        p->pw = 0;
        wt[t].waiting = old;
    }
    if (hc) {                           /* zurueckgestellter Aufruf wieder */
        if ((BYTE)((p->mh + 1) % NMB) == p->mt)   /* vorn hinein (Platz:  */
            glog("GN: Briefkasten voll");        /* er kam aus ihm)      */
        else {
            p->mt = (BYTE)((p->mt + NMB - 1) % NMB);
            p->mb[p->mt][0] = hc; p->mb[p->mt][1] = hlo; p->mb[p->mt][2] = hhi;
        }
    }
    return r;
}

/* Einsprung des Vertreters (per tsw/RETF, DS = gui_ds, eigener Stapel) */
static void __far px_entry(void)
{
    int t = cur_task;
    for (;;)
        px_wait(t, 0xFFFF, 0);
}

/* ---- Fernprozeduren (Fenster-/Dialogprozeduren des Kunden) ------------- */
static int px_hung(struct px FAR *p)
{
    return GetTickCount() - p->act > 5000UL;
}
/* Task-Manager: Kunde haengt (steckt in keinem Aufruf, 5 s still) */
int px_unresp(int t)
{
    return px_is(t) && !PX(t)->incall && px_hung(PX(t));
}

/* lParam-Daten je Nachricht: Laenge, dazu Bit 14 = zurueckkopieren,
   Bit 15 = nur hinaus (nichts hinkopieren) */
#define LP_BACK  0x4000u
#define LP_OUT   0xC000u
static WORD lp_size(WORD m, WORD wp, DWORD lp)
{
    WORD n;
    switch (m) {
    case 0x0001: case 0x0081: return 34;                 /* (NC)CREATE   */
    case 0x000C:                                         /* SETTEXT      */
        n = fstrlen((LPCSTR)lp) + 1;
        return n > 2048 ? 2048 : n;
    case 0x000D: return (wp > 4096 ? 4096 : wp) | LP_OUT;   /* GETTEXT    */
    case 0x0024: return 20 | LP_BACK;                    /* GETMINMAXINFO */
    case 0x0083: return (wp ? 26 : 8) | LP_BACK;         /* NCCALCSIZE   */
    case 0x0046: return 14 | LP_BACK;                    /* POSCHANGING  */
    case 0x0047: return 14;
    case 0x002B: return 26;                              /* DRAWITEM     */
    case 0x002C: return 14 | LP_BACK;                    /* MEASUREITEM  */
    case 0x002D: return 12;                              /* DELETEITEM   */
    case 0x0039: return 18;                              /* COMPAREITEM  */
    }
    return 0;
}

static WORD put_str(struct px FAR *p, WORD d, LPCSTR s)
{
    WORD n;
    if (SELOF(s) == 0)
        return d;
    n = fstrlen(s) + 1;
    if (n > 256 || d + n > GN_SEGSIZE)
        return d;
    fmemcpy(MKFP(p->ssel, d), s, n);
    return d + n;
}

static long px_proc(WORD o, WORD nw, WORD *w)
{
    int t = o >> 8;
    struct px FAR *p;
    struct gnfr FAR *f;
    WORD off, d, n = 0, i, dir = 0;
    DWORD lp = 0;
    long r;
    BYTE hold;
    if (t >= NWT || !px_sel || !(p = PX(t))->used || cur_task != t || nw > 8) {
        glogn("GN: Fernprozedur nicht erreichbar ", o);
        return 0;
    }
    /* haengt der Kunde (steckt in keinem Aufruf, seit 5 s nichts von ihm),
       holt er die Fernprozedur nie ab - nicht warten, sonst haengt der
       Absender mit (Task-Manager beim Aktivieren); wie SendMessage unter
       NT an ein haengendes Programm mit Zeitgrenze */
    if (!p->incall && px_hung(p))
        return 0;
    off = p->ssp;
    if (off + GN_FRHDR + 16 + 64 > GN_SEGSIZE)
        return 0;
    f = FR(p, off);
    f->fn = o & 0xFF;
    f->nw = nw;
    f->done = 0;
    f->res = 0;
    for (i = 0; i < nw; i++)
        f->w[i] = w[i];
    d = off + GN_FRHDR + nw * 2;
    if (nw == 5) {                              /* (h, m, wp, lp)       */
        lp = ((DWORD)w[3] << 16) | w[4];
        if (SELOF((void FAR *)lp)) {
            n = lp_size(w[1], w[2], lp);
            dir = n & LP_OUT;
            n &= ~LP_OUT;
        }
        if (n > GN_SEGSIZE - d)
            n = GN_SEGSIZE - d;
        if (n) {
            if (dir != LP_OUT)
                fmemcpy(MKFP(p->ssel, d), (void FAR *)lp, n);
            f->w[3] = p->csel;
            f->w[4] = d;
            if (w[1] == 0x000D && w[2] > n)     /* GETTEXT: so viel passt */
                f->w[2] = n;
            if (w[1] == 0x000C)                 /* SETTEXT gekuerzt       */
                *(BYTE FAR *)MKFP(p->ssel, d + n - 1) = 0;
            if (w[1] == 0x0001 || w[1] == 0x0081) {  /* Namen mitnehmen */
                LPCSTR FAR *pp = (LPCSTR FAR *)MKFP(p->ssel, d + 22);
                WORD e = d + n, e2;
                for (i = 0; i < 2; i++) {
                    e2 = put_str(p, e, pp[i]);
                    if (e2 != e)
                        pp[i] = (LPCSTR)MKFP(p->csel, e);
                    else if (SELOF(pp[i]))
                        pp[i] = 0;
                    e = e2;
                }
                n = e - d;
            }
        }
    }
    f->size = (d + n - off + 1) & ~1u;
    p->ssp = off + f->size;
    /* Frist ab jetzt: ein Kunde, der lange in GetMessage wartete, ist
       nicht haengend (86Box 386: Zeichnen brach sonst sofort ab) */
    p->act = GetTickCount();
    /* Steckt der Kunde gerade in keinem Aufruf (er rechnet), holt er die
       Fernprozedur erst in der Wartestelle seines naechsten Aufrufs ab -
       dieser Aufruf kommt also vorher an, gehoert aber nicht zur
       Fernprozedur. Fuehrte px_wait ihn gleich aus (GetMessage), wartete
       der Vertreter darin auf Nachrichten, und die Antwort der
       Fernprozedur lag unbearbeitet im Briefkasten: der Absender hing
       (Office-4.2c-Setup, WM_WININICHANGE an PROGMAN bei "Setup
       aktualisiert Ihr System", vom Nutzer gemeldet, 21.12.2026) */
    hold = !p->incall;
    if (!px_send(t, GQ_PROC, off)) {
        p->ssp = off;
        return 0;
    }
    p->inproc++;
    i = px_wait(t, off, hold);
    p->inproc--;
    if (i) {              /* aufgegeben: Rahmen bleibt belegt -
                                           eine spaete Antwort trifft ihn */
        glogn("GN: Kunde antwortet nicht, Vertreter ", t);
        return 0;
    }
    r = f->res;
    if (n && dir)
        fmemcpy((void FAR *)lp, MKFP(p->ssel, d), n);
    p->ssp = off;
    return r;
}

/* Alle Rueckrufe aus dem Kern laufen hier durch */
long __cdecl call16(void FAR *fn, WORD ds, WORD nw, WORD *w)
{
    if (SELOF(fn) == GN_PROCSEL)
        return px_proc(OFFOF(fn), nw, w);
    if ((SELOF(fn) & 7) != 7) {                 /* kein Selektor der LDT mit
                                                   RPL 3: das RETF in call16a
                                                   braeche die ganze GUI mit
                                                   #GP ab - lieber melden (mit
                                                   GUITRACE die Spur) und 0 */
        extern char fbuf[264];
        static const char __based(__segname("_CODE")) dg[] = "call16 Zeiger ";
        WORD i;
        for (i = 0; i < sizeof(dg); i++) fbuf[i] = dg[i];
        glogn(fbuf, SELOF(fn));
        glogn(fbuf, OFFOF(fn));
        tr_dump(fbuf);
        return 0;
    }
    return call16a(fn, ds_of_code(SELOF(fn), ds), nw, w);
}

/* Rueckruf aus Dateien mit Modell large: Argumente aus einem fernen Feld
   (call16a nimmt sie aus DGROUP) */
long call16f(void FAR *fn, WORD ds, WORD nw, const WORD FAR *w)
{
    static WORD cw[16];
    WORD i;
    if (nw > 16)
        nw = 16;
    for (i = 0; i < nw; i++)
        cw[i] = w[i];
    return call16(fn, ds, nw, cw);
}

/* ---- Verbindung ------------------------------------------------------- */
BYTE nm_note;                           /* Meldung faellig (main.c)       */
static void srv_nomem(void)
{
    nm_note = 1;
    grace_on = 0;                       /* es kommt keiner mehr           */
    fx_wait = 0;                        /* WinExec darf zurueck           */
}
static void px_connect(WORD sel)
{
    struct gnhdr FAR *h = MKFP(sel, 0);
    struct px FAR *p;
    WORD FAR *st;
    WORD inst, stk;
    int t;
    if (!px_sel || h->magic != GN_MAGIC || h->version != GN_VERSION) {
        seg_del(sel);
        return;
    }
    for (t = 0; t < NWT && wt[t].used; t++)
        ;
    fstrncpy(qn, h->queue, sizeof(qn));
    fmemset((void FAR *)&sq, 0, sizeof(sq));
    if (DosQueue(QUEUE_OPEN, &sq, qn)) {
        seg_del(sel);                           /* Kunde ist schon weg   */
        return;
    }
    stk = t == NWT ? 0 : seg_new(PX_STK);
    inst = stk ? seg_new(0) : 0;                /* 64 KB, lokale Halde  */
    if (!inst || !lh_init(inst, 16, 0xFFF0)) {
        /* absagen: ohne Antwort wartete das Programm fuer immer,
           unsichtbar und mit seinem ganzen Speicher (23.12.2026) */
        glog("GN: kein Platz fuer einen Kunden");
        srv_nomem();
        seg_del(stk);
        seg_del(inst);
        fmemset((void FAR *)&wq, 0, sizeof(wq));
        wq.hq = sq.hq;
        wq.request = GQ_QUIT;
        DosQueue(QUEUE_WRITE, &wq, 0);
        DosQueue(QUEUE_CLOSE, &sq, 0);
        seg_del(sel);
        return;
    }
    p = PX(t);
    fmemset((void FAR *)p, 0, sizeof(*p));
    p->used = 1;
    p->hq = sq.hq;
    p->pid = px_cpid;
    p->act = GetTickCount();
    p->ssel = sel;
    p->csel = h->csel;
    p->stk = stk;
    p->ssp = GN_SAREA;
    fmemset((void FAR *)&wt[t], 0, sizeof(wt[t]));
    wt[t].used = 1;
    cd_new(t);
    wt[t].poll = GetTickCount();
    fstrncpy(wt[t].name, h->name, 9);
    wt[t].hinst = inst;
    wt[t].show0 = fx_pshow;                     /* erstes Hauptfenster  */
    fx_pshow = 0;
    st = MKFP(stk, PX_STK - 12);
    st[0] = gui_ds; st[1] = 0; st[2] = 0; st[3] = 0;
    st[4] = OFFOF((void FAR *)px_entry);
    st[5] = SELOF((void FAR *)px_entry);
    wt[t].ss = stk;
    wt[t].sp = PX_STK - 12;
    wt[t].state = WT_RUN;
    h->ssel = sel;
    h->px = t;
    h->hinst = inst;
    h->ok = 1;
    grace_on = 0;
    if (w16_trace) {                    /* GUI.LOG nur mit GUITRACE      */
        glogs("Kunde verbunden: ", wt[t].name);
        glogn("  Vertreter ", t);
    }
    px_send(t, GQ_REPLY, 0);
}

/* Laeuft in einer anderen Sitzung schon eine Oberflaeche? Ihre Warte-
   schlange verschwindet mit dem Programm, auch nach einem Absturz */
int srv_up(void)
{
    fmemset((void FAR *)&sq, 0, sizeof(sq));
    return !DosQueue(QUEUE_OPEN, &sq, GN_QUEUE);
}

/* 0 = ok; darf nach einem Fehler noch einmal gerufen werden */
int srv_init(void)
{
    WORD rc;
    if (!px_sel)
        px_sel = seg_new(NWT * sizeof(struct px));
    if (!px_sel)
        return 1;
    fmemset(MKFP(px_sel, 0), 0, NWT * sizeof(struct px));
    fmemset((void FAR *)&sq, 0, sizeof(sq));
    sq.order = QUE_FIFO;
    if ((rc = DosQueue(QUEUE_CREATE, &sq, GN_QUEUE)) == 0)
        srv_hq = sq.hq;
    else                                /* Fehlercode mit ins Protokoll  */
        glogn("GN: Warteschlange \\QUEUES\\ATGUI nicht angelegt, Fehler (hex) ", rc);
    return NK_FAILED(rc);
}

/* ---- Start aus CMD (GQ_EXEC, 26.12.2026) ------------------------------ */
/* CMD kann Win16- und Win32-Programme nicht selbst laden und gibt sie der
   laufenden Oberflaeche. Hier nur merken - gestartet wird in der Haupt-
   schleife (task_run). Wartet schon einer, bekommt der naechste 1 = noch
   einmal versuchen */
BYTE ex_any;                            /* 1 = Programm, 2 = Bildschirm   */
static WORD ex_sel;
static DWORD __far dsp_want;            /* GQ_DISPLAY: Breite | Hoehe << 16 */
WORD API GnExecDir(LPCSTR cmd, WORD show, LPCSTR dir);
BOOL API OemToAnsi(LPCSTR o, LPSTR a);
static void ex_take(WORD sel)
{
    struct gnexec FAR *e = MKFP(sel, 0);
    if (e->magic == GN_MAGIC && e->version == GN_VERSION) {
        if (!(ex_any & 1)) {
            ex_sel = sel;
            ex_any |= 1;
            return;
        }
        e->res = 1;
    }
    seg_del(sel);
}
/* Fenster der VM hat eine neue Groesse: Farben bleiben, aus 16 Farben wird
   True Color (die Groessen gibt es nur in VESA-Modi) */
static void dsp_run(void)
{
    WORD w = (WORD)dsp_want, h = (WORD)(dsp_want >> 16), b = gdi_bpp();
    ex_any &= ~2;
    if (w != SCR_W || h != SCR_H)
        ChangeDisplay(b < 8 ? 32 : b, w, h);
}
void ex_run(void)
{
    struct gnexec FAR *e;
    WORD r, vorn = fapi_call(NKD_MOUSHOWPTR, MOU_ISFG, 0, 0);
    if ((ex_any & 2) && vorn)
        dsp_run();
    if (!(ex_any & 1))
        return;
    e = MKFP(ex_sel, 0);
    /* CMD in einer eigenen Sitzung: erst die GUI nach vorn - hinten hielte
       das Programm beim ersten Zeichnen an, und CMD wartete ewig */
    if (!vorn)
        fapi_call(NKD_VIOWIN, VW_FRONT, 0, 0);
    e->dir[sizeof(e->dir) - 1] = 0;
    e->cmd[sizeof(e->cmd) - 1] = 0;
    OemToAnsi(e->cmd, e->cmd);                  /* GnExecDir will beides  */
    OemToAnsi(e->dir, e->dir);                  /* in ANSI                */
    r = GnExecDir(e->cmd, 1, e->dir);           /* SW_SHOWNORMAL          */
    if (r < 32 && !vorn && !nm_note)            /* die Meldung von CMD    */
        nm_note = 4;                            /* saehe man nicht        */
    e->res = r > 1 ? r : 2;
    seg_del(ex_sel);
    ex_any &= ~1;
}

/* einen gelesenen Eintrag (sq) verteilen */
BYTE srv_act;                           /* Kunde hat eben gerufen (main.c) */
static void srv_route(void)
{
    int t;
    WORD c;
    struct px FAR *p;
    c = sq.request & 0xFF;
    t = sq.request >> 8;
    srv_act = 2;
    if (c == GQ_CONNECT) {
        px_cpid = sq.pid;               /* sq wird in px_connect neu belegt */
        px_connect((WORD)(sq.data >> 16));
        return;
    }
    if (c == GQ_EXEC) {                 /* CMD: kein Kunde                */
        ex_take((WORD)(sq.data >> 16));
        return;
    }
    if (c == GQ_DISPLAY) {              /* gleich in der Hauptschleife    */
        dsp_want = sq.data;
        ex_any |= 2;
        return;
    }
    if (c == GQ_NOMEM) {                /* noch kein Vertreter            */
        srv_nomem();
        return;
    }
    if (t >= NWT || !(p = PX(t))->used)
        return;
    if (c == GQ_VIDEO) {
        gv_show(t, (WORD)sq.data);
        return;
    }
    if (c == GQ_BYE) {
        if ((WORD)sq.data) {
            static const char __far k_by[] = "GN: Programm bricht ab, Fehler (hex) ";
            glogfn(k_by, (WORD)sq.data);
        }
        px_kill(t);
        return;
    }
    if ((BYTE)((p->mh + 1) % NMB) == p->mt) {
        glog("GN: Briefkasten voll");
        return;
    }
    p->mb[p->mh][0] = c;
    p->mb[p->mh][1] = (WORD)sq.data;
    p->mb[p->mh][2] = (WORD)(sq.data >> 16);
    p->mh = (BYTE)((p->mh + 1) % NMB);
}

/* Hauptschleife: Eintraege verteilen, Kunden pruefen */
void srv_poll(void)
{
    int t;
    if (srv_hq == 0xFFFF)
        return;
    for (;;) {
        fmemset((void FAR *)&sq, 0, sizeof(sq));
        sq.hq = srv_hq;
        if (DosQueue(QUEUE_READ, &sq, 0))
            break;
        srv_route();
    }
    if (++alive_cnt >= 100) {                   /* etwa jede Sekunde    */
        alive_cnt = 0;
        for (t = 0; t < NWT; t++)
            if (wt[t].used && PX(t)->used) {
                fmemset((void FAR *)&sq, 0, sizeof(sq));
                sq.hq = PX(t)->hq;
                if (NK_FAILED(DosQueue(QUEUE_QUERY, &sq, 0)))
                    px_kill(t);
            }
    }
}

/* Statt DosSleep(10) in der Hauptschleife: auf die Schlange warten - ein
   Aufruf eines Kunden weckt sofort (sonst kostete jeder Umlauf bis 10 ms).
   ran: im Umlauf lief ein Programm - dann nicht warten, nur andere
   Prozesse vorlassen; ein Programm, das neben der Arbeit PeekMessage ruft,
   stand sonst je Aufruf 5 ms (22.12.2026). Einmal je Sekunde doch, fuer
   Prozesse mit niedrigerem Vorrang (bis B23 alle 180 ms: jeder sechste
   Tastendruck in Word dauerte 10 ms laenger). Den Platten-Cache schreibt
   der Kernel schon beim Nachsehen ohne Warten (idle_write). */
void srv_idle(int ran)
{
    static WORD last;
    WORD now;
    if (ran) {
        now = (WORD)DosQTicks();
        if ((WORD)(now - last) >= 100) {
            last = now;
            ran = 0;
        }
    }
    if (srv_hq == 0xFFFF) {
        if (ran)
            DosYield();
        else
            DosSleep(10);
        return;
    }
    fmemset((void FAR *)&sq, 0, sizeof(sq));
    sq.hq = srv_hq;
    sq.ms = ran ? 0 : 10;
    if (!DosQueue(QUEUE_READ, &sq, 0))
        srv_route();
    else if (ran)
        DosYield();
}

/* Gestartetes FX-Programm hat noch nicht angeklopft (10 s) */
int srv_pending(void)
{
    return grace_on && (short)(grace_end - (WORD)DosQTicks()) > 0;
}

/* ---- eigene Aufrufe (nur fuer Kunden) ---------------------------------- */
/* Modaler Dialog aus einer Vorlage im gemeinsamen Segment: der Kern will
   sie als Griff (Segment ab 0) */
short API GnDialogBox(WORD hinst, const BYTE FAR *tpl, WORD len, HWND owner,
                      DWORD proc, DWORD param)
{
    WORD s;
    short r;
    if (!len || !(s = seg_new(len)))
        return -1;
    fmemcpy(MKFP(s, 0), tpl, len);
    r = DialogBoxIndirectParam(hinst, s, owner, proc, param);
    seg_del(s);
    return r;
}

/* Text eines Fensters ab off, hoechstens n Byte (Editor: WM_GETTEXT gibt
   nur alles auf einmal, das passt nicht durch das gemeinsame Segment)
   -> Byte kopiert */
WORD API GnGetText(HWND h, WORD off, LPSTR buf, WORD n)
{
    WORD len = (WORD)SendMessage(h, 0x000E, 0, 0), s, k;   /* GETTEXTLENGTH */
    if (off >= len || !n || !(s = seg_new(len + 1)))
        return 0;
    SendMessage(h, 0x000D, len + 1, (DWORD)MKFP(s, 0));     /* GETTEXT */
    k = len - off < n ? len - off : n;
    fmemcpy(buf, MKFP(s, off), k);
    seg_del(s);
    return k;
}

/* ---- Task-Manager (TASKMGR.EXE, 09.12.2026) ------------------------- */
/* Task i der Oberflaeche -> 1 und *g, 0 hinter dem letzten Platz */
WORD API GnTaskInfo(WORD i, struct gtask FAR *g)
{
    short k;
    if (i >= NWT)
        return 0;
    fmemset(g, 0, sizeof(*g));
    if (!wt[i].used || wt[i].state == WT_DEAD)
        return 1;
    g->used = 1;
    g->kind = px_is(i) ? GT_FX : GT_WIN16;
    g->pid = px_is(i) ? PX(i)->pid : 0xFFFF;
    g->hung = (BYTE)user_task_hung(i);
    fstrncpy(g->name, wt[i].name, 9);
    for (k = 0; k < ww_top; k++) {        /* erstes sichtbares Hauptfenster */
        struct wnd FAR *w = &ww[k];
        if (w->used && w->visible && w->task == (int)i &&
            !(w->style & 0x40000000UL) && !w->owner) {     /* WS_CHILD */
            g->main = HW(k);
            fstrncpy(g->title, w_text(w), sizeof(g->title));
            break;
        }
    }
    return 1;
}

/* Task i beenden: hart = 0 schliesst das Hauptfenster (WM_CLOSE),
   sonst sofort (Win16: wie TerminateApp; FX-Programme beendet der
   Task-Manager selbst ueber DosProc, der Vertreter faellt dann weg) */
WORD API GnEndTask(WORD i, WORD hart)
{
    struct gtask g;
    if (!GnTaskInfo(i, (struct gtask FAR *)&g) || !g.used)
        return 0;
    if (!hart) {
        if (!g.main)
            return 0;
        PostMessage(g.main, 0x0010, 0, 0);      /* WM_CLOSE */
        return 1;
    }
    if (g.kind == GT_FX) {
        DosProc(PROC_KILL, g.pid, 0);
        px_kill(i);
        return 1;
    }
    TerminateApp(i + 1, 0);
    return 1;
}

/* ---- FX-Programme starten --------------------------------------------- */
static char fx_path[FAPI_PATHLEN];
static BYTE fx_buf[64];
static unsigned long fx_pos;

/* -> -1 keine Datei, 0 Win16 (NE), 1 FX, 2 FX fuer die Oberflaeche,
   3 DOS (.COM, .BAT, MZ ohne NE/FX) - so bekommt der Win16-Lader nur
   NE-Dateien (vorher stand beim Start der DOS-Box "Laden abgebrochen:
   ...COMMAND.COM" im GUI.LOG) */
BYTE fx_pe;                             /* fx_kind: Datei ist ein PE; 2 = Text-
                                           programm fuer Win32, dessen DOS-Teil
                                           nur eine Meldung ist (dahinter waere
                                           kein DOS-Extender Platz)      */
/* ELF (FAPI32, 7.x), h offen, Kopf in fx_buf: 2 = mit Fenstern (Abschnitt mit
   "ATS1", 1; wie kernel/progkind.c), sonst 1 */
static int elf_kind(WORD h)
{
    unsigned long at = *(unsigned long *)(fx_buf + 32);
    WORD n = *(WORD *)(fx_buf + 48);
    if (*(WORD *)(fx_buf + 46) != 40 || n > 64)
        return 1;
    for (; n; n--, at += 40) {
        fx_pos = at + 16;
        if (NK_FAILED(DosSeek(h, &fx_pos)) || DosRead(h, fx_buf, 4) != 4)
            break;
        fx_pos = *(unsigned long *)fx_buf;
        if (fx_pos && !NK_FAILED(DosSeek(h, &fx_pos)) && DosRead(h, fx_buf, 8) == 8 &&
            *(unsigned long *)fx_buf == 0x31535441UL && *(unsigned long *)(fx_buf + 4) == 1)
            return 2;
    }
    return 1;
}
int fx_kind(LPCSTR path)
{
    WORD h, n;
    int k = 3;                                  /* DOS (.COM/.BAT/MZ)   */
    fx_pe = 0;
    fstrncpy(fx_path, path, sizeof(fx_path));
    for (n = 0; fx_path[n]; n++)                /* ANSI -> OEM (FAPI)   */
        fx_path[n] = ansi2oem((BYTE)fx_path[n]);
    h = DosOpen(fx_path);
    if (NK_FAILED(h))
        return -1;
    n = DosRead(h, fx_buf, 64);
    if (n == 64 && *(unsigned long *)fx_buf == 0x464C457FUL)
        k = elf_kind(h);
    if (n == 64 && fx_buf[0] == 'M' && fx_buf[1] == 'Z') {
        fx_pos = *(unsigned long *)(fx_buf + 0x3C);
        if (!NK_FAILED(DosSeek(h, &fx_pos)) && DosRead(h, fx_buf, 16) == 16) {
            if (fx_buf[0] == 'C' && fx_buf[1] == 'H')
                k = (*(WORD *)(fx_buf + 14) & FX_FLAG_GUI) ? 2 : 1;
            else if (fx_buf[0] == 'N' && fx_buf[1] == 'E')
                /* Win16 - Zielsystem 1 (OS/2) und 5 (Borlands DPMI-
                   Programme) sind Textprogramme: ueber CONHOST, der
                   Kernel trennt sie (ne_dos in neload.c)              */
                k = DosRead(h, fx_buf, 48) == 48 &&
                    (fx_buf[0x26] == 1 || fx_buf[0x26] == 5) ? 3 : 0;
            else if (fx_buf[0] == 'P' && fx_buf[1] == 'E' && !fx_buf[2] &&
                     DosRead(h, fx_buf, 64) == 64 && DosRead(h, fx_buf, 16) == 16) {
                if (*(WORD *)(fx_buf + 12) == 2)
                    k = 0, fx_pe = 1;           /* Win32 (PE), Oberflaeche */
                else if (*(WORD *)(fx_buf + 12) == 3 && fx_pos <= 0x200)
                    fx_pe = 2;
            }
        }
    }
    DosClose(h);
    return k;
}

static char fx_cmd[FAPI_ARGLEN + FAPI_PATHLEN];
/* FX-Programm der Oberflaeche losgeloest, andere FX- und DOS-Programme
   (.EXE, .COM, .BAT) in eigener Sitzung. -> 0 gestartet, sonst
   EXEC_ERR_* (1..5) */
int fx_start(LPCSTR path, LPCSTR args)
{
    int k = fx_kind(path);
    WORD n, a;
    if (k < 0)
        return EXEC_ERR_NOTFOUND;               /* keine Datei          */
    n = fstrlen(path);
    if (n >= FAPI_PATHLEN - 2)
        return EXEC_ERR_NOTFOUND;
    for (a = 0; path[a] && path[a] != ' '; a++)
        ;
    a = path[a] == ' ';                         /* Leerzeichen: "..."   */
    fx_cmd[0] = '"';
    fmemcpy(fx_cmd + a, path, n);
    n += a;
    if (a)
        fx_cmd[n++] = '"';
    a = fstrlen(args);
    if (a > FAPI_ARGLEN - 2)
        a = FAPI_ARGLEN - 2;
    if (a) {
        fx_cmd[n++] = ' ';
        fmemcpy(fx_cmd + n, args, a);
        n += a;
    }
    fx_cmd[n] = 0;
    fx_pshow = fx_show;                         /* nur fuer diesen Start */
    fx_show = 0;
    for (a = 0; a < n; a++)                     /* WinExec kommt ANSI   */
        fx_cmd[a] = ansi2oem((BYTE)fx_cmd[a]);
    if (k != 2) {           /* Text-/DOS-Programm: im Fenster ueber CONHOST
                               (6.6), ohne CONHOST in eigener Sitzung   */
        static char ch[] = "C:\\DOS\\CONHOST.EXE ";
        WORD l = sizeof(ch) - 1;
        ch[0] = gui_drive();
        ch[l - 1] = 0;
        if (fx_kind(ch) == 2 && n + l < sizeof(fx_cmd)) {
            fmemmove(fx_cmd + l, fx_cmd, n + 1);
            fmemcpy(fx_cmd, ch, l);
            fx_cmd[l - 1] = ' ';
            k = 2;
        }
        ch[l - 1] = ' ';
    }
    a = DosExecPgm(fx_cmd, k == 2 ? EXEC_DETACH : EXEC_ASYNC);
    if (a)                              /* EXEC_ERR_* (1..5) oder NK_ERROR */
        return a <= EXEC_ERR_DLL ? a : 2;   /* (GUI.EXE meldet NOMEM eigens) */
    if (k == 2) {
        grace_on = 1;
        grace_end = (WORD)DosQTicks() + 1000;
    }
    if (w16_trace)
        glogs("FX gestartet: ", fx_cmd);
    return 0;
}

/* print.c (Spooler, Drucken Stufe 3b): Programm losgeloest starten,
   cmd in OEM -> 0 = gestartet */
WORD fx_detach(LPCSTR cmd)
{
    fstrncpy(fx_cmd, cmd, sizeof(fx_cmd));
    return DosExecPgm(fx_cmd, EXEC_DETACH);     /* 0 = gestartet, sonst  */
}                                               /* EXEC_ERR_* (1..5)     */

/* ---- ExitWindowsExec: nach dem Ende der Oberflaeche ---------------- */
/* Windows 3.1 beendet sich, laesst ein DOS-Programm laufen (SETUP
   ersetzt damit Dateien, die Windows offen haelt) und startet danach
   wieder. Hier: Befehl im Segment ewx_sel (ANSI), synchron in dieser
   Sitzung, danach GUI.EXE ohne Argumente (Shell) - wie WIN nach dem
   Neustart, nicht das Programm des ersten Aufrufs. */
WORD ewx_sel;
WORD ewx_run(void)
{
    LPSTR s = MKFP(ewx_sel, 0);
    WORD n = 0;
    if (srv_hq != 0xFFFF) {                     /* der neue GUI-Server  */
        sq.hq = srv_hq;                         /* braucht die Schlange */
        DosQueue(QUEUE_CLOSE, &sq, 0);
        srv_hq = 0xFFFF;
    }
    while (s[n] && n < sizeof(fx_cmd) - 1) {
        fx_cmd[n] = ansi2oem((BYTE)s[n]);
        n++;
    }
    fx_cmd[n] = 0;
    glogs("ExitWindowsExec: ", fx_cmd);
    if (DosExecPgm(fx_cmd, EXEC_SYNC))          /* EXEC_ERR_* (1..5)     */
        glog("ExitWindowsExec: Programm nicht gestartet");
    fstrncpy(fx_cmd, "C:\\DOS\\GUI.EXE", sizeof(fx_cmd));
    fx_cmd[0] = gui_drive();
    /* tritt an unsere Stelle; kehrt nur mit Fehler zurueck - oder ein
       Kernel ohne EXEC_REPLACE hat synchron gestartet (dann 0) */
    if (DosExecPgm(fx_cmd, EXEC_REPLACE))
        return 2;
    return DosQChildRC();
}
