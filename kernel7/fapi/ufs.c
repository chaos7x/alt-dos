/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: FAPI_UFS der 6.x auf NK_FS_*
 *
 * Ein Dienst der 6.x (SMBCLI) bedient sein Laufwerk hier unveraendert: UFS_REG,
 * dann abwechselnd UFS_GET und UFS_PUT. Hier werden aus UTF-8 und Sekunden
 * CP437 und FAT-Zeiten. Ein Verzeichnis will der Kernel seitenweise, der Dienst
 * kennt nur einzelne Eintraege: UFS_GET reicht ihm n, n + 1, ..., bis die Seite
 * voll ist, ohne den Kernel zu fragen. UFS_LPT + n ist ein Drucker (LPR).
 *
 * Mehr als in der 6.x darf er antworten (fapi_abi.h, bei UFSOP_*): Groesse,
 * Zeit und eine Kennung des Inhalts. Fehlt das, gilt die Datei nach jedem
 * Oeffnen als unveraendert, solange die Groesse stimmt. "." und ".." soll er
 * nicht nennen. */
#include "lib.h"
#include "../../include/ifsmod.h"

static int32_t srv = -1;
static struct nk_fsreq q;               /* Auftrag des Kernels */
static struct {
    int on;
    char path[261];
    uint32_t len;
    uint8_t buf[4096];
} *dir;                                 /* gerade laufendes Verzeichnis */

static int32_t from_ifs(int s, uint32_t op)
{
    switch (s) {
    case IFS_ERR:
        return op == NKFS_READ || op == NKFS_WRITE || op == NKFS_CLOSE ||
               op == NKFS_RESIZE || op == NKFS_SPACE || op == NKFS_SYNC ? NK_E_IO : NK_E_NOTFOUND;
    case IFS_WP:
    case IFS_DENIED:
        return NK_E_DENIED;
    case IFS_FULL:
        return NK_E_FULL;
    case IFS_EXIST:
        return NK_E_EXISTS;
    case IFS_LOCKED:
    case IFS_INUSE:
        return NK_E_BUSY;
    }
    return NK_E_IO;
}

/* UTF-8 -> CP437; 0 = zu lang oder dort nicht darstellbar */
static int path437(char *d, const char *s, uint32_t n)
{
    unsigned i = 0;
    while (n) {
        uint8_t c = uni_cp437(utf8_get(&s, &n));
        if (!c || i >= 260)
            return 0;
        d[i++] = (char)c;
    }
    d[i] = 0;
    return 1;
}

static void finish(int32_t status, const void *buf)
{
    q.status = status;
    if (status < 0)
        q.len = 0;
    nk3(NK_FS_PUT, srv, &q, buf);
}

static void next_entry(struct fapi_ufsreq *r)
{
    memset(r, 0, sizeof *r);
    r->op = UFSOP_READDIR;
    memcpy(r->path, dir->path, sizeof r->path);
    r->n = (unsigned short)q.pos_lo;
}

