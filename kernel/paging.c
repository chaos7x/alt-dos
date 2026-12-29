/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.0 - Paging (1:1 und Kernel-Alias)
 *
 * Der 386 uebersetzt lineare Adressen ueber ein Seitenverzeichnis und
 * Seitentabellen (je 1024 Eintraege zu 4 Byte, eine Tabelle deckt 4 MB).
 * Hier zunaechst 1:1: linear = physisch fuer alles von 0 bis zur
 * hoechsten RAM-Seite, mindestens 4 MB (das erste MB mit Bildspeicher und
 * ROMs immer). Alles bleibt, wie es war - Segmente, Busmaster-DMA mit
 * physischen Adressen, Fenster -, aber die Grundlage fuer Schutz (Seiten
 * nicht vorhanden/nur lesen), DOS-Boxen (V86 braucht je Box ein eigenes
 * erstes MB) und virtuellen Speicher ist da.
 *
 * Alle Tasks teilen sich dieses Seitenverzeichnis (CR3 in ihrem 386-TSS),
 * nur DOS-Boxen haben ein eigenes (v86.c). Seiten tragen U/S = 1 und
 * R/W = 1; geschuetzt wird vorerst weiter ueber die Segmente.
 *
 * Alias (Phase 3): Eintraege 512+i des Seitenverzeichnisses zeigen auf
 * dieselben Seitentabellen wie i - der Speicher erscheint ein zweites Mal
 * ab linear KALIAS (80000000h). Danach rechnet paging_init alle
 * Deskriptoren der GDT dorthin um (put_desc tut es fuer alle spaeteren)
 * und laedt GDTR/IDTR neu. Die Boxen uebernehmen die Eintraege ab 512,
 * der Kernel laeuft also in jedem Adressraum gleich.
 *
 * Laeuft im zweiten Codesegment (KTEXT2), nur beim Start.
 */
#include "k2.h"

#define PTE_P   1                       /* vorhanden                     */
#define PTE_W   2                       /* schreibbar                    */
#define PTE_U   4                       /* auch fuer Ring 3              */

static pg_t pd_pg;                      /* Seitenverzeichnis             */
static unsigned n_pt;                   /* Seitentabellen                */
static unsigned n_lfb;                  /* davon fuer grosse Bilder      */

/* Fenster (Phase 5): ueber MEM_LOW_PG (2 GB - 20 MB) spiegelt der Alias
   nichts mehr. Seitenverzeichnis-Eintrag 1023 (linear FFC00000h, in
   allen Adressraeumen gleich - die Boxen uebernehmen die Eintraege ab
   512) zeigt auf die Seitentabelle win_pt; je Fenster-Selektor ein
   Platz mit 32 Seiten (128 KB, reicht fuer 64 KB an beliebiger Stelle).
   pg_win legt die Seiten um und laedt CR3 neu (386; ab 486 INVLPG nur fuer
   die Seiten, die das alte Fenster erreichte), aber
   nur, wenn sich die Abbildung aendert. Wer ohne Kernelsperre ueber
   SCRATCH/SCRATCH2 geht (vio, v86_poll), darf nur Speicher unter
   MEM_LOW_PG abbilden - win_restore stellt nur den Deskriptor zurueck,
   nicht die Seiten des Platzes. */
#define WIN_PDE   1023
#define WIN_LIN   0xFFC00000UL
#define WIN_SLOTS 4                     /* SCRATCH, SCRATCH2, Cache, Rest */
#define WIN_PG    32
static pg_t win_pt;
/* MEM: Seiten der Seitentabellen des Kernels (Verzeichnis, Tabellen,
   Fenster) */
unsigned __far pg_tables(void) { return pd_pg ? n_pt + n_lfb + 2 : 0; }
static pg_t win_first[WIN_SLOTS];       /* abgebildete erste Seite (0 = keine) */
static unsigned char win_np[WIN_SLOTS]; /* davon erreichbar (Grenze), fuer INVLPG */

