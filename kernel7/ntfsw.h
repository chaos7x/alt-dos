/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NTFS schreiben; Teil von ntfs.c
 *
 * Eigener Code; Aufbau nachgelesen in ntfs-3g (GPLv2+) und Microsofts Doku.
 *
 * Kein Absturz darf das Laufwerk halb geaendert zuruecklassen. Windows hat dafuer
 * $LogFile, dessen Inhalt nur Windows versteht. Ist es sauber beendet, darf man es
 * leeren (lauter FFh), Windows legt es dann neu an. Solange AT-DOS schreibt, benutzt es
 * den Platz selbst: ab Sektor JPOS erst alle geaenderten Sektoren der Verwaltung, dann
 * ein Kopf mit Pruefsumme, der sie gueltig macht, und erst danach kommen sie an ihre
 * Stelle (tx). Beim naechsten Einhaengen holt replay das nach. Solange ist das Laufwerk
 * ausserdem als "in Benutzung" gekennzeichnet. Startet nach einem Absturz zuerst NT 3.51,
 * oeffnet es das Laufwerk nicht ("beschaedigt"), auch nicht nach CHKDSK /F, bis AT-DOS
 * nachgeholt hat; so aendert niemand etwas an einem halben Stand.
 *
 * Was frei wird, sammelt pend; belegen laesst es sich erst nach dem naechsten commit,
 * sonst stuende nach einem Absturz Neues in alten Dateien.
 *
 * REGELN: Jeder Aufruf von aussen laeuft zwischen enter und leave: dazwischen darf der
 * Cache keine Datenseiten schreiben, um Speicher zu bekommen, das benutzte rec und ix.
 * Vorher sorgt ready dafuer, dass Platz, Saetze und Speicher reichen; scheitert danach noch
 * etwas, nachdem schon Sektoren geaendert sind, nimmt das Laufwerk nichts mehr an
 * (leave), und auf der Platte bleibt der letzte ganze Stand. */

#define JPOS   24                       /* Sektor in $LogFile; nicht am Anfang */
#define JMAGIC 0x4A544144UL             /* "DATJ" */
#define JTAGS  1016                     /* so viele Nummern fasst der Kopf */
#define J_HEAD 32
#define LENT   2048                     /* img: Zwischenspeicher fuer Eintraege */
#define NENT   3072
#define MARGIN 24                       /* so viele Cluster braucht die Verwaltung */

static void wr16(uint8_t *p, uint32_t n) { *(uint16_t *)p = (uint16_t)n; }
static void wr32(uint8_t *p, uint32_t n) { *(uint32_t *)p = n; }
static void wr64(uint8_t *p, uint64_t n) { *(uint64_t *)p = n; }
#define ALIGN8(n) (((n) + 7) & ~7U)

static int tx(struct volume *v);
static int ntfs_commit(struct volume *v);
static int ensure(struct volume *v, uint32_t id, uint32_t need, int whole);

/* Lesen: reicht der Speicher nicht, erst Geaendertes schreiben, dann noch einmal.
 * Auch die Verwaltung wird darueber gelesen, mitten in der Suche in einem Baum:
 * iname danach wie vorher */
#define RETRY(v, x) do {                                        \
    uint8_t old_ = (v)->flushing;                               \
    uint32_t in_ = NT(v)->iname;                                \
    int again_;                                                 \
    for (again_ = 0; again_ < 2; again_++) {                    \
        (v)->flushing = 1;                                      \
        NT(v)->iname = I_NAMES;                                 \
        x;                                                      \
        (v)->flushing = old_;                                   \
        if (r != NK_E_NOMEM || old_ || cache_flush(v))          \
            break;                                              \
    }                                                           \
    NT(v)->iname = in_;                                         \
} while (0)

/* --- Saetze aendern -------------------------------------------------------- */

/* neue Pruefnummer; die Bytes, die ihr weichen, kommen nach vorn */
static void stamp(uint8_t *b, uint32_t size)
{
    uint32_t o = rd16(b + 4), u = (rd16(b + o) + 1) & 0xFFFF, i;
    if (!u || u == 0xFFFF)
        u = 1;
    wr16(b + o, u);
    for (i = 1; i <= size >> 9; i++)
        wr16(b + o + 2 * i, rd16(b + i * 512 - 2));
}

/* Sektor i von b (stamp ist erledigt) nach s */
static int put_sector(struct volume *v, uint32_t s, const uint8_t *b, uint32_t i)
{
    uint8_t *q = s == NONE ? 0 : w_sector(v, s);
    if (!q)
        return s == NONE ? NK_E_IO : NT(v)->m.err;
    memcpy(q, b + i * 512, 510);
    wr16(q + 510, rd16(b + rd16(b + 4)));
    return 0;
}

/* Satz in rec zurueck an seine Stelle */
static int store(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t i, no = f->rec_no;
    int r = no == NONE ? NK_E_IO : 0;
    stamp(f->rec, f->rsize);
    for (i = 0; !r && i < 1UL << f->rsh; i++) {
        r = put_sector(v, rec_sec(f, no, i), f->rec, i);
        if (!r && no < f->nmirr)        /* die ersten gibt es doppelt */
            r = put_sector(v, (f->mirr << f->csh) + (no << f->rsh) + i, f->rec, i);
    }
    if (f->file.in == no)
        f->file.id = NONE;
    if (f->sys.in == no)
        f->sys.id = NONE;
    if (r)
        f->rec_no = NONE;
    return r;
}

static uint32_t space(const struct ntfs *f) { return f->rsize - rd32(f->rec + 24); }

/* Attribut a in rec bekommt len Byte; der Rufer hat space geprueft */
static void a_size(struct ntfs *f, uint8_t *a, uint32_t len)
{
    uint32_t old = rd32(a + 4), end = rd32(f->rec + 24);
    memmove(a + len, a + old, f->rec + end - (a + old));
    if (len > old)
        memset(a + old, 0, len - old);
    if (len)
        wr32(a + 4, len);
    wr32(f->rec + 24, end + len - old);
}

/* Attribut aus img in den Satz, sortiert nach Art und Beginn */
static uint8_t *a_insert(struct ntfs *f, const uint8_t *img)
{
    uint32_t end = rd32(f->rec + 24), len = rd32(img + 4), inst = rd16(f->rec + 40);
    uint8_t *a = 0, *b, *p = f->rec + rd16(f->rec + 20);
    while ((b = attr_next(f, a)) != 0 &&
           (rd32(b) < rd32(img) || (rd32(b) == rd32(img) && (!b[8] || low_vcn(b) <= low_vcn(img))))) {
        a = b;
        p = a + rd32(a + 4);
    }
    memmove(p + len, p, f->rec + end - p);
    memcpy(p, img, len);
    wr16(p + 14, inst);
    wr16(f->rec + 40, inst + 1);
    wr32(f->rec + 24, end + len);
    return p;
}

/* Inhalt eines Attributs im Satz wird n Byte lang, Neues ist 0 */
static void r_size(struct ntfs *f, uint8_t *a, uint32_t n)
{
    uint32_t o = rd16(a + 20), old = rd32(a + 16);
    a_size(f, a, ALIGN8(o + n));
    if (n > old)
        memset(a + o + old, 0, n - old);
    wr32(a + 16, n);
}
/* so viel mehr Platz braucht das */
static uint32_t r_need(const uint8_t *a, uint32_t n)
{
    uint32_t l = ALIGN8(rd16(a + 20) + n);
    return l > rd32(a + 4) ? l - rd32(a + 4) : 0;
}

static uint8_t *by_inst(struct ntfs *f, uint32_t type, uint32_t inst)
{
    uint8_t *a = 0;
    while ((a = attr_next(f, a)) != 0)
        if (rd32(a) == type && rd16(a + 14) == inst)
            return a;
    return 0;
}

/* --- Bitmaps und Platz ------------------------------------------------------- */

/* n Bits ab i des Attributs setzen oder loeschen */
static int set_bits(struct volume *v, uint32_t id, uint32_t type, uint32_t i, uint32_t n, int on)
{
    struct ntfs *f = NT(v);
    uint32_t s;
    uint8_t *p;
    int r;
    while (n) {
        r = where(v, &f->sys, id, type, i >> 12, &s);
        if (r)
            return r;
        p = w_sector(v, s);
        if (!p)
            return f->m.err;
        do {
            if (!(i & 31) && n >= 32 && (i & 4095) <= 4064) {
                wr32(p + (i >> 3 & 511), on ? NONE : 0);
                i += 32;
                n -= 32;
                continue;
            }
            if (on)
                p[i >> 3 & 511] |= (uint8_t)(1 << (i & 7));
            else
                p[i >> 3 & 511] &= (uint8_t)~(1 << (i & 7));
            i++;
            n--;
        } while (n && i & 4095);
    }
    return 0;
}

/* Freie Cluster zaehlen, wenn das noch keiner getan hat */
static int count_free(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t i, k, w, n = 0;
    int r;

    if (f->nfree != NONE)
        return 0;
    for (i = 0; i < f->nclus; i += 4096) {
        const uint8_t *p = sys_sector(v, R_BITMAP, A_DATA, i >> 12, &r);
        if (!p)
            return r;
        for (k = 0; k < 4096 && i + k < f->nclus; k += 32) {
            w = ~rd32(p + (k >> 3));
            if (f->nclus - i - k < 32)
                w &= (1UL << (f->nclus - i - k)) - 1;
            if (w == NONE)
                n += 32;
            else
                for (; w; w &= w - 1)
                    n++;
        }
    }
    f->nfree = n;
    return 0;
}

#ifdef CONVERT
static uint8_t cv_here;                 /* auch, wo Altes steht */
#endif
/* Erstes Stueck aus mindestens min freien Clustern in [at, end), hoechstens want */
static int scan(struct volume *v, uint32_t at, uint32_t end, uint32_t min, uint32_t want,
                uint32_t *lcn, uint32_t *got)
{
    uint32_t run = 0, st = 0, w, k;
    const uint8_t *p = 0;
    int r;
    while (at < end) {
        if (!p || !(at & 4095)) {
            p = sys_sector(v, R_BITMAP, A_DATA, at >> 12, &r);
            if (!p)
                return r;
        }
        w = rd32(p + (at >> 5 & 127) * 4) >> (at & 31);
#ifdef CONVERT
        if (!cv_here)
            w |= cv_busy32((at & ~31UL) << NT(v)->csh, NT(v)->csh) >> (at & 31);
#endif
        k = 32 - (at & 31);
        if (w & 1 || (w == NONE >> (at & 31))) {
            if (run >= min)
                break;
            run = 0;
            for (; k && w & 1; k--, at++)
                w >>= 1;
            continue;
        }
        if (!run)
            st = at;
        for (; k && !(w & 1) && at < end && run < want; k--, at++, run++)
            w >>= 1;
        if (run >= want)
            break;
    }
    if (run < min)
        return NK_E_FULL;
    *lcn = st;
    *got = run;
    return 0;
}

/* Bis zu want Cluster am Stueck, am liebsten ab goal */
static int alloc(struct volume *v, uint32_t goal, uint32_t want, uint32_t *lcn, uint32_t *got)
{
    struct ntfs *f = NT(v);
    const struct piece *m = mft_piece(f, f->nmft - 1);
    uint32_t z0 = m->lcn + m->n, z1 = z0 + (f->nclus >> 3), min = want < 16 ? want : 16, st = f->hint;
    int r = NK_E_FULL;

    if (z1 > f->nclus)
        z1 = f->nclus;
    if (goal < f->nclus) {
        r = scan(v, goal, f->nclus - goal > want ? goal + want : f->nclus, 1, want, lcn, got);
        if (!r && *lcn != goal)
            r = NK_E_FULL;
    }
    /* hinter $MFT Platz lassen, solange es geht: sie soll am Stueck bleiben */
    if (st >= z0 && st < z1)
        st = z1;
    if (r == NK_E_FULL)
        r = scan(v, st, st < z0 ? z0 : f->nclus, min, want, lcn, got);
    if (r == NK_E_FULL && st < z0)
        r = scan(v, z1, f->nclus, min, want, lcn, got);
    if (r == NK_E_FULL)
        r = scan(v, 0, z0, min, want, lcn, got);
    if (r == NK_E_FULL && st >= z1)
        r = scan(v, z1, f->nclus, min, want, lcn, got);
    if (r == NK_E_FULL && min > 8)
        r = scan(v, 0, f->nclus, 8, want, lcn, got);
    if (r == NK_E_FULL)
        r = scan(v, 0, f->nclus, 1, want, lcn, got);
    if (!r)
        r = set_bits(v, R_BITMAP, A_DATA, *lcn, *got, 1);
    if (r)
        return r;
    f->nfree -= *got;
    f->hint = *lcn + *got;
#ifdef CONVERT
    cv_mark(*lcn << f->csh, *got << f->csh);
#endif
    return 0;
}

#ifdef CONVERT
/* Cluster fuer den Inhalt der Datei: die, in denen er schon steht */
static int alloc_data(struct volume *v, uint32_t goal, uint32_t want, uint32_t *lcn, uint32_t *got)
{
    struct ntfs *f = NT(v);
    uint32_t n = want, s = cv_next(&n), c = s >> f->csh;
    int r;
    if (s && c < f->nclus) {
        cv_here = 1;
        r = scan(v, c, f->nclus - c > n ? c + n : f->nclus, 1, n, lcn, got);
        cv_here = 0;
        if (r && r != NK_E_FULL)
            return r;
        if (!r && *lcn == c) {
            r = set_bits(v, R_BITMAP, A_DATA, c, *got, 1);
            f->nfree -= *got;
            return r ? r : cv_got(s, *got, 1);
        }
        if (!r)
            n = *lcn - c;               /* bis dahin ist belegt */
    }
    r = alloc(v, goal, n, lcn, got);
    return r ? r : cv_got(*lcn << f->csh, *got, 0);
}
#endif

/* n Cluster werden mit dem naechsten commit frei; meta: die Verwaltung stand darin */
static void later(struct volume *v, uint32_t lcn, uint32_t n, int meta)
{
    struct ntfs *f = NT(v);
    struct pend *p = f->pend;
    f->mfree |= (uint8_t)meta;
    f->npend += n;
    if (p && p->n && p->r[p->n - 1].lcn + p->r[p->n - 1].n == lcn) {
        p->r[p->n - 1].n += n;
        return;
    }
    if (!p || p->n == 250) {
        p = kmalloc(sizeof *p);
        if (!p) {                       /* bleibt belegt: CHKDSK findet sie */
            f->npend -= n;
            f->leak = 1;
            return;
        }
        p->next = f->pend;
        p->n = 0;
        f->pend = p;
    }
    p->r[p->n].lcn = lcn;
    p->r[p->n++].n = n;
}

/* Gibt pend frei, soweit es noch ins Protokoll passt */
static int free_pend(struct volume *v)
{
    struct ntfs *f = NT(v);
    struct pend *p;
    int r = 0;
    while (!r && (p = f->pend) != 0 && f->nmeta + 32 < f->jcap) {
        if (p->n) {
            uint32_t lcn = p->r[p->n - 1].lcn, n = p->r[p->n - 1].n, k = n;
            if (k > 16 * 4096)
                k = 16 * 4096;
            r = set_bits(v, R_BITMAP, A_DATA, lcn + n - k, k, 0);
            f->nfree += k;
            f->npend -= k;
            if (n > k)
                p->r[p->n - 1].n = n - k;
            else
                p->n--;
        } else {
            f->pend = p->next;
            kfree(p);
        }
    }
    return r;
}

/* --- $ATTRIBUTE_LIST ----------------------------------------------------------- */

/* Eintrag: Art 0, Laenge 4, Name 6 (Zeichen, Stelle), Beginn 8, Satz 16, Nummer 24 */

static int has_list(struct volume *v, uint32_t id, int *r)
{
    struct ntfs *f = NT(v);
    if (f->limg)
        return 1;
    *r = load(v, id);
    return !*r && attr_in(f, A_LIST, NONE) != 0;
}

