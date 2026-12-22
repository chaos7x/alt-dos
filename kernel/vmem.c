/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - auslagerbarer Speicher der DOS-Boxen: Zusage fuer XMS und
 * EMS, Speicherdienste der Box-Module (KTEXT5, vorher zum Teil in v86.c)
 *
 * XMS (v86.c) und EMS (VEMS.SYS) sehen neben dem freien RAM auch die
 * freien Plaetze der Auslagerungsdatei (vm_room) und bekommen ihren
 * Speicher nur zugesagt (vm_res: Eintraege mit PTE_LAZY wie bei DPMI
 * 0501h) - die Seite holt swap_pf bzw. swap_need beim ersten Zugriff, bei
 * Mangel gehen andere hinaus. Ohne Auslagerungsdatei bleibt es beim
 * sofortigen Belegen: dort liesse sich eine Zusage nicht einloesen, wenn
 * inzwischen jemand anderes den Speicher genommen hat.
 *
 * EMS: die logischen Seiten liegen im Modulbereich der Box (VM_LP, 32 MB
 * knapp unter 1 GB linear, ohne PTE_U - auch ein DPMI-Programm kommt
 * nicht heran). Im Rahmen steht nur ein zweiter Eintrag auf dieselbe
 * Seite; solange er dort steht, ist sie festgehalten (P mit PTE_LAZY,
 * swap.c victim) - sonst zeigte der Rahmen nach dem Auslagern auf
 * fremden Speicher.
 */
#include "kern.h"
#include "../include/vdd.h"
#include "k2.h"                         /* KTEXT5, k2.h zuletzt           */

#define PTE_P   1UL                     /* wie v86.c, swap.c              */
#define PTE_W   2UL
#define PTE_U   4UL
#define PTE_A   0x20UL
#define PTE_BOX (PTE_P | PTE_W | PTE_U)
#define PTE_OWN 0x200UL

extern pg_t pd_box[NBOX];               /* v86.c                          */
extern unsigned long v86_pages;
extern unsigned sw_sel;                 /* swap.c: 0 = keine Datei        */
unsigned long __far kf_mem_avail_kb(void);
static unsigned long vm_cr3(void);
#pragma aux vm_cr3 = "mov eax,cr3" "mov edx,eax" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __dx];
static void vm_flush(void);
#pragma aux vm_flush = "mov eax,cr3" "mov cr3,eax" __modify [__ax];

static unsigned long rd32(unsigned sel, unsigned i)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    return p[0] | ((unsigned long)p[1] << 16);
}

static void wr32(unsigned sel, unsigned i, unsigned long v)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    p[0] = (unsigned)v;
    p[1] = (unsigned)(v >> 16);
}

static void vm_tlb(int t)               /* Tabelle der laufenden Box geaendert */
{
    if (vm_cr3() == PG_LIN(pd_box[t]))
        vm_flush();
}

/* genullte Seite: lo = unter 2 GB (Seitentabelle) -> 0 kein Speicher */
static pg_t vm_page(int lo)
{
    pg_t p = lo ? mem_alloc(1) : mem_alloc_hi(1);
    if (!p && swap_out(16))
        p = lo ? mem_alloc(1) : mem_alloc_hi(1);
    if (p) {
        v86_pages++;
        scratch_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH, 2048);
    }
    return p;
}

static void vm_drop(unsigned long e)    /* wie pte_drop (v86.c)           */
{
    if (e & PTE_P) {
        mem_free((pg_t)(e >> 12), 1);
        v86_pages--;
    } else if (e & PTE_SWP)
        swap_slot_free(e);
    else if (e & PTE_LAZY)
        lazy_pg--;
}

/* Fenster sel auf die Seitentabelle fuer lp; mk = fehlende anlegen -> 1 */
static int vm_tab(int t, unsigned long lp, unsigned sel, int mk)
{
    unsigned i = (unsigned)(lp >> 10);
    unsigned long pde;
    pg_t pt;
    for (;;) {
        if (sel == SCRATCH)
            scratch_map(PG_LIN(pd_box[t]), 4095);
        else
            scratch2_map(PG_LIN(pd_box[t]), 4095);
        pde = rd32(sel, i);
        if (pde & PTE_P)
            break;
        if (!mk || !(pt = vm_page(1)))
            return 0;
        scratch2_map(PG_LIN(pd_box[t]), 4095);
        wr32(SCRATCH2, i, PG_LIN(pt) | PTE_BOX | PTE_OWN);
    }
    if (sel == SCRATCH)
        scratch_map(pde & ~0xFFFUL, 4095);
    else
        scratch2_map(pde & ~0xFFFUL, 4095);
    return 1;
}

