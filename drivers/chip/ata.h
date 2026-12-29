/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - IDE-Platten (ATA) und CD-Laufwerke (ATAPI), gemeinsam fuer 6.9
 * und 7.x (Regeln in hw.h). Vorher zwei Treiber: IDE.SYS der 6.x und
 * kernel7/drivers/ide.c. Die 5.x behaelt ihren eigenen.
 *
 * Der Kern kennt die Register, die Befehle und ihre Adressen (CHS, 28 und 48
 * Bit), wertet IDENTIFY aus und bedient den Busmaster (SFF-8038i). Er wartet
 * nie. Die Huelle wartet, zaehlt Fristen, wiederholt und sperrt den Kanal:
 *
 *   ata_pick          Laufwerk waehlen
 *   (warten, bis ATA_BSY weg ist; ATA_ERR stammt vom vorigen Befehl)
 *   ata_rw ...        Register setzen, Befehl geben
 *   (warten auf ATA_DRQ oder das Ende, Daten ueber Register ATA_DATA)
 *
 * Nach jedem Befehl gilt der Status erst nach 400 ns; das machen die
 * Funktionen hier selbst (ata_settle).
 */
#ifndef CHIP_ATA_H
#define CHIP_ATA_H

#include "hw.h"

#define ATA_DATA    0
#define ATA_ERROR   1                   /* geschrieben: FEATURES          */
#define ATA_COUNT   2
#define ATA_SECT    3
#define ATA_CYL_LO  4
#define ATA_CYL_HI  5
#define ATA_DRIVE   6
#define ATA_STATUS  7                   /* lesen quittiert den Interrupt  */
#define ATA_CMD     7

#define ATA_BSY     0x80
#define ATA_DRDY    0x40
#define ATA_DF      0x20                /* Geraetefehler, nur bei Platten */
#define ATA_DRQ     0x08
#define ATA_ERR     0x01

#define ATA_E_ICRC  0x80                /* Fehlerregister: Pruefsumme     */
#define ATA_E_ABRT  0x04                /* Befehl abgelehnt               */

/* Busmaster, je Kanal acht Ports ab BAR 4 */
#define ATA_BM_CMD  0                   /* 1 los, 8 in den Speicher       */
#define ATA_BM_ST   2
#define ATA_BM_TAB  4
#define ATA_BM_RUN  0x01
#define ATA_BM_ERR  0x02                /* beide loescht eine 1           */
#define ATA_BM_IRQ  0x04
#define ATA_BM_KEEP 0x60                /* Merker des BIOS je Laufwerk    */

/* Die letzte Nummer, die 28 Bit erreichen, zaehlt schon zu den hohen:
   manche Platten lehnen sie mit den alten Befehlen ab                    */
#define ATA_LBA28   0x0FFFFFFFUL

/* ein Kanal */
struct ata {
    hwreg_t base, ctl;                  /* Befehle; Steuerregister (gelesen:
                                           Status ohne Quittung)          */
    hwreg_t bm;                         /* Busmaster, 0 = keiner          */
    uint8_t cmd64x;                     /* CMD 646 bis 649: Merker dieses
                                           Kanals in MRDMODE (bm + 1)     */
};

#define ATA_NONE    0                   /* ata_ident                      */
#define ATA_DISK    1
#define ATA_CDROM   2
#define ATA_OTHER   3                   /* ATAPI, aber keine CD           */

#define ATA_CHS     0                   /* addr                           */
#define ATA_LBA     1
#define ATA_LBA48   2

