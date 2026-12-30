/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXTCV.EXE /CONVERT - FAT12/16/32 in ext2/ext3 umwandeln, ohne Daten
 * zu verschieben (eingebunden in task_uext.c, nur im Bau von UEXTCV.EXE:
 * task_uextcv.c setzt UEXT_CV; gestartet von CONVERT.EXE):
 *
 *   CONVERT X: /FS:EXT2|EXT3  ->  CHKDSK X:, dann UEXTCV X: /CONVERT
 *                                 [/FS:EXT3] [/BOOT:EXTBOOT.BIN]
 *
 * Vorgehen wie UHPFS /CONVERT (apps/uhpfs_conv.c): Die Dateien bleiben,
 * wo sie sind - ein ext-Block ist hoechstens so gross wie ein Cluster
 * (1, 2 oder 4 KB) und liegt auf Clustergrenze, die Clusterkette wird
 * zur Blockliste des Inodes (direkt, einfach/zweifach/dreifach
 * indirekt). Damit die Bloecke auf Clustergrenze liegen, rueckt der
 * Anfang der Partition um bis zu 7 Sektoren nach hinten, wenn der
 * Datenbereich der FAT nicht auf einer Blockgrenze beginnt (FAT16 immer:
 * 1 reservierter Sektor + 32 Sektoren Stamm); dann braucht es danach
 * einen Neustart, weil der Kernel den alten Anfang kennt.
 *
 * ext2 will Bitmaps und Inode-Tabelle jeder Gruppe in der Gruppe selbst
 * (Linux prueft das). UEXTCV sucht dafuer je Gruppe die Stelle, auf der
 * am wenigsten belegt ist; Cluster dort und auf den festen Stellen
 * (Superblock-Kopien und Deskriptoren der Gruppen 0, 1, 3^n, 5^n, 7^n)
 * werden vorher in freie Cluster kopiert (Liste alt -> neu). Inode-
 * Tabellen, Verzeichnisse, indirekte Bloecke, lost+found und das Journal
 * (ext3) entstehen in Clustern, die in der FAT frei sind. Die FAT selbst
 * und der Bereich davor werden bis zum Schluss nicht angeruehrt: bricht
 * die Umwandlung vorher ab (Platz, Fehler), ist das Laufwerk unveraendert
 * FAT. Erst ganz am Ende kommen Superblock und Deskriptoren der Gruppe 0
 * an ihre feste Stelle (im alten FAT-Bereich), der Startcode (mit /BOOT)
 * und der Partitionstyp 83h. Nur dieser letzte Schritt ist nicht
 * abgesichert.
 *
 * Namen: lange VFAT-Namen bzw. aus EA DATA. SF (wie UHPFS) als UTF-8,
 * sonst der 8.3-Name (Kleinschreibung nach NT-Kennung). Zeiten von
 * Ortszeit nach UTC (TZ wie EXT.IFS, apps/tz.c). Schreibgeschuetzt wird
 * zu r--r--r--; versteckt/System gibt es in ext2 nicht. EA DATA. SF und
 * die Bezeichnung (wird zum Namen des Datentraegers) entfallen.
 */
#include "tz.h"

/* fuer apps/tz.c (sonst aus util.o, das 8 KB Puffer mitbraechte) */
void scopy(char *d, const char *s, unsigned max)
{
    while (max > 1 && *s) {
        *d++ = *s++;
        max--;
    }
    *d = 0;
}

#define F_BAD 0x0FFFFFF7UL
#define F_EOC 0x0FFFFFF8UL
#define CV_NRM 8192                     /* umgezogene Cluster (64 KB)    */
#define CV_NDL 16384                    /* Bloecke je Verzeichnis        */

static unsigned long c_res, c_fatsz, c_root, c_rootsec, c_data, c_nclus, c_rootclus;
static unsigned long c_po, c_dblk, c_hidden, c_ntot, c_last;
static unsigned c_spc, c_type, cv_err, c_cpbsh;
static unsigned char fcs[1024];         /* FAT, zwei Sektoren            */
static unsigned long fcs_sec = 0xFFFFFFFFUL;
static unsigned char fsb[512];          /* Verzeichnissektor der FAT     */
static unsigned cbm[NSEG];              /* in der FAT belegt / FAT-Bereich */
static unsigned rm_sel, nrm;            /* umgezogen: alt, neu (je 4 B)  */
static unsigned dl_sel, ndl;            /* Bloecke des Verzeichnisses    */
static unsigned dst_sel, ndst;          /* Verzeichnisstapel             */
static unsigned bt_sel, bt_len;         /* EXTBOOT.BIN (Kopie)           */
static unsigned long cv_files, cv_dirs, cv_moved, cv_ino, a_cur, r_cur;
static unsigned char cvlabel[12];
static int counting;

static void cv_fail(const char *m)
{
    if (!cv_err) {
        puts(m);
        puts("\n");
    }
    cv_err = 1;
}

/* dasselbe fuer au_div/fat2unix/unix2fat (wie apps/arcutil.c) */
static const unsigned short cv_md[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };

unsigned long au_div(unsigned long v, unsigned long d, unsigned long *rem)
{
    unsigned long q = 0, m = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        m = (m << 1) | ((v >> i) & 1);
        if (m >= d) {
            m -= d;
            q |= 1UL << i;
        }
    }
    if (rem)
        *rem = m;
    return q;
}

unsigned long fat2unix(unsigned date, unsigned time)
{
    unsigned y = 1980 + (date >> 9), m = (date >> 5) & 15, d = date & 31, k;
    unsigned long days;
    if (m < 1 || m > 12)
        m = 1;
    if (d < 1)
        d = 1;
    days = 3652;
    for (k = 1980; k < y; k++)
        days += SCHALT(k) ? 366 : 365;
    days += cv_md[m - 1] + d - 1;
    if (m > 2 && SCHALT(y))
        days++;
    return (mul16(days, 43200U) << 1) +
           mul16(time >> 11, 3600) + ((time >> 5) & 63) * 60U + ((time & 31) << 1);
}

void unix2fat(unsigned long t, unsigned *date, unsigned *time)
{
    unsigned long r;
    unsigned days, y, m, n, rr;
    days = (unsigned)au_div(t >> 1, 43200U, &r);
    r = (r << 1) | (t & 1);
    if (days < 3652) {
        *date = (1 << 5) | 1;
        *time = 0;
        return;
    }
    days -= 3652;
    for (y = 1980; ; y++) {
        n = SCHALT(y) ? 366 : 365;
        if (days < n)
            break;
        days -= n;
        if (y == 2107) {
            *date = (127 << 9) | (12 << 5) | 31;
            *time = (23 << 11) | (59 << 5) | 29;
            return;
        }
    }
    for (m = 11; m > 0; m--)
        if (days >= cv_md[m] + (m >= 2 && SCHALT(y) ? 1 : 0))
            break;
    days -= cv_md[m] + (m >= 2 && SCHALT(y) ? 1 : 0);
    *date = ((y - 1980) << 9) | ((m + 1) << 5) | (days + 1);
    n = (unsigned)au_div(r, 3600, &r);
    rr = (unsigned)r;
    *time = (n << 11) | ((rr / 60) << 5) | ((rr % 60) >> 1);
}

/* ---- Sektoren in alten Koordinaten (FAT, fester Stamm) ---------------- */
static int old_rd(unsigned long s, void *buf, unsigned k)
{
    unsigned long o = boff;
    int r;
    boff = 0;
    r = rd_secs(s, buf, k);
    boff = o;
    return r;
}

