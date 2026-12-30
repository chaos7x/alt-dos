/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXT.EXE - Pruefprogramm fuer ext2/ext3 (AT-DOS 6.6), gestartet von
 * CHKDSK.EXE wie UFAT/UHPFS/UEXFAT (Stufe 1b aus docs/EXT-SCHREIBEN.md):
 *
 *   UEXT Laufwerk: [/F] [/V] [/AUTO]
 *   UEXT Laufwerk: /FORMAT [/FS:EXT3] [/Q] [/V:Bezeichnung]  (uext_fmt.c)
 *   UEXT Laufwerk: /BOOT:EXTBOOT.BIN    Startcode schreiben (uext_boot.c, SYS)
 *
 * Mit UEXT_CV (task_uextcv.c) entsteht daraus UEXTCV.EXE: ohne Pruefung,
 * dafuer CONVERT FAT -> ext (uext_conv.c) und ext -> FAT (uext_tofat.c).
 *
 * Durchgaenge wie bei e2fsck (eigener Code, nur das Verhalten aus der
 * Beschreibung von e2fsck nachgelesen):
 *   1  Superblock, Gruppendeskriptoren, jeder benutzte Inode: Art, Bloecke
 *      (direkt, einfach/zweifach/dreifach indirekt, im Bereich, nicht
 *      doppelt), i_blocks, Groesse, EA-Block
 *   2  Verzeichnisse: rec_len/name_len, "." und "..", Ziele benutzt,
 *      file_type, Namen; htree-Index (Aufbau, Hashes sortiert, Eintraege
 *      im richtigen Blatt)
 *   3  Erreichbarkeit vom Stamm, ".." passend; Verwaistes nach lost+found
 *   4  Verweiszaehler gegen die gezaehlten Namen
 *   5  Block- und Inode-Bitmaps, Zaehler je Gruppe und im Superblock
 *
 * /F behebt: Zeiger ausserhalb des Datentraegers (geloescht), doppelt
 * belegte Datenbloecke (Kopie), i_blocks, Groesse, kaputte Eintraege
 * (Rest des Blocks geloescht), Eintraege auf freie Inodes, file_type,
 * ungueltige Zeichen in Namen, htree (INDEX_FL weg, Linux liest das
 * Verzeichnis dann linear), "..", Verwaistes (nach lost+found, leere
 * Dateien geloescht), Verweiszaehler, Bitmaps, Zaehler, geloeschte
 * Inodes ohne Loeschzeit, die Waisenliste. Ein offenes Journal (ext3)
 * spielt /F vorher nach (gleiche Regeln wie EXT.IFS, Stufe 2). Danach
 * s_state sauber und s_lastcheck. ext4-Merkmale (Extents, 64bit,
 * Pruefsummen ...) prueft es nur in der 7.x (kernel7/chk/ext4.h), UEXT.EXE
 * sagt "nur mit Linux e2fsck".
 *
 * Gemerkt wird in DosAllocSeg-Segmenten: 1 Bit je Block (benutzt), je
 * Inode 2 Bit (benutzt, Verzeichnis) und 2 Byte (gezaehlte Namen), je
 * Verzeichnis 16 Byte (Inode, Elternteil, ".."), die Deskriptoren.
 * ERRORLEVEL wie CHKDSK: 0 sauber, 1 Fehler behoben, 3 Fehler nicht
 * behoben oder nicht pruefbar.
 *
 * Dieselbe Quelle steckt in CHKDSK, AUTOCHK, FORMAT und SYS der 7.x (FAPI32,
 * kernel7/chk/uext.c); in Segmenten deshalb feste Breiten.
 */
#include <i86.h>
#include "fapi.h"
#include "gptlib.h"

#ifndef FAPI32
#define wr_sb() wr_secs(2, sb, 2)
#endif
#ifdef FAPI32                           /* belegt wird erst beim Zugriff */
#define NSEG     1024                   /* Bloecke: 512 Mio.             */
#define NISEG    256                    /* Inodes: Bits 128 Mio.         */
#define NCSEG    4096                   /* Zaehler: 128 Mio.             */
#define NDSEG    256                    /* Verzeichnisse: 1 Mio.         */
#define NGRP     16384UL
static unsigned free_kb;                /* was CHKDSK haben darf, 0 = egal */
static unsigned GSH = 5;                /* Deskriptor: 1 << GSH Byte     */
#else
#define NSEG     64                     /* Bloecke: 32 Mio.              */
#define NISEG    32                     /* Inodes: Bits 16 Mio.          */
#define NCSEG    64                     /* Zaehler: 2 Mio. Inodes        */
#define NDSEG    16                     /* Verzeichnisse: 65.536         */
#define NGRP     2048
#define GSH      5
#endif
#define MAXBS    4096
#define NDUP     64
#define NEA      64

#define INC_FILETYPE 0x0002UL
#define INC_RECOVER  0x0004UL
#define CMP_JOURNAL  0x0004UL
#define CMP_RESIZE   0x0010UL
#define CMP_DIRINDEX 0x0020UL
#define RO_SPARSE    0x0001UL
#define RO_LARGE     0x0002UL

#define S_IFMT   0xF000
#define S_IFSOCK 0xC000
#define S_IFLNK  0xA000
#define S_IFREG  0x8000
#define S_IFBLK  0x6000
#define S_IFDIR  0x4000
#define S_IFCHR  0x2000
#define S_IFIFO  0x1000
#define IF_INDEX 0x1000UL
#define IF_EXTENTS 0x80000UL
#define IF_EXT4  0x50342000UL           /* huge, verity, ea_inode, inline, casefold, imagic */

#define SCHALT(y)  (!((y) & 3) && ((y) % 100 || !((y) % 400)))

static unsigned hd, drive, verbose, autom, fix;
static unsigned errors, warned, broken, left;
static unsigned long n;                         /* Sektoren             */
static unsigned char sb[1024];
static unsigned bs, sh, bshift, pshift, isize, bpgsh;
static unsigned long nblk, first_data, bpg, ipg, ngrp, ninodes, first_ino;
static unsigned long inc, cmp, roc, rblk, jino, now;
static unsigned long gdt_blocks, itb_blocks;
static unsigned long hseed[4];
static int hsig;

static unsigned ubm[NSEG], nub;                 /* Bloecke benutzt       */
static unsigned iub[NISEG], idb[NISEG], nib;    /* Inode benutzt / Verz. */
static unsigned icn[NCSEG], nic;                /* gezaehlte Namen       */
static unsigned ity[NCSEG];                     /* Art (file_type), 4 Bit */
static unsigned dts[NDSEG];                     /* Verzeichnistabelle    */
static unsigned long ndt;
static unsigned gds;                            /* Deskriptoren          */

static unsigned long nfiles, ndirs, sfiles, sdirs, nused, inused;
static unsigned long lf_ino;                    /* lost+found            */

static unsigned char itb[MAXBS];                /* Inode-Tabelle (Block) */
static unsigned char ib[3][MAXBS];              /* indirekte Bloecke     */
static unsigned char db[MAXBS], xb[MAXBS];      /* Verzeichnis, htree    */
static unsigned char sec[512], isec[512];
static unsigned char cin[256];                  /* Inode (Kopie)         */
static unsigned long cin_no;
static char args[FAPI_ARGLEN];

struct dup {                                    /* doppelt belegt        */
    unsigned long ino, blk, where;              /* where: 0 = im Inode   */
    unsigned idx;
};
static struct dup dups[NDUP];
static unsigned ndup;
static unsigned long ea_blk[NEA];
static unsigned nea;

/* ---- Hilfen ------------------------------------------------------------ */
static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

static void putc(char c)
{
    static char b;
    b = c;
    DosWrite(STDOUT, &b, 1);
}

static void put_num(unsigned long v, int w)
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL
    };
    static char d[14], o[16];
    int i, k = 0, m = 0, started = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= pw[i]) {
            v -= pw[i];
            c++;
        }
        if (c != '0' || started || i == 9) {
            d[m++] = c;
            started = 1;
        }
    }
    for (i = 0; i < m; i++) {
        o[k++] = d[i];
        if ((m - i - 1) % 3 == 0 && i != m - 1 && w >= 0)
            o[k++] = '.';
    }
    o[k] = 0;
    for (i = k; i < w; i++)
        putc(' ');
    puts(o);
}

static void put_hex4(unsigned v)
{
    int i;
    for (i = 12; i >= 0; i -= 4)
        putc("0123456789ABCDEF"[(v >> i) & 15]);
}

static unsigned rd16(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8); }
static unsigned long rd32(const unsigned char *p)
{
    return rd16(p) | ((unsigned long)rd16(p + 2) << 16);
}
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char *p, unsigned long v) { wr16(p, (unsigned)v); wr16(p + 2, (unsigned)(v >> 16)); }

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)((p[0] << 8) | p[1]) << 16) | ((unsigned)p[2] << 8) | p[3];
}

