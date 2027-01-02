/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufwerke, die ein Programm bedient (nkapi.h, "NK_FS_ATTACH")
 *
 * Wie jedes Dateisystem hinter struct fs_ops, also mit gemeinsamem Cache,
 * Vorauslesen und verzoegertem Schreiben; statt der Platte beantwortet ein
 * Programm in Ring 3 die Auftraege, einen nach dem anderen. Der Kernel weiss
 * nichts vom Netz.
 *
 * Den Inhalt kann auch jemand anders aendern. Deshalb gilt wie bei NFS: jedes
 * Oeffnen fragt nach, und stimmen Groesse oder "tag" nicht mehr, ist der Cache
 * dieser Datei hinfaellig; beim Schliessen ist alles geschrieben. Dazwischen
 * gelten Angaben FRESH Sekunden lang.
 *
 * Alles hier laeuft unter volume.lock, ausser ufs_get, ufs_put und ufs_close:
 * dort reicht u->m. Das Programm darf nie auf volume.lock warten. */
#include "proc.h"
#include "fs.h"
#include "lpt.h"

#define ANSWER  30000                   /* ms bis der Kernel aufgibt */
#define FRESH   2                       /* s */
#define NNODES  128                     /* gemerkte Namen, dann aufraeumen */
#define PATHS   2000                    /* beide Pfade zusammen */
#define RBUF    PAGE_SIZE               /* Verzeichnis je Auftrag */

struct unode {                          /* fsnode.id ist die Adresse */
    struct list all;                    /* vorn die am laengsten unbenutzten */
    struct unode *up;
    char *name;                         /* UTF-8, mit 0 am Ende */
    uint32_t len;
    uint32_t kids;
    uint32_t file;                      /* Nummer beim Programm, 0 = zu */
    uint8_t wr;                         /* file ist zum Schreiben offen */
    uint8_t lazy;                       /* manches erst angenommen (NKFO_LAZY) */
    uint8_t gone, stale;                /* geloescht; Cache stimmt nicht */
    int err;                            /* Schreibfehler, noch nicht gemeldet */
    uint32_t size, attr, mtime, tag;
    uint32_t seen;                      /* Alter der Angaben, Sekunden */
};

/* Zustand des einen Auftrags. LEFT: sein Rufer wurde beendet, LATE: er hat
 * aufgegeben; das Programm arbeitet noch daran */
enum { Q_IDLE, Q_POSTED, Q_BUSY, Q_DONE, Q_LEFT, Q_LATE };

struct ufs {
    struct kobj k;                      /* Handle des Programms; vorn */
    struct volume v;
    struct blkdev dev;
    struct list dead_link;
    uint8_t dead;
    uint8_t quit;
    uint32_t gone;                      /* seit wann aufgeraeumt (s) */

    struct mutex m;                     /* ab hier: der Auftrag */
    struct waitobj post, done;
    uint8_t state;
    uint32_t seq;
    struct nk_fsreq q;
    void *const *pg;                    /* READ, WRITE: Seiten und Anfang */
    uint32_t pg_off;

    struct list nodes;
    uint32_t nnodes;
    struct unode root;
    char *path;                         /* PATHS */
    char *rbuf;                         /* RBUF, bei Bedarf; Verzeichnis ... */
    uint32_t rpage;
    const struct unode *rdir;           /* ... von hier, */
    uint32_t rnext, roff, rlen;         /* naechster Eintrag und seine Stelle */

    struct nk_fsreg reg;

    struct lpt lpt;                     /* ist gar kein Laufwerk, sondern ein ... */
    uint8_t prn;                        /* ... Drucker: hiervon gilt nur, was der
                                         * Auftrag braucht */
    uint8_t wrote;
    uint32_t job;                       /* zaehlt, wie oft er geoeffnet wurde */
};
#define U(v) ((struct ufs *)(v)->priv)

/* gone: ufs_reap war da, nach GONE Sekunden wieder zu verwenden */
#define GONE    60
static struct list dead = LIST_INIT(dead), gone = LIST_INIT(gone);
static const struct fs_ops ufs_ops;

