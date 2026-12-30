/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke umwandeln (CONVERT.EXE, AUTOCONV.EXE): aus jedem Dateisystem, das der
 * Kernel lesen kann, jedes, das er schreiben kann, ohne die Daten zu verschieben
 *
 * Beide Dateisysteme bedienen die Quellen des Kernels (fat.c, hpfs.c, ext.c, ntfs.c), hier in
 * Ring 3. Das alte wird nur gelesen. Das neue entsteht auf demselben Laufwerk mit den Quellen
 * von FORMAT, aber hinter einer Schicht, die auf alles aufpasst, was dem alten gehoert:
 *
 *   - Schreibt das neue auf eine Seite (4 KB) des alten, kommt sie in eine freie Seite, die
 *     Schattenseite; gelesen wird dann von dort. Nullen brauchen keine, nur einen Vermerk.
 *   - Alles andere geht gleich an seinen Platz, dem alten ist er egal.
 *
 * Eine Datei bekommt moeglichst genau die Cluster, in denen ihr Inhalt schon steht (cv_next);
 * wo das nicht geht (andere Grenzen, gepackt, im Verzeichnis gespeichert), wird kopiert.
 * Beginnen die Cluster des alten krumm und braucht das neue gerade (ext), faengt es bis zu
 * sieben Sektoren spaeter an (shift).
 *
 * Bis hier ist das alte unberuehrt, wer jetzt abbricht, hat es noch. Danach wird das neue
 * geprueft, und erst dann umgeschaltet: Die Liste "Seite, Schattenseite" kommt in freie
 * Seiten, dann in den Bootsektor eine Marke, die sie findet. Ab da gilt das neue. Die
 * Schattenseiten werden an ihren Platz kopiert, zuletzt der neue Bootsektor. Faellt
 * dazwischen der Strom aus, macht der Kernel beim Einhaengen damit weiter (fs.c), oder das
 * Programm in der Marke, wenn der Rechner von dem Laufwerk startet (boot/convboot.asm). */
#include "nkapi.h"
#include "conv.h"
#include "cvt.h"
#include "mkfat.h"
#include "chk.h"
#include "marke.h"
#include "bootcode.h"

#define ZERO   0xFFFFFFFFUL             /* statt Schattenseite: lauter Nullen */
#define NBUF   16                       /* Seiten je Auftrag */
#define PATHS  1024

struct cv {
    struct job j;
    uint32_t dsec, shift, np;           /* neues Laufwerk: Sektoren, Anfang, Seiten */
    uint32_t unit, end;                 /* neues: Sektoren je Cluster; altes: Anfang der ersten */
    /* je Seite ein Bit: gehoert dem alten; dem neuen; ist Schattenseite oder Liste */
    uint32_t *src, *busy, *shad, nbit;
    struct pair { uint32_t to, from; } *map;    /* Hash, to = ZERO: leer */
    uint32_t cap, nmap, next;
    uint32_t used;                      /* belegte Sektoren des alten */
    uint32_t files, dirs, copied;       /* copied: Sektoren */
    uint32_t links, special, attrs, names, renamed, bad;
    uint8_t  boot;                      /* AT-DOS startet davon */
    uint8_t  srck;                      /* K_* des alten, ext: K_EXT2 */
    uint8_t  sbits;                     /* des alten, bei FAT */
    uint8_t  type;                      /* fuer die Partitionstabelle */
    char     label[17];
    uint32_t nblob;
    uint8_t  blob[16384];               /* Startcode */
    uint32_t nlog;
    char     log[4096];
};
struct cv *cv_state;
#define C cv_state

uint32_t cv_seen;
struct vnode *cv_dst;
static uint8_t dst_io;                  /* chk_*, fmt_*: durch die Schicht */
static uint8_t still;
uint8_t fmt_buf[FMT_BUF * 512];
static uint32_t big[NBUF * 1024], one[1024], two[1024];

/* --- Meldungen --- */

void chk_out(const char *s)
{
    if (!still) {
        io_out(s);
        return;
    }
    for (; *s; s++)                     /* fuer den Fall, dass es schiefgeht */
        if (C->nlog < sizeof C->log - 1)
            C->log[C->nlog++] = *s;
}
static void show_log(void)
{
    C->log[C->nlog] = 0;
    io_out(C->log);
    C->nlog = 0;
}
static void number(uint32_t n, const char *text)
{
    char t[12], *p = t + 11;
    *p = 0;
    do
        *--p = (char)('0' + n % 10);
    while (n /= 10);
    io_out(p);
    io_out(text);
}
/* UTF-8 -> CP437 */
static void out_name(const char *s)
{
    char t[2] = { 0, 0 };
    uint32_t n = strlen(s);
    while (n) {
        t[0] = (char)uni_cp437(utf8_get(&s, &n));
        if (!t[0])
            t[0] = '?';
        io_out(t);
    }
}
static int fail(const char *s)
{
    io_out(s);
    return NK_E_ARG;
}

/* --- Bitmaps ------------------------------------------------------------ */

static int bit(const uint32_t *b, uint32_t p) { return (int)(b[p >> 5] >> (p & 31) & 1); }
static void set_bit(uint32_t *b, uint32_t p) { b[p >> 5] |= 1UL << (p & 31); }
static void clr_bit(uint32_t *b, uint32_t p) { b[p >> 5] &= ~(1UL << (p & 31)); }

static uint8_t sink;                    /* cv_used meint: 0 das alte, 1 das neue */

void cv_used(uint32_t sec, uint32_t n)
{
    uint32_t p, e;
    if (!sink) {                        /* zaehlt ab dem alten Anfang */
        C->used += n;
        if (sec + n <= C->shift)
            return;
        n -= sec < C->shift ? C->shift - sec : 0;
        sec = sec < C->shift ? 0 : sec - C->shift;
    }
    if (!n || sec >= C->dsec)
        return;
    if (n > C->dsec - sec)
        n = C->dsec - sec;
    for (p = sec >> 3, e = (sec + n - 1) >> 3; p <= e; p++)
        set_bit(sink ? C->busy : C->src, p);
}
int cv_busy(uint32_t sec, uint32_t n)
{
    uint32_t p = sec >> 3, e = (sec + n - 1) >> 3;
    for (; p <= e && p < C->np; p++)
        if (bit(C->src, p) || bit(C->shad, p))
            return 1;
    return 0;
}
uint32_t cv_busy32(uint32_t sec, uint32_t sh)
{
    uint32_t p = sec >> 3, i, w = 0, per;
    if (p >= C->np)
        return 0;
    if (sh == 3)
        return C->src[p >> 5] | C->shad[p >> 5];
    if (sh > 3) {
        for (i = 0; i < 32; i++)
            w |= (uint32_t)cv_busy(sec + (i << sh), 1UL << sh) << i;
        return w;
    }
    per = 8U >> sh;
    for (i = 0; i < 32; i += per, p++)
        if (p < C->np && (bit(C->src, p) || bit(C->shad, p)))
            w |= ((1UL << per) - 1) << i;
    return w;
}
void cv_mark(uint32_t sec, uint32_t n)
{
    uint8_t old = sink;
    sink = 1;
    cv_used(sec, n);
    sink = old;
}

