/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UGROW.EXE: ext2 und ext3 (eingebunden in task_ugrow.c)
 *
 * Die letzte, angebrochene Gruppe wird voll, dahinter kommen neue Gruppen
 * mit leeren Bitmaps und Inode-Tabellen - die liegen im neuen Platz und
 * werden gleich geschrieben. Braucht die Tabelle der Gruppen mehr Bloecke
 * (je 32 Gruppen bei 1 KB, je 128 bei 4 KB), muss hinter ihr Platz sein:
 *   - hat mke2fs welchen vorgesehen (resize_inode), wird er genommen; der
 *     Rest wird frei und das Merkmal geloescht (Inode 7 leer);
 *   - sonst je Gruppe mit Superblock-Kopie: liegt hinter der Tabelle
 *     eine Luecke (frueherer Vorrat), geht sie dort weiter; schliessen
 *     Bitmaps und Inode-Tabelle direkt an, ruecken sie um m Bloecke
 *     weiter. Datenbloecke, die im Weg stehen, ziehen in den neuen Platz
 *     um; dafuer werden alle Inodes und indirekten Bloecke durchgesehen.
 * Alles, was das alte Dateisystem beruehrt, geht ins Protokoll
 * (task_ugrow.c); zuerst wird dabei der Superblock ungueltig, als
 * Vorletztes kommt der neue.
 *
 * Nur ext2/ext3 ohne ext4-Merkmale und mit abgeschlossenem Journal.
 * Aufbau nach "The Second Extended File System" (D. Poirier) und dem
 * Verhalten von e2fsck/dumpe2fs; eigener Code.
 */
#define XBS      4096
#define XMAXMV   512                    /* umziehende Datenbloecke       */
#define XGSEG    8                      /* Gruppentabelle: 8 * 2.048     */

static unsigned char xs[1024], xs2[1024];
static unsigned char xb[XBS], xi[3][XBS];
static unsigned x_bs, x_sh, x_isz, x_spb;       /* Blockgroesse, log2(Sektoren) */
static unsigned long x_first, x_bpg, x_ipg, x_itb, x_ptrs;
static unsigned long x_n0, x_n1, x_g0, x_g1, x_d0, x_d1, x_m, x_rsv;
static unsigned x_gs[XGSEG];
static unsigned long x_from[XMAXMV], x_pool;    /* umziehende -> x_pool + i */
static unsigned x_nmv;
static int x_sparse;

