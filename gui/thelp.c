/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - TOOLHELP.DLL nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"; Aufrufe aus dlls/kernel/toolhelp.spec von
 * Wine-20020228, X11-Lizenz, nur nachgelesen; Code eigen).
 *
 * Die "globale Halde" ist hier die LDT der GUI: GlobalFirst/Next laufen
 * ueber alle belegten Eintraege (LAR), Basis und Grenze kommen ueber
 * NK_SEGCTL SEG_GETDESC. Die lokale Halde eines Autodata ist die von
 * krnl.c (Kopf bei DS:6, Bloecke mit Laengenwort, Bit 0 = belegt).
 * Module und Tasks sind die Tabellen wm[] und wt[] der GUI.
 */
#include "gui.h"

DWORD API GetTickCount(void);
DWORD API GetFreeSpace(WORD fl);
unsigned lsl_(unsigned sel);
#pragma aux lsl_ = 0x0F 0x03 0xC3 __parm [__bx] __value [__ax];
#pragma aux lar_t = 0x0F 0x02 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
unsigned lar_t(unsigned sel);

#define LDT_MAX 8192                    /* Eintraege, die wir ablaufen   */

static struct fapi_segdesc sd;

/* GLOBALENTRY */
struct gentry {
    DWORD size, addr, bsize;
    WORD  h, lock, plock, flags, heap, owner, type, data;
    DWORD next, nalt;
};
#define GLOBAL_ALL  0
#define GLOBAL_LRU  1
#define GLOBAL_FREE 2
#define GT_UNKNOWN  0
#define GT_DGROUP   1
#define GT_DATA     2
#define GT_CODE     3
#define GT_TASK     4
#define GT_MODULE   6

/* Modul-Handle: Selektor der Moduldatenbank, wie unter Windows. Der Debugger
   von Delphi 1.0 liest dort die Zahl der Segmente (27.12.2026) */
WORD API GlobalHandleToSel(WORD h)
{
    if (IS_HMOD(h) && wm[h - HM1].used)
        return w16_pmdb(h - HM1);
    return h ? (h | 7) : 0;
}

/* Besitzer (Modul) eines Selektors: Segment eines Moduls oder Autodata.
   ow_seg: Nummer des Segments (GLOBALENTRY.wData), 0 = keines */
static WORD __far ow_seg;
static WORD owner_of(WORD sel, WORD FAR *type)
{
    short m;
    WORD s;
    *type = GT_DATA;
    ow_seg = 0;
    for (m = 0; m < NMOD; m++) {
        if (!wm[m].used || !wm[m].seg_sel)
            continue;
        if ((wm[m].seg_sel | 7) == sel || (wm[m].pmdb | 7) == sel) {
            *type = GT_MODULE;
            return m + HM1;
        }
        for (s = 0; s < wm[m].nseg; s++)
            if ((wm[m].seg[s].sel | 7) == sel) {
                *type = s + 1 == wm[m].autodata ? GT_DGROUP :
                        (lar_t(sel) & 0x0800) ? GT_CODE : GT_DATA;
                ow_seg = s + 1;
                return m + HM1;
            }
    }
    for (m = 0; m < NWT; m++)
        if (wt[m].used && ((wt[m].psp | 7) == sel || (tdb_sel[m] | 7) == sel)) {
            *type = GT_TASK;
            return wt[m].hmod;
        }
    return 0;
}

static BOOL fill(struct gentry FAR *e, WORD sel)
{
    WORD a = lar_t(sel);
    if (!(a & 0x8000) || !(a & 0x1000))         /* da, Code/Daten        */
        return 0;
    e->h = sel;
    e->bsize = (DWORD)lsl_(sel) + 1;
    e->addr = 0;
    if (!NK_FAILED(fapi_sel(NK_SEGCTL, SELOF((void FAR *)&sd), SEG_GETDESC,
                              sel, OFFOF((void FAR *)&sd)))) {
        e->addr = sd.base;
        e->bsize = sd.limit + 1;
    }
    e->lock = 0;
    e->plock = 0;
    e->flags = 0;
    e->heap = 0;
    e->owner = owner_of(sel, (WORD FAR *)&e->type);
    e->data = ow_seg;
    if (e->type == GT_DGROUP && *(WORD FAR *)MKFP(sel, 6) &&
        e->bsize > 16)
        e->heap = 1;
    e->nalt = 0;
    return 1;
}

