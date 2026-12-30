/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NTFS (Windows NT 3.1 bis 11): lesen, Schreiben in ntfsw.h
 *
 * Eigener Code; Aufbau nachgelesen in ntfs-3g (GPLv2+) und Microsofts Doku.
 *
 * Alles ist eine Datei, auch die Verwaltung. Jede hat einen Satz in $MFT, der
 * aus Attributen besteht: Zeiten, Namen, Inhalt. Kleiner Inhalt steht im Satz
 * selbst, grosser in Clustern, aufgezaehlt als gepackte Liste von Stuecken
 * (cur, seek). Passen die Attribute nicht in einen Satz, nennt $ATTRIBUTE_LIST
 * weitere (attr). Verzeichnisse sind Baeume aus Bloecken, nach Namen sortiert.
 *
 * Saetze und Bloecke tragen am Ende jedes Sektors eine Pruefnummer, die vor dem
 * Lesen herausmuss (fixup); deshalb liegen sie nicht nur im Cache, sondern der
 * letzte Satz und der letzte Block auch in rec und ix. REGEL: Zeiger in rec
 * gelten nur, bis wieder load, attr oder seek laeuft. */
#include "fs.h"
#include "nkapi.h"
#ifdef CONVERT
#include "conv/conv.h"
#endif

enum { A_STD = 0x10, A_LIST = 0x20, A_NAME = 0x30, A_VOLNAME = 0x60, A_DATA = 0x80,
       A_ROOT = 0x90, A_ALLOC = 0xA0, A_BITMAP = 0xB0, A_REPARSE = 0xC0,
       A_OBJID = 0x40, A_SECURE = 0x50, A_VOLINFO = 0x70 };
enum { R_MFT = 0, R_MIRROR = 1, R_LOG = 2, R_VOLUME = 3, R_ROOT = 5, R_BITMAP = 6, R_UPCASE = 10, R_EXTEND = 11, R_USER = 24 };
#define NONE   0xFFFFFFFFUL
/* fsnode.start; extra = gueltige Laenge, dahinter Nullen */
#define N_DENY 1                        /* ab 4 GB, verschluesselt u. ae. */
#define N_RES  2                        /* Inhalt steht im Satz */
#define N_COMP 4                        /* gepackt, << 8: Cluster je Einheit (2er-Log.) */
#define N_HOLE 8                        /* hat vielleicht Luecken */
#define LINK 0x80000000UL               /* fsnode.id: Verknuepfung ins Leere */
#define FA_REPARSE 0x400
#define CHUNK  128                      /* Stuecke von $MFT je kmalloc */
#define NCHUNK 64

struct piece { uint32_t vcn, lcn, n; };

struct cur {                            /* ein Stueck eines Attributs */
    uint32_t id, type;                  /* wessen; NONE = nichts */
    uint32_t vcn, n, lcn;               /* das Stueck, lcn NONE = Loch */
    uint32_t base;                      /* darauf bezieht sich das naechste */
    uint32_t in, off, end;              /* wie es weitergeht: Satz, Stelle */
};

/* readdir: hinter welchem Namen es weitergeht. Solange sich nichts geaendert hat
 * (gen), steht auch da, wo er liegt */
#define NCUR 4
struct cursor {
    uint32_t dir, n, gen, b, off, len;
    uint16_t name[255];
};
#define NHIT 4
#define DEPTH 16
#define NSPARE 8
struct pend {                           /* frei mit dem naechsten commit */
    struct pend *next;
    uint32_t n;
    struct { uint32_t lcn, n; } r[250];
};

struct ntfs {
    struct metapos m;
    struct cur file, sys;               /* sys: $UpCase, Bitmaps */
    uint8_t *rec, *ix;                  /* je eine Seite */
    uint32_t rec_no, ix_dir, ix_b;      /* was darin liegt */
    uint32_t ix_lo, ix_end;             /* Eintraege in ix */
    uint32_t nclus, nfree;              /* Cluster; NONE = noch nicht gezaehlt */
    uint32_t rsize, isize;
    uint8_t csh, rsh, vsh;              /* 2er-Logarithmen: Sektoren je Cluster
                                         * und Satz, je Schritt im Verzeichnis */
    uint32_t nmft;
    struct piece *mft[NCHUNK];
    uint32_t nrec;                      /* Saetze in $MFT */
    /* gesuchter Name; f->iname: welcher Baum einer Datei ($I30 = Namen) */
    uint16_t key[256];
    uint32_t klen, iname;
    uint32_t pb[DEPTH], po[DEPTH], depth;       /* Weg dorthin (locate) */
    struct cursor *cur[NCUR];
    uint32_t gen, turn;
    /* zuletzt gefundene Namen: remove und rename bekommen nur die Datei */
    struct hit { uint32_t dir, id, ref, hash; } hit[NHIT];
    uint32_t found, hturn;
    /* --- Schreiben, siehe ntfsw.h --- */
    uint8_t rw, mine, marked, wrote;    /* erlaubt, unser Protokoll, in Benutzung */
    uint8_t mfree, leak, touched;
    uint8_t *tmp, *img;                 /* je eine Seite, solange marked */
    uint32_t limg;                      /* $ATTRIBUTE_LIST entsteht gerade in img */
    uint32_t mirr, nmirr, ver;
    uint32_t jcap, jseq, jused;
    uint32_t nmeta, npg;                /* geaenderte Sektoren und Seiten */
    uint32_t hint, mhint;
    uint32_t spare[NSPARE], nspare;     /* freie Saetze auf Vorrat */
    struct pend *pend;
    uint32_t npend;
};
_Static_assert(sizeof(struct ntfs) <= 2032, "Vorrat fuer kmalloc");

#define NT(v) ((struct ntfs *)(v)->priv)

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return *(const uint32_t *)p; }
static uint64_t rd64(const uint8_t *p) { return *(const uint64_t *)p; }

/* --- Saetze ---------------------------------------------------------------- */

/* Pruefnummern heraus. Steht am Sektorende eine andere, wurde der Satz nur halb
 * geschrieben */
static int fixup(uint8_t *b, uint32_t size, uint32_t magic)
{
    uint32_t o = rd16(b + 4), n = rd16(b + 6), i;
    if (rd32(b) != magic || o & 1 || n != (size >> 9) + 1 || o + 2 * n > 510)
        return NK_E_IO;
    for (i = 1; i < n; i++) {
        uint8_t *e = b + i * 512 - 2;
        if (rd16(e) != rd16(b + o))
            return NK_E_IO;
        e[0] = b[o + 2 * i];
        e[1] = b[o + 2 * i + 1];
    }
    return 0;
}

static struct piece *mft_piece(const struct ntfs *f, uint32_t i)
{
    return &f->mft[i / CHUNK][i % CHUNK];
}

/* Sektor i des Satzes no auf dem Laufwerk, NONE = gibt es nicht */
static uint32_t rec_sec(const struct ntfs *f, uint32_t no, uint32_t i)
{
    uint32_t s = (no << f->rsh) + i, c = s >> f->csh, lo = 0, hi = f->nmft;
    const struct piece *p;
    if (no >> (31 - f->rsh))
        return NONE;
    while (hi - lo > 1) {
        uint32_t k = (lo + hi) / 2;
        if (mft_piece(f, k)->vcn <= c)
            lo = k;
        else
            hi = k;
    }
    p = mft_piece(f, lo);
    return c - p->vcn >= p->n ? NONE :
           ((p->lcn + c - p->vcn) << f->csh) + (s & ((1UL << f->csh) - 1));
}