/* n Byte ab o lesen oder schreiben */
static int list_rw(struct volume *v, uint32_t id, uint32_t o, void *d, uint32_t n, int put)
{
    struct ntfs *f = NT(v);
    struct list_pos l;
    uint8_t *a;
    int r;
    if (f->limg) {
        if (o + n > f->limg)
            return NK_E_IO;
        memcpy(put ? f->img + o : d, put ? d : f->img + o, n);
        return 0;
    }
    r = load(v, id);
    a = r ? 0 : attr_in(f, A_LIST, NONE);
    if (!a)
        return r ? r : NK_E_IO;
    list_start(f, &l, a);
    r = list_get(v, &l, o, d, n, put);
    return r || !put || !l.v ? r : store(v);
}

static int list_len(struct volume *v, uint32_t id, uint32_t *n)
{
    struct ntfs *f = NT(v);
    uint8_t *a;
    int r = 0;
    if (f->limg) {
        *n = f->limg;
        return 0;
    }
    r = load(v, id);
    a = r ? 0 : attr_in(f, A_LIST, NONE);
    if (!a)
        return r ? r : NK_E_IO;
    *n = rd32(a + (a[8] ? 48 : 16));
    return 0;
}

static int list_grow(struct volume *v, uint32_t id, uint32_t n);

static int list_shift(struct volume *v, uint32_t id, uint32_t from, uint32_t to)
{
    uint8_t b[64];
    uint32_t n, k, end;
    int r = list_len(v, id, &n);
    if (r)
        return r;
    if (to > from) {
        end = n;
        r = list_grow(v, id, n + to - from);
        while (!r && end > from) {
            k = end - from > sizeof b ? sizeof b : end - from;
            end -= k;
            r = list_rw(v, id, end, b, k, 0);
            if (!r)
                r = list_rw(v, id, end + to - from, b, k, 1);
        }
        return r;
    }
    for (end = from; !r && end < n; end += k) {
        k = n - end > sizeof b ? sizeof b : n - end;
        r = list_rw(v, id, end, b, k, 0);
        if (!r)
            r = list_rw(v, id, end - (from - to), b, k, 1);
    }
    return r ? r : list_grow(v, id, n - (from - to));
}

/* Stelle des Eintrags fuer Attribut inst der Art type im Satz ref */
static int list_find(struct volume *v, uint32_t id, uint32_t type, uint32_t ref, uint32_t inst,
                     uint32_t *at, uint32_t *len)
{
    uint8_t e[26];
    uint32_t o, n;
    int r = list_len(v, id, &n);
    for (o = 0; !r && o + 26 <= n; o += *len) {
        r = list_rw(v, id, o, e, 26, 0);
        *len = rd16(e + 4);
        if (r || *len < 26)
            break;
        if (rd32(e) == type && rd32(e + 16) == ref && rd16(e + 24) == inst) {
            *at = o;
            return 0;
        }
    }
    return r ? r : NK_E_IO;
}

static uint32_t list_entry_of(uint8_t *e, const uint8_t *a, uint32_t ref, uint32_t seq,
                              uint32_t inst)
{
    uint32_t n = a[9] * 2U, len = ALIGN8(26 + n);
    memset(e, 0, len);
    wr32(e, rd32(a));
    wr16(e + 4, len);
    e[6] = a[9];
    e[7] = 26;
    wr32(e + 8, low_vcn(a));
    wr32(e + 16, ref);
    wr16(e + 22, seq);
    wr16(e + 24, inst);
    memcpy(e + 26, a + rd16(a + 10), n);
    return len;
}

/* Eintrag fuer Attribut a (nicht in rec), das als inst in Satz ref steht */
static int list_add(struct volume *v, uint32_t id, const uint8_t *a, uint32_t ref, uint32_t seq,
                    uint32_t inst)
{
    struct ntfs *f = NT(v);
    uint8_t *e = f->img + LENT, k[34];
    uint32_t len = list_entry_of(e, a, ref, seq, inst), o, n, l, at = NONE;
    int r = list_len(v, id, &n);
    for (o = 0; !r && o + 26 <= n; o += l) {
        r = list_rw(v, id, o, k, o + 34 <= n ? 34 : 26, 0);
        l = rd16(k + 4);
        if (r || l < 26 || rd32(k) > rd32(a))
            break;
        /* mehrere gleicher Art hier nur als Teile mit demselben Namen, sonst hinten */
        if (rd32(k) == rd32(a) && (k[6] != a[9] || rd32(k + 8) <= low_vcn(a)))
            at = o + l;
    }
    if (r)
        return r;
    if (at == NONE)
        at = o;
    r = list_shift(v, id, at, at + len);
    return r ? r : list_rw(v, id, at, e, len, 1);
}

static int list_drop(struct volume *v, uint32_t id, uint32_t type, uint32_t ref, uint32_t inst)
{
    uint32_t at, len;
    int r = list_find(v, id, type, ref, inst, &at, &len);
    return r ? r : list_shift(v, id, at + len, at);
}

/* --- Stuecke einer Datei --------------------------------------------------------- */

/* Ein Stueck packen, base = Anfang des vorigen. Laenge */
static uint32_t pack(uint8_t *d, uint32_t n, uint32_t lcn, uint32_t base)
{
    uint32_t l = 1, k = 0, i;
    int64_t x = (int64_t)lcn - (base == NONE ? -1 : (int64_t)base);
    while (l < 5 && (uint64_t)n >> (8 * l - 1))
        l++;
    if (lcn != NONE)
        for (k = 1; x < -((int64_t)1 << (8 * k - 1)) || x >= (int64_t)1 << (8 * k - 1); k++)
            ;
    *d++ = (uint8_t)(k << 4 | l);
    for (i = 0; i < l; i++)
        *d++ = i < 4 ? (uint8_t)(n >> (8 * i)) : 0;
    for (i = 0; i < k; i++)
        *d++ = (uint8_t)(x >> (8 * i));
    return 1 + l + k;
}

/* Leeres Attribut mit Clustern nach d, Teil ab low; Laenge */
static uint32_t blank(struct ntfs *f, uint8_t *d, uint32_t type, uint32_t low, uint32_t flags)
{
    uint32_t n = type == A_ROOT || type == A_ALLOC || type == A_BITMAP ? (uint32_t)iname[f->iname].n : 0;
    uint32_t len = ALIGN8(64 + 2 * n) + 8;
    memset(d, 0, len);
    wr32(d, type);
    wr32(d + 4, len);
    d[8] = 1;
    d[9] = (uint8_t)n;
    wr16(d + 10, 64);
    wr16(d + 12, flags);
    wr32(d + 16, low);
    wr64(d + 24, (uint64_t)low - 1);
    wr16(d + 32, len - 8);
    memcpy(d + 64, iname[f->iname].s, 2 * n);
    return len;
}

static int new_rec(struct volume *v, uint32_t base, uint32_t flags, uint32_t *out);
static int free_rec(struct volume *v, uint32_t no);

/* Satz fuer weitere Attribute von id: das aus img kommt hinein und in die Liste */
static int new_ext(struct volume *v, uint32_t id, const uint8_t *img)
{
    struct ntfs *f = NT(v);
    uint32_t no, inst, seq;
    int r = new_rec(v, id, 0, &no);
    if (r)
        return r;
    inst = rd16(a_insert(f, img) + 14);
    seq = rd16(f->rec + 16);
    r = store(v);
    return r ? r : list_add(v, id, img, no, seq, inst);
}

/* Die Liste in einen eigenen Cluster legen: sie passt nicht mehr in den Satz */
static int list_out(struct volume *v, uint32_t id)
{
    struct ntfs *f = NT(v);
    struct list_pos l;
    uint32_t lcn, got, n, k, cl = 1UL << (f->csh + 9);
    uint8_t *a, h[80];
    int r;

    r = alloc(v, NONE, cl < 4096 ? 4096 / cl : 1, &lcn, &got);
    if (!r)
        r = load(v, id);
    a = r ? 0 : attr_in(f, A_LIST, NONE);
    if (!a)
        return r ? r : NK_E_IO;
    n = rd32(a + 16);
    memcpy(f->tmp, a + rd16(a + 20), n);
    k = sizeof h;
    if (k > rd32(a + 4) && k - rd32(a + 4) > space(f))
        return NK_E_FULL;
    if (got * cl < n)
        return NK_E_FULL;
    a_size(f, a, k);
    k = rd16(a + 14);
    memset(h, 0, sizeof h);
    blank(f, h, A_LIST, 0, 0);
    pack(h + 64, got, lcn, 0);
    wr32(h + 4, sizeof h);
    wr16(h + 14, k);
    memcpy(a, h, sizeof h);
    wr32(a + 24, got - 1);
    wr32(a + 28, 0);
    wr64(a + 40, (uint64_t)got << (f->csh + 9));
    wr32(a + 48, n);
    wr32(a + 56, n);
    r = store(v);
    if (r)
        return r;
    list_start(f, &l, a);
    return list_get(v, &l, 0, f->tmp, n, 1);
}

static int add_run(struct volume *v, uint32_t id, uint32_t type, uint32_t lcn, uint32_t n);

static int list_grow(struct volume *v, uint32_t id, uint32_t n)
{
    struct ntfs *f = NT(v);
    uint32_t lcn, got, k;
    uint8_t *a;
    int r;
    if (f->limg) {
        f->limg = n;
        return n > LENT ? NK_E_FULL : 0;
    }
    for (;;) {
        r = load(v, id);
        a = r ? 0 : attr_in(f, A_LIST, NONE);
        if (!a)
            return r ? r : NK_E_IO;
        if (a[8])
            break;
        if (r_need(a, n) <= space(f)) {
            r_size(f, a, n);
            return store(v);
        }
        /* andere Attribute hinaus; hilft das nicht, geht sie selbst */
        r = n > 512 ? NK_E_FULL : ensure(v, id, r_need(a, n), 1);
        if (r == NK_E_FULL)
            r = list_out(v, id);
        if (r)
            return r;
    }
    while (n > rd32(a + 40)) {
        r = alloc(v, NONE, 1, &lcn, &got);
        if (!r)
            r = add_run(v, id, A_LIST, lcn, got);
        if (!r)
            r = load(v, id);
        a = r ? 0 : attr_in(f, A_LIST, NONE);
        if (!a)
            return r ? r : NK_E_IO;
        k = rd32(a + 40) + (got << (f->csh + 9));
        wr32(a + 40, k);
    }
    wr32(a + 48, n);
    wr32(a + 56, n);
    return store(v);
}

/* Liste von id anlegen. Damit sie in den Satz passt, muessen andere hinaus */
static uint8_t *pick(struct ntfs *f, uint32_t id, int whole, int *split);
static int move_out(struct volume *v, uint32_t id, uint8_t *a);
static int split(struct volume *v, uint32_t id, uint8_t *a);

static int make_list(struct volume *v, uint32_t id)
{
    struct ntfs *f = NT(v);
    uint32_t n = 0, len;
    uint8_t *a = 0, h[24];
    int r = load(v, id), half;
    if (r)
        return r;
    while ((a = attr_next(f, a)) != 0) {
        if (n + ALIGN8(26 + a[9] * 2U) > LENT - 256)
            return NK_E_FULL;
        n += list_entry_of(f->img + n, a, id, rd16(f->rec + 16), rd16(a + 14));
    }
    f->limg = n;
    for (;;) {
        r = load(v, id);
        len = ALIGN8(24 + f->limg);
        if (r || space(f) >= len)
            break;
        a = pick(f, id, 0, &half);
        r = !a ? NK_E_FULL : half ? split(v, id, a) : move_out(v, id, a);
        if (r)
            break;
    }
    if (!r) {
        /* erst leer einfuegen, dann fuellen */
        memset(h, 0, sizeof h);
        wr32(h, A_LIST);
        wr32(h + 4, 24);
        wr16(h + 10, 24);
        wr16(h + 20, 24);
        a = a_insert(f, h);
        r_size(f, a, f->limg);
        memcpy(a + 24, f->img, f->limg);
        r = store(v);
    }
    f->limg = 0;
    return r;
}

/* Welches Attribut kann den Satz verlassen? whole: keines teilen */
static uint8_t *pick(struct ntfs *f, uint32_t id, int whole, int *half)
{
    uint8_t *a = 0, *best = 0;
    uint32_t t;
    *half = 0;
    while ((a = attr_next(f, a)) != 0) {
        t = rd32(a);
        if (t == A_STD || t == A_LIST || t == A_ROOT || t == A_VOLNAME || t == A_VOLINFO)
            continue;
        if (a[8] && !whole && rd32(a + 4) > (id == R_MFT ? 200U : 240U)) {
            *half = 1;
            return a;
        }
        if (id != R_MFT && (!best || rd32(a + 4) > rd32(best + 4)))
            best = a;
    }
    return best;
}

/* Satz id soll need Byte frei haben */
static int ensure(struct volume *v, uint32_t id, uint32_t need, int whole)
{
    struct ntfs *f = NT(v);
    uint8_t *a;
    int r, half, i;
    for (i = 0; i < 32; i++) {
        r = load(v, id);
        if (r || space(f) >= need)
            return r;
        if (!f->limg && !attr_in(f, A_LIST, NONE)) {
            r = make_list(v, id);
            if (r)
                return r;
            continue;
        }
        a = pick(f, id, whole, &half);
        r = !a ? NK_E_FULL : half ? split(v, id, a) : move_out(v, id, a);
        if (r)
            return r;
    }
    return NK_E_FULL;
}

/* a aus dem Satz id (geladen) in einen eigenen */
static int move_out(struct volume *v, uint32_t id, uint8_t *a)
{
    struct ntfs *f = NT(v);
    uint32_t type = rd32(a), inst = rd16(a + 14), no, seq, ni, at, len;
    uint8_t e[8];
    int r;
    memcpy(f->tmp, a, rd32(a + 4));
    a_size(f, a, 0);
    r = store(v);
    if (!r)
        r = new_rec(v, id, 0, &no);
    if (r)
        return r;
    ni = rd16(a_insert(f, f->tmp) + 14);
    seq = rd16(f->rec + 16);
    r = store(v);
    if (!r)
        r = list_find(v, id, type, id, inst, &at, &len);
    if (r)
        return r;
    wr32(e, no);
    wr16(e + 4, 0);
    wr16(e + 6, seq);
    r = list_rw(v, id, at + 16, e, 8, 1);
    wr16(e, ni);
    return r ? r : list_rw(v, id, at + 24, e, 2, 1);
}

/* Attribut a (im geladenen Satz) in der Mitte teilen, die zweite Haelfte in einen
 * eigenen Satz */
static int split(struct volume *v, uint32_t id, uint8_t *a)
{
    struct ntfs *f = NT(v);
    uint32_t st = (uint32_t)(a - f->rec), o = st + rd16(a + 32), end = st + rd32(a + 4);
    uint32_t mid = (o + end) / 2, vcn = low_vcn(a), n, lcn, base = 0, len, k, p, nb;
    uint8_t *d = f->tmp;
    uint64_t high = rd64(a + 24);
    int r;

    while (o < mid) {
        r = unpack(f, &o, end, &n, &lcn, &base);
        if (r != 1)
            return NK_E_IO;
        vcn += n;
    }
    if (o >= end || !f->rec[o])
        return NK_E_FULL;               /* ein einziges Stueck */
    nb = a[9] * 2U;
    memcpy(d, a, 64);
    memset(d + 40, 0, 24);
    p = ALIGN8(64 + nb);
    memset(d + 64, 0, p - 64);
    memcpy(d + 64, a + rd16(a + 10), nb);
    wr16(d + 10, 64);
    wr16(d + 32, p);
    wr32(d + 16, vcn);
    wr32(d + 20, 0);
    len = p;
    k = o;
    do {                                /* das erste mit Lage zaehlt neu ab 0 */
        r = unpack(f, &k, end, &n, &lcn, &base);
        if (r == 1)
            len += pack(d + len, n, lcn, 0);
    } while (r == 1 && lcn == NONE);
    if (r < 0)
        return r;
    if (r) {
        for (p = k; p < end && f->rec[p]; p += 1 + (f->rec[p] & 15) + (f->rec[p] >> 4))
            ;
        if (p > end)
            return NK_E_IO;
        memcpy(d + len, f->rec + k, p - k);
        len += p - k;
    }
    d[len] = 0;
    memset(d + len, 0, 8);
    len = ALIGN8(len + 1);
    wr32(d + 4, len);
    wr64(d + 24, high);
    /* der Rest bleibt */
    f->rec[o] = 0;
    wr64(a + 24, (uint64_t)vcn - 1);
    a_size(f, a, ALIGN8(o + 1 - st));
    memset(f->rec + o, 0, st + rd32(a + 4) - o);
    r = store(v);
    return r ? r : new_ext(v, id, d);
}

