/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.1 - Partitionen einhaengen (KTEXT4; aus kernel.c, dort war das
 * erste Codesegment voll): mount_disk liest die Partitionstabelle eines
 * Blockgeraets (primaer, dann logische Laufwerke der erweiterten
 * Partition), mount_one haengt eine FAT-Partition ein, nd_free sucht den
 * naechsten freien Buchstaben. Aufrufer: Start, DEVLOAD, LOOP.
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "task.h"
#include "../include/fapi_abi.h"
#include "gpt.h"
#include "k2.h"

extern signed char subst_drv[NDRIVE], join_drv[NVOL];   /* kernel.c      */

static unsigned rd16(unsigned sel, unsigned off)
{
    return *(unsigned __far *)MK_FP(sel, off);
}

/* Partitionstabelle lesen und FAT-Partitionen als C:, D:, ... einhaengen */
int next_drive = 2;

#define IS_FATPART(t) ((t) == 0x01 || (t) == 0x04 || (t) == 0x06 || (t) == 0x0E || \
                       (t) == 0x0B || (t) == 0x0C)   /* FAT32 (CHS, LBA) */
#define IS_EXTPART(t) ((t) == 0x05 || (t) == 0x0F)
/* 6.6: andere Partitionen (HPFS 07h ...) fragen die IFS-Module (modfs.c);
   mods_only: nur diese, FAT ist schon eingehaengt (mount_mods) */
static unsigned char mods_only;
void __far mount_one(int dev, unsigned long start, unsigned long size,
                      unsigned char type, unsigned part);
int __far nd_free(void);
int __far mod_rawok(int dev, unsigned long st, unsigned long sz, unsigned char t);

/* Neu einlesen im Betrieb (DRVL_RESCAN): scan_on = nur vergleichen, welche
   Laufwerke es auf der Platte noch gibt (Bit je Laufwerk in scan_seen) */
static unsigned char scan_on;
static unsigned long scan_seen;

static void mount_ent(int dev, unsigned long st, unsigned long sz,
                      unsigned char t, unsigned part)
{
    int v;
    for (v = 2; st && v < NVOL; v++)    /* schon eingehaengt?            */
        if ((vol[v].used || vol[v].present) && vol[v].blk == dev && vol[v].start == st) {
            /* verlaengert (gleicher Anfang, dahinter mehr): bleibt samt
               Buchstabe eingehaengt, auch wenn es benutzt wird - das
               Dateisystem kennt seine eigene Groesse (DISKMAN, 6.7) */
            if (!scan_on) {
                vol[v].part = (unsigned char)part;
                vol[v].psize = sz;
                vol[v].ptype = t;
            } else if (sz >= vol[v].psize &&
                       (vol[v].ptype == t || (sz > vol[v].psize && IS_FATPART(t) &&
                                              IS_FATPART(vol[v].ptype))))
                scan_seen |= 1UL << v;
            return;
        }
    if (scan_on)
        return;
    if (IS_FATPART(t)) {
        if (!mods_only)
            mount_one(dev, st, sz, t, part);
    } else if (t && !IS_EXTPART(t) && sz) {
        /* 07h ohne passendes Modul: vielleicht FAT (FORMAT /FS:FAT auf
           einer HPFS-Partition) - nur behalten, wenn FAT sie annimmt */
        if (mod_part(dev, st, sz, t, part) && (t == 0x07 || t == 0x83) && !mods_only &&
            nd_free()) {
            int d = next_drive;
            mount_one(dev, st, sz, t, part);
            /* leer (frisch mit FDISK als HPFS angelegt, kein Bootsektor):
               Buchstabe ohne Dateisystem behalten wie bei FAT, damit
               FORMAT x: /FS:HPFS geht (vom Nutzer gemeldet, 10.12.2026);
               fremde 07h-Partitionen (NTFS, OS/2) bekommen keinen; 83h
               nur ganz leer (FORMAT x: /FS:EXT2, 6.6) */
            if (!vol[d].used && !mod_rawok(dev, st, sz, t)) {
                vol[d].present = 0;
                vol[d].drv = 0;
                next_drive = d;
            }
        }
    }
}

static unsigned long rd32(unsigned sel, unsigned off)
{
    return rd16(sel, off) | ((unsigned long)rd16(sel, off + 2) << 16);
}

