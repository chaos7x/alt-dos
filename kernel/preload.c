/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Vorlader fuer den Start von Festplatte
 *
 * Henne-Ei-Problem: Die Treiber fuer die Platte stehen in CONFIG.SYS auf
 * eben dieser Platte. Loesung wie bei OS/2: Solange der Kernel noch im Real
 * Mode laeuft, liest er ueber das BIOS (INT 13h) CONFIG.SYS und alle dort
 * mit DEVICE= und IFS= genannten Dateien in den Speicher ab 0600h. Im Protected Mode
 * stellt das Pseudo-Dateisystem "BOOT" (Laufwerk Z:, nur waehrend
 * CONFIG.SYS) diese Dateien bereit; danach wird es wieder entfernt.
 *
 * preload() laeuft im REAL MODE (CS=1000h, DS=SS=kdata_seg): keine Selektoren, keine
 * Bildschirmausgabe ueber vio, nur Speicher per Segment:Offset. Fehler
 * merkt sich pre_err; kmain meldet sie spaeter.
 *
 * FAT16 und (6.0) FAT32; Dateien im Stamm, in \DOS\SYSTEM und \DOS.
 * HPFS (6.6): der Bootblock (boot/hpfsboot.asm) bleibt bei 0000:B000 und
 * sucht und liest die Dateien als Micro-FSD (Tabelle bei B200h) - der
 * Kernel braucht dafuer keinen HPFS-Code im Real Mode. Fehlt HPFS.IFS in
 * CONFIG.SYS, wird es trotzdem vorgeladen (der Kernel laedt es dann).
 * ext2/ext3 (6.6) genauso: Startcode boot/extboot.asm (1 KB vor dem
 * Superblock, der Micro-FSD im Inode 5), Modul EXT.IFS; eine alte Zeile
 * IFS=EXT2.IFS (Name bis 17.12.2026) laedt EXT.IFS.
 * Setup-CD (6.6, wie NT/2000): El Torito ohne Emulation, boot/cdboot.asm
 * liest ISO 9660 als Micro-FSD (dieselbe Tabelle bei B200h) und legt bei
 * 7C00h einen Ersatz-BPB mit "CD" bei Byte 54 ab; Modul ISO9660.IFS.
 * NPRE begrenzt CONFIG.SYS plus Treiber und IFS-Module auf 32 Dateien
 * (bis 10.12.2026 16 - mit Ton, Netz, Boxen und CD war der Bereich voll
 * und HPFS.IFS fehlte); doppelte Zeilen werden nur einmal vorgeladen.
 */
#include "kern.h"
#include "ifs.h"

/* Ablage der vorgeladenen Dateien: ab 6.0 bei 80000h, seit 6.9 ab 79000h
   (PRE_HI) bis vor die EBDA (0040:0013, meist ~143 KB; Stellen in Paragraphen - die Speicher-
   verwaltung gibt den Bereich erst nach CONFIG.SYS frei, kmain),
   auf Rechnern mit weniger als 600 KB konventionellem Speicher wie
   bisher 0600h-7BFFh (knapp 30 KB) */
#define PRE_SEG     pre_seg
#define PRE_MAX     pre_max
#define BUF_SEG     0x0800          /* linear 8000h (DMABUF)              */
#define NPRE        32

struct pre_file {
    char           name[12];        /* "AHA154X SYS" (FAT-Verzeichnisform) */
    unsigned       off, size;       /* off in Paragraphen ab PRE_SEG      */
};

struct pre_file pre[NPRE];
int             npre;
unsigned        pre_seg = 0x0060, pre_max = 0x760;     /* max in Paragraphen */
unsigned char   pre_err;            /* PRE_ERR_*                          */
unsigned long   boot_hidden;        /* Startsektor der Startpartition     */
unsigned long   boot_serial;        /* Seriennummer der Startpartition    */
unsigned char   boot_mufs;          /* Micro-FSD: 1 HPFS, 2 ext2/3, 3 exFAT, 4 CD */
static unsigned long (__far *mu_open)(const char __far *n83);
static int (__far *mu_read)(unsigned seg);

/* FAT16/FAT32 der Startpartition */
static unsigned char  spc, f32;
static unsigned       rootents;
static unsigned long  fat_lba, root_lba, data_lba, rootc;
static unsigned       pre_used;

static unsigned char __far *bpb(void) { return MK_FP(0, 0x7C00); }
static unsigned char __far *buf(void) { return MK_FP(BUF_SEG, 0); }

