/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHPFS.EXE - Pruefprogramm und FORMAT fuer HPFS (AT-DOS 6.6), gestartet
 * von CHKDSK.EXE bzw. FORMAT.EXE wie UFAT/UFAT32:
 *
 *   UHPFS Laufwerk: [/F] [/V] [/AUTO] [/LAST]  (/LAST: letzten, von FORMAT
 *             belegten Sektor freigeben, vor UGROW)
 *   UHPFS Laufwerk: /FORMAT [/Q] [/V:Bezeichnung]
 *   UHPFS Laufwerk: /CONVERT            FAT -> HPFS (uhpfs_conv.c)
 *   UHPFS Laufwerk: /TO16 | /TO32 [/NOEA]  HPFS -> FAT (uhpfs_tofat.c)
 *
 * Pruefen: Super-/Spareblock, jeder Dnode-Baum (Magie, self, up, Wurzel-
 * Kennung, Laengen, Sortierung ohne Gross/Klein ueber die Codepage-
 * Tabelle, Schlusseintrag, Zeiger nach unten), jeder Fnode (Magie, up,
 * Name, Verzeichnis-Kennung, EAs/ACLs), Bereichsbaeume mit Anodes
 * (lueckenlos, Groesse passt) und am Ende die Bitmaps der Baender und
 * des Verzeichnisbands gegen das, was wirklich benutzt wird. Benutzte
 * Sektoren merkt sich ein Bit je Sektor in DosAllocSeg-Segmenten zu
 * 64 KB (je 524.288 Sektoren = 256 MB).
 *
 * /F behebt: Groesse im Verzeichniseintrag (nach dem Fnode), up/Name im
 * Fnode, Groesse ueber die belegten Sektoren hinaus (gekuerzt), Platz
 * hinter dem Dateiende (freigegeben; Strom weg beim Schreiben), Bitmaps
 * (verlorene Sektoren werden frei, benutzte belegt) und setzt danach die
 * Kennung "sauber" im Spareblock. Ist ein Baum zerstoert (Magie, Zeiger
 * ausserhalb, doppelt belegte Sektoren), schreibt /F keine Bitmaps - was
 * unter dem kaputten Knoten haengt, saehe sonst frei aus.
 *
 * FORMAT legt das HPFS an wie tools/mkhpfs.py (Aufbau wie OS/2 1.2:
 * Bootblock 0-15, Superblock 16, Spareblock 17, Bitmap je 8-MB-Band,
 * Verzeichnisband in der Mitte, Codepage 437), ohne /Q vorher jeden
 * Sektor lesen (Unlesbares in die Schadliste), und setzt den
 * Partitionstyp auf 07h. Eigener Code; Aufbau nachgelesen in "Inside
 * the HPFS" (MSJ 9/1989) und fs/hpfs/hpfs.h von Linux (nur gelesen).
 *
 * ERRORLEVEL wie CHKDSK: 0 sauber, 1 Fehler behoben, 3 Fehler nicht
 * behoben oder nicht pruefbar.
 *
 * Dieselbe Quelle steckt in CHKDSK, AUTOCHK und FORMAT der 7.x (FAPI32,
 * kernel7/chk/uhpfs.c); in Segmenten deshalb feste Breiten.
 */
#include <i86.h>
#include "fapi.h"
#include "gptlib.h"

/* Schaltjahr nach dem gregorianischen Kalender (2100 ist keins) */
#define SCHALT(y)  (!((y) & 3) && ((y) % 100 || !((y) % 400)))

#define BAND     0x4000UL
#define NBMSEG   256                    /* 128 Mio. Sektoren = 64 GB,
                                           mehr nimmt auch OS/2 nicht;
                                           je Task 512 LDT-Plaetze       */
#define MAXDN    32                     /* Tiefe eines Dnode-Baums       */
#define MAXAN    6                      /* Tiefe eines Bereichsbaums     */
#define NDIRSTK  8192                   /* offene Verzeichnisse (64 KB)  */
#define SB_MAGIC 0xF995E849UL
#define SP_MAGIC 0xF9911849UL
#define DN_MAGIC 0x77E40AAEUL
#define FN_MAGIC 0xF7E40AAEUL
#define AN_MAGIC 0x37E40AAEUL

static unsigned hd, drive, fix, verbose, autom, keep_open, to_fat, freelast;
static unsigned errors, warned, broken, left;
static unsigned long n, root, bmpdir, badlist, dbs, dbe, dbbmp, ndn, nb;
static unsigned useds[NBMSEG], nbm, dstk;
static unsigned ndstk;
static unsigned long nused, now, bmfree;
static unsigned long nfiles, ndirs, nhidden, sfiles, sdirs, shidden;
static unsigned char sb[512], sp[512], fb[512], pb[512], ab[MAXAN][512];
static unsigned char dn[2048], bb[2048], dbmap[2048], dnused[2048];
static unsigned long cur_dn = 0xFFFFFFFFUL;
static unsigned char upt[128];
static unsigned char prev[256];
static int prevn;
static char args[FAPI_ARGLEN], flabel[12], pathbuf[300];
static unsigned char bootcopy[62];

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
static void zero(unsigned char *p, unsigned k) { while (k--) *p++ = 0; }

/* a * b ohne 32-Bit-Hilfsroutine */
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

/* a / b ohne 32-Bit-Hilfsroutine */
static unsigned long udiv(unsigned long a, unsigned long b)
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
    return q;
}

/* jetzt in Sekunden seit 1970 (Ortszeit, wie HPFS) */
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