/* n Cluster ab lcn ans Ende des Attributs */
static int add_run(struct volume *v, uint32_t id, uint32_t type, uint32_t lcn, uint32_t n)
{
    struct ntfs *f = NT(v);
    uint32_t st, o, end, vcn, k, len, from, k0, ln, ll, base, lb, i;
    uint8_t *a, d[20];
    int r;

    for (i = 0; i < 8; i++) {
        a = attr(v, id, type, NONE - 1, &r);
        if (!a || !a[8])
            return r ? r : NK_E_IO;
        st = (uint32_t)(a - f->rec);
        o = from = st + rd16(a + 32);
        end = st + rd32(a + 4);
        vcn = low_vcn(a);
        for (base = lb = ln = 0, ll = NONE;;) {
            uint32_t b = base, was = o, nn, l;
            r = unpack(f, &o, end, &nn, &l, &base);
            if (r != 1)
                break;
            from = was;
            lb = b;
            ln = nn;
            ll = l;
            vcn += nn;
        }
        if (r)
            return r;
        if (ll != NONE && ll + ln == lcn)
            k = pack(d, ln + n, ll, lb);        /* schliesst an */
        else {
            from = o;
            k = pack(d, n, lcn, base);
        }
        len = ALIGN8(from - st + k + 1);
        k0 = rd32(a + 4);
        if (len <= k0 || len - k0 <= space(f)) {
            if (len > k0)
                a_size(f, a, len);
            memcpy(f->rec + from, d, k);
            f->rec[from + k] = 0;
            wr64(a + 24, (uint64_t)vcn + n - 1);
            return store(v);
        }
        if (type == A_LIST)
            r = ensure(v, id, len - k0, 1);
        else if (f->rec_no == id)
            r = ensure(v, id, len - k0, 0);
        else {
            /* neuer Teil */
            memset(f->tmp, 0, 128);
            k = rd16(a + 12);
            blank(f, f->tmp, type, vcn, k);
            f->tmp[34] = a[34];
            if (!a[9] && f->tmp[9]) {   /* Bitmap von $MFT: ohne Namen */
                f->tmp[9] = 0;
                wr16(f->tmp + 32, 64);
                wr32(f->tmp + 4, 72);
            }
            k = rd16(f->tmp + 32);
            pack(f->tmp + k, n, lcn, 0);
            wr32(f->tmp + 4, k + 16);
            wr64(f->tmp + 24, (uint64_t)vcn + n - 1);
            return new_ext(v, id, f->tmp);
        }
        if (r)
            return r;
    }
    return NK_E_FULL;
}

/* Belegte Laenge (Cluster) des Attributs um d aendern, soweit sie im ersten Teil steht */
static int set_alloc(struct volume *v, uint32_t id, uint32_t type, uint32_t clus, int32_t real)
{
    struct ntfs *f = NT(v);
    int r;
    uint8_t *a = attr(v, id, type, 0, &r);
    if (!a || !a[8])
        return r ? r : NK_E_IO;
    wr64(a + 40, (uint64_t)clus << (f->csh + 9));
    if (rd16(a + 12) & 0x80FF && rd16(a + 32) >= 72)
        wr64(a + 64, rd64(a + 64) + ((uint64_t)(int64_t)real << (f->csh + 9)));
    return store(v);
}

static int set_len(struct volume *v, uint32_t id, uint32_t type, uint64_t size, uint64_t init)
{
    int r;
    uint8_t *a = attr(v, id, type, 0, &r);
    if (!a || !a[8])
        return r ? r : NK_E_IO;
    if (rd64(a + 48) == size && rd64(a + 56) == init)
        return 0;
    wr64(a + 48, size);
    wr64(a + 56, init);
    return store(v);
}

/* Attribut von have auf want Cluster verlaengern */
static int grow_to(struct volume *v, uint32_t id, uint32_t type, uint32_t have, uint32_t want)
{
    struct ntfs *f = NT(v);
    uint32_t goal = NONE, lcn, got, was = have;
    int r = 0;
    if (have < want && have) {          /* hinter dem letzten Stueck weiter */
        r = seek(v, &f->sys, id, type, have - 1);
        if (!r && f->sys.lcn != NONE)
            goal = f->sys.lcn + f->sys.n;
    }
    while (!r && have < want) {
#ifdef CONVERT
        if (cv_dst && type == A_DATA && id == cv_dst->n.id)
            r = alloc_data(v, goal, want - have, &lcn, &got);
        else
#endif
        r = alloc(v, goal, want - have, &lcn, &got);
        if (!r)
            r = add_run(v, id, type, lcn, got);
        have += got;
        goal = lcn + got;
    }
    return r ? r : set_alloc(v, id, type, have, (int32_t)(have - was));
}

/* Zu viel fuers Protokoll oder den Speicher? */
static int much(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t n = 0;
    struct list *l;
    for (l = v->changed.next; l != &v->changed && n < f->jcap; l = l->next)
        n += 10;
    return f->nmeta + n > f->jcap / 2 || f->npg > cache_limit() / 4 + 8;
}

/* Cluster ab keep geben, hinten angefangen; nach jedem Teil stimmt alles */
static int cut(struct volume *v, uint32_t id, uint32_t type, uint32_t keep)
{
    struct ntfs *f = NT(v);
    uint32_t st, o, end, vcn, low, n, lcn, base, no, inst, at, pos, gone, k;
    uint8_t *a, d[20];
    int r;

    for (;;) {
        a = attr(v, id, type, NONE - 1, &r);
        if (!a || !a[8])
            return r ? r : NK_E_IO;
        st = (uint32_t)(a - f->rec);
        o = st + rd16(a + 32);
        end = st + rd32(a + 4);
        low = vcn = low_vcn(a);
        no = f->rec_no;
        inst = rd16(a + 14);
        at = 0;
        k = 0;
        for (base = gone = 0;;) {
            uint32_t b = base;
            pos = o;
            r = unpack(f, &o, end, &n, &lcn, &base);
            if (r != 1)
                break;
            if (vcn + n > keep) {
                uint32_t rest = vcn >= keep ? 0 : keep - vcn;
                if (!at) {
                    at = pos;
                    if (rest)
                        k = pack(d, rest, lcn, b);
                }
                if (lcn != NONE) {
                    later(v, lcn + rest, n - rest, type != A_DATA);
                    gone += n - rest;
                }
            }
            vcn += n;
        }
        if (r)
            return r;
        if (low >= keep && low) {       /* der ganze Teil faellt weg */
            a_size(f, a, 0);
            r = attr_next(f, 0) || no == id ? store(v) : free_rec(v, no);
            if (!r)
                r = list_drop(v, id, type, no, inst);
            if (!r)
                r = set_alloc(v, id, type, low, -(int32_t)gone);
            if (!r && type == A_DATA && much(v)) {
                uint64_t max = (uint64_t)low << (f->csh + 9);
                a = attr(v, id, type, 0, &r);
                if (a && rd64(a + 48) > max)
                    r = set_len(v, id, type, max, rd64(a + 56) < max ? rd64(a + 56) : max);
                if (!r)
                    r = tx(v);
                f->touched = 0;
            }
            if (r)
                return r;
            continue;
        }
        if (!at)
            return 0;
        memcpy(f->rec + at, d, k);
        memset(f->rec + at + k, 0, end - at - k);
        a_size(f, a, ALIGN8(at + k + 1 - st));
        wr64(a + 24, (uint64_t)keep - 1);
        r = store(v);
        return r ? r : set_alloc(v, id, type, keep, -(int32_t)gone);
    }
}

/* Cluster vcn bis vcn + n des Attributs a in rec werden frei; so viele waren belegt */
static uint32_t drop_range(struct volume *v, const uint8_t *a, uint32_t vcn, uint32_t n)
{
    struct ntfs *f = NT(v);
    uint32_t o = (uint32_t)(a - f->rec) + rd16(a + 32), end = (uint32_t)(a - f->rec) + rd32(a + 4);
    uint32_t c = low_vcn(a), base = 0, rn, rl, x, y, gone = 0;
    for (; c < vcn + n && unpack(f, &o, end, &rn, &rl, &base) == 1; c += rn) {
        x = c > vcn ? c : vcn;
        y = c + rn < vcn + n ? c + rn : vcn + n;
        if (x < y && rl != NONE) {
            later(v, rl + (x - c), y - x, 0);
            gone += y - x;
        }
    }
    return gone;
}

/* Cluster vcn bis vcn + n einer Datei (Luecke oder belegt) liegen jetzt ab lcn. *old: so
 * viele waren belegt und werden frei */
static int replace(struct volume *v, uint32_t id, uint32_t vcn, uint32_t n, uint32_t lcn,
                   uint32_t *old)
{
    struct ntfs *f = NT(v);
    struct { uint32_t n, lcn; } q[6];
    uint8_t d[120], *a;
    uint32_t st, o, end, c, base, k, i, nq, from, to, b0, at, b, rn, rl, len, tries = 0, part, neu;
    int r, voll;

    while (n) {
        a = attr(v, id, A_DATA, vcn, &r);
        if (!a || !a[8] || tries++ > 64)
            return r ? r : NK_E_IO;
        st = (uint32_t)(a - f->rec);
        o = st + rd16(a + 32);
        end = st + rd32(a + 4);
        c = low_vcn(a);
        part = rd32(a + 24) + 1 - vcn;
        if (part > n)
            part = n;
        from = NONE;
        base = b0 = nq = neu = 0;
        /* q: das Stueck davor, Anfang, Neues, Rest, das naechste */
        while (c < vcn + part) {
            at = o;
            b = base;
            if (unpack(f, &o, end, &rn, &rl, &base) != 1)
                return NK_E_IO;
            if (c + rn >= vcn && from == NONE) {
                from = at;
                b0 = b;
            }
            if (c < vcn && c + rn >= vcn) {
                q[nq].n = vcn - c;
                q[nq++].lcn = rl;
            }
            c += rn;
            if (c > vcn && !neu) {
                q[nq].n = part;
                q[nq++].lcn = lcn;
                neu = 1;
            }
            if (c > vcn + part) {
                q[nq].n = c - vcn - part;
                q[nq++].lcn = rl == NONE ? NONE : rl + rn - (c - vcn - part);
            }
        }
        r = unpack(f, &o, end, &rn, &rl, &base);
        if (r == 1) {
            q[nq].n = rn;
            q[nq++].lcn = rl;
        }
        for (i = 1, k = 0; i < nq; i++)         /* zusammenfassen */
            if (q[i].lcn == NONE ? q[k].lcn == NONE
                                 : q[k].lcn != NONE && q[i].lcn == q[k].lcn + q[k].n)
                q[k].n += q[i].n;
            else {
                k++;
                q[k].n = q[i].n;
                q[k].lcn = q[i].lcn;
            }
        nq = k + 1;
        for (i = 0, len = 0, k = b0; i < nq; i++) {
            len += pack(d + len, q[i].n, q[i].lcn, k);
            if (q[i].lcn != NONE)
                k = q[i].lcn;
        }
        to = o;
        /* was folgt, bezieht sich auf base: bis zum naechsten mit Lage neu schreiben */
        while (r == 1 && k != base) {
            r = unpack(f, &o, end, &rn, &rl, &base);
            if (r != 1)
                break;
            if (len > sizeof d - 12)
                return NK_E_IO;
            len += pack(d + len, rn, rl, k);
            to = o;
            if (rl != NONE)
                break;
        }
        if (r < 0)
            return r;
        for (k = to; k < end && f->rec[k]; k += 1 + (f->rec[k] & 15) + (f->rec[k] >> 4))
            ;
        if (k > end)
            return NK_E_IO;
        k -= to;                        /* so viel folgt noch */
        i = ALIGN8(from - st + len + k + 1);
        voll = i > rd32(a + 4) && i - rd32(a + 4) > space(f);
        if (voll) {
            if (!has_list(v, id, &r) && !r)
                r = make_list(v, id);
            a = r ? 0 : attr(v, id, A_DATA, vcn, &r);
            if (a && rd32(a + 4) > 80)
                r = split(v, id, a);
            else if (a)
                r = f->rec_no == id ? ensure(v, id, 200, 0) : NK_E_FULL;
            if (r)
                return r;
            continue;
        }
        *old += drop_range(v, a, vcn, part);
        if (i > rd32(a + 4))
            a_size(f, a, i);
        memmove(f->rec + from + len, f->rec + to, k);
        memcpy(f->rec + from, d, len);
        k += from + len;
        memset(f->rec + k, 0, st + rd32(a + 4) - k);
        a_size(f, a, i);
        r = store(v);
        if (r)
            return r;
        vcn += part;
        n -= part;
        lcn += part;
    }
    return 0;
}

/* Inhalt aus dem Satz in want Cluster; direct: am Cache vorbei (Dateien) */
static int to_runs(struct volume *v, uint32_t id, uint32_t type, uint32_t want, int direct)
{
    struct ntfs *f = NT(v);
    uint32_t n, len, inst, i, s, k;
    uint8_t *a = 0, *q, *b = f->img + LENT;
    void *pg;
    int r = 0;

    for (k = 0; k < 2; k++) {
        a = attr(v, id, type, 0, &r);
        if (!a || a[8])
            return r ? r : NK_E_IO;
        if (rd32(a + 4) + space(f) >= 96 || f->rec_no != id)
            break;
        r = ensure(v, id, 96, 0);
        if (r)
            return r;
    }
    len = blank(f, b, type, 0, rd16(a + 12));
    if (len > rd32(a + 4) + space(f))
        return NK_E_FULL;
    pg = a_page();
    if (!pg)
        return NK_E_NOMEM;
    memset(pg, 0, PAGE_SIZE);
    n = rd32(a + 16);
    memcpy(pg, a + rd16(a + 20), n);
    inst = rd16(a + 14);
    a_size(f, a, len);
    memcpy(a, b, len);
    wr16(a + 14, inst);
    r = store(v);
    if (!r)
        r = grow_to(v, id, type, 0, want);
    if (!r)
        r = set_len(v, id, type, n, n);
    for (i = 0; !r && i < (n + 511) >> 9; i++) {
        r = where(v, &f->sys, id, type, i, &s);
        if (r)
            break;
        if (direct) {
            f->wrote = 1;
            r = v->dev->write(v->dev, v->start + s, 1, &pg, i);
        } else if ((q = w_sector(v, s)) != 0)
            memcpy(q, (uint8_t *)pg + i * 512, 512);
        else
            r = f->m.err;
    }
    page_free(hal_v2p(pg));
    return r;
}

/* --- Saetze anlegen und freigeben ------------------------------------------------- */

static void blank_rec(struct ntfs *f, uint32_t no, uint32_t seq)
{
    uint32_t uo = f->ver >= 0x301 ? 48 : 42, un = (f->rsize >> 9) + 1, o = ALIGN8(uo + 2 * un);
    memset(f->rec, 0, f->rsize);
    wr32(f->rec, 0x454C4946UL);
    wr16(f->rec + 4, uo);
    wr16(f->rec + 6, un);
    wr16(f->rec + 16, seq);
    wr16(f->rec + 20, o);
    wr32(f->rec + 24, o + 8);
    wr32(f->rec + 28, f->rsize);
    if (f->ver >= 0x301)
        wr32(f->rec + 44, no);
    wr32(f->rec + o, NONE);
    f->rec_no = no;
}

/* Satz fuer base (NONE = eigene Datei), flags: 2 = Verzeichnis. Liegt danach in rec,
 * aber erst store schreibt ihn */