static unsigned long vm_get(int t, unsigned long lp)
{
    return vm_tab(t, lp, SCRATCH2, 0) ? rd32(SCRATCH2, (unsigned)lp & 0x3FF) : 0;
}

static int vm_put(int t, unsigned long lp, unsigned long e)
{
    if (!vm_tab(t, lp, SCRATCH2, e != 0))
        return e == 0;
    wr32(SCRATCH2, (unsigned)lp & 0x3FF, e);
    return 1;
}

/* Seiten, die noch zuzusagen sind: RAM und freie Plaetze der Auslagerungs-
   datei ohne das schon Zugesagte (lazy_in lagert bei Bedarf aus, wie die
   Zusagegrenze im Programmbereich, segpg.c sa_room). 16 Seiten bleiben
   fuer das System. DPMI, XMS und EMS fragen alle hier. */
unsigned long __far vm_room(void)
{
    unsigned long fr = kf_mem_avail_kb() >> 2, tk, uk;
    swap_info(&tk, &uk);
    if (tk > uk)
        fr += (tk - uk) >> 2;
    return fr > lazy_pg + 16 ? fr - lazy_pg - 16 : 0;
}

static void vm_unres(int t, unsigned long lp, unsigned n)
{
    while (n--) {
        vm_drop(vm_get(t, lp + n));
        vm_put(t, lp + n, 0);
    }
}

/* n Seiten ab lp der Box zusagen (fl = PTE_W/PTE_U) -> 1, 0 kein Speicher */
int __far vm_res(int t, unsigned long lp, unsigned n, unsigned long fl)
{
    unsigned i;
    pg_t p;
    if (n > vm_room())
        return 0;
    for (i = 0; i < n; i++) {
        if (sw_sel) {
            if (!vm_put(t, lp + i, PTE_LAZY | PTE_OWN | fl))
                break;
            lazy_pg++;
            continue;
        }
        if (!(p = vm_page(0)))
            break;
        if (!vm_put(t, lp + i, PG_LIN(p) | PTE_P | PTE_OWN | fl)) {
            vm_drop(PG_LIN(p) | PTE_P);
            break;
        }
    }
    if (i == n)
        return 1;
    vm_unres(t, lp, i);
    return 0;
}

/* ---- Dienste der Module (vdd.c, include/vdd.h) ------------------------- */

/* VS_COPY: Fenster sel auf Adresse a der Art ty -> Bytes bis zur Grenze
   (0 = nicht da), *o = Offset. *sl = 1: es musste eine Seite geholt werden,
   dabei kann das andere Fenster seine Seite verloren haben. */
static unsigned vs_win(int t, unsigned ty, unsigned long a, unsigned sel,
                       unsigned dsel, unsigned *ps, unsigned *o, int *sl)
{
    unsigned long e, lp;
    unsigned k;
    if (ty == VA_MOD) {
        *ps = dsel;
        *o = (unsigned)a;
        return a > 0xF000UL ? (unsigned)(0x10000UL - a) : 0x1000;
    }
    *ps = sel;
    *o = 0;
    k = 4096 - ((unsigned)a & 0xFFF);
    if (ty == VA_BOX || ty == VA_VMEM) {
        lp = a >> 12;
        if (lp >= (ty == VA_BOX ? 0x400U : VM_NPG))
            return 0;
        if (ty == VA_VMEM)
            lp += VM_LP;
        for (;;) {
            if (!vm_tab(t, lp, sel, 0))
                return 0;
            e = rd32(sel, (unsigned)lp & 0x3FF);
            if (e & PTE_P)
                break;
            *sl = 1;
            if (!(e & (PTE_SWP | PTE_LAZY)) || !swap_need(t, lp))
                return 0;
        }
        a = (e & ~0xFFFUL) | ((unsigned)a & 0xFFF);
    } else if (ty != VA_PHYS)
        return 0;
    if (sel == SCRATCH)
        scratch_map(a, k - 1);
    else
        scratch2_map(a, k - 1);
    return k;
}

static unsigned vs_copy(int t, struct vdd_svc *k, unsigned dsel)
{
    unsigned long s = k->lin, d = k->lin2;
    unsigned n = k->len, ss, so, ds, dof, x, y;
    int sl;
    while (n) {
        do {                            /* bis beide zugleich da sind    */
            sl = 0;
            x = vs_win(t, k->ty1, s, SCRATCH, dsel, &ss, &so, &sl);
            y = vs_win(t, k->ty2, d, SCRATCH2, dsel, &ds, &dof, &sl);
            if (!x || !y)
                return 0xFFFF;
        } while (sl);
        if (x > y)
            x = y;
        if (x > n)
            x = n;
        far_copy(ds, dof, ss, so, x);
        s += x;
        d += x;
        n -= x;
    }
    return 0;
}

