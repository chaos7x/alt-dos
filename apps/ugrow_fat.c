/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UGROW.EXE: FAT12, FAT16, FAT32 (eingebunden in task_ugrow.c)
 *
 * Mehr Cluster brauchen eine laengere FAT, und die liegt vor den Daten.
 * Der Datenbereich beginnt deshalb um k ganze Cluster spaeter (der Rest
 * geht in die FAT), die Daten bleiben liegen und heissen nur anders:
 *
 *   alter Cluster c >= 2 + k  ->  c - k          (selbe Stelle)
 *   alter Cluster c <  2 + k  ->  R + (c - 2)    (kopiert, R = erster
 *                                                 Cluster im neuen Platz)
 *
 * Umzuschreiben sind die FAT, der Startcluster in jedem Verzeichnis-
 * eintrag, das feste Stammverzeichnis (FAT12/16, rueckt mit) und in
 * EA DATA. SF die Verzeichnisnummern der langen Namen. Alles geht ins
 * Protokoll (task_ugrow.c). Reicht die vorhandene FAT, ist k = 0 und nur
 * ihr neuer Teil wird genullt.
 *
 * Grenzen: 4.084 bzw. 65.524 Cluster bei FAT12/16 - mehr geht nur nach
 * CONVERT /FS:FAT32. Fremde Startcodes, die ihre Datei ab Cluster 2
 * erwarten (MS-DOS), brauchen danach dessen SYS.
 */
#define MAXDEP  64

static unsigned f_bits, f_spc, f_sh, f_nf;
static unsigned long f_res, f_spf, f_root, f_rs, f_data, f_n, f_max;    /* alt */
static unsigned long g_res, g_spf, g_data, g_n, g_k, g_r;               /* neu */
static unsigned long g_bad;                     /* ab hier: defekt, Ende */
static unsigned char fs1[1024];         /* FAT-Sektor (FAT12: zwei)      */
static unsigned long fs1_at = 0xFFFFFFFFUL;
static unsigned char ds[512], ms[512];
static unsigned long ea_first, ea_size;
static int f_err;                       /* 1 defekt, 2 Lesen/Schreiben, 3 Platz */

static unsigned long f_get(unsigned long c)
{
    unsigned long s;
    unsigned o;
    if (f_bits == 12) {
        o = (unsigned)c + ((unsigned)c >> 1);
        s = o >> 9;
        o &= 511;
    } else if (f_bits == 16) {
        s = c >> 8;
        o = ((unsigned)c & 255) * 2;
    } else {
        s = c >> 7;
        o = ((unsigned)c & 127) * 4;
    }
    if (s != fs1_at) {
        fs1_at = 0xFFFFFFFFUL;
        if (rd_secs(f_res + s, fs1, f_bits == 12 && s + 1 < f_spf ? 2 : 1)) {
            f_err = 2;
            return 0;
        }
        fs1_at = s;
    }
    if (f_bits == 12) {
        unsigned v = rd16(fs1 + o);
        return (c & 1) ? v >> 4 : v & 0xFFF;
    }
    return f_bits == 16 ? rd16(fs1 + o) : rd32(fs1 + o);
}

static int f_valid(unsigned long c) { return c >= 2 && c <= f_max; }
static unsigned long f_new(unsigned long c)
{
    return c < 2 + g_k ? g_r + (c - 2) : c - g_k;
}
static unsigned long f_lba(unsigned long c) { return f_data + shl(c - 2, f_sh); }
static unsigned long f_nlba(unsigned long c) { return g_data + shl(c - 2, f_sh); }

/* Inhalt eines neuen FAT-Eintrags */
static unsigned long f_entry(unsigned long c)
{
    unsigned long v, o, hi;
    if (c < 2)
        return f_get(c);
    if (c > g_n + 1)
        return 0;
    if (c < g_r)
        o = c + g_k;
    else if (c < g_r + g_k)
        o = c - g_r + 2;
    else
        return 0;
    v = f_get(o);
    hi = 0;
    if (f_bits == 32) {
        hi = v & 0xF0000000UL;
        v &= 0x0FFFFFFFUL;
    }
    if (!v || v >= g_bad)
        return v | hi;
    if (!f_valid(v)) {
        f_err = 1;
        return 0;
    }
    return f_new(v) | hi;
}