static uint32_t secs(void) { return (uint32_t)(hal_clock() / HAL_CLOCK_HZ); }
static uint32_t min(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* --- Auftraege ---------------------------------------------------------- */

/* u->q ist gefuellt (op, Felder). kill: Strg+C und KILL brechen das Warten ab */
static int ask(struct ufs *u, uint32_t op, int kill)
{
    struct waitobj *w = &u->done;
    uint64_t end = hal_clock() + (uint64_t)ANSWER * (HAL_CLOCK_HZ / 1000);
    int r = 0, k = 0;

    kill = kill && current->proc;
    mutex_lock(&u->m);
    for (;;) {
        uint64_t t = hal_clock();
        uint32_t ms = t < end ? (uint32_t)((end - t) / (HAL_CLOCK_HZ / 1000)) + 1 : 0;
        if (u->dead || u->state == Q_LATE) {
            r = NK_E_IO;
            break;
        }
        if (u->state == Q_DONE) {
            u->state = Q_IDLE;
            r = u->q.status > 0 ? NK_E_IO : u->q.status;
            break;
        }
        if (k || !ms) {
            r = NK_E_IO;
            if (u->state == Q_POSTED && k) {
                event_reset(&u->post);
                u->state = Q_IDLE;
            } else if (u->state != Q_LEFT || !k) {
                event_reset(&u->post);
                u->state = k ? Q_LEFT : Q_LATE;
                if (!k && u->prn)
                    kprintf("%s antwortet nicht.\n", u->reg.source);
                else if (!k)
                    kprintf("%c: %s antwortet nicht.\n", u->v.letter, u->reg.source);
            }
            break;
        }
        if (u->state == Q_IDLE) {
            u->q.op = op;
            u->q.seq = ++u->seq;
            u->state = Q_POSTED;
            event_set(&u->post);
        }
        event_reset(&u->done);
        mutex_unlock(&u->m);
        k = (kill ? wait_user(&w, 1, 0, ms) : wait_one(w, ms)) == WAIT_KILLED;
        mutex_lock(&u->m);
    }
    u->pg = 0;
    mutex_unlock(&u->m);
    return r;
}

/* Der Rufer von vorhin ist weg: das Programm ist wieder frei */
static void back(struct ufs *u)
{
    if (u->state == Q_LEFT || u->state == Q_LATE) {
        u->state = Q_IDLE;
        event_set(&u->done);
    }
}

/* Daten zwischen Programm und Seiten; out: zum Programm */
static int move(struct ufs *u, uint32_t buf, uint32_t len, int out)
{
    uint32_t at = u->pg_off, n;
    int r = 0;
    for (; !r && len; len -= n, buf += n, at += n) {
        char *p = (char *)u->pg[at >> PAGE_SHIFT] + (at & (PAGE_SIZE - 1));
        n = min(len, PAGE_SIZE - (at & (PAGE_SIZE - 1)));
        r = out ? copy_out(buf, p, n) : copy_in(p, buf, n);
    }
    return r;
}

int ufs_get(struct kobj *k, uint32_t rq, uint32_t buf, uint32_t ms)
{
    struct ufs *u = (struct ufs *)k;
    struct waitobj *w = &u->post;
    int r;

    mutex_lock(&u->m);
    back(u);
    mutex_unlock(&u->m);
    r = wait_user(&w, 1, 0, ms);
    if (r < 0)
        return r == WAIT_TIMEOUT ? NK_E_TIMEOUT : NK_E_INTR;
    mutex_lock(&u->m);
    if (u->state == Q_POSTED) {
        r = copy_out(rq, &u->q, sizeof u->q);
        if (!r)
            r = u->q.op == NKFS_WRITE ? move(u, buf, u->q.len, 1)
                : copy_out(buf, u->path, u->q.path_len + u->q.path2_len);
        if (!r) {
            u->state = Q_BUSY;
            if (!u->quit)
                event_reset(&u->post);
        }
    } else if (u->state == Q_BUSY)
        r = NK_E_BUSY;                  /* der vorige ist noch offen */
    else if (u->quit) {
        struct nk_fsreq q;
        memset(&q, 0, sizeof q);        /* NKFS_QUIT */
        r = copy_out(rq, &q, sizeof q);
    } else {                            /* der Rufer war schneller weg */
        event_reset(&u->post);
        r = NK_E_TIMEOUT;
    }
    mutex_unlock(&u->m);
    return r;
}

int ufs_put(struct kobj *k, uint32_t rq, uint32_t buf)
{
    struct ufs *u = (struct ufs *)k;
    struct nk_fsreq a;
    uint32_t max;
    int r = copy_in(&a, rq, sizeof a);

    if (r)
        return r;
    mutex_lock(&u->m);
    if (u->state != Q_BUSY || a.seq != u->q.seq) {
        back(u);
        r = NK_E_NOTFOUND;
    } else {
        max = u->q.len;
        if (!a.status && a.len > max)
            r = NK_E_ARG;
        else if (!a.status && u->q.op == NKFS_READ)
            r = move(u, buf, a.len, 0);
        else if (!a.status && u->q.op == NKFS_READDIR)
            r = copy_in(u->rbuf, buf, a.len);
        a.op = u->q.op;
        memcpy(&u->q, &a, sizeof a);
        if (r)
            u->q.status = NK_E_IO;
        u->state = Q_DONE;
        event_set(&u->done);
    }
    mutex_unlock(&u->m);
    return r;
}

/* --- Namen -------------------------------------------------------------- */

static struct unode *node(struct ufs *u, const struct vnode *vn)
{
    return vn->n.id == ID_ROOT ? &u->root : (struct unode *)vn->n.id;
}

static uint32_t node_id(const struct ufs *u, const struct unode *c)
{
    return c == &u->root ? ID_ROOT : (uint32_t)c;
}

static int same(const char *a, uint32_t an, const char *b, uint32_t bn)
{
    while (an && bn)
        if (uni_up(utf8_get(&a, &an)) != uni_up(utf8_get(&b, &bn)))
            return 0;
    return !an && !bn;
}

/* Pfad von c, dazu name, nach u->path ab at; Laenge oder NK_E_ARG */
static int32_t put_path(struct ufs *u, uint32_t at, const struct unode *c,
                        const char *name, uint32_t len)
{
    const struct unode *p;
    uint32_t n = name ? len + 1 : 0, e;
    for (p = c; p != &u->root; p = p->up)
        n += p->len + 1;
    n += !n;                            /* der Stamm: nur \ */
    if (n > PATHS - at)
        return NK_E_ARG;
    u->path[at] = '\\';
    e = at + n;
    if (name) {
        memcpy(u->path + (e -= len), name, len);
        u->path[--e] = '\\';
    }
    for (p = c; p != &u->root; p = p->up) {
        memcpy(u->path + (e -= p->len), p->name, p->len);
        u->path[--e] = '\\';
    }
    return (int32_t)n;
}

/* neuer Auftrag; mit c auch der Pfad */
static int prep(struct ufs *u, const struct unode *c, const char *name,
                uint32_t len)
{
    int32_t n = 0;
    if (u->dead)
        return NK_E_IO;
    /* wer noch am alten Auftrag arbeitet, hat davon eine Kopie; q.seq bleibt
     * bis ask() */
    memset((char *)&u->q + sizeof u->q.seq, 0, sizeof u->q - sizeof u->q.seq);
    if (c && (n = put_path(u, 0, c, name, len)) < 0)
        return n;
    u->q.path_len = (uint32_t)n;
    return 0;
}

static int bad_name(const char *s, uint32_t len)
{
    uint32_t i;
    if (len && s[0] == '.' && (len == 1 || (len == 2 && s[1] == '.')))
        return 1;
    for (i = 0; i < len; i++)
        if ((uint8_t)s[i] < ' ' || s[i] == '"' || s[i] == '*' || s[i] == ':' ||
            s[i] == '<' || s[i] == '>' || s[i] == '?' || s[i] == '|')
            return 1;
    return !len || len >= FS_NAME;
}

static struct unode *new_node(struct ufs *u, struct unode *up,
                              const char *name, uint32_t len)
{
    struct unode *c = kmalloc(sizeof *c);
    char *s = c ? kmalloc(len + 1) : 0;
    if (!s) {
        kfree(c);
        return 0;
    }
    memset(c, 0, sizeof *c);
    memcpy(s, name, len);
    s[len] = 0;
    c->name = s;
    c->len = len;
    c->up = up;
    up->kids++;
    list_add_tail(&u->nodes, &c->all);
    u->nnodes++;
    return c;
}

static void free_node(struct ufs *u, struct unode *c)
{
    if (u->rdir == c)
        u->rdir = 0;
    c->up->kids--;
    list_del(&c->all);
    u->nnodes--;
    kfree(c->name);
    kfree(c);
}

/* Es gibt ihn beim Programm nicht mehr */
static void lost(struct ufs *u, struct unode *c)
{
    struct vnode *vn = vnode_find(&u->v, node_id(u, c));
    if (c == &u->root)
        return;
    c->gone = 1;
    if (vn) {
        if (!vn->opens)
            vnode_kill(vn);
        else
            vnode_put(vn);
    }
}

/* Zu viele Namen gemerkt: die ohne Benutzer vergessen. Nur wo der Rufer keinen
 * hat, der nicht an einem vnode haengt. */
static void purge(struct ufs *u)
{
    struct list *l, *next;
    if (u->nnodes < NNODES)
        return;
    for (l = u->nodes.next; l != &u->nodes && u->nnodes > NNODES / 2; l = next) {
        struct unode *c = list_entry(l, struct unode, all);
        struct vnode *vn;
        next = l->next;
        if (c->kids || c->file || c->err)
            continue;
        vn = vnode_find(&u->v, (uint32_t)c);
        if (vn) {
            if (vn->refs == 1 && !vn->changed)
                cache_drop(vn, 0);
            vnode_put(vn);              /* mit ihm geht der vnode */
            vn = vnode_find(&u->v, (uint32_t)c);
            if (vn) {
                vnode_put(vn);
                continue;
            }
        }
        free_node(u, c);
    }
}

static struct unode *child(struct ufs *u, const struct unode *up,
                           const char *name, uint32_t len)
{
    struct list *l;
    for (l = u->nodes.next; l != &u->nodes; l = l->next) {
        struct unode *c = list_entry(l, struct unode, all);
        if (c->up == up && !c->gone && same(c->name, c->len, name, len)) {
            list_del(&c->all);
            list_add_tail(&u->nodes, &c->all);
            return c;
        }
    }
    return 0;
}

/* --- Angaben ------------------------------------------------------------ */

/* Die Antwort in u->q nennt Angaben zu c. own: die Aenderung kam von hier, der
 * Cache stimmt also. */
static void learn(struct ufs *u, struct unode *c, int own)
{
    const struct nk_fsreq *q = &u->q;
    uint32_t size = q->size_hi ? 0xFFFFFFFFUL : q->size_lo;
    struct vnode *vn = vnode_find(&u->v, node_id(u, c));
    int other = c->stale || (!own && q->tag != c->tag);

    if (vn) {
        /* was hier gerade geschrieben wird oder laeuft, gilt weiter */
        if (!vn->writers && !vn->execs && !vn->changed && !(q->attr & NKA_DIR)) {
            if (other || size != vn->n.size) {
                cache_drop(vn, 0);
                vn->ahead = 0;
            }
            c->stale = 0;
            vn->n.size = size;
            vn->n.mtime = q->mtime;
        } else
            c->stale = (uint8_t)other;
        vn->n.attr = (q->attr & ~(uint32_t)NKA_DIR) | (vn->n.attr & NKA_DIR);
        vnode_put(vn);
    } else
        c->stale = 0;
    c->size = q->attr & NKA_DIR ? 0 : size;
    c->attr = q->attr;
    c->mtime = q->mtime;
    c->tag = q->tag;
    c->seen = secs();
}

static void fill(const struct ufs *u, const struct unode *c, struct fsnode *n)
{
    memset(n, 0, sizeof *n);
    n->id = node_id(u, c);
    if (vnode_peek(&u->v, n->id, n))    /* dort steht das Neueste */
        return;
    n->size = c->size;
    n->attr = c->attr;
    n->mtime = c->mtime;
}

static int ufs_lookup(struct vnode *dir, const char *name, uint32_t len,
                      struct fsnode *out)
{
    struct ufs *u = U(dir->vol);
    struct unode *d = node(u, dir), *c;
    int r;

    if (u->dead)
        return NK_E_IO;
    if (bad_name(name, len))
        return NK_E_NOTFOUND;
    purge(u);
    c = child(u, d, name, len);
    if (!c || secs() - c->seen >= FRESH) {
        r = prep(u, d, name, len);
        if (!r)
            r = ask(u, NKFS_LOOKUP, 1);
        if (r) {
            if (c && r == NK_E_NOTFOUND)
                lost(u, c);
            return r;
        }
        if (c && (c->attr ^ u->q.attr) & NKA_DIR) {
            lost(u, c);
            c = 0;
        }
        if (!c && !(c = new_node(u, d, name, len)))
            return NK_E_NOMEM;
        learn(u, c, 0);
    }
    fill(u, c, out);
    return 0;
}

static int ufs_readdir(struct vnode *dir, uint32_t *pos, struct fsnode *out,
                       char *name)
{
    struct ufs *u = U(dir->vol);
    const struct unode *d = node(u, dir), *c;
    const struct nk_fsent *e;
    int r;

    if (u->dead)
        return NK_E_IO;
    if (!u->rbuf) {
        u->rpage = page_alloc();
        if (u->rpage == NOPAGE)
            return NK_E_NOMEM;
        u->rbuf = hal_p2v(u->rpage);
    }
    if (!*pos || u->rdir != d || u->rnext != *pos || u->roff >= u->rlen) {
        u->rdir = 0;
        r = prep(u, d, 0, 0);
        if (r)
            return r;
        u->q.pos_lo = *pos;
        u->q.len = min(RBUF, u->reg.max);
        r = ask(u, NKFS_READDIR, 1);
        if (r)
            return r;
        if (!u->q.len)
            return NK_E_NOTFOUND;
        u->rdir = d;
        u->rnext = *pos;
        u->roff = 0;
        u->rlen = u->q.len;
    }
    e = (const struct nk_fsent *)(u->rbuf + u->roff);
    if (u->rlen - u->roff < sizeof *e || e->next & 3 || !e->name_len ||
        e->name_len >= FS_NAME || e->next < sizeof *e + e->name_len ||
        e->next > u->rlen - u->roff) {
        u->rdir = 0;
        return NK_E_IO;
    }
    memcpy(name, e->name, e->name_len);
    name[e->name_len] = 0;
    memset(out, 0, sizeof *out);
    out->size = e->attr & NKA_DIR ? 0 : e->size_hi ? 0xFFFFFFFFUL : e->size_lo;
    out->attr = e->attr;
    out->mtime = e->mtime;
    /* was hier offen ist, waechst vielleicht gerade */
    if (vnode_open(&u->v) && (c = child(u, d, name, e->name_len)) != 0 && c->file)
        fill(u, c, out);
    u->roff += e->next;
    u->rnext = ++*pos;
    return 0;
}

/* --- Dateien ------------------------------------------------------------ */

/* Handle beim Programm schliessen. Ergebnis auch: Schreibfehler von vorhin */
static int shut(struct ufs *u, struct unode *c)
{
    int r = c->err;
    if (c->file) {
        int k = prep(u, 0, 0, 0);
        if (!k) {
            u->q.file = c->file;
            u->q.flags = c->wr && !c->gone ? NKFO_INFO : 0;
            k = ask(u, NKFS_CLOSE, 0);
        }
        if (!k && u->q.flags & NKFO_INFO)
            learn(u, c, 1);
        if (k)
            c->seen = secs() - FRESH;
        if (!r && c->wr)
            r = k;
        c->file = 0;
        c->wr = c->lazy = 0;
    }
    c->err = 0;
    if (r && !current->proc)            /* sonst erfaehrt es das Programm */
        kprintf("%c: Schreiben von %s gescheitert, die letzten Änderungen "
                "sind verloren.\n", u->v.letter, c->name);
    return r;
}

/* c beim Programm offen halten, notfalls neu */
static int need(struct ufs *u, struct unode *c, uint32_t how)
{
    uint32_t old = c->file, file;
    int r;

    if (old && (c->wr || !(how & NKFO_WRITE)))
        return 0;
    if (c->gone)
        return NK_E_NOTFOUND;
    r = prep(u, c, 0, 0);
    if (r)
        return r;
    u->q.flags = how;
    r = ask(u, NKFS_OPEN, how & NKFO_WRITE ? 0 : 1);
    if (!r && !u->q.file)
        r = NK_E_IO;
    if (r)
        return r;
    file = u->q.file;
    learn(u, c, 0);
    if (old)                            /* bisher nur zum Lesen */
        shut(u, c);
    c->file = file;
    c->wr = how & NKFO_WRITE;
    return 0;
}

static int ufs_open(struct vnode *vn, uint32_t flags)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    int r;

    if (vn->n.attr & NKA_DIR)
        return u->dead ? NK_E_IO : 0;
    if (!vn->opens && c->file && !c->wr)
        shut(u, c);
    r = need(u, c, (flags & NKF_WRITE ? NKFO_WRITE : 0) |
                   (flags & F_EXEC ? NKFO_NOWRITERS : 0));
    if (r == NK_E_NOTFOUND)
        lost(u, c);
    return r;
}

