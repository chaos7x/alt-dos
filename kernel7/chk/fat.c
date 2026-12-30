/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pruefkern fuer FAT12, FAT16 und FAT32
 *
 * Reihenfolge:
 *   1. alle Verzeichnisse, der Breite nach. Sie belegen ihre Cluster zuerst:
 *      zeigt eine Datei in ein Verzeichnis, verliert die Datei, nicht der Baum.
 *   2. alle Dateien: Ketten, Querverbindungen, Groesse
 *   3. Eintraege, deren Anfang schon jemand hat: nach einem Absturz beim
 *      Umbenennen steht dieselbe Datei zweimal da
 *   4. verlorene Ketten -> DIRnnnn.CHK, FILEnnnn.CHK
 *   5. mit /R: alle Cluster lesen. Defekte sperren, was darin liegt, vorher in einen
 *      freien Cluster retten (Unlesbares wird Null)
 * Ist etwas nicht lesbar, bleiben verlorene Ketten unberuehrt: sie koennten
 * dorthin gehoeren. Als sauber gilt das Laufwerk erst nach dem letzten
 * Schreiben; bricht die Reparatur ab, prueft der naechste Start wieder.
 *
 * Speicher: 2 Bit je Cluster, 24 Byte je Verzeichnis, 36 KB Puffer. */
#include "chk.h"

#define EOC     0x0FFFFFFFUL
#define BAD     0x0FFFFFF7UL
#define NONE    0xFFFFFFFFU
#define NWIN    8                       /* Fenster der FAT zu 4 KB */
#define WSEC    8
#define MAXLIST 0x100000UL              /* Verzeichnisse, doppelte Eintraege */

struct dir {
    uint32_t first, n;                  /* Cluster; 0 = fester Stamm */
    uint32_t parent;                    /* Platz in der Liste */
    uint8_t name[11], pad;
};
struct dup {                            /* Eintrag, dessen Anfang belegt ist */
    uint32_t sec, off, first;
    uint32_t size, time;
    uint32_t twin;
};
struct pos { uint32_t sec, off; };
struct iter {                           /* Eintraege eines Verzeichnisses */
    uint32_t clus, left, sec, end;      /* left: Cluster, die noch folgen */
    uint32_t off;
    struct pos at;                      /* der gelieferte */
};

static struct state {
    struct chk c;
    uint32_t fat, per, root, root_n, data, nclus, maxc, info, rootc, media;
    uint8_t bits, shift, copies, src;   /* src: diese FAT gilt */
    uint8_t warned, errors, left;       /* left: etwas bleibt offen */
    uint8_t unsafe;                     /* nicht als sauber melden */
    uint8_t open, badfat, say;
    uint8_t wfail, again;
    uint32_t hint, sbad, scut;          /* /R: freier Platz ab hier; defekte Cluster, verlorene Sektoren */
    uint32_t cshift;
    uint32_t *used, *aux;
    struct dir *dirs;
    uint32_t ndir, maxdir;
    struct dup *dups;
    uint32_t ndup, maxdup;
    struct pos lfn[20];                 /* Teile des gerade gelesenen Namens */
    uint32_t nlfn, orphan;
    uint8_t lfn_next, lfn_sum;
    uint32_t nfiles, cfiles, nhid, chid, cdirs, nsub, nbad, nfree, ffree;
    uint32_t wtag[NWIN];
    uint8_t wdirty[NWIN], wlast, wnext;
    uint32_t dtag;
    uint8_t dbad;                       /* nicht lesbare Sektoren in db */
    uint32_t lastdir;                   /* dessen Pfad steht in path */
    char path[260];
} S;
static uint8_t win[NWIN][WSEC * 512];
static uint8_t db[4096], one[512];
static void *jump[5];

static void __attribute__((noreturn)) fatal(const char *msg)
{
    chk_out(msg);
    __builtin_longjmp(jump, 1);
}

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void wr32(uint8_t *p, uint32_t v)
{
    wr16(p, v);
    wr16(p + 2, v >> 16);
}
static int same(const void *a, const void *b, uint32_t n)
{
    const uint8_t *p = a, *q = b;
    while (n--)
        if (*p++ != *q++)
            return 0;
    return 1;
}
static int  bit(const uint32_t *m, uint32_t c) { return m[c >> 5] >> (c & 31) & 1; }
static void set(uint32_t *m, uint32_t c) { m[c >> 5] |= 1UL << (c & 31); }
static void clr(uint32_t *m, uint32_t c) { m[c >> 5] &= ~(1UL << (c & 31)); }

/* --- Ausgabe ------------------------------------------------------------ */

static void num(uint64_t v, unsigned w) /* mit Punkten, rechtsbuendig */
{
    char b[32];
    unsigned i = sizeof b - 1, k = 0;
    b[i] = 0;
    do {
        if (k && k % 3 == 0)
            b[--i] = '.';
        b[--i] = (char)('0' + (uint32_t)(v % 10));
        k++;
    } while (v /= 10);
    while (i && sizeof b - 1 - i < w)
        b[--i] = ' ';
    chk_out(b + i);
}

static void problem(void)
{
    S.errors = 1;
    if (!S.c.fix && !S.warned) {
        chk_out("Fehler gefunden, Parameter F wurde nicht angegeben.\n"
                "Korrekturen werden nicht auf den Datentr\x84ger geschrieben.\n\n");
        S.warned = 1;
    }
}

/* 11 Byte -> "NAME.EXT", ohne Steuerzeichen */
static unsigned name83(char *d, const uint8_t *e)
{
    unsigned i, k = 0;
    for (i = 0; i < 11; i++) {
        uint8_t c = !i && *e == 5 ? 0xE5 : e[i];
        if (i == 8 && !same(e + 8, "   ", 3))
            d[k++] = '.';
        if (c != ' ')
            d[k++] = (char)(c < 32 ? '?' : c);
    }
    d[k] = 0;
    return k;
}

/* Pfad des Verzeichnisses, "\" am Ende; zu tief: der Anfang fehlt */
static const char *path(uint32_t d)
{
    uint32_t at = sizeof S.path - 1, k, i;
    char n[14];

    if (d == S.lastdir)
        return S.path;
    S.lastdir = d;
    S.path[at] = 0;
    for (; d && at > 24; d = S.dirs[d].parent) {
        k = name83(n, S.dirs[d].name);
        S.path[--at] = '\\';
        for (i = k; i; i--)
            S.path[--at] = n[i - 1];
    }
    if (d) {
        S.path[--at] = '.';
        S.path[--at] = '.';
        S.path[--at] = '.';
    }
    S.path[--at] = '\\';
    S.path[--at] = ':';
    S.path[--at] = S.c.drive;
    for (i = 0; (S.path[i] = S.path[at + i]) != 0; i++)
        ;
    return S.path;
}