static int old_wr(unsigned long s, void *buf, unsigned k)
{
    unsigned long o = boff;
    int r;
    boff = 0;
    r = wr_secs(s, buf, k);
    boff = o;
    return r;
}

/* ---- FAT lesen ----------------------------------------------------------- */
static unsigned long fat_get(unsigned long c)
{
    unsigned long off, s, v;
    unsigned o;
    if (c_type == 12)
        off = c + (c >> 1);
    else if (c_type == 16)
        off = c << 1;
    else
        off = c << 2;
    s = c_res + (off >> 9);
    o = (unsigned)off & 511;
    if (s != fcs_sec) {
        if (old_rd(s, fcs, 2)) {
            cv_fail("Lesefehler in der FAT.");
            return F_BAD;
        }
        fcs_sec = s;
    }
    if (c_type == 12) {
        v = rd16(fcs + o);
        v = (c & 1) ? v >> 4 : v & 0xFFF;
        if (v >= 0xFF7)
            v += 0x0FFFF000UL;
    } else if (c_type == 16) {
        v = rd16(fcs + o);
        if (v >= 0xFFF7)
            v += 0x0FFF0000UL;
    } else
        v = rd32(fcs + o) & 0x0FFFFFFFUL;
    return v;
}

/* ---- Cluster und Bloecke ------------------------------------------------ */
static unsigned long __far *rm_p(unsigned i)
{
    return (unsigned long __far *)MK_FP(rm_sel, i << 3);
}

/* Cluster -> erster Block (nach dem Umzug) */
static unsigned long c2b(unsigned long c)
{
    unsigned lo = 0, hi = nrm, mid;
    while (lo < hi) {                   /* Liste nach alt sortiert       */
        mid = (lo + hi) >> 1;
        if (rm_p(mid)[0] < c)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < nrm && rm_p(lo)[0] == c)
        c = rm_p(lo)[1];
    return c_dblk + ((c - 2) << c_cpbsh);
}

static void bits_range(unsigned *t, unsigned long b, unsigned long cnt)
{
    while (cnt--)
        bit_set(t, b++, 1);
}

/* freier Block (in der FAT frei, nicht vergeben) -> Block, 0 = voll */
static unsigned long alloc_blk(void)
{
    unsigned long k;
    for (k = 0; k < nblk; k++) {
        if (a_cur >= nblk)
            a_cur = first_data;
        if (!bit_get(cbm, a_cur) && !bit_get(ubm, a_cur)) {
            bit_set(ubm, a_cur, 1);
            return a_cur++;
        }
        a_cur++;
    }
    cv_fail("Zu wenig freier Platz f\x81r die ext-Verwaltungsdaten.");
    return 0;
}

/* freien Cluster fuer einen Umzug (von oben her) -> Cluster, 0 = keiner */
static unsigned long alloc_clus(void)
{
    unsigned long b;
    unsigned j;
    while (r_cur >= 2) {
        b = c_dblk + ((r_cur - 2) << c_cpbsh);
        for (j = 0; j < (1u << c_cpbsh); j++)
            if (bit_get(cbm, b + j) || bit_get(ubm, b + j))
                break;
        if (j == (1u << c_cpbsh)) {
            bits_range(cbm, b, 1UL << c_cpbsh);
            return r_cur--;
        }
        r_cur--;
    }
    return 0;
}

/* Block b ist fest vergeben: liegt dort ein Cluster der FAT, umziehen */
static int reloc_blk(unsigned long b)
{
    unsigned long c, t, s, d;
    unsigned j;
    if (b < c_dblk || b >= c_last || !bit_get(cbm, b))
        return 0;
    c = 2 + ((b - c_dblk) >> c_cpbsh);
    if (nrm && rm_p(nrm - 1)[0] == c)
        return 0;                       /* schon umgezogen               */
    if (nrm >= CV_NRM) {
        cv_fail("Zu viele Cluster m\x81\xE1ten umziehen.");
        return -1;
    }
    if ((t = alloc_clus()) == 0) {
        cv_fail("Zu wenig freier Platz f\x81r die ext-Verwaltungsdaten.");
        return -1;
    }
    s = c_dblk + ((c - 2) << c_cpbsh);
    d = c_dblk + ((t - 2) << c_cpbsh);
    for (j = 0; j < (1u << c_cpbsh); j++)
        if (rd_blk(s + j, xb) || wr_blk(d + j, xb)) {
            cv_fail("Fehler beim Umziehen eines Clusters.");
            return -1;
        }
    rm_p(nrm)[0] = c;
    rm_p(nrm)[1] = t;
    nrm++;
    cv_moved++;
    return 0;
}

/* ---- Zeit ---------------------------------------------------------------- */
static unsigned long loc2utc(unsigned long l)
{
    int dst;
    return l - tz_off(l - tz_off(l, &dst), &dst);
}

/* FAT-Datum/-Zeit (Ortszeit) -> Sekunden seit 1970, UTC */
static unsigned long dos2utc(unsigned dd, unsigned tm)
{
    static const unsigned char md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    unsigned y = 1980 + (dd >> 9), m = (dd >> 5) & 15, d = dd & 31, k;
    unsigned long days = 0, l;
    if (!dd)
        return now;
    if (m < 1 || m > 12)
        m = 1;
    if (!d)
        d = 1;
    for (k = 1970; k < y; k++)
        days += SCHALT(k) ? 366 : 365;
    for (k = 0; k + 1 < m; k++)
        days += md[k] + (k == 1 && SCHALT(y));
    days += d - 1;
    l = (mul16(days, 43200) << 1) + mul16(tm >> 11, 3600) +
        ((tm >> 5) & 63) * 60U + (tm & 31) * 2U;
    return loc2utc(l);
}

/* ---- Verzeichnis der FAT lesen (Sektor fuer Sektor) -------------------- */
static unsigned long rd_clus, rd_sec, rd_left, rd_guard;

static void dir_open(unsigned long clus)
{
    rd_clus = clus;
    rd_guard = 0;
    if (!clus) {                        /* fester Stamm (FAT12/16)       */
        rd_sec = c_root;
        rd_left = c_rootsec;
    } else {
        rd_sec = c2b(clus) << sh;
        rd_left = c_spc;
    }
}

/* naechster Sektor nach fsb -> 0, 1 = Ende */
static int dir_sec(void)
{
    if (!rd_left) {
        if (!rd_clus)
            return 1;
        rd_clus = fat_get(rd_clus);
        if (rd_clus >= F_EOC)
            return 1;
        if (rd_clus < 2 || rd_clus >= c_nclus + 2 || ++rd_guard > c_nclus) {
            cv_fail("Verzeichniskette besch\x84" "digt - zuerst CHKDSK /F.");
            return 1;
        }
        rd_sec = c2b(rd_clus) << sh;
        rd_left = c_spc;
    }
    if (rd_clus ? rd_secs(rd_sec, fsb, 1) : old_rd(rd_sec, fsb, 1)) {
        cv_fail("Lesefehler in einem Verzeichnis.");
        return 1;
    }
    rd_sec++;
    rd_left--;
    return 0;
}

/* ---- Namen -------------------------------------------------------------- */
static const unsigned short cv437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};
static const unsigned char lfnpos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