static BOOL walk(struct gentry FAR *e, WORD from)
{
    WORD i;
    for (i = from; i < LDT_MAX; i++)
        if (fill(e, (WORD)(i << 3 | 7))) {
            e->next = i + 1;
            return 1;
        }
    return 0;
}

BOOL API GlobalFirst(struct gentry FAR *e, WORD flags)
{
    if (!e || e->size < sizeof(*e))
        return 0;
    if (flags == GLOBAL_FREE)                   /* freie Bloecke fuehrt der Kernel */
        return 0;
    return walk(e, 1);
}
BOOL API GlobalNext(struct gentry FAR *e, WORD flags)
{
    if (!e || e->size < sizeof(*e) || flags == GLOBAL_FREE)
        return 0;
    return walk(e, (WORD)e->next);
}
BOOL API GlobalEntryHandle(struct gentry FAR *e, WORD h)
{
    if (!e || e->size < sizeof(*e) || !h)
        return 0;
    if (IS_HMOD(h) && wm[h - HM1].used)         /* Moduldatenbank        */
        h = w16_pmdb(h - HM1);
    if (!h || !fill(e, h | 7))
        return 0;
    e->next = (h >> 3) + 1;
    return 1;
}
BOOL API GlobalEntryModule(struct gentry FAR *e, WORD hmod, WORD seg)
{
    if (!e || !IS_HMOD(hmod) || !wm[hmod - HM1].used ||
        seg < 1 || seg > wm[hmod - HM1].nseg)
        return 0;
    return GlobalEntryHandle(e, wm[hmod - HM1].seg[seg - 1].sel);
}

/* GLOBALINFO: Zahl der Eintraege */
BOOL API GlobalInfo(BYTE FAR *gi)
{
    WORD i, n = 0;
    if (!gi)
        return 0;
    for (i = 1; i < LDT_MAX; i++)
        if ((lar_t((WORD)(i << 3 | 7)) & 0x9000) == 0x9000)
            n++;
    ((WORD FAR *)(gi + 4))[0] = n;
    ((WORD FAR *)(gi + 4))[1] = 0;
    ((WORD FAR *)(gi + 4))[2] = 0;
    return 1;
}

/* ---- lokale Halde ---- */
struct lentry {
    DWORD size;
    WORD  h, addr, bsize, flags, lock, type, heap, htype, next;
};
#define LF_FIXED    1
#define LF_FREE     2

static WORD lh_head(WORD ds, WORD FAR *st, WORD FAR *en)
{
    WORD hs, lim;
    if (!ds || !(lar_t(ds | 7) & 0x8000))
        return 0;
    lim = lsl_(ds | 7);
    if (lim < 8)
        return 0;
    hs = *(WORD FAR *)MKFP(ds | 7, 6);
    if (!hs || hs > lim - 6)
        return 0;
    *st = *(WORD FAR *)MKFP(ds | 7, hs);
    *en = *(WORD FAR *)MKFP(ds | 7, hs + 2);
    return *st < *en && *en <= lim + 1u ? hs : 0;
}

static BOOL lfill(struct lentry FAR *e, WORD p, WORD en)
{
    WORD sz;
    if (p >= en)
        return 0;
    sz = *(WORD FAR *)MKFP(e->heap | 7, p);
    if ((sz & ~1u) == 0)
        return 0;
    e->addr = p + 2;
    e->h = p + 2;
    e->bsize = (sz & ~1u) - 2;
    e->flags = sz & 1 ? LF_FIXED : LF_FREE;
    e->lock = 0;
    e->type = 0;
    e->htype = 0;
    e->next = p + (sz & ~1u);
    return 1;
}

BOOL API LocalInfo(BYTE FAR *li, WORD ds)
{
    WORD st, en, p, sz, n = 0;
    if (!li || !lh_head(ds, (WORD FAR *)&st, (WORD FAR *)&en))
        return 0;
    for (p = st; p < en; p += sz) {
        sz = *(WORD FAR *)MKFP(ds | 7, p) & ~1u;
        if (!sz)
            break;
        n++;
    }
    *(WORD FAR *)(li + 4) = n;
    return 1;
}
BOOL API LocalFirst(struct lentry FAR *e, WORD ds)
{
    WORD st, en;
    if (!e || e->size < sizeof(*e) || !lh_head(ds, (WORD FAR *)&st, (WORD FAR *)&en))
        return 0;
    e->heap = ds;
    return lfill(e, st, en);
}
BOOL API LocalNext(struct lentry FAR *e)
{
    WORD st, en;
    if (!e || e->size < sizeof(*e) || !lh_head(e->heap, (WORD FAR *)&st, (WORD FAR *)&en))
        return 0;
    return lfill(e, e->next, en);
}