static void report(uint32_t d, const uint8_t *e, const char *msg)
{
    char n[14];
    problem();
    chk_out(path(d));
    if (e) {
        name83(n, e);
        chk_out(n);
    }
    chk_out("\n   ");
    chk_out(msg);
    chk_out("\n");
}

/* --- Schreiben ---------------------------------------------------------- */

static uint32_t get(uint32_t c);
static void put(uint32_t c, uint32_t v);
static void flush(void);
#define CLEAN (S.bits == 32 ? 0x08000000UL : 0x8000UL)

/* vor dem ersten Schreiben: ab jetzt ist das Laufwerk "nicht sauber" */
static void begin_write(void)
{
    if (S.open)
        return;
    S.open = 1;
    if (S.bits > 12) {
        put(1, get(1) & ~CLEAN);
        flush();
    }
}

static void wr(uint32_t sec, const void *p)
{
    if (chk_write(sec, 1, p)) {
        if (!S.unsafe)
            chk_out("Fehler beim Schreiben auf den Datentr\x84ger.\n");
        S.unsafe = S.left = S.wfail = 1;
    }
}

/* --- FAT ---------------------------------------------------------------- */

static void win_flush(unsigned i)
{
    uint32_t k, s;
    if (!S.wdirty[i])
        return;
    S.wdirty[i] = 0;
    for (k = 0; k < S.copies; k++)
        for (s = 0; s < WSEC && S.wtag[i] + s < S.per; s++)
            wr(S.fat + k * S.per + S.wtag[i] + s, win[i] + s * 512);
}
static void flush(void)
{
    unsigned i;
    for (i = 0; i < NWIN; i++)
        win_flush(i);
}

/* Fenster mit Byte off der FAT. Was die gueltige FAT nicht hergibt, kommt aus
 * der anderen. */
static uint8_t *fatp(uint32_t off, unsigned *w)
{
    uint32_t tag = off / (WSEC * 512) * WSEC, s, n;
    unsigned i = S.wlast;

    if (S.wtag[i] != tag) {
        for (i = 0; i < NWIN && S.wtag[i] != tag; i++)
            ;
        if (i == NWIN) {
            i = S.wnext;
            S.wnext = (uint8_t)((i + 1) % NWIN);
            win_flush(i);
            S.wtag[i] = NONE;
            n = S.per - tag < WSEC ? S.per - tag : WSEC;
            if (chk_read(S.fat + S.src * S.per + tag, n, win[i]))
                for (s = 0; s < n; s++) {
                    uint8_t *p = win[i] + s * 512;
                    if (!chk_read(S.fat + S.src * S.per + tag + s, 1, p))
                        continue;
                    if (S.copies < 2 ||
                        chk_read(S.fat + (S.src ^ 1) * S.per + tag + s, 1, p))
                        fatal("Die FAT ist nicht lesbar - Pr\x81" "fung abgebrochen.\n");
                    S.badfat = 1;
                }
            S.wtag[i] = tag;
        }
        S.wlast = (uint8_t)i;
    }
    if (w)
        *w = i;
    return win[i] + off % (WSEC * 512);
}

/* Ende und "defekt" bei allen Breiten wie bei FAT32 */
static uint32_t get(uint32_t c)
{
    uint32_t v, o;
    if (S.bits == 32)
        v = rd32(fatp(c * 4, 0)) & 0x0FFFFFFF;
    else if (S.bits == 16)
        v = rd16(fatp(c * 2, 0));
    else {                              /* kann ueber zwei Fenster gehen */
        o = c + c / 2;
        v = *fatp(o, 0);
        v = (v | (uint32_t)*fatp(o + 1, 0) << 8) >> (c & 1) * 4 & 0xFFF;
    }
    if (S.bits != 32 && c > 1 && v >= (1UL << S.bits) - 9)
        v = v == (1UL << S.bits) - 9 ? BAD : EOC;
    return v;
}

static void put(uint32_t c, uint32_t v)
{
    uint8_t *p;
    uint32_t o;
    unsigned w;

    begin_write();
    if (S.bits == 32) {
        p = fatp(c * 4, &w);
        wr32(p, (rd32(p) & 0xF0000000UL) | (v & 0x0FFFFFFF));
    } else if (S.bits == 16) {
        p = fatp(c * 2, &w);
        wr16(p, v);
    } else {
        o = c + c / 2;
        p = fatp(o, &w);
        *p = (uint8_t)(c & 1 ? (*p & 15) | v << 4 : v);
        S.wdirty[w] = 1;
        p = fatp(o + 1, &w);
        *p = (uint8_t)(c & 1 ? v >> 4 : (*p & 0xF0) | (v >> 8 & 15));
    }
    S.wdirty[w] = 1;
}

static int valid(uint32_t c) { return c >= 2 && c <= S.maxc; }
static uint32_t csec(uint32_t c) { return S.data + ((c - 2) << S.shift); }

/* Welche Kopie gilt? Die erste, wenn sie nach einer FAT aussieht. Dann alle
 * gleich machen. */
static void compare(void)
{
    uint32_t s, n, i, k, ok[2] = { 0, 0 };
    int bad = 0;

    for (k = 0; k < S.copies; k++)
        ok[k] = !chk_read(S.fat + k * S.per, 1, one) && *one == S.media &&
                one[1] == 0xFF;
    if (!ok[0] && ok[1])
        S.src = 1;
    if (S.copies < 2)
        return;
    for (s = 0; s < S.per; s += WSEC) {
        n = S.per - s < WSEC ? S.per - s : WSEC;
        if (!chk_read(S.fat + S.src * S.per + s, n, win[0]) &&
            !chk_read(S.fat + (S.src ^ 1) * S.per + s, n, win[1]) &&
            same(win[0], win[1], n * 512))
            continue;
        for (i = 0; i < n; i++) {
            uint32_t a = S.fat + S.src * S.per + s + i;
            uint32_t b = S.fat + (S.src ^ 1) * S.per + s + i, x;
            if (chk_read(a, 1, one)) {  /* die andere einspringen lassen */
                x = a;
                a = b;
                b = x;
                if (chk_read(a, 1, one))
                    fatal("Die FAT ist nicht lesbar - Pr\x81" "fung abgebrochen.\n");
            } else if (!chk_read(b, 1, db) && same(one, db, 512))
                continue;
            if (!bad) {
                problem();
                chk_out("Die Kopien der FAT sind verschieden");
                chk_out(!S.c.fix ? ".\n" : S.src ?
                        " - die erste wird aus der zweiten erneuert.\n" :
                        " - Kopie wird aus der ersten erneuert.\n");
                bad = 1;
            }
            if (!S.c.fix)
                return;
            if (!S.open && S.bits > 12) {
                /* hier ohne Fenster: das Sauber-Bit steht im ersten Sektor */
                static uint8_t f[512];
                S.open = 1;
                if (!chk_read(S.fat + S.src * S.per, 1, f)) {
                    f[S.bits == 32 ? 7 : 3] &= (uint8_t)(S.bits == 32 ? ~8 : ~0x80);
                    wr(S.fat + S.src * S.per, f);
                    if (!(s + i))
                        memcpy(one, f, 512);
                }
            }
            wr(b, one);
        }
    }
}

