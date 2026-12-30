/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXFAT.EXE - Pruefprogramm fuer exFAT (AT-DOS 6.6), gestartet von
 * CHKDSK.EXE wie UFAT/UFAT32/UHPFS:
 *
 *   UEXFAT Laufwerk: [/F] [/V] [/AUTO]
 *   UEXFAT Laufwerk: /BOOT:Datei   (Startcode EXFATBOO.BIN, nur EXFAT_RW)
 *
 * Prueft: Bootbereich (Kennung, Pruefsumme der Sektoren 0-10 gegen
 * Sektor 11, Sicherung ab Sektor 12), Belegungs-Bitmap und Gross-
 * buchstaben-Tabelle (Pruefsumme), jeden Eintragssatz im ganzen Baum
 * (SetChecksum, Laenge des Namens, NameHash ueber die Tabelle des
 * Datentraegers, gueltige Laenge, Verzeichnislaengen), jede Clusterkette
 * (im Bereich, nicht doppelt, nicht zu kurz/zu lang, fehlerhafte Cluster)
 * und am Ende die Belegungs-Bitmap gegen das, was wirklich benutzt wird.
 * Benutzte Cluster merkt sich ein Bit je Cluster in DosAllocSeg-Segmenten
 * zu 64 KB (je 524.288 Cluster).
 *
 * /F behebt: SetChecksum, NameHash, gueltige Laenge > Groesse, Kette zu
 * kurz (Groesse gekuerzt) oder zu lang (Ende gesetzt), verwaiste
 * Folgeeintraege (geloescht), Sicherung des Bootbereichs, die Bitmap
 * (verlorene Cluster frei, benutzte belegt) und loescht danach die
 * Kennung "unsauber" (VolumeFlags Bit 1). Doppelt belegte Cluster oder
 * Ketten ausserhalb des Datentraegers behebt es nicht; dann schreibt /F
 * auch keine Bitmap - was an der kaputten Kette haengt, saehe sonst frei
 * aus.
 *
 * /F nur mit EXFAT_RW=1 (build.sh -> -DEXFAT_RW) wie der Schreibteil
 * von EXFAT.IFS (Entscheidung des Nutzers, 11.12.2026, docs/EXFAT-BOOT.md);
 * sonst prueft UEXFAT nur und meldet /F als abgeschaltet.
 *
 * Eigener Code nach Microsofts exFAT-Spezifikation (2019 offengelegt).
 * ERRORLEVEL wie CHKDSK: 0 sauber, 1 Fehler behoben, 3 Fehler nicht
 * behoben oder nicht pruefbar.
 */
#include <i86.h>
#include "fapi.h"

#define NBMSEG   128                    /* 64 Mio. Cluster               */
#define MAXDEP   48                     /* Verzeichnistiefe              */
#define MAXSET   19                     /* 85h + C0h + 17 x C1h          */
#define CL_BAD   0xFFFFFFF7UL
#define UPCASE_SEGS 2                   /* 65.536 Zeichen zu 2 Byte      */

static unsigned hd, drive, verbose, autom;
#ifdef EXFAT_RW
static unsigned fix;
#else
#define fix 0                           /* /F nur mit EXFAT_RW (Patente) */
#pragma disable_message(201)            /* Zweige fuer /F fallen weg     */
#endif
static unsigned errors, warned, broken, left;
static unsigned long n, fatoff, heap, nclus, root, nused, bm_first, bm_len;
static unsigned long up_first, up_len, up_sum;
static unsigned char csh, vflags;
static unsigned useds[NBMSEG], nbm, upseg[UPCASE_SEGS], uplen;
static unsigned long nfiles, ndirs, nhidden, sfiles, sdirs, shidden;
static unsigned char boot[512], pb[512], fsb[512], db[512], es[MAXSET * 32];
static unsigned long fs_no = 0xFFFFFFFFUL, db_no = 0xFFFFFFFFUL;
static unsigned char db_dirty, db_err;  /* db_err: Verzeichnis unlesbar  */
static char args[FAPI_ARGLEN], pathbuf[300];

struct frm {                            /* offenes Verzeichnis           */
    unsigned long first, len;           /* len 0 = Kette bis zum Ende    */
    unsigned char nofat;
    unsigned long pos;                  /* naechster Eintrag             */
    unsigned long cidx, cclus;          /* Merker fuer die Kette         */
    unsigned plen;                      /* Laenge von pathbuf davor      */
};
static struct frm stk[MAXDEP];
static unsigned dep;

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
        if ((m - i - 1) % 3 == 0 && i != m - 1)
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

/* ---- Sektoren (DRV_OPEN_LBA: Stelle = Sektor) --------------------------- */
static int rd_secs(unsigned long lba, void *buf, unsigned k)
{
    static unsigned long pos;
    if (lba >= n || lba + k > n)
        return -1;
    pos = lba;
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
    if (lba >= n || lba + k > n)
        return -1;
    pos = lba;
    if (DosSeek(hd, &pos))
        return -1;
    if (DosWrite(hd, buf, k << 9) == (k << 9))
        return 0;
    wlost = 1;
    return -1;
}

