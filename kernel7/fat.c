/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - FAT12, FAT16 und FAT32 mit langen Namen
 *
 * FAT und Verzeichnisse liest es ueber den Cache des rohen Laufwerks
 * (volume.meta), Dateiinhalte direkt in deren Seiten, zusammenhaengende
 * Stuecke mit einem Auftrag. Alles laeuft unter volume.lock.
 *
 * Geschrieben wird erst in commit, in dieser Reihenfolge: Daten, belegte
 * Cluster in beiden FATs, Verzeichnisse, zuletzt freigegebene Cluster. Faellt
 * der Strom dazwischen aus, bleiben hoechstens Cluster uebrig, die zu keiner
 * Datei gehoeren; nie zeigt ein Eintrag auf Fremdes. Geloeschtes ist deshalb
 * erst nach dem naechsten commit wieder frei (pend). */
#include "fs.h"
#include "nkapi.h"
#ifdef CONVERT
#include "conv/conv.h"
#endif

#define NAME_MAX 255
#define NPEND    16
#define UNKNOWN  0xFFFFFFFFUL
#define EOC      0x0FFFFFFFUL
#define MAXENT   65536                  /* je Verzeichnis, mehr kennt FAT nicht */

struct fat {
    uint32_t fat, root, data;           /* Sektoren ab Laufwerksanfang */
    uint32_t root_n;                    /* Sektoren, 0 bei FAT32 */
    uint32_t nclus;                     /* Nummern 2 .. nclus + 1 */
    uint8_t shift;                      /* Sektoren je Cluster, log2 */
    uint8_t bits;
    struct cpage *pg;                   /* zuletzt benutzte Metaseite */
    uint32_t pg_idx;
    uint16_t lfn[NAME_MAX + 14];        /* gerade gelesener langer Name */
    uint16_t want[NAME_MAX + 1];        /* gesuchter, gross */
    char sfn[13];
    uint8_t copies;                     /* so viele FATs mitschreiben */
    uint8_t was_clean, marked;          /* beim Einhaengen; jetzt "offen" */
    uint8_t wrote;                      /* seit dem letzten flush */
    uint8_t npend;
    int err;                            /* warum sector() 0 lieferte */
    uint32_t per;                       /* Sektoren je FAT */
    uint32_t info;                      /* FSInfo-Sektor, 0 = keiner */
    uint32_t nfree, hint;               /* freie Cluster, Suche ab */
    uint32_t first;                     /* Anfang des Eintrags in entry() */
    uint32_t pend[NPEND];               /* Ketten, die commit freigibt */
};
_Static_assert(sizeof(struct fat) <= 1200, "Vorrat fuer kmalloc");

#define FAT(v) ((struct fat *)(v)->priv)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
    return rd16(p) | (uint32_t)rd16(p + 2) << 16;
}
static void wr16(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}
static void wr32(uint8_t *p, uint32_t n)
{
    wr16(p, n);
    wr16(p + 2, n >> 16);
}

/* Sektor des Laufwerks; gilt bis zum naechsten Aufruf */
static const uint8_t *sector(struct volume *v, uint32_t s)
{
    struct fat *f = FAT(v);
    uint32_t idx = s >> 3;

    if (s >= v->sectors) {
        f->err = NK_E_IO;
        return 0;
    }
    if (!f->pg || f->pg_idx != idx) {
        struct cpage *p;
        int r = cache_sector(v, s, &p);
        if (r) {
            f->err = r;
            return 0;
        }
        if (f->pg)
            cache_put(f->pg);
        f->pg = p;
        f->pg_idx = idx;
    }
    if (f->pg->bad >> (s & 7) & 1) {
        f->err = NK_E_IO;
        return 0;
    }
    return (const uint8_t *)hal_p2v(f->pg->phys) + (s & 7) * 512;
}

/* dasselbe zum Aendern */
static uint8_t *sector_w(struct volume *v, uint32_t s)
{
    uint8_t *p = (uint8_t *)sector(v, s);
    if (p)
        cache_dirty(FAT(v)->pg, (uint8_t)(1 << (s & 7)));
    return p;
}

/* Eintrag der FAT, wie er dasteht; UNKNOWN = nicht lesbar */
static uint32_t raw(struct volume *v, uint32_t c)
{
    struct fat *f = FAT(v);
    uint32_t off = f->bits == 12 ? c + (c >> 1) : c * (f->bits >> 3), n;
    const uint8_t *s = sector(v, f->fat + (off >> 9));

    if (!s)
        return UNKNOWN;
    s += off & 511;
    if (f->bits == 32)
        n = rd32(s) & 0x0FFFFFFF;
    else if (f->bits == 16)
        n = rd16(s);
    else {
        n = *s;                         /* kann ueber den Sektor gehen */
        s = sector(v, f->fat + ((off + 1) >> 9));
        if (!s)
            return UNKNOWN;
        n |= (uint32_t)s[(off + 1) & 511] << 8;
        n = c & 1 ? n >> 4 : n & 0xFFF;
    }
    return n;
}

/* Nachfolger eines Clusters; 0 = Ende, defekt oder nicht lesbar */
static uint32_t next(struct volume *v, uint32_t c)
{
    uint32_t n = raw(v, c);
    return n >= 2 && n < FAT(v)->nclus + 2 ? n : 0;
}

/* Sektor sec der Datei -> Sektor des Laufwerks. *run: so viele (bis max)
 * folgen dort aufeinander. 0 = es gibt ihn nicht. */
static uint32_t map(struct vnode *vn, uint32_t sec, uint32_t max, uint32_t *run)
{
    struct volume *v = vn->vol;
    struct fat *f = FAT(v);
    uint32_t spc = 1UL << f->shift, i = sec >> f->shift, k, c, r;

    if (vn->n.id == ID_ROOT && f->root_n) {
        *run = sec < f->root_n ? f->root_n - sec : 0;
        if (*run > max)
            *run = max;
        return *run ? f->root + sec : 0;
    }
    if (vn->pos_c && vn->pos_i <= i) {  /* weiter ab dem letzten Mal */
        k = vn->pos_i;
        c = vn->pos_c;
    } else {
        k = 0;
        c = vn->n.start;
        if (c < 2 || c >= f->nclus + 2)
            return 0;
    }
    for (; k < i; k++)
        if (k >= f->nclus || !(c = next(v, c)))
            return 0;                   /* zu kurz oder im Kreis */
    k = c;
    r = spc - (sec & (spc - 1));
    while (r < max) {
        uint32_t n = next(v, k);
        if (n != k + 1)
            break;
        k = n;
        r += spc;
    }
    vn->pos_i = i;
    vn->pos_c = c;
    *run = r < max ? r : max;
    return f->data + ((c - 2) << f->shift) + (sec & (spc - 1));
}