/* ein Laufwerk */
struct ata_dev {
    uint8_t  sel;                       /* A0h Master, B0h Slave          */
    uint8_t  addr;                      /* ATA_CHS, ATA_LBA, ATA_LBA48    */
    uint8_t  geo;                       /* CHS: Geometrie ist eingestellt */
    uint8_t  multi;                     /* Sektoren je Interrupt, kann    */
    uint8_t  flush;                     /* FLUSH CACHE: 0 nicht gemeldet, 1
                                           ja, 2 auch mit 48 Bit          */
    uint8_t  mode;                      /* eingestellte DMA-Art, Wert fuer
                                           SET FEATURES: 20h + n Multiword,
                                           40h + n UDMA; 0 = keine        */
    uint8_t  mwdma, udma;               /* moegliche Arten, Bit n         */
    uint16_t cyls, heads, spt;
    uint16_t sec, head;                 /* Ablage von ata_rw              */
    uint32_t blocks, blocks_hi;         /* Sektoren zu 512 Byte           */
};

/* 400 ns, bis der Status gilt: viermal lesen, ohne zu quittieren */
static void ata_settle(struct ata *a)
{
    hw_rd8(a->ctl, 0);
    hw_rd8(a->ctl, 0);
    hw_rd8(a->ctl, 0);
    hw_rd8(a->ctl, 0);
}

static void ata_pick(struct ata *a, struct ata_dev *d)
{
    hw_wr8(a->base, ATA_DRIVE, d->sel);
    ata_settle(a);
}

/* einfacher Befehl an das gewaehlte Laufwerk */
static void ata_cmd(struct ata *a, uint8_t cmd)
{
    hw_wr8(a->base, ATA_CMD, cmd);
    ata_settle(a);
}
#define ata_identify(a)     ata_cmd(a, 0xEC)
#define ata_identify_cd(a)  ata_cmd(a, 0xA1)

/* INITIALIZE DRIVE PARAMETERS: Koepfe und Sektoren je Spur, damit Laufwerk
   und Treiber gleich zaehlen. Ein Reset kann sie vergessen: dann traefe
   jeder Sektor daneben                                                   */
static void ata_setgeo(struct ata *a, struct ata_dev *d)
{
    hw_wr8(a->base, ATA_DRIVE, d->sel | ((d->heads - 1) & 0x0F));
    hw_wr8(a->base, ATA_COUNT, d->spt);
    ata_cmd(a, 0x91);
}

/* SET FEATURES, Betriebsart m (wie ata_dev.mode) */
static void ata_setmode(struct ata *a, uint8_t m)
{
    hw_wr8(a->base, ATA_ERROR, 3);
    hw_wr8(a->base, ATA_COUNT, m);
    ata_cmd(a, 0xEF);
}

static void ata_setmulti(struct ata *a, uint8_t n)
{
    hw_wr8(a->base, ATA_COUNT, n);
    ata_cmd(a, 0xC6);
}

/* Schreibpuffer leeren. Alte Platten lehnen es ab (ATA_E_ABRT), die haben
   auch keinen, der laenger wartet                                        */
static void ata_flush(struct ata *a, struct ata_dev *d)
{
    ata_cmd(a, d->flush > 1 ? 0xEA : 0xE7);
}

#define ATA_PIO     0                   /* ein Sektor je Interrupt        */
#define ATA_MULTI   1                   /* ata_setmulti                   */
#define ATA_DMA     2
#define ATA_READ    0
#define ATA_WRITE   1
/* n (1 bis 256) Sektoren ab hi:lba lesen oder schreiben. Vorher ata_pick und
   warten. 0 = Befehl ist draussen, 1 = Sektor gibt es nicht (nur CHS).
   Nummern mit 48 Bit nur, wo 28 nicht reichen: der kuerzere Befehl kostet
   vier Zugriffe weniger                                                  */