static unsigned short lfn[260];
static unsigned lfn_n, lfn_ok;
static unsigned char lfn_sum;
static unsigned char nmb[256];          /* Name als UTF-8                */

/* lange Namen aus EA DATA. SF (Saetze wie kernel/fat.c, Aufbau siehe
   apps/uhpfs_conv.c): Datei bis 256 KB in bis zu vier Segmenten, je
   Verzeichnis die Liste der Saetze in ea_lsel */
#define EA_NSEG 4
static unsigned ea_seg[EA_NSEG], ea_lsel, ea_ln;
static unsigned long ea_len;

static unsigned char __far *ea_p(unsigned long o)
{
    return (unsigned char __far *)MK_FP(ea_seg[(unsigned)(o >> 16)], (unsigned)o);
}

static unsigned long ea_rd32(const unsigned char __far *p)
{
    return p[2] | ((unsigned long)p[3] << 8) | ((unsigned long)p[4] << 16) |
           ((unsigned long)p[5] << 24);
}

static int ea_load(void)
{
    static const unsigned char n83[11] = { 'E', 'A', ' ', 'D', 'A', 'T', 'A', ' ', 'S', 'F', ' ' };
    unsigned i, k, m;
    unsigned long c = 0, size = 0, o, sec, guard = 0;
    int found = 0;
    dir_open(c_type == 32 ? c_rootclus : 0);
    while (!found && !cv_err && !dir_sec())
        for (i = 0; i < 512 && !found; i += 32) {
            if (!fsb[i])
                break;
            for (k = 0; k < 11 && fsb[i + k] == n83[k]; k++)
                ;
            if (k == 11 && !(fsb[i + 11] & 0x18)) {
                c = rd16(fsb + i + 26);
                if (c_type == 32)
                    c |= (unsigned long)rd16(fsb + i + 20) << 16;
                size = rd32(fsb + i + 28);
                found = 1;
            }
        }
    if (cv_err || !found || size < 32)
        return cv_err;
    if (size > (unsigned long)EA_NSEG << 16) {
        cv_fail("EA DATA. SF ist zu gro\xE1 - zuerst CONVERT /LFN:VFAT.");
        return 1;
    }
    for (i = 0; i < EA_NSEG && ((unsigned long)i << 16) < size; i++) {
        o = size - ((unsigned long)i << 16);
        if (FAPI_FAILED(ea_seg[i] = DosAllocSeg(o >= 0xFFF0UL ? 0 : ((unsigned)o + 15) & ~15U))) {
            cv_fail("Zu wenig Arbeitsspeicher f\x81r EA DATA. SF.");
            return 1;
        }
    }
    o = (size >> 5) << 2;
    if (FAPI_FAILED(ea_lsel = DosAllocSeg(o >= 0xFFF0UL ? 0 : ((unsigned)o + 15) & ~15U))) {
        cv_fail("Zu wenig Arbeitsspeicher f\x81r EA DATA. SF.");
        return 1;
    }
    for (o = 0; o < size && !cv_err; ) {
        if (c < 2 || c >= c_nclus + 2 || ++guard > c_nclus) {
            cv_fail("EA DATA. SF besch\x84" "digt - zuerst CHKDSK /F.");
            return 1;
        }
        sec = c2b(c) << sh;
        for (k = 0; k < c_spc && o < size; k++) {
            if (rd_secs(sec + k, fsb, 1)) {
                cv_fail("Lesefehler in EA DATA. SF.");
                return 1;
            }
            m = size - o < 512 ? (unsigned)(size - o) : 512;
            for (i = 0; i < m; i++)
                ea_p(o + i)[0] = fsb[i];
            o += m;
        }
        if (o < size)
            c = fat_get(c);
    }
    ea_len = size & ~31UL;
    return cv_err;
}

static void ea_dir(unsigned long dc)
{
    unsigned long o, __far *l;
    unsigned char __far *q;
    ea_ln = 0;
    if (!ea_len)
        return;
    l = (unsigned long __far *)MK_FP(ea_lsel, 0);
    for (o = 0; o + 32 <= ea_len; o += (unsigned long)q[1] << 5) {
        q = ea_p(o);
        if (!q[1])
            break;
        if ((q[0] == 'L' || q[0] == 'l' || q[0] == 'W' || q[0] == 'w') && ea_rd32(q) == dc &&
            ea_ln < 16384)
            l[ea_ln++] = o;
    }
}

static void ea_name(const unsigned char *e, unsigned char sum)
{
    unsigned long __far *l = (unsigned long __far *)MK_FP(ea_lsel, 0), o;
    unsigned char __far *q;
    unsigned i, k, len, w;
    for (i = 0; i < ea_ln; i++) {
        q = ea_p(l[i]);
        for (k = 0; k < 11 && q[6 + k] == e[k]; k++)
            ;
        if (k < 11)
            continue;
        len = q[17];
        w = q[0] == 'W' || q[0] == 'w';
        if (!len || 18 + (unsigned long)(w ? 2 * len : len) > (unsigned long)q[1] << 5 ||
            l[i] + ((unsigned long)q[1] << 5) > ea_len)
            return;
        o = l[i] + 18;
        for (k = 0; k < len; k++)
            if (w) {
                lfn[k] = ea_p(o)[0] | ((unsigned)ea_p(o + 1)[0] << 8);
                o += 2;
            } else {
                unsigned char c = ea_p(o++)[0];
                lfn[k] = c < 0x80 ? c : cv437u[c - 0x80];
            }
        lfn_n = len;
        lfn_ok = 1;
        lfn_sum = sum;
        return;
    }
}

/* Zeichen u als UTF-8 an out[k] -> neue Laenge (0xFFFF: passt nicht) */
static unsigned put_u8(unsigned char *out, unsigned k, unsigned long u)
{
    if (u < 0x80) {
        if (k + 1 > 255)
            return 0xFFFF;
        out[k++] = (unsigned char)u;
    } else if (u < 0x800) {
        if (k + 2 > 255)
            return 0xFFFF;
        out[k++] = (unsigned char)(0xC0 | (u >> 6));
        out[k++] = (unsigned char)(0x80 | (u & 63));
    } else if (u < 0x10000UL) {
        if (k + 3 > 255)
            return 0xFFFF;
        out[k++] = (unsigned char)(0xE0 | (u >> 12));
        out[k++] = (unsigned char)(0x80 | ((u >> 6) & 63));
        out[k++] = (unsigned char)(0x80 | (u & 63));
    } else {
        if (k + 4 > 255)
            return 0xFFFF;
        out[k++] = (unsigned char)(0xF0 | (u >> 18));
        out[k++] = (unsigned char)(0x80 | ((u >> 12) & 63));
        out[k++] = (unsigned char)(0x80 | ((u >> 6) & 63));
        out[k++] = (unsigned char)(0x80 | (u & 63));
    }
    return k;
}