/* geaenderten Sektor s des alten Clusters c ablegen: verlegte Cluster
   gleich an der neuen Stelle, die uebrigen ins Protokoll */
static int f_put(unsigned long c, unsigned s, const unsigned char *b)
{
    int r = c < 2 + g_k ? wr_secs(f_nlba(f_new(c)) + s, b, 1)
                        : j_put(f_lba(c) + s, b);
    if (r)
        f_err = 2;
    return r;
}

/* ein Verzeichnissektor: Startcluster umrechnen (ds -> ms) -> 1 geaendert;
   *fin = Ende erreicht */
static int f_dsec(int isroot, int *fin)
{
    unsigned o, k;
    unsigned long c;
    unsigned char *e;
    int ch = 0;
    static const char ean[] = "EA DATA SF ";
    copy(ms, ds, 512);
    for (o = 0; o < 512; o += 32) {
        e = ds + o;
        if (!e[0]) {
            *fin = 1;
            break;
        }
        if (e[11] == 0x0F)
            continue;
        c = rd16(e + 26);
        if (f_bits == 32)               /* sonst steht dort das EA-Handle */
            c |= (unsigned long)rd16(e + 20) << 16;
        if (isroot && e[0] != 0xE5 && !(e[11] & 0x18)) {
            for (k = 0; k < 11 && e[k] == (unsigned char)ean[k]; k++)
                ;
            if (k == 11) {
                ea_first = c;
                ea_size = rd32(e + 28);
            }
        }
        if (!c)
            continue;
        if (!f_valid(c)) {
            if (e[0] != 0xE5 && !(e[11] & 0x08))
                f_err = 1;
            continue;
        }
        c = f_new(c);
        wr16(ms + o + 26, (unsigned)c);
        if (f_bits == 32)
            wr16(ms + o + 20, (unsigned)(c >> 16));
        ch = 1;
    }
    return ch;
}

static struct { unsigned long c; unsigned s, o; } fst[MAXDEP];

/* Verzeichnis ab Cluster c ganz umrechnen */
static void f_dir(unsigned long c, int isroot)
{
    unsigned long n = 0;
    unsigned s;
    int fin = 0;
    while (f_valid(c) && !f_err && !fin) {
        if (++n > f_n) {
            f_err = 1;
            return;
        }
        for (s = 0; s < f_spc && !fin && !f_err; s++) {
            if (rd_secs(f_lba(c) + s, ds, 1)) {
                f_err = 2;
                return;
            }
            if (f_dsec(isroot, &fin) && !f_err)
                f_put(c, s, ms);
        }
        c = f_get(c);
        if (f_bits == 32)
            c &= 0x0FFFFFFFUL;
    }
}

/* Unterverzeichnisse ab Stapelplatz 0; c = 0: festes Stammverzeichnis */
static void f_tree(void)
{
    int d = 0, load = 1;
    unsigned long c;
    unsigned char *e;
    while (d >= 0 && !f_err) {
        if (fst[d].o >= 512) {
            fst[d].o = 0;
            load = 1;
            if (++fst[d].s >= (fst[d].c ? f_spc : (unsigned)f_rs)) {
                fst[d].s = 0;
                if (!fst[d].c) {
                    d--;
                    continue;
                }
                fst[d].c = f_get(fst[d].c);
                if (f_bits == 32)
                    fst[d].c &= 0x0FFFFFFFUL;
                if (!f_valid(fst[d].c)) {
                    d--;
                    continue;
                }
            }
        }
        if (load) {
            if (rd_secs((fst[d].c ? f_lba(fst[d].c) : f_root) + fst[d].s, ds, 1)) {
                f_err = 2;
                return;
            }
            load = 0;
        }
        e = ds + fst[d].o;
        if (!e[0]) {
            d--;
            load = 1;
            continue;
        }
        fst[d].o += 32;
        if (e[0] == 0xE5 || e[0] == '.' || e[11] == 0x0F || (e[11] & 0x18) != 0x10)
            continue;
        c = rd16(e + 26);
        if (f_bits == 32)
            c |= (unsigned long)rd16(e + 20) << 16;
        if (!f_valid(c) || d + 1 >= MAXDEP) {
            f_err = 1;
            return;
        }
        f_dir(c, 0);
        d++;
        fst[d].c = c;
        fst[d].s = fst[d].o = 0;
        load = 1;
    }
}