/* ---- Module ---- */
struct mentry {
    DWORD size;
    char  name[10];
    WORD  h, usage;
    char  path[256];
    WORD  next;
};
static BOOL mfill(struct mentry FAR *e, WORD m)
{
    for (; m < NMOD; m++)
        if (wm[m].used) {
            fstrncpy(e->name, wm[m].name, sizeof(e->name));
            fstrncpy(e->path, wm[m].path, sizeof(e->path));
            e->h = m + HM1;
            e->usage = wm[m].refs;
            e->next = m + 1;
            return 1;
        }
    return 0;
}
BOOL API ModuleFirst(struct mentry FAR *e)
{
    return e && e->size >= sizeof(*e) && mfill(e, 0);
}
BOOL API ModuleNext(struct mentry FAR *e)
{
    return e && e->size >= sizeof(*e) && mfill(e, e->next);
}
WORD API ModuleFindName(struct mentry FAR *e, LPCSTR name)
{
    WORD m;
    if (!e || !name)
        return 0;
    for (m = 0; m < NMOD; m++)
        if (wm[m].used && !fstricmp(wm[m].name, name))
            return mfill(e, m) ? m + HM1 : 0;
    return 0;
}
WORD API ModuleFindHandle(struct mentry FAR *e, WORD h)
{
    if (!e || !IS_HMOD(h) || !wm[h - HM1].used)
        return 0;
    return mfill(e, h - HM1) ? h : 0;
}

/* ---- Tasks ---- */
/* Elternteil je Task (TASKENTRY.hTaskParent): wer sie mit WinExec
   gestartet hat - liegt hier, DGROUP der GUI ist voll */
static BYTE tparent[NWT];
struct tentry {
    DWORD size;
    WORD  h, parent, inst, mod, ss, sp, stop, smin, sbot, events, queue;
    char  name[10];
    WORD  psp, next;
};
static BOOL tfill(struct tentry FAR *e, WORD t)
{
    for (; t < NWT; t++)
        if (wt[t].used && wt[t].state != WT_DEAD && !wt_main[t]) {
            e->h = th_out(t + 1);
            e->parent = th_out(tparent[t]);
            e->inst = wt[t].hinst;
            e->mod = wt[t].hmod;
            e->ss = wt[t].ss;
            e->sp = wt[t].sp;
            e->stop = 0;
            e->smin = 0;
            e->sbot = 0;
            e->events = wt[t].qh != wt[t].qt;
            e->queue = e->h;
            fstrncpy(e->name, wt[t].name, sizeof(e->name));
            e->psp = 0x100;
            e->next = t + 1;
            return 1;
        }
    return 0;
}
/* Fensterklassen; hInst ist das Modul, das sie angemeldet hat (bei
   Klassen des Systems 0) */
struct centry { DWORD size; WORD hinst; char name[256]; WORD next; };
WORD API GetExePtr(WORD h);
static BOOL cfill(struct centry FAR *e, WORD i)
{
    WORD h;
    int r;
    for (; (r = cls_info(i, e->name, &h)) >= 0; i++)
        if (r) {
            e->hinst = h ? GetExePtr(h) : 0;
            e->next = i + 1;
            return 1;
        }
    return 0;
}
BOOL API ClassFirst(struct centry FAR *e)
{
    return e && e->size == sizeof(*e) && cfill(e, 0);
}
BOOL API ClassNext(struct centry FAR *e)
{
    return e && e->size == sizeof(*e) && cfill(e, e->next);
}

BOOL API TaskFirst(struct tentry FAR *e) { return e && tfill(e, 0); }
BOOL API TaskNext(struct tentry FAR *e) { return e && tfill(e, e->next); }

