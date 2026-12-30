/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was ext4 beim Pruefen mehr braucht, Teil von apps/task_uext.c (nur mit
 * FAPI32; UEXT.EXE der 6.x lehnt ext4 weiter ab): Extents, Pruefsummen, Gruppen, die noch
 * niemand eingerichtet hat, die Waisendatei.
 *
 * Pruefsummen: verglichen wird jede dort, wo der Block ohnehin gelesen wird. Beim
 * Korrigieren rechnet niemand mit; zum Schluss geht reseal einmal ueber alles und
 * schreibt, was nicht mehr stimmt. */

#define RO_HUGE   8UL
#define RO_NLINK  0x20UL
#define RO_ORPH   0x10000UL
#define IF_HUGE   0x40000UL
#define GF_INO    1                     /* Inode-Tabelle und -Bitmap nie benutzt */
#define GF_BLK    2                     /* Block-Bitmap ebenso                   */
#define NCUT      256
/* i_blocks zaehlt Sektoren oder (HUGE) Bloecke */
#define IBSH(in)  (rd32((in) + 32) & IF_HUGE ? 0 : sh)
#define XLEN(x)   (rd16((x) + 4) > 32768 ? rd16((x) + 4) - 32768 : rd16((x) + 4))
#define XNEW(x)   (rd16((x) + 4) > 32768)

static unsigned x_sum;                  /* 1 = nur Gruppen (crc16), 2 = alles (crc32c)   */
static unsigned x_seed, x_tab[256], x_bad, x_sb;
static unsigned long orph_ino;          /* Waisendatei                                   */
static struct { unsigned long ino, n; } cuts[NCUT];
static unsigned ncut;                   /* halb gekuerzte Dateien: soviel Bloecke zaehlen */
static unsigned long w_max;
static unsigned char xn[6][MAXBS];      /* Knoten je Stufe                               */
static struct { unsigned long ino, node, b, len; unsigned idx; } xdup[NDUP];
static unsigned nxdup;