static int ufs_read(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    uint32_t at = idx << PAGE_SHIFT, done = 0, len = 0, i, o;
    int r = u->dead ? NK_E_IO : need(u, c, 0);

    if (at < vn->n.size)
        len = min(n << PAGE_SHIFT, vn->n.size - at);
    while (!r && done < len) {
        r = prep(u, 0, 0, 0);
        if (r)
            break;
        u->q.file = c->file;
        u->q.pos_lo = at + done;
        u->q.len = min(len - done, u->reg.max);
        u->pg = pg;
        u->pg_off = done;
        r = ask(u, NKFS_READ, 1);
        if (r || !u->q.len)             /* kuerzer geworden: Nullen */
            break;
        done += u->q.len;
    }
    for (i = done >> PAGE_SHIFT, o = done & (PAGE_SIZE - 1); !r && i < n; i++, o = 0)
        memset((char *)pg[i] + o, 0, PAGE_SIZE - o);
    return r;
}

static int ufs_prepare(struct volume *v) { return U(v)->dead ? NK_E_IO : 0; }

/* Ein Fehler trifft nur diese Datei: merken, bis jemand schliesst oder weiter
 * schreibt, der Rest des Laufwerks geht weiter */
static int ufs_write(struct vnode *vn, uint32_t idx, uint32_t n, void *const *pg)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    uint32_t at = idx << PAGE_SHIFT, done = 0, len = 0;
    int r = c->err;

    if (r)
        return 0;
    if (at < vn->n.size)
        len = min(n << PAGE_SHIFT, vn->n.size - at);
    r = need(u, c, NKFO_WRITE);
    while (!r && done < len) {
        r = prep(u, 0, 0, 0);
        if (r)
            break;
        u->q.file = c->file;
        u->q.pos_lo = at + done;
        u->q.len = min(len - done, u->reg.max);
        u->pg = pg;
        u->pg_off = done;
        r = ask(u, NKFS_WRITE, 0);
        if (!r && !u->q.len)
            r = NK_E_FULL;
        if (!r && u->q.flags & NKFO_LAZY)
            c->lazy = 1;
        done += r ? 0 : u->q.len;
    }
    if (r) {
        c->err = r;
        c->stale = 1;
        c->seen = secs() - FRESH;
    }
    return 0;
}

