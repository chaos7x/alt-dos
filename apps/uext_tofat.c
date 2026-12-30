/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXTCV.EXE /TO16 bzw. /TO32 - ext2/ext3 an Ort und Stelle in FAT16
 * oder FAT32 zurueckverwandeln (eingebunden in task_uext.c nach
 * uext_conv.c, nur im Bau von UEXTCV.EXE; gestartet von CONVERT):
 *
 *   CONVERT X: /FS:FAT16  ->  CHKDSK X:, dann UEXTCV X: /TO16 [/NOEA]
 *   CONVERT X: /FS:FAT32  ->  CHKDSK X:, dann UEXTCV X: /TO32 [/NOEA]
 *
 * Gegenstueck zu uext_conv.c, Ablauf wie UHPFS /TO16 (uhpfs_tofat.c,
 * eigener Code nach demselben Muster):
 *  0. Superblock, Deskriptoren und die Block-Bitmaps lesen (CONVERT hat
 *     vorher CHKDSK laufen lassen): "benutzt" kennt jeden Block, den das
 *     ext2 braucht. Ein offenes Journal (ext3) bricht ab.
 *  1. Planen (nur lesen): FAT-Aufbau mit Clustern hoechstens so gross
 *     wie ein Block, Datenbereich auf Blockgrenze (reservierte Sektoren
 *     auffuellen) - dann bleiben die Bloecke einer Datei liegen. Cluster,
 *     deren Sektoren nicht am Stueck und auf Clustergrenze liegen (oder
 *     im kuenftigen FAT-Bereich, Loecher, weitere harte Links), und alle
 *     Verzeichnisse zaehlen als "neu".
 *  2. Kopieren: neue Cluster nur dort, wo das ext2 nichts belegt - es
 *     bleibt dabei heil; ein Abbruch (Platz, Namen, Lesefehler) laesst
 *     das Laufwerk unveraendert ext2/ext3. Die FAT entsteht im Speicher,
 *     das feste Stammverzeichnis von FAT16 ebenso.
 *  3. Erst am Ende: FAT-Tabellen, Stamm, FSInfo und Bootsektor mit
 *     AT-DOS-Startcode (ueberschreiben Superblock, Deskriptoren und
 *     Verwaltung der Gruppe 0), danach der Partitionstyp. Nur dieser
 *     Schritt ist nicht abgesichert.
 *
 * Namen (UTF-8): 8.3-Namen bleiben (Kleinschreibung als NT-Kennung),
 * sonst Kurzname NAME~n.EXT und lange VFAT-Eintraege; Zeichen, die
 * FAT nicht erlaubt, werden zu '_'. Namen, die sich nur in Gross-/
 * Kleinschreibung unterscheiden, gehen auf FAT nicht: Abbruch mit Name.
 * Zeiten UTC -> Ortszeit, ohne Schreibrecht -> schreibgeschuetzt. Ein
 * leeres lost+found im Stamm entfaellt. Verweise, Geraete, FIFOs und
 * Sockets kennt FAT nicht: Abbruch, ausser mit /NOEA (dann entfallen sie).
 */

#define BOOT32
#include "../build/bootcode.h"
#pragma disable_message(202)          /* boot_fd wird nicht gebraucht  */

#define TF_MAXFSEG 64                   /* FAT im Speicher: 4 MB         */
#define TF_MAXSEQ  32000U               /* Verzeichnisse                  */
#define TF_STK     3600U                /* offene Verzeichnisse (18 Byte) */
#define TF_MAXSN   5900U                /* Kurznamen je Verzeichnis      */
#define TF_KEEP    1UL                  /* Merker: Cluster bleibt liegen */

static unsigned t_spc, t_sh, t_rootsec, nfseg, noea, tf_want;
static unsigned long t_res, t_fatsz, t_D, t_ncl, t_root32, t_eoc;
static unsigned fseg[TF_MAXFSEG], tf_dsel, tf_ssel, tf_nsel, tf_rsel, tf_hsel;
static unsigned tf_nstk, tf_nsn, tf_err, tf_nh;
static unsigned long tf_nseq, tf_need, tf_nx, tf_files, tf_dirs, tf_copied, tf_spec, tf_ren;
static unsigned char sn[11], lastb[11];
static unsigned lastk, tf_nl;           /* Name: Laenge in CP437/UCS-2   */
static unsigned long tf_lf;             /* leeres lost+found (Inode)     */
#define t_buf  ((unsigned char *)ib)    /* 16 Sektoren Kopierpuffer      */
#define din    fcs                      /* Inode des Verzeichnisses      */
#define dwb    fsb                      /* Verzeichnissektor der FAT     */

static void tf_fail(const char *m)
{
    if (!tf_err) {
        puts(m);
        puts("\n");
    }
    tf_err = 1;
}

/* ---- FAT im Speicher ----------------------------------------------------- */
static unsigned long fget(unsigned long c)
{
    if (tf_want == 16)
        return ((unsigned __far *)MK_FP(fseg[(unsigned)(c >> 15)], 0))[(unsigned)c & 0x7FFF];
    return ((unsigned long __far *)MK_FP(fseg[(unsigned)(c >> 14)], 0))[(unsigned)c & 0x3FFF];
}
static void fset(unsigned long c, unsigned long v)
{
    if (tf_want == 16)
        ((unsigned __far *)MK_FP(fseg[(unsigned)(c >> 15)], 0))[(unsigned)c & 0x7FFF] = (unsigned)v;
    else
        ((unsigned long __far *)MK_FP(fseg[(unsigned)(c >> 14)], 0))[(unsigned)c & 0x3FFF] = v;
}
static unsigned long tc2s(unsigned long c) { return t_D + ((c - 2) << t_sh); }

/* Cluster c liegt ganz auf Bloecken, die das ext2 nicht braucht */
static int ex_free(unsigned long c)
{
    unsigned long s = tc2s(c), b = s >> sh, e = (s + t_spc - 1) >> sh;
    for (; b <= e; b++) {
        if (b >= nblk)
            break;
        if (b < first_data || bit_get(ubm, b - first_data))
            return 0;
    }
    return 1;
}

