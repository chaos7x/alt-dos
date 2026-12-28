/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.5 (5.6: zurueckportiert, KTEXT3) - gemeinsame Segmente wie OS/2 1.x (KTEXT5, FAPI_SHRSEG 69h,
 * docs/FAPI-IPC.md Stufe 3): DosAllocShrSeg/DosGetShrSeg (\SHAREMEM\name)
 * und DosGiveSeg.
 *
 * Der Speicher kommt wie bei DosAllocSeg; jeder Task hat einen eigenen
 * LDT-Eintrag darauf (die LDTs sind je Task, die Selektoren also
 * verschieden). Die Eintraege tragen D_ALIAS: seg_free gibt dann nur den
 * Eintrag frei und meldet es hier (shr_unref), der letzte Verweis gibt den
 * Speicher zurueck; seg_compact/seg_out lassen Alias-Eintraege in Ruhe
 * (sonst stimmten die Deskriptoren der anderen nicht mehr).
 *
 * Laeuft mit Kernelsperre wie DosAllocSeg (die Speicherverwaltung steht
 * noch darunter, docs/BIGLOCK.md).
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "k2.h"                         /* KTEXT3: Hilfen ueber Thunks    */

#define NSHR    32

extern int current;
unsigned __far kf_seg_alloc(int t, unsigned size);              /* kernel.c */
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit);
void __far kf_shr_memfree(unsigned pg, unsigned units);
int __far ipc_name(unsigned usel, unsigned off, char *nm, const char __far *pre, unsigned pl);

struct kshr {
    unsigned char used, rsv;
    unsigned      refs;                 /* LDT-Eintraege darauf           */
    unsigned      pg;                   /* erste Einheit (256 Byte, 5.x)  */
    unsigned      units, limit;
    char          name[FAPI_PATHLEN];   /* "" = ohne Namen (nur GIVE)     */
};

unsigned __far kf_mem_get(unsigned n);                          /* kernel.c */
unsigned __far kf_mem_get_hi(unsigned n);
unsigned __far kf_seg_free(int t, unsigned sel);
void __far kf_klock_enter(void);
void __far kf_klock_leave(void);

/* Tabelle des Kernels fuer einen FAPI-Aufruf beim ersten Bedarf anlegen
   (genullt), Selektor nach *slot -> Selektor, 0 = nichts frei. kseg_alloc
   allein schafft keinen Platz: bei vollem Speicher bekam das erste
   Programm mit gemeinsamem Segment keine Tabelle und endete ohne Fenster
   und ohne Meldung (NOTEPAD auf main, 23.12.2026). Kann schlafen: nur aus
   Aufrufen, und was der Aufrufer vorher in statischen Puffern oder
   Tabellen gefunden hat, gilt danach nicht mehr */
unsigned __far kseg_tab(unsigned *slot, unsigned long bytes)
{
    unsigned p, n = (unsigned)((bytes + MEM_UNIT - 1) >> 8);
    if (*slot || (*slot = kseg_alloc(bytes)) != 0)
        return *slot;
    kf_klock_enter();
    if ((p = kf_mem_get(n)) != 0) {
        mem_free(p, n);
        if (!*slot)                     /* derweil von einem anderen?    */
            *slot = kseg_alloc(bytes);
    }
    kf_klock_leave();
    return *slot;
}

static unsigned shr_sel;                /* Tabelle, 0 = noch keine        */
static char sh_name[FAPI_PATHLEN];

#define S(i)    ((struct kshr __far *)MK_FP(shr_sel, (i) * sizeof(struct kshr)))

static unsigned sel_pg(int t, unsigned sel)    /* -> erste Einheit       */
{
    struct desc __far *d = LDT(t, sel >> 3);
    return (d->base_lo >> 8) | ((unsigned)d->base_hi << 8);
}
#define PG_LIN(u)   ((unsigned long)(u) << 8)

/* MEM: Einheiten aller gemeinsamen Segmente */
unsigned long __far shr_pages(void)
{
    unsigned long n = 0;
    int i;
    for (i = 0; shr_sel && i < NSHR; i++)
        if (S(i)->used)
            n += S(i)->units;
    return n;
}

static int by_pg(unsigned pg)
{
    int i;
    for (i = 0; shr_sel && i < NSHR; i++)
        if (S(i)->used && S(i)->pg == pg)
            return i;
    return -1;
}

static int by_name(const char *nm)
{
    struct kshr __far *k;
    unsigned j;
    int i;

    for (i = 0; shr_sel && i < NSHR; i++) {
        k = S(i);
        if (!k->used || !k->name[0])
            continue;
        for (j = 0; nm[j] && nm[j] == k->name[j]; j++)
            ;
        if (!nm[j] && !k->name[j])
            return i;
    }
    return -1;
}

