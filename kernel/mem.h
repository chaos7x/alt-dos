/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MEM_H
#define MEM_H

/* Speicher in 4-KB-Seiten, Seitennummern 32 Bit (AT-DOS 6.0) */
typedef unsigned long pg_t;
#define MEM_PAGE        4096U
#define PAGES(n)        ((unsigned)(((unsigned long)(n) + 4095) >> 12))
/* Seite -> lineare Adresse. << 12 auf 32 Bit uebersetzt Watcom in eine
   Schleife (12 Durchlaeufe, ~130 Takte auf dem 386, je Zugriff auf den
   Platten-Cache) - SHLD/SHL braucht 6 und ist kuerzer */
unsigned long pg_lin(unsigned long p);
#pragma aux pg_lin = "shld dx,ax,12" "shl ax,12" parm [dx ax] value [dx ax] modify exact [ax dx];
#define PG_LIN(p)       pg_lin(p)
#define MEM_MAX_PG      0xFFFFFUL   /* knapp 4 GB (darueber: E820 ab 4 GB) */
/* Bis hier spiegelt der Kernel-Alias (KALIAS + physisch) den Speicher;
   alles darueber erreicht der Kernel nur ueber Seitenfenster (paging.c
   pg_win: SCRATCH, SCRATCH2, Cache-Fenster). mem_alloc liefert nur
   Seiten darunter (Segmente zeigen per Alias dorthin), mem_alloc_hi
   nimmt zuerst Seiten darueber - nur fuer Speicher, auf den der Kernel
   ausschliesslich ueber scratch_map/scratch2_map/Cache-Fenster oder
   ueber Seitentabellen einer Box zugreift. */
#define MEM_LOW_PG      0x7EC00UL   /* 2 GB - 20 MB (PDE 1019-1022 grosses
                                       VESA-Bild, 1023 = Fenster)          */
#define MEMMAP_LIN      0x9000UL    /* Bitmap bis 256 MB (8 KB) hier       */
#define MEMMAP_FIX      8192U
#define MEMMAP_SEL      0x1C8       /* = KSEG_IDX(0) * 8, siehe kern.h     */

/* Speicherkarte des BIOS (start.asm, INT 15h E820h) */
struct e820 { unsigned long base_lo, base_hi, len_lo, len_hi, type; };
#define E820_MAX        32
extern struct e820    e820_map[E820_MAX];
extern unsigned short e820_n, e801_lo, e801_hi, mem_ext_kb, mem_conv_kb;

/* mem.c liegt im zweiten Codesegment (KTEXT2): Einspruenge fern */
void          __far mem_init(pg_t low, unsigned conv_kb); /* low: erste freie Seite hinter dem Kernel */
pg_t          __far mem_alloc(unsigned pages);      /* -> erste Seite, 0 = kein Speicher */
pg_t          __far mem_alloc_low(unsigned pages);  /* unter 16 MB (ISA-DMA)   */
pg_t          __far box_page(int lo);  /* swap.c: eine Seite fuer eine Box */
pg_t          __far mem_alloc_hi(unsigned pages);   /* bevorzugt ueber MEM_LOW_PG */
pg_t          __far mem_alloc_top(void);            /* eine Seite von oben (Cache) */
extern unsigned char mem_low_req;                   /* mem_alloc_low wartet     */
extern unsigned char mem_hi_ok;     /* paging.c: Fenster bereit           */
void          __far mem_free(pg_t start, unsigned pages);
/* modfs.c (KTEXT5): Abbild der Treiber und IFS-Module (FX 1 und FX 2) */
pg_t          __far drv_cload(unsigned off, unsigned csz);
void          __far drv_desc(int d, unsigned long base, unsigned long seg, pg_t cu, unsigned csz);
void          __far drv_trim(int d, unsigned keep);
void          __far drv_free(int d);
int           __far mem_used(pg_t p);       /* swap.c: Bereich freiraeumen */
pg_t          __far mem_alloc_out(pg_t lo, pg_t hi);
void          __far mem_take(pg_t p);           /* Seite festhalten (Absturzprotokoll) */
unsigned long __far mem_free_kb(void);
unsigned long __far mem_total_kb(void);
unsigned long __far mem_ram_kb(void);
pg_t          __far mem_top_pg(void);
/* Rueckruf bei Speichermangel (Platten-Cache gibt saubere Stuecke ab):
   -> freigegebene Seiten, 0 = nichts mehr abzugeben. Darf keine
   Plattenzugriffe machen (mem_alloc kommt auch ohne Kernelsperre). */
extern pg_t (*mem_reclaim)(unsigned pages);

#endif
