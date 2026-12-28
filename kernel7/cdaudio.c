/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ton-CDs: Inhalt, Wiedergabe, Lade (NK_CD)
 *
 * Gespielt wird digital: ein Thread liest die Rahmen (READ CD) und gibt sie dem
 * Mischer, wie jedes Programm seinen Klang. So braucht es kein Kabel vom Laufwerk zur
 * Soundkarte, und es geht auch mit Karten ohne solchen Eingang (AC'97, HD Audio) und
 * an USB. Kann das Laufwerk READ CD nicht oder gibt es keine Karte, spielt es selbst
 * (PLAY AUDIO): dann kommt der Ton ueber das Kabel oder aus der Buchse vorn.
 * Die CD spielt weiter, wenn das Programm endet, das sie gestartet hat.
 *
 * Diese Datei gibt es nur mit CD-Laufwerk oder USB (kernel.ld, .cd). */
#include "proc.h"
#include "cd.h"

#define RUN     8u                      /* Rahmen je Befehl, 107 ms */

struct player {
    struct cdrom *c;
    struct kobj *snd;
    struct waitobj gone;                /* der Thread ist fertig */
    volatile uint8_t state, quit;
    uint32_t start, end;                /* Rahmen */
    uint32_t next;                      /* als naechster zu lesen */
    uint32_t at;                        /* Stelle nach dem Ende */
    struct nk_cdtoc toc;
    uint32_t page[CD_PAGES(RUN)];
};
static struct player *pl;               /* einer genuegt; ab dem ersten Mal */
static struct mutex lock = MUTEX_INIT(lock);    /* ein Aufruf zur Zeit; vor use */
static struct mutex use = MUTEX_INIT(use);      /* pl->snd, das der Thread schliesst */

/* --- Befehle -------------------------------------------------------------- */

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t rb32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void msf(uint8_t *p, uint32_t f)         /* Rahmen 0 = 00:02:00 */
{
    f += 150;
    p[0] = (uint8_t)(f / 4500);
    p[1] = (uint8_t)(f / 75 % 60);
    p[2] = (uint8_t)(f % 75);
}

static int err(int r)
{
    return r < 0 ? NK_E_IO : r ? NK_E_DENIED : 0;
}

int cd_frames(struct blkdev *b, uint32_t f, uint32_t n, const uint32_t *page)
{
    struct cdrom *c = (struct cdrom *)b;
    struct dmaseg s[CD_PAGES(RUN)];
    uint8_t cdb[12] = { 0xBE, 4 };      /* nur Ton */
    uint32_t len = n * CD_FRAME, i;

    be32(cdb + 2, f);
    cdb[8] = (uint8_t)n;
    cdb[9] = 0x10;                      /* nur die Nutzdaten */
    for (i = 0; len; i++) {
        s[i].phys = page[i];
        s[i].len = len < PAGE_SIZE ? len : PAGE_SIZE;
        len -= s[i].len;
    }
    return cd_cmd(c, cdb, s, i, 15000);
}

int cd_toc(struct blkdev *b, struct nk_cdtoc *t)
{
    static const uint8_t cdb[12] = { 0x43, 0, 0, 0, 0, 0, 0, 804 >> 8, 804 & 255 };
    uint32_t page = page_alloc(), n, i;
    struct dmaseg s = { page, 804 };
    const uint8_t *p = hal_p2v(page), *e;
    int r;

    if (page == NOPAGE)
        return NK_E_NOMEM;
    memset(hal_p2v(page), 0, 804);
    memset(t, 0, sizeof *t);
    r = err(cd_cmd((struct cdrom *)b, cdb, &s, 1, 15000));
    n = ((uint32_t)p[0] << 8 | p[1]) + 2;
    n = n < 804 ? n : 804;
    t->first = p[2];
    t->last = p[3];
    if (!r && (!t->first || t->last < t->first || t->last > 99))
        r = NK_E_FORMAT;
    for (i = 4; !r && i + 8 <= n; i += 8) {
        e = p + i;
        if (e[2] == 0xAA)
            t->end = rb32(e + 4);
        else if (e[2] >= t->first && e[2] <= t->last) {
            t->start[e[2] - t->first] = rb32(e + 4);
            t->data[e[2] - t->first] = e[1] >> 2 & 1;
        }
    }
    if (!r && !t->end)
        r = NK_E_FORMAT;
    page_free(page);
    return r;
}

/* --- Wiedergabe ----------------------------------------------------------- */

static void feeder(void *arg)
{
    struct player *p = arg;
    struct kobj *k;
    uint32_t n;
    unsigned bad = 0, i;
    int r = 0;

    while (!p->quit && p->next < p->end) {
        n = p->end - p->next < RUN ? p->end - p->next : RUN;
        r = cd_frames(&p->c->m.b, p->next, n, p->page);
        if (r) {
            /* Kratzer: Stille an seiner Stelle. Eine andere Spurart (CD-Extra), keine
             * CD mehr oder lauter Fehler: Schluss */
            if (r < 0 || CD_KEY(r) == 5 || CD_KEY(r) == 2 || CD_KEY(r) == 6 || ++bad > 20)
                break;
            for (i = 0; i < CD_PAGES(RUN); i++)
                memset(hal_p2v(p->page[i]), 0, PAGE_SIZE);
        } else
            bad = 0;
        p->next += n;
        snd_feed(p->snd, p->page, n * CD_FRAME, &p->quit);
    }
    if (!p->quit)
        snd_finish(p->snd, &p->quit);
    mutex_lock(&use);
    p->at = p->start + snd_heard(p->snd) / CD_FRAME;
    k = p->snd;
    p->snd = 0;
    mutex_unlock(&use);
    snd_close(k);
    for (i = 0; i < CD_PAGES(RUN); i++)
        page_free(p->page[i]);
    p->state = p->quit ? NKCD_IDLE : r && CD_KEY(r) != 5 ? NKCD_FAILED : NKCD_DONE;
    blk_hold(&p->c->m.b, -1);
    event_set(&p->gone);
}

static void stop(void)
{
    if (!pl)
        return;
    pl->quit = 1;
    mutex_lock(&use);
    if (pl->snd)
        snd_poke(pl->snd);
    mutex_unlock(&use);
    wait_one(&pl->gone, WAIT_FOREVER);
}

/* 0, NK_E_NOTFOUND = so geht es nicht, sonst ein Fehler */
static int digital(struct cdrom *c, uint32_t a, uint32_t b)
{
    struct thread *t;
    struct player *p = pl;
    unsigned i, n;
    int r;

    if (!snd_there)
        return NK_E_NOTFOUND;
    for (n = 0; n < CD_PAGES(RUN); n++)
        if ((p->page[n] = page_alloc()) == NOPAGE)
            break;
    r = n < CD_PAGES(RUN) ? NK_E_NOMEM : 0;
    if (!r) {                           /* kann das Laufwerk es? */
        r = cd_frames(&c->m.b, a, 1, p->page);
        if (r)
            r = r > 0 && CD_KEY(r) == 5 && CD_ASC(r) != 0x64 ? NK_E_NOTFOUND : NK_E_IO;
    }
    if (!r)
        p->snd = snd_open_cd(&r);
    if (!r) {
        p->c = c;
        p->start = p->next = p->at = a;
        p->end = b;
        p->quit = 0;
        p->state = NKCD_PLAYING;
        event_reset(&p->gone);
        blk_hold(&c->m.b, 1);
        t = thread_create(feeder, p, PRIO_HIGH, "CD");
        if (t) {
            thread_put(t);
            return 0;
        }
        blk_hold(&c->m.b, -1);
        snd_close(p->snd);
        p->snd = 0;
        p->state = NKCD_IDLE;
        event_set(&p->gone);
        r = NK_E_NOMEM;
    }
    for (i = 0; i < n; i++)
        page_free(p->page[i]);
    return r;
}

static int play(struct cdrom *c, uint32_t a, uint32_t b)
{
    uint8_t cdb[12] = { 0x47 };
    int r;

    stop();
    if (!pl) {
        pl = kmalloc(sizeof *pl);
        if (!pl)
            return NK_E_NOMEM;
        memset(pl, 0, sizeof *pl);
        event_init(&pl->gone, WO_MANUAL, 1);
    }
    pl->c = 0;
    r = cd_toc(&c->m.b, &pl->toc);
    if (r)
        return r;
    if (b > pl->toc.end)
        b = pl->toc.end;
    if (a >= b)
        return NK_E_ARG;
    r = digital(c, a, b);
    if (r != NK_E_NOTFOUND)
        return r;
    msf(cdb + 3, a);
    msf(cdb + 6, b);
    return err(cd_cmd(c, cdb, 0, 0, 15000));
}

static int state(struct cdrom *c, struct nk_cdstate *s)
{
    static const uint8_t cdb[12] = { 0x42, 0, 0x40, 1, 0, 0, 0, 0, 16 };
    uint8_t q[16];
    unsigned i;
    int r;

    memset(s, 0, sizeof *s);
    if (pl && pl->c == c) {
        const struct nk_cdtoc *t = &pl->toc;
        s->state = pl->state;
        s->flags = NKCD_DIGITAL;
        mutex_lock(&use);
        s->pos = pl->snd ? pl->start + snd_heard(pl->snd) / CD_FRAME : pl->at;
        mutex_unlock(&use);
        for (i = 0; i < (unsigned)(t->last - t->first) && t->start[i + 1] <= s->pos; i++)
            ;
        s->track = t->first + i;
        s->rel = s->pos - t->start[i];
        if (s->state == NKCD_PLAYING || s->state == NKCD_PAUSED)
            return 0;
        if (cd_media(&c->m.b) == NK_E_NOMEDIA)
            return NK_E_NOMEDIA;
        return 0;
    }
    if (cd_media(&c->m.b) == NK_E_NOMEDIA)
        return NK_E_NOMEDIA;
    r = cd_answer(c, cdb, q, 16);
    if (r < 0)
        return NK_E_IO;
    if (r)
        return 0;                       /* kennt es nicht: spielt also nicht */
    s->state = q[1] == 0x11 ? NKCD_PLAYING : q[1] == 0x12 ? NKCD_PAUSED :
               q[1] == 0x13 ? NKCD_DONE : q[1] == 0x14 ? NKCD_FAILED : NKCD_IDLE;
    s->track = q[6];
    s->pos = rb32(q + 8);
    s->rel = q[12] & 0x80 ? 0 : rb32(q + 12);
    return 0;
}

int32_t cd_ctl(struct volume *v, uint32_t op, uint32_t a, uint32_t b)
{
    struct cdrom *c = (struct cdrom *)v->dev;
    uint8_t cdb[12] = { 0 };
    int own, r = 0;                     /* wir spielen, nicht das Laufwerk */

    if (v->dev->kind != BK_CD)
        return NK_E_DENIED;
    if (op == NKCD_TOC || op == NKCD_PLAY) {
        r = cd_media(&c->m.b);
        if (r && r != NK_E_FORMAT)
            return r;
    }
    mutex_lock(&lock);
    own = pl && pl->c == c && (pl->state == NKCD_PLAYING || pl->state == NKCD_PAUSED);
    switch (op) {
    case NKCD_TOC: {
        struct nk_cdtoc t;
        r = cd_toc(&c->m.b, &t);
        if (!r)
            r = copy_out(a, &t, sizeof t);
        break;
    }
    case NKCD_STATE: {
        struct nk_cdstate s;
        r = state(c, &s);
        if (!r)
            r = copy_out(a, &s, sizeof s);
        break;
    }
    case NKCD_PLAY:
        r = play(c, a, b);
        break;
    case NKCD_PAUSE:
    case NKCD_RESUME:
        r = 0;
        if (own) {
            mutex_lock(&use);
            if (pl->snd) {
                snd_hold(pl->snd, op == NKCD_PAUSE);
                pl->state = op == NKCD_PAUSE ? NKCD_PAUSED : NKCD_PLAYING;
            }
            mutex_unlock(&use);
            break;
        }
        cdb[0] = 0x4B;
        cdb[8] = op == NKCD_RESUME;
        r = err(cd_cmd(c, cdb, 0, 0, 15000));
        break;
    case NKCD_STOP:
        r = 0;
        if (own)
            stop();
        else if (!pl || pl->c != c) {
            cdb[0] = 0x4E;
            r = cd_cmd(c, cdb, 0, 0, 15000);
            if (r > 0) {                /* manche halten nur an */
                cdb[0] = 0x4B;
                r = cd_cmd(c, cdb, 0, 0, 15000);
            }
            r = r < 0 ? NK_E_IO : 0;
        }
        if (pl && pl->c == c)
            pl->state = NKCD_IDLE;
        break;
    case NKCD_EJECT:
        mutex_lock(&v->lock);
        r = v->locked == VL_LOCKED || (!v->locked && vnode_open(v)) ? NK_E_BUSY : 0;
        mutex_unlock(&v->lock);
        if (r)
            break;
        if (own)
            stop();
        if (pl && pl->c == c)
            pl->c = 0;
        cdb[0] = 0x1E;                  /* Lade freigeben */
        cd_cmd(c, cdb, 0, 0, 5000);
        cdb[0] = 0x1B;
        cdb[4] = 2;
        r = err(cd_cmd(c, cdb, 0, 0, 15000));
        c->m.b.changed = 1;
        break;
    case NKCD_LOAD:
        cdb[0] = 0x1B;
        cdb[4] = 3;
        r = err(cd_cmd(c, cdb, 0, 0, 15000));
        break;
    default:
        r = NK_E_ARG;
    }
    mutex_unlock(&lock);
    return r;
}

/* --- Spuren als Dateien --------------------------------------------------- */

/* Eine CD, die mit einer Tonspur beginnt, zeigt sie als SpurNN.WAV wie ISO9660.IFS der
 * 6.x: kopieren und abspielen kann sie dann jedes Programm. fsnode.start = Rahmen. */
#define HDR     44u
#define TOC(v)  ((struct nk_cdtoc *)(v)->priv)

static int track(const struct volume *v, uint32_t i, struct fsnode *n, char *name)
{
    const struct nk_cdtoc *t = TOC(v);
    uint32_t nr = t->first + i, last = nr == t->last, e;

    if (nr > t->last)
        return NK_E_NOTFOUND;
    if (t->data[i])
        return 1;
    e = last ? t->end : t->start[i + 1];
    /* CD-Extra: vor der Datensitzung liegen Aus-, Ein- und Vorlauf (6750 + 4500 + 150
     * Rahmen), die sich nicht lesen lassen */
    if (!last && t->data[i + 1] && e - t->start[i] > 11400)
        e -= 11400;
    memset(n, 0, sizeof *n);
    n->id = nr;
    n->start = t->start[i];
    n->size = (e > n->start ? e - n->start : 0) * CD_FRAME + HDR;
    n->attr = NKA_READONLY;
    n->mtime = 315532800;               /* 01.01.1980: die CD nennt keins */
    if (name)
        ksnprintf(name, FS_NAME, "Spur%02u.WAV", (unsigned)nr);
    return 0;
}

static int cdda_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out, char *name)
{
    int r;
    while ((r = track(dir->vol, (*pos)++, out, name)) > 0)
        ;
    return r;
}

