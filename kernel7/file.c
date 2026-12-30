/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pfade, Schreiben in Dateien, verzoegertes Sichern
 *
 * Geschriebenes liegt zuerst im Cache. Der Schreib-Thread bringt es nach
 * kurzer Zeit auf die Platte; wird es zu viel (cache_limit), schreibt der
 * Rufer selbst. Hat ein Laufwerk Ruhe, gilt es wieder als sauber abgemeldet:
 * Ausschalten ist dann ohne Pruefung moeglich. */
#include "proc.h"
#include "fs.h"

#define DELAY  1500                     /* ms bis zum Schreiben */
#define QUIET  3000                     /* ms bis "sauber" */

static struct waitobj wake = { .type = WO_AUTO, .waiters = { &wake.waiters, &wake.waiters } };
static volatile uint8_t rebooting;
static uint8_t halt_only;
static uint32_t boot_time;              /* Uhrzeit beim Start der Zaehlung */

uint32_t now(void)
{
    return boot_time + (uint32_t)(hal_clock() / HAL_CLOCK_HZ);
}

void set_time(uint32_t t)
{
    hal_rtc_set(t);
    boot_time = t - (uint32_t)(hal_clock() / HAL_CLOCK_HZ);
}

static struct volume *path_vol(const char *path, uint32_t len, int *r);

/* --- ganze Laufwerke ---------------------------------------------------- */

/* Wechselmedium: 0, wenn weiter gilt, was v weiss, oder v auf VL_FREE steht */
static int media(struct volume *v)
{
    struct blkdev *b = v->dev;
    uint32_t page, ser;
    int r = b->media(b), offen;

    if (r || !b->changed)
        return r;
    offen = !v->locked && vnode_open(v);
    if (offen || (!v->locked && !(list_empty(&v->dirty) && list_empty(&v->mdirty)))) {
        /* Offenes und Ungeschriebenes gehoert zum alten: ist es das wieder,
         * geht es weiter, als waere nichts gewesen */
        page = page_alloc();
        if (page == NOPAGE)
            return NK_E_NOMEM;
        b->changed = 0;
        r = b->sectors != v->sectors || v->fs->ident(v, hal_p2v(page), &ser) ||
            ser != v->serial;
        page_free(page);
        if (!r)
            return 0;
        if (offen) {
            b->changed = 1;
            return NK_E_BUSY;
        }
        cache_discard(v);
    }
    b->changed = 0;
    if (!v->locked) {
        v->fs->unmount(v);
        v->locked = VL_FREE;
    }
    v->failed = v->badrun = 0;
    v->lost = v->told = 0;
    v->sectors = (uint32_t)b->sectors;
    v->spt = b->spt;
    v->heads = b->heads;
    return 0;
}

/* Sperrt v und haengt es wieder ein, wenn es zuletzt jemand fuer sich hatte.
 * file_close kann das nicht selbst: dort darf nichts warten. */
int vol_enter(struct volume *v)
{
    int r = 0;
    mutex_lock(&v->lock);
    if (v->locked == VL_LOCKED)
        r = NK_E_BUSY;
    else if (v->locked == VL_GONE)
        r = NK_E_NOTFOUND;
    else if (v->dev->media)
        r = media(v);
    if (!r && v->locked) {
        cache_forget(v);
        *v->type = *v->label = 0;
        v->serial = 0;
        v->dirty_mount = v->badrun = 0;
        v->lost = v->told = 0;          /* CHKDSK oder FORMAT war dran */
        r = fs_mount(v);
        if (!r)
            v->locked = 0;
    }
    if (r)
        mutex_unlock(&v->lock);
    return r;
}

/* Alles gesichert, alles aus dem Cache vergessen, was sich aendern kann */
static int lock_out(struct volume *v)
{
    int r = v->failed ? NK_E_IO : v->dev->ro ? NK_E_DENIED :
            vnode_open(v) ? NK_E_BUSY : v->fs->commit(v);
    if (r)
        return r;
    v->fs->clean(v);
    if (v->failed)
        return NK_E_IO;
    v->fs->unmount(v);
    v->fs = &fat_ops;                   /* fuer die blossen Sektoren, wie in fs_mount */
    v->locked = VL_FREE;
    if (cache_forget(v))                /* liest noch jemand */
        return NK_E_BUSY;
    v->locked = VL_LOCKED;
    v->dev->quiet++;                    /* CHKDSK zeigt selbst, was es nicht lesen kann */
    return 0;
}

