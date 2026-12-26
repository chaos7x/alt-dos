/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Box-Code (KTEXT3, KTEXT6) nur bei Bedarf im Speicher
 *
 * docs/BOXCODE-BEDARF.md (Wunsch des Nutzers, 21.12.2026: „Sparen beim
 * Kernel fuer 6.x noch entscheidend“). Mit wenig RAM (unter 16 MB) und
 * Auslagerungsdatei schreibt der Kernel das dritte Codesegment nach dem
 * Start in einen eigenen Lauf der Auslagerungsdatei, gibt seine ganzen
 * Seiten frei und setzt den Deskriptor KCODE3 auf „nicht vorhanden“.
 * Der erste Box-Start (start_dos, start_img) holt es in 16 Seiten am Stueck
 * zurueck (Code ist segmentrelativ: nur die Basis wandert); 30 s nach der
 * letzten Box gibt der Scheduler es wieder ab. BOXCODE=RESIDENT in der
 * CONFIG.SYS schaltet das ab.
 *
 * Seit 6.8 gehoert auch der uebrige Box-Code dazu (KTEXT6: DEM,
 * Redirector, Box-Start, Vermittlung der Box-Module). Beide Segmente
 * liegen im Abbild hintereinander und kommen und gehen zusammen; geladen
 * bekommt jedes seinen eigenen Block, damit nicht mehr als 16 Seiten am
 * Stueck frei sein muessen.
 *
 * Liegt im ersten Codesegment: die Weichen hier ersetzen die Aufrufe,
 * die auch ohne Box kommen (irq0, Tastatur, Scheduler, Ring-3-Fehler).
 * build.sh prueft mit tools/k3check.py, dass niemand sonst sie ruft.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "task.h"
#include "v86int.h"

extern int current, klock;
pg_t __far kf_mem_get(unsigned n);              /* kernel.c */
void __far kf_sleep_ticks(unsigned n);          /* kernel.c */
int __far v86_idle(void);                       /* v86.c    */
unsigned __far dpmi_trap(struct v86_frame *f);  /* v86.c    */

unsigned char k3_on = 1;                /* KTEXT3 im Speicher (Weichen)   */
unsigned char k3_res;                   /* BOXCODE=RESIDENT               */
int k3_kb;                              /* MEM: Kernel um so viel KB anders */
static int k3_slot = -1;                /* Lauf in der Auslagerungsdatei  */
static pg_t k3_pg, k6_pg;               /* geladene Kopien, 0 = im Abbild */
static pg_t bd_pg;                      /* Datenseite der Boxen (BOXDAT)  */
static unsigned k6_n;                   /* Seiten von KTEXT6 (k3_release)  */
static unsigned char k3_busy;           /* laedt gerade                   */
static unsigned long k3_last;           /* letzter Takt mit Box           */

#define K3_PG     16                    /* Seiten der Kopie (64 KB)       */
#define K6_PG     k6_n                  /* ... und von KTEXT6             */
#define K3_IDLE   3000UL                /* 30 s ohne Box: abgeben         */
#define K3_MAXKB  16384UL               /* nur mit wenig RAM              */

/* eine Box oder (hold) ein Programm, das gerade in einen Box-Platz
   geladen wird - der Lader selbst liegt im Box-Code */
static int box_any(void)
{
    int t;
    for (t = 0; t < NBOX; t++)
        if (task[t].state == T_FREE ? task[t].hold > 1 : task[t].v86)
            return 1;
    return 0;
}

/* abgeben: erst die Weichen und den Deskriptor zu, dann die Seiten */
static void k3_drop(void)
{
    unsigned f = irq_off();
    unsigned long a, e;
    k3_on = 0;
    gdt[KCODE3_IDX].access &= 0x7F;     /* P = 0: vergessener Aufruf -> #NP */
    gdt[KCODE6_IDX].access &= 0x7F;
    gdt[BOXDAT_IDX].access &= 0x7F;
    irq_restore(f);
    if (bd_pg) {
        mem_free(bd_pg, 1);
        bd_pg = 0;
        k3_kb -= 4;
    }
    if (k3_pg) {
        mem_free(k3_pg, K3_PG);
        mem_free(k6_pg, K6_PG);
        k3_pg = 0;
        k3_kb -= (K3_PG + K6_PG) * 4;
    } else {                            /* erstes Mal: Seiten im Abbild  */
        a = (KCODE3_LIN + 4095) >> 12;
        e = (KCODE6_LIN + kcode6_size) >> 12;
        if (e > a) {
            mem_free((pg_t)a, (unsigned)(e - a));
            k3_kb -= (int)(e - a) * 4;
        }
    }
}