static int ufs_extend(struct vnode *vn, uint32_t size)
{
    (void)size;
    return node(U(vn->vol), vn)->err;
}

static int ufs_truncate(struct vnode *vn, uint32_t size)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    int r = c->err ? c->err : need(u, c, NKFO_WRITE);
    if (!r)
        r = prep(u, 0, 0, 0);
    if (!r) {
        u->q.file = c->file;
        u->q.size_lo = size;
        r = ask(u, NKFS_RESIZE, 0);
    }
    if (r) {
        c->err = r;                     /* die Seiten sind schon weg */
        c->stale = 1;
    }
    vn->n.size = size;
    return r;
}

static int ufs_create(struct vnode *dir, const char *name, uint32_t len,
                      uint32_t attr, struct fsnode *out)
{
    struct ufs *u = U(dir->vol);
    struct unode *d = node(u, dir), *c;
    int r;

    if (bad_name(name, len))
        return NK_E_ARG;
    c = new_node(u, d, name, len);
    if (!c)
        return NK_E_NOMEM;
    r = prep(u, d, name, len);
    if (!r) {
        u->q.attr = attr;
        r = ask(u, NKFS_CREATE, 0);
        if (!r && !(attr & NKA_DIR) && !u->q.file)
            r = NK_E_IO;
    }
    if (r) {
        free_node(u, c);
        return r;
    }
    c->file = attr & NKA_DIR ? 0 : u->q.file;
    c->wr = c->file != 0;
    c->attr = attr;
    c->mtime = now();
    c->seen = secs();
    c->stale = 1;                       /* tag kommt beim Schliessen */
    fill(u, c, out);
    return 0;
}