static int new_rec(struct volume *v, uint32_t base, uint32_t flags, uint32_t *out)
{
    struct ntfs *f = NT(v);
    uint32_t no = NONE, seq = 1, bs = 0, i;
    int r = 0;

    if (base != NONE) {
        r = load(v, base);
        if (r)
            return r;
        bs = rd16(f->rec + 16);
    }
    /* $MFT selbst nimmt Saetze, deren Lage schon bekannt ist, wenn sie sich liest */
    for (i = 16; base == R_MFT && no == NONE && i < 24; i++) {
        r = load(v, i);
        if (r == NK_E_NOMEM)
            return r;
        if (!r && !(f->rec[22] & 1))
            no = i;
    }
    if (no == NONE) {
        if (!f->nspare)
            return NK_E_FULL;
        no = f->spare[--f->nspare];
    }
    r = load(v, no);
    if (!r)
        seq = rd16(f->rec + 16);
    else if (r == NK_E_NOMEM)
        return r;
    r = set_bits(v, R_MFT, A_BITMAP, no, 1, 1);
    if (r)
        return r;
    blank_rec(f, no, seq ? seq : 1);
    wr16(f->rec + 22, 1 | flags);
    if (base != NONE) {
        wr32(f->rec + 32, base);
        wr16(f->rec + 38, bs);
    }
    *out = no;
    return 0;
}

static int free_rec(struct volume *v, uint32_t no)
{
    struct ntfs *f = NT(v);
    uint32_t seq;
    int r = load(v, no);
    if (r)
        return r;
    seq = (rd16(f->rec + 16) + 1) & 0xFFFF;
    wr16(f->rec + 16, seq ? seq : 1);
    wr16(f->rec + 22, rd16(f->rec + 22) & ~1U);
    r = store(v);
    if (!r)
        r = set_bits(v, R_MFT, A_BITMAP, no, 1, 0);
    if (no >= R_USER && no < f->mhint)
        f->mhint = no;
    return r;
}

/* $MFT verlaengern: um 16 KB Saetze */
static int grow_mft(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t k = 16384 / f->rsize, n = f->nrec + k, i, have, want, s, was, bits, lcn, got, odd;
    uint32_t lone = 0;
    struct piece *p = mft_piece(f, f->nmft - 1);
    uint8_t *a, *q;
    int r = 0;

    if (n >> (31 - f->rsh))
        return NK_E_FULL;
    have = p->vcn + p->n;
    want = (((n << f->rsh) - 1) >> f->csh) + 1;
    if (have < want) {
        while (have < want) {
            struct piece **q = &f->mft[f->nmft / CHUNK];        /* fuer das naechste Stueck */
            r = f->nmft / CHUNK >= NCHUNK ? NK_E_FULL :
                *q || (*q = kmalloc(CHUNK * sizeof(struct piece))) != 0 ? 0 : NK_E_NOMEM;
            if (!r)
                r = alloc(v, lone ? ~0UL : p->lcn + p->n, want - have, &lcn, &got);
            odd = !r && f->csh < f->rsh ? got & ((1UL << (f->rsh - f->csh)) - 1) : 0;
            if (odd) {                  /* kein Satz soll in zwei Stuecken liegen */
                got -= odd;
                f->nfree += odd;
                r = set_bits(v, R_BITMAP, A_DATA, lcn + got, odd, 0);
                if (!r && !got) {       /* gleich dahinter ist nur ein halber Satz frei */
                    if (!lone++)
                        continue;
                    r = NK_E_FULL;
                }
            }
            if (!r)
                r = add_run(v, R_MFT, A_DATA, lcn, got);
            if (r)
                break;
            if (p->lcn + p->n == lcn)
                p->n += got;
            else {
                p = mft_piece(f, f->nmft++);
                p->vcn = have;
                p->lcn = lcn;
                p->n = got;
            }
            have += got;
        }
        if (r && r != NK_E_FULL)
            return r;
        r = set_alloc(v, R_MFT, A_DATA, have, 0);
        if (have < want)                /* dann so viele, wie noch passen */
            n = have << f->csh >> f->rsh;
        if (!r && n <= f->nrec)
            r = NK_E_FULL;
    }
    for (i = f->nrec; !r && i < n; i++) {
        blank_rec(f, i, 1);
        r = store(v);
    }
    /* ein Bit je Satz, das Attribut waechst in Schritten zu 8 Byte */
    a = r ? 0 : attr(v, R_MFT, A_BITMAP, 0, &r);
    if (!a)
        return r;
    was = rd32(a + 48);
    bits = ALIGN8((n + 7) >> 3);
    if (bits > was) {
        have = (uint32_t)(rd64(a + 40) >> (f->csh + 9));
        want = ((bits - 1) >> 9 >> f->csh) + 1;
        if (want > have)
            r = grow_to(v, R_MFT, A_BITMAP, have, want);
        for (i = (was + 511) >> 9; !r && i < (bits + 511) >> 9; i++) {
            r = where(v, &f->sys, R_MFT, A_BITMAP, i, &s);
            if (r)
                break;
            q = w_sector(v, s);
            if (!q)
                return f->m.err;
            memset(q, 0, 512);
        }
        if (!r)
            r = set_len(v, R_MFT, A_BITMAP, bits, bits);
    }
    a = r ? 0 : attr(v, R_MFT, A_DATA, 0, &r);
    if (a) {
        uint64_t len = (uint64_t)n << (f->rsh + 9), max = rd64(a + 48);
        r = set_len(v, R_MFT, A_DATA, max > len ? max : len, len);
    }
    if (!r)
        f->nrec = n;
    return r;
}

/* Vorrat an freien Saetzen auffuellen */
static int stock(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t i, k;
    const uint8_t *p = 0;
    int r = 0, runde;
    if (f->nspare >= NSPARE / 2)
        return 0;
    f->nspare = 0;
    for (runde = 0; runde < 3 && !f->nspare; runde++) {
        for (i = f->mhint < R_USER ? R_USER : f->mhint; i < f->nrec && f->nspare < NSPARE; i++) {
            if (!p || !(i & 4095)) {
                p = sys_sector(v, R_MFT, A_BITMAP, i >> 12, &r);
                if (!p)
                    return r;
            }
            if (p[i >> 3 & 511] == 255) {
                i |= 7;
                continue;
            }
            if (!(p[i >> 3 & 511] >> (i & 7) & 1)) {
                if (!f->nspare)
                    f->mhint = i;
                f->spare[f->nspare++] = i;
            }
        }
        if (f->nspare < NSPARE / 2) {
            r = grow_mft(v);
            if (r)
                return f->nspare && r == NK_E_FULL ? 0 : r;
            f->nspare = 0;
            p = 0;
        }
    }
    for (i = 0; i < f->nspare / 2; i++) {       /* von hinten entnommen: die kleinste zuerst */
        k = f->spare[i];
        f->spare[i] = f->spare[f->nspare - 1 - i];
        f->spare[f->nspare - 1 - i] = k;
    }
    return 0;
}


/* --- Attribute einer Datei ---------------------------------------------------------- */

/* Das k-te Attribut type von id, gleich in welchem Satz; der ist danach geladen. 0:
 * *r = 0 heisst, es gibt keines mehr */
static uint8_t *nth(struct volume *v, uint32_t id, uint32_t type, uint32_t k, int *r)
{
    struct ntfs *f = NT(v);
    uint8_t *a = 0, e[26];
    uint32_t o, n;
    if (!has_list(v, id, r)) {
        while (!*r && (a = attr_next(f, a)) != 0)
            if (rd32(a) == type && !k--)
                return a;
        return 0;
    }
    *r = list_len(v, id, &n);
    for (o = 0; !*r && o + 26 <= n; o += rd16(e + 4)) {
        *r = list_rw(v, id, o, e, 26, 0);
        if (*r || rd16(e + 4) < 26)
            break;
        if (rd32(e) == type && !k--) {
            *r = load(v, rd32(e + 16));
            a = *r ? 0 : by_inst(f, type, rd16(e + 24));
            if (!a && !*r)
                *r = NK_E_IO;
            return a;
        }
    }
    return 0;
}

/* Attribut a aus rec entfernen, samt Eintrag in der Liste */
static int del_attr(struct volume *v, uint32_t id, uint8_t *a)
{
    struct ntfs *f = NT(v);
    uint32_t no = f->rec_no, type = rd32(a), inst = rd16(a + 14);
    int r, l;
    a_size(f, a, 0);
    r = no == id || attr_next(f, 0) ? store(v) : free_rec(v, no);
    l = r ? 0 : has_list(v, id, &r);
    return r || !l ? r : list_drop(v, id, type, no, inst);
}

/* Attribut aus d (hoechstens 1 KB, nicht in tmp) neu in die Datei id */
static int add_attr(struct volume *v, uint32_t id, const uint8_t *d)
{
    struct ntfs *f = NT(v);
    uint32_t need;
    uint8_t *a;
    int r, l;
    for (;;) {
        l = has_list(v, id, &r);
        if (r)
            return r;
        a = attr_in(f, A_LIST, NONE);
        need = rd32(d + 4) + (l && !a[8] ? ALIGN8(26 + d[9] * 2U) + 8 : 0);
        if (space(f) >= need) {
            /* welche Nummer es bekommt, steht fest */
            if (l)
                r = list_add(v, id, d, id, rd16(f->rec + 16), rd16(f->rec + 40));
            if (!r)
                r = load(v, id);
            if (r)
                return r;
            if (space(f) < rd32(d + 4))
                return NK_E_IO;
            a_insert(f, d);
            return store(v);
        }
        r = ensure(v, id, need, 0);
        if (r == NK_E_FULL && has_list(v, id, &l))
            return new_ext(v, id, d);   /* nichts kann hinaus: selbst in einen eigenen */
        if (r)
            return r;
    }
}

/* --- Verzeichnisse: B-Baum ------------------------------------------------------------ */

static uint32_t head(const struct ntfs *f) { return f->ix_b ? 24 : 16; }

/* Eintrag fuer Block b unten an e haengen (Platz ist da) */
static void set_below(const struct ntfs *f, uint8_t *e, uint32_t b)
{
    e += rd16(e + 8) - 8;
    wr32(e, (b - 1) * (f->isize >> 9) >> f->vsh);
    wr32(e + 4, 0);
}

/* Block in ix zurueck */
static int put_block(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint32_t h = head(f), i, s;
    uint8_t *a;
    int r = 0;
    f->gen++;
    wr32(f->ix + h + 4, f->ix_end - h);
    if (!f->ix_b) {
        a = attr(v, f->ix_dir, A_ROOT, 0, &r);
        if (!a)
            return r;
        if (r_need(a, f->ix_end) > space(f))
            return NK_E_FULL;
        wr32(f->ix + h + 8, f->ix_end - h);
        r_size(f, a, f->ix_end);
        memcpy(a + rd16(a + 20), f->ix, f->ix_end);
        return store(v);
    }
    stamp(f->ix, f->isize);
    for (i = 0; !r && i < f->isize >> 9; i++) {
        r = where(v, &f->file, f->ix_dir, A_ALLOC, (f->ix_b - 1) * (f->isize >> 9) + i, &s);
        if (!r)
            r = put_sector(v, s, f->ix, i);
    }
    return r;
}

/* An Stelle o in ix n Byte Platz (oder n weniger) */
static void ix_gap(struct ntfs *f, uint32_t o, int32_t n)
{
    memmove(f->ix + o + (n > 0 ? n : 0), f->ix + o + (n < 0 ? -n : 0),
            f->ix_end - o - (uint32_t)(n < 0 ? -n : 0));
    f->ix_end += (uint32_t)n;
}

/* Wie viel passt noch in Block b? < 0: Fehler */
static int room(struct volume *v, uint32_t dir, uint32_t b)
{
    struct ntfs *f = NT(v);
    uint8_t *a;
    int r = block(v, dir, b);
    if (r)
        return r;
    if (b)
        return (int)(f->isize - f->ix_end);
    a = attr(v, dir, A_ROOT, 0, &r);
    if (!a)
        return r;
    r = (int)(space(f) + rd32(a + 4) - rd16(a + 20) - rd32(a + 16)) & ~7;
    return r < 0 ? 0 : r;
}

/* Schluessel eines Eintrags wird der gesuchte */
static void key_of(struct ntfs *f, const uint8_t *e)
{
    if (f->iname) {
        f->klen = rd16(e + 10) / 2;
        memcpy(f->key, e + 16, rd16(e + 10));
    } else {
        f->klen = e[80];
        memcpy(f->key, e + 82, e[80] * 2U);
    }
}

/* Weg zu f->key: 1 = gefunden, 0 = dort gehoert er hin (immer in einem Blatt).
 * pb und po nennen je Stufe Block und Stelle */
static int locate(struct volume *v, uint32_t dir)
{
    struct ntfs *f = NT(v);
    uint32_t b = 0, o, d;
    const uint8_t *e;
    int r, c = 1, genau;
    for (d = 0; d < DEPTH; d++) {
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
            if (!c)
                c = genau;
            if (c <= 0)
                break;
        }
        f->pb[d] = b;
        f->po[d] = o;
        f->depth = d;
        if (!(e[12] & E_LAST) && !c)
            return 1;
        if (!(e[12] & E_SUB))
            return 0;
        b = below(f, e);
        if (!b)
            return NK_E_IO;
    }
    return NK_E_IO;
}

/* Bit eines Blocks loeschen */
static int block_bit(struct volume *v, uint32_t dir, uint32_t i, int on)
{
    struct ntfs *f = NT(v);
    int r;
    uint8_t *p, *a = attr(v, dir, A_BITMAP, 0, &r);
    if (!a)
        return r;
    if (a[8])
        return set_bits(v, dir, A_BITMAP, i, 1, on);
    if (i >> 3 >= rd32(a + 16))
        return NK_E_IO;
    p = a + rd16(a + 20) + (i >> 3);
    if (on)
        *p |= (uint8_t)(1 << (i & 7));
    else
        *p &= (uint8_t)~(1 << (i & 7));
    f->touched = 1;
    return store(v);
}

/* Neuer Block fuer den Baum, *out = seine Nummer. ix bleibt, wie es ist */
static int new_block(struct volume *v, uint32_t dir, uint32_t *out)
{
    struct ntfs *f = NT(v);
    uint32_t i = 0, bits, have, want, s;
    uint8_t *a, *d = f->img + LENT + 600;
    const uint8_t *p;
    int r;

    a = attr(v, dir, A_ALLOC, 0, &r);
    if (r == NK_E_NOTFOUND) {
        blank(f, d, A_ALLOC, 0, 0);
        r = add_attr(v, dir, d);
        if (!r) {
            uint32_t n = ALIGN8(24 + 2 * (uint32_t)iname[f->iname].n);
            memset(d, 0, 64);
            wr32(d, A_BITMAP);
            wr32(d + 4, n + 8);
            d[9] = (uint8_t)iname[f->iname].n;
            wr16(d + 10, 24);
            wr32(d + 16, 8);
            wr16(d + 20, n);
            memcpy(d + 24, iname[f->iname].s, 2U * d[9]);
            r = add_attr(v, dir, d);
        }
    }
    a = r ? 0 : attr(v, dir, A_BITMAP, 0, &r);
    if (!a)
        return r;
    bits = rd32(a + (a[8] ? 48 : 16)) * 8;
    if (!a[8]) {
        p = a + rd16(a + 20);
        while (i < bits && p[i >> 3] >> (i & 7) & 1)
            i++;
    } else
        for (p = 0; i < bits; i++) {
            if (!p || !(i & 4095)) {
                p = sys_sector(v, dir, A_BITMAP, i >> 12, &r);
                if (!p)
                    return r;
            }
            if (!(p[i >> 3 & 511] >> (i & 7) & 1))
                break;
        }
    if (i == bits) {                    /* Bitmap um 64 Bloecke groesser */
        uint32_t n = (bits >> 3) + 8;
        a = attr(v, dir, A_BITMAP, 0, &r);
        if (!a)
            return r;
        if (!a[8] && r_need(a, n) > space(f)) {
            r = f->rec_no == dir ? ensure(v, dir, r_need(a, n), 0) : NK_E_FULL;
            if (r == NK_E_FULL)
                r = to_runs(v, dir, A_BITMAP, 1, 0);
            a = r ? 0 : attr(v, dir, A_BITMAP, 0, &r);
            if (!a)
                return r;
        }
        if (!a[8]) {
            r_size(f, a, n);
            r = store(v);
        } else {
            have = (uint32_t)(rd64(a + 40) >> (f->csh + 9));
            want = ((n - 1) >> 9 >> f->csh) + 1;
            if (want > have)
                r = grow_to(v, dir, A_BITMAP, have, want);
            if (!r && !((bits >> 3) & 511)) {
                r = where(v, &f->sys, dir, A_BITMAP, bits >> 12, &s);
                a = r ? 0 : w_sector(v, s);
                if (!a)
                    return r ? r : f->m.err;
                memset(a, 0, 512);
            } else if (!r) {            /* dahinter kann alles stehen */
                r = where(v, &f->sys, dir, A_BITMAP, bits >> 12, &s);
                a = r ? 0 : w_sector(v, s);
                if (!a)
                    return r ? r : f->m.err;
                memset(a + (bits >> 3 & 511), 0, 8);
            }
            if (!r)
                r = set_len(v, dir, A_BITMAP, n, n);
        }
        if (r)
            return r;
    }
    r = block_bit(v, dir, i, 1);
    a = r ? 0 : attr(v, dir, A_ALLOC, 0, &r);
    if (!a)
        return r;
    if ((i + 1) * f->isize > rd32(a + 48)) {
        have = (uint32_t)(rd64(a + 40) >> (f->csh + 9));
        want = (((i + 1) * (f->isize >> 9) - 1) >> f->csh) + 1;
        if (want > have)
            r = grow_to(v, dir, A_ALLOC, have, want);
        if (!r)
            r = set_len(v, dir, A_ALLOC, (i + 1) * f->isize, (i + 1) * f->isize);
    }
    *out = i + 1;
    return r;
}