/* EA DATA. SF: Verzeichnisnummern der Saetze mit langen Namen */
static void f_ea(void)
{
    unsigned long x = ea_first, g = 0, nx = 0, n = 0, dc;
    unsigned s, o;
    int end = 0, ch;
    while (f_valid(x) && g < ea_size && !end && !f_err) {
        if (++n > f_n) {
            f_err = 1;
            return;
        }
        for (s = 0; s < f_spc && g < ea_size && !end; s++) {
            if (rd_secs(f_lba(x) + s, ds, 1)) {
                f_err = 2;
                return;
            }
            ch = 0;
            for (o = 0; o < 512; o += 32, g += 32) {
                if (g != nx || g >= ea_size)
                    continue;
                if (!ds[o + 1]) {
                    end = 1;
                    break;
                }
                nx = g + ((unsigned long)ds[o + 1] << 5);
                if (ds[o] != 'L' && ds[o] != 'W')
                    continue;
                dc = rd32(ds + o + 2);
                if (f_valid(dc)) {
                    wr32(ds + o + 2, f_new(dc));
                    ch = 1;
                }
            }
            if (ch && f_put(x, s, ds))
                return;
        }
        x = f_get(x);
        if (f_bits == 32)
            x &= 0x0FFFFFFFUL;
    }
}

/* neue FAT ins Protokoll, soweit etwas darin steht; der Rest wird genullt */
static void f_fat(void)
{
    static unsigned char nf[512];
    unsigned long s, c, v, last = g_r + g_k, used;
    unsigned i, pend = 0;
    used = f_bits == 12 ? (((last << 1) + last + 1) >> 1) : f_bits == 16 ? last << 1 : last << 2;
    used = (used + 511) >> 9;
    if (used > g_spf)
        used = g_spf;
    if (f_bits == 12) {                 /* Eintraege ueber Sektorgrenzen: */
        unsigned nib = 0;               /* bytewise zusammensetzen        */
        s = 0;
        i = 0;
        for (c = 0; s < used && !f_err; c += 2) {
            unsigned long p = f_entry(c) | (f_entry(c + 1) << 12);
            for (nib = 0; nib < 3 && s < used; nib++, p >>= 8) {
                nf[i++] = (unsigned char)p;
                if (i == 512) {
                    if (j_put(g_res + s, nf))
                        f_err = 3;
                    i = 0;
                    s++;
                }
            }
        }
    } else {
        c = 0;
        for (s = 0; s < used && !f_err; s++) {
            for (i = 0; i < 512; i += pend, c++) {
                v = f_entry(c);
                if (f_bits == 16) {
                    wr16(nf + i, (unsigned)v);
                    pend = 2;
                } else {
                    wr32(nf + i, v);
                    pend = 4;
                }
            }
            if (j_put(g_res + s, nf))
                f_err = 3;
            percent(s, used);
        }
    }
    zfrom = g_res + used;
    zcnt = g_spf - used;
}

static void limit(void)
{
    puts("Mehr kann FAT12/FAT16 mit diesen Zuordnungseinheiten nicht verwalten;\r\n"
         "gr\x94\xE1" "er geht es mit CONVERT Laufwerk: /FS:FAT32 /GROW.\r\n");
}