/* --- die Schicht -------------------------------------------------------- */

static uint32_t slot(uint32_t p) { return (p * 0x9E3779B1UL) >> 7 & (C->cap - 1); }

static struct pair *find(uint32_t p)
{
    uint32_t i;
    for (i = slot(p); C->map[i].to != ZERO; i = (i + 1) & (C->cap - 1))
        if (C->map[i].to == p)
            return &C->map[i];
    return 0;
}
static struct pair *insert(uint32_t p, uint32_t from)
{
    struct pair *o = C->map;
    uint32_t i, n = C->cap;
    if ((C->nmap + 1) * 4 > C->cap * 3) {
        C->map = io_mem(n * 2 * sizeof *o);
        if (!C->map) {
            C->map = o;
            return 0;
        }
        memset(C->map, 0xFF, n * 2 * sizeof *o);
        C->cap = n * 2;
        C->nmap = 0;
        for (i = 0; i < n; i++)
            if (o[i].to != ZERO)
                insert(o[i].to, o[i].from);
    }
    for (i = slot(p); C->map[i].to != ZERO; i = (i + 1) & (C->cap - 1))
        ;
    C->map[i].to = p;
    C->map[i].from = from;
    C->nmap++;
    return &C->map[i];
}

/* Freie Seite fuer uns; ZERO = keine. Die letzte ist vielleicht nicht ganz da */
static uint8_t full;                    /* take() fand nichts mehr */
static uint32_t take(void)
{
    uint32_t n, w, p = C->next, np = C->dsec >> 3;
    for (n = 0; n <= np; ) {
        if (p >= np)
            p = 0;
        w = C->src[p >> 5] | C->shad[p >> 5] | C->busy[p >> 5];
        if (w == 0xFFFFFFFFUL) {
            n += 32 - (p & 31);
            p = (p | 31) + 1;
            continue;
        }
        if (!(w >> (p & 31) & 1)) {
            set_bit(C->shad, p);
            C->next = p + 1;
            return p;
        }
        n++;
        p++;
    }
    full = 1;
    return ZERO;
}

static int d_read(uint32_t sec, uint32_t n, void *b)
{
    return io_read(sec + C->shift, n, b) ? NK_E_IO : 0;
}
static int d_write(uint32_t sec, uint32_t n, const void *b)
{
    return io_write(sec + C->shift, n, b) ? NK_E_IO : 0;
}
static int zeros(const void *d, uint32_t n)
{
    const uint32_t *p = d;
    for (n /= 4; n; n--)
        if (*p++)
            return 0;
    return 1;
}

/* Das neue will Seite p selbst, sie ist aber Schattenseite */
static int move(uint32_t p)
{
    uint32_t i, q;
    int r;
    for (i = 0; i < C->cap && (C->map[i].to == ZERO || C->map[i].from != p); i++)
        ;
    if (i == C->cap)
        return NK_E_IO;
    q = take();
    if (q == ZERO)
        return NK_E_FULL;
    r = d_read(p << 3, 8, two);
    if (!r)
        r = d_write(q << 3, 8, two);
    C->map[i].from = q;
    clr_bit(C->shad, p);
    return r;
}

/* n Sektoren ab o in Seite p */
static int ov_page(uint32_t p, uint32_t o, uint32_t n, const uint8_t *d)
{
    struct pair *e;
    uint32_t q, all = p == C->np - 1 && C->dsec & 7 ? C->dsec & 7 : 8;
    int r = 0;
    if (bit(C->shad, p))
        r = move(p);
    if (r)
        return r;
    e = find(p);
    if (!e && !bit(C->src, p)) {
        set_bit(C->busy, p);
        return d_write((p << 3) + o, n, d);
    }
    if (e && e->from != ZERO)
        return d_write((e->from << 3) + o, n, d);
    if (n == all && zeros(d, n * 512))
        return e || insert(p, ZERO) ? 0 : NK_E_NOMEM;
    if (e && zeros(d, n * 512))
        return 0;
    memset(one, 0, sizeof one);
    if (!e && n < all)
        r = d_read(p << 3, all, one);
    if (r)
        return r;
    memcpy((uint8_t *)one + o * 512, d, n * 512);
    q = take();
    if (q == ZERO)
        return NK_E_FULL;
    if (e)
        e->from = q;
    else if (!insert(p, q))
        return NK_E_NOMEM;
    return d_write(q << 3, 8, one);
}

static int ov_write(uint32_t s, uint32_t n, const uint8_t *d)
{
    uint32_t k;
    int r = 0;
    if (s >= C->dsec || n > C->dsec - s)
        return NK_E_IO;
    while (!r && n) {
        /* so viel wie moeglich auf einmal: weder altes noch Schatten */
        for (k = 0; k < n; k += 8 - ((s + k) & 7)) {
            uint32_t p = (s + k) >> 3;
            if (bit(C->src, p) || bit(C->shad, p))
                break;
            set_bit(C->busy, p);
        }
        if (k > n)
            k = n;
        if (k)
            r = d_write(s, k, d);
        else {
            k = 8 - (s & 7) < n ? 8 - (s & 7) : n;
            r = ov_page(s >> 3, s & 7, k, d);
        }
        s += k;
        n -= k;
        d += k * 512;
    }
    return r;
}

