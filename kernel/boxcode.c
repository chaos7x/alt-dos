/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Box-Code (KTEXT3, KTEXT6) nur bei Bedarf im Speicher
 *
 * docs/BOXCODE-BEDARF.md (Wunsch des Nutzers, 21.12.2026: „Sparen beim
 * Kernel fuer 6.x noch entscheidend“). Seit 27.12.2026 steht der Code der
 * DOS-Box (KTEXT3 v86.c, KTEXT6: DEM, Redirector, Box-Start, Vermittlung
 * der Box-Module) nicht mehr in ATDOS.SYS, sondern in einer eigenen Datei
 * \DOS\SYSTEM\BOXCODE.BIN aus demselben Linklauf (build.sh, struct k3_head).
 * Die Deskriptoren KCODE3/KCODE6 stehen auf „nicht vorhanden“, bis der
 * erste Box-Start (start_dos, start_img) die Datei laedt (Code ist
 * segmentrelativ, jede Basis geht; jedes Segment bekommt seinen eigenen
 * Block). Unter 16 MB gibt der Scheduler den Code 30 s nach der letzten
 * Box wieder ab. BOXCODE=RESIDENT in der CONFIG.SYS laedt ihn beim Start
 * und behaelt ihn.
 *
 * Kernel und Datei gehoeren zusammen (feste Adressen in DGROUP und in den
 * anderen Codesegmenten): die Kennung k3_id muss in beiden gleich sein,
 * sonst startet keine Box (EXEC_ERR_BOX).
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
#include "../include/fapi_abi.h"

extern int current, klock;
pg_t __far kf_mem_get(unsigned n);              /* kernel.c */
void __far kf_sleep_ticks(unsigned n);          /* kernel.c */
int __far v86_idle(void);                       /* v86.c    */
unsigned __far dpmi_trap(struct v86_frame *f);  /* v86.c    */

extern int sys_drive;
extern unsigned long k3_id;             /* start.asm, build.sh traegt ein */
unsigned char k3_on;                    /* Box-Code im Speicher (Weichen) */
unsigned char k3_res;                   /* BOXCODE=RESIDENT               */
int k3_kb;                              /* MEM: Kernel um so viel KB mehr */
pg_t k3_pg, k6_pg;                      /* KTEXT3, KTEXT6 (auch PROCFS)   */
static pg_t bd_pg;                      /* Datenseite der Boxen (BOXDAT)  */
static unsigned char k3_busy;           /* laedt gerade                   */
static unsigned long k3_last;           /* letzter Takt mit Box           */

#define K3_PG     PAGES(kcode3_size)
#define K6_PG     PAGES(kcode6_size)
#define K3_IDLE   3000UL                /* 30 s ohne Box: abgeben         */
#define K3_MAXKB  16384UL               /* nur mit wenig RAM              */
#define K3_SEC(n) (((n) + 511UL) & ~511UL)

struct k3_head {                        /* BOXCODE.BIN, Sektor 0          */
    char           sig[4];              /* "ATBX"                         */
    unsigned long  id;                  /* = k3_id im Kernel              */
    unsigned short size3, size6;        /* KTEXT3 ab 512, dahinter KTEXT6 */
};                                      /* (je auf Sektoren aufgefuellt)  */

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
    k3_on = 0;
    gdt[KCODE3_IDX].access &= 0x7F;     /* P = 0: vergessener Aufruf -> #NP */
    gdt[KCODE6_IDX].access &= 0x7F;
    gdt[BOXDAT_IDX].access &= 0x7F;
    irq_restore(f);
    mem_free(bd_pg, 1);
    mem_free(k3_pg, K3_PG);
    mem_free(k6_pg, K6_PG);
    bd_pg = k3_pg = k6_pg = 0;
    k3_kb = 0;
}

/* n Byte der Datei ab pos an die physische Adresse lin, 0 = ok */
static int k3_read(struct ifs_file *fp, unsigned long pos, unsigned long lin, unsigned n)
{
    unsigned k;
    for (; n; n -= k, pos += k, lin += k) {
        k = n > 16384 ? 16384 : n;
        scratch_map(lin, k - 1);
        if (ifs_read(fp, pos, SCRATCH, 0, k) != (int)k)
            return -1;
    }
    return 0;
}