#define w16(p) (*(unsigned __far *)(p))
#define w32(p) (*(unsigned long __far *)(p))

/* Name aus CONFIG.SYS ("C:\\DOS\\aha154x.sys") in Verzeichnisform; nur der
   letzte Teil zaehlt - gesucht wird im Stamm, in \DOS\SYSTEM und \DOS. */
static int to83(const char *s, char *n)
{
    int i, k;
    const char *q;
    for (i = 0; i < 11; i++)
        n[i] = ' ';
    n[11] = 0;
    for (q = s; *q && *q != ' '; q++)
        if (*q == '\\' || *q == '/' || *q == ':')
            s = q + 1;
    for (k = 0; *s && *s != '.' && *s != ' '; s++) {
        if (*s == '\\' || *s == '/' || *s == ':' || k == 8)
            return -1;                          /* nur Stammverzeichnis */
        n[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
    }
    if (*s == '.')
        for (s++, k = 8; *s && *s != ' '; s++) {
            if (k == 11 || *s == '\\' || *s == '/')
                return -1;
            n[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
        }
    return 0;
}

static unsigned spc_shift(void)
{
    unsigned k = 0, j;
    for (j = spc; j > 1; j >>= 1)
        k++;
    return k;
}

/* Eintrag n in einem Sektor voller Verzeichniseintraege; 1 = gefunden,
   -1 = Ende des Verzeichnisses, 0 = weiter */
static int scan_sec(const char *n, int dir, unsigned long *clus, unsigned long *size)
{
    unsigned e, i;
    unsigned char __far *d;
    for (e = 0; e < 16; e++) {
        d = buf() + (e << 5);
        if (d[0] == 0)
            return -1;
        if ((d[11] & 0x08) || ((d[11] & 0x10) != 0) != dir)
            continue;                           /* Name / falsche Art  */
        for (i = 0; i < 11 && d[i] == (unsigned char)n[i]; i++)
            ;
        if (i == 11) {
            *clus = w16(d + 26) | (f32 ? (unsigned long)w16(d + 20) << 16 : 0);
            *size = w32(d + 28);
            return 1;
        }
    }
    return 0;
}

static int find_chain(unsigned long c, const char *n, int dir, unsigned long *clus,
                      unsigned long *size);
static int find_root(const char *n, int dir, unsigned long *clus, unsigned long *size)
{
    unsigned s;
    int r;
    if (f32)                            /* FAT32: Stamm ist eine Kette */
        return find_chain(rootc, n, dir, clus, size);
    for (s = 0; s < (rootents >> 4); s++) {
        if (rm_read(root_lba + s))
            return -1;
        r = scan_sec(n, dir, clus, size);
        if (r)
            return r > 0 ? 0 : -1;
    }
    return -1;
}

/* gueltiger Cluster (nicht Ende, nicht defekt)? */
static int live(unsigned long c)
{
    return c >= 2 && c < (f32 ? 0x0FFFFFF7UL : 0xFFF7UL);
}

/* naechster Cluster der Kette (FAT-Sektor ueber den BIOS-Puffer);
   0 = Lesefehler */
static unsigned long next_clus(unsigned long c)
{
    if (f32) {
        if (rm_read(fat_lba + (c >> 7)))
            return 0;
        return w32(buf() + (((unsigned)c & 127) << 2)) & 0x0FFFFFFFUL;
    }
    if (rm_read(fat_lba + (c >> 8)))
        return 0;
    return w16(buf() + (((unsigned)c & 0xFF) << 1));
}

/* Verzeichniskette ab Cluster c nach n durchsuchen; 0 = gefunden */
static int find_chain(unsigned long c, const char *n, int dir, unsigned long *clus,
                      unsigned long *size)
{
    unsigned j;
    int r;
    while (live(c)) {
        for (j = 0; j < spc; j++) {
            if (rm_read(data_lba + ((c - 2) << spc_shift()) + j))
                return -1;
            r = scan_sec(n, dir, clus, size);
            if (r)
                return r > 0 ? 0 : -1;
        }
        c = next_clus(c);
    }
    return -1;
}

/* Datei im Stamm, in \DOS\SYSTEM (Treiber, IFS) oder \DOS suchen
   -> erster Cluster, Groesse; 0 = ok */
static int find(const char *n, unsigned long *clus, unsigned long *size)
{
    static const char dosdir[12] = "DOS        ", sysdir[12] = "SYSTEM     ";
    unsigned long dc, sc;
    unsigned long sz;

    if (find_root(n, 0, clus, size) == 0)
        return 0;
    if (find_root(dosdir, 1, &dc, &sz))
        return -1;
    if (find_chain(dc, sysdir, 1, &sc, &sz) == 0 &&
        find_chain(sc, n, 0, clus, size) == 0)
        return 0;
    return find_chain(dc, n, 0, clus, size);
}

/* "SET LANG=xx" in der CONFIG.SYS (docs/MEHRSPRACHIG.md): Kuerzel wie
   lang_get in nls.c, 0 = keine. Gilt schon fuer die ersten Startmeldungen */
unsigned boot_lang;
static unsigned lang_line(const char __far *c, unsigned n)
{
    static const char sl[] = "SET LANG=";
    unsigned i, k, r = 0;
    for (i = 0; i < n; i++) {
        while (i < n && (c[i] == ' ' || c[i] == '\t'))
            i++;
        for (k = 0; k < 9 && i < n && (c[i] == sl[k] || (k != 3 && k != 8 && c[i] == (sl[k] | 0x20))); k++)
            i++;
        if (k == 9 && i + 1 < n && c[i] > ' ' && c[i + 1] > ' ')
            r = (unsigned)(c[i] & 0xDF) | (unsigned)(c[i + 1] & 0xDF) << 8;
        while (i < n && c[i] != '\n')
            i++;
    }
    return r;
}
unsigned __far lang_cfg(const char __far *c, unsigned n) { return lang_line(c, n); }

/* schon vorgeladen? (doppelte DEVICE=/IFS=-Zeile, HPFS.IFS) */
static int have(const char *n)
{
    int i, k;
    for (i = 0; i < npre; i++) {
        for (k = 0; k < 11 && pre[i].name[k] == n[k]; k++)
            ;
        if (k == 11)
            return 1;
    }
    return 0;
}

static const char ext_ifs[12] = "EXT     IFS";

/* Datei der FAT-Kette nach in den Vorladebereich lesen; 0 = ok */
static int load(const char *n)
{
    struct pre_file *p;
    unsigned k, i, j, len;
    unsigned long clus;
    unsigned long size, lba;
    unsigned char __far *dst;

    if (n[0] == 'E' && n[1] == 'X' && n[2] == 'T' && n[3] == '2' && n[4] == ' ' &&
        n[8] == 'I' && n[9] == 'F' && n[10] == 'S')
        n = ext_ifs;                /* alter Name EXT2.IFS              */
    if (have(n))
        return 0;
    if (npre == NPRE) {
        pre_err = PRE_ERR_FULL;
        return -1;
    }
    if (boot_mufs) {
        if ((size = mu_open(n)) == 0xFFFFFFFFUL)
            return -1;
    } else if (find(n, &clus, &size))
        return -1;                  /* fehlt: meldet spaeter der Kernel */
    if (((size + 15) >> 4) > PRE_MAX - pre_used) {
        pre_err = PRE_ERR_FULL;
        return -1;
    }
    p = &pre[npre];
    for (i = 0; i < 12; i++)
        p->name[i] = n[i];
    p->off = pre_used;
    p->size = (unsigned)size;
    dst = MK_FP(PRE_SEG + pre_used, 0);
    len = (unsigned)size;
    if (boot_mufs) {
        if (mu_read(PRE_SEG + pre_used))
            len = 1;                /* Lesefehler                       */
        else
            len = 0;
    }
    while (len && !boot_mufs && live(clus)) {
        for (k = 0, j = spc; j > 1; j >>= 1)    /* (clus-2) * spc       */
            k++;
        lba = data_lba + ((unsigned long)(clus - 2) << k);
        for (j = 0; j < spc && len; j++) {
            if (rm_read(lba + j)) {
                pre_err = PRE_ERR_READ;
                return -1;
            }
            for (i = 0; i < 512 && len; i++, len--)
                *dst++ = buf()[i];
        }
        if ((clus = next_clus(clus)) == 0) {
            pre_err = PRE_ERR_READ;
            return -1;
        }
    }
    if (len) {
        pre_err = PRE_ERR_READ;
        return -1;
    }
    pre_used += (unsigned)(((unsigned long)p->size + 15) >> 4);
    npre++;
    return 0;
}

void preload(void)
{
    unsigned char __far *b = bpb();
    unsigned char __far *c;
    unsigned i, n, pass;
    unsigned long fatsz;
    char name[12];

    if (((b[54] == 'H' && b[55] == 'P') || (b[54] == 'E' && b[55] == 'X') ||
         (b[54] == 'C' && b[55] == 'D') ||
         (b[3] == 'E' && b[4] == 'X' && b[5] == 'F' && b[6] == 'A' && b[7] == 'T')) &&
        *(unsigned long __far *)MK_FP(0, 0xB200) == 0x5346554DUL) {   /* "MUFS" */
        mu_open = MK_FP(0, *(unsigned __far *)MK_FP(0, 0xB204));
        mu_read = MK_FP(0, *(unsigned __far *)MK_FP(0, 0xB206));
        if (b[3] == 'E') {          /* exFAT: kein BPB, eigene Felder    */
            boot_mufs = 3;
            boot_hidden = w32(b + 64);
            boot_serial = w32(b + 100);
        } else {
            boot_mufs = b[54] == 'H' ? 1 : b[54] == 'C' ? 4 : 2;
            boot_hidden = w32(b + 28);
            boot_serial = w32(b + 39);
        }
        rm_geometry();
        goto cfg;
    }
    f32 = w16(b + 22) == 0 && b[66] == 0x29;    /* FAT32-BPB            */
    if (w16(b + 11) != 512 || b[13] == 0 || (b[13] & (b[13] - 1)) ||
        (!f32 && (b[38] != 0x29 || w16(b + 22) == 0))) {
        pre_err = PRE_ERR_FS;
        return;
    }
    spc = b[13];
    rootents = w16(b + 17);
    fatsz = f32 ? w32(b + 36) : w16(b + 22);
    boot_hidden = w32(b + 28);
    boot_serial = w32(b + (f32 ? 67 : 39));
    rootc = f32 ? w32(b + 44) : 0;
    fat_lba = boot_hidden + w16(b + 14);
    root_lba = fat_lba;
    for (i = 0; i < b[16]; i++)
        root_lba += fatsz;
    data_lba = root_lba + (f32 ? 0 : rootents >> 4);
    if (rm_geometry()) {
        pre_err = PRE_ERR_READ;
        return;
    }

cfg:
    boot_lang = 0;
    if (*(unsigned __far *)MK_FP(0x40, 0x13) >= 600) {
        pre_seg = PRE_HI;           /* linear 79000h bis vor die EBDA      */
        pre_max = (*(unsigned __far *)MK_FP(0x40, 0x13) << 6) - PRE_HI;
    }
    if (to83("CONFIG.SYS", name) || load(name))
        return;                     /* ohne CONFIG.SYS keine Treiber    */

    /* DEVICE=- und IFS=-Zeilen: nur den Dateinamen, Argumente bleiben in CONFIG.SYS */
    /* Reihenfolge wie OS/2: erst BASEDEV= (Platten), bei Start von HPFS
       dann HPFS.IFS - ohne beide ist C: nicht lesbar -, dann eine aktive
       Zeile IFS=HPFS.IFS (bis 23.12.2026 an ihrer Stelle hinter allen
       DEVICE=: auf dem P3B-F war der Bereich dann voll, beim Start der
       Setup-CD fehlte HPFS.IFS und die FAT-Platte wurde C:; vom Nutzer
       gemeldet, build.sh prueft das mit tools/precheck.py), danach
       DEVICE=/IFS=. Was nicht mehr passt, laedt der Kernel von der Startpartition
       (config_sys, cfg_drvpath) */
    c = MK_FP(PRE_SEG + pre[0].off, 0);
    n = pre[0].size;
    for (i = 0; i < n; i++)             /* Tabulator trennt wie Leerzeichen */
        if (c[i] == '\t')
            c[i] = ' ';
    boot_lang = lang_line(c, n);
    for (pass = 0; pass < 3; pass++) {
    static const char hn[12] = "HPFS    IFS";
    if (pass == 1 && boot_mufs) {       /* HPFS/EXT/EXFAT.IFS auch ohne IFS= */
        static const char xn[12] = "EXFAT   IFS",
                          cn[12] = "ISO9660 IFS";
        load(boot_mufs == 1 ? hn : boot_mufs == 3 ? xn : boot_mufs == 4 ? cn : ext_ifs);
    }
    for (i = 0; i < n; ) {
        unsigned s = i, k;
        while (i < n && c[i] != '\r' && c[i] != '\n')
            i++;
        while (s < i && (c[s] == ' ' || c[s] == '\t'))
            s++;
        if (i - s > 4) {
            static const char dev[] = "DEVICE", ifs[] = "IFS", bd[] = "BASEDEV";
            char path[64];
            unsigned b;
            for (b = 0; b < 7 && (c[s + b] | 0x20) == (bd[b] | 0x20); b++)
                ;
            for (k = 0; k < 6 && (c[s + k] | 0x20) == (dev[k] | 0x20); k++)
                ;
            if (b == 7) {               /* BASEDEV= wie DEVICE=          */
                k = pass ? 0 : 6;
                s++;
            } else if (boot_f5 || !pass)    /* F5: nur BASEDEV= vorladen */
                k = 0;
            else if (k != 6) {          /* IFS= wird genauso vorgeladen */
                for (k = 0; k < 3 && (c[s + k] | 0x20) == (ifs[k] | 0x20); k++)
                    ;
                k = k == 3 ? 6 : 0;
                if (k)
                    s -= 3;             /* gleicher Sprung wie bei DEVICE */
            }
            if (k == 6) {
                s += 6;
                if (i - s > 4 && (c[s] | 0x20) == 'h' && (c[s + 1] | 0x20) == 'i' &&
                    (c[s + 2] | 0x20) == 'g' && (c[s + 3] | 0x20) == 'h')
                    s += 4;             /* DEVICEHIGH                    */
                if (s < i && c[s] != '=' && c[s] != ' ' && c[s] != '\t')
                    s = i;              /* anderes Wort, z. B. DEVICEX   */
                while (s < i && c[s] != '=')
                    s++;                /* Optionen wie /L:1 vor dem =   */
                if (s < i && c[s] == '=') {
                    s++;
                    while (s < i && c[s] == ' ')
                        s++;
                    while (s < i && (c[s] == '/' || (c[s] | 0x20) == 's') &&
                           (c[s] == '/' || ((c[s + 1] | 0x20) == 'i' && c[s + 4] == '='))) {
                        if (c[s] == '/' && no_pci(c + s + 1))
                            s = i;      /* Karte nicht da                */
                        while (s < i && c[s] != ' ')    /* /L:.. SIZE=.. */
                            s++;
                        while (s < i && c[s] == ' ')
                            s++;
                    }
                    for (k = 0; s < i && c[s] != ' ' && k < sizeof(path) - 1; )
                        path[k++] = c[s++];
                    path[k] = 0;
                    if (to83(path, name) == 0) {
                        for (k = 0; pass == 1 && k < 11 && name[k] == hn[k]; k++)
                            ;               /* Durchgang 1: nur HPFS.IFS */
                        if (pass != 1 || k == 11)
                            load(name);
                    }
                }
            }
        }
        while (i < n && (c[i] == '\r' || c[i] == '\n'))
            i++;
    }
    }
}

/* ---- Pseudo-Dateisystem BOOT (Protected Mode) --------------------------- */
static int __far pre_mount(int drive) { (void)drive; return 0; }

static int __far pre_open(int drive, const char *path, struct ifs_file __far *f)
{
    char n[12];
    int i, k;
    if (to83(path, n))
        return -1;
    for (i = 0; i < npre; i++) {
        for (k = 0; k < 11 && pre[i].name[k] == n[k]; k++)
            ;
        if (k == 11) {
            f->drive = (unsigned char)drive;
            f->attr = 0;
            f->first = (unsigned)i;
            f->size = pre[i].size;
            f->cache_clus = 0;
            f->cache_pos = 0;
            return 0;
        }
    }
    return -1;
}

static int __far pre_read(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                    unsigned off, unsigned len)
{
    struct pre_file *p = &pre[f->first];
    if (pos >= p->size)
        return 0;
    if (len > p->size - (unsigned)pos)
        len = p->size - (unsigned)pos;
    scratch2_map((unsigned long)(PRE_SEG + p->off) << 4, 0xFFFF);
    far_copy(sel, off, SCRATCH2, (unsigned)pos, len);
    return (int)len;
}

static int __far pre_readdir(int drive, const char *dir, unsigned n, struct ifs_dirent *d)
{
    (void)drive; (void)dir; (void)n; (void)d;
    return -1;
}

static int __far pre_isdir(int drive, const char *path)
{
    (void)drive;
    return path[0] == '\\' && path[1] == 0;
}

struct ifs_driver pre_driver = {
    "BOOT", pre_mount, pre_open, pre_read, pre_readdir, pre_isdir
};