/* map mit Grund: Kette zu kurz ist ein Fehler im Dateisystem */
static uint32_t locate(struct vnode *vn, uint32_t sec, uint32_t max,
                       uint32_t *run, int *r)
{
    struct fat *f = FAT(vn->vol);
    uint32_t at;
    f->err = NK_E_IO;
    at = map(vn, sec, max, run);
    *r = f->err;
    return at;
}

static int fat_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t sec = idx << 3, end, got = 0, run, at;
    int r;

    if (vn->n.id == ID_META)
        end = v->sectors;
    else {
        end = vn->n.size >> 9;
        if (vn->n.size & 511)
            end++;
    }
    end = end > sec ? end - sec : 0;
    if (end > n << 3)
        end = n << 3;
    while (got < end) {
        if (vn->n.id == ID_META) {
            at = sec + got;
            run = end - got;
        } else if (!(at = locate(vn, sec + got, end - got, &run, &r)))
            return r;
        if (at >= v->sectors || run > v->sectors - at)
            return NK_E_IO;
        r = v->dev->read(v->dev, v->start + at, run, pg, got);
        if (r)
            return r;
        got += run;
    }
    fs_tail(vn, idx, n, got, pg);
    return 0;
}

static int fat_write(struct vnode *vn, uint32_t idx, uint32_t n,
                     void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t sec = idx << 3, done = 0, run, at;
    uint32_t end = (vn->n.size >> 9) + ((vn->n.size & 511) != 0);
    int r;

    end = end > sec ? end - sec : 0;
    if (end > n << 3)
        end = n << 3;
    while (done < end) {
        at = locate(vn, sec + done, end - done, &run, &r);
        if (!at)
            return r;
        if (at >= v->sectors || run > v->sectors - at)
            return NK_E_IO;
        FAT(v)->wrote = 1;
        r = v->dev->write(v->dev, v->start + at, run, pg, done);
        if (r)
            return r;
        done += run;
    }
    return 0;
}

/* --- FAT aendern -------------------------------------------------------- */

static int set(struct volume *v, uint32_t c, uint32_t n)
{
    struct fat *f = FAT(v);
    uint32_t off = f->bits == 12 ? c + (c >> 1) : c * (f->bits >> 3);
    uint8_t *s = sector_w(v, f->fat + (off >> 9));

    if (!s)
        return f->err;
    s += off & 511;
    if (f->bits == 12) {
        *s = (uint8_t)(c & 1 ? (*s & 15) | n << 4 : n);
        s = sector_w(v, f->fat + ((off + 1) >> 9));
        if (!s)
            return f->err;
        s += (off + 1) & 511;
        *s = (uint8_t)(c & 1 ? n >> 4 : (*s & 0xF0) | (n >> 8 & 15));
        return 0;
    }
    wr16(s, n);
    if (f->bits == 32)                  /* die oberen 4 Bit bleiben */
        wr16(s + 2, (n >> 16 & 0x0FFF) | (rd16(s + 2) & 0xF000));
    return 0;
}

static int fat_commit(struct volume *v);
static int put_meta(struct volume *v, uint32_t lo, uint32_t hi);

static int alloc(struct volume *v, uint32_t *out)
{
    struct fat *f = FAT(v);
    uint32_t i, c, n;
    int r;

    for (;;) {
        c = f->hint;
        for (i = f->nfree ? f->nclus : 0; i; i--, c++) {
            if (c < 2 || c >= f->nclus + 2)
                c = 2;
            n = raw(v, c);
            if (n == UNKNOWN)
                return f->err;
            if (n)
                continue;
#ifdef CONVERT
            if (cv_busy(f->data + ((c - 2) << f->shift), 1UL << f->shift))
                continue;
            cv_mark(f->data + ((c - 2) << f->shift), 1UL << f->shift);
#endif
            r = set(v, c, EOC);
            if (r)
                return r;
            f->hint = c + 1;
            if (f->nfree != UNKNOWN)
                f->nfree--;
            *out = c;
            return 0;
        }
        f->nfree = 0;
        if (!f->npend)
            return NK_E_FULL;
        r = fat_commit(v);              /* Geloeschtes wird frei */
        if (r)
            return r;
    }
}

/* *c wandert mit: nach einem Fehler geht es dort weiter. Grosse Dateien
 * aendern mehr FAT, als bei wenig RAM warten darf, daher put_meta. */
static int free_chain(struct volume *v, uint32_t *c)
{
    struct fat *f = FAT(v);
    int r = 0;
    while (!r && *c >= 2 && *c < f->nclus + 2) {        /* auch im Kreis */
        uint32_t n;
        f->err = 0;
        n = next(v, *c);
        r = f->err ? f->err : set(v, *c, 0);
        if (r)
            break;
        if (f->nfree != UNKNOWN)
            f->nfree++;
        *c = n;
        if (cache_ndirty() >= cache_limit())
            r = put_meta(v, f->fat, f->fat + f->per);
    }
    return r;
}

/* Platz fuer noch eine Kette in pend */
static int room(struct volume *v)
{
    return FAT(v)->npend < NPEND ? 0 : fat_commit(v);
}

static void later(struct volume *v, uint32_t start)
{
    if (start) {
        FAT(v)->pend[FAT(v)->npend++] = start;
        vol_wake(v);
    }
}