/* Die Partition gibt es nicht mehr. Der Rufer hat geprueft, dass nichts offen
 * ist; ein Fehler heisst: nichts geschehen. */
int vol_remove(struct volume *v)
{
    int r;
    if (!v->locked) {
        r = v->failed ? 0 : v->fs->commit(v);
        if (r)
            return r;
        v->fs->clean(v);
        v->fs->unmount(v);
    }
    v->locked = VL_GONE;
    cache_forget(v);
    vnode_put(v->meta);
    v->meta = 0;
    return 0;
}

int vol_open(const char *path, uint32_t len, uint32_t flags,
             struct vnode **out)
{
    int r;
    struct volume *v;

    if (len && *path == '#')
        return blk_open(path, len, flags, out);
    v = len == 2 ? path_vol(path, len, &r) : 0;
    if (!v)
        return len == 2 ? r : NK_E_ARG;
    r = vol_enter(v);
    if (!r && !v->meta) {               /* Sektoren gibt es dort nicht */
        mutex_unlock(&v->lock);
        return NK_E_DENIED;
    }
    if (r == NK_E_FORMAT) {             /* gerade dann braucht man es */
        mutex_lock(&v->lock);
        r = v->locked == VL_LOCKED ? NK_E_BUSY :
            v->locked == VL_GONE ? NK_E_NOTFOUND :
            flags & NKF_WRITE && v->dev->ro ? NK_E_DENIED : 0;
        if (!r && flags & NKF_WRITE) {
            v->locked = VL_LOCKED;
            v->dev->quiet++;
        }
        if (r)
            mutex_unlock(&v->lock);
    } else if (!r) {
        r = flags & NKF_WRITE ? lock_out(v) : v->fs->commit(v);
        if (r)
            mutex_unlock(&v->lock);
    }
    if (r)
        return r;
    file_use(v->meta, flags);
    *out = v->meta;
    mutex_unlock(&v->lock);
    return 0;
}

/* am Cache vorbei: höchstens bis zum Ende des Sektors */
#define MIN_SEC(n, o) ((n) < 512 - ((o) & 511) ? (n) : 512 - ((o) & 511))
static int read_sectors(struct volume *v, uint32_t buf, uint32_t n,
                        uint32_t sec, uint32_t off)
{
    uint32_t page = page_alloc();
    void *pg = hal_p2v(page);
    int r;
    if (page == NOPAGE)
        return NK_E_NOMEM;
    r = v->dev->read(v->dev, v->start + sec, 1, &pg, 0);
    if (!r)
        r = copy_out(buf, (char *)pg + off, n);
    page_free(page);
    return r;
}

/* --- ganze Platten --- */

/* Laufwerke unter [sec, sec + n) sperren; 0 oder NK_E_BUSY, dann ist keins
 * gesperrt. held fasst eins je Sektor. */
_Static_assert(PAGE_SIZE / 512 == 8, "held");
static int claim(const struct blkdev *b, uint64_t sec, uint32_t n,
                 struct volume **held, uint32_t *nheld)
{
    uint32_t i;
    int r = 0;
    *nheld = 0;
    for (i = 0; !r && i < 26; i++) {
        struct volume *v = volumes[i];
        if (!v || v->dev != b || sec >= v->start + v->sectors ||
            v->start >= sec + n)
            continue;
        if (*nheld == PAGE_SIZE / 512) {        /* Partitionen ueberlappen */
            r = NK_E_BUSY;
            break;
        }
        mutex_lock(&v->lock);
        held[(*nheld)++] = v;
        if (v->locked == VL_FREE)
            cache_forget(v);
        else if (v->locked != VL_GONE)
            r = NK_E_BUSY;
    }
    while (r && *nheld)
        mutex_unlock(&held[--*nheld]->lock);
    return r;
}