static unsigned long t_alloc(void)
{
    for (; tf_nx < t_ncl + 2; tf_nx++)
        if (!fget(tf_nx) && ex_free(tf_nx)) {
            fset(tf_nx, t_eoc);
            return tf_nx++;
        }
    tf_fail("Kein freier Cluster mehr.");
    return 0;
}

/* logischer Sektor L der Datei in cin -> Sektor (0 = Loch), *run = am
   Stueck ab dort (hoechstens bis want, mindestens bis Blockende) */
static unsigned long tf_phys(unsigned long L, unsigned want, unsigned *run)
{
    unsigned long lb = L >> sh, b, b0, nb;
    unsigned o = (unsigned)L & ((1u << sh) - 1), r;
    b0 = b = bmap(cin, lb);
    r = (1u << sh) - o;
    if (!b || b >= nblk) {
        *run = r;
        return 0;
    }
    while (r < want) {
        nb = bmap(cin, ++lb);
        if (nb != b + 1)
            break;
        b = nb;
        r += 1u << sh;
    }
    *run = r;
    return (b0 << sh) + o;
}

/* Datei (Inode ino, Groesse size): Cluster planen (pass 1) bzw. Kette
   bauen und kopieren (pass 3) -> erster Cluster (0 = leer) */
static unsigned long tf_file(unsigned long ino, unsigned long size, int pass)
{
    unsigned long secs = (size >> 9) + ((size & 511) != 0), L, p, c, first = 0, prev = 0, d, k;
    unsigned cnt, m, run, i;

    if (ino_read(ino)) {
        tf_fail("Inode nicht lesbar.");
        return 0;
    }
    for (L = 0; L < secs && !tf_err; L += t_spc) {
        cnt = secs - L < t_spc ? (unsigned)(secs - L) : t_spc;
        p = tf_phys(L, cnt, &run);
        c = 0;
        if (p >= t_D && !((unsigned)(p - t_D) & (t_spc - 1)) && run >= cnt) {
            c = ((p - t_D) >> t_sh) + 2;
            if (c >= t_ncl + 2 || fget(c) != (pass == 1 ? 0 : TF_KEEP))
                c = 0;
        }
        if (pass == 1) {
            if (c)
                fset(c, TF_KEEP);
            else
                tf_need++;
            continue;
        }
        if (!c) {                       /* in einen freien Cluster kopieren */
            c = t_alloc();
            if (!c)
                return 0;
            tf_copied++;
            d = tc2s(c);
            for (k = 0; k < cnt; k += m) {
                p = tf_phys(L + k, 16, &run);
                m = cnt - (unsigned)k;
                if (m > 16)
                    m = 16;
                if (run < m)
                    m = run;
                if (!p)                 /* Loch: Nullen                  */
                    for (i = 0; i < (m << 9); i++)
                        t_buf[i] = 0;
                else if (rd_secs(p, t_buf, m)) {
                    tf_fail("Lesefehler beim Kopieren - das Laufwerk ist unver\x84ndert ext2/ext3.");
                    return 0;
                }
                if (wr_secs(d + k, t_buf, m)) {
                    tf_fail("Schreibfehler beim Kopieren - das Laufwerk ist unver\x84ndert ext2/ext3.");
                    return 0;
                }
            }
        }
        fset(c, t_eoc);
        if (prev)
            fset(prev, c);
        else
            first = c;
        prev = c;
    }
    return first;
}

/* ---- Namen -------------------------------------------------------------- */
static unsigned char tf_upc(unsigned char c)
{
    static const unsigned char lo[] = { 0x84, 0x94, 0x81, 0x82, 0x87, 0x86, 0x91, 0xA4, 0 };
    static const unsigned char hi[] = { 0x8E, 0x99, 0x9A, 0x90, 0x80, 0x8F, 0x92, 0xA5 };
    unsigned i;
    if (c >= 'a' && c <= 'z')
        return (unsigned char)(c - 32);
    for (i = 0; lo[i]; i++)
        if (c == lo[i])
            return hi[i];
    return c;
}

static int bad83(unsigned char c)
{
    static const char bad[] = "\"*+,/:;<=>?[\\]|. ";
    unsigned i;
    if (c < 0x21)
        return 1;
    for (i = 0; bad[i]; i++)
        if (c == (unsigned char)bad[i])
            return 1;
    return 0;
}

/* UTF-8-Name -> lfn (UCS-2) und nmb (CP437), Laenge tf_nl;
   -> 1, wenn ein Zeichen nicht in CP437 geht (dann nur VFAT) */
static int tf_name(const unsigned char *s, unsigned nl, int pass)
{
    unsigned i = 0, k = 0, j, odd = 0;
    unsigned long u;
    unsigned char c;
    while (i < nl && k < 255) {
        c = s[i++];
        u = c;
        if (c >= 0xC0 && c < 0xE0 && i < nl && (s[i] & 0xC0) == 0x80) {
            u = ((unsigned long)(c & 0x1F) << 6) | (s[i] & 0x3F);
            i++;
        } else if (c >= 0xE0 && c < 0xF0 && i + 1 < nl && (s[i] & 0xC0) == 0x80 &&
                   (s[i + 1] & 0xC0) == 0x80) {
            u = ((unsigned long)(c & 0x0F) << 12) | ((unsigned)(s[i] & 0x3F) << 6) | (s[i + 1] & 0x3F);
            i += 2;
        } else if (c >= 0x80) {         /* ungueltig oder ueber U+FFFF   */
            while (i < nl && (s[i] & 0xC0) == 0x80)
                i++;
            u = '_';
            if (pass == 1)
                tf_ren++;
        }
        if (u < 0x20 || u == '"' || u == '*' || u == '/' || u == ':' || u == '<' ||
            u == '>' || u == '?' || u == '\\' || u == '|') {
            u = '_';                    /* auf FAT nicht erlaubt         */
            if (pass == 1)
                tf_ren++;
        }
        lfn[k] = (unsigned short)u;
        if (u < 0x80)
            nmb[k] = (unsigned char)u;
        else {
            for (j = 0; j < 128 && cv437u[j] != u; j++)
                ;
            if (j < 128)
                nmb[k] = (unsigned char)(0x80 + j);
            else {
                nmb[k] = '_';
                odd = 1;
            }
        }
        k++;
    }
    tf_nl = k;
    nmb[k] = 0;
    return odd;
}