/* Segment des Aufrufers: gemeinsamer Eintrag? -> Platz, -1 */
static int own_seg(unsigned sel)
{
    unsigned idx = sel >> 3;
    struct desc __far *d;

    if (!(sel & 4) || idx < 2 || idx >= LDTN(current))
        return -1;
    d = LDT(current, idx);
    if (!(d->access & 0x80) || !(d->rsv & D_ALIAS))
        return -1;
    return by_pg(sel_pg(current, sel));
}

/* seg_free (kernel.c) hat einen Alias-Eintrag freigegeben, der auf Seite
   pg zeigte: war es ein gemeinsames Segment, Verweis abziehen */
void __far shr_unref(unsigned pg)
{
    struct kshr __far *k;
    int i = by_pg(pg);

    if (i < 0)
        return;
    k = S(i);
    if (--k->refs)
        return;
    k->used = 0;
    kf_shr_memfree(k->pg, k->units);
}

/* rbox.c raeumt den Speicher unter 640 KB (rb_vacate): Platz i ->
   erste Einheit und Groesse (0 = frei), nach dem Umzug neue Einheit
   eintragen (die Alias-Eintraege legt rbox.c selbst um) */
unsigned __far shr_at(unsigned i, unsigned *units)
{
    if (i >= NSHR)
        return 0xFFFFU;                 /* hinter dem letzten (memmap.c) */
    if (!shr_sel || !S(i)->used)
        return 0;
    *units = S(i)->units;
    return S(i)->pg;
}

/* MEM /D (memmap.c): Name ohne \SHAREMEM\, 0 = keiner */
const char __far * __far shr_name(unsigned i)
{
    if (!shr_sel || i >= NSHR || !S(i)->used || !S(i)->name[0])
        return 0;
    return S(i)->name + 10;
}

void __far shr_moved(unsigned i, unsigned pg)
{
    S(i)->pg = pg;
}

/* LDT von Task t verdoppeln (512 -> ... -> 8192, wie main): Alle Win16-
   Programme laufen in GUI.EXE; Word 6, Excel 5, PowerPoint 4 und Access 2
   brauchen zusammen ueber 2.000 Eintraege, alle anderen Programme kommen
   mit der kleinen aus. Der Selektor bleibt, nur Fenster und LDT-Deskriptor
   zeigen auf den neuen Block. Speicher moeglichst ueber 1 MB (unten will
   die DOS-Box hin). Kann auslagern, also schlafen.
   0 = gewachsen, 1 = kein Platz */
static void ldt_set_to(int t, unsigned u, unsigned n)
{
    unsigned f = irq_off();
    set_desc(LDTW_IDX(t), (unsigned long)u << 8, (unsigned)(n * 8UL - 1), ACC_KDATA);
    set_desc(LDT_IDX(t), (unsigned long)u << 8, (unsigned)(n * 8UL - 1), ACC_LDT);
    LDTN(t) = n;
    if (t == current)
        ldt_load(LDT_SEL(t));           /* LDTR haelt die alte Basis     */
    irq_restore(f);
}

int __far kf_ldt_grow(int t)
{
    unsigned on = LDTN(t), nn = on * 2, u, old = ldt_u[t];

    if (on >= NLDT_TOP || !(u = kf_mem_get_hi(LDT_UN(nn))))
        return 1;
    if (LDTN(t) != on) {                /* derweil gewachsen             */
        mem_free(u, LDT_UN(nn));
        return 0;
    }
    scratch_map((unsigned long)u << 8, (unsigned)(nn * 8UL - 1));
    zero_seg(SCRATCH, nn * 4);
    far_copy(SCRATCH, 0, LDTW(t), 0, on * 8);
    ldt_u[t] = u;
    ldt_set_to(t, u, nn);
    if (old)
        mem_free(old, LDT_UN(on));
    return 0;
}

/* Taskende: zurueck auf den kleinen Platz. Eintrag 0/1 bleiben gueltig */
void __far kf_ldt_small(int t)
{
    unsigned u = ldt_u[t], on = LDTN(t), b = ldt_base + LDT_UN(nldt) * t;

    if (!u)
        return;
    scratch_map((unsigned long)b << 8, nldt * 8 - 1);
    far_copy(SCRATCH, 0, LDTW(t), 0, nldt * 8);
    ldt_set_to(t, b, nldt);
    ldt_u[t] = 0;
    mem_free(u, LDT_UN(on));
}