static unsigned long clus_sec(unsigned long c)
{
    return heap + ((c - 2) << csh);
}

/* ---- FAT (ein Sektor Cache, /F schreibt sofort) ------------------------- */
static unsigned char *fat_ent(unsigned long c)
{
    unsigned long sec = fatoff + (c >> 7);
    if (fs_no != sec) {
        fs_no = 0xFFFFFFFFUL;
        if (rd_secs(sec, fsb, 1))
            return 0;
        fs_no = sec;
    }
    return fsb + 4 * ((unsigned)c & 127);
}

static unsigned long fat_get(unsigned long c)
{
    unsigned char *e = fat_ent(c);
    return e ? rd32(e) : CL_BAD;
}

static void fat_put(unsigned long c, unsigned long v)
{
    unsigned char *e = fat_ent(c);
    if (e) {
        wr32(e, v);
        wr_secs(fs_no, fsb, 1);
    }
}

/* ---- Bitmap "benutzt" in 64-KB-Segmenten -------------------------------- */
static unsigned char __far *bmp(unsigned long c, unsigned char *mask)
{
    unsigned long b = c - 2;
    *mask = (unsigned char)(1 << ((unsigned)b & 7));
    return (unsigned char __far *)MK_FP(useds[(unsigned)(b >> 19)], (unsigned)(b >> 3) & 0xFFFF);
}

static unsigned seg_zero(unsigned sz)
{
    unsigned k, sel = DosAllocSeg(sz);  /* 0 = 64 KB                    */
    if (FAPI_FAILED(sel) || !sel)
        return 0;
    for (k = 0; ; k++) {
        ((unsigned char __far *)MK_FP(sel, 0))[k] = 0;
        if (k == sz - 1)
            break;
    }
    return sel;
}