static int ufs_remove(struct vnode *dir, struct vnode *vn)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    int r;

    (void)dir;
    shut(u, c);
    r = prep(u, c, 0, 0);
    if (!r) {
        u->q.attr = vn->n.attr;
        r = ask(u, NKFS_REMOVE, 0);
    }
    if (!r || r == NK_E_NOTFOUND)
        c->gone = 1;
    return r;
}

static int ufs_commit(struct volume *v);

static int ufs_rename(struct vnode *dir, struct vnode *vn, struct vnode *dir2,
                      const char *name, uint32_t len, struct vnode *ziel)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn), *d2 = node(u, dir2);
    struct list *l;
    char *s;
    int32_t n;
    int r;

    (void)dir;
    if (bad_name(name, len))
        return NK_E_ARG;
    /* Offenes geht unter dem neuen Namen wieder auf */
    r = ufs_commit(vn->vol);
    for (l = u->nodes.next; !r && l != &u->nodes; l = l->next)
        r = shut(u, list_entry(l, struct unode, all));
    if (r)
        return r;
    s = kmalloc(len + 1);
    if (!s)
        return NK_E_NOMEM;
    r = prep(u, c, 0, 0);
    if (!r) {
        n = put_path(u, u->q.path_len, d2, name, len);
        if (n < 0)
            r = n;
        else {
            u->q.path2_len = (uint32_t)n;
            u->q.flags = ziel ? NKFO_REPLACE : 0;
            r = ask(u, NKFS_RENAME, 0);
        }
    }
    if (r) {
        kfree(s);
        return r;
    }
    if (ziel)
        node(u, ziel)->gone = 1;
    memcpy(s, name, len);
    s[len] = 0;
    kfree(c->name);
    c->name = s;
    c->len = len;
    c->up->kids--;
    c->up = d2;
    d2->kids++;
    u->rdir = 0;
    return 0;
}