/* Eintrag e -> Name in nmb (UTF-8), Laenge; 0 = kein brauchbarer Name */
static unsigned ent_name(const unsigned char *e)
{
    unsigned i, k = 0, j;
    unsigned char sum = 0;
    unsigned long u;
    for (i = 0; i < 11; i++)
        sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + e[i]);
    if (lfn_ok && lfn_n && sum == lfn_sum) {
        for (i = 0; i < lfn_n && k != 0xFFFF; i++) {
            u = lfn[i];
            if (u >= 0xD800 && u < 0xDC00 && i + 1 < lfn_n && lfn[i + 1] >= 0xDC00 &&
                lfn[i + 1] < 0xE000) {
                u = 0x10000UL + ((u - 0xD800) << 10) + (lfn[i + 1] - 0xDC00);
                i++;
            }
            if (!u || u == '/')
                break;
            k = put_u8(nmb, k, u);
        }
        if (i == lfn_n && k && k != 0xFFFF)
            return k;
        k = 0;
    }
    for (j = 8; j && e[j - 1] == ' '; j--)
        ;
    for (i = 0; i < j; i++) {
        unsigned char c = (i == 0 && e[0] == 5) ? 0xE5 : e[i];
        if ((e[12] & 0x08) && c >= 'A' && c <= 'Z')
            c += 32;
        k = put_u8(nmb, k, c < 0x80 ? c : cv437u[c - 0x80]);
    }
    if (e[8] != ' ') {
        nmb[k++] = '.';
        for (j = 11; e[j - 1] == ' '; j--)
            ;
        for (i = 8; i < j; i++) {
            unsigned char c = e[i];
            if ((e[12] & 0x10) && c >= 'A' && c <= 'Z')
                c += 32;
            k = put_u8(nmb, k, c < 0x80 ? c : cv437u[c - 0x80]);
        }
    }
    return k;
}

/* ---- Inodes ------------------------------------------------------------- */
static unsigned long isc_s = 0xFFFFFFFFUL;      /* Sektor in isec        */
static int isc_dirty;

static int isc_flush(void)
{
    if (isc_dirty && wr_secs(isc_s, isec, 1))
        return -1;
    isc_dirty = 0;
    return 0;
}

/* cin (256 Byte) als Inode ino schreiben */
static int ino_put(unsigned long ino)
{
    unsigned off, k;
    unsigned long s = ino_sec(ino, &off);
    if (s != isc_s) {
        if (isc_flush() || rd_secs(s, isec, 1)) {
            cv_fail("Schreibfehler in der Inode-Tabelle.");
            return -1;
        }
        isc_s = s;
    }
    for (k = 0; k < 256; k++)
        isec[off + k] = cin[k];
    isc_dirty = 1;
    return 0;
}

static unsigned long ino_new(int dir)
{
    unsigned long g;
    if (cv_ino >= ninodes) {
        cv_fail("Zu viele Dateien f\x81r die Inode-Tabellen.");
        return 0;
    }
    if (dir) {
        g = udivmod(cv_ino, ipg);       /* Inode cv_ino + 1              */
        gd_put16(g, 16, gd16(g, 16) + 1);
    }
    return ++cv_ino;
}

/* ---- Blockliste eines Inodes (in cin) schreiben ------------------------- */
#define pm_buf(lv) (ib[lv])
static unsigned long pm_blk[3], pm_lb, pm_nind;

static void pm_begin(void)
{
    pm_lb = 0;
    pm_nind = 0;
    pm_blk[0] = pm_blk[1] = pm_blk[2] = 0;
}

static int pm_flush(unsigned lv)
{
    if (pm_blk[lv] && wr_blk(pm_blk[lv], pm_buf(lv))) {
        cv_fail("Schreibfehler.");
        return -1;
    }
    pm_blk[lv] = 0;
    return 0;
}

/* neuer Zeigerblock der Stufe lv (0 = einfach indirekt) */
static int pm_new(unsigned lv)
{
    unsigned long b;
    if (pm_flush(lv) || (b = alloc_blk()) == 0)
        return -1;
    pm_blk[lv] = b;
    fzero(pm_buf(lv), bs);
    pm_nind++;
    return 0;
}

static int pm_add(unsigned long b)
{
    unsigned long lb = pm_lb++;
    unsigned ppb = bs >> 2, psh = bshift - 2;
    if (lb < 12) {
        wr32(cin + 40 + ((unsigned)lb << 2), b);
        return 0;
    }
    lb -= 12;
    if (lb < ppb) {
        if (!lb) {
            if (pm_new(0))
                return -1;
            wr32(cin + 88, pm_blk[0]);
        }
        wr32(pm_buf(0) + ((unsigned)lb << 2), b);
        return 0;
    }
    lb -= ppb;
    if (lb < (1UL << (psh << 1))) {
        if (!lb) {
            if (pm_new(1))
                return -1;
            wr32(cin + 92, pm_blk[1]);
        }
        if (!((unsigned)lb & (ppb - 1))) {
            if (pm_new(0))
                return -1;
            wr32(pm_buf(1) + ((unsigned)(lb >> psh) << 2), pm_blk[0]);
        }
        wr32(pm_buf(0) + (((unsigned)lb & (ppb - 1)) << 2), b);
        return 0;
    }
    lb -= 1UL << (psh << 1);
    if (!lb) {
        if (pm_new(2))
            return -1;
        wr32(cin + 96, pm_blk[2]);
    }
    if (!(lb & ((1UL << (psh << 1)) - 1))) {
        if (pm_new(1))
            return -1;
        wr32(pm_buf(2) + ((unsigned)(lb >> (psh << 1)) << 2), pm_blk[1]);
    }
    if (!((unsigned)lb & (ppb - 1))) {
        if (pm_new(0))
            return -1;
        wr32(pm_buf(1) + ((unsigned)(lb >> psh) & (ppb - 1)) * 4, pm_blk[0]);
    }
    wr32(pm_buf(0) + (((unsigned)lb & (ppb - 1)) << 2), b);
    return 0;
}

static int pm_end(void)
{
    return pm_flush(0) || pm_flush(1) || pm_flush(2) ? -1 : 0;
}

/* Inode in cin anlegen (256 Byte, wie mk_ino in uext_fmt.c) */
static void cv_ino_head(unsigned mode, unsigned links, unsigned long size,
                        unsigned long at, unsigned long mt, unsigned long ct)
{
    fzero(cin, 256);
    wr16(cin, mode);
    wr32(cin + 4, size);
    wr32(cin + 8, at);
    wr32(cin + 12, mt);                 /* ctime: letzte Aenderung       */
    wr32(cin + 16, mt);
    wr16(cin + 26, links);
    wr16(cin + 128, 32);
    wr32(cin + 144, ct);                /* i_crtime                      */
}

/* ---- Verzeichnisse aufbauen -------------------------------------------- */
static unsigned d_used, d_last;         /* in db: belegt, letzter Eintrag */

static unsigned long __far *dl_p(unsigned i)
{
    return (unsigned long __far *)MK_FP(dl_sel, i << 2);
}

static int d_flush(void)
{
    unsigned long b;
    if (!d_used)
        return 0;
    wr16(db + d_last + 4, bs - d_last); /* letzter Eintrag bis zum Ende  */
    if (ndl >= CV_NDL) {
        cv_fail("Verzeichnis zu gro\xE1.");
        return -1;
    }
    if ((b = alloc_blk()) == 0)
        return -1;
    if (wr_blk(b, db)) {
        cv_fail("Schreibfehler.");
        return -1;
    }
    *dl_p(ndl++) = b;
    d_used = 0;
    return 0;
}

static int d_add(unsigned long ino, const unsigned char *nm, unsigned nl, unsigned ft)
{
    unsigned rec = (8 + nl + 3) & ~3u, k;
    if (d_used + rec > bs && d_flush())
        return -1;
    if (!d_used)
        fzero(db, bs);
    wr32(db + d_used, ino);
    wr16(db + d_used + 4, rec);
    db[d_used + 6] = (unsigned char)nl;
    db[d_used + 7] = (unsigned char)ft;
    for (k = 0; k < nl; k++)
        db[d_used + 8 + k] = nm[k];
    d_last = d_used;
    d_used += rec;
    return 0;
}