/* ix wird Block b von dir; die Eintraege dahinter bleiben */
static void block_head(struct ntfs *f, uint32_t dir, uint32_t b, uint32_t flags)
{
    f->ix_lo = ALIGN8(42 + (f->isize >> 9) * 2);
    memset(f->ix, 0, f->ix_lo);
    wr32(f->ix, 0x58444E49UL);
    wr16(f->ix + 4, 40);
    wr16(f->ix + 6, (f->isize >> 9) + 1);
    wr32(f->ix + 16, (b - 1) * (f->isize >> 9) >> f->vsh);
    wr32(f->ix + 24, f->ix_lo - 24);
    wr32(f->ix + 32, f->isize - 24);
    wr32(f->ix + 36, flags);
    f->ix_dir = dir;
    f->ix_b = b;
}

/* Die Wurzel ist voll: alles darin kommt in einen neuen Block darunter */
static int push_down(struct volume *v, uint32_t dir)
{
    struct ntfs *f = NT(v);
    uint32_t n, b, o, fl;
    uint8_t *a, *e;
    int r = block(v, dir, 0);
    if (r)
        return r;
    fl = f->ix[28];
    /* erst schrumpfen: das macht im Satz Platz */
    a = attr(v, dir, A_ROOT, 0, &r);
    if (!a)
        return r;
    e = a + rd16(a + 20);
    wr32(e + 16, 16);
    wr32(e + 20, 40);
    wr32(e + 24, 40);
    e[28] = 1;
    if (r_need(a, 56) > space(f))
        return NK_E_FULL;
    r_size(f, a, 56);
    memset(e + 32, 0, 24);
    wr16(e + 40, 24);
    e[44] = E_LAST | E_SUB;
    r = store(v);
    f->ix_dir = NONE;                   /* der Inhalt von ix gehoert jetzt uns */
    if (!r)
        r = new_block(v, dir, &b);
    a = r ? 0 : attr(v, dir, A_ROOT, 0, &r);
    if (!a)
        return r;
    set_below(f, a + rd16(a + 20) + 32, b);
    r = store(v);
    if (r)
        return r;
    n = f->ix_end - f->ix_lo;
    o = ALIGN8(42 + (f->isize >> 9) * 2);
    if (o + n > f->isize)
        return NK_E_IO;
    memmove(f->ix + o, f->ix + f->ix_lo, n);
    block_head(f, dir, b, fl & 1);
    f->ix_end = o + n;
    memset(f->ix + f->ix_end, 0, f->isize - f->ix_end);
    return put_block(v);
}

/* Der Eintrag, an dem Block b (in ix) geteilt wird: in der Mitte, nie der letzte */
static uint32_t middle(const struct ntfs *f)
{
    uint32_t o, best = 0, mid = (f->ix_lo + f->ix_end) / 2;
    const uint8_t *e;
    for (o = f->ix_lo; (e = entry(f, o)) != 0 && !(e[12] & E_LAST); o += rd16(e + 8)) {
        best = o;
        if (o + rd16(e + 8) > mid)
            break;
    }
    return best;
}

/* Den Block auf Stufe l teilen; oben ist Platz fuer den mittleren Eintrag */
static int divide(struct volume *v, uint32_t dir, uint32_t l)
{
    struct ntfs *f = NT(v);
    uint32_t b = f->pb[l], nb, m, n, sub = 0, end, fl;
    uint8_t *e, *me = f->img + LENT;
    int r = block(v, dir, b);
    if (r)
        return r;
    m = middle(f);
    if (!m)
        return NK_E_IO;
    n = rd16(f->ix + m + 8) + (f->ix[m + 12] & E_SUB ? 0 : 8U);
    r = new_block(v, dir, &nb);
    if (r)
        return r;
    r = room(v, dir, f->pb[l - 1]);
    if (r >= 0 && (uint32_t)r < n) {    /* der neue Block hat der Wurzel den Platz im Satz genommen */
        r = block_bit(v, dir, nb - 1, 0);
        return r ? r : push_down(v, dir);
    }
    r = r < 0 ? r : block(v, dir, b);
    if (r)
        return r;
    e = f->ix + m;
    n = rd16(e + 8);
    end = f->ix_end;
    fl = f->ix[36];
    memcpy(f->tmp, f->ix, f->isize);
    if (e[12] & E_SUB) {
        sub = below(f, e);
        if (!sub)
            return NK_E_IO;
        n -= 8;
    }
    memcpy(me, e, n);
    memset(me + n, 0, 8);
    wr16(me + 8, n + 8);
    me[12] |= E_SUB;
    /* links: alles davor, dann ein Ende, das zeigt, wohin der mittlere zeigte */
    memset(e, 0, f->isize - m);
    wr16(e + 8, sub ? 24 : 16);
    e[12] = sub ? E_LAST | E_SUB : E_LAST;
    f->ix_end = m + rd16(e + 8);
    if (sub)
        set_below(f, e, sub);
    r = put_block(v);
    if (r)
        return r;
    /* rechts: alles dahinter */
    m += rd16(f->tmp + m + 8);
    memset(f->ix, 0, f->isize);
    block_head(f, dir, nb, fl);
    memcpy(f->ix + f->ix_lo, f->tmp + m, end - m);
    f->ix_end = f->ix_lo + end - m;
    r = put_block(v);
    if (!r)
        r = block(v, dir, f->pb[l - 1]);
    if (r)
        return r;
    e = f->ix + f->po[l - 1];
    set_below(f, e, nb);
    n = rd16(me + 8);
    ix_gap(f, f->po[l - 1], (int32_t)n);
    memcpy(e, me, n);
    set_below(f, e, b);
    return put_block(v);
}

/* Auf Stufe l fehlt Platz: den Baum dort oder darueber einen Schritt weiter teilen.
 * Danach stimmt der Weg nicht mehr, locate muss neu suchen */
static int widen(struct volume *v, uint32_t dir, uint32_t l)
{
    struct ntfs *f = NT(v);
    uint32_t m, n;
    int r;
    for (;; l--) {
        if (!l)
            return push_down(v, dir);
        r = block(v, dir, f->pb[l]);
        if (r)
            return r;
        m = middle(f);
        if (!m)
            return NK_E_IO;
        n = rd16(f->ix + m + 8) + (f->ix[m + 12] & E_SUB ? 0 : 8U);
        r = room(v, dir, f->pb[l - 1]);
        if (r < 0)
            return r;
        if ((uint32_t)r >= n)
            return divide(v, dir, l);
    }
}

/* Eintrag aus img + NENT (ohne Block darunter) einfuegen */
static int insert(struct volume *v, uint32_t dir)
{
    struct ntfs *f = NT(v);
    const uint8_t *e = f->img + NENT;
    uint32_t n = rd16(e + 8), i;
    int r;
    key_of(f, e);
    for (i = 0; i < 64; i++) {
        r = locate(v, dir);
        if (r)
            return r > 0 ? NK_E_EXISTS : r;
        r = room(v, dir, f->pb[f->depth]);
        if (r < 0)
            return r;
        if ((uint32_t)r >= n) {
            ix_gap(f, f->po[f->depth], (int32_t)n);
            memcpy(f->ix + f->po[f->depth], e, n);
            return put_block(v);
        }
        r = widen(v, dir, f->depth);
        if (r)
            return r;
    }
    return NK_E_IO;
}

/* Attribut mit allem, was es belegt */
static int drop_attr(struct volume *v, uint32_t id, uint32_t type)
{
    int r;
    uint8_t *a = attr(v, id, type, 0, &r);
    if (a && a[8]) {
        r = cut(v, id, type, 0);
        a = r ? 0 : attr(v, id, type, 0, &r);
    }
    return a ? del_attr(v, id, a) : r;
}

/* Eintrag bei o (in ix) ohne Block darunter nach img + NENT und dort weg */
static void take(struct ntfs *f, uint32_t o)
{
    uint8_t *e = f->ix + o, *d = f->img + NENT;
    uint32_t n = rd16(e + 8), k = n - (e[12] & E_SUB ? 8 : 0);
    memcpy(d, e, k);
    wr16(d + 8, k);
    d[12] &= (uint8_t)~E_SUB;
    ix_gap(f, o, -(int32_t)n);
}

/* Auf Stufe d des Wegs steht ein leerer Block: weg damit. Der Eintrag, der auf ihn
 * zeigte, kommt anderswo unter, so bleiben alle Blaetter gleich tief */
static int collapse(struct volume *v, uint32_t dir, uint32_t d)
{
    struct ntfs *f = NT(v);
    uint32_t o, p, q, sub;
    uint8_t *e;
    int r;
    for (; d; d--) {
        r = block_bit(v, dir, f->pb[d] - 1, 0);
        if (!r)
            r = block(v, dir, f->pb[d - 1]);
        if (r)
            return r;
        o = f->po[d - 1];
        e = f->ix + o;
        if (!(e[12] & E_LAST)) {
            take(f, o);
            r = put_block(v);
            return r ? r : insert(v, dir);
        }
        for (p = 0, q = f->ix_lo; q < o; q += rd16(f->ix + q + 8))
            p = q;
        if (p) {                        /* der letzte uebernimmt den Block des vorigen */
            sub = below(f, f->ix + p);
            if (!sub)
                return NK_E_IO;
            set_below(f, e, sub);
            take(f, p);
            r = put_block(v);
            return r ? r : insert(v, dir);
        }
        /* nur noch das Ende: dann ist auch dieser leer */
        wr16(e + 8, 16);
        e[12] = E_LAST;
        f->ix_end = o + 16;
        if (d == 1)
            f->ix[28] = 0;
        r = put_block(v);
        if (r)
            return r;
    }
    r = drop_attr(v, dir, A_ALLOC);
    if (!r)
        r = drop_attr(v, dir, A_BITMAP);
    return r;
}

/* Eintrag f->key loeschen */
static int erase(struct volume *v, uint32_t dir)
{
    struct ntfs *f = NT(v);
    uint32_t d, o, b, i, l, p, q, n, sub, need;
    uint8_t *e;
    int r;
    for (i = 0; i < 64; i++) {
        r = locate(v, dir);
        if (r <= 0)
            return r ? r : NK_E_IO;
        d = l = f->depth;
        o = f->po[d];
        e = f->ix + o;
        if (!(e[12] & E_SUB)) {
            ix_gap(f, o, -(int32_t)rd16(e + 8));
            goto blatt;
        }
        /* sein Vorgaenger, der letzte im Blatt links darunter, nimmt den Platz ein */
        n = rd16(e + 8);
        sub = b = below(f, e);
        do {
            if (!b || ++l >= DEPTH)
                return NK_E_IO;
            r = block(v, dir, b);
            if (r)
                return r;
            for (p = 0, q = f->ix_lo; (e = (uint8_t *)entry(f, q)) != 0 && !(e[12] & E_LAST);
                 q += rd16(e + 8))
                p = q;
            if (!e)
                return NK_E_IO;
            f->pb[l] = b;
            f->po[l] = q;
            b = e[12] & E_SUB ? below(f, e) : 0;
        } while (e[12] & E_SUB);
        if (!p)
            return NK_E_DENIED;         /* leeres Blatt: so legt es niemand an */
        memcpy(f->img + LENT, f->ix + p, rd16(f->ix + p + 8));
        need = rd16(f->ix + p + 8) + 8;
        r = room(v, dir, f->pb[d]);
        if (r < 0)
            return r;
        if ((uint32_t)r + n < need) {
            f->depth = d;
            r = widen(v, dir, d);
            if (r)
                return r;
            continue;
        }
        r = block(v, dir, f->pb[d]);
        if (r)
            return r;
        ix_gap(f, o, -(int32_t)n);
        ix_gap(f, o, (int32_t)need);
        e = f->ix + o;
        memcpy(e, f->img + LENT, need - 8);
        wr16(e + 8, need);
        e[12] |= E_SUB;
        set_below(f, e, sub);
        r = put_block(v);
        if (!r)
            r = block(v, dir, f->pb[l]);
        if (r)
            return r;
        ix_gap(f, p, -(int32_t)rd16(f->ix + p + 8));
blatt:
        r = put_block(v);
        return r || !f->pb[l] || !(f->ix[f->ix_lo + 12] & E_LAST) ? r : collapse(v, dir, l);
    }
    return NK_E_IO;
}

/* --- Protokoll und Platte ------------------------------------------------------------- */

static int barrier(struct volume *v)
{
    int r = NT(v)->wrote ? v->dev->flush(v->dev) : 0;
    NT(v)->wrote = 0;
    return r;
}

static uint32_t mix(uint32_t h, const uint8_t *p, uint32_t n)
{
    for (; n; n -= 4, p += 4)
        h = ((h << 5 | h >> 27) ^ rd32(p)) * 0x9E3779B1UL;
    return h;
}

/* n Sektoren ab Sektor s von $LogFile lesen oder schreiben */
static int log_io(struct volume *v, uint32_t s, uint32_t n, void *const *pg, uint32_t o, int put)
{
    struct ntfs *f = NT(v);
    uint32_t k, lba;
    int r = 0;
    for (; !r && n; s += k, o += k, n -= k) {
        r = where(v, &f->sys, R_LOG, A_DATA, s, &lba);
        if (r)
            break;
        k = ((f->sys.vcn + f->sys.n) << f->csh) - s;
        if (k > n)
            k = n;
        if (put)
            f->wrote = 1;
        r = (put ? v->dev->write : v->dev->read)(v->dev, v->start + lba, k, pg, o);
    }
    return r;
}

/* Kopf (in tmp stehen schon die Nummern) mit n Sektoren und der Pruefsumme h */
static int log_head(struct volume *v, uint32_t n, uint32_t h)
{
    struct ntfs *f = NT(v);
    void *pg = f->tmp;
    memset(f->tmp, 0, J_HEAD);
    wr32(f->tmp, JMAGIC);
    wr32(f->tmp + 4, ++f->jseq);
    wr32(f->tmp + 8, n);
    wr32(f->tmp + 12, v->serial);
    wr32(f->tmp + 16, f->nclus);
    wr32(f->tmp + 20, h);
    wr32(f->tmp + 24, mix(1, f->tmp, 24));
    return log_io(v, JPOS, (J_HEAD + 4 * n + 511) >> 9, &pg, 0, 1);
}

/* Die ersten n geaenderten Sektoren in der Reihenfolge von mdirty: tun(s, Seite, Sektor) */
#define EACH_DIRTY(v, p, l, i)                                  \
    for (l = (v)->mdirty.next; l != &(v)->mdirty; l = l->next)  \
        for (p = list_entry(l, struct cpage, lru), i = 0; i < 8; i++) \
            if (p->dirty >> i & 1)