/* --- Verzeichnisse lesen ------------------------------------------------ */

/* Sektor in db, 8 auf einmal; 0 = nicht lesbar */
static uint8_t *dsec(uint32_t sec)
{
    uint32_t t = sec & ~7UL, n = S.c.sectors - t < 8 ? S.c.sectors - t : 8;
    if (S.dtag != t) {
        S.dtag = t;
        S.dbad = 0;
        if (chk_read(t, n, db))
            for (t = 0; t < n; t++)
                if (chk_read(S.dtag + t, 1, db + t * 512))
                    S.dbad |= (uint8_t)(1 << t);
        t = S.dtag;
    }
    return S.dbad >> (sec - t) & 1 ? 0 : db + (sec - t) * 512;
}
static void put_entry(struct pos at, const uint8_t *e)
{
    uint8_t *p;
    begin_write();
    p = dsec(at.sec);
    if (!p)
        return;
    memcpy(p + at.off, e, 32);
    wr(at.sec, p);
}
static void drop_entry(struct pos at)
{
    uint8_t e[32], *p = dsec(at.sec);
    if (!p)
        return;
    memcpy(e, p + at.off, 32);
    e[0] = 0xE5;
    put_entry(at, e);
}

static void iter_dir(struct iter *t, uint32_t d)
{
    const struct dir *p = S.dirs + d;
    t->off = 0;
    t->clus = p->first;
    if (p->first) {
        t->sec = csec(p->first);
        t->end = t->sec + (1UL << S.shift);
        t->left = p->n - 1;
    } else {
        t->sec = S.root;
        t->end = S.root + S.root_n;
        t->left = 0;
    }
}

/* naechster Platz, auch freie; 0 = Ende. e bekommt eine Kopie */
static int next_slot(struct iter *t, uint8_t *e, uint32_t d)
{
    const uint8_t *p;
    for (;;) {
        if (t->off == 512) {
            t->off = 0;
            t->sec++;
        }
        if (t->sec == t->end) {
            if (!t->left)
                return 0;
            t->left--;
            t->clus = get(t->clus);
            t->sec = csec(t->clus);
            t->end = t->sec + (1UL << S.shift);
        }
        p = dsec(t->sec);
        if (p)
            break;
        if (S.say) {                    /* nur einmal melden */
            report(d, 0, "Das Verzeichnis ist nicht ganz lesbar.");
            S.say = 0;
        }
        S.unsafe = S.left = 1;
        t->off = 512;
    }
    memcpy(e, p + t->off, 32);
    t->at.sec = t->sec;
    t->at.off = t->off;
    t->off += 32;
    return 1;
}

static uint8_t sum83(const uint8_t *e)
{
    uint8_t s = 0;
    unsigned i;
    for (i = 0; i < 11; i++)
        s = (uint8_t)((s >> 1 | s << 7) + e[i]);
    return s;
}

/* Teile eines langen Namens, zu denen der kurze fehlt */
static void lfn_drop(int always)
{
    uint32_t i;
    if (!S.nlfn)
        return;
    if (!always)
        S.orphan += S.nlfn;
    if (S.c.fix)
        for (i = 0; i < S.nlfn; i++)
            drop_entry(S.lfn[i]);
    S.nlfn = 0;
}

/* Naechster belegter Eintrag, kurze Form; die Teile seines langen Namens
 * stehen danach in S.lfn. sauber: verwaiste Teile gleich entfernen */
static int next_entry(struct iter *t, uint8_t *e, uint32_t d, int sauber)
{
    S.nlfn = 0;
    while (next_slot(t, e, d) && *e) {
        if (*e == 0xE5) {
            if (sauber)
                lfn_drop(0);
            S.nlfn = 0;
            continue;
        }
        if ((e[11] & 0x3F) == 0x0F) {
            unsigned n = e[0] & 0x1F;
            /* reservierte Bits gesetzt: Linux haelt das Teil fuer eine Datei */
            if (sauber && e[11] != 0x0F) {
                e[11] = 0x0F;
                if (S.c.fix)
                    put_entry(t->at, e);
                report(d, 0, S.c.fix ? "Attribut in einem langen Namen berichtigt."
                                     : "Falsches Attribut in einem langen Namen.");
            }
            if (e[0] & 0x40 || !n || !S.nlfn || n != S.lfn_next || e[13] != S.lfn_sum) {
                if (sauber)
                    lfn_drop(0);
                S.nlfn = 0;
                S.lfn_sum = e[13];
                /* ein Bruchstueck ohne Anfang: passt zu nichts */
                S.lfn_next = e[0] & 0x40 && n && n <= 20 ? (uint8_t)n : 0xFF;
            }
            S.lfn[S.nlfn++] = t->at;
            if (S.lfn_next != 0xFF)
                S.lfn_next--;
            continue;
        }
        if (S.nlfn && (S.lfn_next || S.lfn_sum != sum83(e))) {
            if (sauber)
                lfn_drop(0);
            S.nlfn = 0;
        }
        return 1;
    }
    if (sauber)
        lfn_drop(0);
    S.nlfn = 0;
    return 0;
}

static uint32_t start_of(const uint8_t *e)
{
    return rd16(e + 26) | (S.bits == 32 ? rd16(e + 20) << 16 : 0);
}
static void set_start(uint8_t *e, uint32_t c)
{
    wr16(e + 26, c);
    if (S.bits == 32)
        wr16(e + 20, c >> 16);
}
/* Bytes, die kein System in einen Namen schreibt */
static int garbage(const uint8_t *e)
{
    unsigned i;
    for (i = 0; i < 11; i++)
        if ((e[i] < 32 && !(e[i] == 5 && !i)) || e[i] == '"' || e[i] == '*' ||
            e[i] == '.' || e[i] == '/' || e[i] == ':' || e[i] == '<' ||
            e[i] == '>' || e[i] == '?' || e[i] == '\\' || e[i] == '|')
            return 1;
    return *e == ' ';
}

/* Hinter dem Ende eines Verzeichnisses darf nichts mehr stehen: manche
 * Systeme lesen dort weiter. t steht auf dem Ende. */
static void clear_rest(struct iter *t, uint32_t d)
{
    uint8_t e[32];
    int said = 0;
    while (next_slot(t, e, d)) {
        if (!*e)
            continue;
        if (*e != 0xE5 && !said++)
            report(d, 0, S.c.fix ? "Eintr\x84ge hinter dem Ende entfernt."
                                 : "Eintr\x84ge hinter dem Ende.");
        if (S.c.fix && said) {
            memset(e, 0, 32);
            put_entry(t->at, e);
        }
    }
}