/* Satz no nach rec */
static int load(struct volume *v, uint32_t no)
{
    struct ntfs *f = NT(v);
    uint32_t i, s = 0;
    const uint8_t *q;

    if (f->rec_no == no)
        return 0;
    f->rec_no = NONE;
    for (i = 0; i < 1UL << f->rsh; i++) {
        s = i & ((1UL << f->csh) - 1) ? s + 1 : rec_sec(f, no, i);
        if (s == NONE)
            return NK_E_IO;
        q = fs_sector(v, &f->m, s);
        if (!q)
            return f->m.err;
        memcpy(f->rec + i * 512, q, 512);
    }
    if (fixup(f->rec, f->rsize, 0x454C4946UL) || rd32(f->rec + 24) > f->rsize)
        return NK_E_IO;
    f->rec_no = no;
    return 0;
}

/* Das Attribut hinter a, 0 = Anfang; 0 = keins mehr */
static uint8_t *attr_next(struct ntfs *f, uint8_t *a)
{
    uint32_t o = a ? (uint32_t)(a - f->rec) + rd32(a + 4) : rd16(f->rec + 20);
    uint32_t end = rd32(f->rec + 24), l;
    if (o & 7 || o + 24 > end)
        return 0;
    a = f->rec + o;
    l = rd32(a + 4);
    if (rd32(a) == NONE || l < 24 || l & 7 || l > end - o || a[9] * 2U + rd16(a + 10) > l)
        return 0;
    if (a[8] ? l < 64 || rd16(a + 32) >= l :
               rd16(a + 20) > l || rd32(a + 16) > l - rd16(a + 20))
        return 0;
    return a;
}

/* Baeume heissen $I30 oder, in $Extend, $O und $R; alles andere hat hier keinen
 * Namen, auch nicht die Bitmap von $MFT */
enum { I_NAMES, I_OBJID, I_REPARSE };
static const struct { char n, s[9]; } iname[] = {
    { 4, "$\0I\0003\0000\0" }, { 2, "$\0O\0" }, { 2, "$\0R\0" },
};
static int named(const struct ntfs *f, uint32_t type, const uint8_t *name, uint32_t n)
{
    if (type != A_ROOT && type != A_ALLOC && type != A_BITMAP)
        return !n;
    if (!n)
        return type == A_BITMAP;
    return n == (uint32_t)iname[f->iname].n && !memcmp(name, iname[f->iname].s, n * 2);
}

static uint32_t low_vcn(const uint8_t *a)
{
    return !a[8] ? 0 : rd32(a + 20) ? NONE : rd32(a + 16);
}

/* Satz rec: das Attribut type (Baeume: $I30). low: genau das Teil ab diesem
 * Cluster, NONE = egal */
static uint8_t *attr_in(struct ntfs *f, uint32_t type, uint32_t low)
{
    uint8_t *a = 0;
    while ((a = attr_next(f, a)) != 0)
        if (rd32(a) == type && named(f, type, a + rd16(a + 10), a[9]) &&
            (low == NONE || low_vcn(a) == low))
            return a;
    return 0;
}

/* Naechstes Stueck aus der gepackten Liste bei *o. 1 = da, 0 = Ende, sonst Fehler */
static int unpack(const struct ntfs *f, uint32_t *o, uint32_t end, uint32_t *n,
                  uint32_t *lcn, uint32_t *base)
{
    const uint8_t *p = f->rec + *o;
    uint32_t l, k, i;
    uint64_t x = 0;
    if (*o >= end || !*p)
        return 0;
    l = *p & 15;
    k = *p >> 4;
    if (!l || l > 8 || k > 8 || *o + 1 + l + k > end || p[l] & 0x80)      /* Laengen haben ein Vorzeichen */
        return NK_E_IO;
    *o += 1 + l + k;
    for (i = l; i; i--)
        x = x << 8 | p[i];
    if (!x || x > 0x7FFFFFFFUL)
        return NK_E_IO;
    *n = (uint32_t)x;
    if (!k) {
        *lcn = NONE;
        return 1;
    }
    p += l;
    x = p[k] & 0x80 ? ~(uint64_t)0 : 0;
    for (i = k; i; i--)
        x = x << 8 | p[i];
    x += *base == NONE ? ~(uint64_t)0 : *base;
    if (!~x) {                          /* so schreibt NT 3.51 die Luecke in $BadClus */
        *lcn = *base = NONE;
        return 1;
    }
    if (x >= f->nclus || *n > f->nclus - (uint32_t)x)
        return NK_E_IO;
    *lcn = *base = (uint32_t)x;
    return 1;
}

/* Sektor s des Laufwerks aendern; der Zeiger gilt wie bei fs_sector */
static uint8_t *w_sector(struct volume *v, uint32_t s)
{
    struct ntfs *f = NT(v);
    uint32_t d;
    if (!fs_sector(v, &f->m, s))
        return 0;
    d = f->m.pg->dirty;
    f->npg += !d;
    f->nmeta += !(d >> (s & 7) & 1);
    f->touched = 1;
    return fs_sector_w(v, &f->m, s, 1);
}

/* $ATTRIBUTE_LIST a im Satz rec */
struct list_pos { uint32_t run, end, vcn, n, lcn, base, size; uint8_t *v; };

static void list_start(const struct ntfs *f, struct list_pos *l, uint8_t *a)
{
    memset(l, 0, sizeof *l);
    if (a[8]) {
        l->size = rd32(a + 52) ? 0 : rd32(a + 48);
        l->end = (uint32_t)(a - f->rec) + rd32(a + 4);
        l->run = (uint32_t)(a - f->rec) + rd16(a + 32);
    } else {
        l->size = rd32(a + 16);
        l->v = a + rd16(a + 20);
    }
}

/* n Byte ab o nach d; put: von d dorthin */
static int list_get(struct volume *v, struct list_pos *l, uint32_t o, uint8_t *d, uint32_t n,
                    int put)
{
    struct ntfs *f = NT(v);
    if (o > l->size || n > l->size - o)
        return NK_E_IO;
    if (l->v) {
        memcpy(put ? l->v + o : d, put ? d : l->v + o, n);
        return 0;
    }
    while (n) {
        uint32_t c = o >> 9 >> f->csh, k = 512 - (o & 511);
        uint32_t s;
        uint8_t *q;
        while (c >= l->vcn + l->n) {
            l->vcn += l->n;
            l->n = 0;
            if (unpack(f, &l->run, l->end, &l->n, &l->lcn, &l->base) != 1 || l->lcn == NONE)
                return NK_E_IO;
        }
        s = ((l->lcn + c - l->vcn) << f->csh) + (o >> 9 & ((1UL << f->csh) - 1));
        q = put ? w_sector(v, s) : (uint8_t *)fs_sector(v, &f->m, s);
        if (!q)
            return f->m.err;
        q += o & 511;
        if (k > n)
            k = n;
        memcpy(put ? q : d, put ? d : q, k);
        d += k;
        o += k;
        n -= k;
    }
    return 0;
}

/* Das Teil von Attribut type der Datei id, in dem Cluster vcn liegt. Danach ist
 * der Satz geladen, in dem es steht. 0: *r = NK_E_NOTFOUND oder Fehler */