/* nach swap_boot (kernel.c swap_loop): Kopie schreiben und abgeben */
void k3_release(void)
{
    if (k3_res || k3_slot >= 0 || !k3_on || !kcode3_size ||
        mem_ram_kb() >= K3_MAXKB || box_any())
        return;
    k6_n = PAGES(kcode6_size);
    if ((k3_slot = swap_run_alloc(K3_PG + K6_PG)) < 0)
        return;                         /* keine Auslagerungsdatei       */
    if (swap_lin_io(k3_slot, KCODE3_LIN, K3_PG, 1) ||
        swap_lin_io(k3_slot + K3_PG, KCODE6_LIN, K6_PG, 1)) {
        swap_run_free(k3_slot, K3_PG + K6_PG);
        k3_slot = -1;
        return;
    }
    k3_drop();
}

/* Box-Start (start_dos/start_img, vor boxld.c): Code holen. -> 0 = kein Speicher.
   Bis die Box steht, haelt ihn task[t].hold (box_any) */
int __far k3_load(int t)
{
    pg_t p, q;
    unsigned f;
    (void)t;
    while (k3_busy)                     /* zweiter Box-Start gleichzeitig */
        kf_sleep_ticks(1);
    k3_last = get_ticks();
    if (k3_on && bd_pg)
        return 1;
    k3_busy = 1;
    if (!bd_pg) {                       /* Datenseite, genullt: auch wenn */
        if (!(bd_pg = kf_mem_get(1))) { /* der Code fest im Speicher ist  */
            k3_busy = 0;
            return 0;
        }
        set_desc(BOXDAT_IDX, PG_LIN(bd_pg), BOXDAT_SIZE - 1, ACC_KDATA);
        zero_seg(BOXDAT, BOXDAT_SIZE / 2);
        k3_kb += 4;
    }
    if (k3_on) {
        k3_busy = 0;
        return 1;
    }
    q = 0;
    p = kf_mem_get(K3_PG);
    if (p && (!(q = kf_mem_get(K6_PG)) ||
              swap_lin_io(k3_slot, PG_LIN(p), K3_PG, 0) ||
              swap_lin_io(k3_slot + K3_PG, PG_LIN(q), K6_PG, 0))) {
        mem_free(p, K3_PG);
        if (q)
            mem_free(q, K6_PG);
        p = 0;
    }
    if (p) {
        k3_pg = p;
        k6_pg = q;
        k3_kb += (K3_PG + K6_PG) * 4;
        f = irq_off();
        set_desc(KCODE3_IDX, PG_LIN(p), kcode3_size - 1, 0x9A);
        set_desc(KCODE6_IDX, PG_LIN(q), kcode6_size - 1, 0x9A);
        k3_on = 1;                      /* erst wenn der Deskriptor stimmt */
        irq_restore(f);
    }
    k3_busy = 0;
    return p != 0;
}

/* ---- Weichen: ohne Box-Code gleich zurueck ---- */

/* start.asm irq0 (Ring 3 unterbrochen) */
void __far ne_ptr(struct v86_iret *r);  /* neload.c (SEG_PTRHND) */
void __far ne_tick32(struct v86_iret *r);       /* ... SEG_W32TICK       */
void k3_tick(struct v86_iret *r)
{
    if (mou_new)                            /* Mauszeiger der GUI        */
        ne_ptr(r);
    if (ne_tk)                              /* 32-Bit-Programme: Threads */
        ne_tick32(r);
    if (k3_on)
        v86_tick(r);
}

/* start.asm: Ring-3-Fehler ausser #NP/#SS. Ohne Box-Code ist es ein
   FAPI-Programm - der Weg aus dpmi_trap (v86.c) fuer „keine Box“ */
unsigned k3_trap(struct v86_frame *f)
{
    int t = current;
    if (k3_on)
        return dpmi_trap(f);
    if (f->vec == 13 && vio_gdir_bg(t) >= 0) {
        enable_ints();                  /* zeichnet direkt, Sitzung hinten:
                                           warten, bis sie vorn ist      */
        while (vio_gdir_bg(t) >= 0)
            box_ctl(BOX_SLEEP, 2);
        irq_off();
        return 0;
    }
    return ne_r3int(t, f);              /* INT n an seinen Handler (GUI) */
}

/* Tastatur-Interrupt (kbd.c) */
void k3_key(unsigned sc)
{
    if (k3_on)
        v86_key(sc);
}

int k3_fgbox(void)
{
    return k3_on ? v86_fgbox() : 0;
}

/* Scheduler: Bild der Boxen; 30 s nach der letzten Box abgeben */
void k3_poll(void)
{
    if (!k3_on)
        return;
    v86_poll();
    if (k3_slot < 0 || k3_busy)
        return;                         /* bleibt fest im Speicher       */
    if (box_any() || !v86_idle()) {
        k3_last = get_ticks();
        return;
    }
    if (klock < 0 && get_ticks() - k3_last >= K3_IDLE)
        k3_drop();
}