static int ov_read(uint32_t s, uint32_t n, uint8_t *d)
{
    uint32_t k, from = 0, c;
    int r = 0;
    struct pair *e;
    if (s >= C->dsec || n > C->dsec - s)
        return NK_E_IO;
    while (!r && n) {
        e = find(s >> 3);
        from = e ? e->from : s >> 3;
        k = 8 - (s & 7);
        while (k < n && (e ? from != ZERO : 1)) {       /* am Stueck weiter */
            struct pair *f = find((s + k) >> 3);
            c = (s + k) >> 3;
            if ((f ? f->from : c) != from + c - (s >> 3))
                break;
            k += 8;
        }
        if (k > n)
            k = n;
        if (from == ZERO)
            memset(d, 0, k * 512);
        else
            r = d_read((from << 3) + (s & 7), k, d);
        s += k;
        n -= k;
        d += k * 512;
    }
    return r;
}

/* --- fuer die Kerne von CHKDSK und FORMAT --- */

int chk_read(uint32_t sec, uint32_t n, void *b)
{
    return dst_io ? ov_read(sec, n, b) : io_read(sec, n, b);
}
int chk_write(uint32_t sec, uint32_t n, const void *b)
{
    return dst_io ? ov_write(sec, n, b) : io_write(sec, n, b);
}
int chk_sync(void) { return dst_io ? 0 : io_sync(); }
int chk_yes(void)
{
    chk_out("J\n");
    return 1;
}
int fmt_read(uint32_t sec, uint32_t n, void *b) { return ov_read(sec, n, b); }
int fmt_write(uint32_t sec, uint32_t n, const void *b) { return ov_write(sec, n, b); }
int fmt_sync(void) { return 0; }
void fmt_progress(unsigned p) { (void)p; }

/* --- fuer die Dateisysteme des Kernels --- */