static uint8_t *attr(struct volume *v, uint32_t id, uint32_t type, uint32_t vcn, int *r)
{
    struct ntfs *f = NT(v);
    struct list_pos l;
    uint8_t *a, e[34];
    uint32_t o, len, in = NONE, low = 0;

    *r = load(v, id);
    if (*r)
        return 0;
    a = attr_in(f, A_LIST, NONE);
    if (a && type == A_LIST)
        return a;
    if (!a) {
        a = attr_in(f, type, NONE);
        if (!a || low_vcn(a))
            *r = NK_E_NOTFOUND;
        return *r ? 0 : a;
    }
    list_start(f, &l, a);
    for (o = 0; o + 26 <= l.size; o += len) {
        *r = list_get(v, &l, o, e, 26, 0);
        if (*r)
            return 0;
        len = rd16(e + 4);
        if (len < 26 || len & 7)
            break;
        if (rd32(e) > type)             /* sortiert */
            break;
        if (rd32(e) != type || rd32(e + 12) || rd32(e + 8) > vcn)
            continue;
        if (e[6] && e[6] <= 4 && (*r = list_get(v, &l, o + e[7], e + 26, e[6] * 2U, 0)) != 0)
            return 0;
        if (named(f, type, e + 26, e[6])) {
            low = rd32(e + 8);
            in = rd16(e + 20) ? NONE : rd32(e + 16);
        }
    }
    if (in == NONE) {
        *r = NK_E_NOTFOUND;
        return 0;
    }
    *r = load(v, in);
    if (*r)
        return 0;
    a = in == id || rd32(f->rec + 32) == id ? attr_in(f, type, low) : 0;
    if (!a)
        *r = NK_E_IO;
    return a;
}

/* c auf das Stueck, in dem Cluster vcn liegt */
static int seek(struct volume *v, struct cur *c, uint32_t id, uint32_t type, uint32_t vcn)
{
    struct ntfs *f = NT(v);
    uint32_t want = vcn;
    uint8_t *a;
    int r = 0;

    if (c->id == id && c->type == type && vcn >= c->vcn) {
        want = NONE;                    /* noch kein Teil gesucht */
        goto weiter;
    }
neu:
    c->id = NONE;
    a = attr(v, id, type, want, &r);
    if (!a || !a[8])
        return r ? r : NK_E_IO;
    c->vcn = low_vcn(a);
    if (want != vcn && c->vcn != want)
        return NK_E_IO;                 /* das Teil dazwischen fehlt */
    c->n = c->base = 0;
    c->lcn = NONE;
    c->in = f->rec_no;
    c->off = (uint32_t)(a - f->rec);
    c->end = c->off + rd32(a + 4);
    c->off += rd16(a + 32);
    c->type = type;
    c->id = id;
weiter:
    while (vcn - c->vcn >= c->n) {
        uint32_t next = c->vcn + c->n, n = 0, lcn = 0;
        r = load(v, c->in);
        if (!r)
            r = unpack(f, &c->off, c->end, &n, &lcn, &c->base);
        if (!r) {                       /* Teil zu Ende */
            if (want == next)           /* das gesuchte war leer */
                r = NK_E_IO;
            else {
                want = next;
                goto neu;
            }
        }
        if (r > 0 && next + n < next)
            r = NK_E_IO;
        if (r < 0) {
            c->id = NONE;
            return r;
        }
        c->vcn = next;
        c->n = n;
        c->lcn = lcn;
    }
    return 0;
}

/* Sektor s eines Attributs: wo auf dem Laufwerk? */
static int where(struct volume *v, struct cur *k, uint32_t id, uint32_t type, uint32_t s,
                 uint32_t *out)
{
    struct ntfs *f = NT(v);
    uint32_t c = s >> f->csh;
    int r = seek(v, k, id, type, c);
    if (r)
        return r;
    *out = ((k->lcn + c - k->vcn) << f->csh) + (s & ((1UL << f->csh) - 1));
    return k->lcn == NONE ? NK_E_IO : 0;
}

/* ... eines Systemattributs aus dem Cache */
static const uint8_t *sys_sector(struct volume *v, uint32_t id, uint32_t type, uint32_t s, int *r)
{
    struct ntfs *f = NT(v);
    const uint8_t *p;
    *r = where(v, &f->sys, id, type, s, &s);
    if (*r)
        return 0;
    p = fs_sector(v, &f->m, s);
    if (!p)
        *r = f->m.err;
    return p;
}

/* Hundert Nanosekunden seit 1601, Weltzeit -> Sekunden seit 1970, Ortszeit */
static uint32_t when(const uint8_t *p)
{
    uint64_t t = *(const uint64_t *)p;
    uint32_t hi, q, rest;
    if (t < 116444736000000000ULL)
        return 0;
    t -= 116444736000000000ULL;
    hi = (uint32_t)(t >> 32);
    if (hi >= 10000000UL)
        return 0;                       /* nach 2106 */
    __asm__("divl %4" : "=a"(q), "=d"(rest) : "a"((uint32_t)t), "d"(hi), "r"(10000000UL));
    (void)rest;
    return local_time(q);
}

/* --- Verzeichnisse -------------------------------------------------------- */

/* Block b des Baums nach ix: 0 = Wurzel (steht im Satz), sonst Block b - 1 */
static int block(struct volume *v, uint32_t dir, uint32_t b)
{
    struct ntfs *f = NT(v);
    uint32_t h, i, s, at;
    const uint8_t *p;
    uint8_t *a;
    int r;

    if (f->ix_dir == dir && f->ix_b == b)
        return 0;
    f->ix_dir = NONE;
    if (!b) {
        a = attr(v, dir, A_ROOT, 0, &r);
        if (!a)
            return r;
        i = rd32(a + 16);
        if (a[8] || i < 32)
            return NK_E_IO;
        memcpy(f->ix, a + rd16(a + 20), i);
        h = 16;
    } else {
        i = f->isize;
        if (b - 1 > NONE / i)
            return NK_E_IO;
        for (s = 0; s < i >> 9; s++) {
            r = where(v, &f->file, dir, A_ALLOC, (b - 1) * (i >> 9) + s, &at);
            if (r)
                return r;
            p = fs_sector(v, &f->m, at);
            if (!p)
                return f->m.err;
            memcpy(f->ix + s * 512, p, 512);
        }
        if (fixup(f->ix, i, 0x58444E49UL))
            return NK_E_IO;
        h = 24;
    }
    f->ix_lo = rd32(f->ix + h);
    f->ix_end = rd32(f->ix + h + 4);
    if (f->ix_end > i - h || f->ix_lo > f->ix_end || f->ix_lo & 7)
        return NK_E_IO;
    f->ix_lo += h;
    f->ix_end += h;
    f->ix_dir = dir;
    f->ix_b = b;
    return 0;
}

#define E_SUB  1                        /* darunter haengt noch ein Block */
#define E_LAST 2                        /* nur Ende, kein Name */

/* Eintrag bei o; 0 = kaputt */
static const uint8_t *entry(const struct ntfs *f, uint32_t o)
{
    const uint8_t *e = f->ix + o;
    uint32_t l;
    if (o & 7 || o < f->ix_lo || o + 16 > f->ix_end)
        return 0;
    l = rd16(e + 8);
    if (l < 16 || l & 7 || l > f->ix_end - o || (e[12] & E_SUB && l < 24))
        return 0;
    if (f->iname)                       /* die Schluessel bestehen aus Zahlen */
        return e[12] & E_LAST || 16 + rd16(e + 10) <= l - (e[12] & E_SUB ? 8 : 0) ? e : 0;
    if (!(e[12] & E_LAST) && (l < 82 || 82 + e[80] * 2U > l - (e[12] & E_SUB ? 8 : 0)))
        return 0;
    return e;
}

/* Grossbuchstabe nach der Tabelle des Laufwerks: danach ist sortiert */
static uint32_t upper(struct volume *v, uint32_t c)
{
    const uint8_t *p;
    int r;
    if (c < 128)
        return c - 'a' < 26 ? c - 32 : c;
    p = sys_sector(v, R_UPCASE, A_DATA, c >> 8, &r);
    return p ? rd16(p + (c & 255) * 2) : uni_up((uint16_t)c);
}