static int load_dn(unsigned long d)
{
    if (d == cur_dn)
        return 0;
    cur_dn = 0xFFFFFFFFUL;
    if (rd_secs(d, dn, 4))
        return -1;
    cur_dn = d;
    return 0;
}

/* ---- Bitmap "benutzt" in 64-KB-Segmenten -------------------------------- */
static unsigned char __far *bm(unsigned long s, unsigned char *mask)
{
    *mask = (unsigned char)(1 << ((unsigned)s & 7));
    return (unsigned char __far *)MK_FP(useds[(unsigned)(s >> 19)], (unsigned)(s >> 3) & 0xFFFF);
}
static int getbit(unsigned long s) { unsigned char m; return (*bm(s, &m) & m) != 0; }
static void setbit(unsigned long s) { unsigned char m, __far *p = bm(s, &m); *p |= m; }
static void clrbit(unsigned long s) { unsigned char m, __far *p = bm(s, &m); *p &= (unsigned char)~m; }

/* Sektoren zu v Byte (ohne Ueberlauf knapp unter 4 GB) */
static unsigned long secs_of(unsigned long v) { return (v >> 9) + ((v & 511) != 0); }

/* Segment i einer Bitmap: so gross, wie die Baender des Laufwerks
   brauchen (2 KB je Band zu 16.384 Sektoren), hoechstens 64 KB - mit
   2 MB RAM fehlten beim Umwandeln von C: sonst 96 KB (63-MB-Platte:
   16 statt 64 KB je Bitmap); 0 = Fehler */
static unsigned bm_seg(unsigned i)
{
    unsigned long left = (((n + BAND - 1) >> 14) << 11) - ((unsigned long)i << 16);
    unsigned sz = left >= 0x10000UL ? 0 : left ? (unsigned)left : 16, k, sel;
    sel = DosAllocSeg(sz);              /* 0 = 64 KB                    */
    if (FAPI_FAILED(sel) || !sel)
        return 0;
#ifndef FAPI32                          /* 7.x: ist schon genullt        */
    k = 0;                              /* sz ist gerade, 0 = 64 KB      */
    do {
        *(unsigned __far *)MK_FP(sel, k) = 0;
        k += 2;
    } while (k != sz);
#endif
    return sel;
}

static int bm_alloc(void)
{
    unsigned i;
    nbm = (unsigned)((n >> 19) + 1);
    if (nbm > NBMSEG)
        return -1;
    for (i = 0; i < nbm; i++)
        if ((useds[i] = bm_seg(i)) == 0)
            return -1;
    return 0;
}

/* "benutzt" des Bands b: 2 KB, liegen immer in einem Segment */
static unsigned char __far *bm_band(unsigned long b)
{
    return (unsigned char __far *)MK_FP(useds[(unsigned)(b >> 5)], ((unsigned)b & 31) << 11);
}