static int ata_rw(struct ata *a, struct ata_dev *d, uint32_t lba, uint16_t hi,
                  uint16_t n, uint8_t how, uint8_t write)
{
    /* 28 Bit lesen, schreiben, 48 Bit lesen, schreiben */
    static const uint8_t cmds[3][4] = {
        { 0x20, 0x30, 0x24, 0x34 }, { 0xC4, 0xC5, 0x29, 0x39 },
        { 0xC8, 0xCA, 0x25, 0x35 }
    };
    hwreg_t b = a->base;
    uint32_t t;
    uint16_t cyl;
    uint8_t ext = 0;

    if (d->addr == ATA_CHS) {
        cyl = (uint16_t)(lba >> 16);        /* Spur = lba / spt           */
        t = hw_div16((uint32_t)(cyl % d->spt) << 16 | (uint16_t)lba, d->spt);
        d->sec = (uint16_t)(t >> 16);
        t = (uint32_t)(cyl / d->spt) << 16 | (uint16_t)t;
        cyl = (uint16_t)(t >> 16);
        if (cyl >= d->heads)
            return 1;                       /* ueber 65535 Zylinder       */
        t = hw_div16(t, d->heads);
        d->head = (uint16_t)(t >> 16);
        cyl = (uint16_t)t;
        if (cyl >= d->cyls || hi)
            return 1;
        hw_wr8(b, ATA_DRIVE, d->sel | d->head);
        hw_wr8(b, ATA_COUNT, n);
        hw_wr8(b, ATA_SECT, d->sec + 1);
        hw_wr8(b, ATA_CYL_LO, cyl);
        hw_wr8(b, ATA_CYL_HI, cyl >> 8);
    } else {
        ext = d->addr == ATA_LBA48 && (hi || lba > ATA_LBA28 - n) ? 2 : 0;
        if (ext) {                          /* jedes Register zweimal,    */
            hw_wr8(b, ATA_DRIVE, d->sel | 0x40);    /* oben zuerst        */
            hw_wr8(b, ATA_COUNT, n >> 8);
            hw_wr8(b, ATA_SECT, lba >> 24);
            hw_wr8(b, ATA_CYL_LO, hi);
            hw_wr8(b, ATA_CYL_HI, hi >> 8);
        } else
            hw_wr8(b, ATA_DRIVE, d->sel | 0x40 | ((uint8_t)(lba >> 24) & 15));
        hw_wr8(b, ATA_COUNT, n);
        hw_wr8(b, ATA_SECT, lba);
        hw_wr8(b, ATA_CYL_LO, lba >> 8);
        hw_wr8(b, ATA_CYL_HI, lba >> 16);
    }
    ata_settle(a);
    ata_cmd(a, cmds[how][ext + write]);
    return 0;
}

/* --- ATAPI -------------------------------------------------------------- */

/* Paket ankuendigen, das Laufwerk liefert hoechstens max Byte je Stueck.
   Vorher ata_pick und warten, danach auf ATA_DRQ warten, dann ata_cdb    */
static void ata_packet(struct ata *a, uint16_t max)
{
    hw_wr8(a->base, ATA_ERROR, 0);          /* ohne DMA                   */
    hw_wr8(a->base, ATA_CYL_LO, max);
    hw_wr8(a->base, ATA_CYL_HI, max >> 8);
    ata_cmd(a, 0xA0);
}

#define ata_cdb(a, p)   hw_outs16((a)->base, p, 6)      /* 12 Byte        */

/* so viele Byte liefert es gerade (ATA_DRQ steht) */
static uint16_t ata_bytes(struct ata *a)
{
    uint16_t n = hw_rd8(a->base, ATA_CYL_LO);
    return n | (uint16_t)hw_rd8(a->base, ATA_CYL_HI) << 8;
}

/* --- Busmaster ---------------------------------------------------------- */

/* Ein Stueck Speicher in die Tabelle t (je Eintrag zwei Doppelworte), ab
   Eintrag k; neues k. Kein Eintrag geht ueber eine Grenze von 64 KB, Laenge
   0 heisst 64 KB. Zuletzt ata_prd_end                                    */
static uint16_t ata_prd(uint32_t HWPTR t, uint16_t k, uint32_t phys, uint32_t len)
{
    uint32_t m;
    while (len) {
        m = 0x10000UL - (phys & 0xFFFFUL);
        if (m > len)
            m = len;
        t[k * 2] = phys;
        t[k * 2 + 1] = m & 0xFFFFUL;
        k++;
        phys += m;
        len -= m;
    }
    return k;
}