static int ufs_setinfo(struct vnode *vn, uint32_t what, uint32_t attr, uint32_t mtime)
{
    struct ufs *u = U(vn->vol);
    struct unode *c = node(u, vn);
    int r = cache_flush(vn->vol);       /* Schreiben setzt die Zeit neu */

    if (!r)
        r = c->err ? c->err : prep(u, c, 0, 0);
    if (r)
        return r;
    u->q.file = c->wr ? c->file : 0;
    u->q.flags = what;
    u->q.attr = attr;
    u->q.mtime = mtime;
    r = ask(u, NKFS_SETINFO, 0);
    if (r)
        return r;
    vnode_same(vn);
    learn(u, c, 1);
    if (what & NKI_ATTR)                /* auch waehrend jemand schreibt */
        vn->n.attr = attr | (vn->n.attr & NKA_DIR);
    if (what & NKI_TIME)
        vn->n.mtime = mtime;
    return 0;
}

/* Was das Programm von c erst angenommen hat, soll beim Server sein */
static int settle(struct ufs *u, struct unode *c)
{
    int r;
    if (!c->lazy || c->err)
        return c->err;
    r = prep(u, 0, 0, 0);
    if (!r) {
        u->q.file = c->file;
        r = ask(u, NKFS_SYNC, 0);
    }
    c->lazy = 0;
    if (r) {
        c->err = r;
        c->stale = 1;
        c->seen = secs() - FRESH;
    }
    return r;
}

/* Schreiben, und was hier niemand mehr offen hat, auch dort schliessen */
static int ufs_commit(struct volume *v)
{
    struct ufs *u = U(v);
    struct list *l;
    int r;

    if (u->dead)
        return 0;
    r = cache_flush(v);
    if (r)
        return r;
    while (!list_empty(&v->changed))
        vnode_same(list_entry(v->changed.next, struct vnode, chg));
    for (l = u->nodes.next; l != &u->nodes; l = l->next) {
        struct unode *c = list_entry(l, struct unode, all);
        struct vnode *vn;
        uint32_t opens;
        int k;
        if (!c->file && !c->err)
            continue;
        vn = vnode_find(v, (uint32_t)c);
        opens = vn ? vn->opens : 0;
        if (vn)
            vnode_put(vn);
        k = opens ? settle(u, c) : shut(u, c);
        if (!r)
            r = k;
    }
    return r;
}

/* --- Laufwerk ----------------------------------------------------------- */

static int ufs_space(struct volume *v, uint32_t *free_kb)
{
    struct ufs *u = U(v);
    const struct nk_fsreq *q = &u->q;
    int r = prep(u, 0, 0, 0);
    if (!r)
        r = ask(u, NKFS_SPACE, 1);
    if (r)
        return r;
    *free_kb = q->pos_hi >> 10 ? ~0UL : q->pos_lo >> 10 | q->pos_hi << 22;
    v->total_kb = q->size_hi >> 10 ? ~0UL : q->size_lo >> 10 | q->size_hi << 22;
    return 0;
}

static int no_mount(struct volume *v) { (void)v; return NK_E_IO; }
static void nothing(struct volume *v) { (void)v; }
static int no_label(struct volume *v, const char *name)
{
    (void)v;
    (void)name;
    return NK_E_DENIED;
}
static int no_ident(struct volume *v, void *page, uint32_t *serial)
{
    (void)v;
    (void)page;
    (void)serial;
    return NK_E_IO;
}