/* Steht der Name schon frueher im Verzeichnis? */
static int name_before(uint32_t d, const uint8_t *n, const struct pos *at)
{
    uint8_t e[32];
    struct iter t;
    iter_dir(&t, d);
    while (next_slot(&t, e, d) && *e && (!at || t.at.sec != at->sec || t.at.off != at->off))
        if (*e != 0xE5 && !(e[11] & 8) && same(e, n, 11))
            return 1;
    return 0;
}

/* Gleicher Name noch einmal: andere Endung. seen erspart fast immer die
 * Suche. */
static uint8_t seen[4096];
static void check_name(uint32_t d, struct pos at, uint8_t *e)
{
    uint32_t h = 0, i, v;
    for (i = 0; i < 11; i++)
        h = h * 31 + e[i];
    h = (h ^ h >> 15) & (sizeof seen * 8 - 1);
    if (!(seen[h >> 3] >> (h & 7) & 1)) {
        seen[h >> 3] |= (uint8_t)(1 << (h & 7));
        return;
    }
    if (!name_before(d, e, &at))
        return;
    report(d, e, S.c.fix ? "Der Name kommt doppelt vor, umbenannt."
                         : "Der Name kommt doppelt vor.");
    if (!S.c.fix)
        return;
    for (i = 0; i < 1000 && (!i || name_before(d, e, 0)); i++)
        for (h = 11, v = i; h-- > 8; v /= 10)
            e[h] = (uint8_t)('0' + v % 10);
    lfn_drop(1);
    put_entry(at, e);
}

/* --- Ketten ------------------------------------------------------------- */

/* Kette ab first (gueltig, frei) belegen; hoechstens max Cluster. Ist sie
 * laenger, endet sie dort, und *rest nennt den Anfang des Restes. */
static uint32_t claim(uint32_t d, const uint8_t *e, uint32_t first,
                      uint32_t max, uint32_t *rest)
{
    uint32_t c = first, n = 0, v;
    *rest = 0;
    for (;;) {
        set(S.used, c);
        n++;
        v = get(c);
        if (v > BAD)
            break;
        if (n == max && valid(v)) {
            *rest = v;
            if (S.c.fix)
                put(c, EOC);
            break;
        }
        if (!valid(v) || bit(S.used, v)) {
            report(d, e, valid(v) ? S.c.fix ?
                   "Ist querverbunden - Kette davor beendet." :
                   "Ist querverbunden." :
                   "Ung\x81ltige Zuordnungseinheit, Kette dort beendet.");
            if (S.c.fix)
                put(c, EOC);
            break;
        }
        c = v;
    }
    return n;
}

/* --- 1. Verzeichnisse --------------------------------------------------- */

static int dot(const uint8_t *e, unsigned n)
{
    return same(e, n == 1 ? ".          " : "..         ", 11) &&
           (e[11] & 0x18) == 0x10;
}

/* Sieht der Cluster nach einem Unterverzeichnis aus? -1: nicht lesbar */
static int is_dir(uint32_t c)
{
    const uint8_t *p = dsec(csec(c));
    return !p ? -1 : dot(p, 1) || dot(p + 32, 2);
}

/* Freier Platz im Verzeichnis, notfalls in einem neuen Cluster */
static int free_slot(uint32_t d, struct pos *at)
{
    uint8_t e[32];
    struct iter t;
    uint32_t c, i;

    iter_dir(&t, d);
    while (next_slot(&t, e, d))
        if (!*e || *e == 0xE5) {
            *at = t.at;
            if (!*e && next_slot(&t, e, d) && *e) {
                *e = 0;                 /* das Ende rueckt eins weiter */
                put_entry(t.at, e);
            }
            return 1;
        }
    if (!S.dirs[d].first || S.unsafe)
        return 0;
    for (c = 2; c <= S.maxc && (bit(S.used, c) || get(c)); c++)
        ;
    if (c > S.maxc)
        return 0;
    begin_write();
    memset(one, 0, 512);
    for (i = 0; i < 1UL << S.shift; i++)
        wr(csec(c) + i, one);
    S.dtag = NONE;
    set(S.used, c);
    put(c, EOC);
    put(t.clus, c);
    S.dirs[d].n++;
    S.cdirs++;
    at->sec = csec(c);
    at->off = 0;
    return 1;
}

/* "." und ".." des Verzeichnisses d (nicht der Stamm) */
static void check_dots(uint32_t d)
{
    static const char *const msg[2] = {
        "Der Eintrag \".\" ist falsch.", "Der Eintrag \"..\" ist falsch."
    };
    uint32_t want[2] = { S.dirs[d].first, S.dirs[S.dirs[d].parent].first };
    unsigned i;
    uint8_t e[32], *p;
    struct pos at = { csec(S.dirs[d].first), 0 };

    if (!S.dirs[d].parent)
        want[1] = 0;
    for (i = 0; i < 2; i++, at.off += 32) {
        p = dsec(at.sec);
        if (!p)
            return;
        memcpy(e, p + at.off, 32);
        if (dot(e, i + 1)) {
            if (start_of(e) == want[i] ||
                (i && !want[1] && S.rootc && start_of(e) == S.rootc))
                continue;
        } else if (*e && *e != 0xE5 && !garbage(e)) {
            struct pos to;              /* dort steht etwas anderes */
            report(d, 0, msg[i]);
            if (!S.c.fix)
                continue;
            if (!free_slot(d, &to)) {
                S.left = 1;
                continue;
            }
            put_entry(to, e);
            goto neu;
        } else {
neu:
            memset(e, ' ', 11);
            memset(e + 11, 0, 21);
            e[0] = '.';
            e[1] = i ? '.' : ' ';
            e[11] = 0x10;
            wr32(e + 22, S.c.stamp);
        }
        report(d, 0, msg[i]);
        if (S.c.fix) {
            set_start(e, want[i]);
            put_entry(at, e);
        }
    }
}

static uint32_t clusters(uint32_t size)
{
    return (size >> S.cshift) + ((size & ((1UL << S.cshift) - 1)) != 0);
}

/* Unterverzeichnis in die Liste; 0 = voll */
static int add_dir(uint32_t parent, const uint8_t *e, uint32_t first, uint32_t n)
{
    struct dir *p;
    if (S.ndir == S.maxdir) {
        chk_out("Zu viele Verzeichnisse.\n");
        S.unsafe = S.left = 1;
        return 0;
    }
    p = S.dirs + S.ndir++;
    p->first = first;
    p->n = n;
    p->parent = parent;
    memcpy(p->name, e, 11);
    return 1;
}