#define ata_prd_end(t, k)   ((t)[(k) * 2 - 1] |= 0x80000000UL)

/* Tabelle und Richtung einstellen, dann ata_rw(ATA_DMA), dann ata_dma_go */
static void ata_dma_set(struct ata *a, uint32_t table, uint8_t write)
{
    hw_wr8(a->bm, ATA_BM_CMD, 0);
    hw_wr8(a->bm, ATA_BM_ST, (hw_rd8(a->bm, ATA_BM_ST) & ATA_BM_KEEP) |
           ATA_BM_ERR | ATA_BM_IRQ);
    hw_wr32(a->bm, ATA_BM_TAB, table);
    hw_wr8(a->bm, ATA_BM_CMD, write ? 0 : 8);
}

static void ata_dma_go(struct ata *a, uint8_t write)
{
    hw_wr8(a->bm, ATA_BM_CMD, write ? 1 : 9);
}

/* Auftrag zu Ende oder aufgegeben: anhalten. 0 = der Controller hat alles
   uebertragen, sonst ATA_BM_RUN (zu wenig) oder ATA_BM_ERR. Der Status des
   Laufwerks zaehlt ausserdem                                             */
static uint8_t ata_dma_end(struct ata *a, uint8_t write)
{
    uint16_t i;
    uint8_t s;
    for (i = 0; i < 1000 && (hw_rd8(a->bm, ATA_BM_ST) & ATA_BM_RUN); i++)
        ;                                   /* die letzten Byte           */
    s = hw_rd8(a->bm, ATA_BM_ST);           /* vor dem Anhalten: danach ist
                                               ATA_BM_RUN immer weg       */
    hw_wr8(a->bm, ATA_BM_CMD, write ? 0 : 8);
    hw_wr8(a->bm, ATA_BM_ST, (s & ATA_BM_KEEP) | ATA_BM_ERR | ATA_BM_IRQ);
    return s & (ATA_BM_RUN | ATA_BM_ERR);
}

/* --- Interrupt und Reset ------------------------------------------------ */

/* aus der Interruptroutine: quittieren. shared: die Leitung gehoert einem
   PCI-Geraet, das den Interrupt im Busmaster festhaelt. Waehrend der DMA
   wertet ata_dma_end dessen Status aus                                   */
static void ata_ack(struct ata *a, uint8_t shared)
{
    hw_rd8(a->base, ATA_STATUS);
    if (!shared || !a->bm)
        return;
    if (a->cmd64x)
        hw_wr8(a->bm, 1, (hw_rd8(a->bm, 1) & 0xF3) | a->cmd64x);
    if (!(hw_rd8(a->bm, ATA_BM_CMD) & 1))
        hw_wr8(a->bm, ATA_BM_ST, (hw_rd8(a->bm, ATA_BM_ST) & ATA_BM_KEEP) | ATA_BM_IRQ);
}

/* Interrupt des Kanals an oder aus. Bit 3 wie das AT-BIOS (WD1003: mehr als
   acht Koepfe)                                                           */
static void ata_irq(struct ata *a, uint8_t on)
{
    hw_wr8(a->ctl, 0, on ? 0x08 : 0x0A);
}

/* Reset beider Laufwerke am Kanal, danach ohne Interrupt. Dann 150 ms Ruhe,
   danach darf ein Laufwerk bis zu 31 s brauchen. Geometrie, Sektoren je
   Interrupt und Betriebsart sind neu einzustellen                        */
static void ata_reset(struct ata *a)
{
    uint8_t i;
    if (a->bm) {
        hw_wr8(a->bm, ATA_BM_CMD, 0);
        hw_wr8(a->bm, ATA_BM_ST, (hw_rd8(a->bm, ATA_BM_ST) & ATA_BM_KEEP) |
               ATA_BM_ERR | ATA_BM_IRQ);
    }
    hw_wr8(a->ctl, 0, 0x0E);
    for (i = 0; i < 16; i++)                /* mindestens 5 us            */
        ata_settle(a);
    hw_wr8(a->ctl, 0, 0x0A);
}