/* Block, der unter dem Eintrag e haengt; 0 = kaputt */
static uint32_t below(const struct ntfs *f, const uint8_t *e)
{
    uint32_t s, vcn;
    e += rd16(e + 8) - 8;
    vcn = rd32(e);
    s = vcn << f->vsh;                  /* Sektor im Baum */
    if (rd32(e + 4) || s >> f->vsh != vcn || s & ((f->isize >> 9) - 1))
        return 0;
    return s / (f->isize >> 9) + 1;
}

/* Gesucht wird ab jetzt dieser Name */
static int set_key(struct ntfs *f, const char *name, uint32_t len)
{
    for (f->klen = 0; len; f->klen++) {
        if (f->klen == 255)
            return NK_E_ARG;
        f->key[f->klen] = utf8_get(&name, &len);
    }
    return 0;
}

/* f->key gegen den Eintrag e. *genau: Unterschied auch bei Gross/klein */
static int compare(struct volume *v, const uint8_t *e, int *genau)
{
    struct ntfs *f = NT(v);
    uint32_t n, i, a, b, ua, ub;
    *genau = 0;
    if (f->iname) {
        n = rd16(e + 10) / 4;
        for (i = 0; i < n && i < f->klen / 2; i++) {
            a = rd32((uint8_t *)f->key + 4 * i);
            b = rd32(e + 16 + 4 * i);
            if (a != b)
                return a < b ? -1 : 1;
        }
        return f->klen / 2 > n ? 1 : f->klen / 2 < n ? -1 : 0;
    }
    n = e[80];
    for (i = 0; i < n && i < f->klen; i++) {
        a = f->key[i];
        b = rd16(e + 82 + 2 * i);
        if (a == b)
            continue;
        ua = upper(v, a);
        ub = upper(v, b);
        if (ua != ub)
            return ua < ub ? -1 : 1;
        if (!*genau)
            *genau = a < b ? -1 : 1;
    }
    return f->klen > n ? 1 : f->klen < n ? -1 : 0;
}

/* ueber Laenge, Art und Name in einem Eintrag oder $FILE_NAME */
static uint32_t name_hash(const uint8_t *p)
{
    uint32_t h = 0, n = 2 + p[0] * 2U;
    while (n--)
        h = (h << 5 | h >> 27) + *p++;
    return h;
}

/* Sucht f->key; *ref = Satz, *seq seine Ausgabe. Gibt es ihn in mehreren
 * Schreibweisen, gewinnt die genaue: alle liegen auf dem Weg dorthin. f->found
 * ist danach die Pruefsumme des gefundenen Namens */
static int find_key(struct volume *v, uint32_t dir, uint32_t *ref, uint32_t *seq)
{
    struct ntfs *f = NT(v);
    uint32_t b = 0, o, depth;
    const uint8_t *e;
    int r, c, genau;

    *ref = NONE;
    for (depth = 0; depth < DEPTH; depth++) {
        r = block(v, dir, b);
        if (r)
            return r;
        for (o = f->ix_lo;; o += rd16(e + 8)) {
            e = entry(f, o);
            if (!e)
                return NK_E_IO;
            if (e[12] & E_LAST)
                break;
            c = compare(v, e, &genau);
            if (!c && (*ref == NONE || !genau)) {
                *ref = rd16(e + 4) ? NONE - 1 : rd32(e);
                *seq = rd16(e + 6);
                f->found = name_hash(e + 80);
                if (!genau)
                    return 0;
            }
            if (c < 0 || (!c && genau < 0))
                break;
        }
        if (!(e[12] & E_SUB))
            return *ref == NONE ? NK_E_NOTFOUND : 0;
        b = below(f, e);
        if (!b)
            return NK_E_IO;
    }
    return NK_E_IO;
}

static int find(struct volume *v, uint32_t dir, const char *name, uint32_t len,
                uint32_t *ref, uint32_t *seq)
{
    return set_key(NT(v), name, len) ? NK_E_NOTFOUND : find_key(v, dir, ref, seq);
}

/* Der Eintrag, der auf f->key folgt, any: der erste; danach liegt sein Block in ix.
 * Stelle oder NK_E_*. Kaputte Bloecke zaehlen als leer */
static int after(struct volume *v, uint32_t dir, int any)
{
    struct ntfs *f = NT(v);
    uint32_t b = 0, o, depth, cb = NONE, co = 0;
    const uint8_t *e;
    int r, c, genau;

    for (depth = 0; depth < DEPTH; depth++) {
        r = block(v, dir, b);
        if (r && (!b || r == NK_E_NOMEM))
            return r;
        e = 0;
        for (o = f->ix_lo; !r; o += rd16(e + 8)) {
            e = entry(f, o);
            if (!e || e[12] & E_LAST || any)
                break;
            c = compare(v, e, &genau);
            if (c < 0 || (!c && genau < 0))
                break;
        }
        if (!e)
            break;
        if (!(e[12] & E_LAST)) {
            cb = b;
            co = o;
        }
        if (!(e[12] & E_SUB) || !(b = below(f, e)))
            break;
    }
    if (cb == NONE)
        return NK_E_NOTFOUND;
    r = block(v, dir, cb);
    return r ? r : (int)co;
}

static int check_seq(struct volume *v, uint32_t id, uint32_t seq)
{
    struct ntfs *f = NT(v);
    int r = load(v, id);
    if (!r && (!(f->rec[22] & 1) || rd32(f->rec + 32) || (seq && rd16(f->rec + 16) != seq)))
        r = NK_E_IO;                    /* geloescht oder inzwischen etwas anderes */
    return r;
}

/* --- Verknuepfungen -------------------------------------------------------- */

#define LTEXT 1000

/* Ziel der Verknuepfung id als UTF-8 mit / hinten an s, das n Byte fasst; das
 * Laufwerk faellt weg: Welcher Buchstabe es unter Windows war, weiss hier keiner,
 * gemeint ist fast immer dieses. Laenge, NK_E_NOTFOUND = keine oder woandershin */
static int link_text(struct volume *v, uint32_t id, char *s, uint32_t n)
{
    uint32_t len, tag, o, l, k = 0, c;
    const uint8_t *p, *q;
    int r;
    uint8_t *a = attr(v, id, A_REPARSE, 0, &r);

    if (!a)
        return r;
    p = a + rd16(a + 20);
    len = a[8] ? 0 : rd32(a + 16);
    if (len < 20)
        return NK_E_NOTFOUND;
    tag = rd32(p);
    if (tag == 0xA000001DUL) {          /* Linux unter Windows */
        l = len - 12;
        if (l > n)
            return NK_E_NOTFOUND;
        memcpy(s, p + 12, l);
        return (int)l;
    }
    if (tag != 0xA000000CUL && tag != 0xA0000003UL)
        return NK_E_NOTFOUND;
    o = (tag == 0xA000000CUL ? 20 : 16) + rd16(p + 8);
    l = rd16(p + 10);
    if (o > len || l > len - o || l & 1)
        return NK_E_NOTFOUND;
    q = p + o;
    o = 0;
    if (l >= 8 && !memcmp(q, "\\\0?\0?\0\\\0", 8))
        o = 8;
    if (l >= o + 4 && rd16(q + o + 2) == ':') {
        o += 4;
        if (o == l)
            s[k++] = '/';
    } else if (o || (l >= 4 && !memcmp(q, "\\\0\\\0", 4)))
        return NK_E_NOTFOUND;           /* Laufwerk ohne Buchstaben, Netz */
    for (; o < l; o += 2) {
        c = rd16(q + o);
        if (k + 3 > n)
            return NK_E_NOTFOUND;
        k += utf8_put(s + k, (uint16_t)(c == '\\' ? '/' : c));
    }
    return (int)k;
}