static int32_t disk_io(struct volume *d, uint32_t buf, uint32_t len,
                       uint64_t pos, int write)
{
    struct blkdev *b = d->dev;
    uint64_t end = b->sectors << 9;
    uint32_t done = 0, page;
    int r = 0;

    if ((pos | len) & 511 || pos > end || (write && len > end - pos))
        return NK_E_ARG;
    if (len > end - pos)
        len = (uint32_t)(end - pos);
    page = page_alloc();
    if (page == NOPAGE)
        return NK_E_NOMEM;
    while (!r && done < len && !current->proc->dying) {
        struct volume *held[8];
        uint32_t n = len - done < PAGE_SIZE ? len - done : PAGE_SIZE, k;
        uint64_t sec = (pos + done) >> 9;
        void *pg = hal_p2v(page);
        if (write) {
            r = copy_in(pg, buf + done, n);
            if (!r)
                r = claim(b, sec, n >> 9, held, &k);
            if (!r) {
                r = b->write(b, sec, n >> 9, &pg, 0);
                while (k)
                    mutex_unlock(&held[--k]->lock);
            }
        } else {
            r = b->read(b, sec, n >> 9, &pg, 0);
            if (!r)
                r = copy_out(buf + done, pg, n);
        }
        done += r ? 0 : n;
    }
    page_free(page);
    return done ? (int32_t)done : r;
}

int32_t vol_read(struct volume *v, uint32_t buf, uint32_t len, uint64_t pos)
{
    uint64_t end = (uint64_t)v->sectors << 9;
    uint32_t done = 0;
    int r = 0;

    if (!v->fs)
        return disk_io(v, buf, len, pos, 0);
    if (pos >= end)
        return 0;
    if (len > end - pos)
        len = (uint32_t)(end - pos);
    while (done < len && !current->proc->dying) {
        struct cpage *p;
        uint32_t o = (uint32_t)(pos + done) & (PAGE_SIZE - 1), n = PAGE_SIZE - o, k;
        if (n > len - done)
            n = len - done;
        mutex_lock(&v->lock);           /* nicht neben put_meta einlesen */
        r = cache_sector(v, (uint32_t)((pos + done) >> 9), &p);
        mutex_unlock(&v->lock);
        if (!r)                         /* bis zum naechsten defekten Sektor */
            for (k = o >> 9; k <= (o + n - 1) >> 9; k++)
                if (p->bad >> k & 1)
                    n = (k << 9) - o;
        if (r == NK_E_IO && v->dev->kind != BK_DISK && v->dev->kind != BK_FLOPPY)
            r = read_sectors(v, buf + done, n = MIN_SEC(n, o),
                             (uint32_t)((pos + done) >> 9), o & 511);
        else if (!r) {
            r = copy_out(buf + done, (char *)hal_p2v(p->phys) + o, n);
            cache_put(p);
        }
        if (r)
            break;
        done += n;
    }
    return done ? (int32_t)done : r;
}