/* wie viele von n Sektoren ab sec am Stueck im Speicher liegen */
static uint32_t flat(void *const *pg, uint32_t sec, uint32_t n)
{
    uint32_t k = 8 - (sec & 7);
    while (k < n && (char *)pg[(sec + k) >> 3] == (char *)pg[sec >> 3] +
                                                  (((sec + k) >> 3) - (sec >> 3)) * PAGE_SIZE)
        k += 8;
    return k < n ? k : n;
}
static int dev_io(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec, int wr)
{
    int neu = b->kind != 0, r = 0;
    uint32_t s = (uint32_t)lba, k;
    if (lba + n > b->sectors)
        return NK_E_IO;
    for (; !r && n; n -= k, s += k, sec += k) {
        uint8_t *d = (uint8_t *)pg[sec >> 3] + (sec & 7) * 512;
        k = flat(pg, sec, n);
        if (wr)
            r = neu ? ov_write(s, k, d) : NK_E_IO;      /* das alte nie */
        else if (neu)
            r = ov_read(s, k, d);
        else {
            /* verstreute Seiten: ein Auftrag und verteilen */
            uint32_t i, m = n < NBUF * 8 ? n : NBUF * 8;
            if (k < m) {
                r = io_read(s, m, big) ? NK_E_IO : 0;
                for (i = 0; !r && i < m; i++)
                    memcpy((uint8_t *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512, big + i * 128, 512);
                k = m;
            } else
                r = io_read(s, k, d) ? NK_E_IO : 0;
        }
    }
    return r;
}
static int dev_read(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec)
{ return dev_io(b, lba, n, pg, sec, 0); }
static int dev_write(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg, uint32_t sec)
{ return dev_io(b, lba, n, pg, sec, 1); }
static int dev_flush(struct blkdev *b) { (void)b; return 0; }

static struct blkdev sdev = { .read = dev_read, .write = dev_write, .flush = dev_flush, .ro = 1 };
static struct blkdev ddev = { .read = dev_read, .write = dev_write, .flush = dev_flush, .kind = 9 };
static struct volume sv, dv;
static const struct cv_ops *sc, *dc;

static int mount(struct volume *v, struct blkdev *d, uint32_t sectors)
{
    static const struct fsnode meta = { .id = ID_META };
    int r;
    memset(v, 0, sizeof *v);
    v->dev = d;
    d->sectors = v->sectors = sectors;
    v->letter = C->j.drive;
    v->spt = (uint8_t)C->j.spt;
    v->heads = C->j.heads;
    list_init(&v->dirty);
    list_init(&v->mdirty);
    list_init(&v->changed);
    v->meta = vnode_get(v, &meta);
    r = v->meta ? fs_mount(v) : NK_E_NOMEM;
    return r;
}
static const struct cv_ops *ops_of(const struct volume *v)
{
    return v->fs == &hpfs_ops ? &hpfs_cv : v->fs == &ext_ops ? &ext_cv :
           v->fs == &ntfs_ops ? &ntfs_cv : v->fs == &fat_ops ? &fat_cv : 0;
}

/* --- Inhalt der Dateien ------------------------------------------------- */

static struct vnode *sf;                /* die Datei des alten */
static uint32_t cnt, at;                /* Sektoren: gebraucht, schon da */
static uint32_t su, sbase, du, dbase;   /* Sektoren je Cluster, Anfang des ersten */
static uint32_t win_i, win_n;           /* Seiten von sf in win */
static uint8_t *win;
static uint8_t *obuf;                   /* noch zu schreiben: on Sektoren nach os */
static uint32_t os, on;
static uint32_t done, last_pct;

static int window(uint32_t idx)
{
    void *pg[NBUF];
    uint32_t end = (cnt + 7) >> 3, i;
    int r;
    if (idx - win_i < win_n)
        return 0;
    win_n = 0;
    win_i = idx;
    for (i = 0; i < NBUF && idx + i < end; i++)
        pg[i] = win + i * PAGE_SIZE;
    r = sf->vol->fs->read(sf, idx, i, pg);
    win_n = r ? 0 : i;
    return r;
}
static int flush_out(void)
{
    uint32_t i;
    int r = on ? ov_write(os, on, obuf) : 0;
    for (i = 0; !r && i < on; i++)
        cache_patch(&dv, os + i, obuf + i * 512);
    C->copied += on;
    on = 0;
    return r;
}

uint32_t cv_next(uint32_t *n)
{
    uint32_t run = 0, s, d, k;
    if (at >= cnt) {                    /* mehr, als die Datei braucht */
        return 0;
    }
    s = sc->map(sf, at, &run);
    k = 128 / du + !(128 / du);
    if (!s) {
        *n = *n < k ? *n : k;
        return 0;
    }
    d = s - C->shift;
    if (s < C->shift + dbase || (d - dbase) & (du - 1) || run < du || d + du > C->dsec) {
        k = (run + du - 1) / du;
        *n = *n < k ? *n : k;
        return 0;
    }
    k = run / du;
    if (k > (C->dsec - d) / du)
        k = (C->dsec - d) / du;
    *n = *n < k ? *n : k;
    return d;
}

int cv_got(uint32_t sec, uint32_t n, int same)
{
    int r = 0;
    n *= du;
    if (!same)
        cv_mark(sec, n);
    for (; !r && !same && n; n--, sec++, at++) {
        if (on && (on == NBUF * 8 || sec != os + on))
            r = flush_out();
        if (!on)
            os = sec;
        if (at < cnt) {
            if (!r)
                r = window(at >> 3);
            if (!r)
                memcpy(obuf + on * 512, win + (((at >> 3) - win_i) << PAGE_SHIFT) + (at & 7) * 512, 512);
        } else
            memset(obuf + on * 512, 0, 512);
        on++;
    }
    at += n;
    return r;
}

static void progress(uint32_t n)
{
    uint32_t p, all = C->used;
    done += n;
    p = all < 1000 ? 100 : done / (all / 100);
    if (p > 99)
        p = 99;
    if (p != last_pct) {
        last_pct = p;
        io_out("\r");
        number(p, " Prozent");
    }
}

static int commit(int force)
{
    int r;
    if (!force && cache_ndirty() < C->j.pages / 4 && kern_inuse < C->j.pages - C->j.pages / 4)
        return 0;
    r = cache_flush(&dv);
    return r ? r : dv.fs->commit(&dv);
}

static int copy_file(struct vnode *s, struct vnode *d)
{
    const struct fs_ops *fs = dv.fs;
    uint32_t i, n;
    int r;

    cnt = (s->n.size >> 9) + ((s->n.size & 511) != 0);
    at = win_n = 0;
    sf = s;
    if (cnt) {
        cv_dst = d;
        r = fs->prepare(&dv);
        if (!r)
            r = fs->extend(d, s->n.size);
        cv_dst = 0;
        if (!r)
            r = flush_out();
        on = 0;
        if (r)
            return r;
        d->n.size = s->n.size;
        if (at < cnt) {                 /* steht nicht in Clustern (NTFS) */
            void *pg[1];
            for (i = at >> 3, n = (cnt + 7) >> 3; !r && i < n; i++) {
                r = window(i);
                pg[0] = win + (i - win_i) * PAGE_SIZE;
                if (!r)
                    r = fs->write(d, i, 1, pg);
            }
        } else if (dc == &ntfs_cv)
            d->n.extra = d->n.size;     /* alles davon ist gueltig */
        if (r)
            return r;
    }
    progress(cnt);
    return 0;
}

/* --- Namen -------------------------------------------------------------- */

/* Name fuer das neue; 1 = musste geaendert werden */
static int name_for(const char *s, char *d, uint32_t nr)
{
    uint32_t n = strlen(s), l = 0, dot = 0, k, i;
    int ch = nr != 0;
    char num[12];
    while (n && l < FS_NAME - 24) {
        uint16_t u = utf8_get(&s, &n);
        if (u < 32 || u == 0xFFFD || u == '\\' || u == '/' || u == ':' || u == '*' || u == '?' || u == '"' ||
            u == '<' || u == '>' || u == '|' || (C->j.kind == K_HPFS && !uni_cp437(u)) ||
            (!n && (u == '.' || u == ' '))) {
            u = '_';
            ch = 1;
        }
        if (u == '.')
            dot = l;
        l += utf8_put(d + l, u);
    }
    if (nr) {                           /* NAME~2.TXT */
        if (!dot)
            dot = l;
        k = 0;
        num[k++] = '~';
        if (nr > 99)
            num[k++] = (char)('0' + nr / 100 % 10);
        if (nr > 9)
            num[k++] = (char)('0' + nr / 10 % 10);
        num[k++] = (char)('0' + nr % 10);
        for (i = l; i > dot; i--)
            d[i - 1 + k] = d[i - 1];
        memcpy(d + dot, num, k);
        l += k;
    }
    d[l] = 0;
    return ch;
}

/* --- Baum --------------------------------------------------------------- */

static char path[PATHS], nam[FS_NAME], neu[FS_NAME];

static int say(const char *what, int r)
{
    io_out("\r");
    io_out(what);
    out_name(path);
    io_out("\n");
    return r;
}
static int same(const char *a, const char *b)
{
    for (; *a && *a == *b; a++, b++)
        ;
    return *a == *b;
}

static int walk(struct vnode *s, struct vnode *d, uint32_t len, uint32_t depth)
{
    const struct fs_ops *fs = dv.fs;
    struct vnode *vs, *vd;
    struct fsnode a, b;
    uint32_t pos = 0, k, nr, attr;
    int r, ren;

    for (;;) {
        cv_seen = 0;
        r = sv.fs->readdir(s, &pos, &a, nam);
        if (r == NK_E_NOTFOUND)
            return 0;
        if (r)
            return say("Verzeichnis nicht lesbar: \\", r);
        k = strlen(nam);
        if (len + k + 2 > PATHS || depth > 60)
            return say("Zu tief verschachtelt: \\", NK_E_ARG);
        memcpy(path + len, nam, k + 1);
        if (a.attr & NKA_DIR && !(cv_seen & (CV_LINK | CV_SPECIAL)) && !depth && C->srck == K_EXT2 &&
            same(nam, "lost+found")) {  /* nur mitnehmen, wenn etwas darin liegt */
            struct fsnode c;
            uint32_t p = 0;
            vs = vnode_get(&sv, &a);
            r = vs ? sv.fs->readdir(vs, &p, &c, neu) : NK_E_NOMEM;
            if (vs)
                vnode_put(vs);
            if (r == NK_E_NOTFOUND)
                continue;
        }
        if (C->srck == K_FAT && !depth && (same(nam, "EA DATA. SF") || same(nam, "WP ROOT. SF"))) {
            C->attrs++;
            continue;
        }
        if (cv_seen & (CV_LINK | CV_SPECIAL)) {
            if (cv_seen & CV_LINK)
                C->links++;
            else
                C->special++;
            if (C->j.verbose || (C->links + C->special < 10 && !C->j.noea))
                say(cv_seen & CV_LINK ? "Verweis: \\" : "Ger\x84tedatei: \\", 0);
            continue;
        }
        C->attrs += (cv_seen & CV_ATTR) != 0;
        C->names += (cv_seen & CV_NAMES) != 0;
        vs = vnode_get(&sv, &a);
        if (!vs)
            return NK_E_NOMEM;
        if (!(a.attr & NKA_DIR) && sv.fs->open) {
            r = sv.fs->open(vs, 0);
            if (r) {
                vnode_put(vs);
                if (C->bad++ < 10)
                    say("Kann AT-DOS nicht lesen: \\", 0);
                continue;
            }
        }
        attr = a.attr & (NKA_DIR | NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE);
        r = fs->prepare(&dv);
        for (nr = 0; !r; nr = nr ? nr + 1 : 2) {
            ren = name_for(nam, neu, nr);
            r = fs->create(d, neu, strlen(neu), attr, &b);
            if (r != NK_E_EXISTS)
                break;
            r = attr & NKA_DIR ? fs->lookup(d, neu, strlen(neu), &b) : 0;
            if (attr & NKA_DIR && !r && b.attr & NKA_DIR && same(nam, "lost+found"))
                break;
            if (nr == 999)
                r = NK_E_EXISTS;
        }
        vd = 0;
        if (!r && !(vd = vnode_get(&dv, &b)))
            r = NK_E_NOMEM;
        if (!r && ren) {
            C->renamed++;
            if (C->j.verbose || C->renamed < 10) {
                say("Neuer Name: \\", 0);
                io_out("  -> ");
                out_name(neu);
                io_out("\n");
            }
        }
        if (!r && a.attr & NKA_DIR) {
            C->dirs++;
            path[len + k] = '\\';
            path[len + k + 1] = 0;
            r = walk(vs, vd, len + k + 1, depth + 1);
            path[len + k] = 0;
        } else if (!r) {
            C->files++;
            r = copy_file(vs, vd);
        }
        if (!r) {
            vd->n.mtime = vs->n.mtime;
            vd->n.attr = attr;
            vnode_changed(vd);
            r = commit(0);
        }
        vnode_put(vs);
        if (vd)
            vnode_put(vd);
        if (r && r != NK_E_FULL)
            return r == NK_E_ARG ? r : say(r == NK_E_IO ? "Lese- oder Schreibfehler: \\" :
                       r == NK_E_NOMEM ? "Zu wenig Arbeitsspeicher: \\" : "Geht nicht: \\", NK_E_ARG);
        if (r)
            return r;
    }
}

/* Datei des alten nach C->blob; 0 = gut */
static int load(const char *p)
{
    struct vnode *vn = sv.root, *t;
    struct fsnode n;
    uint32_t k, i;
    int r = 0;
    vnode_ref(vn);
    for (; *p; p += k + (p[k] != 0)) {
        for (k = 0; p[k] && p[k] != '/'; k++)
            ;
        r = sv.fs->lookup(vn, p, k, &n);
        t = r ? 0 : vnode_get(&sv, &n);
        vnode_put(vn);
        if (!t)
            return r ? r : NK_E_NOMEM;
        vn = t;
    }
    C->nblob = vn->n.size;
    if (vn->n.attr & NKA_DIR || !C->nblob || C->nblob > sizeof C->blob)
        r = NK_E_FORMAT;
    sf = vn;
    cnt = (vn->n.size + 511) >> 9;
    win_n = 0;
    for (i = 0; !r && i < cnt; i += 8) {
        r = window(i >> 3);
        if (!r)
            memcpy(C->blob + i * 512, win + ((i >> 3) - win_i) * PAGE_SIZE,
                   sizeof C->blob - i * 512 < PAGE_SIZE ? sizeof C->blob - i * 512 : PAGE_SIZE);
    }
    win_n = 0;
    vnode_put(vn);
    return r;
}

/* --- die Schritte, jeder mit frischen Variablen ------------------------- */

static int check(int neu)
{
    struct chk c = { .drive = C->j.drive, .stamp = C->j.stamp, .free_kb = C->j.free_kb };
    int r;
    dst_io = (uint8_t)neu;
    still = 1;
    c.sectors = neu ? C->dsec : C->j.sectors;
    c.fix = !neu;
    c.verbose = 0;
    dos_start(c.sectors, C->j.hidden + (neu ? C->shift : 0), C->j.stamp);
    r = chk_any(&c);
    dos_end();
    return r;
}
static int check_old(void) { return check(0); }
static int check_new(void) { return check(1); }

/* Was steht hier, und was geht? Fuellt srck, su, sbase, label in C */
static int look(void)
{
    static const struct { const char *t; uint8_t k; } t[] = {
        { "FAT", K_FAT }, { "NTFS", K_NTFS }, { "HPFS", K_HPFS }, { "EXT", K_EXT2 },
    };
    uint32_t i, k;
    struct fsnode n;
    int r;
    kern_start(&C->j);
    r = mount(&sv, &sdev, C->j.sectors);
    sc = r ? 0 : ops_of(&sv);
    if (!sc)
        return fail("Auf dem Laufwerk ist kein Dateisystem, das sich umwandeln l\x84\xE1t.\n");
    for (i = 0; i < 4; i++) {
        for (k = 0; t[i].t[k] && sv.type[k] == t[i].t[k]; k++)
            ;
        if (!t[i].t[k])
            C->srck = t[i].k;
    }
    C->sbits = sv.type[3] == '3' ? 32 : sv.type[4] == '6' ? 16 : 12;
    for (i = 0; i < 11 && sv.label[i]; i++)
        C->label[i] = sv.label[i];
    while (i && C->label[i - 1] == ' ')
        i--;
    C->label[i] = 0;
    sc->unit(&sv, &sbase);
    su = sc->unit(&sv, &sbase);
    C->unit = su;                       /* fuer cv_main */
    C->end = sbase;
    C->boot = !sv.fs->lookup(sv.root, "ATDOS.SYS", 9, &n);
    win = chk_mem(NBUF * PAGE_SIZE);
    if (!win)
        return NK_E_NOMEM;
    if (C->boot && C->j.kind != K_FAT &&
        load(C->j.kind == K_NTFS ? "DOS/SYSTEM/NTFSBOOT.BIN" :
             C->j.kind == K_HPFS ? "DOS/SYSTEM/HPFSBOOT.BIN" : "DOS/SYSTEM/EXTBOOT.BIN"))
        return fail("Der Startcode fehlt in \\DOS\\SYSTEM (NTFSBOOT.BIN, HPFSBOOT.BIN, EXTBOOT.BIN).\n");
    C->used = 0;
    sink = 0;
    return sc->used(&sv);
}

/* Das neue Laufwerk anlegen, mit der Bezeichnung des alten */
static int format(void)
{
    static struct fmt f;
    const char *e;
    int r;
    dst_io = 1;
    still = 1;
    dos_start(C->dsec, C->j.hidden + C->shift, C->j.stamp);
    if (C->j.kind == K_HPFS)
        r = fmt_hpfs((unsigned)(C->j.drive - 'A'), 1, C->label, 0);
    else if (C->j.kind >= K_EXT2) {
        ext_bsize(C->unit == 2 ? 10 : 12);
        r = fmt_ext((unsigned)(C->j.drive - 'A'), C->j.kind - K_EXT2, 1, C->label, 0);
    } else {
        f.sectors = C->dsec;
        f.hidden = C->j.hidden;
        f.heads = C->j.heads;
        f.spt = C->j.spt;
        f.quick = 1;
        f.stamp = C->j.stamp;
        f.serial = (C->j.stamp ^ C->j.time * 0x9E3779B1UL) | 1;
        memcpy(f.label, C->label, 11);
        if (C->j.kind == K_NTFS) {
            f.spc = C->unit;
            e = ntfs_plan(&f);
            if (!e)
                e = fmt_ntfs(&f);
        } else {
            f.bits = C->j.bits;
            f.want = (uint8_t)C->unit;
            f.mod = (uint8_t)(C->unit > 8 ? C->unit : 8);
            f.phase = (uint8_t)(C->end & (f.mod - 1U));
            e = fmt_plan(&f);
            if (!e)
                e = fmt_fat(&f);
        }
        if (e)
            chk_out(e);
        r = e != 0;
    }
    dos_end();
    dst_io = 0;
    still = 0;
    return !r ? 0 : full ? NK_E_FULL : NK_E_FORMAT;
}

static int build(void)
{
    uint32_t i;
    int r;
    kern_start(&C->j);
    memset(C->src, 0, C->nbit);
    memset(C->busy, 0, C->nbit);
    memset(C->shad, 0, C->nbit);
    memset(C->map, 0xFF, C->cap * sizeof *C->map);
    C->nmap = C->used = C->files = C->dirs = C->copied = 0;
    C->links = C->special = C->attrs = C->names = C->renamed = C->bad = 0;
    C->next = C->np / 8;
    win = chk_mem(NBUF * PAGE_SIZE);
    obuf = chk_mem(NBUF * PAGE_SIZE);
    if (!win || !obuf)
        return NK_E_NOMEM;
    r = mount(&sv, &sdev, C->j.sectors);
    if (r)
        return r;
    sc = ops_of(&sv);
    su = sc->unit(&sv, &sbase);
    sink = 0;
    r = sc->used(&sv);
    set_bit(C->src, 0);                 /* die Marke, siehe unten */
    if (!r)
        r = format();
    if (!r)
        r = mount(&dv, &ddev, C->dsec);
    if (r)
        return r == NK_E_FORMAT ? NK_E_ARG : r;
    dc = ops_of(&dv);
    du = dc->unit(&dv, &dbase);
    sink = 1;
    r = dc->used(&dv);
    for (i = 0; !r && i < C->np; i++)   /* angelegt, aber nie beschrieben */
        if (bit(C->busy, i) && bit(C->shad, i))
            r = move(i);
    if (r)
        return r;
    last_pct = 100;
    progress(0);
    r = walk(sv.root, dv.root, 0, 0);
    if (!r)
        r = commit(1);
    if (!r)
        r = dv.fs->commit(&dv);         /* was der erste freigab */
    if (r)
        return r;
    dv.fs->clean(&dv);
    r = dv.failed ? NK_E_IO : 0;
    dv.fs->unmount(&dv);
    cache_forget(&dv);
    if (!r && find(0) == 0) {           /* kann nicht sein: Sektor 0 schreibt jedes FORMAT */
        r = ov_read(0, 8, (uint8_t *)big);
        if (!r)
            r = ov_write(0, 8, (uint8_t *)big);
    }
    return r;
}

/* Startcode hinter den BPB */
static int boot(void)
{
    static uint8_t b[512];
    uint32_t i, keep = C->j.kind == K_FAT ? 0x3E : C->j.kind == K_NTFS ? 0x54 : 62;
    const uint8_t *q = C->blob;
    int r;
    dst_io = 1;
    r = chk_read(0, 1, b);
    if (r)
        return r;
    if (C->j.kind >= K_EXT2) {
        if (!C->boot)
            return 0;
        still = 1;
        dos_start(C->dsec, C->j.hidden + C->shift, C->j.stamp);
        dos_file(C->blob, C->nblob);
        r = boot_ext((unsigned)(C->j.drive - 'A'), "EXTBOOT.BIN");
        dos_end();
        return r;
    }
    if (C->boot && C->j.kind == K_FAT) {
        int f32 = b[82] == 'F' && b[83] == 'A';
        q = f32 ? boot_32 : boot_hd;
        keep = f32 ? 0x5A : 0x3E;
        if (f32 && chk_write(2, 1, boot_32b))
            return NK_E_IO;
    } else if (C->boot && (C->nblob < 8192 || chk_write(1, 15, C->blob + 512)))
        return NK_E_IO;
    if (C->boot) {
        for (i = 0; i < 512; i++)
            if (i < 3 || i >= keep)
                b[i] = q[i];
    }
    b[24] = (uint8_t)C->j.spt;
    b[25] = 0;
    b[26] = (uint8_t)C->j.heads;
    b[27] = (uint8_t)(C->j.heads >> 8);
    for (i = 0; i < 4; i++)
        b[28 + i] = (uint8_t)((C->j.hidden + C->shift) >> (i * 8));
    r = chk_write(0, 1, b);
    if (!r && C->j.kind == K_FAT && b[82] == 'F' && b[50])
        r = chk_write(b[50], 1, b);
    if (!r && C->j.kind == K_NTFS)      /* die Kopien */
        r = chk_write(C->dsec - 1, 1, b) || chk_write((C->dsec - 1) / b[13] / 2 * b[13], 1, b);
    return r;
}

/* --- Umschalten --------------------------------------------------------- */

static void down(struct pair *a, uint32_t i, uint32_t n)
{
    for (;;) {
        uint32_t k = 2 * i + 1, t, f;
        if (k >= n)
            return;
        if (k + 1 < n && a[k + 1].to > a[k].to)
            k++;
        if (a[k].to <= a[i].to)
            return;
        t = a[k].to, f = a[k].from;
        a[k].to = a[i].to, a[k].from = a[i].from;
        a[i].to = t, a[i].from = f;
        i = k;
    }
}

static int m_rd(void *x, uint32_t s, uint32_t n, void *d) { (void)x; return io_read(s, n, d); }
static int m_wr(void *x, uint32_t s, uint32_t n, const void *d) { (void)x; return io_write(s, n, d); }
static int m_sync(void *x) { (void)x; return io_sync(); }

/* Ab der Marke zaehlt das neue. 1 = vorher gescheitert, 2 = danach */
static int switch_over(void)
{
    static const struct marke_io io = { m_rd, m_wr, m_sync, 0 };
    static uint8_t sec[512] __attribute__((aligned(4)));
    struct marke *m = (struct marke *)(sec + MARKE_AT);
    struct liste *l = (struct liste *)two;
    struct pair *a = C->map;
    uint32_t i, n, k, p, t, f, first = ZERO, zero = find(0)->from;
    int r = 0;

    for (i = n = 0; i < C->cap; i++)    /* zusammenschieben, ohne Seite 0 */
        if (a[i].to != ZERO && a[i].to) {
            t = a[i].to, f = a[i].from;
            a[i].to = ZERO;
            a[n].to = t;
            a[n++].from = f;
        }
    for (i = n / 2; i--;)               /* der Reihe nach, wegen der Koepfe */
        down(a, i, n);
    for (i = n; i > 1;) {
        t = a[--i].to, f = a[i].from;
        a[i].to = a[0].to, a[i].from = a[0].from;
        a[0].to = t, a[0].from = f;
        down(a, 0, i);
    }
    for (i = n; !r && i;) {             /* von hinten: jede Seite nennt die naechste */
        k = (i - 1) % LISTE_N + 1;
        i -= k;
        p = take();
        if (p == ZERO)
            return 1;
        memset(l, 0, sizeof *l);
        l->magic = LISTE_MAGIC;
        l->next = first;
        l->n = k;
        memcpy(l->e, a + i, k * 8);
        l->sum = marke_sum(two, 1024);
        r = d_write(p << 3, 8, two);
        first = p;
    }
    if (r || io_sync())
        return 1;
    memcpy(sec, conv_boot, 512);
    m->phase = m->sum = 0;
    m->start = C->j.hidden;
    m->shift = C->shift;
    m->first = first;
    m->zero = zero;
    m->sectors = C->dsec;
    m->sum = marke_sum((uint32_t *)m, sizeof *m / 4);
    if (!C->shift && C->type && io_table(C->j.hidden, C->j.hidden, C->type))
        io_out("Hinweis: Der Partitionstyp lie\xE1 sich nicht anpassen.\n");
    if (io_write(0, 1, sec) || io_sync())
        return 2;
    r = marke_run(&io, sec, (struct liste *)two, (uint8_t *)one);
    if (!r && C->shift && io_table(C->j.hidden, C->j.hidden + C->shift, C->type))
        io_out("Hinweis: Die Partitionstabelle lie\xE1 sich nicht anpassen; andere Betriebssysteme\n"
               "finden das Laufwerk nicht.\n");
    return r ? 2 : 0;
}

/* --- alles zusammen ----------------------------------------------------- */

static uint32_t kb(uint32_t sec) { return sec >> 1; }

/* Versuch nr: Clustergroesse und Anfang. 0 = kein weiterer */
static int plan(uint32_t nr, uint32_t scl, uint32_t base)
{
    uint32_t big8 = C->j.sectors >= 1048576UL ? 8 : 2, u;
    C->shift = 0;
    if (C->j.kind == K_HPFS) {
        if (nr)                         /* kleiner als ein Sektor geht nicht */
            return 0;
        C->unit = 1;
    } else if (C->j.kind >= K_EXT2) {
        /* erst ohne Verschieben, wenn reichlich Platz fuer Kopien ist */
        u = base & (big8 - 1) && scl >= big8;
        if (!u && !nr)
            C->unit = big8;
        else if (u && nr < 2) {
            C->unit = big8;
            C->shift = nr || C->used > C->j.sectors / 5 * 2 ? base & (big8 - 1) : 0;
            if (nr && C->used > C->j.sectors / 5 * 2)
                return 0;
        } else if (big8 == 8 && nr == 1U + u) {
            C->unit = 2;
            C->shift = scl >= 2 ? base & 1 : 0;
        } else
            return 0;
    } else if (C->j.kind == K_NTFS) {
        u = C->j.sectors >> 11;
        for (u = u < 512 ? 1 : u < 2048 ? 2 : 8; u > 1 && scl > 1 && (scl % u || base % u);)
            u >>= 1;
        C->unit = u >> nr;
        return C->unit != 0;
    } else {
        static struct fmt f;            /* fragt mkfat.c nach der ueblichen Groesse */
        const char *e;
        memset(&f, 0, sizeof f);
        f.sectors = C->j.sectors;
        f.bits = C->j.bits;
        e = fmt_plan(&f);
        if (e) {
            io_out(e);
            return -1;
        }
        C->j.bits = f.bits;
        if (scl > 1 && f.spc > scl)
            f.spc = scl;
        C->unit = f.spc >> nr;
        if (!C->unit)
            return 0;
        f.sectors = C->j.sectors;
        f.want = (uint8_t)C->unit;
        f.mod = (uint8_t)(C->unit > 8 ? C->unit : 8);
        f.phase = (uint8_t)(base & (f.mod - 1U));
        if (fmt_plan(&f)) {             /* so klein geht es mit diesem FAT nicht */
            if (nr)
                return 0;
            C->unit = f.spc;
            f.want = 0;
            if (fmt_plan(&f))
                return 0;
            C->unit = f.spc;
        }
    }
    return 1;
}

static int losses(void)
{
    uint32_t n = C->links + C->special + C->attrs;
    if (C->bad) {
        number(C->bad, " Dateien kann AT-DOS nicht lesen (ab 4 GB, verschl\x81sselt, nur online).\n"
               "Ohne sie wird nicht umgewandelt.\n");
        return 1;
    }
    if (C->links)
        number(C->links, " Verweise (symbolische Links) entfallen.\n");
    if (C->special)
        number(C->special, " Ger\x84tedateien entfallen.\n");
    if (C->attrs)
        number(C->attrs, " Dateien verlieren erweiterte Attribute.\n");
    if (C->names)
        number(C->names, " Namen zeigten auf gemeinsame Dateien, jeder bekommt eine eigene.\n");
    if (C->renamed)
        number(C->renamed, " Namen mu\xE1ten ge\x84ndert werden.\n");
    if (n && !C->j.noea)
        io_out("Mit /NOEA wird trotzdem umgewandelt.\n");
    return n && !C->j.noea;
}

int cv_main(struct job *j)
{
    static const char *const names[] = { "FAT", "NTFS", "HPFS", "ext2", "ext3", "ext4" };
    static const char same_as[] = "Das Laufwerk wurde nicht ver\x84ndert.\n";
    uint32_t nr, scl, base, n;
    int r;

    cv_state = io_mem(sizeof *cv_state);
    if (!C) {
        io_out("Zu wenig Arbeitsspeicher.\n");
        return 1;
    }
    memcpy(&C->j, j, sizeof *j);
    C->np = (j->sectors + 7) >> 3;
    C->nbit = ((C->np + 31) >> 5) * 4 + 4;
    C->src = io_mem(C->nbit);
    C->busy = io_mem(C->nbit);
    C->shad = io_mem(C->nbit);
    C->cap = 4096;
    C->map = io_mem(C->cap * sizeof *C->map);
    if (!C->src || !C->busy || !C->shad || !C->map) {
        io_out("Zu wenig Arbeitsspeicher.\n");
        return 1;
    }
    io_out("Laufwerk wird gepr\x81" "ft ...\n");
    r = io_run(check_old);
    if (r)
        show_log();
    if (r > 1) {
        io_out("Das Laufwerk hat Fehler - zuerst CHKDSK mit /F.\n");
        io_out(same_as);
        return 1;
    }
    C->nlog = 0;
    C->dsec = j->sectors;               /* fuer cv_used */
    r = io_run(look);
    scl = C->unit;
    base = C->end;
    if (!r && (C->srck == K_EXT2 ? j->kind >= K_EXT2 : j->kind == C->srck && (j->kind != K_FAT || !j->bits || j->bits == C->sbits)))
        r = fail("Das Laufwerk hat dieses Dateisystem schon.\n");
    if (r) {
        io_out(same_as);
        return 1;
    }
    for (nr = 0;; nr++) {
        C->j.bits = j->bits;
        r = plan(nr, scl, base);
        if (r <= 0) {
            if (!r)
                io_out("Zu wenig freier Platz zum Umwandeln.\n");
            io_out(same_as);
            return 1;
        }
        C->dsec = j->sectors - C->shift;
        C->np = (C->dsec + 7) >> 3;
        C->nlog = 0;
        if (!nr) {
            io_out("Umwandeln in ");
            io_out(names[j->kind]);
            io_out(" ...\n");
        }
        r = io_run(build);
        if (r != NK_E_FULL)
            break;
    }
    io_out("\r");
    if (r) {
        show_log();
        if (r == NK_E_NOMEM)
            io_out("Zu wenig Arbeitsspeicher.\n");
        else if (r == NK_E_IO)
            io_out("Lese- oder Schreibfehler.\n");
        io_out(same_as);
        return 1;
    }
    if (losses()) {
        io_out(same_as);
        return 1;
    }
    C->nlog = 0;
    r = io_run(boot);
    if (!r) {
        io_out("Ergebnis wird gepr\x81" "ft ...\n");
        r = io_run(check_new);
    }
    if (r) {
        show_log();
        io_out("Das neue Dateisystem hat die Pr\x81" "fung nicht bestanden.\n");
        io_out(same_as);
        return 1;
    }
    C->type = j->kind >= K_EXT2 ? 0x83 : j->kind != K_FAT ? 7 : 0;
    if (j->kind == K_FAT) {
        n = j->hidden + j->sectors > 1023UL * 255 * 63;
        C->type = C->j.bits == 32 ? n ? 0x0C : 0x0B : n ? 0x0E : C->j.bits == 12 && j->sectors < 65536 ? 1 :
                  j->sectors < 65536 ? 4 : 6;
    }
    io_out("Umschalten ...\n");
    r = io_run(switch_over);
    if (r) {
        io_out(r == 1 ? same_as :
               "Schreibfehler beim Umschalten. Der n\x84" "chste Start setzt es fort.\n");
        return r;
    }
    number(C->files, " Dateien und ");
    number(C->dirs, " Verzeichnisse umgewandelt, ");
    number(kb(C->copied), " KB davon kopiert.\n");
    return 0;
}

#if __STDC_HOSTED__
/* fuer convtest.py: alles, was auf dem Laufwerk steht */
extern int printf(const char *, ...);
static int list_dir(struct vnode *d, uint32_t len)
{
    struct fsnode n;
    uint32_t pos = 0, i, k, c, b;
    int r;
    while (!(r = sv.fs->readdir(d, &pos, &n, path + len))) {
        struct vnode *vn = vnode_get(&sv, &n);
        k = strlen(path + len);
        if (n.attr & NKA_DIR) {
            printf("D 0 0 %u %x %s\n", n.mtime, n.attr, path);
            path[len + k] = '/';
            r = list_dir(vn, len + k + 1);
        } else if (sv.fs->open && (r = sv.fs->open(vn, 0)) != 0) {
            printf("N %d 0 0 0 %s\n", r, path);
            r = 0;
        } else {
            sf = vn;
            cnt = (vn->n.size + 511) >> 9;
            win_n = 0;
            for (c = ~0UL, i = 0; !r && i < vn->n.size; i++) {
                if (!(i & 4095))
                    r = window(i >> 12);
                for (c ^= win[i - (win_i << 12)], b = 0; b < 8; b++)
                    c = c & 1 ? c >> 1 ^ 0xEDB88320UL : c >> 1;
            }
            printf("F %u %08x %u %x %s\n", vn->n.size, ~c, vn->n.mtime, vn->n.attr, path);
        }
        vnode_put(vn);
        if (r)
            return r;
    }
    return r == NK_E_NOTFOUND ? 0 : r;
}
static int list(void)
{
    int r;
    kern_start(&C->j);
    win = chk_mem(NBUF * PAGE_SIZE);
    r = mount(&sv, &sdev, C->j.sectors);
    if (!r)
        printf("V %s [%s]\n", sv.type, sv.label);
    r = r ? r : list_dir(sv.root, 0);
    if (r)
        printf("FEHLER %d\n", r);
    return r;
}
int cv_list(struct job *j)
{
    cv_state = io_mem(sizeof *cv_state);
    memcpy(&C->j, j, sizeof *j);
    return io_run(list);
}
#endif