/* Satz id ist eine Verknuepfung? */
static int is_link(struct volume *v, uint32_t id)
{
    int r;
    uint8_t *a = attr(v, id, A_STD, 0, &r);
    uint32_t tag;
    if (!a || a[8] || rd32(a + 16) < 36 || !(rd32(a + rd16(a + 20) + 32) & FA_REPARSE))
        return 0;
    a = attr(v, id, A_REPARSE, 0, &r);
    if (!a || a[8] || rd32(a + 16) < 8)
        return 0;
    tag = rd32(a + rd16(a + 20));
    return tag == 0xA000000CUL || tag == 0xA0000003UL || tag == 0xA000001DUL;
}

/* Verzeichnis, in dem das Verzeichnis id steht */
static uint32_t parent(struct volume *v, uint32_t id)
{
    int r;
    uint8_t *a = attr(v, id, A_NAME, 0, &r);
    return !a || a[8] || rd32(a + 16) < 66 ? NONE : rd32(a + rd16(a + 20));
}

/* Wohin zeigt id im Verzeichnis dir? Verfahren wie in ext.c */
static int follow(struct volume *v, uint32_t dir, uint32_t id, uint32_t *out)
{
    char *t = kmalloc(LTEXT);
    uint32_t at = 0, n, l, tiefe = 0, z, seq;
    int r = t ? link_text(v, id, t, LTEXT) : NK_E_NOMEM;

    n = r > 0 ? (uint32_t)r : 0;
    *out = dir;
    while (r >= 0 && at < n) {
        if (t[at] == '/') {
            if (!at++)
                *out = R_ROOT;
            continue;
        }
        for (l = 0; at + l < n && t[at + l] != '/'; l++)
            ;
        if (t[at] == '.' && (l == 1 || (l == 2 && t[at + 1] == '.'))) {
            if (l == 2)
                *out = parent(v, *out);
            at += l;
            if (*out == NONE)
                r = NK_E_NOTFOUND;
            continue;
        }
        r = find(v, *out, t + at, l, &z, &seq);
        at += l;
        if (!r)
            r = check_seq(v, z, seq);
        if (r)
            break;
        if (!is_link(v, z)) {
            *out = z;
            continue;
        }
        l = n - at;                     /* der Rest kommt hinter den neuen Text */
        if (++tiefe > 8) {
            r = NK_E_NOTFOUND;
            break;
        }
        memmove(t + LTEXT - l, t + at, l);
        r = link_text(v, z, t, LTEXT - l);
        if (r < 0)
            break;
        memmove(t + r, t + LTEXT - l, l);
        n = (uint32_t)r + l;
        at = 0;
    }
    kfree(t);
    /* Windows hat in jedem Benutzerprofil welche, die auf ein Verzeichnis zeigen,
     * in dem sie selbst liegen: wer Baeume abgeht, kaeme nie wieder heraus */
    for (z = dir, l = 0; r >= 0 && l < 128; l++) {
        if (z == *out)
            r = NK_E_NOTFOUND;
        if (z == R_ROOT || z == NONE)
            break;
        z = parent(v, z);
    }
    return r < 0 ? r : 0;
}

/* --- Dateien -------------------------------------------------------------- */

/* Angaben zu Satz id, gefunden in dir; Verknuepfungen stehen fuer ihr Ziel */
#ifdef CONVERT
/* Hat der Satz mehr, als eine Datei hier braucht? */
static int cv_look(struct volume *v, uint32_t id)
{
    struct ntfs *f = NT(v);
    struct list_pos l;
    uint8_t *a = 0, e[26];
    uint32_t o, len, names = 0;
    int r = load(v, id), list = 0;
    if (r)
        return r;
    while ((a = attr_next(f, a)) != 0) {
        if ((rd32(a) == A_DATA && a[9]) || rd32(a) == 0xE0 || rd32(a) == 0x100)
            cv_seen |= CV_ATTR;
        if (rd32(a) == A_NAME && !a[8] && f->rec[(uint32_t)(a - f->rec) + rd16(a + 20) + 65] != 2)
            names++;
        list |= rd32(a) == A_LIST;
    }
    if (names > 1)
        cv_seen |= CV_NAMES;
    if (list && (a = attr_in(f, A_LIST, NONE)) != 0) {
        list_start(f, &l, a);
        for (o = 0; !r && o + 26 <= l.size; o += len) {
            r = list_get(v, &l, o, e, 26, 0);
            len = rd16(e + 4);
            if (r || len < 26)
                break;
            if ((rd32(e) == A_DATA && e[6]) || rd32(e) == 0xE0 || rd32(e) == 0x100)
                cv_seen |= CV_ATTR;
            if (rd32(e) == A_NAME && rd32(e + 16) != id)
                cv_seen |= CV_NAMES;
        }
    }
    return r;
}
#endif

static int to_node(struct volume *v, uint32_t dir, uint32_t id, uint32_t seq, struct fsnode *o)
{
    struct ntfs *f = NT(v);
    uint32_t fa, isdir, tag, own = 0;
    const uint8_t *p;
    uint8_t *a;
    int r = check_seq(v, id, seq);

    memset(o, 0, sizeof *o);
#ifdef CONVERT
    if (!r)
        r = cv_look(v, id);
    if (!r && is_link(v, id))           /* nicht folgen: er bleibt zurueck */
        cv_seen |= CV_LINK;
    else
#endif
    if (!r && is_link(v, id)) {
        a = attr(v, id, A_STD, 0, &r);
        own = a ? rd32(a + rd16(a + 20) + 32) & (NKA_HIDDEN | NKA_SYSTEM) : 0;
        r = follow(v, dir, id, &fa);
        if (r == NK_E_NOMEM)
            return r;
        if (r) {                        /* ins Leere */
            o->id = id | LINK;
            o->attr = own | NKA_SYSTEM;
            o->start = N_DENY;
            return 0;
        }
        id = fa;
        r = check_seq(v, id, 0);
    }
    if (r)
        return r;
    isdir = f->rec[22] & 2;
    a = attr(v, id, A_STD, 0, &r);
    if (!a || a[8] || rd32(a + 16) < 36)
        return r ? r : NK_E_IO;
    p = a + rd16(a + 20);
    fa = rd32(p + 32);
    o->id = id == R_ROOT ? ID_ROOT : id;
    o->attr = own | (fa & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE)) |
              (isdir ? NKA_DIR : 0);
    o->mtime = when(p + 8);
    if (isdir) {
        o->attr &= ~(uint32_t)NKA_READONLY;     /* heisst dort: eigenes Symbol */
        return 0;
    }
    if (fa & 0x200)
        o->start |= N_HOLE;
    if (fa & (0x1000 | 0x400000))       /* liegt woanders (OneDrive, Band) */
        o->start |= N_DENY;
    if (fa & FA_REPARSE) {
        a = attr(v, id, A_REPARSE, 0, &r);
        tag = a && !a[8] && rd32(a + 16) >= 8 ? rd32(a + rd16(a + 20)) : 0;
        if (tag == 0x80000017UL || tag == 0x80000013UL)
            o->start |= N_DENY;         /* von Windows 10 gepackt, zusammengelegt:
                                         * hier staenden nur Nullen */
    }
    a = attr(v, id, A_DATA, 0, &r);
    if (!a)
        return r == NK_E_NOTFOUND ? 0 : r;
    if (!a[8]) {
        o->size = o->extra = rd32(a + 16);
        o->start |= N_RES;
        return 0;
    }
    o->size = rd32(a + 52) ? ~0UL : rd32(a + 48);
    o->extra = rd32(a + 60) ? ~0UL : rd32(a + 56);
    if (rd32(a + 52) || rd16(a + 12) & 0x4000)
        o->start |= N_DENY;             /* ab 4 GB, verschluesselt */
    if (rd16(a + 12) & 0x8000)
        o->start |= N_HOLE;
    if (rd16(a + 12) & 0xFF && a[34]) {
        o->start |= N_COMP | (uint32_t)a[34] << 8;
        if ((rd16(a + 12) & 0xFF) != 1 || f->csh + a[34] < 3 || f->csh + a[34] > 7)
            o->start |= N_DENY;
    }
    return 0;
}