#ifdef CONVERT
/* Cluster fuer den Inhalt der Datei: der, in dem er schon steht */
static int alloc_data(struct volume *v, uint32_t *c)
{
    struct fat *f = FAT(v);
    uint32_t n = 1, s = cv_dst ? cv_next(&n) : 0, k;
    int r;
    if (s) {
        k = ((s - f->data) >> f->shift) + 2;
        n = k < f->nclus + 2 ? raw(v, k) : 1;
        if (n == UNKNOWN)
            return f->err;
        if (!n) {
            *c = k;
            if (f->nfree != UNKNOWN)
                f->nfree--;
            r = set(v, k, EOC);
            return r ? r : cv_got(s, 1, 1);
        }
    }
    r = alloc(v, c);
    return r || !cv_dst ? r : cv_got(f->data + ((*c - 2) << f->shift), 1, 0);
}
#else
#define alloc_data alloc
#endif

static int fat_extend(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct fat *f = FAT(v);
    uint32_t need = size ? ((size - 1) >> (9 + f->shift)) + 1 : 0;
    uint32_t i = 0, c = vn->n.start, t, prev = 0, neu = 0;
    int r = 0;

    if (!need || (vn->end_c && vn->end_i + 1 >= need))
        return 0;
    if (!c) {
        r = alloc_data(v, &c);
        if (r)
            return r;
        vn->n.start = neu = c;
        vnode_changed(vn);
    } else if (vn->end_c) {
        i = vn->end_i;
        c = vn->end_c;
    } else if (vn->pos_c && vn->pos_i < need) {
        i = vn->pos_i;
        c = vn->pos_c;
    }
    for (; i + 1 < need; i++, c = t) {
        f->err = 0;
        t = next(v, c);
        if (t)
            continue;
        r = f->err;                     /* nicht lesbar ist nicht das Ende */
        if (!r)
            r = alloc_data(v, &t);
        if (!r) {
            if (!neu) {
                neu = t;
                prev = c;
            }
            r = set(v, c, t);
        }
        if (r) {                        /* voll: nichts bleibt uebrig */
            if (prev)
                set(v, prev, EOC);
            else if (neu)
                vn->n.start = 0;
            free_chain(v, &neu);
            vn->pos_c = vn->end_c = 0;
            return r;
        }
    }
    vn->end_i = i;
    vn->end_c = c;
    return 0;
}

static int fat_truncate(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    uint32_t run, at, c, t;
    int r = room(v);

    if (r)
        return r;
    vnode_changed(vn);
    vn->pos_c = vn->end_c = 0;
    if (!size) {
        later(v, vn->n.start);
        vn->n.start = vn->n.size = 0;
        return 0;
    }
    /* erst die kleinere Groesse im Verzeichnis, dann die Kette kuerzen */
    vn->n.size = size;
    r = fat_commit(v);
    if (r)
        return r;
    at = locate(vn, (size - 1) >> 9, 1, &run, &r);
    if (!at)
        return r;
    c = vn->pos_c;
    t = next(v, c);
    if (!t)
        return 0;
    r = set(v, c, EOC);
    return r ? r : free_chain(v, &t);
}

static int fat_space(struct volume *v, uint32_t *free_kb)
{
    struct fat *f = FAT(v);
    if (f->nfree == UNKNOWN) {
        uint32_t c, n, k = 0;
        for (c = 2; c < f->nclus + 2; c++) {
            n = raw(v, c);
            if (n == UNKNOWN)
                return f->err;
            k += !n;
        }
        f->nfree = k;
    }
    *free_kb = (f->nfree << f->shift) >> 1;
    return 0;
}

/* --- Schreiben auf die Platte ------------------------------------------- */

/* geaenderte Metasektoren in [lo, hi), je Seite zusammenhaengend; die FAT
 * dabei in alle Kopien */
static int put_meta(struct volume *v, uint32_t lo, uint32_t hi)
{
    struct fat *f = FAT(v);
    struct list *l, *n;
    int r = 0;

    for (l = v->mdirty.next; !r && l != &v->mdirty; l = n) {
        struct cpage *p = list_entry(l, struct cpage, lru);
        uint32_t s = p->idx << 3, i, k, m, c;
        void *pg = hal_p2v(p->phys);
        n = l->next;
        for (i = 0; !r && i < 8; i += k) {
            k = 1;
            if (!(p->dirty >> i & 1) || s + i < lo || s + i >= hi)
                continue;
            while (i + k < 8 && p->dirty >> (i + k) & 1 && s + i + k < hi)
                k++;
            c = s + i >= f->fat && s + i < f->fat + f->per ? f->copies : 1;
            for (m = 0; !r && m < c; m++) {
                uint32_t to = s + i + m * f->per, j;
                r = v->dev->write(v->dev, v->start + to, k, &pg, i);
                for (j = 0; m && j < k; j++)    /* CHKDSK liest auch sie */
                    cache_patch(v, to + j, (char *)pg + ((i + j) << 9));
            }
            f->wrote = 1;
            if (!r)
                cache_clean(p, (uint8_t)(((1 << k) - 1) << i));
        }
    }
    return r;
}

static int barrier(struct volume *v)
{
    int r = FAT(v)->wrote ? v->dev->flush(v->dev) : 0;
    FAT(v)->wrote = 0;
    return r;
}

static void put_node(uint8_t *e, const struct fsnode *n);

static int fat_commit(struct volume *v)
{
    struct fat *f = FAT(v);
    int r;

    if (v->failed)
        return NK_E_IO;
    r = cache_flush(v);
    if (!r)
        r = put_meta(v, f->fat, f->fat + f->per);
    if (!r && (!list_empty(&v->changed) || !list_empty(&v->mdirty)))
        r = barrier(v);
    while (!r && !list_empty(&v->changed)) {
        struct vnode *vn = list_entry(v->changed.next, struct vnode, chg);
        uint8_t *e = sector_w(v, vn->n.id >> 4);
        if (!e)
            r = f->err;
        else {
            put_node(e + (vn->n.id & 15) * 32, &vn->n);
            vnode_same(vn);
        }
    }
    if (!r)
        r = put_meta(v, 0, v->sectors);
    if (!r)
        r = barrier(v);
    if (!r && f->npend) {
        while (!r && f->npend) {
            r = free_chain(v, &f->pend[f->npend - 1]);
            f->npend -= !r;
        }
        if (!r)
            r = put_meta(v, f->fat, f->fat + f->per);
        if (!r)
            r = barrier(v);
    }
    if (r == NK_E_IO)
        cache_discard(v);
    return r;
}