/* Sofort auf die Platte; der Cache bekommt dasselbe */
int32_t vol_write(struct volume *v, uint32_t buf, uint32_t len, uint64_t pos)
{
    uint64_t end = (uint64_t)v->sectors << 9;
    uint32_t done = 0, page;
    int r = 0;

    if (!v->fs)
        return disk_io(v, buf, len, pos, 1);
    if ((pos | len) & 511 || pos > end || len > end - pos)
        return NK_E_ARG;
    page = page_alloc();
    if (page == NOPAGE)
        return NK_E_NOMEM;
    while (!r && done < len && !current->proc->dying) {
        struct cpage *p;
        uint32_t o = (uint32_t)(pos + done) & (PAGE_SIZE - 1), n = PAGE_SIZE - o;
        uint32_t idx = (uint32_t)((pos + done) >> PAGE_SHIFT);
        if (n > len - done)
            n = len - done;
        r = copy_in(hal_p2v(page), buf + done, n);
        if (r)
            break;
        mutex_lock(&v->lock);
        /* ganze Seiten nicht erst lesen: dort kann ein Sektor defekt sein */
        r = n == PAGE_SIZE ? cache_zero(v->meta, idx, &p)
                           : cache_get(v->meta, idx, &p);
        if (r == NK_E_IO) {             /* daneben ist einer defekt */
            void *pg = hal_p2v(page);
            r = v->dev->write(v->dev, v->start + (idx << 3) + (o >> 9), n >> 9,
                              &pg, 0);
            for (o >>= 9; !r && o < (((uint32_t)(pos + done) & (PAGE_SIZE - 1)) + n) >> 9; o++)
                cache_patch(v, (idx << 3) + o, (char *)pg + (o << 9) - ((uint32_t)(pos + done) & (PAGE_SIZE - 1)));
        } else if (!r) {
            void *pg = hal_p2v(p->phys);
            memcpy((char *)pg + o, hal_p2v(page), n);
            r = v->dev->write(v->dev, v->start + (idx << 3) + (o >> 9), n >> 9,
                              &pg, o >> 9);
            if (!r && n == PAGE_SIZE)
                p->bad = 0;
            cache_put(p);
        }
        mutex_unlock(&v->lock);
        done += r ? 0 : n;
    }
    page_free(page);
    return done ? (int32_t)done : r;
}

/* --- Pfade -------------------------------------------------------------- */

static int is_sep(char c) { return c == '\\' || c == '/'; }

struct path {
    struct volume *v;                   /* gesperrt */
    struct vnode *dir;                  /* Verzeichnis des letzten Namens */
    const char *name;
    uint32_t len;                       /* 0: das Stammverzeichnis */
};

static struct volume *path_vol(const char *path, uint32_t len, int *r)
{
    uint32_t i = 0;
    if (len < 2 || path[1] != ':' || (len > 2 && !is_sep(path[2]))) {
        *r = NK_E_ARG;
        return 0;
    }
    i = (uint32_t)((path[0] | 0x20) - 'a');
    *r = NK_E_NOTFOUND;
    return i < 26 ? volumes[i] : 0;
}

/* Bis zum letzten Namen; v ist gesperrt. nie: darf nicht auf dem Weg liegen */
static int walk(struct volume *v, const char *path, uint32_t len,
                struct path *p, const struct vnode *nie)
{
    struct vnode *vn = v->root;
    struct fsnode n;
    uint32_t i = 2;
    int r = 0;

    memset(p, 0, sizeof *p);
    p->v = v;
    vnode_ref(vn);
    while (len > 2 && is_sep(path[len - 1]))
        len--;
    for (;;) {
        while (i < len && is_sep(path[i]))
            i++;
        p->name = path + i;
        while (i < len && !is_sep(path[i]))
            i++;
        p->len = (uint32_t)(path + i - p->name);
        if (i >= len)
            break;
        r = v->fs->lookup(vn, p->name, p->len, &n);
        if (!r && !(n.attr & NKA_DIR))
            r = NK_E_NOTFOUND;
        vnode_put(vn);
        vn = 0;
        if (!r && !(vn = vnode_get(v, &n)))
            r = NK_E_NOMEM;
        if (!r && vn == nie) {
            vnode_put(vn);
            r = NK_E_ARG;
        }
        if (r)
            return r;
    }
    p->dir = vn;
    return 0;
}

static int find(const struct path *p, struct vnode **out)
{
    struct fsnode n;
    int r;
    *out = 0;
    if (!p->len) {
        *out = p->dir;
        vnode_ref(p->dir);
        return 0;
    }
    r = p->v->fs->lookup(p->dir, p->name, p->len, &n);
    if (!r && !(*out = vnode_get(p->v, &n)))
        r = NK_E_NOMEM;
    return r;
}

/* --- Oeffnen und Schliessen --------------------------------------------- */

static uint32_t *user(struct vnode *vn, uint32_t flags)
{
    return flags & F_EXEC ? &vn->execs : flags & NKF_WRITE ? &vn->writers : 0;
}