#ifdef HW_ITEXT
#pragma code_seg("ITEXT", "ICODE")
#endif

/* hoechstes gesetztes Bit */
static uint8_t ata_top(uint8_t v)
{
    uint8_t n = 0;
    while (v >>= 1)
        n++;
    return n;
}

/* Groesse aus der Geometrie, 0 = die gibt es nicht */
static uint32_t ata_chssize(struct ata_dev *d)
{
    if (!d->cyls || !d->heads || d->heads > 16 || !d->spt || d->spt > 255)
        return 0;
    return hw_mul16(d->heads * d->spt, d->cyls);
}

/* Antwort auf IDENTIFY (id: 256 Worte) nach d; sel bleibt. ATA_*: was es
   ist. Bei ATA_CHS mit geo == 0 nennt die Platte keine gueltige aktuelle
   Geometrie, dann ist es die aus dem Kopf der Antwort: das BIOS kann eine
   andere eingestellt haben (ESDI)                                        */
static uint8_t ata_ident(struct ata_dev *d, const uint16_t HWPTR id)
{
    uint8_t v;

    d->addr = ATA_LBA;
    d->geo = d->flush = d->mode = d->mwdma = d->udma = 0;
    d->multi = 1;
    d->cyls = d->heads = d->spt = 0;
    d->blocks = d->blocks_hi = 0;
    /* CompactFlash nennt sich 848Ah, ist aber eine gewoehnliche Platte    */
    if ((id[0] & 0x8000) && id[0] != 0x848A)    /* Paketgeraet; 12 Byte je */
        return id[0] & 0x4000 ? ATA_NONE    /* Paket                      */
             : ((id[0] >> 8) & 0x1F) != 5 || (id[0] & 3) ? ATA_OTHER : ATA_CDROM;
    /* groessere Sektoren als 512 Byte */
    if ((id[106] & 0xD000) == 0x5000)
        return ATA_NONE;

    v = (uint8_t)id[47];
    if (v > 16)
        v = 16;
    if (v && !(v & (v - 1)))
        d->multi = v;
    /* 83 gilt mit 14/15 = 01: Bit 10 48 Bit, 12 und 13 FLUSH CACHE       */
    if ((id[83] & 0xD000) == 0x5000)
        d->flush = (id[83] & 0x2400) == 0x2400 ? 2 : 1;
    if (id[49] & 0x0100) {
        d->mwdma = id[63] & 7;
        v = (id[63] >> 8) & 7;
        if (v)
            d->mode = 0x20 | ata_top(v);
        if (id[53] & 4) {
            d->udma = id[88] & 0x7F;
            v = (id[88] >> 8) & 0x7F;
            if (v)
                d->mode = 0x40 | ata_top(v);
        }
    }
    if (id[49] & 0x0200) {
        d->blocks = id[60] | (uint32_t)id[61] << 16;
        if ((id[83] & 0xC400) == 0x4400) {
            uint32_t n = id[100] | (uint32_t)id[101] << 16;
            uint32_t h = id[102] | (uint32_t)id[103] << 16;
            if (h || n >= d->blocks) {
                d->blocks = n;
                d->blocks_hi = h;
                d->addr = ATA_LBA48;
            }
        }
        if (d->blocks || d->blocks_hi)
            return ATA_DISK;
    }
    d->addr = ATA_CHS;
    if ((id[53] & 1) && id[54] && id[55] && id[56]) {
        d->cyls = id[54];
        d->heads = id[55];
        d->spt = id[56];
        d->geo = 1;
    } else {
        d->cyls = id[1];
        d->heads = id[3];
        d->spt = id[6];
    }
    d->blocks = ata_chssize(d);
    return ATA_DISK;
}

#ifdef HW_ITEXT
#pragma code_seg("_TEXT", "CODE")
#endif

#endif