/* Kennzeichen in FAT[1]: gesetzt = sauber abgemeldet. FAT12 hat keins. */
static int mark(struct volume *v, int clean)
{
    struct fat *f = FAT(v);
    uint32_t bit = f->bits == 32 ? 0x08000000UL : 0x8000, n;
    int r = 0;

    if (f->bits > 12 && f->was_clean) {
        n = raw(v, 1);
        if (n == UNKNOWN)
            return f->err;
        r = set(v, 1, clean ? n | bit : n & ~bit);
        if (!r)
            r = put_meta(v, f->fat, f->fat + f->per);
        if (!r)
            r = barrier(v);
    }
    return r;
}

static int fat_prepare(struct volume *v)
{
    int r = v->failed ? NK_E_IO : v->dev->ro ? NK_E_DENIED : 0;
    if (!r && !FAT(v)->marked) {
        r = mark(v, 0);
        if (!r)
            FAT(v)->marked = 1;
        else if (r == NK_E_IO)
            cache_discard(v);
    }
    return r;
}

static void fat_clean(struct volume *v)
{
    struct fat *f = FAT(v);
    uint8_t *s;

    if (!f->marked || v->failed || fat_commit(v) || v->lost)
        return;                         /* lost: CHKDSK soll nachsehen */
    if (f->info && (s = sector_w(v, f->info)) != 0) {
        wr32(s + 488, f->nfree);
        wr32(s + 492, f->hint);
        if (put_meta(v, 0, v->sectors) || barrier(v))
            return;
    }
    if (!mark(v, 1))
        f->marked = 0;
}

/* --- Verzeichnisse ------------------------------------------------------ */

static void put_time(uint8_t *e, uint32_t t)    /* Uhrzeit, Datum */
{
    uint32_t d = t / 86400, y, m;
    t %= 86400;
    if (d < 3652) {                     /* vor 1980 */
        d = 3652;
        t = 0;
    }
    for (y = 1980; d >= unix_time((y + 1 - 1980) << 9 | 0x21, 0) / 86400 &&
                   y < 2099; y++)
        ;
    d -= unix_time((y - 1980) << 9 | 0x21, 0) / 86400;
    if (!(y & 3) && d == 59)            /* 29. Februar */
        m = 1;
    else {
        d -= !(y & 3) && d > 59;
        for (m = 11; tage[m] > d; m--)
            ;
    }
    d -= tage[m];
    wr16(e, t / 3600 << 11 | t / 60 % 60 << 5 | t % 60 / 2);
    wr16(e + 2, (y - 1980) << 9 | (m + 1) << 5 | (d + 1));
}

/* Angaben eines Knotens in seinen Eintrag */
static void put_node(uint8_t *e, const struct fsnode *n)
{
    e[11] = (uint8_t)n->attr;
    wr16(e + 20, n->start >> 16);
    wr16(e + 26, n->start);
    put_time(e + 22, n->mtime);
    memcpy(e + 18, e + 24, 2);          /* letzter Zugriff */
    wr32(e + 28, n->attr & NKA_DIR ? 0 : n->size);
}

/* Naechster Eintrag ab *pos (zu 32 Byte). Langer Name in f->lfn (Laenge in
 * *ln, 0 = keiner), kurzer in f->sfn, erster Platz in f->first.
 * NK_E_NOTFOUND am Ende. */
static int entry(struct vnode *dir, uint32_t *pos, struct fsnode *o,
                 uint32_t *ln)
{
    static const uint8_t platz[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24,
                                       28, 30 };
    struct volume *v = dir->vol;
    struct fat *f = FAT(v);
    uint32_t soll = 0, sum = 0, len = 0, s = 0, run, i;

    f->err = 0;
    for (; *pos < MAXENT; ++*pos) {
        const uint8_t *e;
        if (!s || !(*pos & 15)) {
            s = map(dir, *pos >> 4, 1, &run);
            if (!s)
                return f->err ? f->err : NK_E_NOTFOUND;
        }
        e = sector(v, s);
        if (!e)
            return f->err;
        e += (*pos & 15) * 32;
        if (!e[0])
            return NK_E_NOTFOUND;
        if (e[0] == 0xE5) {
            soll = 0;
            continue;
        }
        if ((e[11] & 0x3F) == 0x0F) {   /* Teil eines langen Namens */
            uint32_t nr = e[0] & 0x3F;
            if (e[0] & 0x40) {
                soll = nr && nr <= 20 ? nr : 0;
                sum = e[13];
                len = nr * 13;
                f->first = *pos;
            }
            if (!soll || nr != soll || e[13] != sum) {
                soll = 0;
                continue;
            }
            for (i = 0; i < 13; i++) {
                uint32_t k = (nr - 1) * 13 + i;
                f->lfn[k] = rd16(e + platz[i]);
                if (!f->lfn[k] && k < len)
                    len = k;
            }
            soll = nr - 1 ? nr - 1 : 0x100;     /* 100h: vollstaendig */
            continue;
        }
        if (e[11] & 8 || e[0] == '.') { /* Bezeichnung, "." und ".." */
            soll = 0;
            continue;
        }
        *ln = 0;
        if (soll == 0x100 && len && len <= NAME_MAX) {
            uint8_t c = 0;
            for (i = 0; i < 11; i++)
                c = (uint8_t)((c >> 1 | c << 7) + e[i]);
            if (c == sum)
                *ln = len;
        }
        if (!*ln)
            f->first = *pos;
        {
            char *p = f->sfn;
            int punkt = 0;
            for (i = 0; i < 11; i++) {
                uint8_t c = e[i];
                if (c == ' ')
                    continue;
                if (i >= 8 && !punkt++)
                    *p++ = '.';
                if (!i && c == 5)       /* steht fuer E5h */
                    c = 0xE5;
                /* NT: klein geschriebene Teile stehen in Byte 12 */
                if (e[12] & (i < 8 ? 8 : 16) && c >= 'A' && c <= 'Z')
                    c |= 0x20;
                *p++ = (char)c;
            }
            *p = 0;
        }
        o->id = s << 4 | (*pos & 15);
        o->start = rd16(e + 26);
        if (f->bits == 32)
            o->start |= (uint32_t)rd16(e + 20) << 16;
        o->attr = e[11] & 0x37;         /* NKA_* wie auf FAT */
        o->size = o->attr & NKA_DIR ? 0 : rd32(e + 28);
        o->mtime = unix_time(rd16(e + 24), rd16(e + 22));
        if (!list_empty(&v->changed))   /* im RAM steht Neueres */
            vnode_peek(v, o->id, o);
        ++*pos;
        return 0;
    }
    return NK_E_NOTFOUND;
}