void file_use(struct vnode *vn, uint32_t flags)
{
    uint32_t f = hal_irq_save(), *u = user(vn, flags);
    vn->opens++;
    if (u)
        ++*u;
    vnode_ref(vn);
    hal_irq_restore(f);
}

void file_close(struct vnode *vn, uint32_t flags)
{
    uint32_t f = hal_irq_save(), *u = user(vn, flags);
    vn->opens--;
    if (u)
        --*u;
    if (vn->n.id == ID_META && flags & NKF_WRITE &&
        vn->vol->locked == VL_LOCKED) {
        vn->vol->locked = VL_FREE;
        vn->vol->dev->quiet--;
    }
    if (vn->vol->dev->kind == BK_SERVED)
        vol_wake(vn->vol);              /* dort auch schliessen */
    vnode_put(vn);
    hal_irq_restore(f);
}

static int shorten(struct vnode *vn, uint32_t size);

/* gibt es sie: passt der Wunsch dazu? */
static int allowed(struct vnode *vn, uint32_t flags)
{
    uint32_t dir = vn->n.attr & NKA_DIR;
    if ((flags & (NKF_CREATE | NKF_EXCL)) == (NKF_CREATE | NKF_EXCL) ||
        (flags & NKF_DIR && !dir))
        return NK_E_EXISTS;
    if (flags & NKF_WRITE && (dir || vn->n.attr & NKA_READONLY))
        return NK_E_DENIED;
    /* ein laufendes Programm aendert niemand, und umgekehrt */
    if ((flags & NKF_WRITE && vn->execs) || (flags & F_EXEC && vn->writers))
        return NK_E_BUSY;
    if (flags & NKF_ALONE && !dir && (flags & NKF_WRITE ? vn->opens : vn->writers))
        return NK_E_BUSY;
    return 0;
}

int path_open(const char *path, uint32_t len, uint32_t flags,
              struct vnode **out)
{
    struct path p;
    struct vnode *vn = 0;
    struct fsnode n;
    int r;
    struct volume *v = path_vol(path, len, &r);

    if (!v)
        return r;
    r = vol_enter(v);
    if (r)
        return r;
    if (flags & (NKF_WRITE | NKF_TRUNC) && (v->dev->ro || v->ro))
        r = NK_E_DENIED;
    else
        r = walk(v, path, len, &p, 0);
    if (!r) {
        r = find(&p, &vn);
        if (!r)
            r = allowed(vn, flags);
        else if (r == NK_E_NOTFOUND && flags & NKF_CREATE) {
            r = v->fs->prepare(v);
            if (!r)
                r = v->fs->create(p.dir, p.name, p.len,
                                  flags & NKF_DIR ? NKA_DIR : NKA_ARCHIVE, &n);
            if (!r && !(vn = vnode_get(v, &n)))
                r = NK_E_NOMEM;
        }
        if (!r && v->fs->open)
            r = v->fs->open(vn, flags);
        if (!r && flags & NKF_TRUNC && vn->n.size) {
            r = v->fs->prepare(v);
            if (!r)
                r = shorten(vn, 0);
        }
        if (!r) {
            file_use(vn, flags);
            *out = vn;
        }
        if (vn)
            vnode_put(vn);
        vnode_put(p.dir);
    }
    mutex_unlock(&v->lock);
    return r;
}

/* --- Loeschen und Umbenennen -------------------------------------------- */

static int free_to_go(const struct vnode *vn)
{
    return vn->n.id == ID_ROOT || vn->n.attr & NKA_READONLY ? NK_E_DENIED :
           vn->opens ? NK_E_BUSY : 0;
}

int path_remove(const char *path, uint32_t len)
{
    struct path p;
    struct vnode *vn;
    int r;
    struct volume *v = path_vol(path, len, &r);

    if (!v)
        return r;
    r = vol_enter(v);
    if (r)
        return r;
    r = walk(v, path, len, &p, 0);
    if (!r) {
        r = find(&p, &vn);
        if (!r) {
            r = free_to_go(vn);
            if (!r)
                r = v->fs->prepare(v);
            if (!r)
                r = v->fs->remove(p.dir, vn);
            if (r)
                vnode_put(vn);
            else
                vnode_kill(vn);
        }
        vnode_put(p.dir);
    }
    mutex_unlock(&v->lock);
    return r ? r : vol_settle(v);
}