static void check_dirs(uint32_t d)
{
    uint8_t e[32];
    struct iter t;
    uint32_t c, n, rest;
    int r, label = 0;

    for (; d < S.ndir; d++) {
        S.say = 1;
        if (d)
            check_dots(d);
        iter_dir(&t, d);
        memset(seen, 0, sizeof seen);
        while (next_entry(&t, e, d, 1)) {
            if (e[11] & 8 && !d && !label && !(e[11] & 0x10) && !start_of(e) &&
                !rd32(e + 28)) {
                label = 1;
                continue;
            }
            if ((d && t.at.sec == csec(S.dirs[d].first) &&
                              t.at.off < 64 && *e == '.'))
                continue;           /* "." und ".." */
            if (e[11] & 8 || garbage(e)) {
                report(d, e, S.c.fix ? "Unlesbarer Eintrag, entfernt."
                                     : "Unlesbarer Eintrag.");
                if (S.c.fix) {
                    lfn_drop(1);
                    drop_entry(t.at);
                }
                continue;
            }
            check_name(d, t.at, e);
            if (!(e[11] & 0x10))
                continue;
            c = start_of(e);
            if (!valid(c)) {
                report(d, e, S.c.fix ? "Ung\x81ltiges Unterverzeichnis, Eintrag entfernt."
                                     : "Ung\x81ltiges Unterverzeichnis.");
                goto weg;
            }
            if (bit(S.used, c)) {
                report(d, e, S.c.fix ?
                    "Verzeichnis ist querverbunden (Schleife), Eintrag entfernt." :
                    "Verzeichnis ist querverbunden (Schleife), nicht durchsucht.");
                goto weg;
            }
            r = is_dir(c);
            if (r < 0) {
                report(d, e, "Das Unterverzeichnis ist nicht lesbar.");
                S.unsafe = S.left = 1;
                claim(d, e, c, 0, &rest);
                continue;
            }
            if (!r) {                   /* der Inhalt bleibt erhalten */
                report(d, e, S.c.fix ? "Kein g\x81ltiges Unterverzeichnis, bleibt als Datei."
                                     : "Kein g\x81ltiges Unterverzeichnis.");
                n = claim(d, e, c, 0, &rest);
                if (S.c.fix) {
                    e[11] = 0x20;
                    wr32(e + 28, n << S.cshift);
                    put_entry(t.at, e);
                    for (; n; n--, c = get(c))  /* zaehlt spaeter als Datei */
                        clr(S.used, c);
                }
                continue;
            }
            n = claim(d, e, c, 0, &rest);
            S.cdirs += n;
            S.nsub++;
            if (rd32(e + 28)) {
                report(d, e, "Die Gr\x94\xE1" "e eines Verzeichnisses mu\xE1 0 sein.");
                if (S.c.fix) {
                    wr32(e + 28, 0);
                    put_entry(t.at, e);
                }
            }
            add_dir(d, e, c, n);
            continue;
weg:
            if (S.c.fix) {
                lfn_drop(1);
                drop_entry(t.at);
            }
        }
        clear_rest(&t, d);
    }
    S.say = 0;
}

/* --- 2. Dateien --------------------------------------------------------- */

static void check_files(uint32_t d)
{
    uint8_t e[32];
    char nm[14];
    struct iter t;
    uint32_t c, n, need, size, rest;

    for (; d < S.ndir; d++) {
        iter_dir(&t, d);
        while (next_entry(&t, e, d, 0)) {
            if (S.c.verbose && !(e[11] & 8) && *e != '.') {
                name83(nm, e);
                chk_out(path(d));
                chk_out(nm);
                chk_out("\n");
            }
            if (e[11] & 0x18 || garbage(e))
                continue;
            c = start_of(e);
            size = rd32(e + 28);
            need = clusters(size);
            n = 0;
            if (c && !valid(c)) {
                report(d, e, S.c.fix ?
                    "Erste Zuordnungseinheit ung\x81ltig, Datei ist jetzt leer." :
                    "Erste Zuordnungseinheit ung\x81ltig.");
                goto leer;
            }
            if (c && bit(S.used, c)) {  /* spaeter, wenn alle belegt sind */
                struct dup *u = S.dups + S.ndup;
                if (S.ndup == S.maxdup) {
                    S.unsafe = S.left = 1;
                    continue;
                }
                S.ndup++;
                u->sec = t.at.sec;
                u->off = t.at.off;
                u->first = c;
                u->size = size;
                u->time = rd32(e + 22);
                continue;
            }
            if (!need && c) {           /* leer, hat aber Cluster */
                set(S.aux, c);
                report(d, e, "Zuordnungsfehler, Gr\x94\xE1" "e angepa\xE1t.");
                goto leer;
            }
            if (c) {
                n = claim(d, e, c, need, &rest);
                if (rest)
                    set(S.aux, rest);
                if (rest || n < need)
                    report(d, e, "Zuordnungsfehler, Gr\x94\xE1" "e angepa\xE1t.");
                if (n < need && S.c.fix) {
                    wr32(e + 28, n << S.cshift);
                    put_entry(t.at, e);
                }
            } else if (size) {
                report(d, e, "Zuordnungsfehler, Gr\x94\xE1" "e angepa\xE1t.");
                goto leer;
            }
            if (e[11] & 6) {
                S.nhid++;
                S.chid += n;
            } else {
                S.nfiles++;
                S.cfiles += n;
            }
            continue;
leer:
            S.nfiles++;
            if (S.c.fix) {
                set_start(e, 0);
                wr32(e + 28, 0);
                put_entry(t.at, e);
            }
        }
    }
}

/* Reste zu langer Ketten: freigeben, was niemand sonst belegt */
static void free_tails(void)
{
    uint32_t c, v, n;
    for (c = 2; c <= S.maxc; c++) {
        if (!(c & 31) && !S.aux[c >> 5]) {
            c += 31;
            continue;
        }
        if (!bit(S.aux, c))
            continue;
        clr(S.aux, c);
        for (n = c; valid(n) && !bit(S.used, n) && (v = get(n)) != 0 && v != BAD; n = v)
            if (S.c.fix)
                put(n, 0);
            else
                set(S.used, n);
    }
}

/* --- 3. doppelte Eintraege ---------------------------------------------- */

static struct dup *find_dup(struct pos at)
{
    uint32_t i;
    for (i = 0; i < S.ndup; i++)
        if (S.dups[i].sec == at.sec && S.dups[i].off == at.off)
            return S.dups + i;
    return 0;
}

static void check_dups(void)
{
    uint8_t e[32];
    struct iter t;
    struct dup *u;
    uint32_t d, c, i;
    int pass;

    if (!S.ndup)
        return;
    for (i = 0; i < S.ndup; i++)
        set(S.aux, S.dups[i].first);
    for (pass = 0; pass < 2; pass++)
        for (d = 0; d < S.ndir; d++) {
            iter_dir(&t, d);
            while (next_entry(&t, e, d, 0)) {
                if (e[11] & 0x18 || !valid(c = start_of(e)) || !bit(S.aux, c))
                    continue;
                u = find_dup(t.at);
                if (!pass) {            /* gibt es den anderen wirklich? */
                    for (i = 0; !u && i < S.ndup; i++)
                        if (S.dups[i].first == c && S.dups[i].size == rd32(e + 28) &&
                            S.dups[i].time == rd32(e + 22))
                            S.dups[i].twin = 1;
                    continue;
                }
                if (!u)
                    continue;
                report(d, e, u->twin ? S.c.fix ?
                    "Zweiter Eintrag derselben Datei, entfernt." :
                    "Zweiter Eintrag derselben Datei." : S.c.fix ?
                    "Ist querverbunden, Datei ist jetzt leer." :
                    "Ist querverbunden.");
                if (!S.c.fix)
                    continue;
                if (u->twin) {
                    lfn_drop(1);
                    drop_entry(t.at);
                } else {
                    set_start(e, 0);
                    wr32(e + 28, 0);
                    put_entry(t.at, e);
                }
            }
        }
    for (i = 0; i < S.ndup; i++)
        clr(S.aux, S.dups[i].first);
    S.ndup = 0;
}