/* q -> r; 0 = schon beantwortet */
static int translate(struct fapi_ufsreq *r, const char *buf)
{
    static const uint8_t ops[] = {
        [NKFS_QUIT] = UFSOP_QUIT, [NKFS_LOOKUP] = UFSOP_STAT,
        [NKFS_OPEN] = UFSOP_OPEN, [NKFS_CREATE] = UFSOP_CREATE,
        [NKFS_READ] = UFSOP_READ, [NKFS_WRITE] = UFSOP_WRITE,
        [NKFS_CLOSE] = UFSOP_CLOSE, [NKFS_READDIR] = UFSOP_READDIR,
        [NKFS_REMOVE] = UFSOP_REMOVE, [NKFS_RENAME] = UFSOP_MOVE,
        [NKFS_RESIZE] = UFSOP_TRUNC, [NKFS_SETINFO] = UFSOP_SETINFO,
        [NKFS_SPACE] = UFSOP_SPACE, [NKFS_SYNC] = UFSOP_SYNC,
    };
    unsigned t, i, k;

    memset(r, 0, sizeof *r);
    if (q.op >= sizeof ops) {
        finish(NK_E_NOCALL, 0);
        return 0;
    }
    r->op = ops[q.op];
    r->len = (unsigned short)q.len;
    r->h = q.file;
    r->pos = q.pos_lo;
    r->size = q.size_lo;
    r->attr = (unsigned short)q.attr;
    if (q.op == NKFS_WRITE)             /* im Puffer stehen Daten */
        return 1;
    if (!path437(r->path, buf, q.path_len) ||
        !path437(r->path2, buf + q.path_len, q.path2_len)) {
        finish(q.op == NKFS_CREATE || q.op == NKFS_RENAME ? NK_E_ARG
                                                          : NK_E_NOTFOUND, 0);
        return 0;
    }
    switch (q.op) {
    case NKFS_OPEN:
        r->mask = q.flags & NKFO_WRITE ? 2 : q.flags & NKFO_NOWRITERS ? 2 << 4 : 0;
        break;
    case NKFS_CREATE:
        r->mask = 2;
        if (q.attr & NKA_DIR)
            r->op = UFSOP_MKDIR;
        for (i = k = 0; r->path[i]; i++)
            if (r->path[i] == '\\')
                k = i + 1;
        memcpy(r->path2, r->path + k, i - k + 1);
        break;
    case NKFS_REMOVE:
        if (q.attr & NKA_DIR)
            r->op = UFSOP_RMDIR;
        break;
    case NKFS_RENAME:
        r->mask = q.flags & NKFO_REPLACE ? 1 : 0;
        break;
    case NKFS_SETINFO:
        r->mask = (q.flags & NKI_ATTR ? 1 : 0) | (q.flags & NKI_TIME ? 2 : 0);
        t = lib_fat(q.mtime);
        r->date = (unsigned short)(t >> 16);
        r->time = (unsigned short)t;
        break;
    case NKFS_READDIR:
        if (q.pos_lo > 0xFFFF) {
            q.len = 0;
            finish(0, 0);
            return 0;
        }
        if (!dir) {
            t = DosAllocMem(sizeof *dir);
            if (FAPI_FAILED(t)) {
                finish(NK_E_NOMEM, 0);
                return 0;
            }
            dir = (void *)t;
        }
        dir->on = 1;
        dir->len = 0;
        memcpy(dir->path, r->path, sizeof dir->path);
        next_entry(r);
        break;
    }
    return 1;
}

static unsigned get(struct fapi_ufsreq *r, char *buf, uint32_t ms)
{
    int32_t e;
    if (srv < 0)
        return FAPI_ERR_HANDLE;
    if (dir && dir->on) {
        next_entry(r);
        return 0;
    }
    do {
        e = nk4(NK_FS_GET, srv, &q, buf, ms);
        if (e == NK_E_TIMEOUT && ms != NK_FOREVER) {
            r->op = UFSOP_IDLE;
            return 0;
        }
        if (e && e != NK_E_TIMEOUT)
            return lib_err(e);
    } while (e || !translate(r, buf));
    return 0;
}

/* ein Eintrag; 1 = es passt noch einer in die Seite */
static int entry(const struct fapi_ufsreq *r, const struct ifs_dirent *d)
{
    struct nk_fsent *e = (struct nk_fsent *)(dir->buf + dir->len);
    uint32_t max = q.len < sizeof dir->buf ? q.len : sizeof dir->buf;

    if (r->status || !r->len)
        return 0;
    e->size_lo = d->size;
    e->size_hi = d->size == 0xFFFFFFFFUL;       /* groesser, wie viel ist unbekannt */
    e->attr = d->attr;
    e->mtime = d->date ? lib_unix(d->date, d->time) : 0;
    e->name_len = lib_utf8(e->name, 768, d->name);
    e->next = (sizeof *e + e->name_len + 3) & ~3UL;
    dir->len += e->next;
    q.pos_lo++;
    return dir->len + sizeof *e + 768 <= max;
}