int path_rename(const char *a, uint32_t alen, const char *b, uint32_t blen,
                int replace)
{
    struct path p, q;
    struct vnode *vn = 0, *ziel = 0;
    int r;
    struct volume *v = path_vol(a, alen, &r), *w;

    if (!v || !(w = path_vol(b, blen, &r)))
        return r;
    if (v != w)
        return NK_E_VOLUME;
    r = vol_enter(v);
    if (r)
        return r;
    r = walk(v, a, alen, &p, 0);
    if (r)
        goto raus;
    q.dir = 0;
    r = find(&p, &vn);
    if (!r && vn->n.id == ID_ROOT)
        r = NK_E_DENIED;
    if (!r)
        r = walk(v, b, blen, &q, vn);   /* nicht in sich selbst */
    if (!r) {
        r = find(&q, &ziel);
        if (r == NK_E_NOTFOUND)
            r = 0;
        else if (!r && ziel == vn) {    /* nur anders geschrieben */
            vnode_put(ziel);
            ziel = 0;
        } else if (!r)
            r = !replace || (ziel->n.attr | vn->n.attr) & NKA_DIR
                ? NK_E_EXISTS : free_to_go(ziel);
    }
    if (!r)
        r = v->fs->prepare(v);
    if (!r)
        r = v->fs->rename(p.dir, vn, q.dir, q.name, q.len, ziel);
    if (ziel && !r)
        vnode_kill(ziel);
    else if (ziel)
        vnode_put(ziel);
    if (vn)
        vnode_put(vn);
    if (q.dir)
        vnode_put(q.dir);
    vnode_put(p.dir);
raus:
    mutex_unlock(&v->lock);
    return r ? r : vol_settle(v);
}

/* --- Inhalt aendern ----------------------------------------------------- */

static void touched(struct vnode *vn)
{
    vn->n.mtime = now();
    vn->n.attr |= NKA_ARCHIVE;
    vnode_changed(vn);
}

/* Zu viel wartet: selbst schreiben, statt den Speicher zu fuellen */
static int throttle(struct volume *v)
{
    int r = 0;
    if (cache_ndirty() < cache_limit())
        return 0;
    mutex_lock(&v->lock);
    if (!list_empty(&v->dirty) || !list_empty(&v->mdirty))
        r = v->fs->commit(v);
    mutex_unlock(&v->lock);
    return r;
}

/* Datei bis size mit Nullen verlaengern */
static int zeros(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    int r = 0;

    while (!r && vn->n.size < size) {
        uint32_t at = vn->n.size, to = (at | (PAGE_SIZE - 1)) + 1;
        struct cpage *p;
        r = throttle(v);
        if (r)
            break;
        if (to > size || !to)
            to = size;
        mutex_lock(&v->lock);
        if (vn->n.size == at) {
            struct cpage *alt = 0;
            r = v->fs->prepare(v);
            if (!r && at & (PAGE_SIZE - 1))     /* siehe file_write */
                r = cache_get(vn, at >> PAGE_SHIFT, &alt);
            if (!r)
                r = v->fs->extend(vn, to);
            p = alt;
            if (!r && !p)
                r = cache_zero(vn, at >> PAGE_SHIFT, &p);
            if (r && alt)
                cache_put(alt);
            if (!r) {
                vn->n.size = to;        /* dahinter waren schon Nullen */
                touched(vn);
                cache_dirty(p, 255);
                cache_put(p);
            }
        }
        mutex_unlock(&v->lock);
    }
    return r;
}