static uint32_t rec_of(const struct vnode *vn)
{
    return vn->n.id == ID_ROOT ? R_ROOT : vn->n.id;
}

/* gehoert NTFS selbst */
static int sacred(uint32_t id)
{
    return id < R_USER && id != R_ROOT;
}

static int lookup1(struct vnode *dir, const char *name, uint32_t len, struct fsnode *out)
{
    uint32_t ref, seq;
    struct ntfs *f = NT(dir->vol);
    uint32_t h;
    int r = find(dir->vol, rec_of(dir), name, len, &ref, &seq);
    if (r)
        return r;
    h = f->found;                       /* to_node sucht vielleicht weiter */
    r = to_node(dir->vol, rec_of(dir), ref, seq, out);
    if (!r && (out->id != ref || !(out->attr & NKA_DIR)))       /* siehe hit_of */
        f->hit[f->hturn++ % NHIT] = (struct hit){ rec_of(dir), out->id, ref, h };
    return r;
}

/* *pos zaehlt die Namen; wo der letzte steht, weiss ein cursor. Die Reihenfolge ist
 * die der Namen, so geht keiner verloren, wenn dabei geloescht wird */
static int readdir1(struct vnode *dir, uint32_t *pos, struct fsnode *out, char *name)
{
    struct volume *v = dir->vol;
    struct ntfs *f = NT(v);
    uint32_t id = rec_of(dir), i, k, ref, fa, seq;
    struct cursor *c = 0;
    const uint8_t *e;
    int r = 0, o;

    f->iname = I_NAMES;
    for (i = 0; *pos && i < NCUR; i++)
        if (f->cur[i] && f->cur[i]->dir == id && f->cur[i]->n == *pos)
            c = f->cur[i];
    if (!c) {
        i = f->turn++ % NCUR;
        c = f->cur[i];
        if (!c && !(c = f->cur[i] = kmalloc(sizeof *c)))
            return NK_E_NOMEM;
        c->dir = NONE;
    }
    if (*pos && c->dir == NONE) {       /* kennt niemand mehr: von vorn zaehlen */
        for (i = 0, k = *pos, *pos = 0; i < k && !r; i++)
            r = readdir1(dir, pos, out, name);
        if (r)
            return r;
        return readdir1(dir, pos, out, name);
    }
    for (;;) {
        o = -1;
        if (c->dir == id && c->gen == f->gen && !block(v, id, c->b)) {
            e = entry(f, c->off);       /* gleich dahinter, wenn nichts dazwischen haengt */
            if (e && (e = entry(f, c->off + rd16(e + 8))) != 0 && !(e[12] & (E_LAST | E_SUB)))
                o = (int)(e - f->ix);
        }
        if (o < 0) {
            if (c->dir == id) {
                f->klen = c->len;
                memcpy(f->key, c->name, c->len * 2);
            }
            o = after(v, id, c->dir != id);
            if (o < 0) {
                c->dir = NONE;
                return o;
            }
        }
        e = f->ix + o;
        c->dir = id;
        c->n = *pos;
        c->gen = f->gen;
        c->b = f->ix_b;
        c->off = (uint32_t)o;
        c->len = e[80];
        memcpy(c->name, e + 82, e[80] * 2U);
        ref = rd32(e);
        /* DOS-Namen hat ein eigener Eintrag; die ersten Saetze gehoeren NTFS */
        if (e[81] == 2 || rd16(e + 4) || ref < R_USER || !e[80])
            continue;
        for (i = 0, k = 0; i < e[80]; i++)
            k += utf8_put(name + k, (uint16_t)rd16(e + 82 + 2 * i));
        name[k] = 0;
        fa = rd32(e + 72);
        seq = rd16(e + 6);
#ifdef CONVERT
        fa |= FA_REPARSE;               /* immer im Satz nachsehen */
#endif
        if (fa & FA_REPARSE) {
            r = to_node(v, id, ref, seq, out);
            if (r == NK_E_NOMEM)
                return r;
#ifdef CONVERT
            if (r)
                return r;
#endif
            if (r)
                continue;
        } else {
            memset(out, 0, sizeof *out);
            out->id = ref;
            out->attr = fa & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE);
            if (fa & 0x10000000UL)
                out->attr = (out->attr & ~(uint32_t)NKA_READONLY) | NKA_DIR;
            else
                out->size = rd32(e + 68) ? ~0UL : rd32(e + 64);
            out->mtime = when(e + 32);
        }
        if (f->marked)
            vnode_peek(v, out->id, out);        /* dort steht das Neueste */
        c->n = ++*pos;
        return 0;
    }
}

static int ntfs_open(struct vnode *vn, uint32_t flags)
{
    return vn->n.start & N_DENY || (flags & NKF_WRITE && sacred(vn->n.id)) ? NK_E_DENIED : 0;
}

/* Sektoren s bis s + n der Datei in Clustern nach pg, das bei Sektor s0 anfaengt.
 * put: von dort auf die Platte; 2 = es sind Nullen, Luecken bleiben welche */
static int plain(struct vnode *vn, uint32_t s, uint32_t n, void *const *pg, uint32_t s0, int put)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint32_t o, run, i, lba;
    int r = 0;
    while (!r && n) {
        r = seek(v, &f->file, vn->n.id, A_DATA, s >> f->csh);
        if (r)
            break;
        o = s - (f->file.vcn << f->csh);
        /* n beginnt vielleicht mitten im Cluster und reicht dann in einen mehr */
        run = f->file.n - (o >> f->csh) > (n >> f->csh) + 1 ? n : (f->file.n << f->csh) - o;
        if (run > n)
            run = n;
        lba = (f->file.lcn << f->csh) + o;
        if (f->file.lcn == NONE) {
            if (put == 1)
                r = NK_E_IO;
            for (i = s - s0; !put && i < s - s0 + run; i++)
                memset((char *)pg[i >> 3] + (i & 7) * 512, 0, 512);
        } else if (put) {
            f->wrote = 1;
            r = v->dev->write(v->dev, v->start + lba, run, pg, s - s0);
        } else
            r = v->dev->read(v->dev, v->start + lba, run, pg, s - s0);
        s += run;
        n -= run;
    }
    return r;
}

/* Gepackte Einheit: Byte pos davon, aus dem Cache */
struct packed { uint32_t vcn, pos, end; const uint8_t *p; };

static int get(struct vnode *vn, struct packed *u)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    if (u->pos >= u->end)
        return NK_E_IO;
    if (!u->p || !(u->pos & 511)) {
        uint32_t s = u->pos >> 9, c = u->vcn + (s >> f->csh);
        int r = seek(v, &f->file, vn->n.id, A_DATA, c);
        if (r)
            return r;
        if (f->file.lcn == NONE)
            return NK_E_IO;
        u->p = fs_sector(v, &f->m, ((f->file.lcn + c - f->file.vcn) << f->csh) +
                                   (s & ((1UL << f->csh) - 1)));
        if (!u->p)
            return f->m.err;
    }
    return u->p[u->pos++ & 511];
}