/* Stapelablauf (STACKTRACEENTRY), gemessen unter Windows 3.11 (R_KRNL
   TOOLHELP.Stapel): die erste Stelle immer, auch ohne Rahmen; danach die
   BP-Kette aufwaerts bis BP = 0. Bit 0 im gesicherten BP (inc bp) wird nur
   abgeschnitten, fern gilt, wenn ueber IP ein Codeselektor liegt. wFlags
   setzt erst StackTraceNext. Fuer eine wartende Task gibt es weiter
   nichts: ihr Stapel endet im Code der Oberflaeche. */
struct kette {
    DWORD size;
    WORD  task, ss, bp, cs, ip, mod, seg, flags;
};
static void sk_cs(struct kette FAR *e, WORD cs, WORD ip)
{
    WORD ty;
    e->cs = cs;
    e->ip = ip;
    e->mod = owner_of(cs | 7, (WORD FAR *)&ty);
    e->seg = ow_seg;
}
BOOL API StackTraceFirst(BYTE FAR *e, WORD t) { (void)e; (void)t; return 0; }
BOOL API StackTraceCSIPFirst(struct kette FAR *e, WORD ss, WORD cs, WORD ip, WORD bp)
{
    if (!e || e->size < sizeof(*e))
        return 0;
    e->task = th_out((WORD)(cur_task + 1));
    e->ss = ss;
    e->bp = bp;
    sk_cs(e, cs, ip);
    return 1;
}
BOOL API StackTraceNext(struct kette FAR *e)
{
    WORD FAR *f;
    WORD lim, bp;
    if (!e || e->size < sizeof(*e) || !e->bp || !(lar_t(e->ss) & 0x8000))
        return 0;
    lim = lsl_(e->ss);
    if (lim < 5 || e->bp > lim - 5)
        return 0;
    f = MKFP(e->ss, e->bp);
    bp = f[0] & ~1u;
    if (bp <= e->bp)
        return 0;
    if ((lar_t(f[2]) & 0x9800) == 0x9800 && f[1] <= lsl_(f[2])) {
        e->flags = 0;                           /* FRAME_FAR             */
        sk_cs(e, f[2], f[1]);
    } else {
        e->flags = 1;                           /* FRAME_NEAR            */
        sk_cs(e, e->cs, f[1]);
    }
    e->bp = bp;
    return 1;
}

/* SYSHEAPINFO: freier Anteil von USER/GDI */
BOOL API SystemHeapInfo(BYTE FAR *si)
{
    if (!si)
        return 0;
    ((WORD FAR *)(si + 4))[0] = 90;
    ((WORD FAR *)(si + 4))[1] = 90;
    ((WORD FAR *)(si + 4))[2] = gui_ds;
    ((WORD FAR *)(si + 4))[3] = gui_ds;
    return 1;
}

/* MEMMANINFO (Seiten zu 4 KB) */
BOOL API MemManInfo(BYTE FAR *mi)
{
    DWORD fr = GetFreeSpace(0), FAR *d;
    if (!mi)
        return 0;
    d = (DWORD FAR *)(mi + 4);
    d[0] = fr;                                  /* groesster freier Block */
    d[1] = fr >> 12;
    d[2] = fr >> 12;
    d[3] = 0x40000000UL >> 12;                  /* Programmbereich 1 GB  */
    d[4] = fr >> 12;
    d[5] = fr >> 12;
    d[6] = fr >> 12;
    d[7] = fr >> 12;
    d[8] = 0;
    *(WORD FAR *)(mi + 40) = 4096;
    return 1;
}

/* Meldungen (NotifyRegister): BOOL FAR PASCAL f(WORD id, DWORD daten)
   je angemeldeter Task, gerufen im Zusammenhang der Task, die sie
   ausloest (wie TOOLHELP.DLL). Gemeldet werden Start und Ende einer
   Task und Freigabe eines Moduls - das Setup von Access 2.0 (msacahbb.dll,
   SyncEXECallout) startet WRKGADM mit WinExec und wartet auf
   NFY_EXITTASK; ohne Meldung blieb es stehen. */
#define NFY_EXITTASK  5
#define NFY_DELMODULE 6
#define NNFY 8
static struct { WORD task; DWORD cb; } nfy[NNFY];
static BYTE __far nfy_in[NWT + 1];      /* je Task: der Rueckruf kann
                                           umschalten (TaskSwitch)       */