/* n geaenderte Sektoren an ihre Stelle */
static int place(struct volume *v, uint32_t n)
{
    struct ntfs *f = NT(v);
    struct list *l, *next;
    int r = 0;
    for (l = v->mdirty.next; !r && n && l != &v->mdirty; l = next) {
        struct cpage *p = list_entry(l, struct cpage, lru);
        void *pg = hal_p2v(p->phys);
        uint32_t m = p->dirty, i, k;
        next = l->next;
        for (i = 0; !r && n && i < 8; i += k ? k : 1) {
            for (k = 0; n && i + k < 8 && m >> (i + k) & 1; k++)
                n--;
            if (!k)
                continue;
            f->wrote = 1;
            r = v->dev->write(v->dev, v->start + (p->idx << 3) + i, k, &pg, i);
            if (!r)
                cache_clean(p, (uint8_t)(((1UL << k) - 1) << i));
        }
    }
    return r;
}

/* Alle geaenderten Sektoren der Verwaltung auf einmal gueltig machen */
static int tx(struct volume *v)
{
    struct ntfs *f = NT(v);
    struct cpage *p;
    struct list *l;
    uint32_t n, k, i, h;
    void *pg = f->img;
    int r = 0;

    while (!r && !list_empty(&v->mdirty)) {
        n = h = k = 0;
        EACH_DIRTY(v, p, l, i) {
            if (n == f->jcap || r)
                goto voll;
            memcpy(f->img + k * 512, (uint8_t *)hal_p2v(p->phys) + i * 512, 512);
            h = mix(h, f->img + k * 512, 512);
            wr32(f->tmp + J_HEAD + 4 * n, (p->idx << 3) + i);
            n++;
            if (++k == 8) {
                r = log_io(v, JPOS + 8 + n - k, k, &pg, 0, 1);
                k = 0;
            }
        }
voll:
        if (!r && k)
            r = log_io(v, JPOS + 8 + n - k, k, &pg, 0, 1);
        if (!r)
            r = barrier(v);
        if (!r)
            r = log_head(v, n, mix(h, f->tmp + J_HEAD, 4 * n));
        if (!r)
            r = barrier(v);             /* ab hier gilt es */
        if (n > f->jused)
            f->jused = n;
        if (!r)
            r = place(v, n);
        if (!r)
            r = barrier(v);
    }
    if (!r && f->mfree) {               /* dort duerfen jetzt Daten hin: nicht mehr nachholen */
        r = log_head(v, 0, 0);
        if (!r)
            r = barrier(v);
        f->mfree = 0;
    }
    f->nmeta = f->npg = 0;
    return r;
}

/* Beim Einhaengen: gilt dort ein Protokoll von uns, alles darin an seine Stelle */
static int replay(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint8_t *b = a_page(), *d = a_page(), *a;
    void *pb = b, *pd = d;
    uint32_t n, h, i, s, runde, size;
    int r = b && d ? 0 : NK_E_NOMEM;

    a = r ? 0 : attr(v, R_LOG, A_DATA, 0, &r);
    if (!a || !a[8]) {
        r = r == NK_E_NOMEM ? r : 0;
        goto raus;
    }
    size = rd32(a + 52) ? NONE >> 9 : rd32(a + 48) >> 9;
    i = size > JPOS + 8 ? size - JPOS - 8 : 0;
    f->jcap = i > 512 ? 512 : i;
    if (f->jcap < 128) {
        f->jcap = 0;
        goto raus;
    }
    r = log_io(v, 0, 1, &pb, 0, 0);
    if (r || rd32(b) != NONE)
        goto raus;                      /* Windows benutzt es */
    r = log_io(v, JPOS, 8, &pb, 0, 0);
    n = rd32(b + 8);
    if (r || rd32(b) != JMAGIC || rd32(b + 24) != mix(1, b, 24) || n > JTAGS || n > i ||
        rd32(b + 12) != rd32(fs_sector(v, &f->m, 0) + 0x48))
        goto raus;
    for (runde = 0, h = 0; !r && runde < 2 && !v->dev->ro; runde++) {
        for (i = 0; !r && i < n; i++) {
            r = log_io(v, JPOS + 8 + i, 1, &pd, 0, 0);
            s = rd32(b + J_HEAD + 4 * i);
            if (r)
                break;
            if (!runde)
                h = mix(h, d, 512);
            else if (s < v->sectors) {
                r = v->dev->write(v->dev, v->start + s, 1, &pd, 0);
                cache_patch(v, s, d);
            }
        }
        if (!runde && mix(h, b + J_HEAD, 4 * n) != rd32(b + 20)) {
            if (n)
                break;                  /* nie fertig geworden: das davor gilt */
        }
    }
    if (!r && n && !v->dev->ro)
        r = v->dev->flush(v->dev);
    f->mine = 1;
    f->jseq = rd32(b + 4);
    f->jused = f->jcap;                 /* wie weit es reichte, weiss keiner mehr */
    f->rec_no = f->ix_dir = f->file.id = f->sys.id = NONE;
raus:
    if (b)
        page_free(hal_v2p(b));
    if (d)
        page_free(hal_v2p(d));
    return r;
}

/* Hat Windows sein Protokoll beendet? 1 = ja, 2 = es ist leer, 0 = nein */
static int log_clean(struct volume *v)
{
    uint8_t *b = a_page();
    void *pg = b;
    uint32_t s, o, ok = 0, lsn_hi = 0, lsn = 0, da = 0;
    int r = 0;
    if (!b)
        return 0;
    for (s = 0; !r && s < 16; s += 8) {
        r = log_io(v, s, 1, &pg, 0, 0);
        if (r || rd32(b) != 0x52545352UL)       /* RSTR */
            continue;
        o = rd16(b + 24);
        if (o + 16 > 510 || (da && (rd32(b + o + 4) < lsn_hi ||
                                    (rd32(b + o + 4) == lsn_hi && rd32(b + o) < lsn))))
            continue;                   /* von zweien gilt das neuere */
        da = 1;
        lsn_hi = rd32(b + o + 4);
        lsn = rd32(b + o);
        ok = rd16(b + o + 12) == 0xFFFF || rd16(b + o + 14) & 2;
    }
    if (!r && !da) {
        r = log_io(v, 0, 1, &pg, 0, 0);
        ok = !r && rd32(b) == NONE ? 2 : 0;
    }
    page_free(hal_v2p(b));
    return r ? 0 : (int)ok;
}

/* Darf AT-DOS schreiben? Setzt v->ro, wenn nicht, und nennt den Grund: W_NEVER kann es
 * nicht, W_LOG das Protokoll von Windows ist offen, W_SLEEP Ruhezustand */
enum { W_OK, W_NEVER, W_LOG, W_SLEEP, W_MEM };
static int writable(struct volume *v)
{
    struct ntfs *f = NT(v);
    struct fsnode n;
    struct vnode *vn;
    uint32_t fl = 0, page, i;
    uint8_t *a;
    void *pg;
    static const char *const text[] = {
        "von Windows nicht sauber beendet", "Windows ist im Ruhezustand oder Schnellstart",
        "zu wenig Speicher" };
    int r, warum = W_OK;

    v->ro = 1;
    a = attr(v, R_VOLUME, A_VOLINFO, 0, &r);
    if (a && !a[8] && rd32(a + 16) >= 12) {
        a += rd16(a + 20);
        f->ver = (uint32_t)a[8] << 8 | a[9];
        fl = rd16(a + 10);
    }
    a = attr(v, R_MFT, A_DATA, 0, &r);
    if (!a || !f->ver || f->ver > 0x301 || f->jcap < 128)
        return W_NEVER;
    f->nrec = (uint32_t)(rd64(a + 56) >> (f->rsh + 9));
    a = attr(v, R_MFT, A_BITMAP, 0, &r);
    if (!a || !a[8])
        return W_NEVER;
    if (f->nrec > rd32(a + 56) * 8)
        f->nrec = rd32(a + 56) * 8;
    a = attr(v, R_MIRROR, A_DATA, 0, &r);
    if (!a || !a[8] || f->mirr >= f->nclus)
        return W_NEVER;
    f->nmirr = rd32(a + 48) >> (f->rsh + 9);
    if (!f->mine) {
        i = (uint32_t)log_clean(v);
        if (!i || fl & 0xC027)
            warum = W_LOG;
        /* Ruhezustand oder Schnellstart: Windows macht weiter, wo es war */
        while (warum != W_MEM) {
            if (find(v, R_ROOT, "hiberfil.sys", 12, &n.id, &n.start) ||
                to_node(v, R_ROOT, n.id, n.start, &n) || !n.size)
                break;
            page = page_alloc();
            vn = page == NOPAGE ? 0 : kmalloc(sizeof *vn);
            if (vn) {
                memset(vn, 0, sizeof *vn);
                vn->vol = v;
                vn->n = n;
                pg = hal_p2v(page);
                if (read1(vn, 0, 1, &pg) || (rd32(pg) | 0x20202020UL) == 0x72626968UL)
                    warum = W_SLEEP;
                kfree(vn);
            } else
                warum = W_MEM;
            if (page != NOPAGE)
                page_free(page);
            break;
        }
    }
    if (warum) {
        kprintf("%c: %s, deshalb nur lesen\n", v->letter ? v->letter : '?', text[warum - W_LOG]);
        return warum;
    }
    f->rw = 1;
    v->ro = 0;
    return W_OK;
}

/* --- Rahmen ------------------------------------------------------------------------------- */

static uint8_t enter(struct volume *v)
{
    uint8_t old = v->flushing;
    v->flushing = 1;
    NT(v)->iname = I_NAMES;
    NT(v)->touched = 0;
    return old;
}

static int leave(struct volume *v, uint8_t old, int r)
{
    v->flushing = old;
    if (r && NT(v)->touched && !v->failed) {
        kprintf("%c: Fehler %d beim Ändern der Verwaltung\n", v->letter, r);
        cache_discard(v);
    }
    return r;
}

/* Reicht alles, um n Cluster zu belegen und recs neue Saetze? Erst wenn das feststeht,
 * wird etwas geaendert */
static int ready(struct volume *v, uint32_t n, uint32_t recs)
{
    struct ntfs *f = NT(v);
    uint32_t i;
    int r = 0;
    if (pmem_free_pages() + cache_idle() < 40) {
        v->flushing = 0;                /* noch ist nichts angefangen */
        r = cache_flush(v);
        v->flushing = 1;
        if (!r && pmem_free_pages() + cache_idle() < 12)
            r = NK_E_NOMEM;
    }
    if (!r)
        r = count_free(v);
    for (i = 0; !r && f->nfree < n + MARGIN && f->npend && i < 8; i++)
        r = ntfs_commit(v);
    v->flushing = 1;
    if (!r && f->nfree < n + MARGIN && n + recs)
        r = NK_E_FULL;
    if (!r) {
        r = stock(v);
        if (r == NK_E_FULL && !recs && !f->touched)
            r = 0;
        else if (r)
            return r;
        if (!r && f->nspare < recs)
            r = NK_E_FULL;
    }
    f->touched = 0;
    f->iname = I_NAMES;
    return r;
}

static int pages(struct ntfs *f)
{
    if (!f->tmp)
        f->tmp = a_page();
    if (!f->img)
        f->img = a_page();
    return f->tmp && f->img ? 0 : NK_E_NOMEM;
}

static void drop_pages(struct ntfs *f)
{
    struct pend *p;
    if (f->tmp)
        page_free(hal_v2p(f->tmp));
    if (f->img)
        page_free(hal_v2p(f->img));
    f->tmp = f->img = 0;
    while ((p = f->pend) != 0) {
        f->pend = p->next;
        kfree(p);
    }
    f->npend = 0;
}

/* Kennzeichen "in Benutzung" */
static int mark(struct volume *v, int on)
{
    int r;
    uint8_t *a = attr(v, R_VOLUME, A_VOLINFO, 0, &r);
    if (!a)
        return r;
    a += rd16(a + 20) + 10;
    wr16(a, on ? rd16(a) | 1 : rd16(a) & ~1U);
    r = store(v);
    return r ? r : tx(v);
}

/* Sektoren s bis end von $LogFile mit FFh fuellen */
static int log_wipe(struct volume *v, uint32_t s, uint32_t end)
{
    struct ntfs *f = NT(v);
    void *pg[17];
    uint32_t i, k;
    int r = 0;
    memset(f->img, 0xFF, PAGE_SIZE);
    for (i = 0; i < 17; i++)
        pg[i] = f->img;
    for (; !r && s < end; s += k) {
        k = end - s > 128 ? 128 : end - s;
        r = log_io(v, s, k, pg, s & 7, 1);
    }
    return r;
}

static int ntfs_prepare(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint8_t *a, old;
    int r;

    if (v->failed)
        return NK_E_IO;
    if (v->dev->ro || !f->rw)
        return NK_E_DENIED;
    if (f->marked)
        return much(v) ? ntfs_commit(v) : 0;
    old = enter(v);
    r = pages(f);
    if (!r && !f->mine && log_clean(v) != 2) {
        a = attr(v, R_LOG, A_DATA, 0, &r);
        if (a) {                        /* von hinten: der Anfang sagt, dass es leer ist */
            r = log_wipe(v, 16, rd32(a + 48) >> 9);
            if (!r)
                r = barrier(v);
            if (!r)
                r = log_wipe(v, 0, 16);
            if (!r)
                r = barrier(v);
        }
    }
    if (!r)
        r = log_head(v, 0, 0);
    if (!r)
        r = barrier(v);
    if (!r) {
        f->marked = 1;
        r = mark(v, 1);
    }
    if (!r)
        f->mine = 1;
    return leave(v, old, r);
}

static void ntfs_clean(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint8_t old;
    int r;
    /* mine ohne marked: nach einem Absturz nachgeholt, seither nichts geaendert */
    if (!(f->marked || (f->mine && f->rw && !v->dev->ro)) || v->failed || ntfs_commit(v) ||
        v->lost || f->leak)
        return;
    old = enter(v);
    r = pages(f);
    if (!r)
        r = mark(v, 0);
    /* der Kopf zuletzt: bis dahin faellt beim naechsten Einhaengen auf, dass es unseres ist */
    if (!r)
        r = log_wipe(v, JPOS + 1, JPOS + 8 + f->jused);
    if (!r)
        r = barrier(v);
    if (!r)
        r = log_wipe(v, JPOS, JPOS + 1);
    if (!r)
        r = barrier(v);
    if (!r) {
        f->marked = f->mine = 0;
        f->jused = f->nspare = 0;
        drop_pages(f);
    }
    leave(v, old, r);
}

/* --- Namen einer Datei ----------------------------------------------------------------------- */

static uint64_t nt_time(uint32_t local)
{
    return (uint64_t)utc_time(local) * 10000000UL + 116444736000000000ULL;
}

/* $FILE_NAME-Attribut p (Inhalt): Schluessel daraus */
static void key_name(struct ntfs *f, const uint8_t *p)
{
    f->klen = p[64];
    memcpy(f->key, p + 66, p[64] * 2U);
}

/* Angaben aus n in Satz und Verzeichniseintraege */
static int put_inode(struct volume *v, const struct fsnode *n)
{
    struct ntfs *f = NT(v);
    const uint32_t bits = NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE;
    uint32_t id = n->id == ID_ROOT ? R_ROOT : n->id, k, fa, par, seq;
    uint64_t t = nt_time(n->mtime), size = 0, all = 0;
    uint8_t *a, *p, *e;
    int r;

    if (sacred(id) || id & LINK)
        return 0;
    a = attr(v, id, A_STD, 0, &r);
    if (!a)
        return r;
    p = a + rd16(a + 20);
    wr64(p + 8, t);
    wr64(p + 16, t);
    fa = rd32(p + 32);
    if (!(n->attr & NKA_DIR))
        fa = (fa & ~bits & ~0x80UL) | (n->attr & bits);
    else                                /* "nur lesen" heisst dort etwas anderes */
        fa = (fa & ~(bits & ~(uint32_t)NKA_READONLY)) | (n->attr & bits & ~(uint32_t)NKA_READONLY);
    if (id != R_ROOT)                   /* deren Attribute kennt n nicht */
        wr32(p + 32, fa);
    r = store(v);
    if (r)
        return r;
    if (!(n->attr & NKA_DIR)) {
        a = attr(v, id, A_DATA, 0, &r);
        if (a && a[8]) {
            all = rd16(a + 12) & 0x80FF && rd16(a + 32) >= 72 ? rd64(a + 64) : rd64(a + 40);
            size = n->start & N_DENY ? rd64(a + 48) : n->size;
            if (!(n->start & N_DENY))
                r = set_len(v, id, A_DATA, size, n->extra < n->size ? n->extra : n->size);
        } else if (a) {
            size = rd32(a + 16);
            all = ALIGN8(size);
        } else if (r == NK_E_NOTFOUND)
            r = 0;
        if (r)
            return r;
    }
    if (id == R_ROOT)
        return 0;
    for (k = 0; (a = nth(v, id, A_NAME, k, &r)) != 0; k++) {
        p = a + rd16(a + 20);
        par = rd32(p);
        seq = rd16(p + 6);
        key_name(f, p);
        r = check_seq(v, par, seq);
        if (!r)
            r = locate(v, par);
        if (r < 0)
            return r;
        if (!r)
            continue;                   /* CHKDSK soll das richten */
        e = f->ix + f->po[f->depth];
        if (rd32(e) != id)
            continue;
        wr64(e + 32, t);
        wr64(e + 40, t);
        wr64(e + 56, all);
        wr64(e + 64, size);
        wr32(e + 72, (rd32(e + 72) & ~(bits | 0x80)) | (fa & (bits | 0x200 | 0x800)));
        f->gen--;                       /* verschoben hat sich nichts */
        r = put_block(v);
        if (r)
            return r;
    }
    return r;
}

