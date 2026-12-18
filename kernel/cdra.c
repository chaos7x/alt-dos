/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - CD-Laufwerke lesen am Stueck (KTEXT4).
 *
 * Ein CD-Block (2048 Byte) war bisher je Zugriff ein eigener Befehl an
 * das Laufwerk, ohne Platten-Cache (der kennt nur 512er-Sektoren). Beim
 * Windows-SETUP von CD (Lesen in 32-KB-Stuecken, je 16 Befehle) waren das
 * in 86Box ~120 KB/s, unter MS-DOS mit MSCDEX ein Vielfaches. Jetzt liest
 * cd_ra bis zu 16 Bloecke (32 KB, unter 4 MB RAM 8 = 16 KB; angelegt
 * beim ersten gelesenen Block) mit einem Befehl in einen eigenen Puffer
 * (unter 16 MB, ohne 64-KB-Grenze - Busmaster/ISA-DMA) und bedient die
 * folgenden Bloecke daraus. Nur fuer Treiber, die beim INIT Bit 80h in
 * count melden (CD-Bloecke am Stueck): IDE.SYS, AIC7XXX.SYS.
 *
 * Gueltig nur kurz (1 s): ein Medienwechsel dauert laenger. Waehrend der
 * Puffer gefuellt wird (Schlafpunkt im Treiber), liest ein anderer Task
 * wie bisher einzeln in seinen DMABUF.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */

int __far kf_dev_read(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel);
unsigned long __far kf_cd_blocks(int d);
void __far kf_klock_enter(void);
void __far kf_klock_leave(void);
extern unsigned char blk_nm[NBLK];

#define RA_N    16                      /* Bloecke je Befehl (32 KB)      */

static unsigned ra_sel, ra_n, ra_busy, ra_fail, ra_max;
static int ra_dev = -1;
static unsigned long ra_lin, ra_lba, ra_t;

int __far cd_ra(int dev, unsigned long lba)
{
    unsigned n;
    int r;
    if (!ra_sel && !ra_fail) {          /* Puffer erst, wenn eine CD da  */
        r = kf_dev_read(dev, lba, 1, 0, 0); /* ist (18.12.2026: vorher   */
        if (r)                          /* schon bei der Suche nach     */
            return r;                   /* Laufwerken ohne Medium);     */
        ra_max = mem_ram_kb() < 4096 ? RA_N / 2 : RA_N;  /* unter 4 MB  */
        if (!(ra_sel = kseg_dma(ra_max * 2048U, &ra_lin)))  /* 16 KB    */
            ra_fail = 1;
        return 0;                       /* der Block steht im DMABUF    */
    }
    if (ra_sel && !ra_busy && ra_dev == dev && lba >= ra_lba && lba < ra_lba + ra_n &&
        get_ticks() - ra_t < 100) {
        far_copy(DMABUF, 0, ra_sel, (unsigned)(lba - ra_lba) << 11, 2048);
        return 0;
    }
    if (!ra_sel || ra_busy)
        return kf_dev_read(dev, lba, 1, 0, 0);
    n = ra_max;
    if (drv[blk[dev].drv].maxcnt < n)
        n = drv[blk[dev].drv].maxcnt;
    if (blk[dev].blocks - lba < n)
        n = (unsigned)(blk[dev].blocks - lba);
    if (!n)
        n = 1;
    ra_busy = 1;
    ra_dev = -1;
    r = kf_dev_read(dev, lba, n, ra_lin, ra_sel);
    ra_busy = 0;
    if (r)                              /* Fehler/kein Medium: einzeln    */
        return n > 1 && !blk_nm[dev] ? kf_dev_read(dev, lba, 1, 0, 0) : -1;
    ra_dev = dev;
    ra_lba = lba;
    ra_n = n;
    ra_t = get_ticks();
    far_copy(DMABUF, 0, ra_sel, 0, 2048);
    return 0;
}

/* Platten (6.6): n > 4 Sektoren am Stueck (DMABUF fasst nur 4) in einen
   eigenen 8-KB-Puffer, alle in den Cache, Sektor 0 nach DMABUF. Anlass
   PowerPoint 4 mit 4 MB: verworfene Codesegmente kamen bei 1-KB-Clustern
   in je einem Befehl je Cluster wieder (1725 Befehle je neuer Folie).
   -> n gelesen, 0 = nicht hier (Puffer belegt/Fehler: wie bisher) */
#define HD_N    16

static unsigned hd_sel, hd_busy, hd_fail;
static unsigned long hd_lin;

void __far kf_bc_fill(int dev, unsigned long lba, unsigned sel, unsigned off, int st);

int __far hd_ra(int dev, unsigned long lba, unsigned n)
{
    unsigned k;
    if (!hd_sel && !hd_fail && !(hd_sel = kseg_dma(HD_N * 512U, &hd_lin)))
        hd_fail = 1;
    if (!hd_sel || hd_busy)
        return 0;
    if (n > HD_N)
        n = HD_N;
    hd_busy = 1;                        /* bis alles im Cache ist (bc_put
                                           kann beim Verdraengen schlafen) */
    if (kf_dev_read(dev, lba, n, hd_lin, hd_sel)) {
        hd_busy = 0;
        return 0;
    }
    for (k = 0; k < n; k++)
        kf_bc_fill(dev, lba + k, hd_sel, k << 9, k ? 1 : 3);
    far_copy(DMABUF, 0, hd_sel, 0, 512);
    hd_busy = 0;
    return n;
}

/* MSCDEX (redir.c, dem.c): Block lba von CD-Laufwerk d nach sel:off
   (2048 Byte); 0 = ok, 1 kein Medium, -1 Fehler */
int __far kf_cd_read(int d, unsigned long lba, unsigned sel, unsigned off)
{
    int dev, r;
    if (!kf_cd_blocks(d))
        return -1;
    dev = vol[d].blk;
    kf_klock_enter();
    r = blk_read(dev, lba);
    if (!r && sel)                      /* sel 0: im DMABUF lassen        */
        far_copy(sel, off, DMABUF, 0, 2048);
    else if (blk_nm[dev])
        r = 1;
    kf_klock_leave();
    return r;
}