static int cdda_lookup(struct vnode *dir, const char *name, uint32_t len, struct fsnode *out)
{
    static const char f[] = "spur00.wav";
    uint32_t i, nr = 0;
    if (len != sizeof f - 1)
        return NK_E_NOTFOUND;
    for (i = 0; i < len; i++)
        if (f[i] == '0') {
            if ((uint8_t)(name[i] - '0') > 9)
                return NK_E_NOTFOUND;
            nr = nr * 10 + (uint32_t)(name[i] - '0');
        } else if ((name[i] | 0x20) != (f[i] | 0x20))
            return NK_E_NOTFOUND;
    if (nr < TOC(dir->vol)->first)
        return NK_E_NOTFOUND;
    return track(dir->vol, nr - TOC(dir->vol)->first, out, 0) ? NK_E_NOTFOUND : 0;
}

static int cdda_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    static const uint8_t head[HDR] = {
        'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0,
        1, 0, 2, 0, 0x44, 0xAC, 0, 0,   /* PCM, 2 Kanaele, 44100 Hz */
        0x10, 0xB1, 2, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a'
    };
    uint32_t page[CD_PAGES(RUN)], pos, stop, have = 0, base = 0, k, o, i, m = 0;
    int r = 0;

    if (vn->n.id == ID_META)
        return NK_E_IO;
    for (k = 0; k < n; k++)
        memset(pg[k], 0, PAGE_SIZE);
    while (m < CD_PAGES(RUN) && (page[m] = page_alloc()) != NOPAGE)
        m++;
    if (m < CD_PAGES(RUN))
        r = NK_E_NOMEM;
    pos = idx << PAGE_SHIFT;
    stop = pos + (n << PAGE_SHIFT);
    if (stop > vn->n.size || stop < pos)
        stop = vn->n.size;
    if (!r && pos < HDR) {
        uint8_t *d = pg[0];
        uint32_t v = vn->n.size - 8;
        memcpy(d, head, HDR);
        memcpy(d + 4, &v, 4);
        v -= HDR - 8;
        memcpy(d + 40, &v, 4);
        pos = HDR;
    }
    while (!r && pos < stop) {
        o = pos - HDR;                  /* Byte im Ton */
        if (o - base >= have) {
            uint32_t f = o / CD_FRAME, z = (stop - HDR + CD_FRAME - 1) / CD_FRAME - f;
            z = z < RUN ? z : RUN;
            r = cd_frames(vn->vol->dev, vn->n.start + f, z, page);
            if (r) {
                r = NK_E_IO;
                break;
            }
            base = f * CD_FRAME;
            have = z * CD_FRAME;
        }
        i = o - base;                   /* bis zum Ende einer der beiden Seiten */
        k = PAGE_SIZE - (i & (PAGE_SIZE - 1));
        k = k < have - i ? k : have - i;
        k = k < PAGE_SIZE - (pos & (PAGE_SIZE - 1)) ? k : PAGE_SIZE - (pos & (PAGE_SIZE - 1));
        k = k < stop - pos ? k : stop - pos;
        memcpy((char *)pg[(pos >> PAGE_SHIFT) - idx] + (pos & (PAGE_SIZE - 1)),
               (char *)hal_p2v(page[i >> PAGE_SHIFT]) + (i & (PAGE_SIZE - 1)), k);
        pos += k;
    }
    while (m)
        page_free(page[--m]);
    return r;
}