static void tlb_flush(void);
#pragma aux tlb_flush = "mov eax,cr3" "mov cr3,eax" __modify [__ax];

/* CR3 laden und CR0.PG setzen; danach ein naher Sprung (Warteschlange) */
static void pg_enable(unsigned lo, unsigned hi);
#pragma aux pg_enable = \
    "shl edx,16" "mov dx,ax" "mov cr3,edx" \
    "mov eax,cr0" "or eax,80000000h" "mov cr0,eax" \
    "db 0EBh, 0" \
    __parm [__ax] [__dx] __modify [__ax __dx];

static void k2_lgdt(unsigned short *p);
#pragma aux k2_lgdt = 0x66 0x0F 0x01 0x17 __parm [__bx];    /* o32 lgdt [bx] */
static void k2_lidt(unsigned short *p);
#pragma aux k2_lidt = 0x66 0x0F 0x01 0x1F __parm [__bx];    /* 32 Bit Basis */
/* DS, ES, SS neu aus der GDT laden (Basis jetzt im Alias) */
static void k2_reload(void);
#pragma aux k2_reload = "mov ax,ds" "mov ds,ax" "mov es,ax" "mov ax,ss" \
    "mov ss,ax" __modify [__ax];

extern unsigned short gdtr[3], idtr[3];


/* alle Speicherdeskriptoren der GDT (Code, Daten, TSS, LDT; keine Gates)
   in den Alias verschieben */

/* 32-Bit-Wert an Stelle i (Doppelworte) im Fenster sel */
unsigned win_csel;                      /* Cache-Fenster (kernel.c bc_wsel) */

static void put32(unsigned sel, unsigned i, unsigned long v)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    p[0] = (unsigned)v;
    p[1] = (unsigned)(v >> 16);
}

/* -> Anzahl Seitentabellen, 0 = kein Speicher (Paging bleibt aus) */

/* Linearen Bildspeicher (VESA) ab Platz WIN_SLOTS * WIN_PG der Fenster-
   Tabelle abbilden, mit U-Bit (das Programm schreibt ueber seinen Selektor
   direkt hinein). Bis WIN_LFB Seiten (3,375 MB) dort; groessere Bilder
   (6.6, bis LFB_MAX = 16 MB) in eigenen Seitentabellen hinter
   LFB_PDE (linear FEC00000h, direkt vor dem Fenster - der Kernel-Alias
   endet deshalb bei 2 GB - 20 MB), die pg_lfb_tab bei Bedarf anlegt und
   wie segpg.c in alle Boxen eintraegt (dort ohne U). -> Basis fuer
   Deskriptoren (put_desc addiert KALIAS), 0 = zu gross. Die letzten
   WIN_MMIO Seiten der Fenster-Tabelle gehoeren den Geraeteregistern
   (pg_mmio). */
#define WIN_MMIO  32                    /* 6.6: 16 -> 32 (VirtIO 1.0: vier Seiten je Geraet) */
#define WIN_LFB   (1024 - WIN_SLOTS * WIN_PG - WIN_MMIO)
#define WIN_MMIO0 (1024 - WIN_MMIO)
#define LFB_PDE   1019
#define LFB_NPT   4
#define LFB_LIN   0xFEC00000UL
#define LFB_MAX   (LFB_NPT * 1024U)
extern pg_t pd_box[NBOX];               /* v86.c                         */
static pg_t lfb_pt[LFB_NPT];            /* angelegte Tabellen (0 = keine) */
static unsigned lfb_n;                  /* davon zuletzt belegte Seiten  */

/* Tabellen fuer ein Bild aus pages Seiten bereitstellen -> 0 = zu gross
   oder kein Speicher (vesa.c fragt vor dem Umschalten) */
