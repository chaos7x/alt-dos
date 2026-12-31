/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.5 - gemeinsame Segmente wie OS/2 1.x (KTEXT5, FAPI_SHRSEG 69h,
 * docs/FAPI-IPC.md Stufe 3): DosAllocShrSeg/DosGetShrSeg (\SHAREMEM\name)
 * und DosGiveSeg.
 *
 * Der Speicher kommt wie bei DosAllocSeg; jeder Task hat einen eigenen
 * LDT-Eintrag darauf (die LDTs sind je Task, die Selektoren also
 * verschieden). Die Eintraege tragen D_ALIAS: seg_free gibt dann nur den
 * Eintrag frei und meldet es hier (shr_unref), der letzte Verweis gibt den
 * Speicher zurueck. Der Speicher liegt am Stueck ueber dem Kernel-Alias
 * (nicht im Programmbereich von segpg.c) und wird nicht ausgelagert.
 *
 * Laeuft mit Kernelsperre wie DosAllocSeg (die Speicherverwaltung steht
 * noch darunter, docs/BIGLOCK.md).
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "ipctab.h"
#include "task.h"
#include "k2.h"                         /* KTEXT5: Hilfen ueber Thunks    */


extern int current;
pg_t __far kf_mem_get(unsigned n);
unsigned __far kf_seg_alloc(int t, unsigned size);              /* kernel.c */
unsigned __far kf_seg_free(int t, unsigned sel);
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit);
void __far kf_shr_memfree(pg_t pg, unsigned units);
int __far ipc_name(unsigned usel, unsigned off, char *nm, const char __far *pre, unsigned pl);


unsigned shr_sel;                       /* Tabelle, 0 = noch keine        */
static char sh_name[FAPI_PATHLEN];

#define S(i)    KSHR(i)

static pg_t sel_pg(int t, unsigned sel)
{
    struct desc __far *d = LDT(t, sel >> 3);
    unsigned long b = d->base_lo | ((unsigned long)d->base_hi << 16) |
                      ((unsigned long)(d->rsv & 0xFF00) << 16);
    return (b - (k_alias ? KALIAS : 0)) >> 12;
}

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

static int by_pg(pg_t pg)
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

    for (i = 0; shr_sel && i < NSHRN; i++) {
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
void __far shr_unref(pg_t pg)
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
        if (!kseg_tab(&shr_sel, KSHR_SZ))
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
        /* mit Namen vorn, ohne lieber hinten (kein Platz fuer den Namen) */
        for (i = a3 ? 0 : NSHRN; i < NSHR && S(i)->used; i++)
            ;
        if (a3 ? i >= NSHRN : i == NSHR)
            j = j ? j : FAPI_ERR_FULL;
        if (j) {
            kf_seg_free(current, sel);
            return j;
        }
        k = S(i);
        LDT(current, sel >> 3)->rsv |= D_ALIAS;
        k->used = 1;
        k->refs = 1;
        k->pg = sel_pg(current, sel);
        k->units = a2 ? PAGES(a2) : 16;
        k->limit = a2 ? a2 - 1 : 0xFFFF;
        if (i < NSHRN)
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
            task[a3].state == T_FREE || task[a3].v86)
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


/* ---- LDT wachsen (05.12.2026; hier, weil das erste Codesegment voll ist) */
#define ACC_TSS     0x89                /* wie kernel.c */
#define ACC_LDT     0x82
static void ldt_ltr(unsigned sel);
#pragma aux ldt_ltr = "ltr ax" parm [ax] modify exact [];
static void ldt_lldt(unsigned sel);
#pragma aux ldt_lldt = "lldt ax" parm [ax] modify exact [];
/* ES/FS/GS neu laden: ihr Zwischenspeicher haelt sonst die alte Basis */
static void seg_reload(void);
#pragma aux seg_reload = "mov ax,es" "mov es,ax" "push fs" "pop fs" \
                         "push gs" "pop gs" modify exact [ax];

/* LDT des Prozesses p vergroessern (512 -> 2048 -> 7600, unter 3,5 MB
   erst 64 -> 512): Wie Windows 3.x laufen alle Win16-Programme in GUI.EXE - Excel hat
   mit seinen DLLs allein 462 Segmente; alle anderen Programme kommen mit
   512 aus. Der Taskbereich (TSS, LDT, Umgebung ...) zieht in einen
   groesseren Block um; laeuft p gerade, laden TR/LDTR die neue Basis.
   Der Kernel wird nie unterbrochen - dazwischen wechselt kein Task.
   0 = gewachsen (oder schon gross genug) */