/* Seite lp loslassen: darf wieder hinaus, gilt aber als eben benutzt (die
   Zugriffe liefen ueber den Eintrag im Rahmen) */
static void vm_unpin(int t, unsigned long lp)
{
    unsigned long e = vm_get(t, lp);
    if ((e & (PTE_P | PTE_LAZY)) == (PTE_P | PTE_LAZY))
        vm_put(t, lp, (e & ~PTE_LAZY) | PTE_A);
}

/* Seite lp holen und festhalten -> Eintrag, 0 Fehler */
static unsigned long vm_pin(int t, unsigned long lp)
{
    unsigned long e;
    while (!((e = vm_get(t, lp)) & PTE_P))
        if (!(e & (PTE_SWP | PTE_LAZY)) || !swap_need(t, lp))
            return 0;
    if (!(e & PTE_LAZY))
        vm_put(t, lp, e | PTE_LAZY);
    return e;
}

static int up_ok(int t, unsigned p, unsigned n) /* p..p+n-1 einblendbar?   */
{
    if (p < 0xC0 || n > 0x30 || p + n > 0xF0)
        return 0;
    while (n--)                         /* nie eine eigene Seite der Box  */
        if (vm_get(t, p + n) & PTE_OWN) /* ueberdecken (UMB)             */
            return 0;
    return 1;
}

unsigned __far vm_svc(int t, struct vdd_svc *k, unsigned dsel)
{
    unsigned i, a1 = k->a1, a2 = k->a2, r = 0;
    unsigned long e, spare, lp = VM_LP + k->lin;

    if (t < 0 || t >= NBOX || !pd_box[t])
        return 0xFFFF;
    switch (k->fn) {
    case VS_INFO:                       /* VI_ROOM16                      */
        e = vm_room() >> 2;
        return e > 0xFFFEUL ? 0xFFFE : (unsigned)e;
    case VS_PGALLOC:
        if (!a1 || !(k->lin = mem_alloc_hi(a1)))
            return 0xFFFF;
        v86_pages += a1;
        return 0;
    case VS_PGFREE:
        if (k->lin && a1) {
            mem_free((pg_t)k->lin, a1);
            v86_pages -= a1;
        }
        return 0;
    case VS_MAP:                        /* Seiten in den Oberen Speicher  */
        if (!up_ok(t, a1, a2))
            return 0xFFFF;
        spare = vm_get(t, 0xA0) & ~0xFFFUL;
        for (i = 0; i < a2; i++)
            vm_put(t, a1 + i, (k->lin ? PG_LIN((pg_t)k->lin + i) : spare) | PTE_BOX);
        vm_tlb(t);
        return 0;
    case VS_COPY:                       /* EMS 57h: Box/Seiten/Modul      */
        return vs_copy(t, k, dsel);
    case VS_VRES:
    case VS_VFREE:
        if (k->lin >= VM_NPG || a1 > VM_NPG - (unsigned)k->lin)
            return 0xFFFF;
        if (k->fn == VS_VRES)
            return vm_res(t, lp, a1, PTE_W) ? 0 : 0xFFFF;
        vm_unres(t, lp, a1);
        return 0;
    case VS_VMAP:
        if (!up_ok(t, a1, a2) ||
            ((k->a3 & 1) && (k->lin >= VM_NPG || a2 > VM_NPG - (unsigned)k->lin)) ||
            ((k->a3 & 2) && (k->lin2 >= VM_NPG || a2 > VM_NPG - (unsigned)k->lin2)))
            return 0xFFFF;
        if (k->a3 & 1)
            for (i = 0; i < a2; i++) {
                if (!(e = vm_pin(t, lp + i))) { /* Lesefehler, kein RAM   */
                    while (i--)
                        vm_unpin(t, lp + i);
                    r = 0xFFFF;
                    break;
                }
                vm_put(t, a1 + i, (e & ~0xFFFUL) | PTE_BOX);
            }
        if (r || !(k->a3 & 1)) {
            spare = vm_get(t, 0xA0) & ~0xFFFUL;
            for (i = 0; i < a2; i++)
                vm_put(t, a1 + i, spare | PTE_BOX);
        }
        if (k->a3 & 2)                  /* erst jetzt: der Rahmen zeigt  */
            for (i = 0; i < a2; i++)    /* nicht mehr darauf             */
                vm_unpin(t, VM_LP + k->lin2 + i);
        vm_tlb(t);
        return r;
    }
    return 0xFFFF;
}