/* Name schon 8.3? -> 1, Kurzname nach out, *nt = Kennung Kleinschreibung */
static int is83(const unsigned char *nm, unsigned nl, unsigned char *out, unsigned *nt)
{
    unsigned i, b = 0, e = 0, dot = nl, lo[2], hi[2], part;
    for (i = 0; i < 11; i++)
        out[i] = ' ';
    lo[0] = lo[1] = hi[0] = hi[1] = 0;
    for (i = 0; i < nl; i++)
        if (nm[i] == '.') {
            if (dot != nl)
                return 0;
            dot = i;
        }
    if (dot == 0 || dot > 8 || (dot < nl && (nl - dot - 1 == 0 || nl - dot - 1 > 3)))
        return 0;
    for (i = 0; i < nl; i++) {
        unsigned char c = nm[i], u;
        if (i == dot)
            continue;
        if (bad83(c))
            return 0;
        u = tf_upc(c);
        part = i > dot;
        if (u != c) {
            if (c >= 0x80)
                return 0;               /* Umlaut klein: nur VFAT        */
            lo[part] = 1;
        } else if (c >= 'A' && c <= 'Z')
            hi[part] = 1;
        if (part)
            out[8 + e++] = u;
        else
            out[b++] = u;
    }
    if ((lo[0] && hi[0]) || (lo[1] && hi[1]))
        return 0;
    if (out[0] == 0xE5)
        out[0] = 0x05;
    *nt = (lo[0] ? 0x08 : 0) | (lo[1] ? 0x10 : 0);
    return 1;
}

static int sn_have(const unsigned char *s)
{
    unsigned i, k;
    unsigned char __far *t = (unsigned char __far *)MK_FP(tf_nsel, 0);
    for (i = 0; i < tf_nsn; i++, t += 11) {
        for (k = 0; k < 11 && t[k] == s[k]; k++)
            ;
        if (k == 11)
            return 1;
    }
    return 0;
}

static int sn_add(const unsigned char *s)
{
    unsigned k;
    unsigned char __far *t;
    if (tf_nsn >= TF_MAXSN) {
        tf_fail("Zu viele Eintr\x84ge in einem Verzeichnis.");
        return -1;
    }
    t = (unsigned char __far *)MK_FP(tf_nsel, tf_nsn * 11);
    for (k = 0; k < 11; k++)
        t[k] = s[k];
    tf_nsn++;
    return 0;
}

/* Kurzname NAME~n.EXT nach sn (eindeutig im Verzeichnis) */
static void gen_short(const unsigned char *nm, unsigned nl)
{
    static unsigned char bs_[11];
    unsigned i, k, b = 0, e = 0, dot = nl, nd, keep, kk;
    char dg[6];

    for (i = 0; i < nl; i++)
        if (nm[i] == '.')
            dot = i;
    for (i = 0; i < 11; i++)
        bs_[i] = ' ';
    for (i = 0; i < dot && b < 6; i++)
        if (nm[i] != ' ' && nm[i] != '.')
            bs_[b++] = bad83(nm[i]) ? '_' : tf_upc(nm[i]);
    if (!b)
        bs_[b++] = '_';
    for (i = dot + 1; i < nl && e < 3; i++)
        if (nm[i] != ' ' && nm[i] != '.')
            bs_[8 + e++] = bad83(nm[i]) ? '_' : tf_upc(nm[i]);
    for (k = 0; k < 11 && bs_[k] == lastb[k]; k++)
        ;
    kk = k == 11 ? lastk + 1 : 1;
    for (; kk < 60000U; kk++) {
        for (nd = 0, i = kk; i; i /= 10)
            dg[nd++] = (char)('0' + i % 10);
        keep = 7 - nd;
        if (keep > b)
            keep = b;
        for (i = 0; i < 11; i++)
            sn[i] = bs_[i];
        for (i = keep; i < 8; i++)
            sn[i] = ' ';
        sn[keep] = '~';
        for (i = 0; i < nd; i++)
            sn[keep + 1 + i] = (unsigned char)dg[nd - 1 - i];
        if (sn[0] == 0xE5)
            sn[0] = 0x05;
        if (!sn_have(sn))
            break;
    }
    for (k = 0; k < 11; k++)
        lastb[k] = bs_[k];
    lastk = kk;
}

static unsigned tf_fold(unsigned c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c;
}

/* gleiche Pruefzahl: steht der Name nm wirklich schon weiter vorn im
   Verzeichnis (vor Block tf_lb, Stelle tf_off)? Liest nach xb */
static unsigned long tf_lb;
static unsigned tf_off;

static int tf_same(const unsigned char *nm, unsigned nl)
{
    static unsigned short me[256];
    unsigned long lb, b;
    unsigned off, rl, i, k = tf_nl;
    int r = 0;

    for (i = 0; i < k; i++)
        me[i] = (unsigned short)tf_fold(lfn[i]);
    for (lb = 0; lb <= tf_lb && !r; lb++) {
        b = bmap(din, lb);
        if (!b)
            continue;
        if (b >= nblk || rd_blk(b, xb)) {
            tf_fail("Verzeichnisblock nicht lesbar.");
            return 0;
        }
        for (off = 0; off + 8 <= bs && !r; off += rl) {
            if (lb == tf_lb && off >= tf_off)
                break;
            rl = rd16(xb + off + 4);
            if (rl < 8 || off + rl > bs)
                break;
            if (!rd32(xb + off) || !xb[off + 6])
                continue;
            tf_name(xb + off + 8, xb[off + 6], 0);
            for (i = 0; i < k && tf_nl == k && tf_fold(lfn[i]) == me[i]; i++)
                ;
            r = tf_nl == k && i == k;
        }
    }
    tf_name(nm, nl, 0);                 /* lfn, nmb, tf_nl wie vorher    */
    return r;
}

/* lange Namen, die sich nur in Gross-/Kleinschreibung unterscheiden */
static int tf_dupname(const unsigned char *nm, unsigned nl)
{
    unsigned long h = 0;
    unsigned i;
    unsigned long __far *t = (unsigned long __far *)MK_FP(tf_hsel, 0);
    for (i = 0; i < tf_nl; i++) {
        h = (h << 5) + h + tf_fold(lfn[i]);
    }
    h = (h << 8) | tf_nl;
    for (i = 0; i < tf_nh; i++)
        if (t[i] == h)
            return tf_same(nm, nl);
    if (tf_nh < 16384U)
        t[tf_nh++] = h;
    return 0;
}