static int fat_lookup(struct vnode *dir, const char *name, uint32_t len,
                      struct fsnode *out)
{
    struct fat *f = FAT(dir->vol);
    uint32_t n = 0, pos = 0, ln, i;
    int r;

    while (len) {
        if (n == NAME_MAX)
            return NK_E_NOTFOUND;
        f->want[n++] = uni_up(utf8_get(&name, &len));
    }
    while (!(r = entry(dir, &pos, out, &ln))) {
        for (i = 0; i < ln && i < n && uni_up(f->lfn[i]) == f->want[i]; i++)
            ;
        if (ln && i == n && i == ln)
            break;
        for (i = 0; f->sfn[i] && i < n &&
                    uni_up(cp437_uni((uint8_t)f->sfn[i])) == f->want[i]; i++)
            ;
        if (i == n && !f->sfn[i])
            break;
    }
    return r;
}

static int fat_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                       char *name)
{
    struct fat *f = FAT(dir->vol);
    uint32_t ln, i;
    int r = entry(dir, pos, out, &ln);

    if (r)
        return r;
    if (ln) {
        char *p = name;
        for (i = 0; i < ln; i++)
            p += utf8_put(p, f->lfn[i]);
        *p = 0;
        if (p - name < 750)
            memcpy(p + 1, f->sfn, 13);
        return 0;
    } else
        for (i = 0; f->sfn[i]; i++)
            name += utf8_put(name, cp437_uni((uint8_t)f->sfn[i]));
    *name = 0;
    return 0;
}

/* --- Eintraege anlegen und loeschen ------------------------------------- */

static uint8_t *slot_w(struct vnode *dir, uint32_t pos)
{
    uint32_t run, at = map(dir, pos >> 4, 1, &run);
    uint8_t *e = at ? sector_w(dir->vol, at) : 0;
    return e ? e + (pos & 15) * 32 : 0;
}

static uint32_t first_sector(const struct fat *f, uint32_t c)
{
    return f->data + ((c - 2) << f->shift);
}

/* Neuer, leerer Cluster fuer ein Verzeichnis. Er steht auf der Platte,
 * bevor irgendetwas auf ihn zeigt. self != 0: mit "." und ".." */
static int dir_cluster(struct volume *v, uint32_t *out, int self, uint32_t up)
{
    struct fat *f = FAT(v);
    uint32_t c, s, i;
    int r = alloc(v, &c);

    if (r)
        return r;
    s = first_sector(f, c);
    for (i = 0; !r && i < 1UL << f->shift; i++) {
        uint8_t *p = sector_w(v, s + i);
        if (!p) {
            r = f->err;
            break;
        }
        memset(p, 0, 512);
        if (self && !i) {
            struct fsnode n = { .attr = NKA_DIR, .start = c, .mtime = now() };
            memset(p, ' ', 11);
            p[0] = '.';
            put_node(p, &n);
            n.start = up;
            memset(p + 32, ' ', 11);
            p[32] = p[33] = '.';
            put_node(p + 32, &n);
        }
    }
    if (!r)
        r = put_meta(v, s, s + i);
    if (r)
        free_chain(v, &c);
    *out = c;
    return r;
}

static int dir_grow(struct vnode *dir)
{
    struct volume *v = dir->vol;
    struct fat *f = FAT(v);
    uint32_t c = dir->n.start, n, k = 0;
    int r;

    if (dir->n.id == ID_ROOT && f->root_n)
        return NK_E_FULL;
    if (c < 2 || c >= f->nclus + 2)
        return NK_E_IO;
    while ((n = next(v, c)) != 0) {
        c = n;
        if (++k > MAXENT / 16)
            return NK_E_IO;             /* im Kreis */
    }
    r = dir_cluster(v, &n, 0, 0);
    return r ? r : set(v, c, n);
}

/* Freie Plaetze suchen (need am Stueck ab *at) und pruefen, ob es den kurzen
 * Namen schon gibt (1). *end: bisherige Endmarke. keep zaehlt nicht. */
static int scan(struct vnode *dir, const uint8_t *sfn, uint32_t need,
                uint32_t keep, uint32_t *at, uint32_t *end)
{
    struct volume *v = dir->vol;
    struct fat *f = FAT(v);
    uint32_t pos, s = 0, run, n = 0;

    *end = MAXENT;
    *at = MAXENT;
    f->err = 0;
    for (pos = 0; pos < MAXENT; pos++) {
        const uint8_t *e;
        if (!(pos & 15) && !(s = map(dir, pos >> 4, 1, &run)))
            break;
        e = sector(v, s);
        if (!e)
            return f->err;
        e += (pos & 15) * 32;
        if (!e[0]) {
            *end = pos;
            break;
        }
        if (e[0] == 0xE5) {
            if (++n == need && *at == MAXENT)
                *at = pos + 1 - n;
            continue;
        }
        n = 0;
        if (!(e[11] & 8) && !memcmp(e, sfn, 11) &&
            (s << 4 | (pos & 15)) != keep)
            return 1;
    }
    if (*at == MAXENT)
        *at = pos - n;
    return f->err;
}

static uint8_t sfn_char(uint16_t u)     /* 0: im kurzen Namen verboten */
{
    static const char nein[] = "\"*+,/:;<=>?[\\]| .";
    const char *p;
    uint8_t c = uni_cp437(uni_up(u));
    for (p = nein; *p; p++)
        if ((uint8_t)*p == c)
            return 0;
    return c < 0x20 ? 0 : c;
}

/* Kurzer Name zu f->lfn[0..n). Liefert 1, wenn er allein reicht (*nt: klein
 * geschriebene Teile wie bei NT), 0 = braucht den langen dazu. */