static int ntfs_commit(struct volume *v)
{
    struct ntfs *f = NT(v);
    uint8_t old;
    int r;

    if (v->failed)
        return NK_E_IO;
    if (!f->marked)
        return 0;
    old = v->flushing;
    v->flushing = 0;
    r = cache_flush(v);
    v->flushing = old;
    if (r) {
        if (r == NK_E_IO)
            cache_discard(v);
        return r;
    }
    old = enter(v);
    while (!r && !list_empty(&v->changed)) {
        struct vnode *vn = list_entry(v->changed.next, struct vnode, chg);
        r = put_inode(v, &vn->n);
        if (!r)
            vnode_same(vn);
    }
    if (r == NK_E_NOMEM) {              /* stimmt auch so, der Rest beim naechsten */
        v->flushing = old;
        return r;
    }
    do {
        if (!r)
            r = free_pend(v);
        if (!r)
            r = list_empty(&v->mdirty) ? barrier(v) : tx(v);
    } while (!r && f->pend);
    return leave(v, old, r);
}

/* --- Dateien aendern ---------------------------------------------------------------------------- */

/* Zwischen gueltigem Teil und Seite idx muessen Nullen auf die Platte */
static int gap(struct vnode *vn, uint32_t idx)
{
    struct ntfs *f = NT(vn->vol);
    uint32_t p = vn->n.extra >> PAGE_SHIFT, i, k;
    void *pg[17], *one = f->tmp;
    int r = 0;
    if (vn->n.extra & (PAGE_SIZE - 1)) {
        r = read1(vn, p, 1, &one);
        if (!r)
            r = plain(vn, p << 3, 8, &one, p << 3, 2);
        p++;
    }
    memset(f->tmp, 0, PAGE_SIZE);
    for (i = 0; i < 17; i++)
        pg[i] = f->tmp;
    for (; !r && p < idx; p += k) {
        k = idx - p > 16 ? 16 : idx - p;
        r = plain(vn, p << 3, k << 3, pg, p << 3, 2);
    }
    return r;
}

static int ntfs_write(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct volume *v = vn->vol;
    uint32_t at = idx << PAGE_SHIFT, len = vn->n.size > at ? vn->n.size - at : 0;
    uint8_t *a;
    int r = 0;

    if (len > n << PAGE_SHIFT)
        len = n << PAGE_SHIFT;
    if (!len)
        return 0;
    if (vn->n.start & N_RES) {
        a = attr(v, vn->n.id, A_DATA, 0, &r);
        if (!a || a[8] || at || len > rd32(a + 16))
            return r ? r : NK_E_IO;
        memcpy(a + rd16(a + 20), pg[0], len);
        r = store(v);
    } else {
        if (at > vn->n.extra)
            r = gap(vn, idx);
        if (!r)
            r = plain(vn, idx << 3, (len + 511) >> 9, pg, idx << 3, 1);
    }
    if (!r && at + len > vn->n.extra) {
        vn->n.extra = at + len;
        vnode_changed(vn);
    }
    return r;
}

/* In den Clustern vcn bis end der Datei darf keine Luecke und nichts Gepacktes mehr sein */
static int solid(struct vnode *vn, uint32_t vcn, uint32_t end)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint32_t comp = vn->n.start & N_COMP, u = comp ? 1UL << (vn->n.start >> 8 & 15) : 1;
    uint32_t have, n, lcn, got, i, k, old, spc = 1UL << f->csh, s;
    void *pg[17];
    int r = 0;

    vcn &= ~(u - 1);
    end = (end + u - 1) & ~(u - 1);
    while (!r && vcn < end) {
        for (have = 0; have < (comp ? u : end - vcn); have += k) {
            r = seek(v, &f->file, vn->n.id, A_DATA, vcn + have);
            if (r)
                return r;
            if (f->file.lcn == NONE)
                break;
            k = f->file.vcn + f->file.n - vcn - have;
        }
        if (have >= u) {                /* da und ungepackt */
            vcn += comp ? u : have;
            continue;
        }
        if (comp)
            n = u;
        else {
            n = f->file.vcn + f->file.n - vcn;
            if (n > end - vcn)
                n = end - vcn;
        }
        /* gepackte Einheiten am Stueck neu, notfalls zerlegt */
        for (i = 0; !r && i < n; i += got) {
            r = alloc(v, NONE, n - i, &lcn, &got);
            if (r)
                break;
            for (k = 0; !r && k < got * spc; k += s) {
                uint32_t sec = (vcn + i) * spc + k;
                s = 8 - (sec & 7);
                if (s > got * spc - k)
                    s = got * spc - k;
                pg[0] = f->tmp;
                if (have)
                    r = unpacked(vn, sec >> 3, pg);
                else
                    memset(f->tmp, 0, PAGE_SIZE);
                f->wrote = 1;
                if (!r)
                    r = v->dev->write(v->dev, v->start + (lcn << f->csh) + k, s, pg, sec & 7);
            }
            if (got == n)
                break;
            /* Teil einer gepackten Einheit: erst alles lesen koennen, dann ersetzen */
            if (have)
                return NK_E_FULL;
            old = 0;
            if (!r)
                r = replace(v, vn->n.id, vcn + i, got, lcn, &old);
            if (!r)
                r = set_alloc(v, vn->n.id, A_DATA, vn->end_i, (int32_t)got);
        }
        if (!r && got == n && !i) {
            old = 0;
            r = replace(v, vn->n.id, vcn, n, lcn, &old);
            if (!r)
                r = set_alloc(v, vn->n.id, A_DATA, vn->end_i, (int32_t)(n - old));
        }
        vcn += n;
    }
    return r;
}

/* So viele Cluster umfasst die Datei, Luecken mitgezaehlt */
static int extent_of(struct vnode *vn, uint32_t *have)
{
    int r;
    uint8_t *a = attr(vn->vol, vn->n.id, A_DATA, 0, &r);
    *have = a && a[8] ? (uint32_t)(rd64(a + 40) >> (NT(vn->vol)->csh + 9)) : 0;
    vn->end_i = *have;
    return r == NK_E_NOTFOUND ? 0 : r;
}

static uint32_t clusters(const struct ntfs *f, uint32_t size)
{
    return size ? ((size - 1) >> 9 >> f->csh) + 1 : 0;
}

/* Bei gepackten Dateien muss auch das zwischen der gueltigen Laenge und at ungepackt da
 * sein, bevor gap dort Nullen schreibt */
static uint32_t from(const struct vnode *vn, uint32_t at)
{
    return vn->n.start & N_COMP && vn->n.extra < at ? vn->n.extra : at;
}

/* unter enter: in den Seiten von at bis end alles belegen */
static int fill(struct vnode *vn, uint32_t at, uint32_t end)
{
    struct ntfs *f = NT(vn->vol);
    uint32_t have, last;
    int r = extent_of(vn, &have);
    at = from(vn, at);
    last = clusters(f, ((end - 1) | (PAGE_SIZE - 1)) >= vn->n.size ? vn->n.size : ((end - 1) | (PAGE_SIZE - 1)) + 1);
    return r ? r : solid(vn, (at & ~(uint32_t)(PAGE_SIZE - 1)) >> 9 >> f->csh, last);
}

static int ntfs_fill(struct vnode *vn, uint32_t at, uint32_t end)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint8_t old, *a;
    int r;
    if (!(vn->n.start & (N_RES | N_COMP | N_HOLE)))
        return 0;
    old = enter(v);
    if (vn->n.start & N_RES) {          /* gleich mitzaehlen, was write aendern wird */
        a = attr(v, vn->n.id, A_DATA, 0, &r);
        if (a)
            r = store(v);
        return leave(v, old, r);
    }
    r = ready(v, clusters(f, end - from(vn, at)) + 64, 2);
    if (!r)
        r = fill(vn, at, end);
    return leave(v, old, r);
}

static int ntfs_extend(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint32_t end = clusters(f, size), have, u;
    uint8_t *a, old, d[24];
    int r;

    if (!(vn->n.start & N_RES) && vn->end_c && vn->end_i >= end)
        return 0;
    old = enter(v);
    r = extent_of(vn, &have);
    if (!r)
        r = ready(v, (end > have ? end - have : 0) + (vn->n.start & N_COMP ?
                      clusters(f, vn->n.size - from(vn, vn->n.size)) + 64 : 0), 3);
    if (r)
        return leave(v, old, r);
    a = attr(v, vn->n.id, A_DATA, 0, &r);
    if (r == NK_E_NOTFOUND) {           /* hatte noch nie einen Inhalt */
        memset(d, 0, sizeof d);
        wr32(d, A_DATA);
        wr32(d + 4, 24);
        wr16(d + 10, 24);
        wr16(d + 20, 24);
        r = add_attr(v, vn->n.id, d);
        a = r ? 0 : attr(v, vn->n.id, A_DATA, 0, &r);
        vn->n.start |= N_RES;
    }
    if (!a)
        return leave(v, old, r);
    if (!a[8]) {
        /* so lange es geht im Satz, der 64 Byte fuer anderes behaelt */
        if (r_need(a, size > f->rsize ? f->rsize : size) + 64 <= space(f)) {
            if (size > rd32(a + 16))
                r_size(f, a, size);
            return leave(v, old, store(v));
        }
        r = to_runs(v, vn->n.id, A_DATA, end, 1);
        if (!r) {
            vn->n.start &= ~(uint32_t)N_RES;
            if (vn->n.extra > vn->n.size)
                vn->n.extra = vn->n.size;
        }
        have = end;
    } else if (vn->n.start & (N_COMP | N_HOLE)) {
        u = vn->n.start & N_COMP ? 1UL << (vn->n.start >> 8 & 15) : 1;
        end = (end + u - 1) & ~(u - 1);
        if (vn->n.size & (PAGE_SIZE - 1) || vn->n.size >> 9 & ((u << f->csh) - 1))
            r = fill(vn, vn->n.size - 1, vn->n.size);
    }
    if (!r && have < end)
        r = grow_to(v, vn->n.id, A_DATA, have, end);
    vn->end_i = have > end ? have : end;
    vn->end_c = !r;
    return leave(v, old, r);
}

static int ntfs_truncate(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    struct ntfs *f = NT(v);
    uint32_t keep = clusters(f, size), u, have;
    uint8_t *a, old;
    int r;

    old = enter(v);
    if (size & (PAGE_SIZE - 1) && vn->n.start & (N_COMP | N_HOLE)) {
        /* ihre letzte Seite wartet schon aufs Schreiben, hat aber noch keinen Platz */
        struct cpage *p = cache_peek(vn, size >> PAGE_SHIFT);
        if (p)
            cache_clean(p, 255);
        r = ready(v, clusters(f, size - from(vn, size)) + 64, 2);
        if (!r)
            r = fill(vn, size - 1, size);
        if (p) {
            if (!r)
                cache_dirty(p, 255);
            cache_put(p);
        }
    } else
        r = ready(v, 0, 0);
    if (r)
        return leave(v, old, r);
    vn->end_c = 0;
    if (vn->n.start & N_COMP) {
        u = 1UL << (vn->n.start >> 8 & 15);
        keep = (keep + u - 1) & ~(u - 1);
    }
    a = attr(v, vn->n.id, A_DATA, 0, &r);
    if (a && !a[8]) {
        if (size < rd32(a + 16))
            r_size(f, a, size);
        r = store(v);
    } else if (a) {
        have = (uint32_t)(rd64(a + 40) >> (f->csh + 9));
        if (keep < have)
            r = cut(v, vn->n.id, A_DATA, keep);
        if (!r)
            r = set_len(v, vn->n.id, A_DATA, size, vn->n.extra < size ? vn->n.extra : size);
    } else if (r == NK_E_NOTFOUND)
        r = 0;
    vn->n.size = size;
    if (vn->n.extra > size)
        vn->n.extra = size;
    vnode_changed(vn);
    return leave(v, old, r);
}

/* --- Anlegen, Loeschen, Umbenennen ------------------------------------------------------------------ */

static int one_of(uint32_t c, const char *s)
{
    while (*s && (uint8_t)*s != c)
        s++;
    return *s;
}

static int good_name(struct ntfs *f, const char *name, uint32_t len)
{
    uint32_t i;
    if (!len || set_key(f, name, len))
        return NK_E_ARG;
    for (i = 0; i < f->klen; i++)
        if (f->key[i] < 32 || f->key[i] == 0xFFFD || one_of(f->key[i], "\"*/:<>?\\|"))
            return NK_E_ARG;
    i = f->key[f->klen - 1];
    return i == ' ' || i == '.' ? NK_E_ARG : 0;
}

/* Passt f->key auch als DOS-Name? Dann gilt er fuer beide */
static int dos_name(const struct ntfs *f)
{
    uint32_t i, dot = NONE, c;
    for (i = 0; i < f->klen; i++) {
        c = f->key[i];
        if (c == '.') {
            if (dot != NONE || !i)
                return 0;
            dot = i;
        } else if (c <= ' ' || c >= 127 || one_of(c, "+,;=[]"))
            return 0;
    }
    return dot == NONE ? f->klen <= 8 : dot <= 8 && f->klen - dot <= 4;
}

/* Eintrag fuer das Verzeichnis dir nach img + NENT: f->key fuer Satz id. t: Zeit, fa:
 * Attribute. Laenge des Namensteils */
static int make_entry(struct volume *v, uint32_t dir, uint32_t id, uint32_t seq, uint64_t t,
                      uint32_t fa)
{
    struct ntfs *f = NT(v);
    uint8_t *e = f->img + NENT;
    uint32_t n = 66 + 2 * f->klen, i;
    int r = load(v, dir);
    if (r)
        return r;
    memset(e, 0, ALIGN8(16 + n));
    wr32(e, id);
    wr16(e + 6, seq);
    wr16(e + 8, ALIGN8(16 + n));
    wr16(e + 10, n);
    wr32(e + 16, dir);
    wr16(e + 22, rd16(f->rec + 16));
    for (i = 0; i < 4; i++)
        wr64(e + 24 + 8 * i, t);
    wr32(e + 72, fa);
    e[80] = (uint8_t)f->klen;
    e[81] = dos_name(f) ? 3 : 0;        /* 1 hiesse: es gibt auch einen 8.3-Namen. NT 3.51
                                         * haelt die Datei ohne ihn fuer beschaedigt */
    memcpy(e + 82, f->key, 2 * f->klen);
    return (int)n;
}

/* Der Name im Eintrag img + NENT wird Attribut des Satzes id */
static int add_name(struct volume *v, uint32_t id)
{
    struct ntfs *f = NT(v);
    uint8_t *d = f->ix, *e = f->img + NENT;     /* ix ist gerade frei */
    uint32_t n = rd16(e + 10);
    int r;
    f->ix_dir = NONE;
    memset(d, 0, ALIGN8(24 + n));
    wr32(d, A_NAME);
    wr32(d + 4, ALIGN8(24 + n));
    wr32(d + 16, n);
    wr16(d + 20, 24);
    d[22] = 1;
    memcpy(d + 24, e + 16, n);
    r = add_attr(v, id, d);
    if (!r)
        r = load(v, id);
    if (r)
        return r;
    wr16(f->rec + 18, rd16(f->rec + 18) + 1);
    return store(v);
}