/* --- 4. verlorene Ketten ------------------------------------------------ */

static uint32_t lost(uint32_t c)        /* Inhalt der FAT oder 0 */
{
    uint32_t v;
    if (bit(S.used, c))
        return 0;
    v = get(c);
    return v == BAD ? 0 : v;
}

/* aux: hat einen Vorgaenger. Liefert die Zahl der Cluster */
static uint32_t find_lost(uint32_t *heads)
{
    uint32_t c, v, n = 0;
    for (c = 0; c <= S.maxc >> 5; c++)
        S.aux[c] = 0;
    for (c = 2; c <= S.maxc; c++)
        if ((v = lost(c)) != 0) {
            n++;
            if (valid(v))
                set(S.aux, v);
        }
    *heads = 0;
    for (c = 2; n && c <= S.maxc; c++)
        *heads += lost(c) && !bit(S.aux, c);
    return n;
}

/* Kette ab c als FILEnnnn.CHK oder DIRnnnn.CHK in den Stamm; 0 = kein Platz */
static int attach(uint32_t c, int dir, uint32_t *nr)
{
    uint8_t e[32];
    struct pos at;
    uint32_t n, rest, i, v;

    memset(e, 0, sizeof e);
    memcpy(e, dir ? "DIR0000 CHK" : "FILE0000CHK", 11);
    do {
        if (*nr > 9999)
            return 0;
        for (i = 4, v = (*nr)++; i; i--, v /= 10)
            e[(dir ? 2 : 3) + i] = (uint8_t)('0' + v % 10);
    } while (name_before(0, e, 0));
    if (!free_slot(0, &at))
        return 0;
    n = claim(0, e, c, 0, &rest);
    e[11] = dir ? 0x10 : 0x20;
    wr32(e + 22, S.c.stamp);
    set_start(e, c);
    wr32(e + 28, dir ? 0 : (uint64_t)n << S.cshift >> 32 ? NONE : n << S.cshift);
    put_entry(at, e);
    if (dir) {
        S.nsub++;
        S.cdirs += n;
        return add_dir(0, e, c, n);
    }
    S.nfiles++;
    S.cfiles += n;
    return 1;
}

/* Oberstes Verzeichnis eines verlorenen Baums? */
static int lost_top(uint32_t c)
{
    const uint8_t *p = dsec(csec(c));
    uint32_t up;
    if (!p || !dot(p, 1) || start_of(p) != c || !dot(p + 32, 2))
        return 0;
    up = start_of(p + 32);
    if (!valid(up) || !lost(up))
        return 1;
    p = dsec(csec(up));                 /* haengt es unter diesem? */
    return !(p && dot(p, 1) && start_of(p) == up);
}

static void check_lost(void)
{
    uint32_t heads, n = find_lost(&heads), c, d, nd = 0, nf = 0, fd = 0, ff = 0;
    int full = 0, conv;

    if (!n)
        return;
    problem();
    num(n, 0);
    chk_out(" verlorene Zuordnungseinheiten in ");
    num(heads ? heads : 1, 0);
    chk_out(" Ketten gefunden.\n");
    if (S.unsafe) {
        chk_out("Sie bleiben, wie sie sind, weil nicht alles lesbar war.\n\n");
        S.left = 1;
        return;
    }
    if (!S.c.fix) {
        num((uint64_t)n << S.cshift, 0);
        chk_out(" Byte Speicherplatz w\x81rden freigegeben.\n\n");
        return;
    }
    chk_out("Verlorene Ketten in Dateien umwandeln (J/N)? ");
    conv = chk_yes();
    if (conv) {
        do {                            /* erst ganze Verzeichnisbaeume */
            d = S.ndir;
            for (c = 2; c <= S.maxc && !full; c++)
                if (lost(c) && !bit(S.aux, c) && lost_top(c)) {
                    full = !attach(c, 1, &nd);
                    fd += !full;
                    if (!full)
                        check_dirs(S.ndir - 1);
                }
            if (S.ndir > d) {
                for (c = 0; c <= S.maxc >> 5; c++)
                    S.aux[c] = 0;       /* gehoert ab hier check_files */
                check_files(d);
                free_tails();
                check_dups();
                find_lost(&heads);
            }
        } while (S.ndir > d && !full);
        for (c = 2; c <= S.maxc && !full; c++)
            if (lost(c) && !bit(S.aux, c)) {
                full = !attach(c, 0, &nf);
                ff += !full;
            }
    }
    if (full) {                         /* nichts wegwerfen */
        chk_out("Das Stammverzeichnis ist voll, der Rest bleibt verloren.\n");
        S.left = 1;
    } else
        for (c = 2; c <= S.maxc; c++)
            if (lost(c))
                put(c, 0);
    if (fd) {
        num(fd, 0);
        chk_out(" Verzeichnis(se) DIRnnnn.CHK im Stammverzeichnis angelegt.\n");
    }
    if (ff) {
        num(ff, 0);
        chk_out(" Datei(en) FILEnnnn.CHK im Stammverzeichnis angelegt.\n");
    }
    chk_out("\n");
}

/* --- 5. defekte Sektoren (/R) ------------------------------------------- */

static void bad_part(uint32_t sec, uint32_t n)  /* fuer chk_scan */
{
    uint32_t c = ((sec - S.data) >> S.shift) + 2, i;
    if (get(c) == BAD || bit(S.aux, c))
        return;
    for (i = 0; i < n && !chk_read(sec + i, 1, one); i++)
        ;
    if (i < n) {
        set(S.aux, c);
        S.sbad++;
    }
}

/* Cluster c an einen freien Platz; 0 = keiner. In Verzeichnissen wird aus
 * Unlesbarem geloeschte Eintraege statt Nullen, die das Ende bedeuten */
static uint32_t rescue(uint32_t c, int dir)
{
    uint32_t n, i, k;
    for (n = S.hint; n <= S.maxc && (get(n) || bit(S.used, n) || bit(S.aux, n)); n++)
        ;
    if (n > S.maxc)
        return 0;
    S.hint = n + 1;
    begin_write();
    for (i = 0; i < 1UL << S.shift; i++) {
        if (chk_read(csec(c) + i, 1, one)) {
            memset(one, 0, 512);
            for (k = 0; dir && k < 512; k += 32)
                one[k] = 0xE5;
            S.scut++;
        }
        wr(csec(n) + i, one);
    }
    put(n, get(c));
    put(c, BAD);
    set(S.used, n);
    clr(S.used, c);
    clr(S.aux, c);
    S.dtag = NONE;
    return n;
}

