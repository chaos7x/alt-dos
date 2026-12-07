/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - TOOLHELP.DLL nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"; Aufrufe aus dlls/kernel/toolhelp.spec von
 * Wine-20020228, X11-Lizenz, nur nachgelesen; Code eigen).
 *
 * Die "globale Halde" ist hier die LDT der GUI: GlobalFirst/Next laufen
 * ueber alle belegten Eintraege (LAR), Basis und Grenze kommen ueber
 * FAPI_SEGCTL SEG_GETDESC. Die lokale Halde eines Autodata ist die von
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

WORD API GlobalHandleToSel(WORD h) { return h ? (h | 7) : 0; }

/* Besitzer (Modul) eines Selektors: Segment eines Moduls oder Autodata */
static WORD owner_of(WORD sel, WORD FAR *type)
{
    short m;
    WORD s;
    *type = GT_DATA;
    for (m = 0; m < NMOD; m++) {
        if (!wm[m].used || !wm[m].seg_sel)
            continue;
        if ((wm[m].seg_sel | 7) == sel) {
            *type = GT_MODULE;
            return m + 1;
        }
        for (s = 0; s < wm[m].nseg; s++)
            if ((wm[m].seg[s].sel | 7) == sel) {
                *type = s + 1 == wm[m].autodata ? GT_DGROUP :
                        (lar_t(sel) & 0x0800) ? GT_CODE : GT_DATA;
                return m + 1;
            }
    }
    for (m = 0; m < NWT; m++)
        if (wt[m].used && (wt[m].psp | 7) == sel) {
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
    if (!FAPI_FAILED(fapi_sel(FAPI_SEGCTL, SELOF((void FAR *)&sd), SEG_GETDESC,
                              sel, OFFOF((void FAR *)&sd)))) {
        e->addr = sd.base;
        e->bsize = sd.limit + 1;
    }
    e->lock = 0;
    e->plock = 0;
    e->flags = 0;
    e->heap = 0;
    e->data = 0;
    e->owner = owner_of(sel, (WORD FAR *)&e->type);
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
    if (!fill(e, h | 7))
        return 0;
    e->next = (h >> 3) + 1;
    return 1;
}
BOOL API GlobalEntryModule(struct gentry FAR *e, WORD hmod, WORD seg)
{
    if (!e || hmod < 1 || hmod > NMOD || !wm[hmod - 1].used ||
        seg < 1 || seg > wm[hmod - 1].nseg)
        return 0;
    return GlobalEntryHandle(e, wm[hmod - 1].seg[seg - 1].sel);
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
            e->h = m + 1;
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
            return mfill(e, m) ? m + 1 : 0;
    return 0;
}
WORD API ModuleFindHandle(struct mentry FAR *e, WORD h)
{
    if (!e || h < 1 || h > NMOD || !wm[h - 1].used)
        return 0;
    return mfill(e, h - 1) ? h : 0;
}

/* ---- Tasks ---- */
struct tentry {
    DWORD size;
    WORD  h, parent, inst, mod, ss, sp, stop, smin, sbot, events, queue;
    char  name[10];
    WORD  psp, next;
};
static BOOL tfill(struct tentry FAR *e, WORD t)
{
    for (; t < NWT; t++)
        if (wt[t].used && wt[t].state != WT_DEAD) {
            e->h = t + 1;
            e->parent = 0;
            e->inst = wt[t].hinst;
            e->mod = wt[t].hmod;
            e->ss = wt[t].ss;
            e->sp = wt[t].sp;
            e->stop = 0;
            e->smin = 0;
            e->sbot = 0;
            e->events = wt[t].qh != wt[t].qt;
            e->queue = t + 1;
            fstrncpy(e->name, wt[t].name, sizeof(e->name));
            e->psp = 0x100;
            e->next = t + 1;
            return 1;
        }
    return 0;
}
BOOL API TaskFirst(struct tentry FAR *e) { return e && tfill(e, 0); }
BOOL API TaskNext(struct tentry FAR *e) { return e && tfill(e, e->next); }

/* Stapelablauf gibt es nicht (keine BP-Ketten ueber Tasks) */
BOOL API StackTraceFirst(BYTE FAR *e, WORD t) { (void)e; (void)t; return 0; }
BOOL API StackTraceCSIPFirst(BYTE FAR *e, WORD ss, WORD cs, WORD ip, WORD bp)
{ (void)e; (void)ss; (void)cs; (void)ip; (void)bp; return 0; }
BOOL API StackTraceNext(BYTE FAR *e) { (void)e; return 0; }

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

/* Meldungen (NotifyRegister) und Ausnahme-Haken: angenommen, gemeldet
   wird nichts */
BOOL API NotifyRegister(WORD t, DWORD cb, WORD fl) { (void)t; (void)cb; (void)fl; return 1; }
BOOL API NotifyUnRegister(WORD t) { (void)t; return 1; }
BOOL API InterruptRegister(WORD t, DWORD cb) { (void)t; (void)cb; return 1; }
BOOL API InterruptUnRegister(WORD t) { (void)t; return 1; }

/* TerminateApp: Task beenden (0 = die eigene) */
void API TerminateApp(WORD h, WORD fl)
{
    int t = h ? h - 1 : cur_task;
    (void)fl;
    if (t < 0 || t >= NWT || !wt[t].used)
        return;
    if (t == cur_task)
        task_exit(t, 0xFF);
    wt[t].quitcode = 0xFF;
    wt[t].state = WT_DEAD;
}

/* MemoryRead/MemoryWrite: ueber Selektor und Stelle (32 Bit) */
static DWORD mcopy(WORD sel, DWORD off, BYTE FAR *buf, DWORD n, BYTE wr)
{
    DWORD lim, i;
    if (!buf || !(lar_t(sel) & 0x8000))
        return 0;
    lim = (DWORD)lsl_(sel) + 1;
    if (off >= lim)
        return 0;
    if (n > lim - off)
        n = lim - off;
    for (i = 0; i < n; i++) {
        BYTE FAR *p = MKFP(sel, (WORD)(off + i));
        if (wr)
            *p = buf[i];
        else
            buf[i] = *p;
    }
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