static const struct fs_ops ufs_ops = {
    .name = "Programm", .mount = no_mount, .unmount = nothing,
    .lookup = ufs_lookup, .readdir = ufs_readdir, .read = ufs_read,
    .prepare = ufs_prepare, .write = ufs_write, .extend = ufs_extend,
    .truncate = ufs_truncate, .create = ufs_create, .remove = ufs_remove,
    .rename = ufs_rename, .commit = ufs_commit, .clean = nothing,
    .space = ufs_space, .label = no_label, .ident = no_ident,
    .open = ufs_open, .setinfo = ufs_setinfo,
};

static int dev_io(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg,
                  uint32_t sec)
{
    (void)b;
    (void)lba;
    (void)n;
    (void)pg;
    (void)sec;
    return NK_E_IO;
}
static int dev_flush(struct blkdev *b) { (void)b; return 0; }

/* Ein altes, auf das niemand mehr zeigt: Auftraege warten hoechstens 30 s,
 * offene Dateien haben noch einen vnode */
static struct ufs *ufs_alloc(void)
{
    uint32_t f = hal_irq_save();
    struct ufs *u;
    struct list *p;
    for (p = gone.next; p != &gone; p = p->next) {
        u = list_entry(p, struct ufs, dead_link);
        if (secs() - u->gone < GONE)
            break;
        cache_forget(&u->v);
        if (!vnode_left(&u->v)) {
            list_del(p);
            hal_irq_restore(f);
            return u;
        }
    }
    hal_irq_restore(f);
    return kmalloc(sizeof *u);
}

/* --- Drucker: NKFS_LPT ---------------------------------------------------- */

static int32_t prn_write(struct lpt *l, uint32_t buf, uint32_t len, int nowait)
{
    struct ufs *u = list_entry(l, struct ufs, lpt);
    void *page;
    uint32_t p = page_alloc(), done = 0, n;
    int32_t r = 0;

    if (p == NOPAGE)
        return NK_E_NOMEM;
    page = hal_p2v(p);
    mutex_lock(&l->lock);
    while (done < len && !r && !current->proc->dying) {
        n = min(len - done, PAGE_SIZE);
        r = copy_in(page, buf + done, n);
        if (!r && prep(u, 0, 0, 0))
            r = NK_E_NOTFOUND;
        if (r)
            break;
        if (!u->wrote)
            u->job++;
        u->wrote = 1;
        u->q.file = u->job;
        u->q.len = n;
        u->pg = &page;
        u->pg_off = 0;
        r = ask(u, NKFS_WRITE, 1);
        if (r || (!u->q.len && nowait))
            break;
        done += u->q.len;
        if (!u->q.len)
            thread_sleep(100);
    }
    mutex_unlock(&l->lock);
    page_free(p);
    return r && !done ? r : (int32_t)done;
}

/* Der Auftrag ist zu Ende. Ob er ankommt, erfaehrt der Rufer nicht mehr */
static void prn_close(struct lpt *l)
{
    struct ufs *u = list_entry(l, struct ufs, lpt);
    if (!u->wrote)
        return;
    u->wrote = 0;
    if (prep(u, 0, 0, 0))
        return;
    u->q.file = u->job;
    ask(u, NKFS_CLOSE, 0);
}

static void prn_free(struct lpt *l) { kfree(list_entry(l, struct ufs, lpt)); }

static const struct lpt_ops prn_ops = { prn_write, prn_close, prn_free };

static struct kobj *prn_attach(uint32_t n, const struct nk_fsreg *r, int32_t *err)
{
    struct ufs *u;
    *err = NK_E_ARG;
    if (n >= NLPT)
        return 0;
    *err = NK_E_NOMEM;
    u = kmalloc(sizeof *u);
    if (!u)
        return 0;
    memset(u, 0, sizeof *u);
    memcpy(&u->reg, r, sizeof *r);
    u->reg.source[sizeof r->source - 1] = 0;
    u->prn = 1;
    u->k.refs = 1;
    u->k.kind = KO_FS;
    u->k.wo = &u->post;
    mutex_init(&u->m);
    event_init(&u->post, WO_MANUAL, 0);
    event_init(&u->done, WO_AUTO, 0);
    u->lpt.ops = &prn_ops;
    if (lpt_add(&u->lpt, (int)n, 1) < 0) {
        *err = NK_E_EXISTS;
        kfree(u);
        return 0;
    }
    return &u->k;
}

int prn_ctl(uint32_t n, uint32_t what, struct nk_fsreg *r)
{
    uint32_t f = hal_irq_save();
    struct lpt *l = lpt_served(n);
    struct ufs *u = l ? list_entry(l, struct ufs, lpt) : 0;
    int e = 0;
    if (!u)
        e = NK_E_NOTFOUND;
    else if (what == NKFC_INFO)
        memcpy(r, &u->reg, sizeof *r);
    else if (l->open)
        e = NK_E_BUSY;
    else {
        u->quit = 1;
        event_set(&u->post);
    }
    hal_irq_restore(f);
    return e;
}

