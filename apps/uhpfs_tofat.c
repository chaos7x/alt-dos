/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHPFS.EXE /TO16 bzw. /TO32 - HPFS an Ort und Stelle in FAT16 oder FAT32
 * zurueckverwandeln (eingebunden in task_uhpfs.c, gestartet von CONVERT):
 *
 *   CONVERT X: /FS:FAT16  ->  CHKDSK X:, dann UHPFS X: /TO16
 *   CONVERT X: /FS:FAT32  ->  CHKDSK X:, dann UHPFS X: /TO32
 *
 * Gegenstueck zu uhpfs_conv.c, eigener Code. Ablauf:
 *  0. Pruefen wie CHKDSK (ohne Ausgabe der Zusammenfassung): die Bitmap
 *     "benutzt" kennt danach jeden Sektor, den das HPFS braucht.
 *  1. Planen (nur lesen): FAT-Aufbau (Cluster so klein wie moeglich,
 *     dann bleiben mehr Daten liegen). Jeder Cluster einer Datei, dessen
 *     Sektoren schon am Stueck und auf einer Clustergrenze liegen, bleibt
 *     liegen; die uebrigen und alle Verzeichnisse zaehlen als "neu".
 *  2. Kopieren: neue Cluster nur dort, wo das HPFS nichts belegt - das
 *     HPFS bleibt dabei heil; ein Abbruch (Platz, Lesefehler) laesst das
 *     Laufwerk unveraendert HPFS. Die FAT entsteht im Speicher, das feste
 *     Stammverzeichnis von FAT16 ebenso.
 *  3. Erst am Ende: FAT-Tabellen, Stammverzeichnis, FSInfo und Bootsektor
 *     mit AT-DOS-Startcode (ueberschreiben Super-/Spareblock und Bitmaps),
 *     danach Partitionstyp 06h/04h bzw. 0Bh (0Eh/0Ch hinter 8 GB).
 *     Nur dieser Schritt ist nicht abgesichert.
 *
 * Namen: 8.3-Namen bleiben (Kleinschreibung als NT-Kennung), sonst
 * Kurzname NAME~n.EXT und lange VFAT-Eintraege (Codepage 437 -> Unicode).
 * Erweiterte Attribute gibt es auf FAT nicht: Dateien mit EAs brechen ab,
 * ausser mit /NOEA (dann gehen sie verloren).
 */

#define BOOT32
#include "../build/bootcode.h"
#pragma disable_message(202)          /* boot_fd wird nicht gebraucht  */

#define TF_MAXFSEG 64                   /* FAT im Speicher: 4 MB         */
#define TF_MAXSEQ  32000U               /* Verzeichnisse                  */
#define TF_STK     3600U                /* offene Verzeichnisse (18 Byte) */
#define TF_MAXSN   5900U                /* Kurznamen je Verzeichnis      */
#define TF_KEEP    1UL                  /* Merker: Cluster bleibt liegen */

static unsigned t_type, t_spc, t_sh, t_res, t_rootsec, nfseg, noea;
static unsigned long t_fatsz, t_D, t_ncl, t_root32, t_eoc;
static unsigned fseg[TF_MAXFSEG], tf_dsel, tf_ssel, tf_nsel, tf_rsel;
static unsigned tf_nstk, tf_nsn, tf_err;
static unsigned long tf_nseq, tf_need, tf_nx, tf_files, tf_dirs, tf_copied, tf_kept, tf_ea;
static unsigned char te[300];           /* Kopie des Dnode-Eintrags      */
static unsigned char dwb[512], sn[11], lastb[11];
static unsigned lastk;

static void tf_fail(const char *m)
{
    if (!tf_err) {
        puts(m);
        puts("\r\n");
    }
    tf_err = 1;
}