int __far pg_lfb_tab(unsigned pages)
{
    unsigned i, b, n = (pages + 1023) >> 10;
    pg_t p;
    if (pages > LFB_MAX)
        return 0;
    if (pages <= WIN_LFB)
        return 1;
    for (i = 0; i < n; i++) {
        if (lfb_pt[i])
            continue;
        if (!(p = mem_alloc(1)))
            return 0;
        scratch_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH, 2048);
        lfb_pt[i] = p;
        scratch_map(PG_LIN(pd_pg), 4095);
        put32(SCRATCH, LFB_PDE + i, PG_LIN(p) | PTE_P | PTE_W | PTE_U);
        for (b = 0; b < NBOX; b++)      /* Boxen: nur fuer den Kernel     */
            if (pd_box[b]) {
                scratch_map(PG_LIN(pd_box[b]), 4095);
                put32(SCRATCH, LFB_PDE + i, PG_LIN(p) | PTE_P | PTE_W);
            }
        n_lfb++;
    }
    win_first[0] = 0;                   /* SCRATCH zeigte anderswohin    */
    tlb_flush();
    return 1;
}

unsigned long __far pg_lfb(unsigned long phys, unsigned pages)
{
    unsigned i, k;
    pg_t first = phys >> 12;
    if (pages > WIN_LFB) {
        if (!pg_lfb_tab(pages))
            return 0;
        k = pages > lfb_n ? pages : lfb_n;  /* alte Reste mit loeschen  */
        for (i = 0; i < k; i++) {
            if ((i & 1023) == 0)
                set_desc(SCRATCH >> 3, PG_LIN(lfb_pt[i >> 10]), 4095, ACC_KDATA);
            put32(SCRATCH, i & 1023,
                  i < pages ? PG_LIN(first + i) | PTE_P | PTE_W | PTE_U : 0);
        }
        lfb_n = pages;
        win_first[0] = 0;
        tlb_flush();
        return LFB_LIN - KALIAS;
    }
    set_desc(SCRATCH >> 3, PG_LIN(win_pt), 4095, ACC_KDATA);
    for (i = 0; i < WIN_LFB; i++)
        put32(SCRATCH, WIN_SLOTS * WIN_PG + i,
              i < pages ? PG_LIN(first + i) | PTE_P | PTE_W | PTE_U : 0);
    win_first[0] = 0;                   /* SCRATCH zeigte auf win_pt     */
    tlb_flush();
    return WIN_LIN + ((unsigned long)WIN_SLOTS * WIN_PG << 12) - KALIAS;
}

/* Register eines Geraets (PCI-Speicher-BAR, z. B. AHCI) abbilden: pages
   Seiten ab phys in die freien Plaetze am Ende der Fenster-Tabelle,
   ohne U, ohne Cache (PCD/PWT - der 386 kennt die Bits nicht, dort gibt
   es solche Karten nicht). Gilt in jedem Adressraum (PDE 1023 teilen
   alle, auch die Boxen) - Interruptroutinen erreichen die Register also
   immer. -> Basis fuer Deskriptoren (+ Stelle in der Seite), 0 = kein
   Platz. Der Aufrufer sichert SCRATCH (win_save). */
static unsigned long mmio_used;         /* Bit i = Platz WIN_MMIO0 + i   */

unsigned long __far pg_mmio(unsigned long phys, unsigned pages)
{
    unsigned i, k;
    pg_t first = phys >> 12;
    for (i = 0; i + pages <= WIN_MMIO; i++) {
        for (k = 0; k < pages && !(mmio_used & (1UL << (i + k))); k++)
            ;
        if (k == pages)
            break;
    }
    if (!pages || i + pages > WIN_MMIO)
        return 0;
    set_desc(SCRATCH >> 3, PG_LIN(win_pt), 4095, ACC_KDATA);
    for (k = 0; k < pages; k++) {
        mmio_used |= 1UL << (i + k);
        put32(SCRATCH, WIN_MMIO0 + i + k, PG_LIN(first + k) | PTE_P | PTE_W | 0x18);
    }
    win_first[0] = 0;                   /* SCRATCH zeigte auf win_pt     */
    tlb_flush();
    return WIN_LIN + ((unsigned long)(WIN_MMIO0 + i) << 12) + (phys & 0xFFF) - KALIAS;
}