static unsigned char __far *x_gd(unsigned long g)
{
    return (unsigned char __far *)MK_FP(x_gs[(unsigned)(g >> 11)],
                                        ((unsigned)g & 2047) * 32);
}
static unsigned x_gd16(unsigned long g, unsigned o)
{
    unsigned char __far *p = x_gd(g) + o;
    return p[0] | ((unsigned)p[1] << 8);
}
static unsigned long x_gd32(unsigned long g, unsigned o)
{
    return x_gd16(g, o) | ((unsigned long)x_gd16(g, o + 2) << 16);
}
static void x_gp16(unsigned long g, unsigned o, unsigned v)
{
    unsigned char __far *p = x_gd(g) + o;
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void x_gp32(unsigned long g, unsigned o, unsigned long v)
{
    x_gp16(g, o, (unsigned)v);
    x_gp16(g, o + 2, (unsigned)(v >> 16));
}

static int x_super(unsigned long g)
{
    unsigned long p;
    if (g < 2 || !x_sparse)
        return 1;
    for (p = 3; p < g; p = (p << 1) + p)
        ;
    if (p == g)
        return 1;
    for (p = 5; p < g; p = (p << 2) + p)
        ;
    if (p == g)
        return 1;
    for (p = 7; p < g; p = (p << 3) - p)
        ;
    return p == g;
}
static unsigned long x_gst(unsigned long g) { return x_first + umul(g, x_bpg); }
static unsigned long x_glen(unsigned long g, unsigned long n)
{
    unsigned long s = x_gst(g);
    return n - s < x_bpg ? n - s : x_bpg;
}
/* ruecken Bitmaps und Inode-Tabelle der Gruppe weiter? (alte Tabelle) */
static int x_shift(unsigned long g)
{
    return x_m && x_super(g) && x_gd32(g, 0) == x_gst(g) + 1 + x_d0;
}
/* Verwaltungsbloecke am Anfang einer neuen Gruppe */
static unsigned long x_meta(unsigned long g)
{
    return (x_super(g) ? 1 + x_d1 : 0) + 2 + x_itb;
}
static int x_rd(unsigned long b, void *p) { return rd_secs(b << x_sh, p, x_spb); }
static int x_wr(unsigned long b, void *p) { return wr_secs(b << x_sh, p, x_spb); }
static int x_jput(unsigned long b, const unsigned char *p)
{
    unsigned i;
    for (i = 0; i < x_spb; i++)
        if (j_put((b << x_sh) + i, p + i * 512))
            return -1;
    return 0;
}

/* n Bloecke ab b ohne Verwaltung neuer Gruppen -> Anfang, 0 = keiner */
static unsigned long x_room(unsigned long b, unsigned long n)
{
    unsigned long g, e;
    for (;;) {
        if (b >= x_n1 || x_n1 - b < n)
            return 0;
        g = udiv(b - x_first, x_bpg);
        if (g >= x_g0) {                /* in einer neuen Gruppe         */
            e = x_gst(g) + x_meta(g);
            if (b < e) {
                b = e;
                continue;
            }
        }
        e = x_gst(g) + x_bpg;           /* bis zur naechsten Gruppe      */
        if (e >= x_n1 || b + n <= e)
            return b + n <= x_n1 ? b : 0;
        b = e;
    }
}
static unsigned long x_jroom(unsigned long lba, unsigned n)
{
    unsigned long b = x_room((lba + x_spb - 1) >> x_sh, (n + x_spb - 1) >> x_sh);
    return b << x_sh;
}

static int xbit(const unsigned char *p, unsigned long k)
{
    return (p[(unsigned)(k >> 3)] >> ((unsigned)k & 7)) & 1;
}
static void xset(unsigned char *p, unsigned long k, int v)
{
    unsigned char m = (unsigned char)(1 << ((unsigned)k & 7));
    if (v)
        p[(unsigned)(k >> 3)] |= m;
    else
        p[(unsigned)(k >> 3)] &= (unsigned char)~m;
}

/* neue Nummer eines Blocks */
static unsigned long x_map(unsigned long b)
{
    unsigned i;
    for (i = 0; i < x_nmv; i++)
        if (x_from[i] == b)
            return x_pool + i;
    return b;
}

/* Zeiger bei p umrechnen -> 1 geaendert */
static int x_ptr(unsigned char *p)
{
    unsigned long b = rd32(p), c;
    if (!b || (c = x_map(b)) == b)
        return 0;
    wr32(p, c);
    return 1;
}

/* indirekter Block b der Stufe lv (0 = zeigt auf Daten) -> 0 ok */
static int x_ind(unsigned long b, unsigned lv)
{
    unsigned i, ch = 0;
    unsigned long c, n;
    unsigned char *p = xi[lv];
    if (b < x_first || b >= x_n0)
        return 1;
    if (x_rd(b, p))
        return 2;
    for (i = 0; i < (unsigned)x_ptrs; i++) {
        c = rd32(p + i * 4);
        if (!c)
            continue;
        if (lv) {
            int r = x_ind(c, lv - 1);
            if (r)
                return r;
        }
        ch |= x_ptr(p + i * 4);
    }
    if (!ch)
        return 0;
    n = x_map(b);
    if (n != b)                         /* zieht selbst um: neue Stelle   */
        return x_wr(n, p) ? 2 : 0;
    return x_jput(b, p) ? 3 : 0;
}

/* i_block (15 Zeiger bei p) -> 0 ok, sonst Fehler; *ch geaendert */
static int x_iblock(unsigned char *p, unsigned *ch, int deep)
{
    unsigned i;
    int r;
    for (i = 0; i < 15; i++) {
        unsigned long b = rd32(p + i * 4);
        if (!b)
            continue;
        if (deep && i >= 12 && (r = x_ind(b, i - 12)) != 0)
            return r;
        *ch |= x_ptr(p + i * 4);
    }
    return 0;
}

/* Inode-Tabellen aller alten Gruppen: Zeiger auf Umgezogenes aendern,
   verschobene Tabellen an die neue Stelle -> 0 ok */
static int x_inodes(void)
{
    unsigned long g, k, ino, itab;
    unsigned o, ch, mode;
    int r, shift;
    for (g = 0; g < x_g0; g++) {
        shift = x_shift(g);
        if (!shift && !x_nmv && !(g == 0 && x_rsv))
            continue;
        percent(g, x_g0);
        itab = x_gd32(g, 8);
        ino = umul(g, x_ipg) + 1;
        for (k = 0; k < x_itb; k++) {
            if (x_rd(itab + k, xb))
                return 2;
            ch = 0;
            for (o = 0; o < x_bs; o += x_isz, ino++) {
                unsigned char *p = xb + o;
                if (ino == 7 && x_rsv) {
                    zero(p, 128);
                    ch = 1;
                    continue;
                }
                if (!x_nmv)
                    continue;
                mode = rd16(p) & 0xF000;
                if (!rd16(p + 26) && ino > 10)  /* geloescht              */
                    continue;
                if (rd32(p + 104))      /* EA-Block                       */
                    ch |= x_ptr(p + 104);
                if (mode == 0x8000 || mode == 0x4000 || ino <= 10 ||
                    (mode == 0xA000 && rd32(p + 28) > (rd32(p + 104) ? x_spb : 0))) {
                    if (ino == 7)
                        continue;
                    if ((r = x_iblock(p + 40, &ch, 1)) != 0)
                        return r;
                }
            }
            if (shift ? x_jput(itab + x_m + k, xb) : ch ? x_jput(itab + k, xb) : 0)
                return 3;
        }
    }
    return 0;
}

/* Superblock-Kopie fuer Gruppe g nach p (1024 Byte) */
static void x_mksb(unsigned char *p, unsigned g)
{
    copy(p, xs2, 1024);
    wr16(p + 90, g);
}

/* Gruppentabelle, Block k, nach xb */
static void x_gdblk(unsigned long k)
{
    unsigned i;
    unsigned long g = udiv(umul(k, x_bs), 32);
    for (i = 0; i < x_bs; i += 32, g++) {
        unsigned char __far *q;
        unsigned j;
        if (g >= x_g1) {
            zero(xb + i, 32);
            continue;
        }
        q = x_gd(g);
        for (j = 0; j < 32; j++)
            xb[i + j] = q[j];
    }
}

static int grow_ext(void)
{
    unsigned long g, k, b, bb, len, fre, resv = 0, dind = 0, grown;
    unsigned i, o, compat, nseg;
    int r;

    if (rd_secs(2, xs, 2) || rd16(xs + 56) != 0xEF53)
        return -1;
    compat = rd16(xs + 92);
    if (rd32(xs + 76) < 1)
        return fail("Dieses alte ext2 (Fassung 0) wird nicht unterst\x81tzt.");
    if (xs[96] & 4)
        return fail("Das Journal ist noch offen, zuerst CHKDSK /F. Nichts ge\x84ndert.");
    if ((rd32(xs + 96) & ~2UL) || (rd32(xs + 100) & ~3UL) || (rd32(xs + 92) & 0x200))
        return fail("Dieses ext-Dateisystem hat Merkmale von ext4, das wird nicht unterst\x81tzt.");
    if (!(rd16(xs + 58) & 1) || (rd16(xs + 58) & 2))
        return broken();
    x_sh = rd16(xs + 24) + 1;
    if (x_sh > 3)
        return fail("Bl\x94" "cke \x81" "ber 4 KB werden nicht unterst\x81tzt.");
    x_spb = 1U << x_sh;
    x_bs = x_spb << 9;
    x_n0 = rd32(xs + 4);
    x_first = rd32(xs + 20);
    x_bpg = rd32(xs + 32);
    x_ipg = rd32(xs + 40);
    x_isz = rd16(xs + 88);
    if (x_first != (x_bs == 1024 ? 1UL : 0UL) || x_bpg != (unsigned long)x_bs << 3 ||
        !x_ipg || x_ipg > x_bpg || x_isz < 128 || x_isz > x_bs || (x_isz & (x_isz - 1)) ||
        x_n0 <= x_first)
        return broken();
    x_sparse = xs[100] & 1;
    x_ptrs = x_bs >> 2;
    x_itb = shr(shl(x_ipg, log2of(x_isz)) + x_bs - 1, 9 + x_sh);
    x_g0 = udiv(x_n0 - x_first + x_bpg - 1, x_bpg);
    x_n1 = psize >> x_sh;
    if (x_n1 <= x_n0)
        return full();
    x_g1 = udiv(x_n1 - x_first + x_bpg - 1, x_bpg);
    if (x_g1 > (unsigned long)XGSEG << 11) {
        x_g1 = (unsigned long)XGSEG << 11;
        x_n1 = x_gst(x_g1);
    }
    x_d0 = udiv(umul(x_g0, 32) + x_bs - 1, x_bs);
    x_d1 = udiv(umul(x_g1, 32) + x_bs - 1, x_bs);
    if (x_g1 > x_g0 && x_glen(x_g1 - 1, x_n1) < x_meta(x_g1 - 1) + 64) {
        x_g1--;                         /* Rest zu klein fuer eine Gruppe */
        x_n1 = x_gst(x_g1);
        x_d1 = udiv(umul(x_g1, 32) + x_bs - 1, x_bs);
    }
    if (x_n1 <= x_n0)
        return full();
    if (say((compat & 4) ? "ext3" : "ext2", x_n0 << x_sh, x_n1 << x_sh))
        return 0;

    nseg = (unsigned)((x_g1 + 2047) >> 11);
    for (i = 0; i < nseg; i++) {
        k = (x_g1 << 5) - ((unsigned long)i << 16);
        if (k > 0x10000UL)
            k = 0x10000UL;
        x_gs[i] = DosAllocSeg((unsigned)k);     /* 0 = 64 KB             */
        if (FAPI_FAILED(x_gs[i]) || !x_gs[i])
            return fail("Zu wenig Arbeitsspeicher.");
        while (k--)
            ((unsigned char __far *)MK_FP(x_gs[i], 0))[(unsigned)k] = 0;
    }
    for (k = 0, g = 0; k < x_d0; k++) {
        if (x_rd(x_first + 1 + k, xb))
            return ioerr();
        for (i = 0; i < x_bs && g < x_g0; i += 32, g++)
            for (o = 0; o < 32; o++)
                x_gd(g)[o] = xb[i + o];
    }
    x_m = x_d1 - x_d0;
    x_rsv = 0;
    if (compat & 0x10) {                /* resize_inode aufloesen         */
        x_rsv = 1;
        resv = rd16(xs + 206);
        if (x_rd(x_gd32(0, 8) + ((6 * x_isz) >> (9 + x_sh)), xb))
            return ioerr();
        dind = rd32(xb + ((6 * x_isz) & (x_bs - 1)) + 40 + 13 * 4);
        if (x_m <= resv)
            x_m = 0;                    /* passt in den Vorrat            */
        else
            return fail("Die Gruppentabelle ist zu klein vorgesehen, das wird nicht unterst\x81tzt.");
    }

    /* welche Datenbloecke stehen im Weg? */
    x_nmv = 0;
    if (x_m)
        for (g = 0; g < x_g0; g++) {
            if (!x_super(g))
                continue;
            bb = x_gst(g) + 1 + x_d0;
            if (x_gd32(g, 0) == bb && x_gd32(g, 4) == bb + 1 && x_gd32(g, 8) == bb + 2)
                fre = bb + 2 + x_itb;
            else if (x_gd32(g, 0) >= bb + x_m && x_gd32(g, 4) >= bb + x_m &&
                     x_gd32(g, 8) >= bb + x_m)
                fre = bb;
            else
                return fail("Der Aufbau dieses ext-Dateisystems wird nicht unterst\x81tzt.");
            if (x_rd(x_gd32(g, 0), xb))
                return ioerr();
            for (k = 0; k < x_m; k++) {
                b = fre + k;
                if (b >= (g + 1 == x_g0 ? x_n0 : x_gst(g + 1)))
                    continue;           /* schon im neuen Platz           */
                if (!xbit(xb, b - x_gst(g)))
                    continue;
                if (x_nmv == XMAXMV)
                    return fail("Zu viele Daten sind zu verlegen, bitte in kleineren Schritten vergr\x94\xE1" "ern.");
                x_from[x_nmv++] = b;
            }
        }
    /* deren neuer Platz; steht die letzte alte Gruppe selbst im Weg, erst
       hinter ihre weitergerueckte Verwaltung */
    b = x_n0;
    if (x_shift(x_g0 - 1)) {
        k = x_gst(x_g0 - 1) + 1 + x_d0 + 2 + x_itb + x_m;
        if (b < k)
            b = k;
    }
    x_pool = x_room(b, x_nmv ? x_nmv : 1);
    if (!x_pool)
        return noroom();
    jroom = x_jroom;
    dupo = 0;
    zcnt = 0;
    jinv = 2;
    if (j_begin((x_pool + x_nmv) << x_sh))
        return noroom();
    for (i = 0; i < x_nmv; i++)
        if (copy_secs(x_from[i] << x_sh, (x_pool + i) << x_sh, x_spb))
            return ioerr();

    /* neue Gruppen: Tabellen im neuen Platz */
    puts("Lege neue Gruppen an ...\r\n");
    for (g = x_g0; g < x_g1; g++) {
        percent(g - x_g0, x_g1 - x_g0);
        b = x_gst(g) + (x_super(g) ? 1 + x_d1 : 0);
        x_gp32(g, 0, b);
        x_gp32(g, 4, b + 1);
        x_gp32(g, 8, b + 2);
        x_gp16(g, 14, (unsigned)x_ipg);
        zero(xb, x_bs);
        for (k = x_ipg; k < (unsigned long)x_bs << 3; k++)
            xset(xb, k, 1);
        if (x_wr(b + 1, xb) || zero_secs((b + 2) << x_sh, x_itb << x_sh))
            return ioerr();
    }
    puts("\r\n");

    /* Inodes vor den Bitmaps: braucht noch die alten Tabellenplaetze */
    if (x_m || x_rsv) {
        puts("Lese die Inodes ...\r\n");
        r = x_inodes();
        if (r)
            return r == 1 ? broken() : r == 2 ? ioerr() : noroom();
        puts("\r\n");
    }

    /* Bitmaps */
    for (g = 0; g < x_g1; g++) {
        int old = g < x_g0, sup = x_super(g), ch = !old, sh = old && x_shift(g);
        unsigned long gs = x_gst(g), l1 = x_glen(g, x_n1), ib;
        len = old ? x_glen(g, x_n0) : 0;
        bb = x_gd32(g, 0);
        ib = x_gd32(g, 4);
        if (old && len == l1 && !(sup && (x_m || x_rsv)) &&
            !(dind >= gs && dind < gs + x_bpg) &&
            !(x_nmv && x_pool >= gs && x_pool < gs + x_bpg))
            continue;
        if (old) {
            if (x_rd(bb, xb))
                return ioerr();
        } else {
            zero(xb, x_bs);
            for (k = 0; k < x_meta(g); k++)
                xset(xb, k, 1);
        }
        if (len < l1 && old) {
            for (k = len; k < l1; k++)
                xset(xb, k, 0);
            ch = 1;
        }
        for (k = l1; k < x_bpg; k++)
            xset(xb, k, 1);
        if (old && sup && x_m) {        /* Verwaltung rueckt weiter       */
            for (k = 0; k < 1 + x_d1 + (sh ? 2 + x_itb : 0); k++)
                xset(xb, k, 1);
            ch = 1;
        }
        if (old && sup && x_rsv) {      /* Rest des Vorrats wird frei     */
            for (k = 1 + x_d1; k < 1 + x_d0 + resv; k++)
                xset(xb, k, 0);
            ch = 1;
        }
        if (dind >= gs && dind < gs + x_bpg && dind) {
            xset(xb, dind - gs, 0);
            ch = 1;
        }
        for (i = 0; i < x_nmv; i++)
            if (x_pool + i >= gs && x_pool + i < gs + x_bpg) {
                xset(xb, x_pool + i - gs, 1);
                ch = 1;
            }
        fre = 0;
        for (k = 0; k < l1; k++)
            fre += !xbit(xb, k);
        x_gp16(g, 12, (unsigned)fre);
        if (!ch)
            continue;
        if (!old) {
            if (x_wr(bb, xb))
                return ioerr();
            continue;
        }
        if (sh) {
            if (x_jput(bb + x_m, xb) || x_rd(ib, xb) || x_jput(ib + x_m, xb))
                return noroom();
            x_gp32(g, 0, bb + x_m);
            x_gp32(g, 4, ib + x_m);
            x_gp32(g, 8, x_gd32(g, 8) + x_m);
        } else if (x_jput(bb, xb))
            return noroom();
    }

    /* Superblock */
    copy(xs2, xs, 1024);
    for (g = 0, fre = 0; g < x_g1; g++)
        fre += x_gd16(g, 12);
    grown = x_n1 - x_n0;
    wr32(xs2, umul(x_ipg, x_g1));
    wr32(xs2 + 4, x_n1);
    if (rd32(xs + 8))                   /* 5 % vorbehalten wie mke2fs     */
        wr32(xs2 + 8, rd32(xs + 8) + udiv(grown, 20));
    wr32(xs2 + 12, fre);
    wr32(xs2 + 16, rd32(xs + 16) + umul(x_ipg, x_g1 - x_g0));
    if (x_rsv) {
        wr16(xs2 + 92, compat & ~0x10);
        wr16(xs2 + 206, 0);
    }
    if (x_nmv && (compat & 4) && rd32(xs + 0x10C)) {    /* Kopie der Journal- */
        unsigned ch = 0;                                /* Zeiger             */
        x_iblock(xs2 + 0x10C, &ch, 0);
    }

    /* Kopien von Superblock und Gruppentabelle */
    for (g = 0; g < x_g1; g++) {
        if (!x_super(g))
            continue;
        b = x_gst(g);
        for (k = 0; k < x_d1; k++) {
            x_gdblk(k);
            if (g < x_g0 ? x_jput(b + 1 + k, xb) : x_wr(b + 1 + k, xb))
                return noroom();
        }
        if (!g)
            continue;
        zero(xb, x_bs);
        x_mksb(xb, (unsigned)g);
        if (g < x_g0 ? x_jput(b, xb) : x_wr(b, xb))
            return noroom();
    }
    x_mksb(xb, 0);
    if (j_put(3, xb + 512) || j_put(2, xb))
        return noroom();
    /* BPB des Startcodes (extboot.asm) fuehrt die Groesse nicht */
    return j_commit(boot) ? noroom() : 0;
}