/* LZNT1: ein Stueck von q nach d (4096 Byte) */
static int expand(const uint8_t *q, uint32_t n, uint8_t *d)
{
    const uint8_t *end = q + n;
    uint32_t o = 0, tag, i, t, sh = 12, l, back;
    while (q < end && o < PAGE_SIZE) {
        tag = *q++;
        for (i = 0; i < 8 && q < end && o < PAGE_SIZE; i++, tag >>= 1) {
            if (!(tag & 1)) {
                d[o++] = *q++;
                continue;
            }
            if (end - q < 2)
                return NK_E_IO;
            t = rd16(q);
            q += 2;
            /* je weiter hinten, desto mehr Bits fuer den Abstand */
            while (sh > 4 && o > 1UL << (16 - sh))
                sh--;
            back = (t >> sh) + 1;
            l = (t & ((1UL << sh) - 1)) + 3;
            if (back > o || l > PAGE_SIZE - o)
                return NK_E_IO;
            for (; l; l--, o++)
                d[o] = d[o - back];
        }
    }
    memset(d + o, 0, PAGE_SIZE - o);
    return 0;
}

/* Seite idx einer gepackten Datei. Je 16 Cluster sind eine Einheit: ganz da =
 * nicht gepackt, gar nicht = Nullen, sonst Stuecke zu 4 KB hintereinander */
static int unpacked(struct vnode *vn, uint32_t idx, void *const *pg)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint32_t cu = vn->n.start >> 8 & 15, ush = cu + f->csh - 3;     /* Seiten je Einheit */
    uint32_t n = 1UL << cu, have, k, l, i;
    struct packed u = { .vcn = idx >> ush << cu };
    int r, c;

    for (have = 0; have < n; have = f->file.vcn + f->file.n - u.vcn) {
        r = seek(v, &f->file, vn->n.id, A_DATA, u.vcn + have);
        if (r)
            return r;
        if (f->file.lcn == NONE)
            break;
    }
    if (have >= n)
        return plain(vn, idx << 3, 8, pg, idx << 3, 0);
    u.end = have << (f->csh + 9);
    for (k = idx & ((1UL << ush) - 1);; k--) {
        l = 0;
        if (u.pos + 2 <= u.end) {
            r = get(vn, &u);
            c = r < 0 ? r : get(vn, &u);
            if (c < 0)
                return c;
            l = (uint32_t)r | (uint32_t)c << 8;
        }
        if (!l) {                       /* zu Ende: der Rest sind Nullen */
            memset(pg[0], 0, PAGE_SIZE);
            return 0;
        }
        if (!k)
            break;
        u.pos += (l & 0xFFF) + 1;
        u.p = 0;
    }
    f->ix_dir = NONE;                   /* ix ist hier der Zwischenspeicher */
    n = (l & 0xFFF) + 1;
    for (i = 0; i < n; i += k) {        /* sektorweise */
        r = get(vn, &u);
        if (r < 0)
            return r;
        u.pos--;
        k = 512 - (u.pos & 511);
        if (k > n - i)
            k = n - i;
        if (k > u.end - u.pos)
            return NK_E_IO;
        memcpy(f->ix + i, u.p + (u.pos & 511), k);
        u.pos += k;
    }
    if (l & 0x8000)
        return expand(f->ix, n, pg[0]);
    memcpy(pg[0], f->ix, n);
    memset((char *)pg[0] + n, 0, PAGE_SIZE - n);
    return 0;
}

static int read1(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t s = idx << 3, len, end, i, o;
    const uint8_t *a;
    int r = 0;

    if (vn->n.id == ID_META) {
        end = v->sectors > s ? v->sectors - s : 0;
        if (end > n << 3)
            end = n << 3;
        if (end)
            r = v->dev->read(v->dev, v->start + s, end, pg, 0);
        if (!r)
            fs_tail(vn, idx, n, end, pg);
        return r;
    }
    len = vn->n.extra < vn->n.size ? vn->n.extra : vn->n.size;
    if (vn->n.start & N_RES) {
        a = attr(v, vn->n.id, A_DATA, 0, &r);
        if (!a || a[8])
            return r ? r : NK_E_IO;
        if (len > rd32(a + 16))
            len = rd32(a + 16);
        for (i = 0; i < n; i++) {
            o = (idx + i) << PAGE_SHIFT;
            end = o >= len ? 0 : len - o > PAGE_SIZE ? PAGE_SIZE : len - o;
            memcpy(pg[i], a + rd16(a + 20) + o, end);
            memset((char *)pg[i] + end, 0, PAGE_SIZE - end);
        }
        return 0;
    }
    end = (len >> 9) + ((len & 511) != 0);
    end = end > s ? end - s : 0;
    if (end > n << 3)
        end = n << 3;
    if (vn->n.start & N_COMP)
        for (i = 0; !r && i < n && i << 3 < end; i++)
            r = unpacked(vn, idx + i, pg + i);
    else if (end)
        r = plain(vn, s, end, pg, s, 0);
    if (r)
        return r;
    fs_tail(vn, idx, n, end, pg);
    if (len & 511 && end && s + end == (len >> 9) + 1)
        memset((char *)pg[(end - 1) >> 3] + ((end - 1) & 7) * 512 + (len & 511), 0,
               512 - (len & 511));
    return 0;
}

static uint32_t kb(const struct ntfs *f, uint32_t clus)
{
    return f->csh ? clus << (f->csh - 1) : clus >> 1;
}

static uint8_t *a_page(void)
{
    uint32_t p = page_alloc();
    return p == NOPAGE ? 0 : hal_p2v(p);
}

#include "ntfsw.h"

static int ntfs_space(struct volume *v, uint32_t *free_kb)
{
    struct ntfs *f = NT(v);
    int r = 0;
    uint32_t n;
    RETRY(v, r = count_free(v));
    n = f->nfree + f->npend;
    *free_kb = kb(f, n > MARGIN ? n - MARGIN : 0);  /* die gibt es nicht fuer Dateien */
    return r;
}

static int ntfs_lookup(struct vnode *dir, const char *name, uint32_t len, struct fsnode *out)
{
    int r;
    RETRY(dir->vol, r = lookup1(dir, name, len, out));
    return r;
}

static int ntfs_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out, char *name)
{
    uint32_t p = *pos;
    int r;
    RETRY(dir->vol, (*pos = p, r = readdir1(dir, pos, out, name)));
    return r;
}

static int ntfs_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    int r;
    RETRY(vn->vol, r = read1(vn, idx, n, pg));
    return r;
}

static int ntfs_ident(struct volume *v, void *page, uint32_t *serial)
{
    int r = v->dev->read(v->dev, v->start, 1, &page, 0);
    if (!r)
        *serial = rd32((uint8_t *)page + 0x48);
    return r;
}

/* --- Einhaengen ------------------------------------------------------------ */

static void ntfs_unmount(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t i;
    if (f->m.pg)
        cache_put(f->m.pg);
    if (f->rec)
        page_free(hal_v2p(f->rec));
    if (f->ix)
        page_free(hal_v2p(f->ix));
    drop_pages(f);
    for (i = 0; i < NCUR; i++)
        kfree(f->cur[i]);
    for (i = 0; i < NCHUNK; i++)
        kfree(f->mft[i]);
    kfree(f);
    v->priv = 0;
    if (v->root)
        vnode_put(v->root);
    v->root = 0;
}

/* Groesse von Saetzen und Bloecken: Cluster, oder negativ als 2er-Logarithmus */
static uint32_t size_of(uint32_t b, uint32_t csh)
{
    return b >= 0x80 ? (b < 0xF0 ? 0 : 1UL << (256 - b)) : csh > 3 ? 0 : b << (csh + 9);
}