/* Abbildung auch fuer Ring 3 oeffnen (DH_GFXMAP): dort kommt nur hin, wer
   einen Selektor darauf hat. Bleibt offen, bis pg_mmio_free sie loescht */
void __far pg_mmio_user(unsigned long base, unsigned pages)
{
    unsigned i = (unsigned)((base + KALIAS - WIN_LIN) >> 12) - WIN_MMIO0, k;
    if (i >= WIN_MMIO)
        return;
    set_desc(SCRATCH >> 3, PG_LIN(win_pt), 4095, ACC_KDATA);
    for (k = 0; k < pages && i + k < WIN_MMIO; k++)
        *(unsigned __far *)MK_FP(SCRATCH, (WIN_MMIO0 + i + k) << 2) |= PTE_U;
    win_first[0] = 0;
    tlb_flush();
}

/* Abbildung wieder frei (Treiber entladen): base wie von pg_mmio */
void __far pg_mmio_free(unsigned long base, unsigned pages)
{
    unsigned i = (unsigned)((base + KALIAS - WIN_LIN) >> 12) - WIN_MMIO0, k;
    if (i >= WIN_MMIO)
        return;
    set_desc(SCRATCH >> 3, PG_LIN(win_pt), 4095, ACC_KDATA);
    for (k = 0; k < pages && i + k < WIN_MMIO; k++) {
        mmio_used &= ~(1UL << (i + k));
        put32(SCRATCH, WIN_MMIO0 + i + k, 0);
    }
    win_first[0] = 0;
    tlb_flush();
}

/* Fenster fuer Selektor sel auf [base, base + limit] (physisch) legen:
   -> Basis fuer set_desc (put_desc addiert KALIAS selbst dazu) */
unsigned long __far pg_win(unsigned sel, unsigned long base, unsigned limit)
{
    unsigned slot = sel == SCRATCH ? 0 : sel == SCRATCH2 ? 1 :
                    sel == win_csel ? 2 : 3, i;
    pg_t first = (base >> 12) & ~15UL;  /* auf 64 KB: Nachbarn treffen  */
    /* <= 64 KB passt immer (<= 32 Seiten) */
    if (win_first[slot] != first) {
        set_desc(sel >> 3, PG_LIN(win_pt), 4095, ACC_KDATA);
        for (i = 0; i < WIN_PG; i++)
            put32(sel, slot * WIN_PG + i,
                  first + i < MEM_MAX_PG ? PG_LIN(first + i) | PTE_P | PTE_W : 0);
        /* 486: nur die Seiten, die das alte Fenster erreichen konnte
           (meist 1-2 statt des ganzen TLB) */
        if (cpu_486 && win_first[slot])
            for (i = 0; i < win_np[slot]; i++)
                INVLPG(WIN_LIN + ((unsigned long)(slot * WIN_PG + i) << 12));
        else
            tlb_flush();
        win_first[slot] = first;
        win_np[slot] = 0;
    }
    i = (unsigned)((base - PG_LIN(first) + limit) >> 12) + 1;
    if (i > win_np[slot])
        win_np[slot] = (unsigned char)i;
    return WIN_LIN + ((unsigned long)slot * WIN_PG << 12) + (base - PG_LIN(first)) - KALIAS;
}

/* fuer die TSS der Tasks (0: Paging aus - dann stoert CR3 nicht) */
unsigned long __far paging_cr3(void)
{
    return n_pt ? PG_LIN(pd_pg) : 0;
}

/* ---- Startcode (ITEXT, docs/INIT-SEGMENT.md): nach dem Start frei.
   Hilfen dieser Datei, die auch zur Laufzeit laufen, ueber ferne Thunks
   kt_* (Segment KTEXT2; Datei mit -oe=0, sonst eingesetzt) ---- */
static void __far kt_put32(unsigned s, unsigned i, unsigned long v) { put32(s, i, v); }
#define put32 kt_put32
#pragma code_seg("ITEXT", "CODE")