BOOL API NotifyRegister(WORD t, DWORD cb, WORD fl)
{
    short i, f = -1;
    (void)fl;
    if (!(t = th_in(t)))
        t = cur_task + 1;
    if (!cb || !t)
        return 0;
    for (i = 0; i < NNFY; i++) {
        if (nfy[i].task == t)
            return 0;                   /* wie Windows: einmal je Task   */
        if (!nfy[i].task && f < 0)
            f = i;
    }
    if (f < 0)
        return 0;
    nfy[f].task = t;
    nfy[f].cb = cb;
    return 1;
}

BOOL API NotifyUnRegister(WORD t)
{
    short i;
    if (!(t = th_in(t)))
        t = cur_task + 1;
    for (i = 0; i < NNFY; i++)
        if (nfy[i].task == t) {
            nfy[i].task = 0;
            return 1;
        }
    return 0;
}

/* Meldung an alle Angemeldeten (krnl.c task_exit, w16ldr.c w16_free) */
void th_notify(WORD id, DWORD d)
{
    static WORD w[3];
    short i;
    int me = cur_task + 1;
    if (nfy_in[me])                     /* keine Meldung in der Meldung  */
        return;
    nfy_in[me] = 1;
    for (i = 0; i < NNFY; i++) {
        WORD t = nfy[i].task;
        if (!t || t > NWT || !wt[t - 1].used) {
            nfy[i].task = 0;
            continue;
        }
        w[0] = id; w[1] = HIWORD(d); w[2] = LOWORD(d);
        call16f((void FAR *)nfy[i].cb, wt[t - 1].hinst, 3, w);
    }
    nfy_in[me] = 0;
}

/* Segment s des Moduls m ist geladen (NFY_LOADSEG): ein Debugger setzt
   dann seine Haltepunkte darin - vorher ueberschriebe das Nachladen sie */
void th_loadseg(int m, int s)
{
    static struct { DWORD size; WORD sel, nr, art, inst; LPCSTR name; } __far ls;
    struct w16mod FAR *w = &wm[m];
    short i;
    for (i = 0; i < NNFY && !nfy[i].task; i++)
        ;
    if (i == NNFY)
        return;
    ls.size = 16;
    ls.sel = w->seg[s].sel;
    ls.nr = s + 1;                      /* ab 1 (Windows 3.11, R_KRNL TOOLHELP.Folge) */
    ls.art = w->seg[s].flags & 1;
    ls.inst = ls.art ? 1 : 0;
    ls.name = w->name;
    th_notify(1, (DWORD)(void FAR *)&ls);
}

/* TaskGetCSIP, TaskSetCSIP, TaskSwitch: eine wartende Task an anderer
   Stelle weiterlaufen lassen (der Debugger in Borland C++ 4.52 schaltet so
   aus seinem Rueckruf im angehaltenen Programm zu sich um). Die Task
   bekommt dafuer auf ihrem gesicherten Stapel einen zweiten Rahmen von tsw
   mit der neuen Adresse; "die alte Stelle" ist der Schluss von tsw: wer
   dorthin springt, nimmt den Rahmen darunter und macht weiter, wo die Task
   stand. th_halt: hat zu dieser Task umgeschaltet und steht, bis jemand
   zurueckschaltet - sonst liefe das angehaltene Programm gleich weiter. */
extern void __far __cdecl tsw_zur(void);
extern BYTE __far th_halt[NWT];         /* main.c                        */
void th_wake(WORD t)
{
    if (t && t <= NWT && th_halt[t - 1]) {
        th_halt[t - 1] = 0;
        wt[t - 1].waiting = 0;
    }
}
static struct wtask *th_other(WORD t)
{
    t = th_in(t);
    if (!t || t > NWT || !wt[t - 1].used || (int)t - 1 == cur_task ||
        wt[t - 1].state == WT_DEAD)
        return 0;
    return &wt[t - 1];
}
DWORD API TaskGetCSIP(WORD t)
{
    return th_other(t) ? (DWORD)(void FAR *)tsw_zur : 0;
}
DWORD API TaskSetCSIP(WORD t, WORD cs, WORD ip)
{
    struct wtask *q = th_other(t);
    WORD FAR *s;
    if (!q)
        return 0;
    if (cs == SELOF((void FAR *)tsw_zur))       /* alte Stelle: gilt schon */
        return (DWORD)(void FAR *)tsw_zur;
    q->sp -= 12;
    s = MKFP(q->ss, q->sp);
    s[0] = ds_of_code(cs, q->hinst);            /* DS DI SI BP, IP CS    */
    s[1] = s[2] = 0;
    s[3] = s[9];                                /* BP wie dort           */
    s[4] = ip;
    s[5] = cs;
    return (DWORD)(void FAR *)tsw_zur;
}
BOOL API TaskSwitch(WORD t, DWORD csip)
{
    int me = cur_task;
    struct wtask *q = th_other(t);
    if (!q || me < 0)
        return 0;
    TaskSetCSIP(t, HIWORD(csip), LOWORD(csip));
    q->waiting = 0;
    th_wake(task_nr(t));
    th_halt[me] = (BYTE)task_nr(t);
    do {
        wt[me].waiting = 1;             /* keine Rechenzeit im Halt      */
        task_yield_to_main();
    } while (th_halt[me]);
    wt[me].waiting = 0;
    return 1;
}