/* Bitmap des Bands b (1 = frei) nach bb; hinter dem Ende (n) belegt */
static void band_free(unsigned long b)
{
    unsigned char __far *u = bm_band(b);
    unsigned long left = n - (b << 14);
    unsigned i;
    for (i = 0; i < 2048; i++)
        bb[i] = (unsigned char)~u[i];
    if (left < BAND)
        for (i = (unsigned)left; i < (unsigned)BAND; i++)
            bb[i >> 3] &= (unsigned char)~(1 << (i & 7));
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

/* Pfad eines Verzeichnisses ueber die up-Kette der Fnodes (Namen dort
   hoechstens 15 Zeichen - laengere enden mit "..") */
static void make_path(unsigned long fno)
{
    static unsigned long chain[40];
    unsigned k = 0, i, j, p = 3;
    while (fno != root && k < 40) {
        chain[k++] = fno;
        if (rd_secs(fno, pb, 1) || rd32(pb) != FN_MAGIC)
            break;
        fno = rd32(pb + 28);
    }
    pathbuf[0] = (char)('A' + drive);
    pathbuf[1] = ':';
    pathbuf[2] = '\\';
    while (k--) {
        if (rd_secs(chain[k], pb, 1))
            break;
        for (i = 0, j = pb[12] > 15 ? 15 : pb[12]; i < j && p < 280; i++)
            pathbuf[p++] = (char)pb[13 + i];
        if (pb[12] > 15) {
            pathbuf[p++] = '.';
            pathbuf[p++] = '.';
        }
        if (p < 290)
            pathbuf[p++] = '\\';
    }
    pathbuf[p] = 0;
}

static void put_name(const unsigned char *nm, unsigned k)
{
    static char b[256];
    unsigned i;
    for (i = 0; i < k; i++)
        b[i] = (char)nm[i];
    b[i] = 0;
    puts(b);
}

/* Meldung zu einem Eintrag (Verzeichnis-Fnode + Name) */
static void report(unsigned long dfn, const unsigned char *nm, unsigned nl, const char *msg)
{
    problem();
    make_path(dfn);
    puts(pathbuf);
    if (nm)
        put_name(nm, nl);
    puts("\n   ");
    puts(msg);
    puts("\n");
}

static void report_n(unsigned long dfn, const char *msg, unsigned long v)
{
    problem();
    make_path(dfn);
    puts(pathbuf);
    puts("\n   ");
    puts(msg);
    put_num(v, 0);
    puts("\n");
}

static void fatal(const char *msg, unsigned long v)
{
    problem();
    broken = 1;
    puts(msg);
    put_num(v, 0);
    puts("\n");
}

/* cnt Sektoren ab s als benutzt merken -> 0, -1 wenn ausserhalb/doppelt */
static int use(unsigned long s, unsigned long cnt)
{
    unsigned char m, __far *p;
    while (cnt) {
        if (!((unsigned)s & 7) && cnt >= 8 && s < n && n - s >= 8) {
            p = bm(s, &m);              /* acht auf einmal               */
            if (!*p) {
                *p = 0xFF;
                nused += 8;
                s += 8;
                cnt -= 8;
                continue;
            }
        }
        cnt--;
        if (s >= n) {
            fatal("Verweis hinter das Ende des Datentr\x84gers: Sektor ", s);
            return -1;
        }
        if (getbit(s)) {
            fatal("Sektor doppelt benutzt: ", s);
            return -1;
        }
        setbit(s);
        nused++;
        s++;
    }
    return 0;
}

/* ---- Pruefsumme eines Codepage-Eintrags (Verzeichnis +20, Daten +8) ----
   136 Byte: Land, Codepage, 0, Tabelle, 0. Dasselbe Verfahren wie bei den
   Pruefsummen im Spareblock; ermittelt am Verhalten von NT 3.51. */
#define CP_ENT 136

static unsigned long cp_sum(const unsigned char *p)
{
    unsigned long c = 0;
    unsigned i;

    for (i = 0; i < CP_ENT; i++) {
        c += p[i];
        c = (c << 7) | (c >> 25);
    }
    return c;
}

/* ---- Namen vergleichen (Codepage-Tabelle aus dem Spareblock) ----------- */
static unsigned upc(unsigned char c)
{
    if (c < 128 || c == 255)
        return (c >= 'a' && c <= 'z') ? c - 32 : c;
    return upt[c - 128];
}

static int cmp_key(const unsigned char *a, unsigned an, const unsigned char *b, unsigned bn)
{
    unsigned i, x, y;
    for (i = 0; i < an && i < bn; i++) {
        x = upc(a[i]);
        y = upc(b[i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    return an == bn ? 0 : an < bn ? -1 : 1;
}

/* ---- Bereichsbaeume (Fnode, Anodes) ------------------------------------ */
static unsigned long bt_pos;
static int bt_bad;

/* B+-Baum im Puffer b (Kopf bei ho, Eintraege bei eo) */
static void btree(unsigned char *b, unsigned ho, unsigned eo, unsigned lcap, unsigned icap,
                  unsigned long me, unsigned depth, unsigned long dfn,
                  const unsigned char *nm, unsigned nl)
{
    unsigned fl = b[ho], nfree = b[ho + 4], nu = b[ho + 5], ff = rd16(b + ho + 6), i;
    unsigned long fsn, a, ln, dk;
    unsigned char *c;

    if (fl & 0x80) {
        if (nfree + nu != icap || ff != 8 + 8 * nu || nu > icap) {
            report(dfn, nm, nl, "Innerer Knoten des Bereichsbaums besch\x84" "digt.");
            left = 1;
            if (nu > icap)
                return;
        }
        if (depth >= MAXAN) {
            report(dfn, nm, nl, "Bereichsbaum zu tief.");
            broken = 1;
            return;
        }
        for (i = 0; i < nu; i++) {
            fsn = rd32(b + eo + 8 * i);
            a = rd32(b + eo + 8 * i + 4);
            if (i == nu - 1 && fsn != 0xFFFFFFFFUL) {
                report(dfn, nm, nl, "Letzter Eintrag eines inneren Knotens falsch.");
                left = 1;
            }
            if (use(a, 1)) {
                bt_bad = 1;
                return;
            }
            c = ab[depth];
            if (rd_secs(a, c, 1) || rd32(c) != AN_MAGIC || rd32(c + 4) != a || rd32(c + 8) != me) {
                report(dfn, nm, nl, "Anode besch\x84" "digt.");
                broken = 1;
                bt_bad = 1;
                return;
            }
            btree(c, 12, 20, 40, 60, a, depth + 1, dfn, nm, nl);
            if (bt_bad)
                return;
            if (fsn != 0xFFFFFFFFUL && bt_pos != fsn) {
                report(dfn, nm, nl, "Anode endet an der falschen Stelle.");
                left = 1;
            }
        }
    } else {
        if (nfree + nu != lcap || ff != 8 + 12 * nu || nu > lcap) {
            report(dfn, nm, nl, "Blatt des Bereichsbaums besch\x84" "digt.");
            left = 1;
            if (nu > lcap)
                return;
        }
        for (i = 0; i < nu; i++) {
            fsn = rd32(b + eo + 12 * i);
            ln = rd32(b + eo + 12 * i + 4);
            dk = rd32(b + eo + 12 * i + 8);
            if (fsn != bt_pos || !ln) {
                report(dfn, nm, nl, "Bereiche nicht l\x81" "ckenlos.");
                left = 1;
            }
            if (use(dk, ln)) {
                bt_bad = 1;
                return;
            }
            bt_pos = fsn + ln;
        }
    }
}

/* Baum im Puffer b (wie btree) hinter Sektor need der Datei abschneiden:
   Bereiche und Anodes dahinter werden frei; all = ganzer Teilbaum weg */
static void unuse(unsigned long s, unsigned long cnt)
{
    for (; cnt--; s++) {
        clrbit(s);
        nused--;
    }
}

static int bt_trim(unsigned char *b, unsigned ho, unsigned eo, unsigned lcap, unsigned icap,
                   unsigned depth, unsigned long need, int all)
{
    unsigned nu = b[ho + 5], i;
    unsigned long a, f, ln;
    unsigned char *c;
    int gone;

    if (b[ho] & 0x80) {
        for (i = nu; i-- > 0; ) {
            a = rd32(b + eo + 8 * i + 4);
            gone = all || (i && rd32(b + eo + 8 * (i - 1)) >= need);
            c = ab[depth];
            if (depth >= MAXAN || rd_secs(a, c, 1) || rd32(c) != AN_MAGIC ||
                bt_trim(c, 12, 20, 40, 60, depth + 1, need, gone) ||
                (!gone && wr_secs(a, c, 1)))
                return -1;
            if (!gone)
                break;                  /* davor bleibt alles            */
            unuse(a, 1);
            wr32(b + eo + 8 * i, 0);
            wr32(b + eo + 8 * i + 4, 0);
            nu = i;
        }
        if (nu) {
            wr32(b + eo + 8 * (nu - 1), 0xFFFFFFFFUL);
            b[ho + 4] = (unsigned char)(icap - nu);
            b[ho + 5] = (unsigned char)nu;
            wr16(b + ho + 6, 8 + 8 * nu);
            return 0;
        }
        b[ho] &= 0x7F;                  /* nichts mehr da: leeres Blatt  */
    } else
        for (i = nu; i-- > 0; ) {
            f = rd32(b + eo + 12 * i);
            ln = rd32(b + eo + 12 * i + 4);
            a = rd32(b + eo + 12 * i + 8);
            if (!all && f < need) {
                if (f + ln > need) {
                    unuse(a + (need - f), ln - (need - f));
                    wr32(b + eo + 12 * i + 4, need - f);
                }
                break;
            }
            unuse(a, ln);
            wr32(b + eo + 12 * i, 0);
            wr32(b + eo + 12 * i + 4, 0);
            wr32(b + eo + 12 * i + 8, 0);
            nu = i;
        }
    b[ho + 4] = (unsigned char)(lcap - nu);
    b[ho + 5] = (unsigned char)nu;
    wr16(b + ho + 6, 8 + 12 * nu);
    return 0;
}

/* EAs oder ACLs eines Fnodes: direkt (Sektoren) oder ueber einen Anode */
static void side_data(unsigned long len, unsigned long s, int anode, unsigned long dfn,
                      const unsigned char *nm, unsigned nl)
{
    unsigned char *c = ab[0];
    if (!len || !s)
        return;
    if (!anode) {
        if (use(s, (len + 511) >> 9))
            report(dfn, nm, nl, "Erweiterte Attribute zeigen ins Leere.");
        return;
    }
    if (use(s, 1) || rd_secs(s, c, 1) || rd32(c) != AN_MAGIC) {
        report(dfn, nm, nl, "Anode der erweiterten Attribute besch\x84" "digt.");
        broken = 1;
        return;
    }
    bt_pos = 0;
    bt_bad = 0;
    btree(c, 12, 20, 40, 60, s, 1, dfn, nm, nl);
}

/* Fnode fno lesen und pruefen (nach fb) -> 0; Name/up behebt /F */
static int fnode(unsigned long fno, unsigned long dfn, int isdir, const unsigned char *nm, unsigned nl)
{
    unsigned i, k, bad = 0, fl;
    if (!fno || fno >= n) {
        report(dfn, nm, nl, "Fnode au\xE1" "erhalb des Datentr\x84gers.");
        broken = 1;
        return -1;
    }
    if (use(fno, 1))
        return -1;
    if (rd_secs(fno, fb, 1) || rd32(fb) != FN_MAGIC) {
        report(dfn, nm, nl, "Fnode besch\x84" "digt (Kennung fehlt).");
        broken = 1;
        return -1;
    }
    fl = rd16(fb + 54);
    if (!(fl & 0x100) != !isdir) {
        report(dfn, nm, nl, "Verzeichnis-Kennung im Fnode falsch.");
        broken = 1;
        return -1;
    }
    if (nm) {
        k = nl > 15 ? 15 : nl;
        if (fb[12] != nl)
            bad = 1;
        for (i = 0; i < k; i++)
            if (fb[13 + i] != nm[i])
                bad = 1;
        if (rd32(fb + 28) != dfn)
            bad = 1;
        if (bad) {
            report(dfn, nm, nl, "Name oder Verweis aufs Verzeichnis im Fnode falsch.");
            if (fix) {
                fb[12] = (unsigned char)nl;
                for (i = 0; i < 15; i++)
                    fb[13 + i] = i < k ? nm[i] : 0;
                wr32(fb + 28, dfn);
                if (wr_secs(fno, fb, 1))
                    left = 1;
            } else
                left = 1;
        }
    }
    side_data(rd32(fb + 32), rd32(fb + 36), fb[42], dfn, nm, nl);
    if (rd_secs(fno, fb, 1))            /* ab[0] / pb benutzt, fb bleibt */
        return -1;
    side_data(rd32(fb + 44), rd32(fb + 48), fl & 2, dfn, nm, nl);
    if (rd_secs(fno, fb, 1))
        return -1;
    return 0;
}

/* ---- Verzeichnisse ------------------------------------------------------ */
struct frm {
    unsigned long d;
    unsigned o, cnt;
    unsigned char downs, desc, isroot;
};
static struct frm fs[MAXDN];
static unsigned nfs;

static void push_dir(unsigned long fno)
{
    if (ndstk >= NDIRSTK) {
        fatal("Zu viele Verzeichnisse auf einmal offen, Fnode ", fno);
        return;
    }
    ((unsigned long __far *)MK_FP(dstk, 0))[ndstk++] = fno;
}

/* Dnode d betreten: pruefen und als Rahmen ablegen -> 0 */
static int enter(unsigned long d, unsigned long upn, int isroot, unsigned long dfn)
{
    unsigned long i;
    unsigned ff;
    if (nfs >= MAXDN) {
        report(dfn, 0, 0, "Dnode-Baum zu tief.");
        broken = 1;
        return -1;
    }
    if (d & 3) {
        report_n(dfn, "Dnode nicht durch 4 teilbar: ", d);
        broken = 1;
        return -1;
    }
    if (d >= dbs && d <= dbe) {
        i = (d - dbs) >> 2;
        if (dnused[(unsigned)(i >> 3)] & (1 << ((unsigned)i & 7))) {
            fatal("Dnode doppelt benutzt: ", d);
            return -1;
        }
        dnused[(unsigned)(i >> 3)] |= (unsigned char)(1 << ((unsigned)i & 7));
        sdirs += 4;
    } else {
        if (use(d, 4))
            return -1;
        sdirs += 4;
    }
    if (load_dn(d) || rd32(dn) != DN_MAGIC || rd32(dn + 16) != d) {
        report_n(dfn, "Dnode besch\x84" "digt: ", d);
        broken = 1;
        return -1;
    }
    ff = rd16(dn + 4);
    if (rd32(dn + 4) < 52 || rd32(dn + 4) > 2048) {
        report_n(dfn, "Dnode mit falscher L\x84nge: ", d);
        broken = 1;
        return -1;
    }
    if (rd32(dn + 12) != upn || (dn[8] & 1) != (isroot ? 1 : 0)) {
        report_n(dfn, "Dnode mit falschem Verweis nach oben: ", d);
        if (fix) {
            wr32(dn + 12, upn);
            dn[8] = (unsigned char)((dn[8] & ~1) | (isroot ? 1 : 0));
            if (wr_secs(d, dn, 4))
                left = 1;
        } else
            left = 1;
    }
    (void)ff;
    fs[nfs].d = d;
    fs[nfs].o = 20;
    fs[nfs].cnt = 0;
    fs[nfs].downs = 0xFF;
    fs[nfs].desc = 0;
    fs[nfs].isroot = (unsigned char)isroot;
    nfs++;
    return 0;
}

/* ein Eintrag (kein ^A^A, kein Schluss) im geladenen Dnode bei o */
static void entry(unsigned long dfn, struct frm *f, unsigned o)
{
    unsigned char *e = dn + o;
    unsigned nl = e[30], at = e[3];
    unsigned long fno = rd32(e + 4), size = rd32(e + 12), fsz, need;
    unsigned was = left;
    const unsigned char *nm = e + 31;
    static unsigned char name[256];
    unsigned i;

    for (i = 0; i < nl; i++)            /* Dnode-Puffer kann wechseln    */
        name[i] = nm[i];
    nm = name;
    if (verbose) {
        make_path(dfn);
        puts(pathbuf);
        put_name(nm, nl);
        puts("\n");
    }
    if (prevn >= 0 && cmp_key(prev, prevn, nm, nl) >= 0) {
        report(dfn, nm, nl, "Eintrag steht nicht in der richtigen Reihenfolge.");
        broken = 1;                     /* Suche findet ihn nicht mehr   */
    }
    for (i = 0; i < nl; i++)
        prev[i] = nm[i];
    prevn = nl;
    if (fnode(fno, dfn, (at & 0x10) != 0, nm, nl))
        return;
    if (at & 0x10) {
        ndirs++;
        sdirs++;
        push_dir(fno);
        return;
    }
    if (at & 2) {
        nhidden++;
        shidden++;
    } else {
        nfiles++;
        sfiles++;
    }
    fsz = rd32(fb + 160);
    bt_pos = 0;
    bt_bad = 0;
    btree(fb, 56, 64, 8, 12, fno, 0, dfn, nm, nl);
    if (bt_bad)
        return;
    if (rd_secs(fno, fb, 1))
        return;
    need = secs_of(fsz);
    if (need > bt_pos) {
        report(dfn, nm, nl, "Datei ist gr\x94\xE1" "er als ihr belegter Platz - wird gek\x81rzt.");
        if (fix) {
            fsz = bt_pos << 9;
            wr32(fb + 160, fsz);
            if (wr_secs(fno, fb, 1))
                left = 1;
        } else
            left = 1;
    } else if (need < bt_pos) {
        /* Strom weg beim Schreiben: Platz schon belegt, Groesse noch alt */
        report(dfn, nm, nl, "Datei belegt mehr Platz als ihre Gr\x94\xE1" "e - der Rest wird frei.");
        if (fix && left == was && bt_trim(fb, 56, 64, 8, 12, 0, need, !need) == 0 &&
            wr_secs(fno, fb, 1) == 0)
            bt_pos = need;
        else
            left = 1;
    }
    if (at & 2)
        shidden += bt_pos;
    else
        sfiles += bt_pos;
    if (fsz != size) {
        report(dfn, nm, nl, "Gr\x94\xE1" "e im Verzeichniseintrag falsch.");
        if (fix && load_dn(f->d) == 0) {
            wr32(dn + o + 12, fsz);
            if (wr_secs(f->d, dn, 4))
                left = 1;
        } else
            left = 1;
    }
}

/* Dnode-Baum eines Verzeichnisses in Reihenfolge ablaufen */
static void walk_dir(unsigned long dfn, unsigned long droot)
{
    struct frm *f;
    unsigned o, ln, nl, fl, ff, dnn;
    unsigned char *e;

    nfs = 0;
    prevn = -1;
    if (enter(droot, dfn, 1, dfn))
        return;
    while (nfs) {
        f = &fs[nfs - 1];
        if (load_dn(f->d)) {
            report_n(dfn, "Dnode nicht lesbar: ", f->d);
            broken = 1;
            nfs--;
            continue;
        }
        ff = rd16(dn + 4);
        o = f->o;
        if (o + 32 > ff) {
            report_n(dfn, "Dnode ohne Schlusseintrag: ", f->d);
            broken = 1;
            nfs--;
            continue;
        }
        e = dn + o;
        ln = rd16(e);
        fl = e[2];
        nl = e[30];
        dnn = (fl & 4) ? 1 : 0;
        if (ln != ((31 + nl + 4 * dnn + 3) & ~3U) || o + ln > ff || !nl) {
            report_n(dfn, "Eintrag mit falscher L\x84nge im Dnode ", f->d);
            broken = 1;
            nfs--;
            continue;
        }
        if (f->downs == 0xFF)
            f->downs = (unsigned char)dnn;
        else if (f->downs != dnn) {
            report_n(dfn, "Zeiger nach unten gemischt im Dnode ", f->d);
            broken = 1;
            nfs--;
            continue;
        }
        if (dnn && !f->desc) {
            f->desc = 1;
            enter(rd32(e + ln - 4), f->d, 0, dfn);
            continue;
        }
        f->desc = 0;
        if (fl & 8) {
            if (o + ln != ff) {
                report_n(dfn, "Schlusseintrag nicht am Ende im Dnode ", f->d);
                left = 1;
            }
            if (!f->isroot && !f->cnt && !dnn) {
                report_n(dfn, "Leerer Dnode ", f->d);
                left = 1;
            }
            nfs--;
            continue;
        }
        if (fl & 1) {
            if (rd32(e + 4) != dfn) {
                report(dfn, 0, 0, "Eintrag ^A^A zeigt nicht aufs Verzeichnis.");
                left = 1;
            }
        } else
            entry(dfn, f, o);
        f = &fs[nfs - 1];               /* entry() legt nichts ab        */
        f->cnt++;
        f->o = o + ln;
    }
}

static void walk_all(void)
{
    unsigned long dfn;
    if (fnode(root, root, 1, 0, 0))
        return;
    push_dir(root);
    while (ndstk) {
        dfn = ((unsigned long __far *)MK_FP(dstk, 0))[--ndstk];
        if (rd_secs(dfn, fb, 1) || rd32(fb) != FN_MAGIC) {
            fatal("Verzeichnis-Fnode nicht lesbar: ", dfn);
            continue;
        }
        walk_dir(dfn, rd32(fb + 72));
    }
}

/* ---- Schadliste (Kette zu 4 Sektoren: naechster Block, 511 Sektoren) ---- */
static void bad_each(void (*f)(unsigned long s), int chain)
{
    unsigned long l = badlist, k = 0;
    unsigned i;
    while (l && l + 4 <= n && k++ < 4096) {
        if (chain && k > 1 && (getbit(l) || use(l, 4)))
            return;
        if (rd_secs(l, bb, 4)) {
            fatal("Schadliste nicht lesbar: Sektor ", l);
            return;
        }
        for (i = 1; i < 512; i++)
            if (rd32(bb + 4 * i) && rd32(bb + 4 * i) < n)
                f(rd32(bb + 4 * i));
        l = rd32(bb);
    }
}

/* fehlerhafter Sektor: belegt lassen (sonst gaelte er als verloren) */
static void bad_mark(unsigned long s)
{
    if (!getbit(s)) {
        setbit(s);
        nused++;
    }
}

/* ---- Bitmaps -------------------------------------------------------------- */
static unsigned long band_loc2(unsigned long b, unsigned long size)
{
    if (!b)
        return 0x18;
    if (b & 1) {
        unsigned long e = (b + 1) << 14;
        return (e < size ? e : size) - 4;
    }
    return b << 14;
}
static unsigned long band_loc(unsigned long b) { return band_loc2(b, n); }

/* Bitmaps der Baender mit dem Benutzten vergleichen, /F schreibt neu */
static void check_bitmaps(void)
{
    static const unsigned char nbits[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };
    unsigned long b, s, lost = 0, wrong = 0, loc;
    unsigned char __far *u;
    unsigned i, chg;
    int fr, us;

    for (b = 0; b < nb; b++) {
        if (rd_secs(bmpdir + (b >> 7), pb, 1)) {
            fatal("Bitmap-Verzeichnis nicht lesbar: Sektor ", bmpdir + (b >> 7));
            return;
        }
        loc = rd32(pb + ((unsigned)b & 127) * 4);
        if (rd_secs(loc, bb, 4)) {
            fatal("Bitmap nicht lesbar: Sektor ", loc);
            return;
        }
        chg = 0;
        u = bm_band(b);
        for (i = 0; i < (unsigned)BAND; i++) {
            s = (b << 14) + i;
            if (!(i & 7) && n - s > 8 && s < n && bb[i >> 3] == (unsigned char)~u[i >> 3]) {
                fr = bb[i >> 3];        /* acht Sektoren stimmen         */
                bmfree += nbits[fr & 15] + nbits[fr >> 4];
                i += 7;
                continue;
            }
            fr = (bb[i >> 3] >> (i & 7)) & 1;
            us = s < n ? getbit(s) : 1;
            if (fr && s < n)
                bmfree++;
            if (s >= n) {
                if (fr) {
                    bb[i >> 3] &= (unsigned char)~(1 << (i & 7));
                    chg = 1;
                }
                continue;
            }
            if (fr && us) {
                wrong++;
                bb[i >> 3] &= (unsigned char)~(1 << (i & 7));
                chg = 1;
            } else if (!fr && !us) {
                if (s == n - 1) {       /* letzter Sektor: FORMAT haelt ihn
                                           frei von Dateien (Linux)       */
                    nused++;
                    if (freelast) {     /* vor dem Wachsen (UGROW)       */
                        bb[i >> 3] |= (unsigned char)(1 << (i & 7));
                        chg = 1;
                    }
                    continue;
                }
                lost++;
                bb[i >> 3] |= (unsigned char)(1 << (i & 7));
                chg = 1;
            }
        }
        if (chg && fix && !broken && wr_secs(loc, bb, 4))
            left = 1;
    }
    if (wrong) {
        problem();
        put_num(wrong, 0);
        puts(" benutzte Sektoren sind als frei markiert.\n");
    }
    if (lost) {
        problem();
        put_num(lost, 0);
        puts(" Sektoren sind belegt, aber nicht benutzt (verloren).\n");
    }
    if ((wrong || lost) && (!fix || broken))
        left = 1;
    else if (lost)
        puts("   Verlorene Sektoren wurden freigegeben.\n");

    /* Verzeichnisband: 1 = frei */
    wrong = lost = 0;
    for (s = 0; s < ndn; s++) {
        i = (unsigned)s;
        fr = (dbmap[i >> 3] >> (i & 7)) & 1;
        us = (dnused[i >> 3] >> (i & 7)) & 1;
        if (fr && us) {
            wrong++;
            dbmap[i >> 3] &= (unsigned char)~(1 << (i & 7));
        } else if (!fr && !us) {
            lost++;
            dbmap[i >> 3] |= (unsigned char)(1 << (i & 7));
        }
    }
    if (wrong || lost) {
        problem();
        put_num(wrong + lost, 0);
        puts(" Dnodes im Verzeichnisband falsch markiert.\n");
        if (fix && !broken) {
            if (wr_secs(dbbmp, dbmap, 4))
                left = 1;
        } else
            left = 1;
    }
}

/* ---- Zusammenfassung ------------------------------------------------------ */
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
    static unsigned char boot[64];
    unsigned i, k;
    kb_units = n >= 0x800000UL;
    if (rd_secs(0, pb, 1) == 0) {
        for (i = 0; i < 64; i++)
            boot[i] = pb[i];
        puts("Datentr\x84ger ");
        for (k = 11; k && boot[42 + k] == ' '; k--)
            ;                           /* Leerzeichen darin gehoeren dazu */
        for (i = 0; i < k; i++)
            putc((char)boot[43 + i]);
        puts(", Seriennummer ");
        put_hex4(rd16(boot + 41));
        putc('-');
        put_hex4(rd16(boot + 39));
        puts("\n");
    }
    puts("\n");
    cline(n, " Speicherplatz insgesamt (HPFS)", 0, 0);
    if (nhidden)
        cline(shidden, " in ", nhidden, " versteckten Dateien");
    cline(sdirs, " in ", ndirs, " Verzeichnissen");
    cline(sfiles, " in ", nfiles, " Benutzerdateien");
    /* Baum zerstoert: was die Bitmaps sagen (unveraendert geblieben) */
    cline(broken ? bmfree : n - nused, " verf\x81gbar", 0, 0);
}

/* ---- Pruefen -------------------------------------------------------------- */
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
        puts(hd == FAPI_ERR_INUSE ? "Das Laufwerk ist gesperrt oder in Benutzung.\n"
                                  : "Laufwerk kann nicht ge\x94" "ffnet werden.\n");
        return -1;
    }
    return 0;
}

static int do_check(void)
{
    unsigned long cp, cd, l;
    unsigned i, o;

    if (open_vol(fix || keep_open ? DRV_OPEN_LOCK : DRV_OPEN_READ))
        return 3;
    if (rd_secs(16, sb, 1) || rd32(sb) != SB_MAGIC || rd_secs(17, sp, 1) || rd32(sp) != SP_MAGIC) {
        puts("Kein HPFS-Datentr\x84ger (Super- oder Spareblock fehlt).\n");
        DosClose(hd);
        return 3;
    }
    if (rd32(sb + 16) > n || rd32(sb + 16) < 64) {
        puts("Gr\x94\xE1" "e im Superblock passt nicht zur Partition.\n");
        DosClose(hd);
        return 3;
    }
    n = rd32(sb + 16);
    root = rd32(sb + 12);
    bmpdir = rd32(sb + 24);
    badlist = rd32(sb + 32);
    dbs = rd32(sb + 52);
    dbe = rd32(sb + 56);
    dbbmp = rd32(sb + 60);
    nb = (n + BAND - 1) >> 14;
    ndn = dbe >= dbs ? ((dbe - dbs + 1) >> 2) : 0;
    if (ndn > 16384 || (dbs & 3)) {
        puts("Verzeichnisband im Superblock besch\x84" "digt.\n");
        DosClose(hd);
        return 3;
    }
    if (bm_alloc() || FAPI_FAILED(dstk = DosAllocSeg(0)) || !dstk) {
        puts("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
        DosClose(hd);
        return 3;
    }
    now = unix_now();
    if ((sp[8] & 1) && was_dirty())
        puts("Der Datentr\x84ger wurde nicht sauber abgemeldet.\n");

    /* Codepage-Tabelle (Gross/Klein) */
    for (i = 0; i < 128; i++)
        upt[i] = (unsigned char)(128 + i);
    /* feste Strukturen */
    use(0, 0x18);
    use(bmpdir, ((((nb << 2) + 2047) >> 11) << 2));
    if (rd_secs(bmpdir, pb, 1) == 0)
        for (l = 0; l < nb && !broken; l++) {
            if ((l & 127) == 0 && l && rd_secs(bmpdir + (l >> 7), pb, 1))
                break;
            use(rd32(pb + ((unsigned)l & 127) * 4), 4);
        }
    l = rd32(sp + 12);                  /* Hotfix-Liste + Ersatzsektoren */
    use(l, 4);
    if (rd_secs(l, bb, 4) == 0)
        for (i = 0; i < rd16(sp + 20) && i < 64; i++)
            use(rd32(bb + 4 * rd16(sp + 20) + 4 * i), 1);
    use(badlist, 4);
    for (i = 0; i < rd16(sp + 28) && i < 100; i++)
        use(rd32(sp + 0x68 + 4 * i), 4);
    cp = rd32(sp + 32);
    if (cp && rd32(sp + 36)) {
        use(cp, 1);
        if (rd_secs(cp, pb, 1) == 0) {
            cd = rd32(pb + 24);
            l = rd32(pb + 20);
            use(cd, 1);
            if (rd_secs(cd, pb, 1) == 0) {
                o = rd16(pb + 20);
                if (o + 6 + 128 <= 512)
                    for (i = 0; i < 128; i++)
                        upt[i] = pb[o + 6 + i];
                /* Pruefsumme: bis 6.9 fehlte sie, CHKDSK von NT 3.51 haelt
                   dann jede Datei fuer beschaedigt (kein Fehler fuer uns) */
                if (o + CP_ENT <= 512 && !keep_open &&
                    (l != cp_sum(pb + o) || l != rd32(pb + 8))) {
                    puts("Pr\x81" "fsumme der Codepage-Tabelle fehlt.\n");
                    if (fix) {
                        l = cp_sum(pb + o);
                        wr32(pb + 8, l);
                        if (!wr_secs(cd, pb, 1) && !rd_secs(cp, pb, 1)) {
                            wr32(pb + 20, l);
                            wr_secs(cp, pb, 1);
                        }
                    }
                }
            }
        }
    }
    l = rd32(sb + 96);
    if (l)
        use(l, 8);
    if (ndn) {
        use(dbs, dbe - dbs + 1);
        use(dbbmp, 4);
        if (rd_secs(dbbmp, dbmap, 4))
            fatal("Bitmap des Verzeichnisbands nicht lesbar: Sektor ", dbbmp);
    }
    if (broken) {
        puts("Grundstrukturen besch\x84" "digt - Pr\x81" "fung abgebrochen.\n");
        DosClose(hd);
        return 3;
    }
    walk_all();
    bad_each(bad_mark, 1);
    check_bitmaps();
    if (keep_open) {                    /* /TO16, /TO32: weiter offen    */
        if (errors || broken) {
            DosClose(hd);
            return 3;
        }
        return 0;
    }
    if (broken)
        puts("Schwere Fehler: die Bitmaps wurden nicht ver\x84ndert.\n");
    if (fix && !broken && !left && all_written()) {  /* sauber: Kennung, Datum */
        if (rd_secs(17, sp, 1) == 0) {
            sp[8] &= (unsigned char)~1;
            wr_secs(17, sp, 1);
        }
        if (rd_secs(16, sb, 1) == 0) {
            wr32(sb + 40, now);
            wr_secs(16, sb, 1);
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

#include "uhpfs_fmt.c"
#ifndef FAPI32                          /* 7.x: kernel7/chk/uhpfs.c      */
#include "uhpfs_conv.c"
#include "uhpfs_tofat.c"

void main(void)
{
    char *a = args;
    int fmt = 0, quick = 0, conv = 0;

    drive = DosQCurDisk();
    DosGetArgs(args);
    for (;;) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if (a[1] == ':')
            drive = (unsigned)(up(a[0]) - 'A');
        else if (a[0] == '/' && up(a[1]) == 'F' && up(a[2]) == 'O')
            fmt = 1;
        else if (a[0] == '/' && up(a[1]) == 'C' && up(a[2]) == 'O')
            conv = 1;
        else if (a[0] == '/' && up(a[1]) == 'T' && up(a[2]) == 'O')
            to_fat = a[3] == '1' ? 16 : 32;
        else if (a[0] == '/' && up(a[1]) == 'N' && up(a[2]) == 'O' && up(a[3]) == 'E')
            noea = 1;
        else if (a[0] == '/' && up(a[1]) == 'L')
            freelast = 1;
        else if (a[0] == '/' && up(a[1]) == 'Q')
            quick = 1;
        else if (a[0] == '/' && up(a[1]) == 'V' && a[2] == ':') {
            unsigned k;
            for (k = 0; a[3 + k] && a[3 + k] != ' ' && k < 11; k++)
                flabel[k] = up(a[3 + k]);
            flabel[k] = 0;
        } else if (a[0] == '/' && up(a[1]) == 'F')
            fix = 1;
        else if (a[0] == '/' && up(a[1]) == 'V')
            verbose = 1;
        else if (a[0] == '/' && up(a[1]) == 'A')
            autom = 1;
        while (*a && *a != ' ')
            a++;
    }
    if (fmt)
        DosExit(do_format(quick));
    if (conv)
        DosExit(do_convert());
    if (to_fat)
        DosExit(do_tofat(to_fat));
    DosExit(do_check());
}
#endif