struct kobj *ufs_attach(uint32_t letter, const struct nk_fsreg *r, int32_t *err)
{
    static const struct fsnode root = { .id = ID_ROOT, .attr = NKA_DIR };
    struct ufs *u;
    struct volume *v;
    uint32_t i;

    if (letter & NKFS_LPT)
        return prn_attach(letter & ~NKFS_LPT, r, err);
    *err = NK_E_ARG;
    if (letter >= 26 || r->max < PAGE_SIZE || r->max > 65536 ||
        r->max & (PAGE_SIZE - 1))
        return 0;
    *err = NK_E_NOMEM;
    u = ufs_alloc();
    if (!u)
        return 0;
    memset(u, 0, sizeof *u);
    memcpy(&u->reg, r, sizeof *r);
    u->reg.fs[sizeof r->fs - 1] = 0;
    u->reg.label[sizeof r->label - 1] = 0;
    u->reg.source[sizeof r->source - 1] = 0;
    u->k.refs = 1;
    u->k.kind = KO_FS;
    u->k.wo = &u->post;
    mutex_init(&u->m);
    event_init(&u->post, WO_MANUAL, 0);
    event_init(&u->done, WO_AUTO, 0);
    list_init(&u->nodes);
    u->root.up = &u->root;
    u->dev.read = dev_io;
    u->dev.write = dev_io;
    u->dev.flush = dev_flush;
    u->dev.kind = BK_SERVED;
    v = &u->v;
    mutex_init(&v->lock);
    list_init(&v->dirty);
    list_init(&v->mdirty);
    list_init(&v->changed);
    v->dev = &u->dev;
    v->fs = &ufs_ops;
    v->priv = u;
    v->letter = (char)('A' + letter);
    memcpy(v->type, u->reg.fs, sizeof v->type);
    memcpy(v->label, u->reg.label, sizeof v->label);
    for (i = 0; u->reg.source[i]; i++)
        v->serial = v->serial * 33 + (uint8_t)u->reg.source[i];
    u->path = kmalloc(PATHS);
    v->root = u->path ? vnode_get(v, &root) : 0;
    if (v->root)
        *err = blk_attach(v);
    if (*err) {
        if (v->root)
            vnode_put(v->root);
        kfree(u->path);
        kfree(u);
        return 0;
    }
    return &u->k;
}

/* Das Programm ist weg. Hier darf nichts warten: aufraeumen tut ufs_reap. u
 * selbst bleibt (1 KB) fuer eine Weile: offene Dateien und Wartende zeigen noch
 * darauf. Ein spaeteres Laufwerk uebernimmt es (ufs_alloc). */
void ufs_close(struct kobj *k)
{
    struct ufs *u = (struct ufs *)k;
    uint32_t f;
    if (u->prn) {
        u->dead = 1;
        event_set(&u->done);
        lpt_drop(&u->lpt);
        return;
    }
    f = hal_irq_save();
    u->dead = 1;
    volumes[u->v.letter - 'A'] = 0;
    list_add_tail(&dead, &u->dead_link);
    event_set(&u->done);
    hal_irq_restore(f);
    vol_wake(&u->v);
}

void ufs_reap(void)
{
    for (;;) {
        uint32_t f = hal_irq_save();
        struct ufs *u = list_empty(&dead) ? 0 :
                        list_entry(dead.next, struct ufs, dead_link);
        struct volume *v;
        if (u)
            list_del(&u->dead_link);
        hal_irq_restore(f);
        if (!u)
            return;
        v = &u->v;
        mutex_lock(&v->lock);
        if (!list_empty(&v->dirty))
            cache_discard(v);
        while (!list_empty(&v->changed))
            vnode_same(list_entry(v->changed.next, struct vnode, chg));
        v->locked = VL_GONE;
        cache_forget(v);
        vnode_put(v->root);
        while (!list_empty(&u->nodes)) {
            struct unode *c = list_entry(u->nodes.next, struct unode, all);
            c->up = &u->root;           /* der Reihe nach, nicht als Baum */
            free_node(u, c);
        }
        if (u->rbuf)
            page_free(u->rpage);
        u->rbuf = 0;
        kfree(u->path);
        u->path = 0;
        u->gone = secs();
        mutex_unlock(&v->lock);
        f = hal_irq_save();
        list_add_tail(&gone, &u->dead_link);
        hal_irq_restore(f);
    }
}

int ufs_info(struct volume *v, struct nk_fsreg *r)
{
    if (v->dev->kind != BK_SERVED)
        return NK_E_NOTFOUND;
    memcpy(r, &U(v)->reg, sizeof *r);
    return 0;
}

int ufs_stop(struct volume *v)
{
    struct ufs *u = U(v);
    int r;
    if (v->dev->kind != BK_SERVED)
        return NK_E_NOTFOUND;
    r = vol_enter(v);
    if (r)
        return r;
    r = vnode_open(v) ? NK_E_BUSY : ufs_commit(v);
    if (r == NK_E_IO)                   /* er antwortet nicht mehr */
        r = 0;
    if (!r) {
        mutex_lock(&u->m);
        u->quit = 1;
        event_set(&u->post);
        mutex_unlock(&u->m);
    }
    mutex_unlock(&v->lock);
    return r;
}