/* naechster freier Buchstabe (zur Laufzeit liegen dazwischen SUBST-
   Laufwerke oder Luecken) -> 0, wenn keiner mehr frei ist */
int __far nd_free(void)
{
    while (next_drive < NDRIVE && (vol[next_drive].used || vol[next_drive].present ||
                                   subst_drv[next_drive] >= 0 || next_drive == PRE_DRIVE))
        next_drive++;
    return next_drive < NDRIVE;
}

void __far mount_one(int dev, unsigned long start, unsigned long size,
                      unsigned char type, unsigned part)
{
    if (!nd_free())
        return;
    vol[next_drive].psize = size;
    ifs_mount(next_drive, dev, start, &fat_driver);  /* auch unformatiert:
                                       Buchstabe fuer FORMAT    */
    vol[next_drive].present = 1;
    vol[next_drive].ptype = type;
    vol[next_drive].part = (unsigned char)part;
    next_drive++;
}

/* Partitionen einer Platte: erst die primaeren (FAT), dann die logischen
   Laufwerke in einer erweiterten Partition (05h/0Fh, Kette von EBRs: im
   EBR Eintrag 1 = logisches Laufwerk relativ zum EBR, Eintrag 2 = naechster
   EBR relativ zum Anfang der erweiterten Partition - wie bei MS-DOS).
   Hat die Platte eine GPT, zaehlen nur deren Eintraege (gpt.c). */
void __far mount_disk(int dev)
{
    unsigned char __far *b;
    unsigned char t[4], lt, nt;
    unsigned long st[4], sz[4], ebr, ls, lz, ns;
    struct gpt g;
    int i, n;

    if (blk[dev].bsize != 512)
        return;                         /* CD-ROM: siehe cd_drives()    */
    if (IS_HOT(dev))                    /* USB-Stick: Buchstabe erst,    */
        return;                         /* wenn er steckt (hot_scan)     */
    if (IS_REM(dev)) {                  /* Wechselplatte: ein Buchstabe, */
        if (nd_free()) {                /* eingehaengt wird bei Bedarf   */
            vol[next_drive].blk = dev;  /* (fat.c revalidate)            */
            vol[next_drive].drv = &fat_driver;
            vol[next_drive].present = 1;
            vol_present(next_drive++);
        }
        return;
    }
    if (gpt_open(dev, &g)) {            /* 6.7: GPT statt MBR            */
        for (i = 0; i < g.n && next_drive < NDRIVE; i++)
            if (gpt_entry(&g, (unsigned)i))
                mount_ent(dev, g.start, g.size, g.type, GPT_PART + (unsigned)i);
        return;
    }
    if (blk_read(dev, 0))
        return;
    b = MK_FP(DMABUF, 0);
    if (b[510] != 0x55 || b[511] != 0xAA)
        return;
    for (i = 0; i < 4; i++) {           /* Tabelle merken (ifs_mount    */
        t[i] = b[0x1BE + 16 * i + 4];   /* benutzt DMABUF)              */
        st[i] = rd32(DMABUF, 0x1BE + 16 * i + 8);
        sz[i] = rd32(DMABUF, 0x1BE + 16 * i + 12);
    }
    for (i = 0; i < 4 && next_drive < NDRIVE; i++)
        mount_ent(dev, st[i], sz[i], t[i], (unsigned)i + 1);
    for (i = 0; i < 4; i++) {
        if (!IS_EXTPART(t[i]))
            continue;
        ebr = st[i];
        for (n = 0; n < 24 && next_drive < NDRIVE; n++) {
            if (blk_read(dev, ebr))
                break;
            b = MK_FP(DMABUF, 0);
            if (b[510] != 0x55 || b[511] != 0xAA)
                break;
            lt = b[0x1BE + 4];
            ls = rd32(DMABUF, 0x1BE + 8);
            lz = rd32(DMABUF, 0x1BE + 12);
            nt = b[0x1CE + 4];
            ns = rd32(DMABUF, 0x1CE + 8);
            if (lz)
                mount_ent(dev, ebr + ls, lz, lt, 5 + (unsigned)n);
            if (!IS_EXTPART(nt) || !ns)
                break;
            ebr = st[i] + ns;
        }
    }
}