struct cvdir {                          /* offenes Verzeichnis (Stapel)  */
    unsigned long clus, ino, up, at, mt, ct;
};

static void push_d(unsigned long clus, unsigned long ino, unsigned long up_,
                   unsigned long at, unsigned long mt, unsigned long ct)
{
    struct cvdir __far *p;
    if (ndst >= 0xFFF0U / sizeof(struct cvdir)) {
        cv_fail("Zu viele Verzeichnisse.");
        return;
    }
    p = (struct cvdir __far *)MK_FP(dst_sel, ndst * sizeof(struct cvdir));
    p->clus = clus;
    p->ino = ino;
    p->up = up_;
    p->at = at;
    p->mt = mt;
    p->ct = ct;
    ndst++;
}

/* Datei: Clusterkette -> Blockliste in cin; sz Byte */
static int map_file(unsigned long c, unsigned long sz)
{
    unsigned long nb = (sz >> bshift) + ((sz & (bs - 1)) != 0), done = 0, b, guard = 0;
    unsigned j;
    pm_begin();
    while (done < nb) {
        if (c < 2 || c >= c_nclus + 2 || ++guard > c_nclus) {
            cv_fail("Datei k\x81rzer als ihre Gr\x94\xE1" "e - zuerst CHKDSK /F.");
            return -1;
        }
        b = c2b(c);
        for (j = 0; j < (1u << c_cpbsh) && done < nb; j++, done++) {
            bit_set(ubm, b + j, 1);
            if (pm_add(b + j))
                return -1;
        }
        if (done < nb)
            c = fat_get(c);
    }
    if (pm_end())
        return -1;
    wr32(cin + 28, (nb + pm_nind) << sh);
    return 0;
}

static void conv_dir(struct cvdir __far *me)
{
    unsigned long clus = me->clus, ino = me->ino, cf, sz, ci, at, mt, ct;
    unsigned i, nl, nsub = 0;
    int isroot = ino == 2;
    unsigned char *e;

    lfn_n = 0;
    lfn_ok = 0;
    if (!counting) {
        ndl = 0;
        d_used = 0;
        if (d_add(ino, (const unsigned char *)".", 1, 2) ||
            d_add(me->up, (const unsigned char *)"..", 2, 2) ||
            (isroot && d_add(11, (const unsigned char *)"lost+found", 10, 2)))
            return;
    }
    ea_dir(isroot ? 0 : clus);
    dir_open(clus);
    while (!cv_err && !dir_sec()) {
        for (i = 0; i < 512 && !cv_err; i += 32) {
            e = fsb + i;
            if (!e[0])
                goto done;
            if (e[0] == 0xE5) {
                lfn_ok = 0;
                continue;
            }
            if (e[11] == 0x0F) {        /* VFAT-Teil                     */
                unsigned o = e[0] & 0x3F, j;
                if (e[0] & 0x40) {
                    lfn_ok = o >= 1 && o <= 20;
                    lfn_n = o * 13;
                    lfn_sum = e[13];
                }
                if (!lfn_ok || o < 1 || (unsigned)(o - 1) * 13 >= lfn_n || e[13] != lfn_sum) {
                    lfn_ok = 0;
                    continue;
                }
                for (j = 0; j < 13; j++) {
                    unsigned short u = rd16(e + lfnpos[j]);
                    unsigned p = (o - 1) * 13 + j;
                    if (u == 0 || u == 0xFFFF) {
                        if (p < lfn_n)
                            lfn_n = p;
                        break;
                    }
                    lfn[p] = u;
                }
                continue;
            }
            if (e[11] & 0x08) {         /* Bezeichnung                   */
                if (isroot && !cvlabel[0]) {
                    unsigned k;
                    for (k = 0; k < 11; k++)
                        cvlabel[k] = e[k];
                    for (k = 11; k && cvlabel[k - 1] == ' '; k--)
                        ;
                    cvlabel[k] = 0;
                }
                lfn_ok = 0;
                continue;
            }
            if (e[0] == '.' && (e[1] == ' ' || e[1] == '.')) {
                lfn_ok = 0;
                continue;
            }
            if (isroot && ea_len && !(e[11] & 0x10) && e[0] == 'E' && e[1] == 'A' &&
                e[2] == ' ' && e[3] == 'D' && e[8] == 'S' && e[9] == 'F' && e[10] == ' ') {
                lfn_ok = 0;             /* EA DATA. SF: nicht uebernehmen */
                lfn_n = 0;
                continue;
            }
            if (ea_ln) {                /* kein passender VFAT-Name:     */
                unsigned char sum = 0;  /* langer Name aus EA DATA. SF   */
                unsigned j;
                for (j = 0; j < 11; j++)
                    sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + e[j]);
                if (!(lfn_ok && lfn_n && sum == lfn_sum))
                    ea_name(e, sum);
            }
            nl = ent_name(e);
            lfn_ok = 0;
            lfn_n = 0;
            if (!nl)
                continue;
            if (isroot && nl == 10 && nmb[0] == 'l' && nmb[4] == '+' && nmb[5] == 'f' &&
                nmb[9] == 'd') {
                cv_fail("Im Stamm gibt es schon lost+found - bitte umbenennen.");
                return;
            }
            cf = rd16(e + 26);
            if (c_type == 32)
                cf |= (unsigned long)rd16(e + 20) << 16;
            sz = rd32(e + 28);
            if (counting) {
                if (e[11] & 0x10) {
                    if (cf < 2 || cf >= c_nclus + 2) {
                        cv_fail("Verzeichnis ohne Cluster - zuerst CHKDSK /F.");
                        return;
                    }
                    push_d(cf, 0, 0, 0, 0, 0);
                    cv_dirs++;
                } else
                    cv_files++;
                continue;
            }
            mt = dos2utc(rd16(e + 24), rd16(e + 22));
            ct = rd16(e + 16) ? dos2utc(rd16(e + 16), rd16(e + 14)) : mt;
            at = rd16(e + 18) ? dos2utc(rd16(e + 18), 0) : mt;
            if (e[11] & 0x10) {         /* Unterverzeichnis              */
                if (cf < 2 || cf >= c_nclus + 2) {
                    cv_fail("Verzeichnis ohne Cluster - zuerst CHKDSK /F.");
                    return;
                }
                if ((ci = ino_new(1)) == 0)
                    return;
                push_d(cf, ci, ino, at, mt, ct);
                if (d_add(ci, nmb, nl, 2))
                    return;
                nsub++;
                cv_dirs++;
            } else {
                if ((ci = ino_new(0)) == 0)
                    return;
                cv_ino_head((e[11] & 1) ? 0x8124 : 0x81A4, 1, sz, at, mt, ct);
                if (sz && map_file(cf, sz))
                    return;
                if (ino_put(ci) || d_add(ci, nmb, nl, 1))
                    return;
                cv_files++;
            }
        }
    }
done:
    if (cv_err || counting)
        return;
    if (d_flush())
        return;
    cv_ino_head(0x41ED, 2 + nsub + isroot, (unsigned long)ndl << bshift, me->at, me->mt, me->ct);
    pm_begin();
    for (i = 0; i < ndl; i++)
        if (pm_add(*dl_p(i)))
            return;
    if (pm_end())
        return;
    wr32(cin + 28, ((unsigned long)ndl + pm_nind) << sh);
    ino_put(ino);
}