int __far kf_ldt_grow(int p)
{
    unsigned on = LDTN(p), nn, onp, nnp;
    pg_t u, old;

    if (on >= NLDT_MAX || task[p].v86 || !td_pg[p])
        return 1;
    nn = on < 512 ? 512 : on < 2048 ? 2048 : NLDT_MAX;
    onp = (unsigned)(((unsigned long)gdt[TD_IDX(p)].limit + 1) >> 12);
    nnp = PAGES((unsigned long)TD_LDT + nn * 8);
    if (!(u = kf_mem_get(nnp)))
        return 1;
    if (LDTN(p) != on || !td_pg[p]) {           /* derweil gewachsen     */
        mem_free(u, nnp);
        return 0;
    }
    old = td_pg[p];
    scratch_map(PG_LIN(u), (nnp << 12) - 1);
    zero_seg(SCRATCH, nnp << 11);
    far_copy(SCRATCH, 0, TD_SEL(p), 0, onp << 12);
    td_pg[p] = u;
    set_desc(TD_IDX(p), PG_LIN(u), (nnp << 12) - 1, ACC_KDATA);
    set_desc(TSS_IDX(p), PG_LIN(u) + TD_TSS, sizeof(struct tss386) - 1, ACC_TSS);
    set_desc(LDT_IDX(p), PG_LIN(u) + TD_LDT, nn * 8 - 1, ACC_LDT);
    LDTN(p) = nn;
    if (current == p)
        ldt_ltr(TSS_SEL(p));                    /* frei -> belegt, neue Basis */
    if (current >= 0 && PR(current) == p)
        ldt_lldt(LDT_SEL(p));
    seg_reload();
    mem_free(old, onp);
    return 0;
}

/* LDT von t auf mindestens n Eintraege (NE-Lader: Segmente ab 2) */
int __far kf_ldt_need(int t, unsigned n)
{
    while (LDTN(t) < n)
        if (kf_ldt_grow(PR(t)))
            return 0;
    return 1;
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

/* ---- Offene Handles an Kinder vererben (6.8, wie OS/2 1.x) --------------
   Der Besitzer merkt je Handle vor, ob Kinder es erben (DUP_INHERIT, bei
   FAPI-Programmen aus). Das Kind bekommt keine Kopie, sondern einen
   weiteren Verweis auf denselben Eintrag: gleiche Nummer, gemeinsame
   Stelle in der Datei, eine Pipe endet erst mit dem letzten Verweis. */
void __far kf_of_release(int k);                               /* kernel.c */

typedef char hbits_chk[(0xFFFFu / sizeof(struct ofile)) <= NHBITS * 8 ? 1 : -1];

/* Hat Prozess t den Eintrag k geerbt? */
int __far hnd_got(int t, unsigned k)
{
    return THGOT(t)[k >> 3] >> (k & 7) & 1;
}

/* Eintrag k des laufenden Programms: Kinder erben ihn (on) oder nicht */
void __far hnd_mark(unsigned k, int on)
{
    unsigned char __far *p = THINH(PR(current)) + (k >> 3);
    unsigned char b = (unsigned char)(1 << (k & 7));
    *p = (unsigned char)(on ? *p | b : *p & ~b);
}

/* Das laufende Programm schliesst Eintrag k (den Verweis nimmt der Aufrufer) */
void __far hnd_drop(unsigned k)
{
    hnd_mark(k, 0);
    if (hnd_got(PR(current), k))
        THGOT(PR(current))[k >> 3] &= (unsigned char)~(1 << (k & 7));
    else
        files[k].owner = -1;
}

/* Neues Programm t: Handles von from uebernehmen (< 0: keine) */
void __far hnd_inherit(int t, int from)
{
    unsigned k;
    unsigned char b;
    for (k = 0; k < NHBITS; k++)
        THINH(t)[k] = THGOT(t)[k] = 0;
    if (from < 0)
        return;
    from = PR(from);
    for (k = 0; k < nfiles; k++) {
        b = (unsigned char)(1 << (k & 7));
        if (!(THINH(from)[k >> 3] & b) || !files[k].refs)
            continue;
        files[k].refs++;
        THINH(t)[k >> 3] |= b;
        THGOT(t)[k >> 3] |= b;
    }
}

/* Programm t endet: geerbte Verweise zurueckgeben */
void __far hnd_end(int t)
{
    unsigned k;
    for (k = 0; k < nfiles; k++)
        if (hnd_got(t, k)) {
            THGOT(t)[k >> 3] &= (unsigned char)~(1 << (k & 7));
            kf_of_release((int)k);
        }
}