static int grow_fat(void)
{
    unsigned long total, lim, need, delta, nn, c, fsi, ntot;
    unsigned i, pad;
    int fat32;

    if (boot[510] != 0x55 || boot[511] != 0xAA || rd16(boot + 11) != 512 || !boot[13] ||
        !boot[16] || boot[16] > 2 || !rd16(boot + 14))
        return -1;
    f_spc = boot[13];
    f_sh = log2of(f_spc);
    f_nf = boot[16];
    f_res = rd16(boot + 14);
    f_rs = (rd16(boot + 17) + 15) >> 4;
    fat32 = !rd16(boot + 22);
    f_spf = fat32 ? rd32(boot + 36) : rd16(boot + 22);
    total = rd16(boot + 19) ? rd16(boot + 19) : rd32(boot + 32);
    f_root = f_res + (f_nf == 2 ? f_spf << 1 : f_spf);
    f_data = f_root + f_rs;
    if ((1U << f_sh) != f_spc || !f_spf || total <= f_data || total > psize)
        return -1;
    f_n = shr(total - f_data, f_sh);
    f_max = f_n + 1;
    f_bits = fat32 ? 32 : f_n < 4085 ? 12 : 16;
    g_bad = f_bits == 12 ? 0xFF7 : f_bits == 16 ? 0xFFF7UL : 0x0FFFFFF7UL;
    lim = f_bits == 12 ? 4084 : f_bits == 16 ? 65524UL : 0x0FFFFFF0UL;
    if (fat32 && (rd16(boot + 40) & 0x80))
        return fail("Nur eine der FAT-Kopien ist aktiv, das wird nicht unterst\x81tzt.");

    if (f_n >= lim || psize - total < f_spc) {
        if (psize - total >= f_spc)
            limit();
        return full();
    }

    /* neue FAT fuer die Cluster, die ohne laengere FAT passen wuerden */
    nn = shr(psize - f_data, f_sh);
    if (nn > lim)
        nn = lim;
    need = f_bits == 12 ? (((nn + 2) << 1) + nn + 2 + 1) >> 1 :
           f_bits == 16 ? (nn + 2) << 1 : 0;
    need = f_bits == 32 ? (nn + 2 + 127) >> 7 : (need + 511) >> 9;
    if (need < f_spf)
        need = f_spf;
    delta = f_nf == 2 ? (need - f_spf) << 1 : need - f_spf;
    g_k = shr(delta + f_spc - 1, f_sh);
    pad = (unsigned)(shl(g_k, f_sh) - delta);
    g_res = f_res;
    if (f_nf == 2 && (pad & 1)) {       /* nur bei 1 Sektor je Cluster    */
        g_res++;                        /* unmoeglich, sicherheitshalber  */
        pad--;
    }
    g_spf = need + (f_nf == 2 ? pad >> 1 : pad);
    g_data = f_data + shl(g_k, f_sh);
    if (g_data >= psize)
        return noroom();
    g_n = shr(psize - g_data, f_sh);
    if (g_n > lim)
        g_n = lim;
    if (g_k > f_n || g_n <= f_n)
        return noroom();
    g_r = f_max + 1 - g_k;
    ntot = psize;
    if (g_n == lim)                     /* mehr kann dieses FAT nicht     */
        ntot = g_data + shl(g_n, f_sh);
    if (say(f_bits == 12 ? "FAT12" : f_bits == 16 ? "FAT16" : "FAT32", total, ntot))
        return 0;
    if (ntot < psize)
        limit();

    dupa = g_res;
    dupn = g_spf;
    dupo = f_nf == 2 ? g_spf : 0;
    c = f_nlba(g_r + g_k);              /* Protokoll hinter dem Verlegten */
    if (c >= psize || j_begin(c))
        return noroom();

    if (g_k) {                          /* Daten aus dem FAT-Bereich      */
        puts("Verlege Daten ...\r\n");
        for (c = 2; c < 2 + g_k; c++) {
            unsigned long v = f_get(c);
            if (f_bits == 32)
                v &= 0x0FFFFFFFUL;
            if (f_err)
                return ioerr();
            if (v == g_bad)
                return fail("Fehlerhafte Sektoren am Anfang des Laufwerks - nicht m\x94glich.");
            if (v && copy_secs(f_lba(c), f_nlba(f_new(c)), f_spc))
                return ioerr();
            percent(c - 1, g_k);
        }
        puts("\r\nLese die Verzeichnisse ...\r\n");
        if (fat32) {
            fst[0].c = rd32(boot + 44);
            if (!f_valid(fst[0].c))
                return broken();
            f_dir(fst[0].c, 1);
        } else {
            int fin = 0;
            fst[0].c = 0;
            for (i = 0; i < (unsigned)f_rs && !f_err; i++) {
                if (rd_secs(f_root + i, ds, 1))
                    f_err = 2;
                if (fin)
                    copy(ms, ds, 512);
                else
                    f_dsec(1, &fin);
                if (!f_err && j_put(g_data - f_rs + i, ms))
                    f_err = 3;
            }
        }
        fst[0].s = fst[0].o = 0;
        f_tree();
        if (!f_err && ea_first)
            f_ea();
        if (!f_err)
            f_fat();
        if (f_err)
            return f_err == 1 ? broken() : f_err == 2 ? ioerr() : noroom();
    } else {                            /* FAT reicht: nur ihr Ende nullen */
        unsigned long s = f_bits == 32 ? (f_max + 1) >> 7 : (f_max + 1) >> 8;
        if (f_bits == 12) {
            f_fat();
            if (f_err)
                return f_err == 1 ? broken() : ioerr();
        } else {
            unsigned o = f_bits == 32 ? ((unsigned)(f_max + 1) & 127) * 4
                                      : ((unsigned)(f_max + 1) & 255) * 2;
            if (s < f_spf) {
                if (rd_secs(f_res + s, ds, 1))
                    return ioerr();
                zero(ds + o, 512 - o);
                if (j_put(f_res + s, ds))
                    return ioerr();
                zfrom = f_res + s + 1;
                zcnt = f_spf - s - 1;
            }
        }
    }

    copy(nboot, boot, 512);
    wr16(nboot + 14, (unsigned)g_res);
    if (ntot < 65536UL && !fat32) {
        wr16(nboot + 19, (unsigned)ntot);
        wr32(nboot + 32, 0);
    } else {
        wr16(nboot + 19, 0);
        wr32(nboot + 32, ntot);
    }
    if (fat32) {
        wr32(nboot + 36, g_spf);
        wr32(nboot + 44, f_new(rd32(boot + 44)));
        fsi = rd16(boot + 48);
        if (fsi && fsi < f_res) {
            unsigned bk = rd16(boot + 50);
            if (rd_secs(fsi, ds, 1))
                return ioerr();
            if (rd32(ds) == 0x41615252UL && rd32(ds + 484) == 0x61417272UL) {
                if (rd32(ds + 488) != 0xFFFFFFFFUL)
                    wr32(ds + 488, rd32(ds + 488) + (g_n - f_n));
                wr32(ds + 492, 0xFFFFFFFFUL);
                if (j_put(fsi, ds) || (bk && bk + fsi < f_res && j_put(bk + fsi, ds)))
                    return noroom();
            }
            if (bk && bk < f_res && j_put(bk, nboot))
                return noroom();
        }
    } else
        wr16(nboot + 22, (unsigned)g_spf);
    if (j_commit(nboot))
        return noroom();
    if (g_k && boot[3] == 'M' && boot[4] == 'S')
        puts("Startet MS-DOS oder Windows von diesem Laufwerk, dort einmal SYS ausf\x81hren.\r\n");
    return 0;
}