/* alle Verzeichnisse vom Stamm aus (Stapel) */
static void walk(void)
{
    static struct cvdir top;
    struct cvdir __far *p;
    ndst = 0;
    push_d(c_type == 32 ? c_rootclus : 0, 2, 2, now, now, now);
    while (ndst && !cv_err) {
        p = (struct cvdir __far *)MK_FP(dst_sel, --ndst * sizeof(struct cvdir));
        top.clus = p->clus;             /* conv_dir legt neue darauf     */
        top.ino = p->ino;
        top.up = p->up;
        top.at = p->at;
        top.mt = p->mt;
        top.ct = p->ct;
        conv_dir((struct cvdir __far *)&top);
    }
}

/* ---- Partitionstabelle: Typ 83h, Anfang + c_po -------------------------- */
static int cv_patch(unsigned h, unsigned long at, unsigned long base, unsigned cnt)
{
    static unsigned long pos;
    unsigned i, hh, ss, cyl;
    unsigned long st, l, q;
    unsigned char *t;
    for (i = 0; i < cnt; i++) {
        t = isec + 446 + i * 16;
        if (!t[4] || t[4] == 5 || t[4] == 0x0F || base + rd32(t + 8) != c_hidden)
            continue;
        pos = c_hidden + c_po + 2;      /* unser Superblock?             */
        if (DosSeek(h, &pos) || DosRead(h, sec, 512) != 512)
            return -1;
        for (hh = 0; hh < 16 && sec[104 + hh] == sb[104 + hh]; hh++)
            ;
        if (hh < 16)
            continue;
        t[4] = 0x83;
        if (c_po) {
            st = rd32(t + 8) + c_po;
            wr32(t + 8, st);
            wr32(t + 12, rd32(t + 12) - c_po);
            hh = t[5] + 1;              /* Geometrie aus dem Ende        */
            ss = t[6] & 63;
            st += base;
            if (hh && ss) {
                q = udivmod(st, ss);
                l = udivmod(q, hh);
                cyl = (unsigned)l;
                if (l < 1024) {
                    t[1] = (unsigned char)dm_rem;
                    t[2] = (unsigned char)(((udivmod(st, ss), dm_rem) + 1) | ((cyl >> 2) & 0xC0));
                    t[3] = (unsigned char)cyl;
                } else {
                    t[1] = 0xFE;
                    t[2] = 0xFF;
                    t[3] = 0xFF;
                }
            }
        }
        pos = at;
        return DosSeek(h, &pos) || DosWrite(h, isec, 512) != 512 ? -1 : 1;
    }
    return 0;
}

static int cv_ptype(void)
{
    static struct fapi_diskinfo di;
    unsigned d, h, i, k;
    int r;
    unsigned long ebr, ext;
    unsigned char *t;

    for (d = 0; DosDiskInfo(d, &di) == 0; d++) {
        if (di.bsize != 512 || !di.nvol)
            continue;
        h = DosOpenDisk(d, DRV_OPEN_LOCK | DRV_OPEN_LBA);
        if (FAPI_FAILED(h))
            continue;
        r = 0;
        ext = 0;
        if (ex_ptread(h, 0) == 0) {
            for (i = 0; i < 4; i++) {
                t = isec + 446 + i * 16;
                if (t[4] == 5 || t[4] == 0x0F)
                    ext = rd32(t + 8);
            }
            r = cv_patch(h, 0, 0, 4);
            for (ebr = ext, k = 0; !r && ext && k < 64; k++) {
                if (ex_ptread(h, ebr))
                    break;
                r = cv_patch(h, ebr, ebr, 1);
                t = isec + 446 + 16;
                if (t[4] != 5 && t[4] != 0x0F)
                    break;
                ebr = ext + rd32(t + 8);
            }
        }
        DosClose(h);
        if (r)
            return r > 0 ? 0 : -1;
    }
    return -1;
}

/* Superblock und Deskriptoren in Gruppe g schreiben (wie do_format) */
static int cv_sbgd(unsigned long g)
{
    unsigned long gs = first_data + (g << bpgsh), l, s2;
    unsigned i;
    wr16(sb + 90, (unsigned)g);         /* s_block_group_nr              */
    if (g && zero_blks(gs, 1))
        return -1;
    if (wr_secs(g ? gs << sh : 2, sb, 2))
        return -1;
    for (s2 = 0; s2 < (gdt_blocks << sh); s2++) {
        for (i = 0; i < 512; i++) {
            l = (s2 << 9) + i;
            sec[i] = l < (ngrp << 5) ? gd(l >> 5)[(unsigned)l & 31] : 0;
        }
        if (wr_secs(((gs + 1) << sh) + s2, sec, 1))
            return -1;
    }
    wr16(sb + 90, 0);
    return 0;
}