/* Kette ab first; liefert ihren Anfang danach. *lost: Sektoren verloren, *moved: Cluster */
static uint32_t mend(uint32_t first, int dir, uint32_t *lost, uint32_t *moved)
{
    uint32_t c, n, prev = 0, i, was = S.scut;
    *moved = 0;
    for (c = first, i = 0; valid(c) && i < S.nclus; i++, prev = c, c = get(c)) {
        if (!bit(S.aux, c) || (n = rescue(c, dir)) == 0)
            continue;
        ++*moved;
        if (prev)
            put(prev, n);
        else
            first = n;
        c = n;
    }
    *lost = S.scut - was;
    return first;
}

static void told(uint32_t d, const uint8_t *e, uint32_t lost)
{
    char n[14];
    chk_out(path(d));
    if (e) {
        name83(n, e);
        chk_out(n);
    }
    chk_out("\n   ");
    if (lost) {
        num((uint64_t)lost << 9, 0);
        chk_out(" Byte waren nicht mehr lesbar, der Rest ist gerettet.\n");
    } else
        chk_out("Defekter Bereich, Inhalt gerettet.\n");
}

/* "." (i = 0) oder ".." zeigt auf to; war der Sektor unlesbar, neu */
static void set_dot(uint32_t first, uint32_t i, uint32_t to)
{
    struct pos at = { csec(first), i * 32 };
    uint8_t e[32];
    const uint8_t *p = dsec(at.sec);
    if (!p)
        return;
    memcpy(e, p + at.off, 32);
    if (e[0] == 0xE5 && !e[11]) {
        memset(e, ' ', 11);
        memset(e + 11, 0, 21);
        e[0] = e[i] = '.';
        e[11] = 0x10;
        wr16(e + 22, (uint16_t)S.c.stamp);
        wr16(e + 24, (uint16_t)(S.c.stamp >> 16));
    } else if (!dot(e, i + 1))
        return;
    set_start(e, to);
    put_entry(at, e);
}

/* Der Anfang eines Verzeichnisses in up ist umgezogen: ".", ".." und die Liste */
static void moved_dir(uint32_t old, uint32_t now, uint32_t up)
{
    uint32_t d, i;
    set_dot(now, 0, now);
    set_dot(now, 1, up ? S.dirs[up].first : 0);
    for (d = 1; d < S.ndir && S.dirs[d].first != old; d++)
        ;
    if (d == S.ndir)
        return;
    S.dirs[d].first = now;
    for (i = d + 1; i < S.ndir; i++)
        if (S.dirs[i].parent == d)
            set_dot(S.dirs[i].first, 1, now);
}

static void surface(void)
{
    uint8_t e[32];
    struct iter t;
    uint32_t c, d, n, lost, moved, nfree = 0, keep = 0;
    uint8_t err = S.errors;

    for (c = 0; c <= S.maxc >> 5; c++)
        S.aux[c] = 0;
    flush();
    chk_scan(S.data, csec(S.maxc) + (1UL << S.shift), 1UL << S.shift, bad_part);
    if (!S.sbad) {
        chk_out("Keine neuen defekten Sektoren gefunden.\n\n");
        return;
    }
    S.errors = 1;
    S.hint = 2;
    for (c = 2; c <= S.maxc; c++)
        if (bit(S.aux, c) && !get(c)) {
            put(c, BAD);
            clr(S.aux, c);
            nfree++;
        }
    if (S.rootc) {
        n = mend(S.rootc, 1, &lost, &moved);
        if (moved)
            told(0, 0, lost);
        if (n != S.rootc) {             /* steht im Bootsektor und in dessen Kopie */
            S.dirs[0].first = n;
            for (c = 0, d = 0; d < 2; d++) {
                if (!chk_read(c, 1, one) && rd32(one + 44) == S.rootc) {
                    lost = rd16(one + 50) * (rd16(one + 11) >> 9);
                    wr32(one + 44, n);
                    wr(c, one);
                    c = lost;
                }
                if (!c || c >= S.fat)
                    break;
            }
            S.rootc = n;
        }
    }
    for (d = 0; d < S.ndir; d++) {      /* Eltern stehen vor ihren Kindern */
        iter_dir(&t, d);
        while (next_entry(&t, e, d, 0)) {
            if (e[11] & 8 || dot(e, 1) || dot(e, 2) || !valid(c = start_of(e)))
                continue;
            n = mend(c, e[11] & 0x10, &lost, &moved);
            if (moved)
                told(d, e, lost);
            if (n != c) {
                set_start(e, n);
                put_entry(t.at, e);
                if (e[11] & 0x10)
                    moved_dir(c, n, d);
            }
        }
    }
    for (c = 2; c <= S.maxc; c++)
        keep += bit(S.aux, c);
    S.lastdir = NONE;
    S.errors = (uint8_t)(err | 1);
    num(S.sbad - keep, 0);
    chk_out(" defekte Zuordnungseinheiten gesperrt, davon ");
    num(nfree, 0);
    chk_out(" ohne Inhalt.\n");
    if (keep) {
        num(keep, 0);
        chk_out(" bleiben in Benutzung, weil kein Platz frei ist oder ihr Besitzer fehlt.\n");
        S.left = 1;
    }
    chk_out("\n");
    S.again = S.unsafe && !S.wfail;     /* jetzt ist alles lesbar */
}

/* --- Ergebnis ----------------------------------------------------------- */

static void count(void)
{
    uint32_t c, v;
    for (c = 2; c <= S.maxc; c++) {
        v = get(c);
        if (!v) {
            if (!S.nfree++)
                S.ffree = c;
        } else if (v == BAD)
            S.nbad++;
    }
}

void chk_num(uint64_t v, const char *text)
{
    num(v, 16);
    chk_out(text);
}

static void line(uint32_t n, uint32_t how, const char *a, uint32_t k,
                 const char *b)
{
    chk_num((uint64_t)n << how, a);
    if (b) {
        num(k, 0);
        chk_out(b);
    }
    chk_out("\n");
}

static void hex4(uint32_t v)
{
    char b[5];
    int i;
    for (i = 3; i >= 0; i--, v >>= 4)
        b[i] = "0123456789ABCDEF"[v & 15];
    b[4] = 0;
    chk_out(b);
}