/* Partitionstabelle der Platte dev im Betrieb neu einlesen (DRVL_RESCAN,
   CFDISK): Laufwerke, deren Partition nicht mehr (oder anders) in der
   Tabelle steht, abmelden, neue einhaengen; Unveraendertes und Verlaen-
   gertes behaelt seinen Buchstaben. Wird eines der wegfallenden benutzt, bleibt alles beim
   Alten. Wechselplatten haengt schon vol_reset beim Schliessen um. */
unsigned __far kf_drv_busy(int d);      /* kernel.c                       */

unsigned __far part_rescan(int dev)
{
    unsigned long m = 0;
    unsigned k, r;
    int v;

    if (blk[dev].bsize != 512 || IS_REM(dev) || IS_HOT(dev))
        return 0;
    for (k = 1; k < nfiles; k++)        /* noch gesperrt (DosOpenDisk)?   */
        if (files[k].refs && files[k].kind == OF_DASD && files[k].pipe &&
            files[k].f.attr == DASD_DISK && files[k].f.drive == dev)
            return FAPI_ERR_INUSE;
    if (blk_read(dev, 0))
        return FAPI_ERROR;
    scan_seen = 0;
    scan_on = 1;
    next_drive = 2;
    mount_disk(dev);
    scan_on = 0;
    for (v = 2; v < NVOL; v++)
        if ((vol[v].used || vol[v].present) && vol[v].blk == dev && !((scan_seen >> v) & 1)) {
            if ((r = kf_drv_busy(v)) != 0)
                return r;
            m |= 1UL << v;
        }
    for (v = 2; v < NVOL; v++)
        if ((m >> v) & 1)
            vol_drop(v);
    next_drive = 2;                     /* Luecken zuerst                 */
    mount_disk(dev);
    return 0;
}

/* Liegt einer der n Sektoren ab lba in einem eingehaengten, nicht gesperrten
   Laufwerk? (DRV_OPEN_TABLE: Partitionstabellen aendern, waehrend andere
   Laufwerke der Platte benutzt werden) */
int __far vol_covers(int dev, unsigned long lba, unsigned n)
{
    int v;
    for (v = 0; v < NVOL; v++)
        if ((vol[v].used || vol[v].present) && vol[v].blk == dev && !vol[v].locked &&
            (!vol[v].psize || (lba + n > vol[v].start && lba < vol[v].start + vol[v].psize)))
            return 1;
    return 0;
}

/* Partition im Laufwerk from auf den freien Buchstaben to legen (DRVL_ASSIGN,
   DISKMAN) bzw. mit to = ASSIGN_NONE auf einen verdeckten Platz: sie
   bleibt eingehaengt, hat aber keinen Buchstaben mehr. Gilt bis zum
   naechsten Start; dauerhaft macht es MOUNT= in der CONFIG.SYS. */
unsigned __far vol_assign(unsigned from, unsigned to)
{
    unsigned r;

    if (from < 2 || from >= NVOL || !(vol[from].used || vol[from].present) ||
        !vol[from].part || IS_REM(vol[from].blk) || join_drv[from] >= 0)
        return FAPI_ERROR;
    if (from == to || (to == ASSIGN_NONE && from >= NDRIVE))
        return 0;
    if ((r = kf_drv_busy((int)from)) != 0)
        return r;
    if (to == ASSIGN_NONE) {
        for (to = VOL_MNT; to < NVOL && (vol[to].used || vol[to].present); to++)
            ;
        if (to >= NVOL)
            return FAPI_ERR_FULL;
    } else if (to < 2 || to >= PRE_DRIVE)
        return FAPI_ERROR;
    else if (vol[to].used || vol[to].present || subst_drv[to] >= 0)
        return FAPI_ERR_EXIST;
    vol_swap((int)from, (int)to);
    return 0;
}

/* 6.6: nach dem Laden eines IFS-Moduls (IFS= nach DEVICE=, DEVLOAD) die
   Partitionen aller Platten noch einmal den Modulen anbieten */
void __far mount_mods(void)
{
    int dev;
    mods_only = 1;
    for (dev = 1; dev < nblk; dev++)
        if (blk[dev].bsize == 512 && !IS_REM(dev) && !IS_FLOPPY(dev))
            mount_disk(dev);
    mods_only = 0;
}