/* ---- FAT im Speicher (je Segment 128 Sektoren) ------------------------- */
static unsigned long fget(unsigned long c)
{
    if (t_type == 16)
        return ((unsigned __far *)MK_FP(fseg[(unsigned)(c >> 15)], 0))[(unsigned)c & 0x7FFF];
    return ((unsigned long __far *)MK_FP(fseg[(unsigned)(c >> 14)], 0))[(unsigned)c & 0x3FFF];
}
static void fset(unsigned long c, unsigned long v)
{
    if (t_type == 16)
        ((unsigned __far *)MK_FP(fseg[(unsigned)(c >> 15)], 0))[(unsigned)c & 0x7FFF] = (unsigned)v;
    else
        ((unsigned long __far *)MK_FP(fseg[(unsigned)(c >> 14)], 0))[(unsigned)c & 0x3FFF] = v;
}
static unsigned long tc2s(unsigned long c) { return t_D + ((c - 2) << t_sh); }

/* Cluster c liegt ganz auf Sektoren, die das HPFS nicht braucht */
static int hp_free(unsigned long c)
{
    unsigned long s = tc2s(c);
    unsigned i;
    for (i = 0; i < t_spc; i++)
        if (getbit(s + i))
            return 0;
    return 1;
}

static unsigned long t_alloc(void)
{
    for (; tf_nx < t_ncl + 2; tf_nx++)
        if (!fget(tf_nx) && hp_free(tf_nx)) {
            fset(tf_nx, t_eoc);
            return tf_nx++;
        }
    tf_fail("Kein freier Cluster mehr.");
    return 0;
}

/* ---- Bereiche einer Datei (Fnode in fb) nach ex_* ----------------------- */
static int ex_node(unsigned char *b, unsigned ho, unsigned eo, unsigned depth)
{
    unsigned fl = b[ho], nu = b[ho + 5], i;
    unsigned long a;
    unsigned char *c;
    if (fl & 0x80) {
        for (i = 0; i < nu; i++) {
            a = rd32(b + eo + 8 * i + 4);
            if (depth >= MAXAN)
                return -1;
            c = ab[depth];
            if (rd_secs(a, c, 1) || rd32(c) != AN_MAGIC)
                return -1;
            if (ex_node(c, 12, 20, depth + 1))
                return -1;
        }
        return 0;
    }
    for (i = 0; i < nu; i++) {
        if (nex >= CV_MAXEXT)
            return -2;
        ex_fs[nex] = rd32(b + eo + 12 * i);
        ex_ln[nex] = rd32(b + eo + 12 * i + 4);
        ex_dk[nex] = rd32(b + eo + 12 * i + 8);
        nex++;
    }
    return 0;
}

static unsigned xi;                     /* Bereich der letzten Suche     */

/* logischer Sektor L -> Sektor auf der Platte, *run = am Stueck ab dort */
static unsigned long ex_phys(unsigned long L, unsigned long *run)
{
    if (xi >= nex || L < ex_fs[xi])
        xi = 0;
    while (xi < nex && L >= ex_fs[xi] + ex_ln[xi])
        xi++;
    if (xi >= nex || L < ex_fs[xi]) {
        *run = 0;
        return 0;
    }
    *run = ex_fs[xi] + ex_ln[xi] - L;
    return ex_dk[xi] + (L - ex_fs[xi]);
}

/* Datei: Cluster planen (pass 1) bzw. Kette bauen und kopieren (pass 3)
   -> erster Cluster (0 = leer) */