/* FAPI_SHRSEG: a1 = SHRSEG_*, a2/a3 siehe fapi_abi.h */
unsigned __far shr_fapi(unsigned usel, unsigned a1, unsigned a2, unsigned a3)
{
    static const char pre[] = "\\SHAREMEM\\";
    struct kshr __far *k;
    unsigned sel, j;
    int i;

    switch (a1) {
    case SHRSEG_ALLOC:                  /* a2 = Groesse, a3 = Name oder 0 */
        /* erst der Speicher (kann auslagern, also schlafen), dann Name
           und Platz: sonst bekamen zwei Programme denselben Platz */
        if (!kseg_tab(&shr_sel, (unsigned long)NSHR * sizeof(struct kshr)))
            return FAPI_ERR_FULL;
        sel = kf_seg_alloc(current, a2);
        if (sel == FAPI_ERROR)
            return FAPI_ERR_FULL;
        sh_name[0] = 0;                 /* ab hier kein Schlafpunkt mehr  */
        j = 0;
        if (a3) {
            if (ipc_name(usel, a3, sh_name, pre, 10))
                j = FAPI_ERROR;
            else if (by_name(sh_name) >= 0)
                j = FAPI_ERR_EXIST;
        }
        for (i = 0; i < NSHR && S(i)->used; i++)
            ;
        if (!j && i == NSHR)
            j = FAPI_ERR_FULL;
        if (j) {
            kf_seg_free(current, sel);
            return j;
        }
        k = S(i);
        LDT(current, sel >> 3)->rsv |= D_ALIAS;
        k->used = 1;
        k->refs = 1;
        k->pg = sel_pg(current, sel);
        k->units = a2 ? (a2 >> 8) + ((a2 & 0xFF) != 0) : 256;
        k->limit = a2 ? a2 - 1 : 0xFFFF;
        for (j = 0; (k->name[j] = sh_name[j]) != 0; j++)
            ;
        return sel;

    case SHRSEG_GET:                    /* a3 = Name                      */
        if (ipc_name(usel, a3, sh_name, pre, 10) || (i = by_name(sh_name)) < 0)
            return FAPI_ERROR;
        k = S(i);
        sel = kf_seg_alias(current, PG_LIN(k->pg), k->limit);
        if (sel == FAPI_ERROR)
            return FAPI_ERR_FULL;
        k->refs++;
        return sel;

    case SHRSEG_GIVE:                   /* a2 = Selektor, a3 = Task       */
        if ((i = own_seg(a2)) < 0 || a3 >= NTASK ||
            task[a3].state == T_FREE)
            return FAPI_ERROR;
        k = S(i);
        sel = kf_seg_alias((int)a3, PG_LIN(k->pg), k->limit);
        if (sel == FAPI_ERROR)
            return FAPI_ERR_FULL;
        k->refs++;
        return sel;
    }
    return FAPI_ERROR;
}


/* ---- Kopien offener Dateien (DosDupHandle) ----------------------------- */
int __far kf_of_alloc(void);                                   /* kernel.c */

/* neues Handle, gleicher Inhalt (eigener Eintrag, eigene Stelle) */
unsigned __far of_dup(int k)
{
    int n = kf_of_alloc();
    if (n < 0)
        return FAPI_ERROR;
    if (files[k].kind == OF_CON) {          /* Konsole: eigener Eintrag  */
        files[n].kind = OF_CON;
        return n + HBASE;
    }
    far_copy(FP_SEG(files), FP_OFF(&files[n].f), FP_SEG(files), FP_OFF(&files[k].f),
             sizeof(struct ifs_file) + 4 + IFS_PATHLEN);
    files[n].werr = files[k].werr;
    files[n].kind = files[k].kind;
    if (files[k].kind == OF_FILE)
        files[k].pipe = 1;                  /* Merker fuer of_sync       */
    files[n].pipe = files[k].pipe;
    return n + HBASE;
}

/* Pipe, benannte Pipe oder Socket k wird geschlossen: gibt es noch eine Kopie
   (DosDup) desselben Endes? -> ihr Eintrag, 0 = nein. Ohne das war die Pipe
   zu, sobald eines der beiden Handles schloss (27.12.2026) */
int __far of_twin(int k)
{
    struct ofile __far *o = &files[k], __far *p;
    unsigned n;
    for (n = 1; n < nfiles; n++) {
        p = &files[n];
        if (n != (unsigned)k && p->refs && p->kind == o->kind && p->pipe == o->pipe &&
            ((o->kind != OF_SOCK && o->kind != OF_NPIPE) || p->f.first == o->f.first))
            return n;
    }
    return 0;
}

/* Kopien derselben Datei sehen Groesse und Belegung sofort. Sonst schrieb
   eine Kopie mit der alten Groesse weiter: DosNewSize fuellte vorhandene
   Daten mit Nullen, und beim Schliessen stand die alte Laenge im
   Verzeichnis (Word 6 mit Excel-Tabelle ueber die OLE-2-DLLs von
   Microsoft: Tabelle nach dem Speichern leer, 24.12.2026) */
void __far of_sync(int k)
{
    struct ofile __far *o = &files[k], __far *p;
    unsigned n, i;
    if (o->kind != OF_FILE || !o->pipe)
        return;
    for (n = 1; n < nfiles; n++) {
        p = &files[n];
        if (n == (unsigned)k || !p->refs || p->kind != OF_FILE || !p->pipe || p->f.drive != o->f.drive)
            continue;
        for (i = 0; o->path[i] && p->path[i] == o->path[i]; i++)
            ;
        if (p->path[i] == o->path[i])
            far_copy(FP_SEG(files), FP_OFF(&p->f), FP_SEG(files), FP_OFF(&o->f), sizeof(struct ifs_file));
    }
}