static int make_sfn(const struct fat *f, uint32_t n, uint8_t *sfn, uint8_t *nt)
{
    uint32_t dot = n, i, k = 0, lim = 8;
    uint8_t klein = 0, gross = 0;
    int genau;

    for (i = n; i-- > 1;)
        if (f->lfn[i] == '.') {
            dot = i;
            break;
        }
    genau = dot <= 8 && n <= dot + 4;
    memset(sfn, ' ', 11);
    for (i = 0; i < n; i++) {
        uint16_t u = f->lfn[i];
        uint8_t c, teil = i > dot ? 16 : 8;
        if (i == dot) {
            k = 8;
            lim = 11;
            continue;
        }
        c = sfn_char(u);
        if (!c || u != (u >= 'a' && u <= 'z' ? u : uni_up(u)))
            genau = 0;                  /* verboten, fehlt oder klein (ae) */
        if (u >= 'a' && u <= 'z')
            klein |= teil;
        else if (u >= 'A' && u <= 'Z')
            gross |= teil;
        if (u == ' ' || u == '.')
            continue;
        if (k < lim)
            sfn[k++] = c ? c : '_';
    }
    if (sfn[0] == ' ') {
        sfn[0] = '_';
        genau = 0;
    }
    if (sfn[0] == 0xE5)
        sfn[0] = 5;
    *nt = klein;
    return genau && !(klein & gross);
}

/* ~1 bis ~4, danach mit einer Pruefzahl des langen Namens (wie NT) */
static void number(const struct fat *f, uint32_t n, uint8_t *sfn, uint32_t k)
{
    uint32_t i, h = k;
    for (i = 0; i < 6 && sfn[i] != ' '; i++)
        ;
    if (k > 4) {
        while (n)
            h = h * 31 + f->lfn[--n];
        for (i = i < 2 ? i : 2, n = 0; n < 4; n++, h >>= 4)
            sfn[i++] = (uint8_t)"0123456789ABCDEF"[h & 15];
        k = 1;
    }
    sfn[i++] = '~';
    sfn[i++] = (uint8_t)('0' + k);
    while (i < 8)
        sfn[i++] = ' ';
}

/* Namen (lang, falls noetig, und kurz) mit den Angaben von n eintragen;
 * n->id wird sein Platz */
static int add_entry(struct vnode *dir, const char *name, uint32_t len,
                     struct fsnode *n, uint32_t keep)
{
    static const uint8_t platz[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24,
                                       28, 30 };
    struct volume *v = dir->vol;
    struct fat *f = FAT(v);
    uint8_t sfn[11], nt, *e, sum = 0;
    uint32_t cnt = 0, need, at, end, i, k, run;
    int r, kurz;

    while (len) {
        uint16_t u = utf8_get(&name, &len);
        if (cnt == NAME_MAX || u < 0x20 || u == 0xFFFD || u == '"' ||
            u == '*' || u == '/' || u == ':' || u == '<' || u == '>' ||
            u == '?' || u == '\\' || u == '|')
            return NK_E_ARG;
        f->lfn[cnt++] = u;
    }
    /* Punkt am Ende und Leerzeichen sieht DOS nicht: gar nicht erst anlegen */
    if (!cnt || f->lfn[cnt - 1] == '.' || f->lfn[cnt - 1] == ' ')
        return NK_E_ARG;
    kurz = make_sfn(f, cnt, sfn, &nt);
    need = kurz ? 1 : (cnt + 12) / 13 + 1;
    for (k = 1;; k++) {
        if (!kurz)
            number(f, cnt, sfn, k);
        r = scan(dir, sfn, need, keep, &at, &end);
        if (r <= 0)
            break;
        if (kurz || k > 5000)
            return NK_E_EXISTS;
    }
    if (r)
        return r;
    /* Umbenennen von 8.3 auf 8.3 im selben Verzeichnis: nur der Name wechselt, in
     * einem Schritt und am selben Platz (FOR ... DO REN trifft jede Datei einmal) */
    if (kurz && keep) {
        struct fsnode o;
        uint32_t pos = 0, ln;
        while (!(r = entry(dir, &pos, &o, &ln)) && o.id != keep)
            ;
        if (r)
            return r;
        if (f->first == pos - 1) {
            e = slot_w(dir, pos - 1);
            if (!e)
                return NK_E_IO;
            memcpy(e, sfn, 11);
            e[12] = nt;
            return 0;
        }
    }
    if (at + need > MAXENT)
        return NK_E_FULL;
    while (f->err = 0, !map(dir, (at + need - 1) >> 4, 1, &run)) {
        r = f->err ? f->err : dir_grow(dir);
        if (r)
            return r;
    }
    if (at + need > end && at + need < MAXENT) {    /* neue Endmarke */
        f->err = 0;
        e = slot_w(dir, at + need);
        if (e)
            e[0] = 0;
        else if (f->err)
            return f->err;
    }
    for (i = 0; i < 11; i++)
        sum = (uint8_t)((sum >> 1 | sum << 7) + sfn[i]);
    for (i = need - 1; i; i--) {        /* hinten im Namen beginnt es */
        e = slot_w(dir, at++);
        if (!e)
            return NK_E_IO;
        memset(e, 0, 32);
        e[0] = (uint8_t)(i | (i == need - 1 ? 0x40 : 0));
        e[11] = 0x0F;
        e[13] = sum;
        for (k = 0; k < 13; k++) {
            uint32_t j = (i - 1) * 13 + k;
            wr16(e + platz[k], j < cnt ? f->lfn[j] : j == cnt ? 0 : 0xFFFF);
        }
    }
    e = slot_w(dir, at);
    if (!e)
        return NK_E_IO;
    memset(e, 0, 32);
    memcpy(e, sfn, 11);
    e[12] = kurz ? nt : 0;
    put_node(e, n);
    memcpy(e + 14, e + 22, 4);          /* angelegt */
    n->id = map(dir, at >> 4, 1, &run) << 4 | (at & 15);
    return 0;
}

