/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.1 - Partitionen einhaengen (KTEXT2; aus kernel.c, dort war das
 * erste Codesegment voll; 5.x seit 14.12.2026 in KTEXT3, ohne FAT32): mount_disk liest die Partitionstabelle eines
 * Blockgeraets (primaer, dann logische Laufwerke der erweiterten
 * Partition), mount_one haengt eine FAT-Partition ein, nd_free sucht den
 * naechsten freien Buchstaben. Aufrufer: Start, DEVLOAD, LOOP.
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "k2.h"                         /* KTEXT3, k2.h zuletzt           */

extern signed char subst_drv[NDRIVE];   /* kernel.c                      */

static unsigned rd16(unsigned sel, unsigned off)
{
    return *(unsigned __far *)MK_FP(sel, off);
}

/* Partitionstabelle lesen und FAT-Partitionen als C:, D:, ... einhaengen */
int next_drive = 2;

#define IS_FATPART(t) ((t) == 0x01 || (t) == 0x04 || (t) == 0x06 || (t) == 0x0E)
#define IS_EXTPART(t) ((t) == 0x05 || (t) == 0x0F)
/* 6.6: andere Partitionen (HPFS 07h ...) fragen die IFS-Module (modfs.c);
   mods_only: nur diese, FAT ist schon eingehaengt (mount_mods) */
static unsigned char mods_only;

/* Neu einlesen im Betrieb (DRVL_RESCAN): scan_on = nur vergleichen, welche
   Laufwerke es auf der Platte noch gibt (Bit je Laufwerk in scan_seen) */
static unsigned char scan_on;
static unsigned long scan_seen;

