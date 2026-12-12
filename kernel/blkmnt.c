/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.1 - Partitionen einhaengen (KTEXT2; aus kernel.c, dort war das
 * erste Codesegment voll): mount_disk liest die Partitionstabelle eines
 * Blockgeraets (primaer, dann logische Laufwerke der erweiterten
 * Partition), mount_one haengt eine FAT-Partition ein, nd_free sucht den
 * naechsten freien Buchstaben. Aufrufer: Start, DEVLOAD, LOOP.
 */
#include "kern.h"
#include "ifs.h"
#include "k2.h"

extern signed char subst_drv[NDRIVE];   /* kernel.c                      */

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

static void mount_ent(int dev, unsigned long st, unsigned long sz,
                      unsigned char t, unsigned part)
{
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
   EBR relativ zum Anfang der erweiterten Partition - wie bei MS-DOS) */
void __far mount_disk(int dev)
{
    unsigned char __far *b;
    unsigned char t[4], lt, nt;
    unsigned long st[4], sz[4], ebr, ls, lz, ns;
    int i, n;

    if (blk[dev].bsize != 512)
        return;                         /* CD-ROM: siehe cd_drives()    */
    if (IS_REM(dev)) {                  /* Wechselplatte: ein Buchstabe, */
        if (nd_free()) {                /* eingehaengt wird bei Bedarf   */
            vol[next_drive].blk = dev;  /* (fat.c revalidate)            */
            vol[next_drive].drv = &fat_driver;
            vol[next_drive].present = 1;
            vol_present(next_drive++);
        }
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