static uint32_t serial(const struct nk_cdtoc *t)
{
    uint32_t i, h = t->end;
    for (i = 0; i <= (uint32_t)(t->last - t->first); i++)
        h = h * 31 + t->start[i];
    return h;
}

static int cdda_ident(struct volume *v, void *page, uint32_t *s)
{
    int r = cd_toc(v->dev, page);
    if (!r)
        *s = serial(page);
    return r;
}

static void cdda_unmount(struct volume *v)
{
    kfree(v->priv);
    v->priv = 0;
    vnode_put(v->root);
    v->root = 0;
    v->fs = &iso_ops;
}

static int none(struct volume *v) { (void)v; return 0; }
static void clean(struct volume *v) { (void)v; }
static int no(struct volume *v) { (void)v; return NK_E_DENIED; }
static int nolabel(struct volume *v, const char *n) { (void)v, (void)n; return NK_E_DENIED; }
static int nospace(struct volume *v, uint32_t *f) { (void)v; *f = 0; return 0; }

static const struct fs_ops cdda_ops = {
    .name = "CDDA", .mount = cdda_mount, .unmount = cdda_unmount,
    .lookup = cdda_lookup, .readdir = cdda_readdir, .read = cdda_read,
    .prepare = no, .commit = none, .clean = clean,
    .space = nospace, .label = nolabel, .ident = cdda_ident,
};

int cdda_mount(struct volume *v)
{
    struct fsnode n = { .id = ID_ROOT, .attr = NKA_DIR | NKA_READONLY };
    struct nk_cdtoc *t = kmalloc(sizeof *t);
    int r = t ? cd_toc(v->dev, t) : NK_E_NOMEM;

    if (!r && t->data[0])
        r = NK_E_FORMAT;                /* Daten zuerst: ISO 9660 */
    if (!r && !(v->root = vnode_get(v, &n)))
        r = NK_E_NOMEM;
    if (r) {
        kfree(t);
        return r;
    }
    v->priv = t;
    v->fs = &cdda_ops;
    v->total_kb = t->end / 4 * 9 + t->end / 4 / 16 * 3;    /* 2352 / 1024 */
    v->serial = serial(t);
    memcpy(v->type, "CDDA", 5);
    memcpy(v->label, "AUDIO-CD", 9);
    return 0;
}