static int shorten(struct vnode *vn, uint32_t size)     /* gesperrt */
{
    uint32_t o = size & (PAGE_SIZE - 1);
    struct cpage *p;
    int r;

    if (o) {                            /* hinter dem Ende stehen Nullen */
        r = cache_get(vn, size >> PAGE_SHIFT, &p);
        if (r)
            return r;
        memset((char *)hal_p2v(p->phys) + o, 0, PAGE_SIZE - o);
        cache_dirty(p, 255);
        cache_put(p);
    }
    cache_drop(vn, (size >> PAGE_SHIFT) + (o != 0));
    r = vn->vol->fs->truncate(vn, size);
    if (!r)
        touched(vn);
    return r;
}

int file_resize(struct vnode *vn, uint32_t size)
{
    struct volume *v = vn->vol;
    int r = 0;

    mutex_lock(&v->lock);
    if (size < vn->n.size) {
        r = v->fs->prepare(v);
        if (!r)
            r = shorten(vn, size);
    }
    mutex_unlock(&v->lock);
    return r ? r : zeros(vn, size);
}

int32_t file_write(struct vnode *vn, uint32_t buf, uint32_t len,
                   uint32_t *pos, int append)
{
    struct volume *v = vn->vol;
    uint32_t done = 0;
    int r = 0;

    if (!len)
        return 0;
    if (!append && *pos > vn->n.size)
        r = zeros(vn, *pos);
    while (!r && done < len && !current->proc->dying) {
        struct cpage *p = 0;
        uint32_t at, o, n, old, c;

        r = throttle(v);
        /* Ganze Seiten ersetzt es, ohne sie zu lesen. Dafuer muss vorher
         * feststehen, dass das Programm sie wirklich hat. */
        n = len - done < PAGE_SIZE ? len - done : PAGE_SIZE;
        if (!r)
            r = copy_in(&c, buf + done, 1);
        if (!r)
            r = copy_in(&c, buf + done + n - 1, 1);
        if (r)
            break;
        mutex_lock(&v->lock);
        old = vn->n.size;
        at = append ? old : *pos;
        o = at & (PAGE_SIZE - 1);
        n = PAGE_SIZE - o;
        if (n > len - done)
            n = len - done;
        if (n > 0xFFFFFFFFUL - at)      /* 4 GB - 1 fasst FAT */
            n = 0xFFFFFFFFUL - at;
        r = !n || at > old ? NK_E_FULL : v->fs->prepare(v);
        /* Was von der Seite stehen bleibt, zuerst lesen: in Luecken belegt fill gleich
         * Bloecke, und in denen steht noch Altes */
        if (!r && (o || (at < old && n < PAGE_SIZE)))
            r = cache_get(vn, at >> PAGE_SHIFT, &p);
        if (!r && at < old && v->fs->fill)
            r = v->fs->fill(vn, at, at + n < old ? at + n : old);
        if (!r && at + n > old)
            r = v->fs->extend(vn, at + n);
        if (!r && !p)
            r = cache_zero(vn, at >> PAGE_SHIFT, &p);
        if (!r) {
            if (at + n > old)
                vn->n.size = at + n;
            touched(vn);
            /* schon jetzt: neue Seiten duerfen nicht als das stehen bleiben,
             * was vorher auf der Platte lag */
            cache_dirty(p, 255);
        } else if (p)
            cache_put(p);
        mutex_unlock(&v->lock);
        if (r)
            break;
        /* ohne Sperre, das Programm kann selbst erst gelesen werden */
        r = copy_in((char *)hal_p2v(p->phys) + o, buf + done, n);
        cache_dirty(p, 255);
        cache_put(p);
        if (r) {
            mutex_lock(&v->lock);       /* nichts anhaengen, was nie kam */
            if (vn->n.size == at + n && at + n > old)
                shorten(vn, old);
            mutex_unlock(&v->lock);
            break;
        }
        done += n;
        *pos = at + n;
    }
    return done ? (int32_t)done : r;
}

/* --- Sichern ------------------------------------------------------------ */