/* Wo liegt $MFT? Ihre weiteren Teile stehen in Saetzen, die schon bekannt sind */
static int map_mft(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t vcn = 0, clus, i;
    uint8_t *a;
    int r;

    a = attr(v, R_MFT, A_DATA, 0, &r);
    if (!a || !a[8])
        return r ? r : NK_E_FORMAT;
    /* alles Belegte, nicht nur bis zum Ende: dort waechst sie weiter */
    if (rd32(a + 44) >> (f->csh + 8))
        return NK_E_FORMAT;
    clus = (rd32(a + 40) >> 9 >> f->csh) | (f->csh + 9 < 32 ? rd32(a + 44) << (23 - f->csh) : 0);
    for (i = 0; vcn < clus; i++) {
        r = seek(v, &f->file, R_MFT, A_DATA, vcn);
        if (r)
            return r;
        if (f->file.lcn == NONE || i / CHUNK >= NCHUNK)
            return NK_E_FORMAT;
        if (!f->mft[i / CHUNK] && !(f->mft[i / CHUNK] = kmalloc(CHUNK * sizeof(struct piece))))
            return NK_E_NOMEM;
        *mft_piece(f, i) = (struct piece){ f->file.vcn, f->file.lcn, f->file.n };
        f->nmft = i + 1;
        vcn = f->file.vcn + f->file.n;
    }
    return 0;
}

/* Bootsektor, Protokoll und $MFT; CHKDSK faengt genauso an (chk/ntfs.c). Danach, auch
 * nach einem Fehler, gehoert ntfs_unmount dazu, wenn v->priv steht */
static int begin(struct volume *v)
{
    struct ntfs *f = kmalloc(sizeof *f);
    const uint8_t *p;
    uint32_t k, sec;
    int r;

    v->priv = f;
    if (!f)
        return NK_E_NOMEM;
    memset(f, 0, sizeof *f);
    f->rec_no = f->ix_dir = f->file.id = f->sys.id = NONE;
    f->rec = a_page();
    f->ix = a_page();
    f->mft[0] = kmalloc(CHUNK * sizeof(struct piece));
    if (!f->rec || !f->ix || !f->mft[0])
        return NK_E_NOMEM;
    p = fs_sector(v, &f->m, 0);
    if (!p)
        return f->m.err;
    /* Sektoren zu 512 bis 4096 Byte, Cluster bis 2 MB */
    k = rd16(p + 11);
    if ((k != 512 && k != 1024 && k != 2048 && k != 4096) || rd32(p + 0x34) || !p[13])
        return NK_E_FORMAT;
    sec = p[13] > 0x80 ? 1UL << (256 - p[13] > 16 ? 16 : 256 - p[13]) : p[13];
    sec *= k >> 9;
    if (sec & (sec - 1) || sec > 4096)
        return NK_E_FORMAT;
    while (sec >> f->csh > 1)
        f->csh++;
    f->rsize = size_of(p[0x40], f->csh);
    f->isize = size_of(p[0x44], f->csh);
    if (f->rsize < 1024 || f->rsize > PAGE_SIZE || f->isize < 512 || f->isize > PAGE_SIZE ||
        f->rsize & (f->rsize - 1) || f->isize & (f->isize - 1))
        return NK_E_FORMAT;
    while (512UL << f->rsh < f->rsize)
        f->rsh++;
    f->vsh = 512UL << f->csh <= f->isize ? f->csh : 0;
    sec = rd32(p + 0x2C) || rd32(p + 0x28) > v->sectors / (k >> 9) ? v->sectors :
          rd32(p + 0x28) * (k >> 9);
    f->nclus = sec >> f->csh;
    v->serial = rd32(p + 0x48);
    /* die ersten vier Saetze liegen immer am Stueck: $LogFile braucht replay */
    k = (4 * f->rsize + (512UL << f->csh) - 1) >> 9 >> f->csh;
    if (rd32(p + 0x30) >= f->nclus || k > f->nclus - rd32(p + 0x30))
        return NK_E_FORMAT;
    *mft_piece(f, 0) = (struct piece){ 0, rd32(p + 0x30), k };
    f->nmft = 1;
    f->mirr = rd32(p + 0x38);
    r = replay(v);
    return r ? r : map_mft(v);
}

static int ntfs_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR };
    struct ntfs *f;
    uint32_t i;
    uint8_t *a;
    int r = begin(v);

    f = NT(v);
    if (r)
        goto nein;
    memcpy(v->type, "NTFS", 5);
    memset(v->label, 0, sizeof v->label);
    v->total_kb = kb(f, f->nclus);
    v->dirty_mount = 0;
    f->nfree = NONE;
    a = attr(v, R_VOLUME, A_VOLNAME, 0, &r);
    if (a && !a[8])
        for (i = 0; i < rd32(a + 16) >> 1 && i < 11; i++)
            v->label[i] = (char)(uni_cp437((uint16_t)rd16(a + rd16(a + 20) + 2 * i)) ?: '_');
    r = block(v, R_ROOT, 0);
    if (!r) {
        v->root = vnode_get(v, &n);
        if (v->root) {
            writable(v);
            return 0;
        }
        r = NK_E_NOMEM;
    }
nein:
    if (f)
        ntfs_unmount(v);
    *v->type = 0;
    return r == NK_E_NOMEM ? r : NK_E_FORMAT;
}

const struct fs_ops ntfs_ops = {
    .name = "NTFS", .mount = ntfs_mount, .unmount = ntfs_unmount,
    .lookup = ntfs_lookup, .readdir = ntfs_readdir, .read = ntfs_read,
    .prepare = ntfs_prepare, .write = ntfs_write, .extend = ntfs_extend,
    .truncate = ntfs_truncate, .fill = ntfs_fill, .create = ntfs_create,
    .remove = ntfs_remove, .rename = ntfs_rename,
    .commit = ntfs_commit, .clean = ntfs_clean,
    .space = ntfs_space, .label = ntfs_label, .ident = ntfs_ident,
    .open = ntfs_open,
};

#ifdef CONVERT
static int cv_ntfs_used(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t i, n;
    int r = 0;
    const uint8_t *p = 0;
    for (i = 0; i < f->nclus; i += n) {
        if (!p || !(i & 4095)) {
            p = sys_sector(v, R_BITMAP, A_DATA, i >> 12, &r);
            if (!p)
                return r;
        }
        for (n = 0; (!n || (i + n) & 4095) && i + n < f->nclus && p[(i + n) >> 3 & 511] >> ((i + n) & 7) & 1; n++)
            ;
        if (n)
            cv_used(i << f->csh, n << f->csh);
        n += !n;
    }
    cv_used(v->sectors - 1, 1);
    return 0;
}
static uint32_t cv_ntfs_map(struct vnode *vn, uint32_t sec, uint32_t *run)
{
    struct ntfs *f = NT(vn->vol);
    uint32_t c = sec >> f->csh, in = sec & ((1UL << f->csh) - 1);
    if (vn->n.start & (N_RES | N_COMP) || seek(vn->vol, &f->file, vn->n.id, A_DATA, c) || f->file.lcn == NONE)
        return 0;
    *run = ((f->file.n - (c - f->file.vcn)) << f->csh) - in;
    return ((f->file.lcn + c - f->file.vcn) << f->csh) + in;
}
static uint32_t cv_ntfs_unit(struct volume *v, uint32_t *base)
{
    *base = 0;
    return 1UL << NT(v)->csh;
}
const struct cv_ops ntfs_cv = { cv_ntfs_used, cv_ntfs_map, cv_ntfs_unit };
#endif