static void add_alias(unsigned short *r)
{
    unsigned long b = (r[1] | ((unsigned long)r[2] << 16)) + KALIAS;
    r[1] = (unsigned short)b;
    r[2] = (unsigned short)(b >> 16);
}

static void alias_on(void)
{
    struct desc *d;
    unsigned i, f, a;
    unsigned long b;

    f = irq_off();
    for (i = 1; i < NGDT; i++) {
        d = &gdt[i];
        a = d->access;
        if (!(a & 0x80))
            continue;
        if (!(a & 0x10) && (a & 0x0F) != 1 && (a & 0x0F) != 2 &&
            (a & 0x0F) != 3 && (a & 0x0F) != 9 && (a & 0x0F) != 11)
            continue;                           /* Gate                  */
        b = (d->base_lo | ((unsigned long)d->base_hi << 16) |
             ((unsigned long)(d->rsv & 0xFF00) << 16)) + KALIAS;
        d->base_lo = (unsigned short)b;
        d->base_hi = (unsigned char)(b >> 16);
        d->rsv = (d->rsv & 0x00FF) | (unsigned short)((b >> 16) & 0xFF00);
    }
    k_alias = 1;
    add_alias(gdtr);
    add_alias(idtr);
    k2_lgdt(gdtr);
    k2_lidt(idtr);
    k2_reload();
    irq_restore(f);
}

/* 486 oder neuer? Das AC-Flag (EFLAGS Bit 18) laesst sich nur dort
   umschalten -> 1 (6.6: INVLPG zur Laufzeit, docs/KERNEL.md) */
static unsigned ac_test(void);
#pragma aux ac_test = "pushfd" "pop eax" "mov ecx,eax" "xor eax,40000h" \
    "push eax" "popfd" "pushfd" "pop eax" "push ecx" "popfd" \
    "xor eax,ecx" "shr eax,18" "and ax,1" __value [__ax] __modify [__ax __cx];

unsigned __far paging_init(void)
{
    pg_t top = mem_top_pg(), pt, p;
    unsigned i, j, n;

    cpu_486 = (unsigned char)ac_test();

    if (top > MEM_LOW_PG)               /* Alias nur bis 2 GB - 20 MB    */
        top = MEM_LOW_PG;
    n = (unsigned)((top + 1023) >> 10);
    if (n == 0)
        n = 1;
    pd_pg = mem_alloc(1);
    win_pt = mem_alloc(1);
    if (!pd_pg || !win_pt)
        return 0;
    scratch_map(PG_LIN(win_pt), 4095);
    for (i = 0; i < 1024; i++)
        put32(SCRATCH, i, 0);
    scratch_map(PG_LIN(pd_pg), 4095);
    for (i = 0; i < 1024; i++)
        put32(SCRATCH, i, 0);
    for (i = 0; i < n; i++) {
        pt = mem_alloc(1);
        if (!pt)
            return 0;                   /* (Seiten bleiben belegt)       */
        scratch_map(PG_LIN(pd_pg), 4095);
        put32(SCRATCH, i, PG_LIN(pt) | PTE_P | PTE_W | PTE_U);
        put32(SCRATCH, 512 + i, PG_LIN(pt) | PTE_P | PTE_W | PTE_U);   /* Alias */
        scratch2_map(PG_LIN(pt), 4095);
        p = (pg_t)i << 10;
        for (j = 0; j < 1024; j++, p++)
            put32(SCRATCH2, j, p < top || p < 0x400 ?
                  PG_LIN(p) | PTE_P | PTE_W | PTE_U : 0);
    }
    scratch_map(PG_LIN(pd_pg), 4095);
    put32(SCRATCH, WIN_PDE, PG_LIN(win_pt) | PTE_P | PTE_W | PTE_U);  /* Ring 3 nur
                                           ueber PTEs mit U: VESA-Bild */
    n_pt = n;
    pg_enable((unsigned)PG_LIN(pd_pg), (unsigned)(PG_LIN(pd_pg) >> 16));
    alias_on();
    mem_hi_ok = 1;
    return n;
}

unsigned __far paging_tables(void)
{
    return n_pt;
}