/* ---- Umwandeln -------------------------------------------------------------- */
static int do_conv(const char *bootf)
{
    static struct fapi_fsinfo cfi;
    static unsigned char pool[34];
    unsigned long tot, l, g, gs, ge, b, ws, w, cost, best, bestc, fb, fi_, need, s;
    unsigned i, k;

    if (DosQFSInfo(drive, &cfi) || (cfi.flags & (FSI_READONLY | FSI_REMOVABLE)) ||
        cfi.fsname[0] != 'F' || cfi.fsname[1] != 'A' || cfi.fsname[2] != 'T') {
        puts("Umwandeln nach ext2/ext3 geht nur f\x81r FAT-Partitionen auf Festplatten.\n");
        return 3;
    }
    c_hidden = cfi.hidden;
    if (bootf) {                        /* vor dem Sperren lesen          */
        if ((bt_len = bt_load(bootf)) == 0)
            return 3;
        if (FAPI_FAILED(bt_sel = DosAllocSeg(BT_MAX)))
            return 3;
        for (k = 0; k < bt_len; k++)
            ((unsigned char __far *)MK_FP(bt_sel, 0))[k] = bt[k];
    }
    tz_init();
    now = loc2utc(unix_now());
    fix = 1;
    n = cfi.sectors;
    if (open_vol(DRV_OPEN_LOCK))
        return 3;
    if (old_rd(0, sec, 1) || rd16(sec + 11) != 512 || !sec[13] || (sec[13] & (sec[13] - 1)) ||
        !sec[16]) {
        puts("Kein lesbarer FAT-Bootsektor.\n");
        goto out;
    }
    c_spc = sec[13];
    c_res = rd16(sec + 14);
    c_fatsz = rd16(sec + 22);
    if (!c_fatsz)
        c_fatsz = rd32(sec + 36);
    tot = rd16(sec + 19);
    if (!tot)
        tot = rd32(sec + 32);
    if (tot < n)
        n = tot;
    c_root = c_res + mul16(c_fatsz, sec[16]);
    c_rootsec = (rd16(sec + 17) * 32U + 511) >> 9;
    c_data = c_root + c_rootsec;
    for (k = 0; (1u << k) < c_spc; k++)
        ;
    c_nclus = (n - c_data) >> k;
    c_type = c_nclus < 4085 ? 12 : c_nclus < 65525UL ? 16 : 32;
    c_rootclus = c_type == 32 ? rd32(sec + 44) : 0;
    c_ntot = n;

    /* Bloecke: so gross wie ein Cluster, hoechstens 4 KB */
    if (c_spc < 2) {
        puts("Die Zuordnungseinheiten sind kleiner als 1 KB - ext2 braucht mindestens\n"
             "1 KB. Umwandeln geht hier nicht.\n");
        goto out;
    }
    bshift = c_spc >= 8 ? 12 : c_spc == 4 ? 11 : 10;
    bs = 1u << bshift;
    sh = bshift - 9;
    c_cpbsh = k - sh;
    c_po = c_data & ((1UL << sh) - 1);  /* Datenbereich auf Blockgrenze  */
    n = c_ntot - c_po;                  /* ab hier neue Koordinaten      */
    boff = c_po;
    c_dblk = (c_data - c_po) >> sh;
    c_last = c_dblk + (c_nclus << c_cpbsh);
    isize = 256;
    bpgsh = bshift + 3;
    bpg = 1UL << bpgsh;
    first_data = bs == 1024 ? 1 : 0;
    nblk = n >> sh;
    roc = RO_SPARSE | RO_LARGE;
    inc = INC_FILETYPE;
    cmp = CMP_DIRINDEX;
    first_ino = 11;
    ngrp = (nblk - first_data + bpg - 1) >> bpgsh;
    if (ngrp > 1024) {
        puts("Das Laufwerk ist f\x81r ext2 mit dieser Blockgr\x94\xE1" "e zu gro\xE1.\n");
        goto out;
    }
    gdt_blocks = ((ngrp << 5) + bs - 1) >> bshift;

    /* Speicher */
    if (!segs_alloc(ubm, NSEG, (nblk >> 3) + 1) || !segs_alloc(cbm, NSEG, (nblk >> 3) + 1) ||
        (rm_sel = seg_zero(0)) == 0 || (dl_sel = seg_zero(0)) == 0 ||
        (dst_sel = seg_zero(0)) == 0 || (gds = seg_zero((unsigned)(ngrp << 5))) == 0) {
        puts("Zu wenig Arbeitsspeicher.\n");
        goto out;
    }

    /* FAT einlesen: Bereich davor und belegte Cluster */
    puts("FAT wird gelesen ...\n");
    bits_range(cbm, 0, c_dblk);
    for (l = 2; l < c_nclus + 2 && !cv_err; l++) {
        b = fat_get(l);
        if (b == F_BAD) {
            cv_fail("Das Laufwerk hat fehlerhafte Cluster - Umwandeln geht nicht.");
            break;
        }
        if (b)
            bits_range(cbm, c_dblk + ((l - 2) << c_cpbsh), 1UL << c_cpbsh);
    }
    if (cv_err || ea_load())
        goto out;

    /* Dateien zaehlen -> Inodes je Gruppe */
    counting = 1;
    walk();
    counting = 0;
    if (cv_err)
        goto out;
    need = cv_files + cv_dirs + 1;
    l = n >> 5;                         /* ein Inode je 16 KB            */
    if (l < need + (need >> 2) + 16)
        l = need + (need >> 2) + 16;
    ipg = udivmod(l + ngrp - 1, ngrp);
    k = (bs >> 8) < 8 ? 8 : bs >> 8;
    ipg = (ipg + k - 1) & ~(unsigned long)(k - 1);
    if (ipg > 8UL * bs)
        ipg = 8UL * bs;
    ninodes = mul16(ipg, (unsigned)ngrp);
    if (ninodes < need + 11) {
        puts("Zu viele Dateien f\x81r ext2 auf diesem Laufwerk.\n");
        goto out;
    }
    itb_blocks = ipg >> (bshift - 8);
    rblk = udivmod(nblk, 20);

    /* feste Stellen und je Gruppe Bitmaps + Inode-Tabelle */
    puts("Verwaltungsdaten werden eingeteilt ...\n");
    w = 2 + itb_blocks;
    for (g = 0; g < ngrp; g++) {
        gs = first_data + (g << bpgsh);
        ge = g + 1 == ngrp ? nblk : gs + bpg;
        l = has_super(g) ? 1 + gdt_blocks : 0;
        bits_range(ubm, gs, l);
        ws = gs + l < c_dblk ? c_dblk : gs + l;
        if (ws + w > ge) {
            if (g + 1 == ngrp && g && ws >= c_last) {   /* Rest zu kurz: */
                nblk = gs;                              /* weglassen     */
                ngrp--;
                ninodes = mul16(ipg, (unsigned)ngrp);
                rblk = udivmod(nblk, 20);
                if (ninodes < need + 11) {
                    puts("Zu viele Dateien f\x81r ext2 auf diesem Laufwerk.\n");
                    goto out;
                }
                break;
            }
            puts(ws >= ge && gs < c_dblk ?
                 "Die FAT ist zu gro\xE1 f\x81r eine ext2-Gruppe - Umwandeln geht nicht.\n" :
                 "Kein Platz f\x81r die Verwaltungsdaten einer ext2-Gruppe.\n");
            goto out;
        }
        /* Stelle mit den wenigsten belegten Bloecken */
        cost = 0;
        for (b = ws; b < ws + w; b++)
            cost += bit_get(cbm, b);
        best = ws;
        bestc = cost;
        for (b = ws; bestc && b + w < ge; b++) {
            cost += bit_get(cbm, b + w);
            cost -= bit_get(cbm, b);
            if (cost < bestc) {
                bestc = cost;
                best = b + 1;
            }
        }
        gd_put32(g, 0, best);
        gd_put32(g, 4, best + 1);
        gd_put32(g, 8, best + 2);
        bits_range(ubm, best, w);
    }
    gdt_blocks = ((ngrp << 5) + bs - 1) >> bshift;
    /* Cluster auf diesen Stellen umziehen (von oben in freie Cluster) */
    r_cur = c_nclus + 1;
    for (g = 0; g < ngrp && !cv_err; g++) {
        gs = first_data + (g << bpgsh);
        if (has_super(g))
            for (b = gs; b <= gs + gdt_blocks && !cv_err; b++)
                reloc_blk(b);
        for (b = gd32(g, 0); b < gd32(g, 0) + w && !cv_err; b++)
            reloc_blk(b);
    }
    if (cv_err)
        goto out;
    if (cv_moved) {
        put_num(cv_moved, 0);
        puts(" Cluster umgezogen.\n");
    }

    /* Inode-Tabellen leeren */
    puts("Dateien und Verzeichnisse werden \x81" "bertragen ...\n");
    fzero(ZB, 3 * MAXBS);
    for (g = 0; g < ngrp; g++)
        if (zero_blks(gd32(g, 8), itb_blocks)) {
            puts("Schreibfehler.\n");
            goto out;
        }

    /* UUID (das Journal braucht sie) */
    fzero(sb, sizeof(sb));
    fapi_call(FAPI_RANDOM, (unsigned)pool, sizeof(pool), 0);
    for (i = 0; i < 8; i++) {
        l = crc32c(now ^ mul16(0x9E37UL, i + 1), pool, sizeof(pool));
        wr32(i < 4 ? sb + 104 + (i << 2) : sb + 0xEC + ((i - 4) << 2), l);
    }
    sb[104 + 6] = (unsigned char)((sb[104 + 6] & 0x0F) | 0x40);
    sb[104 + 8] = (unsigned char)((sb[104 + 8] & 0x3F) | 0x80);

    /* lost+found (Inode 11) */
    a_cur = c_dblk;
    {
        unsigned nlf = bs == 1024 ? 12 : 16384u >> bshift;   /* wie mke2fs */
        static unsigned long lfb[12];
        for (i = 0; i < nlf; i++)
            if ((lfb[i] = alloc_blk()) == 0)
                goto out;
        fzero(db, bs);
        k = mk_dent(db, 11, 12, ".");
        mk_dent(db + k, 2, bs - k, "..");
        if (wr_blk(lfb[0], db))
            goto werr;
        fzero(db, bs);
        wr16(db + 4, bs);
        for (i = 1; i < nlf; i++)
            if (wr_blk(lfb[i], db))
                goto werr;
        cv_ino_head(0x41C0, 2, (unsigned long)nlf << bshift, now, now, now);
        for (i = 0; i < nlf; i++)
            wr32(cin + 40 + (i << 2), lfb[i]);
        wr32(cin + 28, (unsigned long)nlf << sh);
        if (ino_put(11))
            goto out;
    }
    gd_put16(0, 16, 2);                 /* Stamm und lost+found          */
    cv_ino = 11;
    cv_files = cv_dirs = 0;
    walk();
    if (cv_err || isc_flush())
        goto out;

    /* Journal (ext3) */
    jblocks = 0;
    if (f_ext3) {
        if ((jblocks = j_size(nblk)) == 0) {
            puts("Das Laufwerk ist f\x81r ein Journal zu klein (ext2 nehmen).\n");
            goto out;
        }
        fzero(ZB, 3 * MAXBS);
        f_hook = alloc_blk;
        if (mk_journal() || cv_err)
            goto out;
        cv_ino_head(0x8180, 1, jblocks << bshift, now, now, now);
        wr32(cin + 28, (jblocks + j_nind) << sh);
        for (i = 0; i < 60; i++)
            cin[40 + i] = jib[i];
        if (ino_put(8) || isc_flush())
            goto out;
    }

    /* Bitmaps und Zaehler je Gruppe (Bitmaps liegen in freien Clustern) */
    fb = fi_ = 0;
    for (g = 0; g < ngrp; g++) {
        gs = first_data + (g << bpgsh);
        l = g + 1 == ngrp ? nblk - gs : bpg;
        fzero(itb, bs);
        k = 0;
        for (b = 0; b < l; b++)
            if (bit_get(ubm, gs + b))
                itb[(unsigned)b >> 3] |= (unsigned char)(1 << ((unsigned)b & 7));
            else
                k++;
        bits_on(itb, (unsigned)l, 8 * bs);
        gd_put16(g, 12, k);
        fb += k;
        if (wr_blk(gd32(g, 0), itb))
            goto werr;
        fzero(itb, bs);
        s = mul16(ipg, (unsigned)g);    /* erster Inode der Gruppe - 1    */
        l = cv_ino > s ? cv_ino - s : 0;
        if (l > ipg)
            l = ipg;
        bits_on(itb, 0, (unsigned)l);
        bits_on(itb, (unsigned)ipg, 8 * bs);
        gd_put16(g, 14, (unsigned)(ipg - l));
        fi_ += ipg - l;
        if (wr_blk(gd32(g, 4), itb))
            goto werr;
    }

    /* Superblock (wie do_format) */
    wr32(sb, ninodes);
    wr32(sb + 4, nblk);
    wr32(sb + 8, rblk);
    wr32(sb + 12, fb);
    wr32(sb + 16, fi_);
    wr32(sb + 20, first_data);
    wr32(sb + 24, bshift - 10);
    wr32(sb + 28, bshift - 10);
    wr32(sb + 32, bpg);
    wr32(sb + 36, bpg);
    wr32(sb + 40, ipg);
    wr32(sb + 48, now);
    wr16(sb + 54, 0xFFFF);
    wr16(sb + 56, 0xEF53);
    wr16(sb + 58, 1);                   /* sauber                        */
    wr16(sb + 60, 1);
    wr32(sb + 64, now);
    wr32(sb + 76, 1);
    wr32(sb + 84, first_ino);
    wr16(sb + 88, isize);
    wr32(sb + 92, cmp | (jblocks ? CMP_JOURNAL : 0));
    wr32(sb + 96, inc);
    wr32(sb + 100, roc);
    for (i = 0; i < 11 && cvlabel[i]; i++)
        sb[120 + i] = cvlabel[i] >= 0x20 && cvlabel[i] < 0x80 ? cvlabel[i] : '_';
    if (jblocks) {
        wr32(sb + 0xE0, 8);
        sb[0xFD] = 1;
        for (i = 0; i < 60; i++)
            sb[0x10C + i] = jib[i];
        wr32(sb + 0x10C + 64, jblocks << bshift);
    }
    sb[0xFC] = 1;
    wr32(sb + 0x108, now);
    wr16(sb + 0x15C, 32);
    wr16(sb + 0x15E, 32);
    sb[0x160] = 1;

    fzero(ZB, 3 * MAXBS);               /* fuer zero_blks in cv_sbgd     */
    /* Kopien in den Gruppen 1, 3^n, 5^n, 7^n (Stellen sind frei) */
    for (g = 1; g < ngrp; g++)
        if (has_super(g) && cv_sbgd(g))
            goto werr;
    if (!all_written())                 /* Verzoegertes: noch ist es FAT */
        goto werr;

    /* ab hier nicht mehr abgesichert: alter Bootsektor weg, Superblock
       und Deskriptoren der Gruppe 0 in den alten FAT-Bereich */
    puts("Superblock wird geschrieben ...\n");
    fzero(sec, 512);
    for (s = 0; s < c_po + 8; s++)
        if (old_wr(s, sec, 1))
            goto kaputt;
    if (cv_sbgd(0) || !all_written())
        goto kaputt;
    if (bt_len) {                       /* Startcode (Inode 5, Sektor 0/1) */
        for (k = 0; k < bt_len; k++)
            bt[k] = ((unsigned char __far *)MK_FP(bt_sel, 0))[k];
        if (bt_inst(c_hidden + c_po, bt_len))
            puts("Der Startcode lie\xE1 sich nicht schreiben - danach SYS ausf\x81hren.\n");
    } else
        DosClose(hd);
    if (cfi.flags & FSI_GPT ? gpt_settype(cfi.disk, c_hidden, c_hidden + c_po, GT_LINUX, isec)
                            : cv_ptype())
        puts("Hinweis: Partitionstabelle konnte nicht angepasst werden.\n");
    puts("Umgewandelt in ");
    puts(f_ext3 ? "ext3: " : "ext2: ");
    put_num(cv_files, 0);
    puts(" Dateien, ");
    put_num(cv_dirs, 0);
    puts(" Verzeichnisse, Bl\x94" "cke zu ");
    put_num(bs, 0);
    puts(" Byte.\n");
    if (c_po)
        puts("Der Anfang der Partition ist um wenige Sektoren gewandert - bitte neu\n"
             "starten, erst danach ist das Laufwerk als ext2/ext3 da.\n");
    return 0;
kaputt:
    puts("Schreibfehler w\x84hrend des letzten Schritts - das Laufwerk ist besch\x84" "digt.\n");
    DosClose(hd);
    return 3;
werr:
    puts("Schreibfehler.\n");
out:
    DosClose(hd);
    puts("Das Laufwerk ist unver\x84ndert FAT.\n");
    return 3;
}