static unsigned long tf_file(unsigned long fno, unsigned long size, int pass)
{
    unsigned long secs = secs_of(size), L, p, run, c, first = 0, prev = 0, d, k;
    unsigned cnt, m;
    int r;

    if (rd_secs(fno, fb, 1) || rd32(fb) != FN_MAGIC) {
        tf_fail("Fnode nicht lesbar.");
        return 0;
    }
    if (pass == 1 && (rd32(fb + 44) || rd16(fb + 52))) {
        tf_ea++;
        if (!noea)
            return 0;
    }
    nex = 0;
    xi = 0;
    r = ex_node(fb, 56, 64, 0);
    if (r) {
        tf_fail(r == -2 ? "Eine Datei ist zu stark zerst\x81" "ckelt (mehr als 480 Bereiche)."
                        : "Bereichsbaum einer Datei nicht lesbar.");
        return 0;
    }
    for (L = 0; L < secs && !tf_err; L += t_spc) {
        cnt = secs - L < t_spc ? (unsigned)(secs - L) : t_spc;
        p = ex_phys(L, &run);
        if (!run) {
            tf_fail("Datei gr\x94\xE1" "er als ihr belegter Platz.");
            return 0;
        }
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
        if (c)
            tf_kept++;
        else {                          /* in einen freien Cluster kopieren */
            c = t_alloc();
            if (!c)
                return 0;
            tf_copied++;
            d = tc2s(c);
            for (k = 0; k < cnt; k += m) {
                p = ex_phys(L + k, &run);
                m = cnt - (unsigned)k;
                if (m > 16)
                    m = 16;
                if (run < m)
                    m = (unsigned)run;
                if (!m || rd_secs(p, hb, m) || wr_secs(d + k, hb, m)) {
                    tf_fail("Lese-/Schreibfehler beim Kopieren - das Laufwerk ist unver\x84ndert HPFS.");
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
        u = (unsigned char)upc(c);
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
    static unsigned char bs[11];
    unsigned i, k, b = 0, e = 0, dot = nl, nd, keep, kk;
    char dg[6];

    for (i = 0; i < nl; i++)
        if (nm[i] == '.')
            dot = i;
    for (i = 0; i < 11; i++)
        bs[i] = ' ';
    for (i = 0; i < dot && b < 6; i++)
        if (nm[i] != ' ' && nm[i] != '.')
            bs[b++] = bad83(nm[i]) ? '_' : (unsigned char)upc(nm[i]);
    if (!b)
        bs[b++] = '_';
    for (i = dot + 1; i < nl && e < 3; i++)
        if (nm[i] != ' ' && nm[i] != '.')
            bs[8 + e++] = bad83(nm[i]) ? '_' : (unsigned char)upc(nm[i]);
    for (k = 0; k < 11 && bs[k] == lastb[k]; k++)
        ;
    kk = k == 11 ? lastk + 1 : 1;
    for (; kk < 60000U; kk++) {
        for (nd = 0, i = kk; i; i /= 10)
            dg[nd++] = (char)('0' + i % 10);
        keep = 7 - nd;
        if (keep > b)
            keep = b;
        for (i = 0; i < 11; i++)
            sn[i] = bs[i];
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
        lastb[k] = bs[k];
    lastk = kk;
}

/* ---- Zeit: Sekunden seit 1970 (Ortszeit) -> FAT ------------------------ */
static void tf_dos(unsigned long t, unsigned char *dd, unsigned char *tt)
{
    static const unsigned char md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    unsigned long days = udiv(t, 86400UL), rem = t - (mul16(days, 43200) << 1);
    unsigned y = 1970, m = 0, yl, ml, h, mi, s;
    for (;;) {
        yl = SCHALT(y) ? 366 : 365;
        if (days < yl)
            break;
        days -= yl;
        y++;
    }
    for (;;) {
        ml = md[m] + (m == 1 && SCHALT(y));
        if (days < ml)
            break;
        days -= ml;
        m++;
    }
    h = (unsigned)udiv(rem, 3600);
    s = (unsigned)(rem - mul16(h, 3600));
    mi = s / 60;
    s %= 60;
    if (y < 1980) {
        wr16(dd, (1 << 5) | 1);
        wr16(tt, 0);
        return;
    }
    wr16(dd, ((y - 1980) << 9) | ((m + 1) << 5) | ((unsigned)days + 1));
    wr16(tt, (h << 11) | (mi << 5) | (s >> 1));
}

/* ---- Verzeichnis schreiben --------------------------------------------- */
static unsigned long dw_clus;
static unsigned dw_sec, dw_o, dw_root, dw_n;

static void dw_open(unsigned long clus)
{
    dw_root = clus == 0;
    dw_clus = clus;
    dw_sec = dw_o = dw_n = 0;
    zero(dwb, 512);
}

static void dw_flush(void)
{
    if (wr_secs(tc2s(dw_clus) + dw_sec, dwb, 1))
        tf_fail("Schreibfehler - das Laufwerk ist unver\x84ndert HPFS.");
    zero(dwb, 512);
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

/* Rest der Kette mit Nullen fuellen */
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
    zero(e, 32);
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

/* ---- Stapel offener Verzeichnisse (fno, Cluster, Eltern, Nr, Zeit) ---- */
static int tf_push(unsigned long fno, unsigned long c, unsigned long pc, unsigned seq,
                   unsigned long t)
{
    unsigned char __far *s;
    if (tf_nstk >= TF_STK) {
        tf_fail("Zu viele Verzeichnisse auf einmal offen.");
        return -1;
    }
    s = (unsigned char __far *)MK_FP(tf_ssel, tf_nstk * 18);
    ((unsigned long __far *)s)[0] = fno;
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

/* ---- ein Eintrag (Kopie in te) ------------------------------------------ */
static unsigned long tf_cnt;            /* Eintraege des Verzeichnisses  */
static unsigned long tf_cur;            /* sein erster Cluster (0: Stamm) */
static unsigned long tf_dotdot;         /* fuer ".." der Unterverzeichnisse */

static void tf_ent(int pass)
{
    static unsigned char e[32];
    static unsigned short u[260];
    unsigned nl = te[30], at = te[3], nt = 0, direct, i, k, nlfn, seq;
    const unsigned char *nm = te + 31;
    unsigned long fno = rd32(te + 4), size = rd32(te + 12), c = 0;
    unsigned char sum;

    direct = is83(nm, nl, sn, &nt);
    nlfn = direct ? 0 : (nl + 12) / 13;
    if (pass == 1) {
        tf_cnt += 1 + nlfn;
        if (at & 0x10) {
            if (tf_nseq >= TF_MAXSEQ) {
                tf_fail("Zu viele Verzeichnisse.");
                return;
            }
            tf_push(fno, 0, 0, (unsigned)tf_nseq++, 0);
        } else
            tf_file(fno, size, 1);
        return;
    }
    if (pass == 2) {                    /* 8.3-Namen vormerken           */
        if (direct)
            sn_add(sn);
        return;
    }
    if (!direct) {
        gen_short(nm, nl);
        if (sn_add(sn))
            return;
    }
    if (at & 0x10) {
        seq = (unsigned)tf_nseq++;
        k = *nclus_of(seq);
        for (i = 0; i < k; i++) {
            unsigned long n2 = t_alloc();
            if (!n2)
                return;
            if (c) {
                unsigned long l = c;
                while (fget(l) != t_eoc)
                    l = fget(l);
                fset(l, n2);
            } else
                c = n2;
        }
        tf_push(fno, c, tf_dotdot, seq, rd32(te + 8));
        tf_dirs++;
        size = 0;
    } else {
        c = tf_file(fno, size, 3);
        tf_files++;
    }
    if (tf_err)
        return;
    if (nlfn) {
        for (i = 0, sum = 0; i < 11; i++)
            sum = (unsigned char)(((sum & 1) << 7) + (sum >> 1) + sn[i]);
        for (i = 0; i < nl; i++)
            u[i] = nm[i] < 0x80 ? nm[i] : cv437u[nm[i] - 0x80];
        u[nl] = 0;
        for (i = nl + 1; i < nlfn * 13; i++)
            u[i] = 0xFFFF;
        for (k = nlfn; k; k--) {
            zero(e, 32);
            e[0] = (unsigned char)(k | (k == nlfn ? 0x40 : 0));
            e[11] = 0x0F;
            e[13] = sum;
            for (i = 0; i < 13; i++)
                wr16(e + lfnpos[i], u[(k - 1) * 13 + i]);
            dw_put(e);
        }
    }
    zero(e, 32);
    for (i = 0; i < 11; i++)
        e[i] = sn[i];
    e[11] = (unsigned char)(at & 0x37);
    e[12] = (unsigned char)nt;
    tf_dos(rd32(te + 20), e + 16, e + 14);
    tf_dos(rd32(te + 16), e + 18, e + 30);   /* nur Datum (30 wird ueberschrieben) */
    tf_dos(rd32(te + 8), e + 24, e + 22);
    wr16(e + 20, (unsigned)(c >> 16));
    wr16(e + 26, (unsigned)c);
    wr32(e + 28, size);
    dw_put(e);
}

/* Dnode-Baum des Verzeichnisses dfn in Reihenfolge ablaufen */
static void tf_walkdir(unsigned long dfn, int pass)
{
    struct frm *f;
    unsigned ln, fl;
    unsigned char *e;

    if (rd_secs(dfn, fb, 1) || rd32(fb) != FN_MAGIC) {
        tf_fail("Verzeichnis-Fnode nicht lesbar.");
        return;
    }
    if (pass == 1 && (rd32(fb + 44) || rd16(fb + 52)))
        tf_ea++;                        /* EAs am Verzeichnis selbst     */
    nfs = 1;
    fs[0].d = rd32(fb + 72);
    fs[0].o = 20;
    fs[0].desc = 0;
    while (nfs && !tf_err) {
        f = &fs[nfs - 1];
        if (load_dn(f->d) || rd32(dn) != DN_MAGIC || f->o + 32 > rd16(dn + 4)) {
            tf_fail("Dnode besch\x84" "digt.");
            return;
        }
        e = dn + f->o;
        ln = rd16(e);
        fl = e[2];
        if (ln < 32 || f->o + ln > rd16(dn + 4)) {
            tf_fail("Dnode besch\x84" "digt.");
            return;
        }
        if ((fl & 4) && !f->desc) {
            f->desc = 1;
            if (nfs >= MAXDN) {
                tf_fail("Dnode-Baum zu tief.");
                return;
            }
            fs[nfs].d = rd32(e + ln - 4);
            fs[nfs].o = 20;
            fs[nfs].desc = 0;
            nfs++;
            continue;
        }
        f->desc = 0;
        if (fl & 8) {
            nfs--;
            continue;
        }
        f->o += ln;
        if (fl & 1)
            continue;
        for (fl = 0; fl < ln && fl < sizeof(te); fl++)
            te[fl] = e[fl];
        tf_ent(pass);
    }
}

/* fehlerhafter Sektor des HPFS: sein Cluster bleibt in der FAT gesperrt */
static void tf_bad(unsigned long s)
{
    if (s < t_D)
        tf_fail("Fehlerhafte Sektoren am Anfang des Laufwerks - nicht m\x94glich.");
    else if (((s - t_D) >> t_sh) < t_ncl)
        fset(((s - t_D) >> t_sh) + 2, t_type == 16 ? 0xFFF7UL : 0x0FFFFFF7UL);
}

/* ---- Hauptteil ------------------------------------------------------------ */
static int do_tofat(unsigned want)
{
    static struct fapi_fsinfo tfi;
    unsigned char *b = pb;
    unsigned long l, s, fre, total, pc, t;
    unsigned i, k, seq;
    static unsigned char lbl[11], ser[4];
    int has_lbl = 0, ours;

#ifdef NOFAT32
    if (want == 32) {                   /* 5.x: kein FAT32 im Kernel     */
        puts("FAT32 gibt es unter diesem AT-DOS nicht - /FS:FAT16 nehmen.\r\n");
        return 3;
    }
#endif

    if (DosQFSInfo(drive, &tfi) || (tfi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
        puts("Ung\x81ltiges Laufwerk oder schreibgesch\x81tzt.\r\n");
        return 3;
    }
    puts("Das HPFS wird gepr\x81" "ft ...\r\n");
    keep_open = 1;
    if (do_check() != 0) {
        puts("Das HPFS hat Fehler - zuerst CHKDSK /F ausf\x81hren. Nichts ge\x84ndert.\r\n");
        return 3;
    }
    /* Bezeichnung und Seriennummer aus dem Bootsektor */
    if (rd_secs(0, b, 1))
        goto rfail;
    for (i = 0; i < 4; i++)
        ser[i] = b[39 + i];
    for (i = 0; i < 11; i++) {
        lbl[i] = b[43 + i];
        if (b[43 + i] != ' ' && b[43 + i])
            has_lbl = 1;
    }
    if (has_lbl) {
        for (i = 0; i < 11 && lbl[i] == (unsigned char)"NO NAME    "[i]; i++)
            ;
        if (i == 11)
            has_lbl = 0;
    }

    /* Aufbau */
    t_type = want;
    if (want == 16) {
        t_res = 1;
        t_rootsec = 32;
        for (t_sh = 0; t_sh <= 6; t_sh++) {
            t_spc = 1 << t_sh;
            t_fatsz = (((n >> t_sh) + 2) * 2 + 511) >> 9;
            t_D = t_res + 2 * t_fatsz + t_rootsec;
            t_ncl = (n - t_D) >> t_sh;
            if (t_ncl <= 65524UL)
                break;
        }
        if (t_sh > 6) {
            puts("Das Laufwerk ist f\x81r FAT16 zu gro\xE1 - /FS:FAT32 nehmen.\r\n");
            goto fail;
        }
        if (t_ncl < 4085) {
            puts("Das Laufwerk ist f\x81r FAT16 zu klein.\r\n");
            goto fail;
        }
        t_eoc = 0xFFFFUL;
    } else {
        t_res = 32;
        t_rootsec = 0;
        t_sh = n <= 532480UL ? 0 : n <= 16777216UL ? 3 : n <= 33554432UL ? 4 : 5;
        t_spc = 1 << t_sh;
        t_fatsz = (((n >> t_sh) + 2) * 4 + 511) >> 9;
        t_D = t_res + 2 * t_fatsz;
        t_ncl = (n - t_D) >> t_sh;
        if (t_ncl < 65525UL) {
            puts("Das Laufwerk ist f\x81r FAT32 zu klein (unter 33 MB) - /FS:FAT16 nehmen.\r\n");
            goto fail;
        }
        t_eoc = 0x0FFFFFFFUL;
    }
    nfseg = (unsigned)((t_fatsz + 127) >> 7);
    if (nfseg > TF_MAXFSEG) {
        puts("Das Laufwerk ist zu gro\xE1 f\x81r die Umwandlung (FAT \x81" "ber 4 MB).\r\n");
        goto fail;
    }
    for (i = 0; i < nfseg; i++) {
        fseg[i] = DosAllocSeg(0);
        if (FAPI_FAILED(fseg[i]) || !fseg[i])
            goto mem;
        for (k = 0; ; k++) {
            ((unsigned char __far *)MK_FP(fseg[i], 0))[k] = 0;
            if (k == 0xFFFF)
                break;
        }
    }
    tf_dsel = DosAllocSeg(0);
    tf_ssel = DosAllocSeg(0);
    tf_nsel = DosAllocSeg(0);
    tf_rsel = DosAllocSeg(16384);
    if (FAPI_FAILED(tf_dsel) || FAPI_FAILED(tf_ssel) || FAPI_FAILED(tf_nsel) ||
        FAPI_FAILED(tf_rsel) || !tf_dsel || !tf_ssel || !tf_nsel || !tf_rsel)
        goto mem;
    for (k = 0; k < 16384; k++)
        ((unsigned char __far *)MK_FP(tf_rsel, 0))[k] = 0;

    /* 1. planen */
    puts(want == 16 ? "HPFS wird in FAT16 umgewandelt ...\r\n" : "HPFS wird in FAT32 umgewandelt ...\r\n");
    tf_nstk = 0;
    tf_nseq = 1;
    bad_each(tf_bad, 0);
    tf_push(root, 0, 0, 0, 0);
    while (tf_nstk && !tf_err) {
        unsigned char __far *sp_ = (unsigned char __far *)MK_FP(tf_ssel, --tf_nstk * 18);
        l = ((unsigned long __far *)sp_)[0];
        seq = ((unsigned __far *)sp_)[8];
        tf_cnt = seq ? 2 : (has_lbl ? 1 : 0);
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
    if (tf_ea && !noea) {
        put_num(tf_ea, 0);
        puts(" Dateien oder Verzeichnisse haben erweiterte Attribute, die FAT nicht\r\n"
             "kennt. Mit CONVERT ... /NOEA gehen sie verloren. Nichts ge\x84ndert.\r\n");
        goto fail;
    }
    if (tf_err)
        goto fail;
    for (fre = 0, l = 2; l < t_ncl + 2; l++)
        if (!fget(l) && hp_free(l))
            fre++;
    if (fre < tf_need) {
        puts("Zu wenig freier Platz: es fehlen ");
        put_num(((tf_need - fre) << t_sh) >> 1, 0);
        puts(" KB. Nichts ge\x84ndert.\r\n");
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
    tf_push(root, t_root32, 0, 0, 0);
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
        dw_open(want == 16 && !seq ? 0 : tf_cur);
        if (seq) {
            dot_ent(te, ".", tf_cur, t);
            dw_put(te);
            dot_ent(te, "..", pc, t);
            dw_put(te);
        } else if (has_lbl) {
            zero(te, 32);
            for (i = 0; i < 11; i++)
                te[i] = lbl[i];
            te[11] = 0x08;
            tf_dos(now, te + 24, te + 22);
            dw_put(te);
        }
        tf_dotdot = seq ? tf_cur : 0;   /* ".." auf den Stamm: Cluster 0 */
        tf_walkdir(l, 2);
        if (tf_err)
            break;
        tf_walkdir(l, 3);
        dw_end();
    }
    if (!tf_err && !all_written())
        tf_fail("Schreibfehler - das Laufwerk ist unver\x84ndert HPFS.");
    if (tf_err)
        goto fail;

    /* 3. FAT, Stamm, Bootsektor (ab hier nicht mehr abgesichert) */
    puts("Schreibe FAT und Bootsektor ...\r\n");
    fset(0, want == 16 ? 0xFFF8UL : 0x0FFFFFF8UL);
    fset(1, t_eoc);
    for (fre = 0, l = 2; l < t_ncl + 2; l++)
        if (!fget(l))
            fre++;
    for (k = 0; k < 2; k++)
        for (l = 0; l < t_fatsz; l += i) {
            unsigned char __far *src;
            unsigned j;
            i = t_fatsz - l > 16 ? 16 : (unsigned)(t_fatsz - l);
            for (j = 0; j < i; j++) {
                src = (unsigned char __far *)MK_FP(fseg[(unsigned)((l + j) >> 7)],
                                                   ((unsigned)(l + j) & 127) << 9);
                for (seq = 0; seq < 512; seq++)
                    hb[(j << 9) + seq] = src[seq];
            }
            /* hinter dem letzten Cluster Nullen (Rest der Segmente ist 0) */
            if (wr_secs(t_res + mul16(t_fatsz, k) + l, hb, i))
                goto werr;
        }
    if (want == 16) {
        for (l = 0; l < 32; l++) {
            for (i = 0; i < 512; i++)
                dwb[i] = ((unsigned char __far *)MK_FP(tf_rsel, (unsigned)l << 9))[i];
            if (wr_secs(t_res + 2 * t_fatsz + l, dwb, 1))
                goto werr;
        }
    } else {
        zero(dwb, 512);
        for (l = 1; l < 32; l++)
            if (wr_secs(l, dwb, 1))
                goto werr;
        wr32(dwb, 0x41615252UL);
        wr32(dwb + 484, 0x61417272UL);
        wr32(dwb + 488, fre);
        wr32(dwb + 492, 0xFFFFFFFFUL);
        wr32(dwb + 508, 0xAA550000UL);
        if (wr_secs(1, dwb, 1) || wr_secs(7, dwb, 1))
            goto werr;
#ifndef NOFAT32
        for (i = 0; i < 512; i++)
            dwb[i] = boot_32b[i];
#endif
        if (wr_secs(2, dwb, 1) || wr_secs(8, dwb, 1))
            goto werr;
    }
    total = n;
    s = rd32(b + 28) ? rd32(b + 28) : tfi.hidden;
    k = rd16(b + 24);                   /* Geometrie aus dem HPFS-BPB    */
    seq = rd16(b + 26);
    zero(b, 512);
    if (want == 16) {
        for (i = 0; i < 512; i++)
            b[i] = boot_hd[i];
    }
#ifndef NOFAT32
    else {
        for (i = 0; i < 3; i++)
            b[i] = boot_32[i];
        for (i = 0x5A; i < 510; i++)
            b[i] = boot_32[i];
    }
#endif
    for (i = 0; i < 8; i++)
        b[3 + i] = (unsigned char)ATDOS_OEM[i];
    wr16(b + 11, 512);
    b[13] = (unsigned char)t_spc;
    wr16(b + 14, t_res);
    b[16] = 2;
    wr16(b + 17, want == 16 ? 512 : 0);
    wr16(b + 19, want == 16 && total < 65536UL ? (unsigned)total : 0);
    b[21] = 0xF8;
    wr16(b + 22, want == 16 ? (unsigned)t_fatsz : 0);
    wr16(b + 24, k);
    wr16(b + 26, seq);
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
    for (i = 0; i < 62; i++)
        bootcopy[i] = b[i];
    DosClose(hd);
    l = s + total > 16450560UL;         /* hinter 1024 Zylindern: LBA    */
    hp_newtype = (unsigned char)(want == 32 ? (l ? 0x0C : 0x0B)
                                            : (l ? 0x0E : total < 65536UL ? 0x04 : 0x06));
    if (tfi.flags & FSI_GPT ? gpt_settype(tfi.disk, tfi.hidden, tfi.hidden, GT_DATA, pb)
                            : hp_ptype(s))
        puts("Hinweis: Partitionstyp konnte nicht ge\x84ndert werden.\r\n");
    put_num(tf_files, 0);
    puts(" Dateien und ");
    put_num(tf_dirs, 0);
    puts(" Verzeichnisse umgewandelt, ");
    put_num(tf_copied, 0);
    puts(" Cluster kopiert");
    if (tf_ea) {
        puts(", ");
        put_num(tf_ea, 0);
        puts(" mit erweiterten Attributen (verloren)");
    }
    puts(".\r\n");
    puts(want == 16 ? "Das Laufwerk ist jetzt FAT16.\r\n" : "Das Laufwerk ist jetzt FAT32.\r\n");
    return 0;
mem:
    puts("Zu wenig Arbeitsspeicher f\x81r die Umwandlung. Nichts ge\x84ndert.\r\n");
    goto fail;
rfail:
    puts("Lesefehler. Nichts ge\x84ndert.\r\n");
fail:
    DosClose(hd);
    return 3;
werr:
    puts("Schreibfehler - das Laufwerk ist besch\x84" "digt.\r\n");
    DosClose(hd);
    return 3;
}
