/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RAMPLATT.SYS - Vorlage fuer einen Plattentreiber: 64 KB Speicher als
 * Laufwerk
 *
 * CONFIG.SYS: DEVICE=RAMPLATT.SYS, oder DEVLOAD RAMPLATT.SYS
 *
 * Der Treiber liefert nur Bloecke. Partitionen, Dateisystem, Cache und
 * Buchstaben macht der Kernel; damit er etwas zum Einhaengen findet,
 * schreibt INIT eine Partitionstabelle und ein leeres FAT12 hinein.
 * Fuer einen echten Controller ersetzt man kopie() durch den Transfer
 * (Ports oder Busmaster nach r->buf_phys) und wartet auf den Interrupt
 * (Handbuch, Abschnitt "Auf die Hardware warten").
 */
#include "drvlib.h"
#include "drvinfo.h"

#define BLOECKE 128                     /* 64 KB: ein Kernelsegment       */

static unsigned sel;                    /* der Speicher                   */

void kopie(void __far *d, const void __far *s, unsigned worte);
#pragma aux kopie = "push ds" "cld" "mov ds,dx" "rep movsw" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__cx __si __di];

/* READ und WRITE: lba, count (0 = 1), Puffer als Ring-0-Zeiger
   buf_sel:buf_off oder fuer Busmaster physisch in buf_phys */
static void block(struct drv_req __far *r)
{
    unsigned n = r->count ? r->count : 1;
    void __far *p = MK_FP(r->buf_sel, r->buf_off);
    void __far *m;

    if (r->unit || r->lba >= BLOECKE || n > BLOECKE - (unsigned)r->lba) {
        r->status = DRV_ERR_IO;         /* nie ueber das Ende hinaus      */
        return;
    }
    m = MK_FP(sel, (unsigned)r->lba << 9);
    if (r->cmd == DRV_READ)
        kopie(p, m, n << 8);
    else
        kopie(m, p, n << 8);
    r->status = DRV_OK;
}

#pragma code_seg("ITEXT", "ICODE")      /* nur beim INIT                  */
/* Block 0: Partitionstabelle, Block 1: FAT12 mit 1 reservierten Sektor,
   2 FATs zu 1 Sektor, 64 Eintraegen im Stamm */
static void formatieren(void)
{
    static const unsigned char part[16] = {
        0, 0, 2, 0, 0x01, 1, 63, 0, 1, 0, 0, 0, BLOECKE - 1, 0, 0, 0
    };
    static const unsigned char boot[62] = {
        0xEB, 0x3C, 0x90, 'A', 'T', '-', 'D', 'O', 'S', ' ', ' ',
        0, 2, 1, 1, 0, 2, 64, 0, BLOECKE - 1, 0, 0xF8, 1, 0, 63, 0, 2, 0,
        1, 0, 0, 0, 0, 0, 0, 0, 0x80, 0, 0x29, 1, 0, 0, 0,
        'R', 'A', 'M', 'P', 'L', 'A', 'T', 'T', 'E', ' ', ' ',
        'F', 'A', 'T', '1', '2', ' ', ' ', ' '
    };
    unsigned char __far *m = MK_FP(sel, 0);
    unsigned i;

    for (i = 0; i < sizeof(part); i++)
        m[0x1BE + i] = part[i];
    for (i = 0; i < sizeof(boot); i++)
        m[512 + i] = boot[i];
    m[510] = m[1022] = 0x55;
    m[511] = m[1023] = 0xAA;
    for (i = 2; i < 4; i++) {           /* die beiden FATs                */
        m[i << 9] = 0xF8;
        m[(i << 9) + 1] = m[(i << 9) + 2] = 0xFF;
    }
}

static void init(void)
{
    struct drv_req __far *r = REQ;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    sel = devhlp(DH_KSEG, 0, 0, 0);     /* 0 Byte = 64 KB, genullt        */
    if (!sel) {
        dputs("  RAMPLATT.SYS: kein Speicher\n");
        return;
    }
    formatieren();
    r->units = 1;
    r->blocks[0] = BLOECKE;
    r->bsize[0] = 512;
    r->count = 8 | DRV_CNT_WMULTI;      /* bis 8 Bloecke je Auftrag       */
    dputs("  RAM-Platte mit 64 KB\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_READ:
    case DRV_WRITE:
        block(r);
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_DISK, DRVB_OTHER, DRVF_FLUSH | DRVF_SUSPEND | DRVF_DEINIT,
                     "RAM-Platte 64 KB", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_FLUSH:                     /* Schreib-Cache des Geraets      */
    case DRV_SUSPEND:                   /* der Inhalt bleibt im Speicher  */
    case DRV_RESUME:
    case DRV_DEINIT:                    /* den Speicher gibt der Kernel   */
        r->status = DRV_OK;             /* frei                           */
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