static void wbe32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* a * b ohne 32-Bit-Multiplikation (b 16 Bit) */
static unsigned long mul16(unsigned long a, unsigned b)
{
    unsigned long r = 0;
    while (b) {
        if (b & 1)
            r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

/* a / b, Rest in dm_rem - ohne Hilfsroutinen */
static unsigned long dm_rem;
static unsigned long udivmod(unsigned long a, unsigned long b)
{
    unsigned long q = 0, r = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((a >> i) & 1);
        if (r >= b) {
            r -= b;
            q |= 1UL << i;
        }
    }
    dm_rem = r;
    return q;
}

/* jetzt in Sekunden seit 1970 (Ortszeit; fuer s_lastcheck, i_dtime) */
static unsigned long unix_now(void)
{
    static const unsigned char md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    static unsigned short dt[2];
    unsigned y, m, d, k, tm;
    unsigned long days = 0;
    DosGetDateTime(dt);
    y = 1980 + (dt[0] >> 9);
    m = (dt[0] >> 5) & 15;
    d = dt[0] & 31;
    tm = dt[1];
    if (m < 1 || m > 12)
        m = 1;
    if (!d)
        d = 1;
    for (k = 1970; k < y; k++)
        days += SCHALT(k) ? 366 : 365;
    for (k = 0; k + 1 < m; k++)
        days += md[k] + (k == 1 && SCHALT(y));
    days += d - 1;
    return (mul16(days, 43200) << 1) + mul16(tm >> 11, 3600) +
           ((tm >> 5) & 63) * 60U + (tm & 31) * 2U;
}

/* ---- Sektoren (DRV_OPEN_LBA: Stelle = Sektor) --------------------------- */
static unsigned long boff;                       /* Versatz (UEXTCV)     */

static int rd_secs(unsigned long lba, void *buf, unsigned k)
{
    static unsigned long pos;
    if (lba >= n || lba + k > n)
        return -1;
    pos = lba + boff;
    if (DosSeek(hd, &pos))
        return -1;
    return DosRead(hd, buf, k << 9) == (k << 9) ? 0 : -1;
}

/* Kam alles Geschriebene auf der Platte an? Der Kernel schreibt verzoegert,
   ein Fehler zeigt sich erst hier. Vorher nie "sauber" eintragen */
static int wlost;                       /* Schreiben misslungen          */
static int all_written(void)
{
    if (DosBufReset(hd) == FAPI_ERR_WRITE)
        wlost = 1;
    return !wlost;
}

static int wr_secs(unsigned long lba, void *buf, unsigned k)
{
    static unsigned long pos;
    if (!fix || lba >= n || lba + k > n)
        return -1;
    pos = lba + boff;
    if (DosSeek(hd, &pos))
        return -1;
    if (DosWrite(hd, buf, k << 9) != (k << 9)) {
        left = wlost = 1;
        return -1;
    }
    return 0;
}

static int rd_blk(unsigned long b, void *buf)
{
    return rd_secs(b << sh, buf, 1u << sh);
}

static int wr_blk(unsigned long b, void *buf)
{
    return wr_secs(b << sh, buf, 1u << sh);
}

/* ---- Merker in 64-KB-Segmenten ----------------------------------------- */
static unsigned seg_zero(unsigned sz)
{
    unsigned k, sel = DosAllocSeg(sz);  /* 0 = 64 KB                    */
    if (FAPI_FAILED(sel) || !sel)
        return 0;
#ifndef FAPI32                          /* 7.x: ist schon genullt        */
    for (k = 0; ; k++) {
        ((unsigned char __far *)MK_FP(sel, 0))[k] = 0;
        if (k == (sz ? sz - 1 : 0xFFFFu))
            break;
    }
#endif
    return sel;
}

/* bytes Byte in Segmenten zu 64 KB -> Anzahl, 0 = zu wenig Speicher */
static unsigned segs_alloc(unsigned *t, unsigned max, unsigned long bytes)
{
    unsigned i, k = (unsigned)((bytes + 0xFFFFUL) >> 16);
    if (!k)
        k = 1;
    if (k > max)
        return 0;
#ifdef FAPI32                           /* ein Stueck, Seiten kommen erst beim Zugriff */
    if ((t[0] = DosAllocMem(k << 16)) == 0 || FAPI_FAILED(t[0]))
        return 0;
    for (i = 1; i < k; i++)
        t[i] = t[0] + (i << 16);
    return k;
#endif
    for (i = 0; i < k; i++) {
        unsigned long r = bytes - ((unsigned long)i << 16);
        if ((t[i] = seg_zero(r >= 0x10000UL ? 0 : r < 16 ? 16 : (unsigned)r)) == 0)
            return 0;
    }
    return k;
}

static unsigned char __far *bitp(unsigned *t, unsigned long i, unsigned char *m)
{
    *m = (unsigned char)(1 << ((unsigned)i & 7));
    return (unsigned char __far *)MK_FP(t[(unsigned)(i >> 19)], (unsigned)(i >> 3) & 0xFFFF);
}

static int bit_get(unsigned *t, unsigned long i)
{
    unsigned char m;
    return (*bitp(t, i, &m) & m) != 0;
}

static void bit_set(unsigned *t, unsigned long i, int v)
{
    unsigned char m, __far *p = bitp(t, i, &m);
    if (v)
        *p |= m;
    else
        *p &= (unsigned char)~m;
}

static unsigned short __far *cnt_p(unsigned long ino)
{
    return (unsigned short __far *)MK_FP(icn[(unsigned)(ino >> 15)], ((unsigned)ino & 0x7FFF) << 1);
}

static void cnt_add(unsigned long ino, int d)
{
    unsigned short __far *p = cnt_p(ino);
    if (d > 0 && *p != 0xFFFFu)
        (*p)++;
    else if (d < 0 && *p)
        (*p)--;
}

static unsigned long __far *dt_p(unsigned long i)
{
    return (unsigned long __far *)MK_FP(dts[(unsigned)(i >> 12)], ((unsigned)i & 0xFFF) << 4);
}

/* Verzeichnis ino in der Tabelle (aufsteigend) -> Eintrag, 0 = keiner */
static unsigned long __far *dt_find(unsigned long ino)
{
    unsigned long lo = 0, hi = ndt, mid;
    unsigned long __far *e;
    while (lo < hi) {
        mid = (lo + hi) >> 1;
        e = dt_p(mid);
        if (e[0] == ino)
            return e;
        if (e[0] < ino)
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}

static unsigned char __far *gd(unsigned long g)
{
    return (unsigned char __far *)MK_FP(gds, (unsigned)g << GSH);
}

static unsigned long gd32(unsigned long g, unsigned o)
{
    unsigned char __far *p = gd(g) + o;
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

static unsigned gd16(unsigned long g, unsigned o)
{
    unsigned char __far *p = gd(g) + o;
    return p[0] | ((unsigned)p[1] << 8);
}

/* ---- Meldungen ---------------------------------------------------------- */
static void problem(void)
{
    errors++;
    if (!fix && !warned) {
        puts("Fehler gefunden, Parameter F wurde nicht angegeben.\n"
             "Korrekturen werden nicht auf den Datentr\x84ger geschrieben.\n\n");
        warned = 1;
    }
}

static void ino_msg(unsigned long ino, const char *msg)
{
    problem();
    puts("Inode ");
    put_num(ino, -1);
    puts(": ");
    puts(msg);
    puts("\n");
}

static void ino_num(unsigned long ino, const char *msg, unsigned long was, unsigned long soll)
{
    problem();
    puts("Inode ");
    put_num(ino, -1);
    puts(": ");
    puts(msg);
    puts(" ");
    put_num(was, -1);
    puts(", richtig ");
    put_num(soll, -1);
    puts("\n");
}

static void fatal(const char *msg)
{
    problem();
    broken = 1;
    puts(msg);
    puts("\n");
}

/* ---- Bloecke merken ----------------------------------------------------- */
static int in_range(unsigned long b)
{
    return b >= first_data && b < nblk;
}

/* Block als benutzt merken -> 1 war schon benutzt */
static int claim(unsigned long b)
{
    unsigned long i = b - first_data;
    if (bit_get(ubm, i))
        return 1;
    bit_set(ubm, i, 1);
    nused++;
    return 0;
}

static void dup_note(unsigned long ino, unsigned long b, unsigned long where, unsigned idx, int meta)
{
    ino_msg(ino, meta ? "zeigt auf einen doppelt belegten Zeigerblock"
                      : "zeigt auf einen doppelt belegten Block");
    if (meta || ndup >= NDUP) {
        broken = 1;                     /* Kopie nur fuer Datenbloecke  */
        return;
    }
    dups[ndup].ino = ino;
    dups[ndup].blk = b;
    dups[ndup].where = where;
    dups[ndup].idx = idx;
    ndup++;
}

/* Gruppe g hat eine Superblock-Kopie? */
static int has_super(unsigned long g)
{
    unsigned long p;
#ifdef FAPI32
    if (cmp & 0x0200UL)                 /* sparse_super2                 */
        return !g || g == rd32(sb + 0x24C) || g == rd32(sb + 0x250);
#endif
    if (g <= 1 || !(roc & RO_SPARSE))
        return 1;
    for (p = 3; p <= g; p = (p << 1) + p)
        if (p == g)
            return 1;
    for (p = 5; p <= g; p = (p << 2) + p)
        if (p == g)
            return 1;
    for (p = 7; p <= g; p = (p << 3) - p)
        if (p == g)
            return 1;
    return 0;
}

/* Verwaltungsbloecke aller Gruppen vorab */
static void claim_meta(void)
{
    unsigned long g, b, k, start;
    for (g = 0; g < ngrp; g++) {
        start = first_data + (g << bpgsh);
        if (has_super(g)) {
            for (k = 0; k <= gdt_blocks; k++)
                if (in_range(start + k) && claim(start + k))
                    fatal("Superblock-Kopie \x81" "berschneidet sich mit anderen Bl\x94" "cken.");
            if (!(cmp & CMP_RESIZE))    /* sonst ueber Inode 7       */
                for (k = 0; k < rd16(sb + 0xCE); k++)
                    if (in_range(start + 1 + gdt_blocks + k))
                        claim(start + 1 + gdt_blocks + k);
        }
        b = gd32(g, 0);
#ifdef FAPI32
        if (GSH == 6 && (gd32(g, 0x20) || gd32(g, 0x24) || gd32(g, 0x28)))
            b = 0xFFFFFFFFUL;           /* mehr als 32 Bit               */
#endif
        if (!in_range(b) || claim(b))
            fatal("Block-Bitmap einer Gruppe liegt falsch.");
        b = gd32(g, 4);
        if (!in_range(b) || claim(b))
            fatal("Inode-Bitmap einer Gruppe liegt falsch.");
        b = gd32(g, 8);
        for (k = 0; k < itb_blocks; k++)
            if (!in_range(b + k) || claim(b + k)) {
                fatal("Inode-Tabelle einer Gruppe liegt falsch.");
                break;
            }
    }
}

#ifndef UEXT_CV                         /* UEXTCV prueft nicht (CHKDSK = UEXT) */
/* ---- Durchgang 1: Inodes ----------------------------------------------- */
static unsigned char __far *typ_p(unsigned long ino)
{
    return (unsigned char __far *)MK_FP(ity[(unsigned)(ino >> 17)], (unsigned)(ino >> 1) & 0xFFFF);
}

static unsigned typ_get(unsigned long ino)
{
    unsigned char v = *typ_p(ino);
    return (ino & 1) ? v >> 4 : v & 15;
}


#ifdef FAPI32
static unsigned char *w_in;             /* der Inode dazu                */
static unsigned long w_ino, w_cnt, w_last;
static int w_bad;
static int ino_read(unsigned long ino);
static int ino_write(unsigned long ino);
static unsigned long bmap(const unsigned char *in, unsigned long lb);
static unsigned long bm_c[3];
#include "../kernel7/chk/ext4.h"
#endif

static unsigned char ftype_of(unsigned mode)
{
    switch (mode & S_IFMT) {
    case S_IFREG:  return 1;
    case S_IFDIR:  return 2;
    case S_IFCHR:  return 3;
    case S_IFBLK:  return 4;
    case S_IFIFO:  return 5;
    case S_IFSOCK: return 6;
    case S_IFLNK:  return 7;
    }
    return 0;
}


#ifndef FAPI32
static unsigned long w_ino, w_cnt, w_last;      /* last: letzter Block + 1 */
#endif
static unsigned long lb_base[4];                /* erster Block je Stufe */
#ifndef FAPI32
static int w_bad;
#endif

static void ib_write(unsigned lv, unsigned long blk)
{
    if (fix)
        wr_blk(blk, ib[lv]);
}

/* Zeiger *p (in blk, Index idx; blk 0 = Inode) pruefen und merken.
   lv: 0 Datenblock, sonst Zeigerblock der Stufe lv. -> 0 weiter, 1 Zeiger
   geloescht (p geaendert) */
static int one_ptr(unsigned char *p, unsigned long where, unsigned idx, unsigned lv,
                   unsigned long lb);

static void walk_ind(unsigned long blk, unsigned lv, unsigned long lb)
{
    unsigned i, per = bs >> 2, ch = 0;
    unsigned long span = 1UL << (pshift * (lv - 1));
    if (rd_blk(blk, ib[lv - 1])) {
        ino_msg(w_ino, "Zeigerblock nicht lesbar");
        broken = 1;
        return;
    }
    for (i = 0; i < per; i++, lb += span) {
        unsigned char *p = ib[lv - 1] + 4 * i;
        if (!rd32(p))
            continue;
        if (one_ptr(p, blk, i, lv - 1, lb))
            ch = 1;
    }
    if (ch)
        ib_write(lv - 1, blk);
}

static int one_ptr(unsigned char *p, unsigned long where, unsigned idx, unsigned lv,
                   unsigned long lb)
{
    unsigned long b = rd32(p);
#ifdef FAPI32
    if (lb >= w_max) {                  /* war beim Kuerzen              */
        wr32(p, 0);
        return 1;
    }
#endif
    if (!in_range(b)) {
        if (!w_bad++)
            ino_msg(w_ino, "zeigt auf Bl\x94" "cke au\xE1" "erhalb des Datentr\x84gers");
        if (fix) {
            wr32(p, 0);
            return 1;
        }
        return 0;
    }
    w_cnt++;
    if (!lv && claim(b))
        dup_note(w_ino, b, where, idx, 0);
    if (lv) {
        if (claim(b)) {                 /* doppelter Zeigerblock: nicht */
            dup_note(w_ino, b, where, idx, 1);  /* hineinlaufen          */
            return 0;
        }
        walk_ind(b, lv, lb);            /* je Stufe eigener Puffer ib[] */
    } else if (lb + 1 > w_last)
        w_last = lb + 1;
    return 0;
}

static int is_ea(unsigned long b)
{
    unsigned i;
    for (i = 0; i < nea; i++)
        if (ea_blk[i] == b)
            return 1;
    return 0;
}

#ifndef FAPI32
#define IBSH(in) sh                     /* i_blocks zaehlt Sektoren      */
#endif

/* Bloecke des Inodes in (im Puffer itb) -> 1 Inode geaendert */
static int walk_blocks(unsigned long ino, unsigned char *in)
{
    unsigned k, mode = rd16(in) & S_IFMT;
    unsigned long b, lb, sz, blocks, ea;
    int ch = 0;

    w_ino = ino;
    w_cnt = 0;
    w_last = 0;
    w_bad = 0;
    ea = rd32(in + 0x68);                       /* i_file_acl              */
    if (ea) {
        if (!in_range(ea)) {
            ino_msg(ino, "EA-Block au\xE1" "erhalb des Datentr\x84gers");
            if (fix) {
                wr32(in + 0x68, 0);
                ch = 1;
            }
            ea = 0;
        } else if (!is_ea(ea)) {
            if (claim(ea))
                dup_note(ino, ea, 0, 0, 1);
            else if (nea < NEA)
                ea_blk[nea++] = ea;
#ifdef FAPI32
            if (x_sum == 2 && !rd_blk(ea, db) && x_ea(ea, db, 0))
                sum_bad("Attribute von Inode", ino);
#endif
        }
    }
    blocks = rd32(in + 28);
    if (mode == S_IFCHR || mode == S_IFBLK || mode == S_IFIFO || mode == S_IFSOCK) {
        b = ea ? 1UL << sh : 0;                 /* keine Bloecke           */
        if (blocks != b || rd32(in + 4)) {
            ino_msg(ino, "Ger\x84tedatei mit Inhalt");
            if (fix) {
                wr32(in + 4, 0);
                wr32(in + 28, b);
                ch = 1;
            }
        }
        return ch;
    }
    if (mode == S_IFLNK && blocks == (ea ? (unsigned long)bs >> 9 : 0))
        return ch;                              /* kurzer Verweis im Inode */
#ifdef FAPI32
    x_limit(ino);
    if (rd32(in + 32) & IF_EXTENTS && inc & 0x40) {
        if (x_blocks(in))
            ch = 1;
        if (broken)
            return 0;
        b = (w_cnt + (ea ? 1 : 0)) << IBSH(in);
        if (blocks != b || rd16(in + 116)) {
            ino_num(ino, "i_blocks ist", blocks, b);
            wr32(in + 28, b);
            wr16(in + 116, 0);
            ch = 1;
        }
    } else
#endif
    if (rd32(in + 32) & IF_EXTENTS) {
        ino_msg(ino, "hat Extents (ext4) - nur mit Linux e2fsck pr\x81" "fbar");
        broken = 1;
        return ch;
    } else
    for (k = 0; k < 15; k++) {
        unsigned char *p = in + 40 + 4 * k;
        if (!rd32(p))
            continue;
        lb = k < 12 ? k : lb_base[k - 11];
        if (one_ptr(p, 0, k, k < 12 ? 0 : k - 11, lb))
            ch = 1;
    }
#ifdef FAPI32
    if (!(rd32(in + 32) & IF_EXTENTS))
#endif
    if ((b = (w_cnt + (ea ? 1 : 0)) << IBSH(in)) != blocks && ino != 7) {
        ino_num(ino, "i_blocks ist", blocks, b);
        if (fix) {
            wr32(in + 28, b);
            ch = 1;
        }
    }
    sz = rd32(in + 4);
    if (ino == 7 || ino == jino || ino == 1)
        return ch;
    if (mode == S_IFDIR) {
        if (rd32(in + 108)) {                   /* i_size_high          */
            ino_msg(ino, "Werte in unbenutzten Feldern");
            if (fix) {
                wr32(in + 108, 0);
                ch = 1;
            }
        }
        if ((sz & (bs - 1)) || (sz >> bshift) > w_last || (sz >> bshift) < w_last) {
            ino_num(ino, "Verzeichnisgr\x94\xE1" "e ist", sz, w_last << bshift);
            if (fix) {
                wr32(in + 4, w_last << bshift);
                ch = 1;
            }
        }
    } else if (mode == S_IFREG || mode == S_IFLNK) {
        /* mehr als drei Stufen Zeiger fassen (16 GB bei 1 KB, 4 TB bei 4 KB) */
        k = 4 * bshift - 38;
#ifdef FAPI32
        if (rd32(in + 32) & IF_EXTENTS)
            k = bshift;                         /* 2^32 Bloecke         */
#endif
        if ((rd32(in + 108) >> k) != 0) {
            b = sz && sz <= (w_last << bshift) ? sz : w_last << bshift;
            ino_num(ino, "unm\x94gliche Gr\x94\xE1" "e, ab 4 GB", rd32(in + 108), b);
            if (fix) {
                wr32(in + 108, 0);
                wr32(in + 4, sz = b);
                ch = 1;
            }
        }
#ifdef FAPI32                                   /* auch ueber 4 GB      */
        if (w_last && (rd32(in + 108) * 4294967296ULL + sz) >> bshift < w_last - 1) {
            ino_msg(ino, "ist k\x81rzer als ihr Inhalt");
            wr32(in + 4, w_last << bshift);
            wr32(in + 108, w_last >> (32 - bshift));
            ch = 1;
        }
#else
        if (!rd32(in + 108) && w_last && sz < ((w_last - 1) << bshift)) {
            ino_num(ino, "Gr\x94\xE1" "e ist", sz, w_last << bshift);
            if (fix) {
                wr32(in + 4, w_last << bshift);
                ch = 1;
            }
        }
#endif
    }
    return ch;
}


static int pass1(void)
{
    unsigned long g, k, ino, ip, t, base = 0;
    unsigned j, ipb = bs / isize, mode, links;
    unsigned char *in;
    int ch;

    lb_base[0] = 0;
    lb_base[1] = 12;
    lb_base[2] = 12 + ((unsigned long)bs >> 2);
    lb_base[3] = lb_base[2] + (1UL << (2 * pshift));
    for (g = 0; g < ngrp; g++, base += ipg) {
        t = gd32(g, 8);
        for (k = 0; k < itb_blocks; k++) {
#ifdef FAPI32
            if (k * ipb >= gd_inos(g))          /* war nie benutzt      */
                break;
#endif
            if (rd_blk(t + k, itb)) {
                fatal("Inode-Tabelle nicht lesbar.");
                return -1;
            }
            ch = 0;
            for (j = 0; j < ipb; j++) {
                ip = mul16(k, ipb) + j;
                if (ip >= ipg)
                    break;
                ino = base + ip + 1;
                if (ino > ninodes)
                    break;
                in = itb + j * isize;
                mode = rd16(in);
                links = rd16(in + 26);
#ifdef FAPI32
                if (ip >= gd_inos(g))
                    break;
                if (x_inode(ino, in, 0))
                    sum_bad("Inode", ino);
#endif
                if (ino < first_ino) {          /* reserviert: immer belegt */
                    bit_set(iub, ino, 1);
                    inused++;
                    if (ino == 2) {
                        if ((mode & S_IFMT) != S_IFDIR || !links) {
                            fatal("Das Stammverzeichnis fehlt (Inode 2 ist kein Verzeichnis).");
                            return -1;
                        }
                    } else if (!(ino == 1 || ino == 5 || (ino == 7 && (cmp & CMP_RESIZE)) ||
                                 ino == jino)) {        /* 5: Startlader (SYS) */
#ifdef FAPI32
                        if (!mode && (rd32(in + 4) || rd32(in + 108))) {
                            ino_msg(ino, "Werte in unbenutzten Feldern");
                            wr32(in + 4, 0);
                            wr32(in + 108, 0);
                            ch = 1;
                        }
#endif
                        continue;
                    }
                } else {
                    if (!links) {
                        if (mode && rd32(in + 20) <= ninodes) {  /* 0 oder Rest der Waisenkette */
                            ino_msg(ino, "gel\x94scht, aber ohne L\x94schzeit");
                            if (fix) {
                                wr32(in + 20, now);
                                ch = 1;
                            }
                        }
                        continue;
                    }
                    switch (mode & S_IFMT) {
                    case S_IFREG: case S_IFDIR: case S_IFLNK: case S_IFCHR:
                    case S_IFBLK: case S_IFIFO: case S_IFSOCK:
                        break;
                    default:
                        ino_msg(ino, "hat eine ung\x81ltige Art (i_mode)");
                        broken = 1;
                        continue;
                    }
#ifdef FAPI32
                    if (x_mode(ino, in)) {
                        mode = rd16(in);
                        ch = 1;
                    }
#endif
                    bit_set(iub, ino, 1);
                    inused++;
                }
                if (ino >= first_ino || ino == 2) {
                    unsigned long fl;
                    if (rd32(in + 20)) {        /* i_dtime               */
                        ino_msg(ino, "in Benutzung, aber mit L\x94schzeit");
                        if (fix) {
                            wr32(in + 20, 0);
                            ch = 1;
                        }
                    }
                    fl = rd32(in + 32) &
                        ((mode & S_IFMT) == S_IFDIR ? IF_EXT4 : IF_EXT4 | IF_INDEX);
#ifdef FAPI32
                    if (roc & RO_HUGE)
                        fl &= ~IF_HUGE;
#endif
                    if (fl) {
                        ino_msg(ino, "Kennzeichen, die hier nicht gelten");
                        if (fix) {
                            wr32(in + 32, rd32(in + 32) & ~fl);
                            ch = 1;
                        }
                    }
                    if (isize > 128 && ((rd16(in + 128) & 3) || rd16(in + 128) > isize - 128)) {
                        ino_msg(ino, "L\x84nge der Zusatzfelder falsch");
                        if (fix) {
                            wr16(in + 128, 32);
                            ch = 1;
                        }
                    }
                    /* i_faddr, i_blocks_high, i_file_acl_high           */
                    if (rd32(in + 112) ||
#ifdef FAPI32
                        rd16(in + 118) || (rd16(in + 116) && !(roc & RO_HUGE))) {
#else
                        rd32(in + 116)) {
#endif
                        ino_msg(ino, "Werte in unbenutzten Feldern");
                        if (fix) {      /* i_blocks setzt walk_blocks    */
                            wr32(in + 112, 0);
                            wr32(in + 116, 0);
                            ch = 1;
                        }
                    }
                }
                {
                    unsigned char __far *tp = typ_p(ino);
                    unsigned ft = ftype_of(mode);
                    *tp = (unsigned char)((ino & 1) ? (*tp & 15) | (ft << 4) : (*tp & 0xF0) | ft);
                }
                if (walk_blocks(ino, in))
                    ch = 1;
                if ((mode & S_IFMT) == S_IFDIR) {
                    unsigned long __far *e;
                    bit_set(idb, ino, 1);
                    if (ndt >= ((unsigned long)NDSEG << 12) ||
                        (!(ndt & 0xFFF) && (dts[(unsigned)(ndt >> 12)] = seg_zero(0)) == 0)) {
                        fatal("Zu viele Verzeichnisse f\x81r den Arbeitsspeicher.");
                        return -1;
                    }
                    e = dt_p(ndt++);
                    e[0] = ino;
                    e[1] = 0;
                    e[2] = 0;
                    e[3] = 0;
                    ndirs++;
                    sdirs += rd32(in + 28);
                } else if (ino >= first_ino) {
                    nfiles++;
                    sfiles += rd32(in + 28);
                }
            }
            if (ch && fix)
                wr_blk(t + k, itb);
        }
    }
    return 0;
}

#endif
/* ---- Inodes einzeln (Durchgang 2-4) ------------------------------------ */
static unsigned long ino_sec(unsigned long ino, unsigned *off)
{
    unsigned long g = udivmod(ino - 1, ipg), byte = dm_rem << (isize == 128 ? 7 : isize == 256 ? 8 :
                      isize == 512 ? 9 : isize == 1024 ? 10 : 7);
    *off = (unsigned)byte & 511;
    return (gd32(g, 8) << sh) + (byte >> 9);
}

static int ino_read(unsigned long ino)
{
    unsigned off, k;
    if (cin_no == ino)
        return 0;
    cin_no = 0;
    if (rd_secs(ino_sec(ino, &off), isec, 1))
        return -1;
    for (k = 0; k < 128; k++)
        cin[k] = isec[off + k];
    cin_no = ino;
    return 0;
}

static int ino_write(unsigned long ino)
{
    unsigned off, k;
    unsigned long s = ino_sec(ino, &off);
    if (rd_secs(s, isec, 1))
        return -1;
    for (k = 0; k < 128; k++)
        isec[off + k] = cin[k];
    cin_no = ino;
    return wr_secs(s, isec, 1);
}

/* logischer Block lb des Inodes in cin -> Block, 0 = Loch */
#ifndef FAPI32
static unsigned long bm_c[3];                   /* Zeigerblock je Stufe  */
#endif
static unsigned char bm_b[3][MAXBS];

static unsigned long ind_get(unsigned lv, unsigned long blk, unsigned long i)
{
    if (!in_range(blk))
        return 0;
    if (bm_c[lv] != blk) {
        bm_c[lv] = 0;
        if (rd_blk(blk, bm_b[lv]))
            return 0;
        bm_c[lv] = blk;
    }
    return rd32(bm_b[lv] + 4 * (unsigned)i);
}

static unsigned long bmap(const unsigned char *in, unsigned long lb)
{
    unsigned long per = (unsigned long)bs >> 2, b;
#ifdef FAPI32
    if (rd32(in + 32) & IF_EXTENTS)
        return x_map(in, lb);
#endif
    if (lb < 12)
        return rd32(in + 40 + 4 * (unsigned)lb);
    lb -= 12;
    if (lb < per)
        return ind_get(0, rd32(in + 88), lb);
    lb -= per;
    if (lb < (per << pshift)) {
        b = ind_get(1, rd32(in + 92), lb >> pshift);
        return ind_get(0, b, lb & (per - 1));
    }
    lb -= per << pshift;
    b = ind_get(2, rd32(in + 96), lb >> (2 * pshift));
    b = ind_get(1, b, (lb >> pshift) & (per - 1));
    return ind_get(0, b, lb & (per - 1));
}

#ifndef UEXT_CV                         /* UEXTCV prueft nicht (CHKDSK = UEXT) */
/* ---- htree (dir_index): Hash wie in ifs/ext.c --------------------------- */
static unsigned long rol(unsigned long x, unsigned s)
{
    return (x << s) | (x >> (32 - s));
}

static void hbuf(const unsigned char *p, unsigned len, unsigned long *out, int num)
{
    unsigned long pad, val;
    unsigned i;
    long c;
    pad = (unsigned long)len | ((unsigned long)len << 8);
    pad |= pad << 16;
    val = pad;
    if (len > (unsigned)num * 4)
        len = num * 4;
    for (i = 0; i < len; i++) {
        c = hsig ? (long)(signed char)p[i] : (long)p[i];
        val = (unsigned long)c + (val << 8);
        if ((i & 3) == 3) {
            *out++ = val;
            val = pad;
            num--;
        }
    }
    if (--num >= 0)
        *out++ = val;
    while (--num >= 0)
        *out++ = pad;
}

#define HF(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define HG(x, y, z) (((x) & (y)) + (((x) ^ (y)) & (z)))
#define HH(x, y, z) ((x) ^ (y) ^ (z))
#define HR(f, a, b, c, d, x, s) a = rol(a + f(b, c, d) + (x), s)

static void hmd4(unsigned long *bf, const unsigned long *x)
{
    unsigned long a = bf[0], b = bf[1], c = bf[2], d = bf[3];
    const unsigned long K2 = 0x5A827999UL, K3 = 0x6ED9EBA1UL;
    HR(HF, a, b, c, d, x[0], 3);  HR(HF, d, a, b, c, x[1], 7);
    HR(HF, c, d, a, b, x[2], 11); HR(HF, b, c, d, a, x[3], 19);
    HR(HF, a, b, c, d, x[4], 3);  HR(HF, d, a, b, c, x[5], 7);
    HR(HF, c, d, a, b, x[6], 11); HR(HF, b, c, d, a, x[7], 19);
    HR(HG, a, b, c, d, x[1] + K2, 3);  HR(HG, d, a, b, c, x[3] + K2, 5);
    HR(HG, c, d, a, b, x[5] + K2, 9);  HR(HG, b, c, d, a, x[7] + K2, 13);
    HR(HG, a, b, c, d, x[0] + K2, 3);  HR(HG, d, a, b, c, x[2] + K2, 5);
    HR(HG, c, d, a, b, x[4] + K2, 9);  HR(HG, b, c, d, a, x[6] + K2, 13);
    HR(HH, a, b, c, d, x[3] + K3, 3);  HR(HH, d, a, b, c, x[7] + K3, 9);
    HR(HH, c, d, a, b, x[2] + K3, 11); HR(HH, b, c, d, a, x[6] + K3, 15);
    HR(HH, a, b, c, d, x[1] + K3, 3);  HR(HH, d, a, b, c, x[5] + K3, 9);
    HR(HH, c, d, a, b, x[0] + K3, 11); HR(HH, b, c, d, a, x[4] + K3, 15);
    bf[0] += a; bf[1] += b; bf[2] += c; bf[3] += d;
}

static void htea(unsigned long *bf, const unsigned long *x)
{
    unsigned long sum = 0, b0 = bf[0], b1 = bf[1];
    unsigned k = 16;
    do {
        sum += 0x9E3779B9UL;
        b0 += ((b1 << 4) + x[0]) ^ (b1 + sum) ^ ((b1 >> 5) + x[1]);
        b1 += ((b0 << 4) + x[2]) ^ (b0 + sum) ^ ((b0 >> 5) + x[3]);
    } while (--k);
    bf[0] += b0;
    bf[1] += b1;
}

static unsigned long m7152373(long c)
{
    unsigned long r;
    unsigned u = (unsigned)(c < 0 ? -c : c);
    r = ((unsigned long)(u * 0x6DU) << 16) + mul16(u, 0x22F5U);
    return c < 0 ? 0UL - r : r;
}

static unsigned long dx_hash(const unsigned char *p, unsigned len, unsigned ver)
{
    static unsigned long bf[4], x[8];
    unsigned long h, h0 = 0x12A3FE2DUL, h1 = 0x37ABE8F9UL;
    unsigned i;
    int any = 0;
    for (i = 0; i < 4; i++) {
        bf[i] = hseed[i];
        any |= bf[i] != 0;
    }
    if (!any) {
        bf[0] = 0x67452301UL; bf[1] = 0xEFCDAB89UL;
        bf[2] = 0x98BADCFEUL; bf[3] = 0x10325476UL;
    }
    if (ver == 0) {
        for (i = 0; i < len; i++) {
            h = h1 + (h0 ^ m7152373(hsig ? (long)(signed char)p[i] : (long)p[i]));
            if (h & 0x80000000UL)
                h -= 0x7FFFFFFFUL;
            h1 = h0;
            h0 = h;
        }
        h = h0 << 1;
    } else if (ver == 1) {
        for (;;) {
            hbuf(p, len, x, 8);
            hmd4(bf, x);
            if (len <= 32)
                break;
            len -= 32;
            p += 32;
        }
        h = bf[1];
    } else {
        for (;;) {
            hbuf(p, len, x, 4);
            htea(bf, x);
            if (len <= 16)
                break;
            len -= 16;
            p += 16;
        }
        h = bf[0];
    }
    h &= ~1UL;
    if (h == 0xFFFFFFFEUL)
        h = 0xFFFFFFFCUL;
    return h;
}

/* Blatt lb des Verzeichnisses: alle Namen im Hash-Bereich [lo, hi]? */
static int dx_leaf_ok(const unsigned char *in, unsigned long lb, unsigned long lo,
                      unsigned long hi, unsigned ver)
{
    unsigned long b = bmap(in, lb), h;
    unsigned off = 0, rl;
    if (!b || rd_blk(b, xb))
        return 0;
    while (off + 8 <= bs) {
        rl = rd16(xb + off + 4);
        if (rl < 8 || off + rl > bs)
            return 0;
        if (rd32(xb + off) && xb[off + 6]) {
            h = dx_hash(xb + off + 8, xb[off + 6], ver);
            if (h < lo || h > hi)
                return 0;
        }
        off += rl;
    }
    return 1;
}

#ifdef FAPI32                           /* dahinter die Pruefsumme       */
#define DXLIM(k) (((k) >> 3) - (x_sum == 2))
#else
#define DXLIM(k) ((k) >> 3)
#endif

/* Index eines Knotens pruefen: q zeigt auf count/limit */
static int dx_node(const unsigned char *in, unsigned char *q, unsigned lim, unsigned lv,
                   unsigned levels, unsigned long lo, unsigned long hi, unsigned ver,
                   unsigned long nb)
{
    static unsigned char nb2[MAXBS];
    unsigned cnt = rd16(q + 2), i;
    unsigned long h, hn, blk, b;
    if (rd16(q) != lim || !cnt || cnt > lim)
        return 0;
    for (i = 0; i < cnt; i++) {
        h = i ? rd32(q + 8 * i) : lo;
        hn = i + 1 < cnt ? rd32(q + 8 * (i + 1)) : hi;
        if (i && (h < lo || h > hi))
            return 0;
        if (i + 1 < cnt && (hn & ~1UL) < (h & ~1UL))
            return 0;
        blk = rd32(q + 8 * i + 4) & 0x0FFFFFFFUL;
        if (!blk || blk >= nb)
            return 0;
        if (i + 1 < cnt)                        /* Kollision: gleich erlaubt */
            hn = (hn & 1) ? hn & ~1UL : (hn & ~1UL) - 1;
        if (lv < levels) {
            b = bmap(in, blk);
            if (!b || rd_blk(b, nb2) || rd32(nb2) || rd16(nb2 + 4) != bs)
                return 0;                       /* nur eine Stufe: nb2   */
            if (!dx_node(in, nb2 + 8, DXLIM(bs - 8), lv + 1, levels, h & ~1UL, hn, ver, nb))
                return 0;
        } else if (!dx_leaf_ok(in, blk, h & ~1UL, hn, ver))
            return 0;
    }
    return 1;
}

/* htree des Verzeichnisses (cin) stimmig? Wurzel in db (Block 0) */
static int dx_ok(unsigned long nb)
{
    static unsigned char rt[MAXBS];
    unsigned k, ver;
    for (k = 0; k < bs; k++)
        rt[k] = db[k];
    if (rd32(rt + 24) || rt[28] > 2 || rt[29] != 8 || rt[30] > 1)
        return 0;
    ver = rt[28];
    return dx_node(cin, rt + 32, DXLIM(bs - 32), 0, rt[30], 0, 0xFFFFFFFFUL, ver, nb);
}

/* ---- Durchgang 2: Verzeichnisse ---------------------------------------- */


static void ent_msg(unsigned long dir, const unsigned char *e, const char *msg)
{
    unsigned k, nl = e[6];
    problem();
    puts("Verzeichnis-Inode ");
    put_num(dir, -1);
    puts(", Eintrag \"");
    for (k = 0; k < nl && k < 60; k++)
        putc(e[8 + k] >= 32 && e[8 + k] < 127 ? (char)e[8 + k] : '?');
    puts("\": ");
    puts(msg);
    puts("\n");
}


static unsigned long free_hint;

static unsigned long blk_new(void)
{
    unsigned long i, tot = nblk - first_data;
    for (i = free_hint; i < tot; i++)
        if (!bit_get(ubm, i)) {
            bit_set(ubm, i, 1);
            nused++;
            free_hint = i + 1;
            return i + first_data;
        }
    return 0;
}

/* Loch in einem Verzeichnis (cin) an Stelle lb mit einem leeren Block
   fuellen; hinter dem einfach indirekten Bereich nicht -> 0 ok */
static int dir_fill(unsigned long dir, unsigned long lb)
{
    unsigned long b, ind = 0;
    unsigned k;
    if (lb >= 12 + ((unsigned long)bs >> 2) || (b = blk_new()) == 0)
        return -1;
#ifdef FAPI32
    if (rd32(cin + 32) & IF_EXTENTS) {
        if (x_insert(cin, lb, b))
            return -1;
    } else
#endif
    if (lb >= 12) {
        ind = rd32(cin + 88);
        if (!ind) {                     /* auch der Zeigerblock fehlt    */
            if ((ind = blk_new()) == 0)
                return -1;
            wr32(cin + 88, ind);
            wr32(cin + 28, rd32(cin + 28) + (1UL << sh));
            for (k = 0; k < bs; k++)
                db[k] = 0;
        } else if (rd_blk(ind, db))
            return -1;
        wr32(db + 4 * (unsigned)(lb - 12), b);
        if (wr_blk(ind, db))
            return -1;
        bm_c[0] = 0;
    } else
        wr32(cin + 40 + 4 * (unsigned)lb, b);
    for (k = 0; k < bs; k++)
        db[k] = 0;
    wr16(db + 4, bs);                   /* ein freier Eintrag            */
#ifdef FAPI32
    x_tail(db);
#endif
    wr32(cin + 28, rd32(cin + 28) + (1UL << sh));
    return wr_blk(b, db) || ino_write(dir) ? -1 : 0;
}

static int check_dir(unsigned long __far *de)
{
    unsigned long dir = de[0], nb, lb, b, t;
    unsigned off, poff, rl, nl, need, k, ch;
    unsigned char *e;
    int dots = 0;

    if (ino_read(dir))
        return -1;
    nb = rd32(cin + 4) >> bshift;
    bm_c[0] = bm_c[1] = bm_c[2] = 0;
#ifdef FAPI32
    x_forget();
#endif
    for (lb = 0; lb < nb; lb++) {
        b = bmap(cin, lb);
        if (!b) {                               /* Loch: wie e2fsck fuellen */
            problem();
            puts("Verzeichnis-Inode ");
            put_num(dir, -1);
            puts(": ein Block fehlt\n");
            if (!fix || !lb || dir_fill(dir, lb)) {
                left = 1;
                if (!lb) {
                    broken = 1;
                    return 0;
                }
            }
            continue;
        }
        if (rd_blk(b, db))
            return -1;
        ch = 0;
#ifdef FAPI32
        if (x_sum == 2 && x_dirsum(dir, cin, db, 0))
            sum_bad("Verzeichnis-Inode", dir);
#endif
        rl = rd16(db + 4);
        if (rl < 12 || (rl & 3) || rl > bs)
            rl = rd32(db) ? 0 : bs;
        if (fix && !lb && !rd32(db) && rl >= 24) {
            /* Strom weg, bevor der erste Block auf der Platte war (ext2):
               "." und ".." neu, den Elternteil traegt Durchgang 3 ein       */
            problem();
            puts("Verzeichnis-Inode ");
            put_num(dir, -1);
            puts(": \".\" und \"..\" neu angelegt\n");
            wr32(db, dir);
            wr16(db + 4, 12);
            wr32(db + 12, 2);
            wr16(db + 16, rl - 12);
            db[6] = 1;
            db[18] = 2;
            db[7] = db[19] = (inc & INC_FILETYPE) ? 2 : 0;
            db[8] = db[20] = db[21] = '.';
            ch = 1;
        }
        for (poff = off = 0; off < bs; poff = off, off += rl) {
            e = db + off;
            rl = rd16(e + 4);
            nl = e[6];
            if (rl < 12 || (rl & 3) || off + rl > bs || (rd32(e) && nl + 8 > rl) ||
                (rd32(e) && !nl)) {
                ent_msg(dir, e, "Eintrag besch\x84" "digt - Rest des Blocks wird gel\x94scht");
                if (fix) {
                    if (bs - off < 12)          /* zu kurz: zum Vorgaenger */
                        wr16(db + poff + 4, bs - poff);
                    else {
                        wr32(e, 0);
                        wr16(e + 4, bs - off);
                        e[6] = e[7] = 0;
                    }
                    ch = 1;
                }
                break;
            }
            t = rd32(e);
            if (lb == 0 && dots < 2) {          /* "." und ".."             */
                const char *want = dots ? ".." : ".";
                if (nl != (unsigned)(dots + 1) || e[8] != '.' || (dots && e[9] != '.')) {
                    ent_msg(dir, e, dots ? "\"..\" fehlt" : "\".\" fehlt");
                    broken = 1;
                    return 0;
                }
                (void)want;
                if (!dots) {
                    if (t != dir) {
                        ent_msg(dir, e, "\".\" zeigt nicht auf das Verzeichnis selbst");
                        if (fix) {
                            wr32(e, dir);
                            ch = 1;
                        }
                    }
                    cnt_add(dir, 1);
                } else {
                    de[2] = t;                  /* ".." merken (Durchgang 3) */
                    if (t && t <= ninodes && bit_get(iub, t) && bit_get(idb, t))
                        cnt_add(t, 1);
                    else
                        de[2] = 0;
                }
                if ((inc & INC_FILETYPE) && e[7] != 2) {
                    ent_msg(dir, e, "falsche Art im Eintrag");
                    if (fix) {
                        e[7] = 2;
                        ch = 1;
                    }
                }
                dots++;
                continue;
            }
            if (!t)
                continue;
            if (t > ninodes || (t < first_ino && t != 2) || !bit_get(iub, t)) {
                ent_msg(dir, e, "zeigt auf einen freien oder ung\x81ltigen Inode - gel\x94scht");
                if (fix) {
                    wr32(e, 0);
                    ch = 1;
                }
                continue;
            }
            if (nl <= 2 && e[8] == '.' && (nl == 1 || e[9] == '.')) {
                ent_msg(dir, e, "doppeltes \".\" oder \"..\" - gel\x94scht");
                if (fix) {
                    wr32(e, 0);
                    ch = 1;
                }
                continue;
            }
            for (k = 0; k < nl; k++)
                if (e[8 + k] == '/' || !e[8 + k]) {
                    ent_msg(dir, e, "ung\x81ltiges Zeichen im Namen - durch '.' ersetzt");
                    if (fix) {
                        for (; k < nl; k++)
                            if (e[8 + k] == '/' || !e[8 + k])
                                e[8 + k] = '.';
                        ch = 1;
                    }
                    break;
                }
            need = (inc & INC_FILETYPE) ? typ_get(t) : 0;
            if (e[7] != need) {
                ent_msg(dir, e, "falsche Art im Eintrag");
                if (fix) {
                    e[7] = (unsigned char)need;
                    ch = 1;
                }
            }
            if (bit_get(idb, t)) {              /* Unterverzeichnis         */
                unsigned long __far *s = dt_find(t);
                if (!s)
                    continue;
                if (s[1] || t == 2) {
                    ent_msg(dir, e, "zweiter Name f\x81r ein Verzeichnis - gel\x94scht");
                    if (fix) {
                        wr32(e, 0);
                        ch = 1;
                    }
                    continue;
                }
                s[1] = dir;
            }
            if (dir == 2 && nl == 10 && e[8] == 'l' && e[9] == 'o' && e[10] == 's' &&
                e[11] == 't' && e[12] == '+' && e[13] == 'f' && e[14] == 'o' &&
                e[15] == 'u' && e[16] == 'n' && e[17] == 'd' && bit_get(idb, t))
                lf_ino = t;
            cnt_add(t, 1);
        }
#ifdef FAPI32
        if (x_sum == 2 && !(rd32(cin + 32) & IF_INDEX && x_dx(db)) && (k = (unsigned)x_tail(db)) != 0) {
            if (!ch) {
                problem();
                puts("Verzeichnis-Inode ");
                put_num(dir, -1);
                puts(": kein Platz f\x81r die Pr\x81" "fsumme\n");
            }
            if (k != 1)
                left = 1;
            ch = 1;
        }
#endif
        if (ch && fix)
            wr_blk(b, db);
        if (lb == 0 && dots < 2) {
            problem();
            puts("Verzeichnis-Inode ");
            put_num(dir, -1);
            puts(": \".\" oder \"..\" fehlt\n");
            broken = 1;
            return 0;
        }
    }
    /* htree */
    if ((rd32(cin + 32) & IF_INDEX) && nb) {
        b = bmap(cin, 0);
        if (!(cmp & CMP_DIRINDEX) || !b || rd_blk(b, db) || !dx_ok(nb)) {
            problem();
            puts("Verzeichnis-Inode ");
            put_num(dir, -1);
            puts(": htree-Index stimmt nicht - Index wird abgeschaltet\n");
            if (fix && ino_read(dir) == 0) {
                cin[32 + 1] &= (unsigned char)~(IF_INDEX >> 8);
                ino_write(dir);
#ifdef FAPI32
                x_unindex(cin);
#endif
            }
        }
    }
    return 0;
}

static int pass2(void)
{
    unsigned long i;
    for (i = 0; i < ndt; i++)
        if (check_dir(dt_p(i))) {
            fatal("Verzeichnisblock nicht lesbar.");
            return -1;
        }
    return 0;
}

/* ---- lost+found --------------------------------------------------------- */
/* Eintrag "#ino" in lost+found anlegen -> 0 ok */
static int lf_link(unsigned long ino, unsigned char ft)
{
    static unsigned char nm[12];
    unsigned long nb, lb, b, v = ino;
    unsigned nl = 0, k, off, rl, need, used;
    unsigned char *e;
    char d[11];
    int i = 0;

    if (!lf_ino || ino_read(lf_ino))
        return -1;
    do {
        v = udivmod(v, 10);
        d[i++] = (char)('0' + (unsigned)dm_rem);
    } while (v);
    nm[nl++] = '#';
    while (i)
        nm[nl++] = (unsigned char)d[--i];
    need = (8 + nl + 3) & ~3u;
    if (rd32(cin + 32) & IF_INDEX) {            /* htree: linear machen  */
        cin[33] &= (unsigned char)~(IF_INDEX >> 8);
        ino_write(lf_ino);
#ifdef FAPI32
        x_unindex(cin);
#endif
    }
    nb = rd32(cin + 4) >> bshift;
    bm_c[0] = bm_c[1] = bm_c[2] = 0;
    for (lb = 0; lb < nb; lb++) {
        b = bmap(cin, lb);
        if (!b || rd_blk(b, db))
            continue;
        for (off = 0; off + 8 <= bs; off += rl) {
            e = db + off;
            rl = rd16(e + 4);
            if (rl < 8 || off + rl > bs)
                break;
            used = rd32(e) ? (8 + e[6] + 3) & ~3u : 0;
            if (rl - used < need)
                continue;
#ifdef FAPI32
            if (x_sum == 2 && off + 12 == bs)
                continue;                       /* die Pruefsumme        */
#endif
            if (used) {                         /* teilen                 */
                wr16(e + 4, used);
                e += used;
                wr16(e + 4, rl - used);
            }
            wr32(e, ino);
            e[6] = (unsigned char)nl;
            e[7] = (inc & INC_FILETYPE) ? ft : 0;
            for (k = 0; k < nl; k++)
                e[8 + k] = nm[k];
            return wr_blk(b, db);
        }
    }
    return -1;
}

/* ---- Durchgang 3: Erreichbarkeit --------------------------------------- */
static int pass3(void)
{
    unsigned long i, p, steps, t;
    unsigned long __far *e, __far *x, __far *y;
    unsigned off;

    for (i = 0; i < ndt; i++) {
        e = dt_p(i);
        if (e[0] == 2) {
            e[1] = 2;
            e[3] = 1;
        }
    }
    for (i = 0; i < ndt; i++) {
        e = dt_p(i);
        if (e[3])
            continue;
        /* nach oben bis zu einem erreichten Verzeichnis oder zur Spitze */
        x = e;
        for (steps = 0; steps <= ndt && !x[3] && x[1]; steps++) {
            p = x[1];
            if ((y = dt_find(p)) == 0)
                break;
            x = y;
        }
        if (!x[3]) {                            /* Spitze ohne Elternteil */
            problem();
            puts("Verzeichnis-Inode ");
            put_num(x[0], -1);
            puts(" ist nicht erreichbar");
            if (x[1] || !fix || !lf_ino || lf_link(x[0], 2)) {
                puts(x[1] ? " (Schleife)\n" : fix ? " - kein Platz in lost+found\n" : "\n");
                if (fix)
                    left = 1;
                x[3] = 1;
            } else {
                puts(" - nach lost+found\n");
                cnt_add(x[0], 1);
                x[1] = lf_ino;
                x[3] = 1;
            }
        }
        x = e;                                  /* Kette als erreicht     */
        while (x && !x[3]) {
            x[3] = 1;
            x = x[1] ? dt_find(x[1]) : 0;
        }
    }
    /* ".." gegen den Elternteil */
    for (i = 0; i < ndt; i++) {
        e = dt_p(i);
        if (!e[1] || e[2] == e[1])
            continue;
        problem();
        puts("Verzeichnis-Inode ");
        put_num(e[0], -1);
        puts(": \"..\" zeigt auf ");
        put_num(e[2], -1);
        puts(", richtig ");
        put_num(e[1], -1);
        puts("\n");
        if (!fix)
            continue;
        if (ino_read(e[0]) || (t = bmap(cin, 0)) == 0 || rd_blk(t, db) ||
            (off = rd16(db + 4)) + 12 > bs) {   /* hinter "."             */
            left = 1;
            continue;
        }
        wr32(db + off, e[1]);
        if (wr_blk(t, db) == 0) {
            if (e[2])
                cnt_add(e[2], -1);
            cnt_add(e[1], 1);
            e[2] = e[1];
        }
    }
    return 0;
}

/* ---- Durchgang 4: Verweiszaehler --------------------------------------- */
/* blockweise durch die Inode-Tabellen wie Durchgang 1 */
static int pass4(void)
{
    unsigned long g, k, ino, ip, t, base = 0;

    unsigned j, ipb = bs / isize, c, l, mode;
    unsigned char *in;
    int ch;

    cin_no = 0;
    for (g = 0; g < ngrp; g++, base += ipg) {
        t = gd32(g, 8);
        for (k = 0; k < itb_blocks; k++) {
            ch = 0;
#ifdef FAPI32
            if (k * ipb >= gd_inos(g))
                break;
#endif
            if (rd_blk(t + k, itb))
                return -1;
            for (j = 0; j < ipb; j++) {
                ip = mul16(k, ipb) + j;
                ino = base + ip + 1;
                if (ip >= ipg || ino > ninodes)
                    break;
                if ((ino < first_ino && ino != 2) || !bit_get(iub, ino))
                    continue;
                in = itb + j * isize;
                c = *cnt_p(ino);
                l = rd16(in + 26);
                mode = rd16(in) & S_IFMT;
                if (!c && mode != S_IFDIR) {
                    if (!rd32(in + 4) && !rd32(in + 28)) {
                        ino_msg(ino, "leer und ohne Namen - gel\x94scht");
                        if (fix) {
                            wr16(in + 26, 0);
                            wr32(in + 20, now);
                            bit_set(iub, ino, 0);
                            inused--;
                            nfiles--;
                            ch = 1;
                        }
                        continue;
                    }
                    ino_msg(ino, "hat keinen Namen - nach lost+found");
                    if (!fix)
                        continue;
                    if (lf_link(ino, ftype_of(mode))) {
                        left = 1;
                        continue;
                    }
                    c = 1;
                    cnt_add(ino, 1);
                    /* lf_link hat lost+found linear gemacht: steht sein
                       Inode hier im Puffer, dort ebenso                   */
                    ip = lf_ino - 1 - base - mul16(k, ipb);
                    if (lf_ino > base && ip < ipb)
                        itb[(unsigned)ip * isize + 33] &= (unsigned char)~(IF_INDEX >> 8);
                }
#ifdef FAPI32
                if (mode == S_IFDIR && roc & RO_NLINK && c > 65000U)
                    c = 1;                      /* zaehlt nicht mehr     */
#endif
                if (c != l) {
                    ino_num(ino, "Verweisz\x84hler ist", l, c);
                    if (fix) {
                        wr16(in + 26, c);
                        ch = 1;
                    }
                }
            }
            if (ch && fix)
                wr_blk(t + k, itb);
        }
    }
    return 0;
}

/* ---- doppelt belegte Bloecke kopieren (nach Durchgang 1, /F) ----------- */
static void clone_dups(void)
{
    unsigned i;
    unsigned long nb;
#ifdef FAPI32
    x_clone();
#endif
    for (i = 0; i < ndup; i++) {
        nb = blk_new();
        if (!nb || rd_blk(dups[i].blk, db) || wr_blk(nb, db)) {
            left = 1;
            continue;
        }
        if (dups[i].where == 0) {               /* Zeiger im Inode        */
            cin_no = 0;
            if (ino_read(dups[i].ino))
                continue;
            wr32(cin + 40 + 4 * dups[i].idx, nb);
            ino_write(dups[i].ino);
        } else {
            if (rd_blk(dups[i].where, db))
                continue;
            wr32(db + 4 * dups[i].idx, nb);
            wr_blk(dups[i].where, db);
        }
    }
}

/* ---- Durchgang 5: Bitmaps und Zaehler ---------------------------------- */
/* hinter dem letzten Eintrag einer Bitmap (db) ist alles belegt          */
static int bm_tail(unsigned long k)
{
    int bad = 0;
    for (; k < 8UL * bs; k++)
        if (!(db[(unsigned)(k >> 3)] & (1 << ((unsigned)k & 7)))) {
            db[(unsigned)(k >> 3)] |= (unsigned char)(1 << ((unsigned)k & 7));
            bad++;
        }
    return bad;
}

static int pass5(void)
{
    unsigned long g, start, cnt, k, fb, fi, ndg, tfb = 0, tfi = 0, ino0 = 1;
    unsigned char m, *bp;
    unsigned bad, dch = 0;
    int ch;

    for (g = 0; g < ngrp; g++, ino0 += ipg) {
        start = first_data + (g << bpgsh);
        cnt = nblk - start < bpg ? nblk - start : bpg;
        /* Block-Bitmap */
        if (rd_blk(gd32(g, 0), db))
            return -1;
#ifdef FAPI32
        if (gd_flags(g) & GF_BLK) {             /* Bitmap nie eingerichtet */
            for (k = fb = 0; k < cnt; k++)
                fb += bit_get(ubm, start - first_data + k);
            if (fb == own_meta(g)) {
                fb = cnt - fb;
                goto inodes;
            }
            wr16(gd(g) + 18, gd16(g, 18) & ~GF_BLK);
            for (k = 0; k < bs; k++)
                db[k] = 0;
        } else
            x_bitmap(g, 24, db);
#endif
        ch = bad = 0;
        fb = 0;
        for (k = 0; k < cnt; k++) {
            int u = bit_get(ubm, start - first_data + k);
            bp = db + (unsigned)(k >> 3);
            m = (unsigned char)(1 << ((unsigned)k & 7));
            if (!u)
                fb++;
            if (((*bp & m) != 0) != u) {
                bad++;
                if (u)
                    *bp |= m;
                else
                    *bp &= (unsigned char)~m;
                ch = 1;
            }
        }
        bad += bm_tail(cnt);
        if (bad) {
            problem();
            puts("Block-Bitmap der Gruppe ");
            put_num(g, -1);
            puts(": ");
            put_num(bad, -1);
            puts(" Bl\x94" "cke falsch markiert\n");
            if (fix)
                wr_blk(gd32(g, 0), db);
        }
        /* Inode-Bitmap */
#ifdef FAPI32
    inodes:
        if (gd_flags(g) & GF_INO) {
            fi = ipg;
            ndg = 0;
            goto count;
        }
#endif
        if (rd_blk(gd32(g, 4), db))
            return -1;
#ifdef FAPI32
        x_bitmap(g, 26, db);
#endif
        bad = 0;
        fi = ndg = 0;
        for (k = 0; k < ipg; k++) {
            unsigned long ino = ino0 + k;
            int u = ino <= ninodes && bit_get(iub, ino);
            bp = db + (unsigned)(k >> 3);
            m = (unsigned char)(1 << ((unsigned)k & 7));
            if (!u)
                fi++;
            else if (bit_get(idb, ino))
                ndg++;
            if (((*bp & m) != 0) != u) {
                bad++;
                if (u)
                    *bp |= m;
                else
                    *bp &= (unsigned char)~m;
            }
        }
        bad += bm_tail(ipg);
        if (bad) {
            problem();
            puts("Inode-Bitmap der Gruppe ");
            put_num(g, -1);
            puts(": ");
            put_num(bad, -1);
            puts(" Inodes falsch markiert\n");
            if (fix)
                wr_blk(gd32(g, 4), db);
        }
        (void)ch;
#ifdef FAPI32
    count:
#endif
        tfb += fb;
        tfi += fi;
        if (gd16(g, 12) != (unsigned)fb || gd16(g, 14) != (unsigned)fi ||
            gd16(g, 16) != (unsigned)ndg) {
            unsigned char __far *p = gd(g);
            problem();
            puts("Z\x84hler der Gruppe ");
            put_num(g, -1);
            puts(" falsch (frei Bl\x94" "cke/Inodes, Verzeichnisse)\n");
            p[12] = (unsigned char)fb;
            p[13] = (unsigned char)(fb >> 8);
            p[14] = (unsigned char)fi;
            p[15] = (unsigned char)(fi >> 8);
            p[16] = (unsigned char)ndg;
            p[17] = (unsigned char)(ndg >> 8);
            dch = 1;
        }
    }
    if (dch && fix) {                           /* Deskriptoren zurueck   */
        unsigned long s0 = (first_data + 1) << sh, ns = ((ngrp << GSH) + 511) >> 9, s;
        unsigned j;
        for (s = 0; s < ns; s++) {
            unsigned char __far *p = (unsigned char __far *)MK_FP(gds, (unsigned)s << 9);
            if (rd_secs(s0 + s, sec, 1))
                continue;
            for (j = 0; j < 512 && ((s << 9) + j) < (ngrp << GSH); j++)
                sec[j] = p[j];
            wr_secs(s0 + s, sec, 1);
        }
    }
    if (rd32(sb + 12) != tfb || rd32(sb + 16) != tfi) {
        if (rd32(sb + 12) != tfb) {
            problem();
            puts("Freie Bl\x94" "cke im Superblock ");
            put_num(rd32(sb + 12), -1);
            puts(", richtig ");
            put_num(tfb, -1);
            puts("\n");
        }
        if (rd32(sb + 16) != tfi) {
            problem();
            puts("Freie Inodes im Superblock ");
            put_num(rd32(sb + 16), -1);
            puts(", richtig ");
            put_num(tfi, -1);
            puts("\n");
        }
        wr32(sb + 12, tfb);
        wr32(sb + 16, tfi);
    }
    return 0;
}

/* ---- Journal nachspielen (/F, wie EXT.IFS Stufe 2) -------------------- */
#define JBD_MAGIC    0xC03B3998UL
#define JI_REVOKE    0x01UL
#define JI_64BIT     0x02UL
#define JI_CSUM2     0x08UL
#define JI_CSUM3     0x10UL
#define JT_ESCAPE    1
#define JT_SAMEUUID  2
#define JT_LAST      8
#define RV_MAX       4096

static unsigned rv_sel, rv_n, j_tsz;
static unsigned long j_max, j_first, j_seq, j_end, j_inc, j_start;
static unsigned char jin[128], jdb[MAXBS];

#endif
static unsigned long crc32c(unsigned long c, const unsigned char *p, unsigned k)
{
    unsigned i;
    while (k--) {
        c ^= *p++;
        for (i = 0; i < 8; i++)
            c = (c & 1) ? (c >> 1) ^ 0x82F63B78UL : c >> 1;
    }
    return c;
}
#ifndef UEXT_CV

static unsigned long j_phys(unsigned long pos)
{
    return bmap(jin, pos);
}

static unsigned long j_next(unsigned long pos)
{
    return ++pos >= j_max ? j_first : pos;
}

static int rv_has(unsigned long blk, unsigned long seq)
{
    unsigned long __far *t = (unsigned long __far *)MK_FP(rv_sel, 0);
    unsigned i;
    for (i = 0; i < rv_n; i++, t += 2)
        if (t[0] == blk && t[1] >= seq)
            return 1;
    return 0;
}

static int rv_add(unsigned long blk, unsigned long seq)
{
    unsigned long __far *t = (unsigned long __far *)MK_FP(rv_sel, 0);
    unsigned i;
    for (i = 0; i < rv_n; i++, t += 2)
        if (t[0] == blk) {
            if (t[1] < seq)
                t[1] = seq;
            return 0;
        }
    if (rv_n >= RV_MAX)
        return -1;
    t[0] = blk;
    t[1] = seq;
    rv_n++;
    return 0;
}

static int j_walk(int pass)
{
    unsigned long pos = j_start, seq = j_seq, b, k, hb;
    unsigned off, tail, fl;
    long guard = (long)j_max;

    tail = (j_inc & (JI_CSUM2 | JI_CSUM3)) ? 4 : 0;
    while (guard-- > 0) {
        if (pass && seq >= j_end)
            return 0;
        b = j_phys(pos);
        if (!in_range(b) || rd_blk(b, jdb))
            return -1;
        if (be32(jdb) != JBD_MAGIC || be32(jdb + 8) != seq)
            break;
        switch ((unsigned)be32(jdb + 4)) {
        case 1:
            for (off = 12;;) {
                if (off + j_tsz + tail > bs)
                    return -1;
                hb = be32(jdb + off);
                fl = (j_inc & JI_CSUM3) ? (unsigned)be32(jdb + off + 4) : jdb[off + 6] << 8 | jdb[off + 7];
                if ((j_inc & JI_64BIT) && be32(jdb + off + 8))
                    return -1;
                pos = j_next(pos);
                if (pass == 2 && !rv_has(hb, seq)) {
                    b = j_phys(pos);
                    if (!in_range(b) || !in_range(hb) || rd_blk(b, db))
                        return -1;
                    if (fl & JT_ESCAPE)
                        wbe32(db, JBD_MAGIC);
                    if (wr_blk(hb, db))
                        return -1;
                }
                off += j_tsz + ((fl & JT_SAMEUUID) ? 0 : 16);
                if (fl & JT_LAST)
                    break;
            }
            break;
        case 2:
            seq++;
            break;
        case 5:
            if (pass == 1) {
                k = be32(jdb + 12);
                if (k > bs)
                    return -1;
                for (off = 16; off + 4 <= (unsigned)k; off += (j_inc & JI_64BIT) ? 8 : 4)
                    if (rv_add(be32(jdb + off + ((j_inc & JI_64BIT) ? 4 : 0)), seq))
                        return -1;
            }
            break;
        default:
            guard = 0;
            continue;
        }
        pos = j_next(pos);
    }
    if (!pass)
        j_end = seq;
    return 0;
}

/* -> 0 nachgespielt (Superblock neu lesen), 1 nicht moeglich, -1 Fehler */
static int j_replay(void)
{
    unsigned long v;
    unsigned off, k;
    if (!jino || (inc & 0x0008UL))
        return 1;
    if (rd_secs(ino_sec(jino, &off), sec, 1))
        return -1;
    for (k = 0; k < 128; k++)
        jin[k] = sec[off + k];
    bm_c[0] = bm_c[1] = bm_c[2] = 0;
    v = j_phys(0);
    if (!in_range(v) || rd_blk(v, jdb))
        return -1;
    if (be32(jdb) != JBD_MAGIC || (be32(jdb + 4) != 3 && be32(jdb + 4) != 4) ||
        be32(jdb + 0x0C) != bs)
        return 1;
    j_max = be32(jdb + 0x10);
    j_first = be32(jdb + 0x14);
    j_seq = be32(jdb + 0x18);
    j_start = be32(jdb + 0x1C);
    j_inc = be32(jdb + 4) == 4 ? be32(jdb + 0x28) : 0;
    if (j_inc & ~(JI_REVOKE | JI_64BIT | JI_CSUM2 | JI_CSUM3))
        return 1;
    j_tsz = (j_inc & JI_CSUM3) ? 16 : ((j_inc & JI_64BIT) ? 12 : 8) + ((j_inc & JI_CSUM2) ? 2 : 0);
    if (!j_first || j_first >= j_max)
        return 1;
    if (!rv_sel && (rv_sel = seg_zero((unsigned)(RV_MAX * 8U))) == 0)
        return 1;
    rv_n = 0;
    if (j_start) {
        if (j_walk(0) || j_walk(1) || j_walk(2))
            return -1;
    } else
        j_end = j_seq;
    if (!all_written())                 /* erst dann das Journal leeren  */
        return -1;
    v = j_phys(0);
    if (rd_blk(v, jdb))
        return -1;
    wbe32(jdb + 0x1C, 0);
    wbe32(jdb + 0x18, j_end + 1);
    if (j_inc & (JI_CSUM2 | JI_CSUM3)) {
        wbe32(jdb + 0xFC, 0);
        wbe32(jdb + 0xFC, crc32c(0xFFFFFFFFUL, jdb, 1024));
    }
    if (wr_blk(v, jdb))
        return -1;
    if (rd_secs(2, sb, 2))
        return -1;
    sb[96] &= (unsigned char)~INC_RECOVER;
    if (wr_sb())
        return -1;
    return 0;
}

/* Ist das Journal brauchbar? Sonst koennte niemand das Laufwerk mehr
   einhaengen; /F macht ext2 daraus, seine Bloecke werden in Durchgang 5 frei */
static int j_good(void)
{
    unsigned long k, b, max;
    unsigned off;
    if (rd_secs(ino_sec(jino, &off), sec, 1))
        return 1;                       /* nicht lesbar: nichts anfassen */
    for (k = 0; k < 128; k++)
        jin[(unsigned)k] = sec[off + (unsigned)k];
    bm_c[0] = bm_c[1] = bm_c[2] = 0;
    if ((rd16(jin) & S_IFMT) != S_IFREG || !rd16(jin + 26) || !in_range(b = j_phys(0)))
        return 0;
    if (rd_blk(b, jdb))
        return 1;
    max = be32(jdb + 0x10);
    if (be32(jdb) != JBD_MAGIC || (be32(jdb + 4) != 3 && be32(jdb + 4) != 4) ||
        be32(jdb + 0x0C) != bs || max > (rd32(jin + 4) >> bshift) ||
        !be32(jdb + 0x14) || be32(jdb + 0x14) >= max)
        return 0;
    for (k = 0; k < (rd32(jin + 4) >> bshift); k++)
        if (!in_range(j_phys(k)))
            return 0;
    return 1;
}

static void j_check(void)
{
    unsigned off, k;
    unsigned long s;
    if (!jino || jino > ninodes || j_good())
        return;
    problem();
    puts("Das Journal ist besch\x84" "digt - ohne Journal ist das Laufwerk ext2.\n");
    if (!fix)
        return;
    s = ino_sec(jino, &off);
    if (rd_secs(s, sec, 1))
        return;
    cmp &= ~CMP_JOURNAL;
    wr32(sb + 92, cmp);
    inc &= ~INC_RECOVER;
    wr32(sb + 96, inc);
    sb[0xFD] = 0;                       /* s_jnl_backup_type, _blocks    */
    for (k = 0; k < 68; k++)
        sb[0x10C + k] = 0;
    jino = 0;
    wr32(sb + 0xE0, 0);
    /* erst der Superblock, dann der Inode: ext3 ohne Journal-Inode haengt
       sonst niemand mehr ein, wenn die Pruefung danach nicht fertig wird */
    wr16(sb + 58, rd16(sb + 58) & ~1u);
    if (wr_sb() || !all_written())
        return;
    for (k = 0; k < 128; k++)
        sec[off + k] = 0;
    wr_secs(s, sec, 1);
}

/* ---- Zusammenfassung ---------------------------------------------------- */
static int kb_units;

static void cline(unsigned long secs, const char *t1, unsigned long c, const char *t2)
{
    put_num(kb_units ? secs >> 1 : secs << 9, 14);
    puts(kb_units ? " KB" : " Byte");
    puts(t1);
    if (t2) {
        put_num(c, 0);
        puts(t2);
    }
    puts("\n");
}

static void summary(void)
{
    unsigned long tot = nblk << sh;
    kb_units = tot >= 0x800000UL;
    puts("Datentr\x84ger mit Seriennummer ");
    put_hex4((sb[104] << 8) | sb[105]);
    putc('-');
    put_hex4((sb[106] << 8) | sb[107]);
    puts("\n\n");
    cline(tot, 
#ifdef FAPI32
          (inc | roc) & 0x4FCUL & ~INC_RECOVER ? " Speicherplatz insgesamt (ext4)" :
#endif
          (cmp & CMP_JOURNAL) ? " Speicherplatz insgesamt (ext3)"
                                   : " Speicherplatz insgesamt (ext2)", 0, 0);
    cline(sdirs, " in ", ndirs, " Verzeichnissen");
    cline(sfiles, " in ", nfiles, " Dateien");
    cline((nblk - first_data - nused) << sh, " verf\x81gbar", 0, 0);
}

#endif
/* ---- Pruefen ------------------------------------------------------------ */
/* Beim Einhaengen nicht sauber? Die Kennung auf der Platte sagt das im
   Betrieb nicht: solange das Laufwerk eingehaengt ist, steht sie auf
   "benutzt" */
static int was_dirty(void)
{
    static struct fapi_fsinfo di;
    return DosQFSInfo(drive, &di) || (di.flags & FSI_DIRTY);
}

static int open_vol(unsigned mode)
{
    hd = DosOpenDrive(drive, mode | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd)) {
        puts(hd == FAPI_ERR_INUSE ? "Das Laufwerk ist gesperrt oder in Benutzung.\n" :
             hd == FAPI_ERR_WP ? "Der Datentr\x84ger ist schreibgesch\x81tzt.\n"
                               : "Laufwerk kann nicht ge\x94" "ffnet werden.\n");
        return -1;
    }
    return 0;
}

/* Superblock lesen und Werte ableiten -> 0 ok, 1 kein ext2, 2 nicht pruefbar */
static int read_sb(void)
{
    unsigned long lb, rev, k;
    n = 0xFFFFFFFFUL;
    if (rd_secs(2, sb, 2) || rd16(sb + 56) != 0xEF53)
        return 1;
    lb = rd32(sb + 24);
    if (lb > 2)
        return 2;
    bshift = (unsigned)(10 + lb);
    bs = 1u << bshift;
    sh = bshift - 9;
    pshift = bshift - 2;
    nblk = rd32(sb + 4);
    rblk = rd32(sb + 8);
    first_data = rd32(sb + 20);
    bpg = rd32(sb + 32);
    ipg = rd32(sb + 40);
    ninodes = rd32(sb);
    rev = rd32(sb + 76);
    inc = rev ? rd32(sb + 96) : 0;
    cmp = rev ? rd32(sb + 92) : 0;
    roc = rev ? rd32(sb + 100) : 0;
    isize = rev ? rd16(sb + 88) : 128;
    first_ino = rev ? rd32(sb + 84) : 11;
    jino = (cmp & CMP_JOURNAL) ? rd32(sb + 0xE0) : 0;
    for (k = 0; k < 4; k++)
        hseed[k] = rd32(sb + 0xEC + 4 * (unsigned)k);
    hsig = !(sb[0x160] & 2);
    if ((nblk >> (32 - sh)) || !ipg || !bpg)
        return 2;
    n = nblk << sh;
    for (bpgsh = 0; bpgsh < 31 && (1UL << bpgsh) != bpg; bpgsh++)
        ;
    if (bpgsh >= 31 || bpg > 8UL * bs || ipg > 8UL * bs)
        return 2;
    if (isize != 128 && isize != 256 && isize != 512 && isize != 1024)
        return 2;
#if defined(FAPI32) && !defined(UEXT_CV)
    if (x_features())
        return 2;
#else
    if (inc & ~(INC_FILETYPE | INC_RECOVER))
        return 2;                               /* ext4-Merkmale            */
    if (roc & ~(RO_SPARSE | RO_LARGE))
        return 2;
    if (cmp & 0x0600UL)                         /* sparse_super2, fast_commit */
        return 2;
#endif
    ngrp = (nblk - first_data + bpg - 1) >> bpgsh;
    if (!ngrp || ngrp > NGRP || ninodes > mul16(ipg, (unsigned)ngrp) || first_ino > ninodes)
        return 2;
    gdt_blocks = ((ngrp << GSH) + bs - 1) >> bshift;
    itb_blocks = (mul16(ipg, isize) + bs - 1) >> bshift;
    return 0;
}

static int load_gd(void)
{
    unsigned long s0 = (first_data + 1) << sh, ns = ((ngrp << GSH) + 511) >> 9, s;
    unsigned j;
    if ((gds = seg_zero((unsigned)(ngrp << GSH))) == 0)   /* 2048: 0 = 64 KB */
        return -1;
    for (s = 0; s < ns; s++) {
        unsigned char __far *p = (unsigned char __far *)MK_FP(gds, (unsigned)s << 9);
        if (rd_secs(s0 + s, sec, 1))
            return -1;
        for (j = 0; j < 512 && ((s << 9) + j) < (ngrp << GSH); j++)
            p[j] = sec[j];
    }
    return 0;
}

#ifndef UEXT_CV                         /* UEXTCV prueft nicht (CHKDSK = UEXT) */
static int do_check(void)
{
#ifdef FAPI32
    int x_gdok;
#endif
    int r;
    unsigned st;

    if (open_vol(fix ? DRV_OPEN_LOCK : DRV_OPEN_READ))
        return 3;
    r = read_sb();
    if (r == 1) {
        puts("Kein ext2/ext3-Datentr\x84ger (Superblock passt nicht).\n");
        DosClose(hd);
        return 3;
    }
    if (r == 2) {
        puts("Der Datentr\x84ger hat ext4-Merkmale oder eine ungew\x94hnliche Einteilung -\n"
             "pr\x81" "fen mit Linux e2fsck.\n");
        DosClose(hd);
        return 3;
    }
    now = unix_now();
    if (load_gd()) {
        puts("Gruppendeskriptoren nicht lesbar.\n");
        DosClose(hd);
        return 3;
    }
    if ((inc & INC_RECOVER) && jino) {
        if (!fix)
            puts("Das Journal ist nicht leer (Laufwerk in Benutzung oder nach einem Absturz);\n"
                 "gepr\x81" "ft wird der Stand an Ort und Stelle.\n");
        else {
            r = j_replay();
            if (r) {
                puts(r < 0 ? "Journal nicht lesbar.\n"
                           : "Das Journal l\x84\xE1t sich nicht nachspielen - mit Linux e2fsck pr\x81" "fen.\n");
                DosClose(hd);
                return 3;
            }
            if (read_sb() || load_gd()) {
                DosClose(hd);
                return 3;
            }
        }
    }
    st = rd16(sb + 58);
    if ((st & 3) != 1 && !autom && was_dirty())
        puts("Der Datentr\x84ger wurde nicht sauber abgemeldet.\n");
#ifdef FAPI32
    /* Seiten kommen erst beim Zugriff: gebraucht werden die Bits aller Bloecke und
       je benutztem Inode gut 3 Byte. Lieber vorher aufhoeren als mittendrin */
    {
        unsigned used = ninodes - rd32(sb + 16);
        if (free_kb && ((nblk >> 13) + (used > ninodes ? ninodes : used) / 341) + 64 > free_kb) {
            puts("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
            DosClose(hd);
            return 3;
        }
    }
#endif
    if ((nub = segs_alloc(ubm, NSEG, ((nblk - first_data) + 7) >> 3)) == 0 ||
        (nib = segs_alloc(iub, NISEG, (ninodes >> 3) + 1)) == 0 ||
        segs_alloc(idb, NISEG, (ninodes >> 3) + 1) == 0 ||
        (nic = segs_alloc(icn, NCSEG, (ninodes + 1) << 1)) == 0 ||
        segs_alloc(ity, NCSEG, (ninodes >> 1) + 1) == 0) {
        puts("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
        DosClose(hd);
        return 3;
    }
#ifdef FAPI32
    x_groups();
#endif
    j_check();
    claim_meta();
#ifdef FAPI32
    x_gdok = !broken;
    if (!broken) {
        x_orphans();
        x_orph_drop();
    }
#endif
    if (!broken && rd32(sb + 0xE8)) {           /* Waisenliste            */
        problem();
        puts("Waisenliste nicht leer (Dateien wurden gel\x94scht, w\x84hrend sie offen waren)\n");
        if (fix)
            wr32(sb + 0xE8, 0);                 /* Waisen: Verweise 0 -> frei */
    }
    if (!broken)
        pass1();
    if (!broken && fix)
        clone_dups();
    if (!broken)
        pass2();
    if (!broken)
        pass3();
#ifdef FAPI32
    if (orph_ino && orph_ino <= ninodes)
        cnt_add(orph_ino, 1);           /* die Waisendatei hat keinen Namen */
#endif
    if (!broken)
        pass4();
    if (!broken)
        pass5();
#ifdef FAPI32
    if (x_bad > 8) {
        puts("Falsche Pr\x81" "fsummen: ");
        put_num(x_bad, -1);
        puts("\n");
    }
    if (errors && x_gdok)
        reseal();
#endif
    if (broken)
        puts("Schwere Fehler: Bitmaps und Z\x84hler wurden nicht ver\x84ndert.\n");
    if (fix && !broken && all_written()) {
        if (!left) {
            st = (st & ~2u) | 1;                /* sauber, ohne Fehler   */
            wr32(sb + 64, now);                 /* s_lastcheck           */
            wr16(sb + 52, 0);                   /* s_mnt_count           */
        }
        wr16(sb + 58, st);                      /* Zaehler auf jeden Fall */
        wr_sb();
    }
    if (fix && !all_written())
        puts("Schreibfehler, nicht alles wurde korrigiert.\n");
    if (errors == 0)
        puts("Keine Fehler gefunden.\n");
    summary();
    DosClose(hd);
    return wlost ? 3 : errors == 0 ? 0 : (fix && !broken && !left) ? 1 : 3;
}

#endif
#include "uext_fmt.c"
#include "uext_boot.c"
#ifdef UEXT_CV
#include "uext_conv.c"
#include "uext_tofat.c"
#endif

#ifndef FAPI32                          /* 7.x: kernel7/chk/uext.c       */
static char bfile[FAPI_PATHLEN];

void main(void)
{
    char *a = args;
    int fmt = 0, quick = 0;
#ifdef UEXT_CV
    int conv = 0, tofat = 0;
#endif

    drive = DosQCurDisk();
    DosGetArgs(args);
    for (;;) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if (a[1] == ':')
            drive = (unsigned)(up(a[0]) - 'A');
        else if (a[0] == '/' && up(a[1]) == 'B' && up(a[2]) == 'O' && a[5] == ':') {
            unsigned k;                 /* /BOOT:Datei                  */
            for (k = 0; a[6 + k] && a[6 + k] != ' ' && k < sizeof(bfile) - 1; k++)
                bfile[k] = a[6 + k];
            bfile[k] = 0;
        }
        else if (a[0] == '/' && up(a[1]) == 'F' && up(a[2]) == 'O')
            fmt = 1;
#ifdef UEXT_CV
        else if (a[0] == '/' && up(a[1]) == 'C' && up(a[2]) == 'O')
            conv = 1;                   /* /CONVERT (uext_conv.c)       */
        else if (a[0] == '/' && up(a[1]) == 'T' && up(a[2]) == 'O')
            tofat = a[3] == '3' ? 32 : 16;  /* /TO16, /TO32 (uext_tofat.c) */
        else if (a[0] == '/' && up(a[1]) == 'N' && up(a[2]) == 'O')
            noea = 1;                   /* /NOEA: Sonderdateien entfallen */
#endif
        else if (a[0] == '/' && up(a[1]) == 'F' && up(a[2]) == 'S' && a[3] == ':')
            f_ext3 = a[4] && a[5] && a[6] && a[7] == '3';   /* /FS:EXT3 */
        else if (a[0] == '/' && up(a[1]) == 'F' && a[2] == ':')
            ;                           /* /F:Groesse (Diskette)        */
        else if (a[0] == '/' && up(a[1]) == 'Q')
            quick = 1;
        else if (a[0] == '/' && up(a[1]) == 'V' && a[2] == ':') {
            unsigned k;
            for (k = 0; a[3 + k] && a[3 + k] != ' ' && k < 16; k++)
                flabel[k] = a[3 + k];
            flabel[k] = 0;
        } else if (a[0] == '/' && (up(a[1]) == 'F' || up(a[1]) == 'R'))
            fix = 1;
        else if (a[0] == '/' && up(a[1]) == 'V')
            verbose = 1;
        else if (a[0] == '/' && up(a[1]) == 'A')
            autom = 1;
        while (*a && *a != ' ')
            a++;
    }
#ifdef UEXT_CV
    if (conv)
        DosExit(do_conv(bfile[0] ? bfile : 0));
    if (tofat)
        DosExit(do_tofat(tofat));
#endif
    if (fmt)
        DosExit(do_format(quick));
#ifdef UEXT_CV
    puts("Aufruf: UEXTCV Laufwerk: /CONVERT [/FS:EXT3] | /TO16 | /TO32 [/NOEA]\n");
    DosExit(4);
#else
    if (bfile[0])
        DosExit(do_boot(bfile));
    DosExit(do_check());
#endif
}
#endif