/* ---- USB-Sticks: Buchstaben bei Bedarf (6.6, DRV_BS_HOTPLUG) ----------
   Wunsch des Nutzers (17.12.2026), wie Windows 9x/NT: ein leerer USB-
   Anschluss hat keinen Buchstaben. Steckt ein Stick, bekommt er den
   ersten freien Buchstaben hinter den festen Laufwerken (Platten, CD,
   Stand am Ende des Starts); nach EJECT oder Abziehen ist er wieder frei.
   Gefragt wird, wenn jemand einen Buchstaben ohne Laufwerk anspricht
   (vol_present in fat.c: CMD "F:", DIR, Dateimanager, DOS-Box) - der
   Treiber hoechstens einmal je Sekunde (rem_media). */
unsigned char hot_on;
static unsigned char hot_busy, hot_base = 2;

static char hot_msg[40];

static void hot_log(int d, const char *what)
{
    char *p = hot_msg;
    const char *q = what;
    *p++ = (char)('A' + d);
    *p++ = ':';
    *p++ = ' ';
    while (*q)
        *p++ = *q++;
    *p++ = '\n';
    klog(KDATA, (unsigned)hot_msg, (unsigned)(p - hot_msg));
}

/* Ende des Starts: Grenze merken, gesteckte Sticks einhaengen */
void __far hot_start(void)
{
    int d;
    for (d = 2; d < NDRIVE; d++)
        if ((vol[d].used || vol[d].present) && !IS_PRE(d) &&
            !(vol[d].present && IS_HOT(vol[d].blk)))
            hot_base = (unsigned char)(d + 1);
    hot_on = 1;
    hot_scan();
}

void __far hot_scan(void)
{
    int dev, d;

    if (!hot_on || hot_busy)
        return;
    hot_busy = 1;
    for (dev = 1; dev < nblk; dev++) {
        if (!IS_HOT(dev))
            continue;
        for (d = 2; d < NVOL && !((vol[d].present || vol[d].used) && vol[d].blk == dev); d++)
            ;
        if (d < NVOL)
            continue;                   /* hat einen Buchstaben           */
        blk_media(dev);
        if (blk_nomedia(dev))
            continue;
        for (d = hot_base; d < NDRIVE && (vol[d].used || vol[d].present ||
                                          subst_drv[d] >= 0 || d == PRE_DRIVE); d++)
            ;
        if (d >= NDRIVE)
            break;
        vol[d].blk = dev;
        vol[d].drv = &fat_driver;
        vol[d].used = 0;
        vol[d].locked = 0;
        vol[d].in_use = 0;
        vol[d].present = 1;
        vol_present(d);                 /* einhaengen (FAT oder Modul)    */
        hot_log(d, "USB-Stick eingeh\x84ngt");
    }
    hot_busy = 0;
}

/* Buchstaben des Sticks dev freigeben (abgezogen, EJECT) - nicht, solange
   darauf Dateien offen sind. Ohne Dateitabelle (CONFIG.SYS) ist keine
   offen: bis 02.01.2027 kam sie erst nach hot_start, und wer den Stick
   waehrend des Starts abzog, bekam hier eine Panik (Zugriff ueber
   Selektor 0; QEMU laesst ihn durch) */
void __far hot_drop(int dev)
{
    int d;
    unsigned k;

    for (d = 2; d < NVOL; d++) {
        if (!(vol[d].present || vol[d].used) || vol[d].blk != dev)
            continue;
        for (k = 1; files && k < nfiles; k++)
            if (files[k].refs && (files[k].kind == OF_FILE || files[k].kind == OF_DASD) &&
                files[k].f.drive == d)
                break;
        if (files && k < nfiles)
            continue;
        vol[d].used = 0;
        vol[d].present = 0;
        vol[d].locked = 0;
        vol[d].in_use = 0;
        vol[d].drv = 0;
        hot_log(d, "USB-Stick abgemeldet");
    }
    if (blk_nomedia(dev))               /* sonst zeigt FDISK den leeren   */
        blk[dev].blocks = 0;            /* Platz weiter (rem_media setzt  */
                                        /* die Groesse beim Einstecken)   */
}