static int bm_alloc(void)
{
    unsigned i;
    unsigned long rest = (nclus + 7) >> 3;
    nbm = (unsigned)((nclus >> 19) + 1);
    if (nbm > NBMSEG)
        return -1;
    for (i = 0; i < nbm; i++) {
        if ((useds[i] = seg_zero(rest >= 0x10000UL ? 0 : rest ? (unsigned)rest : 16)) == 0)
            return -1;
        rest -= rest >= 0x10000UL ? 0x10000UL : rest;
    }
    return 0;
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

static void fatal(const char *msg, unsigned long v)
{
    problem();
    broken = 1;
    puts(msg);
    put_num(v, 0);
    puts("\n");
}

static void report(const char *msg)
{
    problem();
    puts(pathbuf);
    puts("\n   ");
    puts(msg);
    puts("\n");
}

/* ---- Namen (UTF-16 -> CP437 fuer die Anzeige) --------------------------- */
static const unsigned short cp437u[128] = {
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

static char to437(unsigned u)
{
    unsigned i;
    if (u >= ' ' && u < 0x80)
        return (char)u;
    for (i = 0; i < 128; i++)
        if (cp437u[i] == u)
            return (char)(0x80 + i);
    return '_';
}

/* Grossbuchstabe nach der Tabelle des Datentraegers */
static unsigned upcase(unsigned u)
{
    unsigned long i = (unsigned long)u << 1;
    if (!uplen || u >= uplen)
        return u;
    return *(unsigned short __far *)MK_FP(upseg[(unsigned)(i >> 16)], (unsigned)i);
}

/* ---- Ketten ------------------------------------------------------------- */
static unsigned long chain_have;        /* Ergebnis von walk_chain       */

/* Kette ab first (nofat: zusammenhaengend) mit need Clustern pruefen und
   als benutzt merken; chain_have = gueltige Cluster. Rueckgabe: 0 gut,
   1 zu kurz, 2 zu lang (Ende bei need gesetzt mit /F), -1 kaputt */
static int walk_chain(unsigned long first, unsigned char nofat, unsigned long need,
                      const char *what)
{
    unsigned long c = first, nx, i;
    unsigned char m, __far *p;

    chain_have = 0;
    if (!need)
        return 0;
    for (i = 0; i < need; i++) {
        if (c < 2 || c - 2 >= nclus) {
            if (i && !nofat)
                return 1;               /* (Ende vor need, s. unten)     */
            puts(pathbuf);
            puts(what);
            fatal("   Cluster ausserhalb des Datentr\x84gers: ", c);
            return -1;
        }
        p = bmp(c, &m);
        if (*p & m) {
            puts(pathbuf);
            puts(what);
            fatal("   Cluster doppelt belegt: ", c);
            return -1;
        }
        *p |= m;
        nused++;
        chain_have++;
        if (nofat) {
            c++;
            continue;
        }
        nx = fat_get(c);
        if (i + 1 == need)
            return nx != 0xFFFFFFFFUL ? 2 : 0;  /* Ende fehlt/zu lang    */
        if (nx == 0xFFFFFFFFUL || nx < 2)
            return 1;                   /* zu kurz                       */
        if (nx == CL_BAD) {
            puts(pathbuf);
            puts(what);
            fatal("   Kette f\x81hrt auf einen fehlerhaften Cluster nach ", c);
            return -1;
        }
        c = nx;
    }
    return 0;
}

/* letzter Cluster einer Kette mit k Clustern (k >= 1) */
static unsigned long chain_last(unsigned long first, unsigned long k)
{
    while (--k && first >= 2 && first < CL_BAD)
        first = fat_get(first);
    return first;
}

/* Clusterzahl zu einer 64-Bit-Laenge (hi:lo) */
static unsigned long clus_of(unsigned long lo, unsigned long hi)
{
    unsigned sh = 9 + csh;
    unsigned long q = (lo >> sh) | (hi << (32 - sh));
    return q + ((lo & ((1UL << sh) - 1)) != 0);
}

/* ---- Verzeichnisse lesen ------------------------------------------------ */
static int db_flush(void)
{
    if (!db_dirty)
        return 0;
    db_dirty = 0;
    return wr_secs(db_no, db, 1);
}

/* Eintrag idx des Verzeichnisses f -> Zeiger in db, 0 = Ende/Fehler */
static unsigned char *dent(struct frm *f, unsigned long idx)
{
    unsigned long si = idx >> 4, ci = si >> csh, c, i, sec;
    if (f->len && (idx << 5) >= f->len)
        return 0;
    if (f->nofat)
        c = f->first + ci;
    else {
        if (f->cclus && ci >= f->cidx) {
            i = f->cidx;
            c = f->cclus;
        } else {
            i = 0;
            c = f->first;
        }
        while (i < ci) {
            c = fat_get(c);
            if (c < 2 || c - 2 >= nclus)
                return 0;
            i++;
        }
        f->cidx = i;
        f->cclus = c;
    }
    if (c < 2 || c - 2 >= nclus)
        return 0;
    sec = clus_sec(c) + (si & ((1UL << csh) - 1));
    if (sec != db_no) {
        if (db_flush())
            return 0;
        db_no = 0xFFFFFFFFUL;
        if (rd_secs(sec, db, 1)) {
            db_err = 1;
            return 0;
        }
        db_no = sec;
    }
    return db + 32 * ((unsigned)idx & 15);
}

/* Satz ab Eintrag idx nach es (k Eintraege) bzw. zurueck */
static int set_io(struct frm *f, unsigned long idx, unsigned k, int wr)
{
    unsigned i, j;
    unsigned char *e;
    for (i = 0; i < k; i++) {
        e = dent(f, idx + i);
        if (!e)
            return -1;
        for (j = 0; j < 32; j++) {
            if (wr)
                e[j] = es[32 * i + j];
            else
                es[32 * i + j] = e[j];
        }
        if (wr)
            db_dirty = 1;
    }
    return wr ? db_flush() : 0;
}

static unsigned set_sum(unsigned k)
{
    unsigned i, s = 0;
    for (i = 0; i < k * 32; i++)
        if (i != 2 && i != 3)
            s = ((s & 1) ? 0x8000U : 0) + (s >> 1) + es[i];
    return s;
}

/* ---- Pfad --------------------------------------------------------------- */
static void path_set(unsigned plen, unsigned nl)
{
    unsigned i, p = plen;
    for (i = 0; i < nl && p < 290; i++)
        pathbuf[p++] = to437(rd16(es + 64 + 32 * (i / 15) + 2 + 2 * (i % 15)));
    pathbuf[p] = 0;
}

/* ---- Eintragssaetze pruefen --------------------------------------------- */
static void push_dir(unsigned long first, unsigned char nofat, unsigned long len, unsigned plen)
{
    struct frm *f;
    if (dep >= MAXDEP) {
        report("Verzeichnisse zu tief verschachtelt - darunter nicht gepr\x81" "ft");
        left = 1;
        return;
    }
    f = &stk[dep++];
    f->first = first;
    f->nofat = nofat;
    f->len = len;
    f->pos = 0;
    f->cidx = f->cclus = 0;
    f->plen = plen;
}

static void file_set(struct frm *f, unsigned long idx, unsigned sc)
{
    unsigned k = sc + 1, nl, i, h, c, chg = 0, attr;
    unsigned long first, size, valid, sizeh, validh, need, plen;
    unsigned char nofat, *s = es + 32;
    int r;

    if (set_io(f, idx, k, 0)) {
        report("Eintrag nicht lesbar");
        left = 1;
        return;
    }
    nl = s[3];
    plen = 0;
    while (pathbuf[plen])
        plen++;
    path_set((unsigned)plen, nl);
    if (s[0] != 0xC0 || !nl || (nl + 14) / 15 > sc - 1) {
        report("Eintragssatz besch\x84" "digt (Strom-/Namenseintr\x84ge passen nicht) - "
               "nicht ver\x84ndert");
        left = 1;
        pathbuf[(unsigned)plen] = 0;
        return;
    }
    for (i = 2; i < k; i++)             /* Namen, danach Hersteller (E0h+) */
        if (i < 2 + (nl + 14) / 15 ? es[32 * i] != 0xC1 : (es[32 * i] & 0xE0) != 0xE0) {
            report("Namenseintrag fehlt - nicht ver\x84ndert");
            left = 1;
            pathbuf[(unsigned)plen] = 0;
            return;
        }
    attr = rd16(es + 4);
    nofat = (unsigned char)((s[1] >> 1) & 1);
    valid = rd32(s + 8);
    validh = rd32(s + 12);
    first = rd32(s + 20);
    size = rd32(s + 24);
    sizeh = rd32(s + 28);
    if (verbose) {
        puts(pathbuf);
        puts("\n");
    }
    /* NameHash */
    if (uplen) {
        for (h = 0, i = 0; i < nl; i++) {
            c = upcase(rd16(es + 64 + 32 * (i / 15) + 2 + 2 * (i % 15)));
            h = ((h & 1) ? 0x8000U : 0) + (h >> 1) + (c & 0xFF);
            h = ((h & 1) ? 0x8000U : 0) + (h >> 1) + (c >> 8);
        }
        if (h != rd16(s + 4)) {
            report("Pr\x81" "fwert des Namens (NameHash) falsch");
            wr16(s + 4, h);
            chg = 1;
        }
    }
    /* Laengen */
    if (validh > sizeh || (validh == sizeh && valid > size)) {
        report("G\x81ltige L\x84nge gr\x94\xE1" "er als die Datei");
        wr32(s + 8, size);
        wr32(s + 12, sizeh);
        valid = size;
        validh = sizeh;
        chg = 1;
    }
    if (!first && (size || sizeh)) {
        report("Datei ohne Cluster, aber mit L\x84nge - auf 0 gek\x81rzt");
        wr32(s + 8, 0);
        wr32(s + 12, 0);
        wr32(s + 24, 0);
        wr32(s + 28, 0);
        size = sizeh = 0;
        chg = 1;
    }
    if ((attr & 0x10) && (size || sizeh) &&
        ((size & ((512UL << csh) - 1)) || valid != size || validh != sizeh)) {
        report("Verzeichnisl\x84nge passt nicht zur Clustergr\x94\xE1" "e");
        left = 1;
    }
    need = first ? clus_of(size, sizeh) : 0;
    r = walk_chain(first, nofat, need, "");
    if (r < 0) {
        pathbuf[(unsigned)plen] = 0;
        return;
    }
    if (r == 1) {                       /* zu kurz: Laenge kuerzen       */
        report("Kette k\x81rzer als die Datei - L\x84nge gek\x81rzt");
        if (fix && chain_have && !nofat)
            fat_put(chain_last(first, chain_have), 0xFFFFFFFFUL);
        size = chain_have << (9 + csh);
        sizeh = chain_have >> (23 - csh);
        wr32(s + 24, size);
        wr32(s + 28, sizeh);
        if (validh > sizeh || (validh == sizeh && valid > size)) {
            wr32(s + 8, size);
            wr32(s + 12, sizeh);
        }
        chg = 1;
    } else if (r == 2) {                /* zu lang: Ende setzen          */
        report("Kette l\x84nger als die Datei oder ohne Ende - Ende gesetzt");
        if (fix)
            fat_put(chain_last(first, need), 0xFFFFFFFFUL);
    }
    if (chg) {
        wr16(es + 2, set_sum(k));
        if (fix && set_io(f, idx, k, 1))
            left = 1;
    } else if (rd16(es + 2) != set_sum(k)) {
        report("Pr\x81" "fsumme des Eintragssatzes (SetChecksum) falsch");
        wr16(es + 2, set_sum(k));
        if (fix && set_io(f, idx, k, 1))
            left = 1;
    }
    if (attr & 0x10) {
        ndirs++;
        sdirs += chain_have << csh;
        if (first) {
            i = 0;
            while (pathbuf[i])
                i++;
            if (i < 290) {
                pathbuf[i++] = '\\';
                pathbuf[i] = 0;
            }
            push_dir(first, nofat, size, i);
            return;                     /* Pfad bleibt fuer das Kind     */
        }
    } else if (attr & 0x06) {
        nhidden++;
        shidden += chain_have << csh;
    } else {
        nfiles++;
        sfiles += chain_have << csh;
    }
    pathbuf[(unsigned)plen] = 0;
}

/* Systemeintraege im Stamm: Bitmap (81h), Tabelle (82h) */
static void sys_entry(unsigned char *e)
{
    unsigned long first = rd32(e + 20), len = rd32(e + 24);
    unsigned long need = clus_of(len, rd32(e + 28));
    if (e[0] == 0x81) {
        if (bm_first)
            return;                     /* zweite Bitmap (TexFAT): nein  */
        bm_first = first;
        bm_len = len;
        walk_chain(first, 0, need, "(Belegungs-Bitmap)\n");
    } else {
        up_first = first;
        up_len = len;
        up_sum = rd32(e + 4);
        walk_chain(first, 0, need, "(Gro\xE1" "buchstaben-Tabelle)\n");
    }
}

static void walk_all(void)
{
    struct frm *f;
    unsigned char *e;
    unsigned sc;
    unsigned long idx;

    pathbuf[0] = (char)('A' + drive);
    pathbuf[1] = ':';
    pathbuf[2] = '\\';
    pathbuf[3] = 0;
    dep = 0;
    push_dir(root, 0, 0, 3);
    while (dep && !broken) {
        f = &stk[dep - 1];
        pathbuf[f->plen] = 0;
        db_err = 0;
        e = dent(f, f->pos);
        if (!e && db_err) {
            report("Verzeichnis nicht lesbar");
            left = 1;
        }
        if (!e || e[0] == 0) {
            dep--;
            continue;
        }
        idx = f->pos++;
        if (!(e[0] & 0x80))
            continue;                   /* geloescht                     */
        if (dep == 1 && (e[0] == 0x81 || e[0] == 0x82))
            continue;                   /* schon in do_check gemerkt     */
        if (e[0] == 0x83 || e[0] == 0xA0 || e[0] == 0xA1 || e[0] == 0xA2) {
            f->pos += e[0] == 0x83 ? 0 : e[1];  /* Bezeichnung, GUID ... */
            continue;
        }
        if (e[0] == 0xC0 || e[0] == 0xC1) {     /* Folgeeintrag allein    */
            report("verwaister Folgeeintrag - gel\x94scht");
            if (fix) {
                e[0] &= 0x7F;
                db_dirty = 1;
                db_flush();
            }
            continue;
        }
        if (e[0] != 0x85) {
            report("unbekannter Eintrag - \x81" "bergangen");
            continue;
        }
        sc = e[1];
        if (sc < 2 || sc >= MAXSET) {
            report("Eintragssatz mit falscher L\x84nge - \x81" "bergangen");
            left = 1;
            continue;
        }
        f->pos += sc;
        file_set(f, idx, sc);
        f = &stk[dep - 1];
    }
}

/* Stamm: ganze Kette als benutzt merken */
static void root_chain(void)
{
    unsigned long c = root, i = 0;
    unsigned char m, __far *p;
    while (c >= 2 && c - 2 < nclus && i++ < nclus) {
        p = bmp(c, &m);
        if (*p & m) {
            fatal("Stammverzeichnis: Cluster doppelt belegt: ", c);
            return;
        }
        *p |= m;
        nused++;
        c = fat_get(c);
    }
}

/* ---- Gross-Tabelle laden ------------------------------------------------ */
static void load_upcase(void)
{
    unsigned long need = clus_of(up_len, 0), ci, c, sum = 0, done = 0;
    unsigned s, j, w, run = 0, pend = 0;
    unsigned long u = 0;
    unsigned short __far *t;

    uplen = 0;
    if (!up_first || up_len < 2 || up_len > 0x20000UL)
        return;
    for (s = 0; s < UPCASE_SEGS; s++)
        if (!upseg[s] && (FAPI_FAILED(upseg[s] = DosAllocSeg(0)) || !upseg[s])) {
            upseg[s] = 0;
            puts("Zu wenig Speicher f\x81r die Gro\xE1" "buchstaben-Tabelle - NameHash nicht gepr\x81" "ft.\n");
            return;
        }
    c = up_first;
    for (ci = 0; ci < need && done < up_len; ci++) {
        for (s = 0; s < (1u << csh) && done < up_len; s++) {
            if (rd_secs(clus_sec(c) + s, pb, 1))
                return;
            for (j = 0; j < 512 && done < up_len; j++, done++) {
                sum = ((sum & 1) ? 0x80000000UL : 0) + (sum >> 1) + pb[j];
                if (!(j & 1))
                    continue;
                w = pb[j - 1] | ((unsigned)pb[j] << 8);
                if (pend) {             /* Zahl nach FFFFh: gleich lassen */
                    for (run = w; run-- && u < 0x10000UL; u++) {
                        t = MK_FP(upseg[(unsigned)(u >> 15)], (unsigned)(u << 1));
                        *t = (unsigned short)u;
                    }
                    pend = 0;
                } else if (w == 0xFFFF)
                    pend = 1;
                else if (u < 0x10000UL) {
                    t = MK_FP(upseg[(unsigned)(u >> 15)], (unsigned)(u << 1));
                    *t = (unsigned short)w;
                    u++;
                }
            }
        }
        c = fat_get(c);
    }
    for (; u < 0x10000UL; u++) {        /* Rest: gleich                  */
        t = MK_FP(upseg[(unsigned)(u >> 15)], (unsigned)(u << 1));
        *t = (unsigned short)u;
    }
    if (sum != up_sum) {
        problem();
        puts("Pr\x81" "fsumme der Gro\xE1" "buchstaben-Tabelle falsch - NameHash nicht gepr\x81" "ft.\n");
        left = 1;
        return;
    }
    uplen = 0xFFFF;
}

/* ---- Bitmap vergleichen ------------------------------------------------- */
static void check_bitmap(void)
{
    unsigned long si, nsec = (nclus + 4095) >> 12, c, b, lost = 0, miss = 0, cl;
    unsigned i, chg, hold = left;       /* nicht alles gesehen: Verlorenes
                                           koennte benutzt sein          */
    unsigned char m, __far *p;

    if (!bm_first) {
        problem();
        puts("Belegungs-Bitmap fehlt.\n");
        left = 1;
        return;
    }
    cl = bm_first;
    for (si = 0, b = 0; si < nsec; si++) {
        if (si && !(si & ((1UL << csh) - 1)))
            cl = fat_get(cl);
        if (cl < 2 || cl - 2 >= nclus ||
            rd_secs(clus_sec(cl) + (si & ((1UL << csh) - 1)), pb, 1)) {
            problem();
            puts("Belegungs-Bitmap nicht lesbar.\n");
            left = 1;
            return;
        }
        chg = 0;
        for (i = 0; i < 4096 && b < nclus; i++, b++) {
            c = b + 2;
            p = bmp(c, &m);
            if (((pb[i >> 3] >> (i & 7)) & 1) != ((*p & m) != 0)) {
                if (*p & m)
                    miss++;
                else {
                    lost++;
                    if (hold)
                        continue;
                }
                pb[i >> 3] ^= (unsigned char)(1 << (i & 7));
                chg = 1;
            }
        }
        if (chg && fix && !broken &&
            wr_secs(clus_sec(cl) + (si & ((1UL << csh) - 1)), pb, 1))
            left = 1;
    }
    if (lost) {
        problem();
        put_num(lost, 0);
        puts(" verlorene Cluster");
        puts(fix && !broken && !hold ? " freigegeben.\n" : " gefunden.\n");
    }
    if (miss) {
        problem();
        put_num(miss, 0);
        puts(" benutzte Cluster sind in der Bitmap frei");
        puts(fix && !broken ? " - jetzt belegt.\n" : ".\n");
    }
}

/* ---- Bootbereich -------------------------------------------------------- */
static unsigned long boot_sum(unsigned long base, int *bad)
{
    unsigned long sum = 0;
    unsigned s, j;
    *bad = 0;
    for (s = 0; s < 11; s++) {
        if (rd_secs(base + s, pb, 1)) {
            *bad = 1;
            return 0;
        }
        for (j = 0; j < 512; j++) {
            if (!s && (j == 106 || j == 107 || j == 112))
                continue;
            sum = ((sum & 1) ? 0x80000000UL : 0) + (sum >> 1) + pb[j];
        }
    }
    if (rd_secs(base + 11, pb, 1)) {
        *bad = 1;
        return 0;
    }
    for (j = 0; j < 512; j += 4)
        if (rd32(pb + j) != sum)
            *bad = 1;
    return sum;
}

static int check_boot(void)
{
    int bm, bb;
    unsigned s, j, diff = 0;

    boot_sum(0, &bm);
    boot_sum(12, &bb);
    if (bm) {
        problem();
        puts("Pr\x81" "fsumme des Bootbereichs falsch");
        if (bb) {
            puts(", Sicherung auch - nicht ver\x84ndert.\n");
            left = 1;
            return 0;
        }
        puts(fix ? " - aus der Sicherung (Sektor 12) hergestellt.\n" : ".\n");
        if (fix)
            for (s = 0; s < 12; s++)
                if (rd_secs(12 + s, pb, 1) || wr_secs(s, pb, 1))
                    left = 1;
        return 1;                       /* Bootsektor neu lesen          */
    }
    if (bb)
        diff = 1;
    else
        for (s = 0; s < 12 && !diff; s++) {
            if (rd_secs(s, pb, 1) || rd_secs(12 + s, fsb, 1)) {
                diff = 1;
                break;
            }
            for (j = 0; j < 512; j++)
                if (pb[j] != fsb[j] && !(s == 0 && (j == 106 || j == 107 || j == 112)))
                    diff = 1;
        }
    fs_no = 0xFFFFFFFFUL;
    if (diff) {
        problem();
        puts("Sicherung des Bootbereichs weicht ab");
        puts(fix ? " - neu geschrieben.\n" : ".\n");
        if (fix)
            for (s = 0; s < 12; s++)
                if (rd_secs(s, pb, 1) || wr_secs(12 + s, pb, 1))
                    left = 1;
    }
    return 0;
}

#ifdef EXFAT_RW
/* ---- Startcode schreiben (SYS, FORMAT /S; 17.12.2026) -------------------
 * Datei = EXFATBOO.BIN (boot/exfatboot.asm): Sektor 0 und die erweiterten
 * Startsektoren 1-8. Aus Sektor 0 kommen nur Sprung und Ladecode (Byte
 * 0-2, 120-509), die Felder des Datentraegers bleiben. Danach Pruefsumme
 * (Sektor 11) neu und der ganze Bereich als Kopie ab Sektor 12. */
static int open_vol(unsigned mode);
static int read_boot(void);

static int do_boot(const char *file)
{
    static const char sig[] = "EXFAT   ";
    unsigned fh, k, got, s;
    unsigned long sum;
    int bad;

    if (open_vol(DRV_OPEN_LOCK))
        return 3;
    if (read_boot() || boot[110] != 1) {
        puts("Kein exFAT-Datentr\x84ger mit einer FAT - kein Startcode geschrieben.\n");
        DosClose(hd);
        return 3;
    }
    fh = DosOpen(file);
    if (FAPI_FAILED(fh)) {
        puts("Startcode-Datei fehlt: ");
        puts(file);
        puts("\n");
        DosClose(hd);
        return 3;
    }
    for (s = 0; s < 9; s++) {
        got = DosRead(fh, pb, 512);
        if (got != 512)
            break;
        if (s == 0) {
            for (k = 0; k < 8 && pb[3 + k] == (unsigned char)sig[k]; k++)
                ;
            if (k < 8 || pb[510] != 0x55 || pb[511] != 0xAA)
                break;
            for (k = 0; k < 3; k++)
                boot[k] = pb[k];
            for (k = 120; k < 510; k++)
                boot[k] = pb[k];
            if (wr_secs(0, boot, 1))
                break;
        } else {
            if (rd32(pb + 508) != 0xAA550000UL || wr_secs(s, pb, 1))
                break;
        }
    }
    DosClose(fh);
    if (s < 9) {
        puts("Startcode-Datei unbrauchbar oder Schreibfehler.\n");
        DosClose(hd);
        return 3;
    }
    sum = boot_sum(0, &bad);            /* bad: alte Summe passt nicht   */
    for (k = 0; k < 512; k += 4)
        wr32(pb + k, sum);
    if (wr_secs(11, pb, 1))
        s = 0;
    for (k = 0; k < 12 && s; k++)       /* Sicherung ab Sektor 12        */
        if (rd_secs(k, pb, 1) || wr_secs(12 + k, pb, 1))
            s = 0;
    boot_sum(12, &bad);
    if (!all_written())
        s = 0;
    DosClose(hd);
    if (!s || bad) {
        puts("Fehler beim Schreiben des Bootbereichs.\n");
        return 3;
    }
    puts("Startcode f\x81r exFAT geschrieben.\n");
    return 0;
}
#endif

/* ---- Zusammenfassung ---------------------------------------------------- */
static int kb_units;

static void cline(unsigned long secs, const char *t1, unsigned long cnt, const char *t2)
{
    put_num(kb_units ? secs >> 1 : secs << 9, 14);
    puts(kb_units ? " KB" : " Byte");
    puts(t1);
    if (t2) {
        put_num(cnt, 0);
        puts(t2);
    }
    puts("\n");
}

static void summary(void)
{
    unsigned long tot = nclus << csh;
    kb_units = tot >= 0x800000UL;
    puts("Datentr\x84ger mit Seriennummer ");
    put_hex4(rd16(boot + 102));
    putc('-');
    put_hex4(rd16(boot + 100));
    puts("\n\n");
    cline(tot, " Speicherplatz insgesamt (exFAT)", 0, 0);
    if (nhidden)
        cline(shidden, " in ", nhidden, " versteckten Dateien");
    cline(sdirs, " in ", ndirs, " Verzeichnissen");
    cline(sfiles, " in ", nfiles, " Benutzerdateien");
    cline((nclus - nused) << csh, " verf\x81gbar", 0, 0);
}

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
    static struct fapi_fsinfo fi;
    if (DosQFSInfo(drive, &fi) == 0 && fi.sectors)
        n = fi.sectors;
    else
        n = 0xFFFFFFFFUL;
    hd = DosOpenDrive(drive, mode | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd)) {
        puts(hd == FAPI_ERR_INUSE ? "Das Laufwerk ist gesperrt oder in Benutzung.\n" :
             hd == FAPI_ERR_WP ? "Der Datentr\x84ger ist schreibgesch\x81tzt.\n"
                               : "Laufwerk kann nicht ge\x94" "ffnet werden.\n");
        return -1;
    }
    return 0;
}