/* ---- Zeit: UTC -> FAT (Ortszeit) ---------------------------------------- */
static void tf_dos(unsigned long t, unsigned char *dd, unsigned char *tt)
{
    unsigned d, m;
    int dst;
    unix2fat(t + tz_off(t, &dst), &d, &m);
    wr16(dd, d);
    wr16(tt, m);
}

/* ---- Verzeichnis schreiben --------------------------------------------- */
static unsigned long dw_clus;
static unsigned dw_sec, dw_o, dw_root, dw_n;

static void dw_open(unsigned long clus)
{
    dw_root = clus == 0;
    dw_clus = clus;
    dw_sec = dw_o = dw_n = 0;
    fzero(dwb, 512);
}

static void dw_flush(void)
{
    if (wr_secs(tc2s(dw_clus) + dw_sec, dwb, 1))
        tf_fail("Schreibfehler - das Laufwerk ist unver\x84ndert ext2/ext3.");
    fzero(dwb, 512);
    dw_o = 0;
    if (++dw_sec == t_spc) {
        dw_sec = 0;
        dw_clus = fget(dw_clus);
    }
}

static void dw_put(const unsigned char *e)
{
    unsigned i;
    if (dw_root) {
        unsigned char __far *r;
        if (dw_n >= 512) {
            tf_fail("Stammverzeichnis zu gro\xE1 f\x81r FAT16.");
            return;
        }
        r = (unsigned char __far *)MK_FP(tf_rsel, dw_n * 32);
        for (i = 0; i < 32; i++)
            r[i] = e[i];
        dw_n++;
        return;
    }
    if (dw_clus < 2 || dw_clus >= t_ncl + 2) {
        tf_fail("Verzeichnis l\x84uft \x81" "ber.");
        return;
    }
    for (i = 0; i < 32; i++)
        dwb[dw_o + i] = e[i];
    dw_o += 32;
    dw_n++;
    if (dw_o == 512)
        dw_flush();
}

static void dw_end(void)
{
    if (dw_root)
        return;
    while (!tf_err && dw_clus >= 2 && dw_clus < t_ncl + 2)
        dw_flush();
}

static void dot_ent(unsigned char *e, const char *nm, unsigned long c, unsigned long t)
{
    unsigned i;
    fzero(e, 32);
    for (i = 0; i < 11; i++)
        e[i] = ' ';
    for (i = 0; nm[i]; i++)
        e[i] = (unsigned char)nm[i];
    e[11] = 0x10;
    tf_dos(t, e + 24, e + 22);
    wr16(e + 14, rd16(e + 22));
    wr16(e + 16, rd16(e + 24));
    wr16(e + 18, rd16(e + 24));
    wr16(e + 20, (unsigned)(c >> 16));
    wr16(e + 26, (unsigned)c);
}

/* ---- Stapel offener Verzeichnisse (Inode, Cluster, Eltern, Zeit, Nr) ---- */
static int tf_push(unsigned long ino, unsigned long c, unsigned long pc, unsigned seq,
                   unsigned long t)
{
    unsigned char __far *s;
    if (tf_nstk >= TF_STK) {
        tf_fail("Zu viele Verzeichnisse auf einmal offen.");
        return -1;
    }
    s = (unsigned char __far *)MK_FP(tf_ssel, tf_nstk * 18);
    ((unsigned long __far *)s)[0] = ino;
    ((unsigned long __far *)s)[1] = c;
    ((unsigned long __far *)s)[2] = pc;
    ((unsigned long __far *)s)[3] = t;
    ((unsigned __far *)s)[8] = seq;
    tf_nstk++;
    return 0;
}

static unsigned __far *nclus_of(unsigned seq)
{
    return (unsigned __far *)MK_FP(tf_dsel, seq * 2);
}

/* lost+found ohne Eintraege? (liest nach xb) */
static int lf_empty(unsigned long ino)
{
    unsigned long lb, nb, b;
    unsigned off, rl;
    if (ino_read(ino) || (rd16(cin) & S_IFMT) != S_IFDIR)
        return 0;
    nb = (rd32(cin + 4) + bs - 1) >> bshift;
    for (lb = 0; lb < nb; lb++) {
        b = bmap(cin, lb);
        if (!b)
            continue;
        if (b >= nblk || rd_blk(b, xb))
            return 0;
        for (off = 0; off + 8 <= bs; off += rl) {
            rl = rd16(xb + off + 4);
            if (rl < 8)
                return 0;
            if (rd32(xb + off) && !(xb[off + 6] == 1 && xb[off + 8] == '.') &&
                !(xb[off + 6] == 2 && xb[off + 8] == '.' && xb[off + 9] == '.'))
                return 0;
        }
    }
    return 1;
}

/* ---- ein Eintrag ---------------------------------------------------------- */
static unsigned long tf_cnt;            /* Eintraege des Verzeichnisses  */
static unsigned long tf_cur;            /* sein erster Cluster (0: Stamm) */
static unsigned long tf_dotdot;         /* fuer ".." der Unterverzeichnisse */
static unsigned tf_isroot;