/* Box-Start (start_dos/start_img, vor boxld.c) und BOXCODE=RESIDENT: Code
   laden. -> 0 = da, sonst EXEC_ERR_*. Bis die Box steht, haelt ihn
   task[t].hold (box_any) */
int __far k3_load(void)
{
    struct ifs_file fi;
    struct k3_head h;
    unsigned f;
    int err = EXEC_ERR_BOX;
    while (k3_busy)                     /* zweiter Box-Start gleichzeitig */
        kf_sleep_ticks(1);
    k3_last = get_ticks();
    if (k3_on)
        return 0;
    k3_busy = 1;
    if (ifs_open(sys_drive, "\\DOS\\SYSTEM\\BOXCODE.BIN", &fi))
        goto done;
    if (ifs_read(&fi, 0, KDATA, (unsigned)&h, sizeof(h)) != sizeof(h) ||
        h.sig[0] != 'A' || h.sig[1] != 'T' || h.sig[2] != 'B' || h.sig[3] != 'X' ||
        h.id != k3_id || h.size3 != kcode3_size || h.size6 != kcode6_size)
        goto shut;                      /* gehoert zu einem anderen Kernel */
    err = EXEC_ERR_NOMEM;
    if (!(k3_pg = kf_mem_get(K3_PG)) || !(k6_pg = kf_mem_get(K6_PG)) ||
        !(bd_pg = kf_mem_get(1)))
        goto undo;
    err = EXEC_ERR_BOX;
    if (k3_read(&fi, 512, PG_LIN(k3_pg), kcode3_size) ||
        k3_read(&fi, 512 + K3_SEC(kcode3_size), PG_LIN(k6_pg), kcode6_size))
        goto undo;
    set_desc(BOXDAT_IDX, PG_LIN(bd_pg), BOXDAT_SIZE - 1, ACC_KDATA);
    zero_seg(BOXDAT, BOXDAT_SIZE / 2);
    k3_kb = (int)(K3_PG + K6_PG + 1) * 4;
    f = irq_off();
    set_desc(KCODE3_IDX, PG_LIN(k3_pg), kcode3_size - 1, 0x9A);
    set_desc(KCODE6_IDX, PG_LIN(k6_pg), kcode6_size - 1, 0x9A);
    k3_on = 1;                          /* erst wenn die Deskriptoren stimmen */
    irq_restore(f);
    err = 0;
    goto shut;
undo:
    if (k3_pg)
        mem_free(k3_pg, K3_PG);
    if (k6_pg)
        mem_free(k6_pg, K6_PG);
    if (bd_pg)
        mem_free(bd_pg, 1);
    bd_pg = k3_pg = k6_pg = 0;
shut:
    ifs_close(&fi);
done:
    k3_busy = 0;
    return err;
}

/* ---- Weichen: ohne Box-Code gleich zurueck ---- */

/* start.asm irq0 (Ring 3 unterbrochen) */
void __far ne_ptr(struct v86_iret *r);  /* neload.c (SEG_PTRHND) */
void __far ne_tick32(struct v86_iret *r);       /* ... SEG_W32TICK       */
extern signed char x_g;
extern unsigned char x_kill, x_in;
unsigned __far x_trap(int t, struct v86_frame *f);
void __far x_tick(struct v86_iret *r);
void k3_tick(struct v86_iret *r)
{
    if (x_kill || x_in) {
        x_tick(r);
        if (x_in && current == x_g)
            return;
    }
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
    if (x_g >= 0) {                     /* zweiter Prozess (w16proc.c)    */
        unsigned r = x_trap(t, f);
        if (r != 2)
            return r;
    }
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
    return k3_on ? v86_fgbox(vio_fg()) : 0;
}

int k3_boxses(int s)                    /* VW_KEY: Strg+C gehoert dem DOS */
{
    return k3_on ? v86_fgbox(s) : 0;
}

/* Scheduler: Bild der Boxen; 30 s nach der letzten Box abgeben */
void k3_poll(void)
{
    if (!k3_on)
        return;
    v86_poll();
    if (k3_res || k3_busy || mem_ram_kb() >= K3_MAXKB)
        return;                         /* bleibt fest im Speicher       */
    if (box_any() || !v86_idle()) {
        k3_last = get_ticks();
        return;
    }
    if (klock < 0 && get_ticks() - k3_last >= K3_IDLE)
        k3_drop();
}