static void summary(uint32_t serial)
{
    if (serial) {
        chk_out("Datentr\x84ger-Seriennummer: ");
        hex4(serial >> 16);
        chk_out("-");
        hex4(serial);
        chk_out("\n");
    }
    chk_out("\n");
    line(S.nclus, S.cshift, " Byte Speicherplatz insgesamt", 0, 0);
    if (S.nbad)
        line(S.nbad, S.cshift, " Byte in fehlerhaften Sektoren", 0, 0);
    if (S.nhid)
        line(S.chid, S.cshift, " Byte in ", S.nhid, " versteckten Dateien");
    if (S.nsub)
        line(S.cdirs, S.cshift, " Byte in ", S.nsub, " Verzeichnissen");
    line(S.cfiles, S.cshift, " Byte in ", S.nfiles, " Benutzerdateien");
    line(S.nfree, S.cshift, " Byte verf\x81gbar", 0, 0);
    chk_out("\n");
    line(1, S.cshift, " Byte in jeder Zuordnungseinheit", 0, 0);
    line(S.nclus, 0, " Zuordnungseinheiten insgesamt", 0, 0);
    line(S.nfree, 0, " Zuordnungseinheiten verf\x81gbar", 0, 0);
}

/* FSInfo und zuletzt das Sauber-Bit */
static void finish(void)
{
    uint32_t v;
    if (S.info && !chk_read(S.info, 1, one) &&
        rd32(one) == 0x41615252UL && rd32(one + 484) == 0x61417272UL &&
        (rd32(one + 488) != S.nfree || S.open)) {
        begin_write();
        wr32(one + 488, S.nfree);
        wr32(one + 492, S.ffree ? S.ffree : 2);
        wr(S.info, one);
    }
    flush();
    if (S.open && chk_sync() && !S.unsafe)      /* erst alles, dann das Bit */
        S.unsafe = S.left = 1;
    if (S.unsafe || S.bits == 12)
        return;
    v = get(1);
    if (!(v & CLEAN)) {
        S.open = 1;
        put(1, v | CLEAN);
        flush();
        chk_sync();
    }
}

static int geometry(uint32_t *serial)
{
    const uint8_t *b = one;
    uint32_t spc, res, nfat, rootent, total, i, ss;

    if (chk_read(0, 1, one))
        return 0;
    ss = rd16(b + 11) >> 9;             /* groessere Sektoren: hier zaehlt alles zu 512 */
    if (b[510] != 0x55 || b[511] != 0xAA || rd16(b + 11) & 511 || !ss || ss > 8 || ss & (ss - 1))
        return 0;
    spc = b[13] * ss;
    res = rd16(b + 14) * ss;
    nfat = b[16];
    rootent = rd16(b + 17);
    total = rd16(b + 19) ? rd16(b + 19) : rd32(b + 32);
    S.per = rd16(b + 22) ? rd16(b + 22) : rd32(b + 36);
    if (total > S.c.sectors / ss || S.per > total)
        return 0;
    total *= ss;
    S.per *= ss;
    if (!spc ||
        spc & (spc - 1) || !res || !nfat || nfat > 2 || !S.per ||
        S.per > total / nfat)
        return 0;
    S.shift = (uint8_t)__builtin_ctzl(spc);
    S.cshift = S.shift + 9U;
    S.fat = res;
    S.copies = (uint8_t)nfat;
    S.root = res + nfat * S.per;
    S.root_n = (rootent * 32 + ss * 512 - 1) / (ss * 512) * ss;
    S.data = S.root + S.root_n;
    if (S.data >= total)
        return 0;
    S.nclus = (total - S.data) >> S.shift;
    S.maxc = S.nclus + 1;
    S.bits = S.nclus < 4085 ? 12 : S.nclus < 65525 ? 16 : 32;
    i = S.bits == 12 ? S.per * 512 / 3 * 2 : S.bits == 16 ? S.per << 8 : S.per << 7;
    if ((S.bits == 32) != !rootent || S.nclus + 2 > i)
        return 0;
    S.media = b[21];
    if (S.bits == 32) {
        S.rootc = rd32(b + 44) & 0x0FFFFFFF;
        if (rd16(b + 40) & 0x80) {
            if ((b[40] & 15U) >= nfat)
                return 0;
            S.fat += (b[40] & 15U) * S.per;
            S.copies = 1;
        }
        i = rd16(b + 48) * ss;
        S.info = i < res ? i : 0;
        b += 28;
    }
    *serial = b[38] == 0x29 ? rd32(b + 39) : 0;
    return !S.rootc || valid(S.rootc);
}

static void *mem(uint32_t n)
{
    void *p = chk_mem(n);
    if (!p)
        fatal("Zu wenig Arbeitsspeicher f\x81r die Pr\x81" "fung.\n");
    return p;
}

static void check(void)
{
    uint32_t serial, i, rest;

    if (!geometry(&serial))
        fatal("Der Bootsektor ist nicht lesbar oder beschreibt kein FAT-Dateisystem.\n");
    S.used = mem((S.maxc >> 5) * 4 + 4);
    S.aux = mem((S.maxc >> 5) * 4 + 4);
    i = S.nclus < MAXLIST ? S.nclus : MAXLIST;
    S.dirs = mem((i + 1) * sizeof *S.dirs);
    S.maxdir = i + 1;
    S.dups = mem(i * sizeof *S.dups);
    S.maxdup = i;
    for (i = 0; i < NWIN; i++)
        S.wtag[i] = NONE;
    S.dtag = S.lastdir = NONE;
    compare();
    S.dtag = NONE;
    S.dirs[0].first = S.rootc;
    S.ndir = 1;
    if (S.rootc) {
        memset(S.dirs[0].name, ' ', 11);
        S.dirs[0].n = claim(0, 0, S.rootc, 0, &rest);
        S.cdirs = S.dirs[0].n;
    }
    check_dirs(0);
    if (S.orphan) {
        problem();
        num(S.orphan, 0);
        chk_out(S.c.fix ? " verwaiste Teile langer Namen entfernt.\n"
                        : " verwaiste Teile langer Namen gefunden.\n");
    }
    check_files(0);
    free_tails();
    check_dups();
    check_lost();
    if (S.c.scan)
        surface();
    if (S.again) {
        flush();
        return;
    }
    if (S.badfat) {
        problem();
        chk_out("Teile der FAT waren nur in der Kopie lesbar.\n");
    }
    count();
    if (S.c.fix)
        finish();
    if (!S.errors)
        chk_out("Keine Fehler gefunden.\n");
    summary(serial);
}

int chk_fat(const struct chk *c)
{
    volatile int r = 3, again = 0;
nochmal:
    memset(&S, 0, sizeof S);
    S.c = *c;
    S.c.scan &= !again;
    if (!__builtin_setjmp(jump)) {
        check();
        r = S.left || (S.errors && !S.c.fix) ? 3 : S.errors;
    }
    chk_free(S.used);
    chk_free(S.aux);
    chk_free(S.dirs);
    chk_free(S.dups);
    if (S.again) {
        chk_out("Verzeichnisse waren besch\x84" "digt, die Pr\x81" "fung beginnt noch einmal.\n\n");
        again = 1;
        r = 3;
        goto nochmal;
    }
    return again && !r ? 1 : r;
}