static int del_entry(struct vnode *dir, uint32_t id)
{
    struct fsnode n;
    uint32_t pos = 0, ln, i;
    int r;

    while (!(r = entry(dir, &pos, &n, &ln)) && n.id != id)
        ;
    if (r)
        return r;
    /* der eigentliche Eintrag zuerst: bleibt nur ein Teil des langen Namens
     * uebrig, gehoert er zu nichts */
    for (i = pos; i-- > FAT(dir->vol)->first;) {
        uint8_t *e = slot_w(dir, i);
        if (!e)
            return NK_E_IO;
        e[0] = 0xE5;
    }
    return 0;
}

static uint32_t up_of(const struct vnode *dir)  /* fuer ".." */
{
    return dir->n.id == ID_ROOT ? 0 : dir->n.start;
}

static int fat_create(struct vnode *dir, const char *name, uint32_t len,
                      uint32_t attr, struct fsnode *out)
{
    int r = 0;
    memset(out, 0, sizeof *out);
    out->attr = attr;
    out->mtime = now();
    if (attr & NKA_DIR)
        r = dir_cluster(dir->vol, &out->start, 1, up_of(dir));
    if (r)
        return r;
    r = add_entry(dir, name, len, out, 0);
    if (r && out->start)
        free_chain(dir->vol, &out->start);
    return r;
}

static int fat_remove(struct vnode *dir, struct vnode *vn)
{
    int r = room(dir->vol);
    if (!r && vn->n.attr & NKA_DIR) {
        struct fsnode n;
        uint32_t pos = 0, ln;
        r = entry(vn, &pos, &n, &ln);
        if (r != NK_E_NOTFOUND)
            return r ? r : NK_E_NOTEMPTY;
        r = 0;
    }
    if (!r)
        r = del_entry(dir, vn->n.id);
    if (!r)
        later(dir->vol, vn->n.start);
    return r;
}

/* Zwischen neuem und altem Eintrag liegt ein commit: nach einem Ausfall gibt
 * es die Datei schlimmstenfalls unter beiden Namen (fsck meldet dann doppelt
 * belegte Cluster), nie unter keinem. */
static int fat_rename(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                      const char *name, uint32_t len, struct vnode *ziel)
{
    struct volume *v = dir->vol;
    struct fsnode n;
    uint32_t alt = vn->n.id;
    int r = room(v);

    if (!r)
        r = fat_commit(v);              /* der neue Eintrag stimmt sofort */
    if (r)
        return r;
    memcpy(&n, &vn->n, sizeof n);
    if (ziel) {
        uint8_t *e = sector_w(v, ziel->n.id >> 4);
        if (!e)
            return FAT(v)->err;
        put_node(e + (ziel->n.id & 15) * 32, &n);
        n.id = ziel->n.id;
        later(v, ziel->n.start);
    } else {
        r = add_entry(dir2, name, len, &n, dir == dir2 ? alt : 0);
        if (r || n.id == alt)           /* der Eintrag blieb, wo er war */
            return r;
    }
    /* beide im selben Sektor: dann wechselt der Name in einem Schritt */
    r = n.id >> 4 == alt >> 4 ? 0 : fat_commit(v);
    if (!r)
        r = del_entry(dir, alt);
    if (r)
        return r;
    if (n.attr & NKA_DIR && dir != dir2) {
        uint8_t *e = sector_w(v, first_sector(FAT(v), n.start));
        if (!e)
            return FAT(v)->err;
        wr16(e + 32 + 26, up_of(dir2));
        wr16(e + 32 + 20, up_of(dir2) >> 16);
    }
    if (ziel)                           /* seine Nummer wird frei */
        vnode_rekey(ziel, alt);
    vnode_rekey(vn, n.id);
    return 0;
}

/* Bezeichnung: im Bootsektor und als Eintrag im Stammverzeichnis, wie DOS */
static int fat_label(struct volume *v, const char *name)
{
    struct fat *f = FAT(v);
    char l[11];
    uint8_t *e;
    uint32_t pos, run, at, old = MAXENT, frei = MAXENT, i, bs = f->bits == 32 ? 71 : 43;
    int r;

    memset(l, ' ', 11);
    for (i = 0; name[i]; i++) {
        l[i] = name[i] == ' ' && i ? ' '
               : (char)sfn_char(cp437_uni((uint8_t)name[i]));
        if (!l[i])
            return NK_E_ARG;
    }
    f->err = 0;
    for (pos = 0; pos < MAXENT && (at = map(v->root, pos >> 4, 1, &run)); pos++) {
        const uint8_t *q = sector(v, at);
        if (!q)
            return f->err;
        q += (pos & 15) * 32;
        if (*q && *q != 0xE5) {
            if (q[11] & 8 && (q[11] & 0x3F) != 0x0F) {
                old = pos;
                break;
            }
        } else if (frei == MAXENT)
            frei = pos;
        if (!*q)
            break;
    }
    if (f->err)
        return f->err;
    if (old == MAXENT && *name) {
        old = frei;
        if (old == MAXENT) {            /* pos: hinter dem letzten Cluster */
            r = pos < MAXENT ? dir_grow(v->root) : NK_E_FULL;
            if (r)
                return r;
            old = pos;
        }
    }
    if (old < MAXENT) {
        e = slot_w(v->root, old);
        if (!e)
            return f->err ? f->err : NK_E_IO;
        if (*name) {
            i = !*e;                    /* war es die Endmarke? */
            memset(e, 0, 32);
            memcpy(e, l, 11);
            if (*e == 0xE5)
                *e = 5;
            e[11] = 8;
            put_time(e + 22, now());
            if (i && old + 1 < MAXENT && (e = slot_w(v->root, old + 1)))
                *e = 0;
        } else
            *e = 0xE5;
    }
    for (at = 0;; at = i) {             /* Bootsektor, bei FAT32 samt Kopie */
        e = sector_w(v, at);
        if (!e)
            return f->err;
        i = f->bits == 32 ? rd16(e + 50) * (rd16(e + 11) >> 9) : 0;
        if (e[bs - 5] == 0x29 && rd16(e + 510) == 0xAA55)
            memcpy(e + bs, *name ? l : "NO NAME    ", 11);
        if (at || !i || i >= f->fat)
            break;
    }
    memcpy(v->label, l, 11);
    for (i = 11; i && v->label[i - 1] == ' '; i--)
        v->label[i - 1] = 0;
    return 0;
}