static void tf_ent(unsigned long ino, const unsigned char *nm, unsigned nl, int pass)
{
    static unsigned char e[32];
    unsigned at, nt = 0, direct, i, k, nlfn, seq, mode;
    unsigned long size, c = 0, mt, ac;
    unsigned char sum;

    if ((nl == 1 && nm[0] == '.') || (nl == 2 && nm[0] == '.' && nm[1] == '.'))
        return;
    if (tf_isroot && nl == 10) {
        for (i = 0; i < 10 && nm[i] == (unsigned char)"lost+found"[i]; i++)
            ;
        if (i == 10 && lf_empty(ino))
            return;
    }
    if (ino_read(ino)) {
        tf_fail("Inode nicht lesbar.");
        return;
    }
    mode = rd16(cin);
    if ((mode & S_IFMT) != S_IFREG && (mode & S_IFMT) != S_IFDIR) {
        if (pass == 1)
            tf_spec++;
        return;
    }
    size = rd32(cin + 4);
    mt = rd32(cin + 16);
    ac = rd32(cin + 8);
    at = (mode & S_IFMT) == S_IFDIR ? 0x10 : 0x20;
    if (!(mode & 0x80))                 /* kein Schreibrecht             */
        at |= 0x01;
    if (at & 0x10)
        size = 0;
    else if (rd32(cin + 108)) {
        tf_fail("Eine Datei ist gr\x94\xE1" "er als 4 GB - geht auf FAT nicht.");
        return;
    }
    i = tf_name(nm, nl, pass);
    direct = !i && is83(nmb, tf_nl, sn, &nt);
    nlfn = direct ? 0 : (tf_nl + 12) / 13;
    if (pass == 1) {
        if (tf_dupname(nm, nl)) {
            puts("Namen unterscheiden sich nur in Gro\xE1-/Kleinschreibung: ");
            puts((char *)nmb);
            puts("\n");
            tf_fail("Erst unter Linux umbenennen - FAT unterscheidet das nicht.");
            return;
        }
        tf_cnt += 1 + nlfn;
        if (at & 0x10) {
            if (tf_nseq >= TF_MAXSEQ) {
                tf_fail("Zu viele Verzeichnisse.");
                return;
            }
            tf_push(ino, 0, 0, (unsigned)tf_nseq++, 0);
        } else
            tf_file(ino, size, 1);
        return;
    }
    if (pass == 2) {                    /* 8.3-Namen vormerken           */
        if (direct)
            sn_add(sn);
        return;
    }
    if (!direct) {
        gen_short(nmb, tf_nl);
        if (sn_add(sn))
            return;
    }
    if (at & 0x10) {
        seq = (unsigned)tf_nseq++;
        k = *nclus_of(seq);
        for (i = 0; i < k; i++) {
            unsigned long n2 = t_alloc(), l;
            if (!n2)
                return;
            if (c) {
                l = c;
                while (fget(l) != t_eoc)
                    l = fget(l);
                fset(l, n2);
            } else
                c = n2;
        }
        tf_push(ino, c, tf_dotdot, seq, mt);
        tf_dirs++;
    } else {
        c = tf_file(ino, size, 3);
        tf_files++;
    }
    if (tf_err)
        return;
    if (nlfn) {
        for (i = 0, sum = 0; i < 11; i++)
            sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + sn[i]);
        lfn[tf_nl] = 0;
        for (i = tf_nl + 1; i < nlfn * 13; i++)
            lfn[i] = 0xFFFF;
        for (k = nlfn; k; k--) {
            fzero(e, 32);
            e[0] = (unsigned char)(k | (k == nlfn ? 0x40 : 0));
            e[11] = 0x0F;
            e[13] = sum;
            for (i = 0; i < 13; i++)
                wr16(e + lfnpos[i], lfn[(k - 1) * 13 + i]);
            dw_put(e);
        }
    }
    fzero(e, 32);
    for (i = 0; i < 11; i++)
        e[i] = sn[i];
    e[11] = (unsigned char)at;
    e[12] = (unsigned char)nt;
    tf_dos(mt, e + 16, e + 14);         /* erstellt: wie geaendert       */
    tf_dos(ac, e + 18, e + 30);         /* nur Datum (30 wird ueberschrieben) */
    tf_dos(mt, e + 24, e + 22);
    wr16(e + 20, (unsigned)(c >> 16));
    wr16(e + 26, (unsigned)c);
    wr32(e + 28, size);
    dw_put(e);
}

/* Verzeichnis (Inode ino) Block fuer Block ablaufen */
static void tf_walkdir(unsigned long ino, int pass)
{
    unsigned long lb, nb, b;
    unsigned off, rl, nl, k;

    if (ino_read(ino) || (rd16(cin) & S_IFMT) != S_IFDIR) {
        tf_fail("Verzeichnis-Inode nicht lesbar.");
        return;
    }
    for (k = 0; k < 128; k++)
        din[k] = cin[k];
    nb = (rd32(din + 4) + bs - 1) >> bshift;
    for (lb = 0; lb < nb && !tf_err; lb++) {
        b = bmap(din, lb);
        if (!b)
            continue;
        if (b >= nblk || rd_blk(b, db)) {
            tf_fail("Verzeichnisblock nicht lesbar.");
            return;
        }
        for (off = 0; off + 8 <= bs && !tf_err; off += rl) {
            rl = rd16(db + off + 4);
            nl = db[off + 6];
            if (rl < 8 || (rl & 3) || off + rl > bs || (rd32(db + off) && 8 + nl > rl)) {
                tf_fail("Verzeichnis besch\x84" "digt - zuerst CHKDSK /F ausf\x81hren.");
                return;
            }
            tf_lb = lb;
            tf_off = off;
            if (rd32(db + off) && nl)
                tf_ent(rd32(db + off), db + off + 8, nl, pass);
        }
    }
}

/* ---- Partitionseintrag suchen (ext2 noch heil) bzw. Typ setzen ---------- */
static unsigned tf_pdisk, tf_pidx, tf_hh, tf_ss;
static unsigned long tf_pat, tf_pbase;

static int tf_pmatch(unsigned h, unsigned long at, unsigned long base, unsigned cnt, unsigned d)
{
    static unsigned long pos;
    unsigned i, k;
    unsigned char *t;
    for (i = 0; i < cnt; i++) {
        t = isec + 446 + i * 16;
        if (!t[4] || t[4] == 5 || t[4] == 0x0F || base + rd32(t + 8) != c_hidden)
            continue;
        tf_hh = t[5] + 1;
        tf_ss = t[6] & 63;
        pos = c_hidden + 2;
        if (DosSeek(h, &pos) || DosRead(h, sec, 512) != 512)
            return 0;
        for (k = 0; k < 16 && sec[104 + k] == sb[104 + k]; k++)
            ;
        if (k < 16)
            continue;
        tf_pdisk = d;
        tf_pat = at;
        tf_pbase = base;
        tf_pidx = i;
        return 1;
    }
    return 0;
}