static unsigned put(const struct fapi_ufsreq *r, const void *buf)
{
    int32_t s = 0;
    if (srv < 0)
        return FAPI_ERR_HANDLE;
    if (dir && dir->on) {
        if (entry(r, buf))
            return 0;
        dir->on = 0;
        q.len = dir->len;
        finish(!dir->len && r->status < IFS_ERR ? from_ifs(r->status, q.op) : 0,
               dir->buf);
        return 0;
    }
    if (r->status)
        s = from_ifs(r->status, q.op);
    q.file = r->h;
    q.len = q.op == NKFS_READ || q.op == NKFS_WRITE ? r->len : 0;
    if (q.op == NKFS_WRITE)
        q.flags = r->mask == UFS_LAZY ? NKFO_LAZY : 0;
    if (q.op == NKFS_SPACE) {
        q.pos_lo = r->size << 10;
        q.pos_hi = r->size >> 22;
        q.size_lo = r->h << 10;
        q.size_hi = r->h >> 22;
    } else if (q.op != NKFS_WRITE && q.op != NKFS_READ) {
        q.size_lo = r->size;
        q.size_hi = r->size == 0xFFFFFFFFUL;
        q.attr = r->attr;
        q.mtime = r->date ? lib_unix(r->date, r->time) : 0;
        q.tag = r->pos;
    }
    q.status = s;
    if (s)
        q.len = 0;
    return lib_err(nk3(NK_FS_PUT, srv, &q, buf));
}

/* Laufwerk bzw. UFS_LPT + n, wie es der Kernel nennt; 0 = gibt es nicht */
static uint32_t where(unsigned d)
{
    return d < 26 ? 'A' + d : d >= UFS_LPT && d < UFS_LPT + 3 ? NKFS_LPT + d - UFS_LPT : 0;
}

static unsigned reg(const struct fapi_ufsreg *g)
{
    struct nk_fsreg r;
    const char *p, *b;
    unsigned i;

    if (!where(g->drive) || srv >= 0)
        return FAPI_ERR_ARG;
    memset(&r, 0, sizeof r);
    memcpy(r.fs, "SMB", 4);
    lib_utf8(r.source, sizeof r.source, g->name);
    for (p = b = g->name; *p; p++)
        if (*p == '\\')
            b = p + 1;
    for (i = 0; i < 11 && b[i]; i++)
        r.label[i] = lib_up(b[i]);
    r.max = UFS_DATA;
    srv = nk2(NK_FS_ATTACH, where(g->drive), &r);
    return srv < 0 ? lib_err(srv) : 0;
}

static unsigned info(unsigned drive, struct fapi_ufsreg *g)
{
    struct nk_fsreg r;
    int32_t e = where(drive) ? nk3(NK_FS_CTL, where(drive), NKFC_INFO, &r)
                             : NK_E_NOTFOUND;
    if (e)
        return lib_err(e);
    memset(g, 0, sizeof *g);
    g->drive = (unsigned short)drive;
    lib_cp437(g->name, sizeof g->name, r.source, lib_len(r.source));
    return 0;
}

unsigned DosUfs(unsigned fn, unsigned a, unsigned b)
{
    struct fapi_ufsreq *r = (struct fapi_ufsreq *)a;
    switch (fn) {
    case UFS_REG:
        return reg((const struct fapi_ufsreg *)a);
    case UFS_GET:
        return get(r, (char *)b, NK_FOREVER);
    case UFS_GETT:
        return get(r, (char *)b, r->n * 1000UL);
    case UFS_PUT:
        return put(r, (const void *)b);
    case UFS_DEL:
        return where(a) ? lib_err(nk3(NK_FS_CTL, where(a), NKFC_STOP, 0))
                        : FAPI_ERR_NODRIVE;
    case UFS_INFO:
        return info(a, (struct fapi_ufsreg *)b);
    }
    return FAPI_ERROR;
}