static int read_boot(void)
{
    static const char sig[] = "EXFAT   ";
    unsigned k;
    if (rd_secs(0, boot, 1))
        return -1;
    for (k = 0; k < 8; k++)
        if (boot[3 + k] != (unsigned char)sig[k])
            return -1;
    if (boot[108] != 9 || boot[109] > 16 || rd32(boot + 76))
        return -1;
    fatoff = rd32(boot + 80);
    heap = rd32(boot + 88);
    nclus = rd32(boot + 92);
    root = rd32(boot + 96);
    csh = boot[109];
    vflags = boot[106];
    if (rd32(boot + 72) < n)
        n = rd32(boot + 72);
    if (root < 2 || root - 2 >= nclus || heap + (nclus << csh) > n)
        return -1;
    return 0;
}

static int do_check(void)
{
    if (open_vol(fix ? DRV_OPEN_LOCK : DRV_OPEN_READ))
        return 3;
    if (read_boot()) {
        puts("Kein exFAT-Datentr\x84ger (Bootsektor passt nicht).\n");
        DosClose(hd);
        return 3;
    }
    if (check_boot() && read_boot()) {
        puts("Bootsektor nach dem Herstellen unbrauchbar.\n");
        DosClose(hd);
        return 3;
    }
    if (boot[110] != 1) {
        puts("Zwei FATs (TexFAT) werden nicht gepr\x81" "ft.\n");
        DosClose(hd);
        return 3;
    }
    if (bm_alloc()) {
        puts("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
        DosClose(hd);
        return 3;
    }
    if ((vflags & 2) && !autom && was_dirty())
        puts("Der Datentr\x84ger wurde nicht sauber abgemeldet.\n");
    if (vflags & 4)
        puts("Der Datentr\x84ger meldet fehlerhafte Sektoren (MediaFailure).\n");

    /* erst die Systemeintraege des Stamms (Tabelle vor den Namen) */
    {
        struct frm r;
        unsigned char *e;
        unsigned long i;
        r.first = root;
        r.nofat = 0;
        r.len = 0;
        r.cidx = r.cclus = 0;
        pathbuf[0] = 0;
        for (i = 0; i < 4096 && (e = dent(&r, i)) != 0 && e[0]; i++)
            if (e[0] == 0x81 || e[0] == 0x82)
                sys_entry(e);
    }
    if (broken) {
        puts("Grundstrukturen besch\x84" "digt - Pr\x81" "fung abgebrochen.\n");
        DosClose(hd);
        return 3;
    }
    load_upcase();
    root_chain();
    if (!broken)
        walk_all();
    if (!broken)
        check_bitmap();
    if (broken)
        puts("Schwere Fehler: die Bitmap wurde nicht ver\x84ndert.\n");
    if (fix && !broken && !left && all_written() && (vflags & 2)) {
        if (rd_secs(0, pb, 1) == 0) {
            pb[106] &= (unsigned char)~2;
            wr_secs(0, pb, 1);
        }
    }
    if (fix && !all_written())
        puts("Schreibfehler, nicht alles wurde korrigiert.\n");
    if (errors == 0)
        puts("Keine Fehler gefunden.\n");
    summary();
    DosClose(hd);
    return wlost ? 3 : errors == 0 ? 0 : (fix && !broken && !left) ? 1 : 3;
}

void main(void)
{
    char *a = args;

    drive = DosQCurDisk();
    DosGetArgs(args);
    for (;;) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if (a[1] == ':')
            drive = (unsigned)(up(a[0]) - 'A');
        else if (a[0] == '/' && (up(a[1]) == 'F' || up(a[1]) == 'R')) {
#ifdef EXFAT_RW
            fix = 1;
#else
            puts("/F ist in dieser Fassung abgeschaltet (exFAT nur lesend), "
                 "es wird nur gepr\x81" "ft.\n");
#endif
        }
        else if (a[0] == '/' && up(a[1]) == 'B' && up(a[2]) == 'O') {
#ifdef EXFAT_RW
            /* /BOOT:Datei - Startcode schreiben (SYS) */
            static char bf[FAPI_PATHLEN];
            unsigned k = 0;
            char *q = a;
            while (*q && *q != ':' && *q != ' ')
                q++;
            if (*q == ':')
                for (q++; *q && *q != ' ' && k < FAPI_PATHLEN - 1; )
                    bf[k++] = *q++;
            bf[k] = 0;
            if (!k) {
                puts("/BOOT:Datei fehlt.\n");
                DosExit(3);
            }
            DosExit(do_boot(bf));
#else
            puts("/BOOT ist in dieser Fassung abgeschaltet (exFAT nur lesend).\n");
            DosExit(3);
#endif
        }
        else if (a[0] == '/' && up(a[1]) == 'V')
            verbose = 1;
        else if (a[0] == '/' && up(a[1]) == 'A')
            autom = 1;
        while (*a && *a != ' ')
            a++;
    }
    DosExit(do_check());
}