static unsigned crc(unsigned c, const void *q, unsigned k)
{
    const unsigned char *p = q;
    unsigned i, j;
    if (!x_tab[1])
        for (i = 0; i < 256; i++) {
            for (x_tab[i] = i, j = 0; j < 8; j++)
                x_tab[i] = x_tab[i] & 1 ? x_tab[i] >> 1 ^ 0x82F63B78U : x_tab[i] >> 1;
        }
    while (k--)
        c = x_tab[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

/* n Byte, darin gelten l ab hole als 0 */
static unsigned crc_hole(unsigned c, const unsigned char *p, unsigned k, unsigned hole, unsigned l)
{
    static const unsigned char null[4];
    c = crc(crc(c, p, hole), null, l);
    return crc(c, p + hole + l, k - hole - l);
}

static unsigned crc16(unsigned c, const unsigned char *p, unsigned k)
{
    unsigned j;
    while (k--)
        for (c ^= *p++, j = 0; j < 8; j++)
            c = c & 1 ? c >> 1 ^ 0xA001 : c >> 1;
    return c;
}

static void sum_bad(const char *was, unsigned long nr)
{
    if (x_bad++ >= 8) {
        errors++;
        return;
    }
    problem();
    puts("Pr\x81" "fsumme stimmt nicht: ");
    puts(was);
    if (nr) {
        puts(" ");
        put_num(nr, -1);
    }
    puts("\n");
}

static unsigned sb_sum(void) { return crc(~0U, sb, 0x3FC); }

/* Superblock schreiben */
static int wr_sb(void)
{
    if (x_sum == 2)
        wr32(sb + 0x3FC, sb_sum());
    return wr_secs(2, sb, 2);
}

/* Merkmale im Superblock -> 0 pruefbar, 2 nicht */
static int x_features(void)
{
    /* FILETYPE RECOVER EXTENTS 64BIT FLEX_BG CSUM_SEED */
    if (inc & ~0x22C6UL)
        return 2;
    /* SPARSE LARGE HUGE GDT_CSUM NLINK EXTRA_ISIZE METADATA_CSUM ORPHAN_PRESENT */
    if (roc & ~0x1047BUL)
        return 2;
    if (cmp & 0x400UL)                  /* fast_commit                   */
        return 2;
    GSH = 5;
    if (inc & 0x80) {
        if (rd16(sb + 254) != 64 || rd32(sb + 0x150))
            return 2;
        GSH = 6;
    }
    x_sum = roc & 0x400 ? 2 : roc & 0x10 ? 1 : 0;
    if (x_sum == 2 && sb[0x175] != 1)
        return 2;
    x_seed = inc & 0x2000 ? rd32(sb + 0x270) : x_sum == 1 ? crc16(0xFFFF, sb + 104, 16)
                                                          : crc(~0U, sb + 104, 16);
    x_sb = x_sum == 2 && rd32(sb + 0x3FC) != sb_sum();
    orph_ino = cmp & 0x1000 ? rd32(sb + 0x280) : 0;
    return 0;
}

static unsigned ino_seed(unsigned long ino, const unsigned char *in)
{
    return crc(crc(x_seed, &ino, 4), in + 100, 4);
}

/* Pruefsumme des Inodes; set: eintragen -> 1 stimmte nicht */
static int x_inode(unsigned long ino, unsigned char *in, int set)
{
    unsigned c, k, hi = isize > 128 && rd16(in + 128) >= 4;
    unsigned lo = rd16(in + 124), h = hi ? rd16(in + 130) : 0;
    if (x_sum != 2)
        return 0;
    if (!rd16(in) && !rd16(in + 26)) {
        for (k = 0; k < isize && !in[k]; k++)
            ;
        if (k == isize)                 /* nie benutzt                   */
            return 0;
    }
    wr16(in + 124, 0);
    if (hi)
        wr16(in + 130, 0);
    c = crc(ino_seed(ino, in), in, isize);
    k = lo != (c & 0xFFFF) || (hi && h != c >> 16);
    wr16(in + 124, set ? c : lo);
    if (hi)
        wr16(in + 130, set ? c >> 16 : h);
    return (int)k;
}

/* --- Gruppen --- */
static unsigned gd_flags(unsigned long g) { return x_sum ? gd16(g, 18) : 0; }
/* so viele Inodes der Gruppe koennen benutzt sein */
static unsigned long gd_inos(unsigned long g)
{
    unsigned k = x_sum ? gd16(g, 28) : 0;
    return gd_flags(g) & GF_INO ? 0 : k > ipg ? ipg : ipg - k;
}

static unsigned gd_sum(unsigned long g)
{
    const unsigned char *p = gd(g);
    unsigned c, k = 1U << GSH;
    if (x_sum == 1) {
        c = crc16(crc16(x_seed, (const unsigned char *)&g, 4), p, 30);
        return crc16(c, p + 32, k - 32);
    }
    return crc_hole(crc(x_seed, &g, 4), p, k, 30, 2) & 0xFFFF;
}

static void x_groups(void)
{
    unsigned long g;
    if (x_sb)
        sum_bad("Superblock", 0);
    for (g = 0; x_sum && g < ngrp; g++)
        if (gd16(g, 30) != gd_sum(g)) {
            sum_bad("Gruppe", g);
            wr16(gd(g) + 18, gd16(g, 18) & ~3U);    /* dann alles ansehen */
            wr16(gd(g) + 28, 0);
        }
}

static unsigned bm_sum(unsigned long g, unsigned o)     /* o: 24 Bloecke, 26 Inodes */
{
    return gd16(g, o) | (GSH == 6 ? gd16(g, o == 24 ? 0x38 : 0x3A) << 16 : 0);
}

static unsigned bm_calc(const unsigned char *p, unsigned o)
{
    return crc(x_seed, p, (o == 24 ? bpg : ipg) >> 3) & (GSH == 6 ? ~0U : 0xFFFF);
}

static void x_bitmap(unsigned long g, unsigned o, const unsigned char *p)
{
    if (x_sum == 2 && bm_calc(p, o) != bm_sum(g, o))
        sum_bad(o == 24 ? "Block-Bitmap der Gruppe" : "Inode-Bitmap der Gruppe", g);
}

/* Bloecke der Gruppe, die auch ohne Bitmap als belegt gelten */
static unsigned long own_meta(unsigned long g)
{
    unsigned long start = first_data + (g << bpgsh), len = nblk - start < bpg ? nblk - start : bpg, c = 0, k;
    if (has_super(g))
        c = 1 + gdt_blocks + rd16(sb + 0xCE);
    c += gd32(g, 0) - start < len;
    c += gd32(g, 4) - start < len;
    for (k = 0; k < itb_blocks; k++)
        c += gd32(g, 8) + k - start < len;
    return c;
}

/* --- Extents --- */
static int x_node_ok(const unsigned char *p, unsigned depth, int lv)
{
    unsigned max = rd16(p + 4);
    return rd16(p) == 0xF30A && rd16(p + 2) <= max && rd16(p + 6) == depth &&
           (lv ? 16 + 12 * max <= bs : max <= 4 && max);
}

static void x_drop(unsigned char *p, unsigned i)        /* Eintrag i entfernen */
{
    unsigned k, e = rd16(p + 2);
    for (k = 12 + 12 * i; k < 12 * e; k++)
        p[k] = p[k + 12];
    for (; k < 12 * e + 12; k++)
        p[k] = 0;
    wr16(p + 2, e - 1);
}

/* Knoten p (blk; 0 = im Inode) mit allem darunter. next: ab hier duerfen Dateibloecke
   kommen -> 1 geaendert */
static int x_walk(unsigned char *p, unsigned long blk, int lv, unsigned long *next)
{
    unsigned i = 0, d = rd16(p + 6);
    int ch = 0;
    while (i < rd16(p + 2) && !broken) {
        unsigned char *x = p + 12 + 12 * i, *q;
        unsigned long fb = rd32(x), b, len, k;
        int bad, dup = 0;
        if (d) {
            b = rd32(x + 4);
            bad = rd16(x + 8) || !in_range(b) || (i && fb < *next);
            if (!bad) {
                q = xn[lv];
                if (rd_blk(b, q)) {
                    ino_msg(w_ino, "Extent-Knoten nicht lesbar");
                    broken = 1;
                    return ch;
                }
                bad = !x_node_ok(q, d - 1, 1);
            }
            if (!bad && x_sum == 2 &&
                rd32(q + 12 + 12 * rd16(q + 4)) != crc(ino_seed(w_ino, w_in), q, 12 + 12 * rd16(q + 4)))
                sum_bad("Extents von Inode", w_ino);
            if (!bad) {
                if (claim(b)) {
                    dup_note(w_ino, b, blk, i, 1);
                    return ch;
                }
                if (x_walk(q, b, lv + 1, next) && fix)
                    wr_blk(b, q);
                if (broken)
                    return ch;
                if (rd16(q + 2)) {
                    w_cnt++;
                    if (rd32(q + 12) != fb) {
                        ino_msg(w_ino, "Extent-Knoten f\x84ngt woanders an");
                        wr32(x, rd32(q + 12));
                        ch = 1;
                    }
                    i++;
                    continue;
                }
                bit_set(ubm, b - first_data, 0);        /* nichts mehr darin */
                nused--;
                if (w_max == 0xFFFFFFFFUL)
                    ino_msg(w_ino, "leerer Extent-Knoten - entfernt");
                x_drop(p, i);
                ch = 1;
                continue;
            }
        } else {
            b = rd32(x + 8);
            len = XLEN(x);
            bad = rd16(x + 6) || !len || fb < *next || fb + len < fb || !in_range(b) || !in_range(b + len - 1);
            if (!bad && fb + len > w_max) {             /* war beim K\x81rzen */
                ch = 1;
                if (fb >= w_max) {
                    x_drop(p, i);
                    continue;
                }
                len = w_max - fb;
                wr16(x + 4, len + (XNEW(x) ? 32768 : 0));
            }
        }
        if (bad) {
            if (!w_bad++)
                ino_msg(w_ino, d ? "besch\x84" "digter Extent-Knoten - entfernt"
                                 : "ung\x81ltiger Extent - entfernt");
            x_drop(p, i);
            ch = 1;
            continue;
        }
        for (k = 0; k < len && !dup; k++)
            dup = bit_get(ubm, b - first_data + k);
        if (dup) {                      /* bekommt eine eigene Kopie     */
            ino_msg(w_ino, "zeigt auf doppelt belegte Bl\x94" "cke");
            if (nxdup >= NDUP) {
                broken = 1;
                return ch;
            }
            xdup[nxdup].ino = w_ino;
            xdup[nxdup].node = blk;
            xdup[nxdup].idx = i;
            xdup[nxdup].b = b;
            xdup[nxdup++].len = len;
        } else
            for (k = 0; k < len; k++)
                claim(b + k);
        w_cnt += len;
        *next = fb + len;
        if (!XNEW(x))
            w_last = fb + len;
        i++;
    }
    return ch;
}

/* Bloecke einer Datei mit Extents -> 1 Inode geaendert */
static int x_blocks(unsigned char *in)
{
    unsigned char *p = in + 40;
    unsigned long next = 0;
    unsigned k;
    int ch;
    w_in = in;
    if (!x_node_ok(p, rd16(p + 6), 0) || rd16(p + 6) > 5) {
        ino_msg(w_ino, "besch\x84" "digte Extents - geleert");
        for (k = 0; k < 60; k++)
            p[k] = 0;
        wr16(p, 0xF30A);
        wr16(p + 4, 4);
        return 1;
    }
    k = rd16(p + 6);
    ch = x_walk(p, 0, 0, &next);
    if (k && !rd16(p + 2)) {
        wr16(p + 4, 4);
        wr16(p + 6, 0);
        ch = 1;
    }
    return ch;
}

/* Dateiblock lb -> Block, 0 = Loch */
static unsigned long xm_blk[5];
static unsigned char xm[5][MAXBS];
static unsigned long x_map(const unsigned char *in, unsigned long lb)
{
    const unsigned char *p = in + 40, *x;
    unsigned lo, hi, m, lv;
    unsigned long b;
    if (!x_node_ok(p, rd16(p + 6), 0))
        return 0;
    for (lv = 0;; lv++) {
        for (lo = 0, hi = rd16(p + 2); lo < hi;) {
            m = (lo + hi) >> 1;
            if (rd32(p + 12 + 12 * m) <= lb)
                lo = m + 1;
            else
                hi = m;
        }
        if (!lo)
            return 0;
        x = p + 12 * lo;
        if (!rd16(p + 6))
            return lb - rd32(x) < XLEN(x) && !XNEW(x) ? rd32(x + 8) + lb - rd32(x) : 0;
        b = rd32(x + 4);
        if (lv >= 5 || !in_range(b))
            return 0;
        if (xm_blk[lv] != b) {
            xm_blk[lv] = 0;
            if (rd_blk(b, xm[lv]))
                return 0;
            xm_blk[lv] = b;
        }
        if (!x_node_ok(xm[lv], rd16(p + 6) - 1, 1))
            return 0;
        p = xm[lv];
    }
}

static void x_forget(void)
{
    unsigned i;
    for (i = 0; i < 5; i++)
        xm_blk[i] = 0;
}

/* Block b als lb in den Inode in eintragen, nur wenn dort noch Platz ist */
static int x_insert(unsigned char *in, unsigned long lb, unsigned long b)
{
    unsigned char *p = in + 40;
    unsigned i, k, e = rd16(p + 2);
    if (rd16(p + 6) || e >= rd16(p + 4))
        return -1;
    for (i = 0; i < e && rd32(p + 12 + 12 * i) < lb; i++)
        ;
    for (k = 12 + 12 * e; k-- > 12 + 12 * i;)
        p[k + 12] = p[k];
    p += 12 + 12 * i;
    wr32(p, lb);
    wr32(p + 4, 1);
    wr32(p + 8, b);
    wr16(in + 42, e + 1);
    return 0;
}

/* --- Verzeichnisse --- */
/* Aufbau: 0 Namen mit Platz fuer die Summe, sonst Stelle von count/limit im Index */
static unsigned x_dx(const unsigned char *p)
{
    if (rd32(p) == 0 && rd16(p + 4) == bs)
        return 8;
    return rd16(p + 4) == 12 && rd16(p + 16) == bs - 12 && !rd32(p + 24) && p[29] == 8 ? 32 : 0;
}

static int x_tail_ok(const unsigned char *p)
{
    return !rd32(p + bs - 12) && rd32(p + bs - 8) == 0xDE00000CU;
}

/* Pruefsumme eines Verzeichnisblocks; set: eintragen -> 1 falsch */
static int x_dirsum(unsigned long dir, const unsigned char *in, unsigned char *p, int set)
{
    static const unsigned char null[4];
    unsigned c = ino_seed(dir, in), o, k;
    o = x_dx(p);                        /* zuerst: dahinter kann Altes stehen */
    if (!o && x_tail_ok(p)) {
        c = crc(c, p, bs - 12);
        k = bs - 4;
    } else {
        k = o ? rd16(p + o) : 0;
        if (!k || o + 8 * k + 8 > bs || rd16(p + o + 2) > k)
            return 0;
        c = crc(c, p, o + 8 * rd16(p + o + 2));
        k = o + 8 * k;
        c = crc(crc(c, p + k, 4), null, 4);
        k += 4;
    }
    if (rd32(p + k) == c)
        return 0;
    if (set)
        wr32(p + k, c);
    return 1;
}

/* Platz fuer die Summe schaffen -> 0 war da, 1 neu, -1 kein Platz */
static int x_tail(unsigned char *p)
{
    unsigned off, rl, used;
    if (x_sum != 2)
        return 0;
    for (off = 0;; off += rl) {
        if (off + 12 == bs && x_tail_ok(p))
            return 0;
        rl = rd16(p + off + 4);
        if (rl < 8 || off + rl > bs)
            return -1;
        if (off + rl == bs)
            break;
    }
    used = rd32(p + off) ? (8 + p[off + 6] + 3) & ~3U : 0;
    if (rl < used + 12)
        return -1;
    if (rl > 12)
        wr16(p + off + 4, rl - 12);
    wr32(p + bs - 12, 0);
    wr32(p + bs - 8, 0xDE00000CU);
    wr32(p + bs - 4, 0);
    return 1;
}

/* Der Index ist abgeschaltet: seine Bloecke sind jetzt leere Namensbloecke */
static void x_unindex(const unsigned char *in)
{
    unsigned long lb, b;
    for (lb = 0; x_sum == 2 && lb < rd32(in + 4) >> bshift; lb++) {
        b = bmap(in, lb);
        if (b && !rd_blk(b, xb) && x_tail(xb) > 0)
            wr_blk(b, xb);
    }
}

/* --- Waisen --- */
static void cut_add(unsigned long ino)
{
    unsigned long s;
    if (ino < first_ino || ino > ninodes || ncut >= NCUT || ino_read(ino) || !rd16(cin + 26) ||
        (rd16(cin) & S_IFMT) != S_IFREG || rd32(cin + 108) >> bshift)
        return;
    s = rd32(cin + 4);
    cuts[ncut].ino = ino;
    cuts[ncut++].n = (s >> bshift) + ((s & (bs - 1)) != 0) + (rd32(cin + 108) << (32 - bshift));
}

static void x_orphans(void)
{
    static unsigned char oi[256];
    unsigned long ino = rd32(sb + 0xE8), lb, b;
    unsigned k, m, c;
    int ch;
    for (k = 0; ino && k < 4096; k++) {         /* Kette ueber die Loeschzeit */
        cut_add(ino);
        if (ino > ninodes || ino_read(ino))
            break;
        ino = rd32(cin + 20);
    }
    if (!orph_ino || ino_read(orph_ino) || rd16(cin + 26) != 1)
        return;
    for (k = 0; k < 128; k++)
        oi[k] = cin[k];
    ch = (roc & RO_ORPH) != 0;
    for (lb = 0; lb < rd32(oi + 4) >> bshift; lb++) {
        unsigned long nr[2];
        b = bmap(oi, lb);
        if (!in_range(b) || rd_blk(b, xb))
            continue;
        m = rd32(xb + bs - 8) != 0x0B10CA04U;
        for (k = 0; k < bs - 8; k += 4)
            if (rd32(xb + k)) {
                if (roc & RO_ORPH)
                    cut_add(rd32(xb + k));
                wr32(xb + k, 0);
                m = 1;
            }
        nr[0] = b;
        nr[1] = 0;
        c = crc(crc(ino_seed(orph_ino, oi), nr, 8), xb, bs - 8);
        if (x_sum == 2 && !m && rd32(xb + bs - 4) != c) {
            sum_bad("Waisendatei", 0);
            m = 2;
        }
        ch |= m & 1;
        wr32(xb + bs - 8, 0x0B10CA04U);
        wr32(xb + bs - 4, x_sum == 2 ? c : 0);
        if (m && fix)
            wr_blk(b, xb);
    }
    if (!ch)
        return;
    problem();
    puts("Waisendatei nicht leer (Dateien wurden gel\x94scht, w\x84hrend sie offen waren)\n");
    if (fix) {
        roc &= ~RO_ORPH;
        wr32(sb + 100, roc);
    }
}

/* Die Waisendatei gibt es nur mit Journal; hat j_check es entfernt, geht sie mit */
static unsigned long ino_sec(unsigned long ino, unsigned *off);
static void x_orph_drop(void)
{
    unsigned long s;
    unsigned off, k;
    if (!orph_ino || cmp & CMP_JOURNAL)
        return;
    problem();
    puts("Waisendatei ohne Journal\n");
    if (!fix)
        return;
    cmp &= ~0x1000UL;
    roc &= ~RO_ORPH;
    wr32(sb + 92, cmp);
    wr32(sb + 100, roc);
    wr32(sb + 0x280, 0);
    if (orph_ino <= ninodes && !rd_secs(s = ino_sec(orph_ino, &off), sec, 1)) {
        for (k = 0; k < 128; k++)
            sec[off + k] = 0;
        if (!wr_sb())
            wr_secs(s, sec, 1);
    }
    orph_ino = 0;
}

/* Verweise und Geraete, die keine sein koennen: die Art ist kaputt. Als Datei bleibt der
   Inhalt erhalten -> 1 geaendert */
static int x_mode(unsigned long ino, unsigned char *in)
{
    unsigned m = rd16(in) & S_IFMT, k, bad = 0;
    unsigned long sz = rd32(in + 4), b;
    if (m == S_IFREG || m == S_IFDIR)
        return 0;
    if (m != S_IFLNK) {
        for (k = 4; k < 15; k++)
            bad |= rd32(in + 40 + 4 * k) != 0;
        bad |= (rd32(in + 32) & (IF_EXTENTS | IF_INDEX)) != 0;
    } else if (rd32(in + 28) == (rd32(in + 0x68) ? 1UL << IBSH(in) : 0)) {
        for (k = 0; k < 60 && in[40 + k]; k++)
            ;
        bad = k == 60 || k != sz || !sz || rd32(in + 32) & (IF_EXTENTS | IF_INDEX);
    } else {
        b = bmap(in, 0);
        bad = !sz || sz >= bs || rd32(in + 32) & IF_INDEX || !in_range(b) || rd_blk(b, db);
        for (k = 0; !bad && k < sz; k++)
            bad = !db[k];
        bad = bad || db[k];
    }
    if (!bad && !(m == S_IFLNK && rd32(in + 108)))
        return 0;
    ino_msg(ino, "Verweis oder Ger\x84t passt nicht zum Inhalt - wird eine Datei");
    wr16(in, (rd16(in) & 0xFFF) | S_IFREG);
    return 1;
}

static void x_limit(unsigned long ino)
{
    unsigned i;
    w_max = 0xFFFFFFFFUL;
    for (i = 0; i < ncut; i++)
        if (cuts[i].ino == ino)
            w_max = cuts[i].n;
}

/* --- Attributbloecke --- */
static int x_ea(unsigned long b, unsigned char *p, int set)
{
    unsigned long nr[2];
    unsigned c;
    if (x_sum != 2 || rd32(p) != 0xEA020000U)
        return 0;
    nr[0] = b;
    nr[1] = 0;
    c = crc_hole(crc(x_seed, nr, 8), p, bs, 16, 4);
    if (rd32(p + 16) == c)
        return 0;
    if (set)
        wr32(p + 16, c);
    return 1;
}

/* doppelt belegte Extents: neue zusammenhaengende Bloecke, Inhalt kopieren */
static void x_clone(void)
{
    unsigned i;
    unsigned long at, k, tot = nblk - first_data;
    unsigned char *p;
    for (i = 0; i < nxdup; i++) {
        for (at = k = 0; at + k < tot && k < xdup[i].len;)
            if (bit_get(ubm, at + k)) {
                at += k + 1;
                k = 0;
            } else
                k++;
        if (k < xdup[i].len) {
            left = 1;
            continue;
        }
        at += first_data;
        for (k = 0; k < xdup[i].len; k++) {
            claim(at + k);
            if (rd_blk(xdup[i].b + k, db) || wr_blk(at + k, db))
                left = 1;
        }
        cin_no = 0;
        if (xdup[i].node ? rd_blk(xdup[i].node, db) : ino_read(xdup[i].ino)) {
            left = 1;
            continue;
        }
        p = xdup[i].node ? db : cin + 40;
        wr32(p + 12 + 12 * xdup[i].idx + 8, at);
        if (xdup[i].node)
            wr_blk(xdup[i].node, db);
        else
            ino_write(xdup[i].ino);
    }
}

/* --- zum Schluss: alle Pruefsummen --- */
static void seal_node(unsigned seed, unsigned char *p, int lv)
{
    unsigned i, o;
    for (i = 0; rd16(p + 6) && i < rd16(p + 2); i++) {
        unsigned long b = rd32(p + 12 + 12 * i + 4);
        unsigned char *q = xn[lv];
        if (lv > 4 || !in_range(b) || rd_blk(b, q) || !x_node_ok(q, rd16(p + 6) - 1, 1))
            continue;
        o = 12 + 12 * rd16(q + 4);
        if (rd32(q + o) != crc(seed, q, o)) {
            wr32(q + o, crc(seed, q, o));
            wr_blk(b, q);
        }
        seal_node(seed, q, lv + 1);
    }
}

static void reseal(void)
{
    unsigned long g, k, t, ino, lb, b, s;
    unsigned j, ipb = bs / isize;
    int ch;
    if (!x_sum || !fix)
        return;
    x_forget();
    bm_c[0] = bm_c[1] = bm_c[2] = 0;
    for (g = 0; x_sum == 2 && g < ngrp; g++) {
        t = gd32(g, 8);
        for (k = 0; k * ipb < gd_inos(g); k++) {
            if (rd_blk(t + k, itb))
                continue;
            for (ch = 0, j = 0; j < ipb && k * ipb + j < ipg; j++) {
                unsigned char *in = itb + j * isize;
                unsigned mode = rd16(in) & S_IFMT;
                ino = g * ipg + k * ipb + j + 1;
                if (x_inode(ino, in, 1))
                    ch = 1;
                if (!rd16(in + 26) || !mode)
                    continue;
                if ((mode == S_IFREG || mode == S_IFDIR || mode == S_IFLNK) &&
                    rd32(in + 32) & IF_EXTENTS && x_node_ok(in + 40, rd16(in + 46), 0))
                    seal_node(ino_seed(ino, in), in + 40, 0);
                if (mode == S_IFDIR)
                    for (lb = 0; lb < rd32(in + 4) >> bshift; lb++) {
                        b = bmap(in, lb);
                        if (in_range(b) && !rd_blk(b, db) && x_dirsum(ino, in, db, 1))
                            wr_blk(b, db);
                    }
                b = rd32(in + 0x68);
                if (b && in_range(b) && !rd_blk(b, db) && x_ea(b, db, 1))
                    wr_blk(b, db);
            }
            if (ch)
                wr_blk(t + k, itb);
        }
    }
    for (g = 0; g < ngrp; g++) {
        for (j = 24; x_sum == 2 && j <= 26; j += 2)
            if (!(gd_flags(g) & (j == 24 ? GF_BLK : GF_INO)) && !rd_blk(gd32(g, j == 24 ? 0 : 4), db)) {
                unsigned c = bm_calc(db, j);
                wr16(gd(g) + j, c);
                if (GSH == 6)
                    wr16(gd(g) + (j == 24 ? 0x38 : 0x3A), c >> 16);
            }
        wr16(gd(g) + 30, gd_sum(g));
    }
    for (s = 0; s < (gdt_blocks << sh); s++) {
        unsigned char *p = gd(0) + (s << 9);
        if (rd_secs(((first_data + 1) << sh) + s, sec, 1))
            continue;
        for (ch = 0, j = 0; j < 512 && (s << 9) + j < ngrp << GSH; j++)
            if (sec[j] != p[j]) {
                sec[j] = p[j];
                ch = 1;
            }
        if (ch)
            wr_secs(((first_data + 1) << sh) + s, sec, 1);
    }
}