static void dir_time(struct vnode *dir)
{
    dir->n.mtime = now();
    vnode_changed(dir);
}

/* "Jeder darf alles", Besitzer Administratoren: wo das Verzeichnis nichts vorgibt */
static const uint8_t anyone[] = {
    1, 0, 4, 0x80, 0x30, 0, 0, 0, 0x40, 0, 0, 0, 0, 0, 0, 0, 0x14, 0, 0, 0,
    2, 0, 0x1C, 0, 1, 0, 0, 0, 0, 3, 0x14, 0, 0xFF, 1, 0x1F, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    1, 2, 0, 0, 0, 0, 0, 5, 0x20, 0, 0, 0, 0x20, 2, 0, 0,
    1, 2, 0, 0, 0, 0, 0, 5, 0x20, 0, 0, 0, 0x20, 2, 0, 0
};

static int create1(struct vnode *dir, const char *name, uint32_t len, uint32_t attr_,
                   struct fsnode *out)
{
    struct volume *v = dir->vol;
    struct ntfs *f = NT(v);
    uint32_t pid = rec_of(dir), sid = 0, sd = 0, no, seq, t = now(), isdir = attr_ & NKA_DIR, fa, n;
    uint64_t nt = nt_time(t);
    uint8_t *a, *d = f->ix;
    int r;

    if (sacred(pid) || parent(v, pid) == R_EXTEND)
        return NK_E_DENIED;
    r = ready(v, MARGIN, 3);            /* der Rest bleibt fuers Loeschen und Umbenennen */
    if (r)
        return r;
    r = good_name(f, name, len);
    if (r)
        return r;
    /* Rechte wie das Verzeichnis */
    a = attr(v, pid, A_STD, 0, &r);
    if (!a)
        return r;
    if (rd32(a + 16) >= 72)
        sid = rd32(a + rd16(a + 20) + 52);
    if (!sid) {
        a = attr(v, pid, A_SECURE, 0, &r);
        if (a && !a[8] && rd32(a + 16) <= 400) {
            sd = rd32(a + 16);
            memcpy(f->img + LENT, a + rd16(a + 20), sd);
        } else {
            sd = sizeof anyone;
            memcpy(f->img + LENT, anyone, sd);
        }
    }
    r = new_rec(v, NONE, isdir ? 2 : 0, &no);
    if (r)
        return r;
    seq = rd16(f->rec + 16);
    fa = attr_ & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE);
    f->ix_dir = NONE;
    n = f->ver >= 0x300 ? 72 : 48;
    memset(d, 0, 100);
    wr32(d, A_STD);
    wr32(d + 4, 24 + n);
    wr16(d + 10, 24);
    wr32(d + 16, n);
    wr16(d + 20, 24);
    wr64(d + 24, nt);
    wr64(d + 32, nt);
    wr64(d + 40, nt);
    wr64(d + 48, nt);
    wr32(d + 56, fa);
    if (n == 72)
        wr32(d + 24 + 52, sid);
    a_insert(f, d);
    if (sd) {
        memset(d, 0, 24 + ALIGN8(sd));
        wr32(d, A_SECURE);
        wr32(d + 4, 24 + ALIGN8(sd));
        wr16(d + 10, 24);
        wr32(d + 16, sd);
        wr16(d + 20, 24);
        memcpy(d + 24, f->img + LENT, sd);
        a_insert(f, d);
    }
    memset(d, 0, 80);
    if (isdir) {
        const uint8_t *q;
        wr32(d, A_ROOT);
        wr32(d + 4, 80);
        d[9] = 4;
        wr16(d + 10, 24);
        wr32(d + 16, 48);
        wr16(d + 20, 32);
        memcpy(d + 24, iname[I_NAMES].s, 8);
        q = d + 32;
        wr32((uint8_t *)q, A_NAME);
        wr32((uint8_t *)q + 4, 1);      /* sortiert nach Namen */
        wr32((uint8_t *)q + 8, f->isize);
        d[32 + 12] = (uint8_t)(f->isize >> 9 >> f->vsh);
        wr32(d + 48, 16);
        wr32(d + 52, 32);
        wr32(d + 56, 32);
        wr16(d + 64 + 8, 16);
        d[64 + 12] = E_LAST;
    } else {
        wr32(d, A_DATA);
        wr32(d + 4, 24);
        wr16(d + 10, 24);
        wr16(d + 20, 24);
    }
    a_insert(f, d);
    r = store(v);
    if (!r)
        r = make_entry(v, pid, no, seq, nt, fa | (isdir ? 0x10000000UL : 0));
    if (r >= 0)
        r = add_name(v, no);
    if (!r)
        r = insert(v, pid);
    if (r)
        return r;
    dir_time(dir);
    memset(out, 0, sizeof *out);
    out->id = no;
    out->attr = attr_;
    out->mtime = t;
    out->start = isdir ? 0 : N_RES;
    f->hit[f->hturn++ % NHIT] = (struct hit){ pid, no, no, name_hash(f->img + NENT + 80) };
    return 0;
}

static int ntfs_create(struct vnode *dir, const char *name, uint32_t len, uint32_t attr_,
                       struct fsnode *out)
{
    uint8_t old = enter(dir->vol);
    return leave(dir->vol, old, create1(dir, name, len, attr_, out));
}

/* Alles, was Satz no belegt */
static int free_all(struct volume *v, uint32_t no)
{
    struct ntfs *f = NT(v);
    uint8_t *a = 0;
    uint32_t o, end, n, lcn, base;
    int r = load(v, no);
    while (!r && (a = attr_next(f, a)) != 0) {
        if (!a[8])
            continue;
        o = (uint32_t)(a - f->rec) + rd16(a + 32);
        end = (uint32_t)(a - f->rec) + rd32(a + 4);
        for (base = 0; (r = unpack(f, &o, end, &n, &lcn, &base)) == 1;)
            if (lcn != NONE)
                later(v, lcn, n, rd32(a) != A_DATA);
    }
    return r;
}

/* Datei id steht auch in $ObjId (fuer Verknuepfungen) oder $Reparse: dort austragen */
static int forget(struct volume *v, uint32_t id)
{
    static const struct { uint32_t type, tree, n; const char *name; } was[] = {
        { A_OBJID, I_OBJID, 16, "$ObjId" }, { A_REPARSE, I_REPARSE, 12, "$Reparse" }
    };
    struct ntfs *f = NT(v);
    uint32_t i, ref, seq, own = 0, k[4];
    uint8_t *a;
    int r = 0;
    for (i = 0; i < 2 && f->ver >= 0x300; i++) {
        if (!i) {
            r = load(v, id);
            own = rd16(f->rec + 16);
        }
        a = r ? 0 : attr(v, id, was[i].type, 0, &r);
        if (r == NK_E_NOTFOUND) {
            r = 0;
            continue;
        }
        if (!a || a[8])
            return r;
        memset(k, 0, sizeof k);
        memcpy(k, a + rd16(a + 20), i ? 4 : 16);
        if (i) {
            k[1] = id;
            k[2] = own << 16;
        }
        r = find(v, R_EXTEND, was[i].name, strlen(was[i].name), &ref, &seq);
        if (!r) {
            f->iname = was[i].tree;
            f->klen = was[i].n / 2;
            memcpy(f->key, k, was[i].n);
            r = locate(v, ref);
            if (r > 0) {
                f->klen = was[i].n / 2;
                memcpy(f->key, k, was[i].n);
                r = erase(v, ref);
            }
            f->iname = I_NAMES;
        }
        if (r && r != NK_E_NOTFOUND)
            return r;
        r = 0;
    }
    return r;
}

/* Der letzte Name ist weg: die Datei auch */
static int destroy(struct volume *v, uint32_t id)
{
    uint8_t e[26];
    uint32_t o, n, no;
    int r = forget(v, id), l;
    if (r)
        return r;
    l = has_list(v, id, &r);
    if (l) {
        r = list_len(v, id, &n);
        for (o = 0; !r && o + 26 <= n; o += rd16(e + 4)) {
            r = list_rw(v, id, o, e, 26, 0);
            if (r || rd16(e + 4) < 26)
                break;
            no = rd32(e + 16);
            if (no == id)
                continue;
            r = load(v, no);
            if (r || !(rd16(NT(v)->rec + 22) & 1) || rd32(NT(v)->rec + 32) != id)
                continue;               /* war schon dran */
            r = free_all(v, no);
            if (!r)
                r = free_rec(v, no);
        }
    }
    if (!r)
        r = free_all(v, id);
    return r ? r : free_rec(v, id);
}

/* Den Namen aus h entfernen, mit ihm seinen DOS-Namen. *left: so viele hat die Datei noch */
static int unname(struct volume *v, const struct hit *h, uint32_t *left)
{
    struct ntfs *f = NT(v);
    uint32_t k, par, weg = 0, art = 9;
    uint8_t *a, *p;
    int r;

    for (;;) {
        for (k = 0; (a = nth(v, h->ref, A_NAME, k, &r)) != 0; k++) {
            p = a + rd16(a + 20);
            par = rd32(p);
            if (par != h->dir)
                continue;
            if (!weg ? name_hash(p + 64) == h->hash
                     : (art == 1 && p[65] == 2) || (art == 2 && p[65] == 1))
                break;
        }
        if (!a)
            break;
        art = weg ? 9 : p[65];
        key_name(f, p);
        weg++;
        r = del_attr(v, h->ref, a);
        if (!r)
            r = erase(v, h->dir);
        if (!r)
            r = load(v, h->ref);
        if (r)
            return r;
        k = rd16(f->rec + 18);
        wr16(f->rec + 18, k ? k - 1 : 0);
        r = store(v);
        if (r)
            return r;
    }
    if (r)
        return r;
    if (!weg)
        return NK_E_IO;
    for (*left = 0; nth(v, h->ref, A_NAME, *left, &r); ++*left)
        ;
    return r;
}

/* Unter welchem Namen steht id in dir? Meist weiss es noch lookup. Sonst gilt der
 * einzige, den die Datei dort hat */
static int hit_of(struct volume *v, uint32_t dir, uint32_t id, struct hit *h)
{
    struct ntfs *f = NT(v);
    uint32_t i, k, n = 0;
    uint8_t *a, *p;
    int r;
    for (i = 1; i <= NHIT; i++) {
        k = (f->hturn - i) % NHIT;
        if (f->hit[k].dir == dir && f->hit[k].id == id) {
            *h = f->hit[k];
            return 0;
        }
    }
    for (k = 0; (a = nth(v, id, A_NAME, k, &r)) != 0; k++) {
        p = a + rd16(a + 20);
        if (rd32(p) == dir && p[65] != 2) {
            *h = (struct hit){ dir, id, id, name_hash(p + 64) };
            n++;
        }
    }
    return r ? r : n == 1 ? 0 : NK_E_DENIED;
}

/* vn aus dir entfernen, h = unter welchem Namen */
static int remove1(struct volume *v, const struct hit *h, int isdir)
{
    struct ntfs *f = NT(v);
    uint32_t left;
    int r;
    if (sacred(h->ref) || sacred(h->dir) || parent(v, h->dir) == R_EXTEND)
        return NK_E_DENIED;
    r = load(v, h->ref);
    if (r)
        return r;
    if (isdir && f->rec[22] & 2 && !is_link(v, h->ref)) {
        r = after(v, h->ref, 1);
        if (r != NK_E_NOTFOUND)
            return r < 0 ? r : NK_E_NOTEMPTY;
    }
    r = unname(v, h, &left);
    return r || left ? r : destroy(v, h->ref);
}

/* Bleibt die Datei unter einem anderen Namen, darf Ungeschriebenes nicht verlorengehen */
static int other_names(struct volume *v, uint32_t ref, int *mehr)
{
    int r = load(v, ref);
    *mehr = !r && rd16(NT(v)->rec + 18) > 1;
    return r;
}

static int ntfs_remove(struct vnode *dir, struct vnode *vn)
{
    struct volume *v = dir->vol;
    struct ntfs *f = NT(v);
    struct hit h;
    uint8_t old = enter(v);
    int r = hit_of(v, rec_of(dir), vn->n.id, &h), mehr = 0;

    if (!r)
        r = other_names(v, h.ref, &mehr);
    if (!r && mehr)
        r = ntfs_commit(v);
    v->flushing = 1;
    if (!r)
        r = ready(v, 0, 0);
    /* sehr viele Stuecke: erst kuerzen, sonst passt es nicht auf einmal ins Protokoll */
    if (!r && !mehr && h.ref == h.id && !(vn->n.attr & NKA_DIR) && !sacred(h.id)) {
        uint32_t n;
        if (has_list(v, h.id, &r) && !(r = list_len(v, h.id, &n)) && n > 64 * 32) {
            r = cut(v, h.id, A_DATA, 1);
            f->touched = 0;
        }
    }
    if (!r)
        r = remove1(v, &h, vn->n.attr & NKA_DIR);
    if (!r)
        dir_time(dir);
    return leave(v, old, r);
}

static int ntfs_rename(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                       const char *name, uint32_t len, struct vnode *ziel)
{
    struct volume *v = dir->vol;
    struct ntfs *f = NT(v);
    struct hit h, z;
    uint32_t left, seq, fa, pid = rec_of(dir2);
    uint64_t t, c;
    uint8_t old = enter(v), *a, *e = f->img + NENT;
    int r = hit_of(v, rec_of(dir), vn->n.id, &h), mehr = 0;

    if (!r && ziel) {
        r = hit_of(v, pid, ziel->n.id, &z);
        if (!r)
            r = other_names(v, z.ref, &mehr);
    }
    if (!r && mehr)
        r = ntfs_commit(v);
    v->flushing = 1;
    if (!r)
        r = ready(v, 0, 2);
    if (!r && (sacred(h.ref) || sacred(h.dir) || sacred(pid) || parent(v, pid) == R_EXTEND ||
               parent(v, h.dir) == R_EXTEND))
        r = NK_E_DENIED;
    if (!r)
        r = good_name(f, name, len);
    if (!r && ziel)
        r = remove1(v, &z, 0);
    if (!r)
        r = unname(v, &h, &left);
    a = r ? 0 : attr(v, h.ref, A_STD, 0, &r);
    if (a) {
        a += rd16(a + 20);
        c = rd64(a);
        t = rd64(a + 8);
        fa = rd32(a + 32);
        r = load(v, h.ref);
        seq = rd16(f->rec + 16);
        if (f->rec[22] & 2)
            fa |= 0x10000000UL;
        if (!r)
            r = set_key(f, name, len);
        if (!r)
            r = make_entry(v, pid, h.ref, seq, t, fa);
        if (r > 0) {
            wr64(e + 24, c);
            r = add_name(v, h.ref);
        }
        if (!r)
            r = insert(v, pid);
    }
    if (!r) {
        f->hit[f->hturn++ % NHIT] = (struct hit){ pid, h.id, h.ref, name_hash(e + 80) };
        dir_time(dir);
        dir_time(dir2);
        vnode_changed(vn);              /* Groesse in den neuen Eintrag */
    }
    return leave(v, old, r);
}

static int ntfs_label(struct volume *v, const char *name)
{
    struct ntfs *f = NT(v);
    uint32_t n = strlen(name), i;
    uint8_t *a, d[24], old = enter(v);
    int r = ready(v, 0, 1);
    a = r ? 0 : attr(v, R_VOLUME, A_VOLNAME, 0, &r);
    if (r == NK_E_NOTFOUND) {
        memset(d, 0, sizeof d);
        wr32(d, A_VOLNAME);
        wr32(d + 4, 24);
        wr16(d + 10, 24);
        wr16(d + 20, 24);
        r = add_attr(v, R_VOLUME, d);
        a = r ? 0 : attr(v, R_VOLUME, A_VOLNAME, 0, &r);
    }
    if (a && (a[8] || r_need(a, 2 * n) > space(f)))
        r = NK_E_FULL;
    if (!r) {
        r_size(f, a, 2 * n);
        for (i = 0; i < n; i++)
            wr16(a + rd16(a + 20) + 2 * i, cp437_uni((uint8_t)name[i]));
        r = store(v);
    }
    if (!r) {
        memset(v->label, 0, sizeof v->label);
        memcpy(v->label, name, n < 11 ? n : 11);
    }
    return leave(v, old, r);
}