static int fat_ident(struct volume *v, void *page, uint32_t *serial)
{
    const uint8_t *b = page;
    int r = v->dev->read(v->dev, v->start, 1, &page, 0);
    uint32_t i = rd16(b + 22) ? 43 : 71;
    if (!r)
        *serial = b[i - 5] == 0x29 ? rd32(b + i - 4) : 0;
    return r;
}

/* --- Einhaengen --------------------------------------------------------- */

static void fat_unmount(struct volume *v)
{
    struct fat *f = FAT(v);
    if (f->pg)
        cache_put(f->pg);
    kfree(f);
    v->priv = 0;
    vnode_put(v->root);
    v->root = 0;
}

static int fat_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR };
    struct fat *f = kmalloc(sizeof *f);
    const uint8_t *b;
    uint32_t spc, res, nfat, rootent, total, per, i, ss;

    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    v->priv = f;
    b = sector(v, 0);
    if (!b)
        goto nein;
    ss = rd16(b + 11) >> 9;             /* groessere Sektoren: hier zaehlt alles zu 512 */
    if (b[510] != 0x55 || b[511] != 0xAA || rd16(b + 11) & 511 || !ss || ss > 8 || ss & (ss - 1))
        goto nein;
    spc = b[13] * ss;
    res = rd16(b + 14) * ss;
    nfat = b[16];
    rootent = rd16(b + 17);
    total = rd16(b + 19) ? rd16(b + 19) : rd32(b + 32);
    per = rd16(b + 22) ? rd16(b + 22) : rd32(b + 36);
    if (total > v->sectors / ss || per > total)
        goto nein;
    total *= ss;
    per *= ss;
    if (!spc ||
        (spc & (spc - 1)) || !res || !nfat || nfat > 2 || !per ||
        per > total / nfat)
        goto nein;
    f->shift = (uint8_t)__builtin_ctzl(spc);
    f->fat = res;
    f->root = res + nfat * per;
    f->root_n = (rootent * 32 + ss * 512 - 1) / (ss * 512) * ss;
    f->data = f->root + f->root_n;
    if (f->data >= total)
        goto nein;
    f->nclus = (total - f->data) >> f->shift;
    f->bits = f->nclus < 4085 ? 12 : f->nclus < 65525 ? 16 : 32;
    if ((f->bits == 32) != (rootent == 0))
        goto nein;
    /* so viele Nummern, wie die FAT wirklich fasst */
    i = f->bits == 12 ? per * 512 / 3 * 2 : f->bits == 16 ? per << 8 : per << 7;
    if (f->nclus + 2 > i)
        goto nein;
    i = f->bits == 32 ? 71 : 43;        /* Bezeichnung */
    memset(v->label, 0, sizeof v->label);
    v->serial = 0;
    if (b[i - 5] == 0x29) {
        memcpy(v->label, b + i, 11);
        memcpy(&v->serial, b + i - 4, 4);
        for (i = 11; i && (v->label[i - 1] == ' ' || !v->label[i - 1]); i--)
            v->label[i - 1] = 0;
        if (!memcmp(v->label, "NO NAME", 8))
            *v->label = 0;
    }
    f->per = per;
    f->copies = (uint8_t)nfat;
    f->nfree = UNKNOWN;
    f->hint = 2;
    f->was_clean = 1;
    if (f->bits == 32) {
        n.start = rd32(b + 44) & 0x0FFFFFFF;
        if (rd16(b + 40) & 0x80) {      /* nur eine FAT gilt */
            if ((b[40] & 15U) >= nfat)
                goto nein;
            f->fat += (b[40] & 15U) * per;
            f->copies = 1;
        }
        i = rd16(b + 48) * ss;
        if (i && i < res && (b = sector(v, i)) != 0 &&
            rd32(b) == 0x41615252UL && rd32(b + 484) == 0x61417272UL) {
            f->info = i;
            f->nfree = rd32(b + 488);
            f->hint = rd32(b + 492);
        }
    }
    if (f->bits > 12)
        f->was_clean = (raw(v, 1) >> (f->bits == 32 ? 27 : 15) & 1) != 0;
    v->dirty_mount = !f->was_clean;
    if (f->nfree > f->nclus || !f->was_clean)
        f->nfree = UNKNOWN;             /* zaehlt, wer es wissen will */
    v->total_kb = (f->nclus << f->shift) >> 1;
    memcpy(v->type, f->bits == 12 ? "FAT12" : f->bits == 16 ? "FAT16" : "FAT32", 6);
    v->root = vnode_get(v, &n);
    if (v->root)
        return 0;
nein:
    if (f->pg)
        cache_put(f->pg);
    kfree(f);
    v->priv = 0;
    return NK_E_FORMAT;
}

const struct fs_ops fat_ops = {
    .name = "FAT", .mount = fat_mount, .unmount = fat_unmount,
    .lookup = fat_lookup,
    .readdir = fat_readdir, .read = fat_read,
    .prepare = fat_prepare, .write = fat_write, .extend = fat_extend,
    .truncate = fat_truncate, .create = fat_create, .remove = fat_remove,
    .rename = fat_rename, .commit = fat_commit, .clean = fat_clean,
    .space = fat_space, .label = fat_label, .ident = fat_ident,
};

#ifdef CONVERT
static int cv_fat_used(struct volume *v)
{
    struct fat *f = FAT(v);
    uint32_t c, n;
    cv_used(0, f->data);
    for (c = 2; c < f->nclus + 2; c++) {
        n = raw(v, c);
        if (n == UNKNOWN)
            return f->err;
        if (n)
            cv_used(f->data + ((c - 2) << f->shift), 1UL << f->shift);
    }
    return 0;
}
static uint32_t cv_fat_map(struct vnode *vn, uint32_t sec, uint32_t *run)
{
    FAT(vn->vol)->err = 0;
    return map(vn, sec, ~0UL >> 1, run);
}
static uint32_t cv_fat_unit(struct volume *v, uint32_t *base)
{
    *base = FAT(v)->data;
    return 1UL << FAT(v)->shift;
}
const struct cv_ops fat_cv = { cv_fat_used, cv_fat_map, cv_fat_unit };
#endif