/* InterruptRegister: Rueckruf je Task bei Haltepunkt (INT 3) und
   Einzelschritt (INT 1) aus 16-Bit-Code, fuer Debugger (eingebaut in
   Borland C++ 4.52). Aufgerufen wird er in gcrt.asm (_int_entry .dbg) auf
   dem Stapel des Programms. Schutzverletzungen meldet das hier nicht: die
   beenden das Programm (gui_xcpt). */
#define NIRCB 4                         /* wie gcrt.asm                  */
extern DWORD ir_cb[NIRCB];
static WORD __far ir_task[NIRCB];
BOOL API InterruptUnRegister(WORD t)
{
    short i;
    if (!(t = th_in(t)))
        t = cur_task + 1;
    for (i = 0; i < NIRCB; i++)
        if (ir_cb[i] && ir_task[i] == t) {
            ir_cb[i] = 0;
            return 1;
        }
    return 0;
}
BOOL API InterruptRegister(WORD t, DWORD cb)
{
    short i;
    if (!(t = th_in(t)))
        t = cur_task + 1;
    if (!cb || !t)
        return 0;
    for (i = 0; i < NIRCB; i++)
        if (ir_cb[i] && ir_task[i] == t)
            return 0;                   /* wie Windows: einmal je Task   */
    for (i = 0; i < NIRCB; i++)
        if (!ir_cb[i]) {
            ir_task[i] = t;
            ir_cb[i] = cb;
            return 1;
        }
    return 0;
}

/* Codesegment frei (w16_free): Rueckrufe darin vergessen */
void th_drop_sel(WORD sel)
{
    short i;
    for (i = 0; i < NNFY; i++)
        if (nfy[i].task && (HIWORD(nfy[i].cb) | 7) == (sel | 7))
            nfy[i].task = 0;
    for (i = 0; i < NIRCB; i++)
        if (ir_cb[i] && (HIWORD(ir_cb[i]) | 7) == (sel | 7))
            ir_cb[i] = 0;
}

void th_set_parent(int t, int p) { tparent[t] = (BYTE)(p + 1); }
WORD th_parent(int t) { return tparent[t]; }

/* Task + 1 (NWT + 1 = keine Task, s. GetCurrentTask) -> HTASK: Selektor
   eines Abbilds der Task-Tabelle (TDB) von Windows 3.1; Abstaende auf
   Windows 3.11 gemessen (R_KRNL "Tdb"), Zeiger auf Schlange und Eltern nach
   Wine. COMPOBJ.DLL aus OLE 2.02 liest darin, sobald zwei Programme sie
   benutzen (Visual Basic 4.0: REGOCX16 im Setup). Kleine Zahlen als Handle
   gehen nicht: 1 bis 3 sind Nullselektoren, und die CPU macht daraus bei
   jeder Rueckkehr aus dem Kernel 0 (nur Bochs zeigte das, QEMU liest dann
   ab Adresse 0) */