static int tf_probe(void)
{
    static struct fapi_diskinfo di;
    unsigned d, h, i, k;
    int r;
    unsigned long ebr, ext;
    unsigned char *t;

    for (d = 0; DosDiskInfo(d, &di) == 0; d++) {
        if (di.bsize != 512 || !di.nvol)
            continue;
        h = DosOpenDisk(d, DRV_OPEN_READ | DRV_OPEN_LBA);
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
            r = tf_pmatch(h, 0, 0, 4, d);
            for (ebr = ext, k = 0; !r && ext && k < 64; k++) {
                if (ex_ptread(h, ebr))
                    break;
                r = tf_pmatch(h, ebr, ebr, 1, d);
                t = isec + 446 + 16;
                if (t[4] != 5 && t[4] != 0x0F)
                    break;
                ebr = ext + rd32(t + 8);
            }
        }
        DosClose(h);
        if (r)
            return 0;
    }
    return -1;
}

static int tf_settype(unsigned char typ)
{
    static unsigned long pos;
    unsigned h = DosOpenDisk(tf_pdisk, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    unsigned char *t;
    int r = -1;
    if (FAPI_FAILED(h))
        return -1;
    if (ex_ptread(h, tf_pat) == 0) {
        t = isec + 446 + tf_pidx * 16;
        if (tf_pbase + rd32(t + 8) == c_hidden) {
            t[4] = typ;
            pos = tf_pat;
            r = DosSeek(h, &pos) || DosWrite(h, isec, 512) != 512 ? -1 : 0;
        }
    }
    DosClose(h);
    return r;
}

/* ---- Hauptteil ------------------------------------------------------------ */
static int do_tofat(unsigned want)
{
    static struct fapi_fsinfo tfi;
    unsigned char *b = sec;
    unsigned long l, s, fre, total, pc, t, a, g, j;
    unsigned i, k, seq;
    static unsigned char lbl[11], ser[4];
    int has_lbl = 0, ours;

    tf_want = want;
    if (DosQFSInfo(drive, &tfi) || (tfi.flags & (FSI_READONLY | FSI_REMOVABLE)) ||
        tfi.fsname[0] != 'E' || tfi.fsname[1] != 'X' || tfi.fsname[2] != 'T') {
        puts("Zur\x81" "ckwandeln nach FAT geht nur f\x81r ext2/ext3-Partitionen auf Festplatten.\n");
        return 3;
    }
    c_hidden = tfi.hidden;
    tz_init();
    now = unix_now();
    fix = 1;
    if (open_vol(DRV_OPEN_LOCK))        /* Sperren meldet das Modul sauber */
        return 3;                       /* ab (Journal leer, mod_unbusy) */
    l = read_sb();
    DosClose(hd);
    if (l == 1) {
        puts("Kein ext2/ext3-Datentr\x84ger (Superblock passt nicht).\n");
        return 3;
    }
    if (l == 2) {
        puts("Der Datentr\x84ger hat ext4-Merkmale - Umwandeln geht nur bei ext2/ext3.\n");
        return 3;
    }
    if ((inc & INC_RECOVER) && jino) {
        puts("Das Journal ist nicht leer - zuerst CHKDSK /F ausf\x81hren. Nichts ge\x84ndert.\n");
        return 3;
    }
    if (tfi.flags & FSI_GPT) {          /* GPT: Eintrag erst am Ende, hier
                                           nur die Geometrie fuer den BPB */
        static struct fapi_diskinfo gdi;
        if (tfi.disk && !DosDiskInfo(tfi.disk - 1, &gdi) && gdi.spt && gdi.spt <= 63 &&
            gdi.heads && gdi.heads <= 255) {
            tf_hh = gdi.heads;
            tf_ss = gdi.spt;
        }
    } else if (tf_probe()) {
        puts("Der Eintrag in der Partitionstabelle wurde nicht gefunden. Nichts ge\x84ndert.\n");
        return 3;
    }
    if (open_vol(DRV_OPEN_LOCK))
        return 3;
    if (read_sb() || ((inc & INC_RECOVER) && jino)) {
        puts("Der Superblock hat sich ge\x84ndert - bitte noch einmal. Nichts ge\x84ndert.\n");
        goto fail;
    }
    n = tfi.sectors;                    /* ganze Partition               */
    if (load_gd())
        goto rfail;

    /* Bezeichnung und Seriennummer aus dem Superblock */
    for (i = 0; i < 4; i++)
        ser[i] = sb[104 + i];
    for (i = 0; i < 11; i++) {
        k = i < 16 ? sb[120 + i] : 0;
        if (!k) {
            for (; i < 11; i++)
                lbl[i] = ' ';
            break;
        }
        lbl[i] = k >= 0x80 || (k != ' ' && bad83((unsigned char)k)) ? '_' : tf_upc((unsigned char)k);
        if (k != ' ')
            has_lbl = 1;
    }

    /* Block-Bitmaps: was das ext2 belegt */
    if (!segs_alloc(ubm, NSEG, ((nblk - first_data) >> 3) + 1))
        goto mem;
    for (g = 0; g < ngrp; g++) {
        if (rd_blk(gd32(g, 0), db))
            goto rfail;
        l = g + 1 == ngrp ? ((nblk - first_data - (g << bpgsh)) + 7) >> 3 : bpg >> 3;
        for (j = 0; j < l; j++) {
            unsigned long by = (g << (bpgsh - 3)) + j;
            ((unsigned char __far *)MK_FP(ubm[(unsigned)(by >> 16)], (unsigned)by))[0] = db[(unsigned)j];
        }
    }

    /* Aufbau: Datenbereich auf Block- und Clustergrenze */
    if (want == 16) {
        t_rootsec = 32;
        for (t_sh = 0; t_sh <= 6; t_sh++) {
            t_spc = 1 << t_sh;
            t_fatsz = (((n >> t_sh) + 2) * 2 + 511) >> 9;
            t_res = 1;
            t_D = t_res + 2 * t_fatsz + t_rootsec;
            a = t_sh > sh ? t_spc : 1u << sh;
            if (t_D & (a - 1)) {
                t_res += a - (t_D & (a - 1));
                t_D = t_res + 2 * t_fatsz + t_rootsec;
            }
            t_ncl = (n - t_D) >> t_sh;
            if (t_ncl <= 65524UL)
                break;
        }
        if (t_sh > 6) {
            puts("Das Laufwerk ist f\x81r FAT16 zu gro\xE1 - /FS:FAT32 nehmen.\n");
            goto fail;
        }
        if (t_ncl < 4085) {
            puts("Das Laufwerk ist f\x81r FAT16 zu klein.\n");
            goto fail;
        }
        t_eoc = 0xFFFFUL;
    } else {
        t_rootsec = 0;
        for (t_sh = sh; t_sh > 0 && (n >> t_sh) < 65600UL; t_sh--)
            ;
        while (t_sh < 6 && ((((n >> t_sh) + 2) * 4 + 511) >> 9) > (unsigned long)TF_MAXFSEG * 128)
            t_sh++;
        t_spc = 1 << t_sh;
        t_fatsz = (((n >> t_sh) + 2) * 4 + 511) >> 9;
        t_res = 32;
        t_D = t_res + 2 * t_fatsz;
        a = t_sh > sh ? t_spc : 1u << sh;
        if (t_D & (a - 1)) {
            t_res += a - (t_D & (a - 1));
            t_D = t_res + 2 * t_fatsz;
        }
        t_ncl = (n - t_D) >> t_sh;
        if (t_ncl < 65525UL) {
            puts("Das Laufwerk ist f\x81r FAT32 zu klein (unter 33 MB) - /FS:FAT16 nehmen.\n");
            goto fail;
        }
        t_eoc = 0x0FFFFFFFUL;
    }
    if (t_res > 0xFFFFUL)
        goto big;
    nfseg = (unsigned)((t_fatsz + 127) >> 7);
    if (nfseg > TF_MAXFSEG) {
big:
        puts("Das Laufwerk ist zu gro\xE1 f\x81r die Umwandlung (FAT \x81" "ber 4 MB).\n");
        goto fail;
    }
    for (i = 0; i < nfseg; i++)
        if ((fseg[i] = seg_zero(0)) == 0)
            goto mem;
    if ((tf_dsel = seg_zero(0)) == 0 || (tf_ssel = seg_zero(0)) == 0 ||
        (tf_nsel = seg_zero(0)) == 0 || (tf_hsel = seg_zero(0)) == 0 ||
        (tf_rsel = seg_zero(16384)) == 0)
        goto mem;

    /* 1. planen */
    puts(want == 16 ? "ext2/ext3 wird in FAT16 umgewandelt ...\n"
                    : "ext2/ext3 wird in FAT32 umgewandelt ...\n");
    tf_nstk = 0;
    tf_nseq = 1;
    tf_push(2, 0, 0, 0, 0);
    while (tf_nstk && !tf_err) {
        unsigned char __far *sp_ = (unsigned char __far *)MK_FP(tf_ssel, --tf_nstk * 18);
        l = ((unsigned long __far *)sp_)[0];
        seq = ((unsigned __far *)sp_)[8];
        tf_cnt = seq ? 2 : (has_lbl ? 1 : 0);
        tf_nh = 0;
        tf_isroot = !seq;
        tf_walkdir(l, 1);
        if (!seq && want == 16) {
            if (tf_cnt > 512)
                tf_fail("Das Stammverzeichnis hat zu viele Eintr\x84ge f\x81r FAT16 - /FS:FAT32 nehmen.");
            *nclus_of(0) = 0;
            continue;
        }
        l = ((tf_cnt << 5) + ((unsigned long)t_spc << 9) - 1) >> (t_sh + 9);
        if (!l)
            l = 1;
        if (l > 4096) {
            tf_fail("Ein Verzeichnis ist zu gro\xE1 f\x81r FAT.");
            break;
        }
        *nclus_of(seq) = (unsigned)l;
        tf_need += l;
    }
    if (tf_err)
        goto fail;
    if (tf_spec && !noea) {
        put_num(tf_spec, 0);
        puts(" Verweise, Ger\x84te, FIFOs oder Sockets kennt FAT nicht. Mit\n"
             "CONVERT ... /NOEA entfallen sie. Nichts ge\x84ndert.\n");
        goto fail;
    }
    for (fre = 0, l = 2; l < t_ncl + 2; l++)
        if (!fget(l) && ex_free(l))
            fre++;
    if (fre < tf_need) {
        puts("Zu wenig freier Platz: es fehlen ");
        put_num(((tf_need - fre) << t_sh) >> 1, 0);
        puts(" KB. Nichts ge\x84ndert.\n");
        goto fail;
    }

    /* 2. Verzeichnisse schreiben, Daten kopieren */
    tf_nx = 2;
    tf_nseq = 1;
    t_root32 = 0;
    if (want == 32) {
        for (i = 0; i < *nclus_of(0); i++) {
            l = t_alloc();
            if (!l)
                goto fail;
            if (t_root32) {
                s = t_root32;
                while (fget(s) != t_eoc)
                    s = fget(s);
                fset(s, l);
            } else
                t_root32 = l;
        }
    }
    tf_push(2, t_root32, 0, 0, now);
    while (tf_nstk && !tf_err) {
        unsigned char __far *sp_ = (unsigned char __far *)MK_FP(tf_ssel, --tf_nstk * 18);
        l = ((unsigned long __far *)sp_)[0];
        tf_cur = ((unsigned long __far *)sp_)[1];
        pc = ((unsigned long __far *)sp_)[2];
        t = ((unsigned long __far *)sp_)[3];
        seq = ((unsigned __far *)sp_)[8];
        tf_nsn = 0;
        lastk = 0;
        lastb[0] = 0;
        tf_isroot = !seq;
        dw_open(want == 16 && !seq ? 0 : tf_cur);
        if (seq) {
            dot_ent(t_buf, ".", tf_cur, t);
            dw_put(t_buf);
            dot_ent(t_buf, "..", pc, t);
            dw_put(t_buf);
        } else if (has_lbl) {
            fzero(t_buf, 32);
            for (i = 0; i < 11; i++)
                t_buf[i] = lbl[i];
            t_buf[11] = 0x08;
            tf_dos(now, t_buf + 24, t_buf + 22);
            dw_put(t_buf);
        }
        tf_dotdot = seq ? tf_cur : 0;   /* ".." auf den Stamm: Cluster 0 */
        tf_walkdir(l, 2);
        if (tf_err)
            break;
        tf_walkdir(l, 3);
        dw_end();
    }
    if (!tf_err && !all_written())
        tf_fail("Schreibfehler - das Laufwerk ist unver\x84ndert ext2/ext3.");
    if (tf_err)
        goto fail;

    /* 3. FAT, Stamm, Bootsektor (ab hier nicht mehr abgesichert) */
    puts("Schreibe FAT und Bootsektor ...\n");
    fset(0, want == 16 ? 0xFFF8UL : 0x0FFFFFF8UL);
    fset(1, t_eoc);
    for (fre = 0, l = 2; l < t_ncl + 2; l++)
        if (!fget(l))
            fre++;
    for (k = 0; k < 2; k++)
        for (l = 0; l < t_fatsz; l += i) {
            unsigned char __far *src;
            unsigned jj;
            i = t_fatsz - l > 16 ? 16 : (unsigned)(t_fatsz - l);
            for (jj = 0; jj < i; jj++) {
                src = (unsigned char __far *)MK_FP(fseg[(unsigned)((l + jj) >> 7)],
                                                   ((unsigned)(l + jj) & 127) << 9);
                for (seq = 0; seq < 512; seq++)
                    t_buf[(jj << 9) + seq] = src[seq];
            }
            if (wr_secs(t_res + mul16(t_fatsz, k) + l, t_buf, i))
                goto werr;
        }
    fzero(dwb, 512);                    /* Rest der Verwaltung von ext2  */
    for (l = 1; l < t_res; l++)
        if (wr_secs(l, dwb, 1))
            goto werr;
    if (want == 16) {
        for (l = 0; l < 32; l++) {
            for (i = 0; i < 512; i++)
                dwb[i] = ((unsigned char __far *)MK_FP(tf_rsel, (unsigned)l << 9))[i];
            if (wr_secs(t_res + 2 * t_fatsz + l, dwb, 1))
                goto werr;
        }
    } else {
        wr32(dwb, 0x41615252UL);
        wr32(dwb + 484, 0x61417272UL);
        wr32(dwb + 488, fre);
        wr32(dwb + 492, 0xFFFFFFFFUL);
        wr32(dwb + 508, 0xAA550000UL);
        if (wr_secs(1, dwb, 1) || wr_secs(7, dwb, 1))
            goto werr;
        for (i = 0; i < 512; i++)
            dwb[i] = boot_32b[i];
        if (wr_secs(2, dwb, 1) || wr_secs(8, dwb, 1))
            goto werr;
    }
    total = n;
    s = c_hidden;
    fzero(b, 512);
    if (want == 16) {
        for (i = 0; i < 512; i++)
            b[i] = boot_hd[i];
    } else {
        for (i = 0; i < 3; i++)
            b[i] = boot_32[i];
        for (i = 0x5A; i < 510; i++)
            b[i] = boot_32[i];
    }
    for (i = 0; i < 8; i++)
        b[3 + i] = (unsigned char)ATDOS_OEM[i];
    wr16(b + 11, 512);
    b[13] = (unsigned char)t_spc;
    wr16(b + 14, (unsigned)t_res);
    b[16] = 2;
    wr16(b + 17, want == 16 ? 512 : 0);
    wr16(b + 19, want == 16 && total < 65536UL ? (unsigned)total : 0);
    b[21] = 0xF8;
    wr16(b + 22, want == 16 ? (unsigned)t_fatsz : 0);
    wr16(b + 24, tf_ss ? tf_ss : 63);
    wr16(b + 26, tf_hh ? tf_hh : 255);
    wr32(b + 28, s);
    wr32(b + 32, want == 16 && total < 65536UL ? 0 : total);
    ours = want == 16 ? 36 : 64;        /* Lage des erweiterten BPB      */
    if (want == 32) {
        wr32(b + 36, t_fatsz);
        wr16(b + 40, 0);
        wr16(b + 42, 0);
        wr32(b + 44, t_root32);
        wr16(b + 48, 1);
        wr16(b + 50, 6);
        for (i = 52; i < 64; i++)
            b[i] = 0;
    }
    b[ours] = 0x80;
    b[ours + 1] = 0;
    b[ours + 2] = 0x29;
    for (i = 0; i < 4; i++)
        b[ours + 3 + i] = ser[i];
    for (i = 0; i < 11; i++)
        b[ours + 7 + i] = has_lbl ? lbl[i] : (unsigned char)"NO NAME    "[i];
    for (i = 0; i < 8; i++)
        b[ours + 18 + i] = (unsigned char)(want == 16 ? "FAT16   " : "FAT32   ")[i];
    b[510] = 0x55;
    b[511] = 0xAA;
    if (want == 32 && wr_secs(6, b, 1))
        goto werr;
    if (!all_written() || wr_secs(0, b, 1) || !all_written())
        goto werr;
    DosClose(hd);
    l = s + total > 16450560UL;         /* hinter 1024 Zylindern: LBA    */
    if (tfi.flags & FSI_GPT
            ? gpt_settype(tfi.disk, c_hidden, c_hidden, GT_DATA, isec)
            : tf_settype((unsigned char)(want == 32 ? (l ? 0x0C : 0x0B)
                                         : (l ? 0x0E : total < 65536UL ? 0x04 : 0x06))))
        puts("Hinweis: Partitionstyp konnte nicht ge\x84ndert werden.\n");
    put_num(tf_files, 0);
    puts(" Dateien und ");
    put_num(tf_dirs, 0);
    puts(" Verzeichnisse umgewandelt, ");
    put_num(tf_copied, 0);
    puts(" Cluster kopiert");
    if (tf_spec) {
        puts(", ");
        put_num(tf_spec, 0);
        puts(" Verweise/Ger\x84te entfallen");
    }
    if (tf_ren) {
        puts(", ");
        put_num(tf_ren, 0);
        puts(" Zeichen in Namen durch _ ersetzt");
    }
    puts(".\n");
    puts(want == 16 ? "Das Laufwerk ist jetzt FAT16.\n" : "Das Laufwerk ist jetzt FAT32.\n");
    return 0;
mem:
    puts("Zu wenig Arbeitsspeicher f\x81r die Umwandlung. Nichts ge\x84ndert.\n");
    goto fail;
rfail:
    puts("Lesefehler. Nichts ge\x84ndert.\n");
fail:
    DosClose(hd);
    puts("Das Laufwerk ist unver\x84ndert ext2/ext3.\n");
    return 3;
werr:
    puts("Schreibfehler - das Laufwerk ist besch\x84" "digt.\n");
    DosClose(hd);
    return 3;
}