static void mount_ent(int dev, unsigned long st, unsigned long sz,
                      unsigned char t, unsigned part)
{
    int v;
    for (v = 2; st && v < NDRIVE; v++)    /* schon eingehaengt?            */
        if ((vol[v].used || vol[v].present) && vol[v].blk == dev && vol[v].start == st) {
            if (scan_on && vol[v].psize == sz && vol[v].ptype == t)
                scan_seen |= 1UL << v;
            else if (!scan_on)
                vol[v].part = (unsigned char)part;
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


/* Partitionstabelle der Platte dev im Betrieb neu einlesen (DRVL_RESCAN,
   CFDISK): Laufwerke, deren Partition nicht mehr (oder anders) in der
   Tabelle steht, abmelden, neue einhaengen; Unveraendertes behaelt seinen
   Buchstaben. Wird eines der wegfallenden benutzt, bleibt alles beim
   Alten. Wechselplatten haengt schon vol_reset beim Schliessen um. */
unsigned __far kf_drv_busy(int d);      /* kernel.c                       */

unsigned __far part_rescan(int dev)
{
    unsigned long m = 0;
    unsigned r;
    int v;

    if (blk[dev].bsize != 512 || IS_REM(dev))
        return 0;
    if (blk_read(dev, 0))
        return FAPI_ERROR;
    scan_seen = 0;
    scan_on = 1;
    next_drive = 2;
    mount_disk(dev);
    scan_on = 0;
    for (v = 2; v < NDRIVE; v++)
        if ((vol[v].used || vol[v].present) && vol[v].blk == dev && !((scan_seen >> v) & 1)) {
            if ((r = kf_drv_busy(v)) != 0)
                return r;
            m |= 1UL << v;
        }
    for (v = 2; v < NDRIVE; v++)
        if ((m >> v) & 1)
            vol_drop(v);
    next_drive = 2;                     /* Luecken zuerst                 */
    mount_disk(dev);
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

/* ---- CONFIG.SYS beim Plattenstart (aus kernel.c, _TEXT war voll) ------ */
extern struct ifsmodent ifsmod[];       /* kernel.c                       */
extern int nifsmod;
int __far kf_boot_vol(void);
int __far kf_load_driver(const char *l, int ifs);
void __far kf_cd_drives(void);
void __far kf_vio_kputs(int s, const char *t);

static char cup(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static void ccopy(char *d, const char *s, unsigned max)
{
    unsigned i;
    for (i = 0; i + 1 < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* DEVICE=/IFS= beim Plattenstart: nicht vorgeladen (Vorladebereich voll)
   -> von der Startpartition, die nach den BASEDEV=-Zeilen eingehaengt ist
   (bei HPFS nach IFS=HPFS.IFS ueber mount_mods). Nur Namen ohne
   Laufwerk; gesucht wie in load_driver: Pfad, \DOS\SYSTEM, \DOS.
   -> Zeile mit "X:\Pfad" oder unveraendert (wie main 1dbc905) */
const char * __far cfg_drvpath(const char *v)
{
    static char out[128], w[72], c[84];     /* FAPI_ARGLEN 128 */
    static struct ifs_file f;
    unsigned k, n, t, bare = 1;
    int d;

    if (!pre_on)
        return v;
    for (n = 0; v[n] && v[n] != ' '; n++)
        if (v[n] == ':')
            return v;                   /* mit Laufwerk: wie geschrieben */
    if (n == 0 || n > 64)
        return v;
    k = 0;
    if (v[0] != '\\')
        w[k++] = '\\';
    for (t = 0; t < n; t++) {
        w[k++] = cup(v[t]);
        if (t && v[t] == '\\')
            bare = 0;
    }
    w[k] = 0;
    if (v[0] == '\\')
        bare = 0;
    if (!ifs_open(PRE_DRIVE, w, &f))
        return v;                       /* vorgeladen                   */
    if ((d = kf_boot_vol()) < 0) {
        if (boot_hpfs == 4) {           /* Setup-CD: jetzt schon einhaengen */
            for (t = 0; t < (unsigned)nifsmod && !(ifsmod[t].classes & IFS_CLASS_CD); t++)
                ;
            if (t == (unsigned)nifsmod)
                kf_load_driver("ISO9660.IFS", 1);
            kf_cd_drives();
        } else
            mount_mods();               /* HPFS: Modul schon geladen?   */
        if ((d = kf_boot_vol()) < 0)
            return v;
    }
    for (t = 0; t < (bare ? 3u : 1u); t++) {
        ccopy(c, t == 0 ? "" : t == 1 ? "\\DOS\\SYSTEM" : "\\DOS", sizeof(c));
        for (k = 0; c[k]; k++)
            ;
        ccopy(c + k, w, sizeof(c) - k);
        if (!ifs_open(d, c, &f)) {
            out[0] = (char)('A' + d);
            out[1] = ':';
            ccopy(out + 2, c, sizeof(out) - 2);
            for (k = 0; out[k]; k++)
                ;
            ccopy(out + k, v + n, sizeof(out) - k);
            return out;
        }
    }
    return v;
}

/* Aktive Zeile IFS=...HPFS.IFS (vorab gesucht)? -> 1 und der Wert (Pfad)
   in out. Wie main 6.6 (17.12.2026, cfgboot.c): config_sys laedt das
   Modul dann vor allen Treibern, HPFS-Partitionen bekommen ihre
   Buchstaben in der Reihenfolge der Platten, nicht erst hinter allen
   FAT-Laufwerken (vom Nutzer gemeldet: Setup-Diskette, HPFS auf Einheit 0
   fehlte, FAT auf Einheit 1 wurde C:). Nicht im Notstart und mit F8;
   [MENU]-Abschnitte beachtet die Suche nicht. */
static int cfg_hpfs_line(unsigned sel, int size, char *out, unsigned max)
{
    static const char nm[] = "HPFS.IFS";
    const char __far *c = (const char __far *)((unsigned long)sel << 16);
    unsigned p = 0, i, b, e, k;
    if (boot_f5 || boot_f8 == 1)
        return 0;
    while (size > 0 && p + 4 <= (unsigned)size) {
        if ((p == 0 || c[p - 1] == '\n') && (c[p] | 32) == 'i' &&
            (c[p + 1] | 32) == 'f' && (c[p + 2] | 32) == 's') {
            for (i = p + 3; i < (unsigned)size && (c[i] == ' ' || c[i] == '\t'); i++)
                ;
            if (i < (unsigned)size && c[i] == '=') {
                while (++i < (unsigned)size && (c[i] == ' ' || c[i] == '\t'))
                    ;
                for (b = e = i; e < (unsigned)size && c[e] > ' '; e++)
                    if (c[e] == '\\' || c[e] == ':')
                        b = e + 1;      /* Anfang des Dateinamens       */
                for (k = 0; k < 8 && b + k < e && cup(c[b + k]) == nm[k]; k++)
                    ;
                if (k == 8 && b + 8 == e && e - i < max) {
                    for (k = 0; i + k < e; k++)
                        out[k] = c[i + k];
                    out[k] = 0;
                    return 1;
                }
            }
        }
        p++;
    }
    return 0;
}

/* Start von HPFS: das Modul vor allen Treibern laden (bis 17.12.2026
   nach den BASEDEV=-Zeilen), nicht erst bei seiner IFS=-Zeile - sonst
   ist C: fuer DEVICE=-Zeilen davor, die nicht mehr vorgeladen sind, noch
   nicht lesbar (cfg_drvpath). Ebenso bei einer aktiven Zeile
   IFS=HPFS.IFS (cfg_hpfs_line). buf: freier Zeilenpuffer (128 Byte),
   sel/size: CONFIG.SYS. -> 1 = selbst geladen, Name in buf */
int __far cfg_hpfs_mod(int ses, unsigned sel, int size, char *buf)
{
    int i;
    if (boot_hpfs == 1)                 /* Start von HPFS; Setup-CD (4)  */
        ccopy(buf, "HPFS.IFS", 128);    /* wie Platte: IFS=HPFS.IFS     */
    else if (!cfg_hpfs_line(sel, size, buf, 128))
        return 0;
    for (i = 0; i < nifsmod && !(ifsmod[i].classes & IFS_CLASS_DISK); i++)
        ;
    if (i == nifsmod) {
        kf_vio_kputs(ses, "\xFE IFS=");
        kf_vio_kputs(ses, buf);
        kf_vio_kputs(ses, "\n");
        kf_load_driver(cfg_drvpath(buf), 1);
        return 1;
    }
    return 0;
}

/* Nach der CONFIG.SYS beim Start von Platte: keiner ihrer Treiber hat die
   Startpartition gefunden, etwa weil die Platte einer virtuellen Maschine
   seit dem Einrichten an einem anderen Controller haengt. Dann die Treiber
   versuchen, die preload() ohne Zeile mitgebracht hat (pre_alt, nur mit PCI).
   Die 6.x liest in dem Fall ueber INT 13h; auf 5.x gibt es das nicht
   (docs/TREIBER.md "Virtuelle Maschinen", 31.12.2026) */
extern unsigned char pre_alt;

void __far boot_disk(int ses)
{
    static const char *const dn[3] = { "IDE.SYS", "AHCI.SYS", "MPTSCSI.SYS" };
    unsigned k;
    int i, dev0;

    if (!pre_on || !pre_alt)
        return;
    mount_mods();
    for (k = 0; k < 3; k++) {
        if (!(pre_alt & 1 << k))
            continue;
        if (kf_boot_vol() >= 0)
            return;
        kf_vio_kputs(ses, "\xFE Startplatte fehlt, versuche ");
        kf_vio_kputs(ses, dn[k]);
        kf_vio_kputs(ses, "\n");
        dev0 = nblk;
        if (kf_load_driver(dn[k], 0) <= 0)
            continue;
        for (i = dev0; i < nblk; i++)
            mount_disk(i);
        mount_mods();
        if (kf_boot_vol() >= 0) {
            kf_vio_kputs(ses, "  Startplatte gefunden. In CONFIG.SYS fehlt: BASEDEV=");
            kf_vio_kputs(ses, dn[k]);
            kf_vio_kputs(ses, " (SETUP /HW)\n");
        }
    }
}

/* Laufwerke mit ihren endgueltigen Buchstaben anzeigen (nach vol_move);
   aus kernel.c (_TEXT voll), Partitionen von IFS-Modulen wie main */
const char __far * __far kf_drv_name(int d);

static void udec(unsigned v, char *b)          /* ohne fuehrende Nullen */
{
    char t[6];
    int i = 0, j = 0;
    do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i)
        b[j++] = t[--i];
    b[j] = 0;
}

static void fcopy(char *d, const char __far *s, unsigned max)
{
    unsigned i;
    for (i = 0; i + 1 < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

const char * __far fd_name(unsigned blocks)
{
    return blocks == 720 ? "360 KB" : blocks == 1440 ? "720 KB" : blocks == 2400 ? "1,2 MB" :
           blocks == 5760 ? "2,88 MB" : "1,44 MB";
}

void __far list_drives(int fd_ok, int ses)
{
    static char msg[80];
    static const unsigned tsize[6] = { 0, 720, 2400, 1440, 2880, 5760 };
    int d, n;
    struct blkdev *b;

    for (d = (boot_drive & 0x80) ? 0 : 1; d < 2; d++)
        if (fd_ok && fd_type(d)) {          /* Diskettenlaufwerke         */
            kf_vio_kputs(ses, d ? "\xFE Laufwerk B: Diskette " : "\xFE Laufwerk A: Diskette ");
            kf_vio_kputs(ses, fd_name(tsize[fd_type(d)]));
            kf_vio_kputs(ses, "\n");
        }

    for (d = 2; d < NDRIVE; d++) {
        if (!(vol[d].used || vol[d].present) || IS_PRE(d))
            continue;
        b = &blk[vol[d].blk];
        msg[0] = (char)('A' + d);
        ccopy(msg + 1, ": ", sizeof(msg) - 1);
        n = 3;
        if (vol[d].drv == &mod_driver && !vol[d].start) {
            ccopy(msg + n, "CD-ROM", sizeof(msg) - n);
        } else if (b->rem && !vol[d].used) {    /* eingehaengt bei Bedarf */
            ccopy(msg + n, b->blocks ? "Wechselplatte, " : "Wechselplatte, kein Medium",
                  sizeof(msg) - n);
            if (b->blocks) {
                while (msg[n])
                    n++;
                udec((unsigned)(b->blocks >> 11), msg + n);
                while (msg[n])
                    n++;
                ccopy(msg + n, " MB", sizeof(msg) - n);
            }
        } else {
            if (vol[d].part >= 5) {     /* in der erweiterten Partition */
                ccopy(msg + n, "logisch ", sizeof(msg) - n);
                n += 8;
                udec(vol[d].part - 4, msg + n);
                while (msg[n])
                    n++;
            } else {
                ccopy(msg + n, "Partition ", sizeof(msg) - n);
                n += 10;
                msg[n++] = (char)('0' + vol[d].part);
            }
            if (vol[d].drv == &mod_driver) {    /* Partition eines IFS-Moduls */
                const char __far *nm = kf_drv_name(vol[d].mod);
                msg[n++] = ',';
                msg[n++] = ' ';
                while (*nm && *nm != '.' && n < 60)
                    msg[n++] = *nm++;
                msg[n++] = ',';
                msg[n++] = ' ';
                msg[n] = 0;
            } else
                ccopy(msg + n, !vol[d].used ? ", nicht formatiert, " :
                               vol[d].fat16 ? ", FAT16, " : ", FAT12, ", sizeof(msg) - n);
            while (msg[n])
                n++;
            udec((unsigned)(vol[d].psize >> 11), msg + n);
            while (msg[n])
                n++;
            ccopy(msg + n, " MB", sizeof(msg) - n);
        }
        while (msg[n])
            n++;
        if (b->drv >= 0) {
            ccopy(msg + n, "  (", sizeof(msg) - n);
            n += 3;
            fcopy(msg + n, kf_drv_name(b->drv), sizeof(msg) - n);
            while (msg[n])
                n++;
            ccopy(msg + n, ", Einheit ", sizeof(msg) - n);
            n += 10;
            msg[n++] = (char)('0' + b->unit);
            msg[n++] = ')';
        }
        msg[n++] = '\n';
        msg[n] = 0;
        kf_vio_kputs(ses, "\xFE Laufwerk ");
        kf_vio_kputs(ses, msg);
    }
}

/* Platten (main 8530906, dort cdra.c): n > 4 Sektoren am Stueck (DMABUF
   fasst nur 4) in einen eigenen 8-KB-Puffer, alle in den Cache, Sektor 0
   nach DMABUF. -> n gelesen, 0 = nicht hier (Puffer belegt/Fehler: wie
   bisher). Die Puffer liegen in DGROUP: hd_ra liegt in KTEXT3, DS ist
   das Kernel-DS. */
#define HD_N    16

static unsigned hd_sel, hd_busy, hd_fail;
static unsigned long hd_lin;

int __far kf_dev_read(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel);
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
        kf_bc_fill(dev, lba + k, hd_sel, k << 9, 1);
    far_copy(DMABUF, 0, hd_sel, 0, 512);
    hd_busy = 0;
    return n;
}

/* CD-Bloecke (2048 Byte) gehen am Platten-Cache vorbei. Dateidaten (n > 1)
   kommen bis zu 16 Bloecke = 32 KB je Befehl in einen eigenen Puffer (unter
   4 MB RAM 8); einzelne Bloecke (Verzeichnisse, Deskriptoren) in CD_M
   gemerkte - sonst liest jedes Oeffnen und Suchen sie neu von der CD.
   Beides gilt hoechstens 2 s nach dem Lesen und nicht ueber einen Fehler
   hinweg; ein Medienwechsel dauert laenger. Nur fuer Treiber mit
   DRV_CNT_CDRUN. Die Puffer entstehen beim ersten Zugriff auf eine CD. */
#define CD_N    16
#define CD_M    8
#define CD_T    200                     /* 2 s in Takten                  */
static unsigned cd_sel, cd_msel, cd_fail, cd_busy, cd_n, cd_max, cd_hand;
static unsigned long cd_lin, cd_mlin, cd_lba, cd_t, cd_mlba[CD_M], cd_mt[CD_M];
static int cd_dev = -1;
static unsigned long cd_end;            /* Ende laut PVD, 0 = noch lesen  */
extern unsigned char blk_nm[NBLK];
extern unsigned short mem_ext_kb;
unsigned __far kf_cdrun(int dev);

/* Block 16 steht im DMABUF: Groesse des Datentraegers merken. Die Treiber
   melden fuer CDs keine Groesse (blk[].blocks = FFFFFFFFh); ohne sie las
   cd_ra am Ende der CD bis zu 15 Bloecke zu weit, mit Fehlern vom Laufwerk
   und einer Warnung in VMware (gemeldet am 31.12.2026) */
static void cd_pvd(void)
{
    unsigned char __far *b = MK_FP(DMABUF, 0);
    cd_end = b[0] == 1 && b[1] == 'C' && b[2] == 'D' && b[3] == '0' ?
             *(unsigned long __far *)(b + 80) : 0xFFFFFFFFUL;
}

int __far cd_ra(int dev, unsigned long lba, unsigned n)
{
    unsigned k, run = kf_cdrun(dev);
    int r;
    if (!run || cd_fail || cd_busy)
        return kf_dev_read(dev, lba, 1, 0, 0);
    if (!cd_msel) {                     /* erst, wenn eine CD da ist      */
        r = kf_dev_read(dev, lba, 1, 0, 0);
        if (r || cd_msel || cd_busy)
            return r;
        cd_max = mem_ext_kb < 3072 ? CD_N / 2 : CD_N;
        if (!cd_sel)
            cd_sel = kseg_dma(cd_max * 2048U, &cd_lin);
        if (!cd_sel || !(cd_msel = kseg_dma(CD_M * 2048U, &cd_mlin)))
            cd_fail = 1;
        return 0;                       /* der Block steht im DMABUF      */
    }
    if (dev != cd_dev) {
        for (k = 0; k < CD_M; k++)
            cd_mlba[k] = 0xFFFFFFFFUL;
        cd_n = 0;
        cd_end = 0;
        cd_dev = dev;
    }
    if (lba >= cd_lba && lba < cd_lba + cd_n && get_ticks() - cd_t < CD_T) {
        far_copy(DMABUF, 0, cd_sel, (unsigned)(lba - cd_lba) << 11, 2048);
        return 0;
    }
    if (n == 1) {
        for (k = 0; k < CD_M; k++)
            if (cd_mlba[k] == lba)
                break;
        if (k < CD_M && get_ticks() - cd_mt[k] < CD_T) {
            far_copy(DMABUF, 0, cd_msel, k << 11, 2048);
            return 0;
        }
        cd_busy = 1;
        r = kf_dev_read(dev, lba, 1, 0, 0);
        cd_busy = 0;
        if (r) {
            cd_dev = -1;                /* evtl. Wechsel: alles vergessen */
            return r;
        }
        if (k == CD_M) {
            k = cd_hand;
            cd_hand = (cd_hand + 1) & (CD_M - 1);
        }
        if (lba == 16)
            cd_pvd();
        far_copy(cd_msel, k << 11, DMABUF, 0, 2048);
        cd_mlba[k] = lba;
        cd_mt[k] = get_ticks();
        return 0;
    }
    n = cd_max < run ? cd_max : run;
    if (blk[dev].blocks - lba < n)
        n = (unsigned)(blk[dev].blocks - lba);
    cd_busy = 1;
    cd_n = 0;
    if (!cd_end) {
        if (kf_dev_read(dev, 16, 1, 0, 0))
            cd_end = 0xFFFFFFFFUL;
        else
            cd_pvd();
    }
    if (lba < cd_end && cd_end - lba < n)   /* dahinter: weitere Sitzung  */
        n = (unsigned)(cd_end - lba);
    if (!n)
        n = 1;
    r = kf_dev_read(dev, lba, n, cd_lin, cd_sel);
    cd_busy = 0;
    if (r) {                            /* Fehler: diesen Block einzeln   */
        cd_dev = -1;
        return n > 1 && !blk_nm[dev] ? kf_dev_read(dev, lba, 1, 0, 0) : -1;
    }
    cd_lba = lba;
    cd_n = n;
    cd_t = get_ticks();
    far_copy(DMABUF, 0, cd_sel, 0, 2048);
    return 0;
}

/* CONFIG.SYS: Treiber gleichen Namens schon geladen? -> Treibernummer + 1,
   0 = nein. IFS=-Zeile doppelt (z. B. von Hand und von CONVERT); disk:
   BASEDEV=/DEVICE= (26.12.2026), nur wenn er schon Platten hat - jede kaeme
   sonst zweimal, mit getrennten Puffern, und Schreiben zerstoert dann das
   Dateisystem. Zwei Netzkarten mit demselben Treiber bleiben erlaubt */
int __far kf_drv_used(int d);           /* kernel.c                       */
int __far cfg_dup(const char __far *v, int disk)
{
    unsigned s = 0, n, k;
    int d;
    for (n = 0; v[n] && v[n] != ' '; n++)
        if (v[n] == '\\' || v[n] == ':')
            s = n + 1;
    for (d = 0; d < NDRV; d++) {
        const char __far *nm = kf_drv_name(d);
        if (!kf_drv_used(d))
            continue;
        for (k = 0; s + k < n && nm[k] && (nm[k] & 0xDF) == (v[s + k] & 0xDF); k++)
            ;
        if (s + k != n || nm[k])
            continue;
        if (!disk)
            return d + 1;
        for (k = 1; k < nblk; k++)
            if (blk[k].bsize && blk[k].drv == d)
                return d + 1;
    }
    return 0;
}

/* ---- Auslagerungsdatei ohne SWAPPATH= (wie 6.x, 28.12.2026) -------------
   Bis 8 MB RAM legt der Start sie von selbst auf dem Startlaufwerk an
   (nur feste Platte). Bis dahin trug nur SETUP die Zeile ein: eine Platte
   aus einem Rechner mit 16 MB lief mit 4 MB ohne Datei, und Programme
   brachen mit "kein Speicher" ab. 8 MB gross, bei wenig Platz 4 oder 2 MB
   (Word 6 mit Microsofts OLE 2 braucht bei 4 MB RAM mehr als 2 MB).
   sp = Wert von SWAPPATH=, "" = keine Angabe; wird fuer swap_boot
   ausgefuellt, bei OFF geleert. */
extern unsigned short mem_conv_kb;
extern int sys_drive, boot_session;
void __far kf_vio_kputs(int s, const char *t);

void __far swap_auto(char *sp)
{
    static struct ifs_file f;
    static unsigned long fr[2];
    static char v[] = "\\SWAP 8192", nm[] = "\\SWAP\\SWAPPER.DAT";
    int b, d = sys_drive;
    unsigned i;

    if (sp[0]) {
        if ((sp[0] | 32) == 'o' && (sp[1] | 32) == 'f' && (sp[2] | 32) == 'f' && !sp[3])
            sp[0] = 0;
        return;
    }
    if (mem_conv_kb + mem_ext_kb > 8192 || d < 2 || !vol[d].used)
        return;
    b = vol[d].blk;
    if (IS_FLOPPY(b) || blk[b].rem || blk[b].bsize != 512 || ifs_space(d, fr))
        return;
    if (ifs_open(d, nm, &f) == 0) {     /* von letztem Mal: zaehlt mit   */
        fr[1] += f.size >> 10;
        ifs_close(&f);
    }
    /* 512 KB bleiben frei */
    if (fr[1] < 2048 + 512)
        return;
    if (fr[1] < 8192 + 512) {
        v[6] = fr[1] < 4096 + 512 ? '2' : '4';
        v[7] = '0';
        v[8] = fr[1] < 4096 + 512 ? '4' : '9';
        v[9] = fr[1] < 4096 + 512 ? '8' : '6';
    }
    for (i = 0; (sp[i] = v[i]) != 0; i++)
        ;
    kf_vio_kputs(boot_session, "\xFE Wenig RAM: Auslagerungsdatei von selbst (aus: SWAPPATH=OFF)\n");
}