WORD th_out(WORD n)
{
    WORD FAR *d;
    WORD t = n - 1, i;
    if (!n || t > NWT || (t < NWT && !wt[t].used))
        return 0;
    if (!tdb_sel[t] && (tdb_sel[t] = seg_new(0x200)) == 0)
        return n;
    d = MKFP(tdb_sel[t], 0);
    d[0xFA / 2] = 0x4454;                       /* "TD"                   */
    if (t == NWT)
        return tdb_sel[t];
    for (i = t + 1; i < NWT && !(wt[i].used && tdb_sel[i]); i++)
        ;
    d[0] = i < NWT ? tdb_sel[i] : 0;            /* naechste Task          */
    d[0x02 / 2] = wt[t].sp;
    d[0x04 / 2] = wt[t].ss;
    d[0x62 / 2] = wt[t].dta_o;
    d[0x64 / 2] = wt[t].dta_s;
    if (d[0x60 / 2] == wt[t].psp && d[0x1C / 2] == wt[t].hinst && d[0x1E / 2] == wt[t].hmod)
        return tdb_sel[t];                      /* dieselbe Task          */
    d[0x1A / 2] = wt[t].hmod ? wm[wt[t].hmod - HM1].expver : 0x30A;
    d[0x1C / 2] = wt[t].hinst;
    d[0x1E / 2] = wt[t].hmod;
    d[0x20 / 2] = tdb_sel[t];                   /* Schlange = Task        */
    d[0x22 / 2] = tparent[t] && tparent[t] <= NWT ? tdb_sel[tparent[t] - 1] : 0;
    d[0x60 / 2] = wt[t].psp;
    fmemset(d + 0xF2 / 2, 0, 8);
    for (i = 0; i < 8 && wt[t].name[i]; i++)
        ((char FAR *)d)[0xF2 + i] = wt[t].name[i];
    if (wt[t].psp)
        fmemcpy(d + 0x100 / 2, MKFP(wt[t].psp, 0), 0x100);
    return tdb_sel[t];
}
WORD API GetWindowTask(HWND h) { return th_out(win_task(h)); }

/* Task weg: ihre Anmeldung auch */
void th_drop_task(int t)
{
    short i;
    tparent[t] = 0;
    nfy_in[t + 1] = 0;
    for (i = 0; i < NNFY; i++)
        if (nfy[i].task == t + 1)
            nfy[i].task = 0;
    InterruptUnRegister(t + 1);
    for (i = 0; i < NWT; i++)           /* der Debugger endet: weiter     */
        if (i == t || th_halt[i] == (BYTE)(t + 1))
            th_wake(i + 1);
}

/* TerminateApp: Task beenden (0 = die eigene) */
void API TerminateApp(WORD h, WORD fl)
{
    int t = h ? th_in(h) - 1 : cur_task;
    (void)fl;
    if (t < 0 || t >= NWT || !wt[t].used)
        return;
    if (t == cur_task || PROG(t) == own_task())
        task_exit(t, 0xFF);
    wt[t].quitcode = 0xFF;
    task_mark(t);
}

/* MemoryRead/MemoryWrite: ueber Selektor und Stelle (32 Bit) */
static DWORD mcopy(WORD sel, DWORD off, BYTE FAR *buf, DWORD n, BYTE wr)
{
    DWORD lim, i;
    WORD code;
    if (IS_HMOD(sel) && wm[sel - HM1].used)     /* Moduldatenbank lesen  */
        sel = w16_pmdb(sel - HM1);
    if (!buf || !(lar_t(sel) & 0x8000))
        return 0;
    lim = (DWORD)lsl_(sel) + 1;
    if (off >= lim)
        return 0;
    if (n > lim - off)
        n = lim - off;
    code = wr && (lar_t(sel) & 0x0800);         /* Haltepunkt im Code:   */
    if (code) {                                 /* solange Datensegment, */
        WORD ty;                                /* nie Code der GUI      */
        if (!owner_of(sel | 7, (WORD FAR *)&ty))
            return 0;
        fapi_call(NK_SEGCTL, SEG_TODATA, sel, 0);
    }
    for (i = 0; i < n; i++) {
        BYTE FAR *p = MKFP(sel, (WORD)(off + i));
        if (wr)
            *p = buf[i];
        else
            buf[i] = *p;
    }
    if (code)
        fapi_call(NK_SEGCTL, SEG_TOCODE, sel, 0);
    return n;
}
DWORD API MemoryRead(WORD sel, DWORD off, BYTE FAR *buf, DWORD n)
{ return mcopy(sel, off, buf, n, 0); }
DWORD API MemoryWrite(WORD sel, DWORD off, BYTE FAR *buf, DWORD n)
{ return mcopy(sel, off, buf, n, 1); }

/* TIMERINFO: ms seit dem Start, ms in dieser VM */
BOOL API TimerCount(DWORD FAR *ti)
{
    if (!ti)
        return 0;
    ti[1] = ti[2] = GetTickCount();
    return 1;
}