int vol_sync(struct volume *v)
{
    uint32_t i;
    int r = 0, k;
    if (v && !v->fs)
        return v->dev->flush(v->dev);
    for (i = 0; i < 26; i++) {
        struct volume *w = volumes[i];
        if (w && (!v || v == w)) {
            mutex_lock(&w->lock);
            k = w->locked ? w->dev->flush(w->dev) : w->fs->commit(w);
            if (w->lost != w->told) {   /* auch, was der Schreib-Thread verlor */
                w->told = w->lost;
                if (!k)
                    k = NK_E_IO;
            }
            mutex_unlock(&w->lock);
            if (!r)
                r = k;
        }
    }
    return r;
}

/* Disketten und Sticks nimmt jemand heraus, sobald die Lampe ausgeht: nach dem Schliessen,
 * Loeschen und Umbenennen gleich schreiben, nicht erst nach DELAY. Im Netz
 * wollen andere Rechner die Datei haben, und nur so erfaehrt das Programm, dass
 * das Schreiben gescheitert ist. */
int vol_settle(struct volume *v)
{
    return v->fs && (v->dev->kind == BK_FLOPPY || v->dev->kind == BK_SERVED ||
                     v->dev->release) && v->busy ? vol_sync(v) : 0;
}

void vol_wake(struct volume *v)
{
    v->busy = 1;
    event_set(&wake);
}

static void writer(void *arg)
{
    uint32_t i, open = 0;
    (void)arg;
    for (;;) {
        /* open: Laufwerke, die noch als benutzt gekennzeichnet sind */
        int r = rebooting ? 0 : wait_one(&wake, open ? QUIET : WAIT_FOREVER);
        if (rebooting) {
            vol_sync(0);
            r = WAIT_TIMEOUT;
        } else if (r != WAIT_TIMEOUT)
            thread_sleep(DELAY);
        if (r != WAIT_TIMEOUT)          /* wer danach kommt, weckt neu */
            event_reset(&wake);
        for (i = 0; i < 26; i++) {
            struct volume *v = volumes[i];
            if (!v)
                continue;
            if (r == WAIT_TIMEOUT) {
                mutex_lock(&v->lock);
                if (!v->locked && (!v->busy || rebooting))
                    v->fs->clean(v);
                mutex_unlock(&v->lock);
            } else if (v->busy) {
                /* Daten stueckweise, damit Leser dazwischen drankommen */
                uint32_t f, n, mehr = 1;
                for (n = 0; mehr && n < 100; n++) {
                    mutex_lock(&v->lock);
                    mehr = (uint32_t)cache_flush_some(v);
                    mutex_unlock(&v->lock);
                }
                mutex_lock(&v->lock);
                if (!v->locked && v->fs->commit(v) == NK_E_NOMEM)
                    event_set(&wake);
                f = hal_irq_save();
                if (list_empty(&v->dirty) && list_empty(&v->mdirty))
                    v->busy = 0;
                hal_irq_restore(f);
                mutex_unlock(&v->lock);
            }
        }
        ufs_reap();
        open = r != WAIT_TIMEOUT;
        if (rebooting && r == WAIT_TIMEOUT) {
            if (blk_bye)
                blk_bye();
            if (!halt_only)
                hal_reboot();
            hal_poweroff();             /* kehrt nur zurueck, wenn der */
            cons_gfx_end();
            kprintf("\nAlles gesichert. Der Rechner kann jetzt ausgeschaltet "
                    "werden.\n");       /* Rechner es nicht kann */
            for (;;)                    /* Strg+Alt+Entf geht noch */
                thread_sleep(WAIT_FOREVER);
        }
    }
}

void file_init(void)
{
    struct thread *t;
    boot_time = hal_rtc_time() - (uint32_t)(hal_clock() / HAL_CLOCK_HZ);
    t = thread_create(writer, 0, PRIO_NORMAL, "Schreiben");
    if (!t)
        panic("Kein Speicher für den Schreib-Thread");
    thread_put(t);
}

/* Beim zweiten Mal sofort: falls das Schreiben haengt */
void file_shutdown(int how)
{
    if (how == NKD_HALT && rebooting)
        return;
    halt_only = how == NKD_HALT;
    if (rebooting || !boot_time)
        hal_reboot();
    rebooting = 1;
    event_set(&wake);
}
