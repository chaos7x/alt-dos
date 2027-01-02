/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Dateien, Verzeichnisse, Laufwerke */
#include "lib.h"
#include "handle.h"

static uint8_t kind[64];                /* NKH_* + 1 je Handle, 0 = fragen */
/* ganze Laufwerke: die Stelle fuehrt die Bibliothek */
static struct { unsigned h; int lba; uint64_t pos; } drv[4];

static unsigned kind_of(unsigned h)
{
    struct nk_fileinfo i;
    int32_t r;
    if (h < sizeof kind && kind[h])
        return kind[h] - 1u;
    r = nk2(NK_FILEINFO, h, &i);
    if (r < 0)
        return lib_err(r);
    if (h < sizeof kind)
        kind[h] = (uint8_t)(i.kind + 1);
    return i.kind;
}
unsigned lib_made(int32_t h, unsigned k)
{
    if (h >= 0 && (uint32_t)h < sizeof kind)
        kind[h] = (uint8_t)(k + 1);
    return lib_err(h);
}

/* --- Pfade -------------------------------------------------------------- */

static int is_sep(char c) { return c == '\\' || c == '/'; }

/* d: "C:\\DIR\\NAME" in CP437, FAPI_PATHLEN; 0 = gut */
static unsigned full(char *d, const char *s)
{
    unsigned disk = lib_disk, n = 3;

    if (*s && s[1] == ':') {
        disk = (unsigned)(lib_up(*s) - 'A');
        if (disk > 25)
            return FAPI_ERR_NODRIVE;
        s += 2;
    }
    d[0] = (char)('A' + disk);
    d[1] = ':';
    d[2] = '\\';
    if (!is_sep(*s)) {
        n += lib_len(lib_cur[disk]);
        memcpy(d + 3, lib_cur[disk], n - 3);
    }
    while (*s) {
        const char *from;
        while (is_sep(*s))
            s++;
        for (from = s; *s && !is_sep(*s); s++)
            ;
        if (s == from || (s - from == 1 && *from == '.'))
            continue;
        if (s - from == 2 && from[0] == '.' && from[1] == '.') {
            while (n > 3 && d[--n] != '\\')
                ;
            continue;
        }
        if (n + (unsigned)(s - from) + 2 > FAPI_PATHLEN)
            return FAPI_ERR(206);       /* FILENAME_EXCED_RANGE */
        if (n > 3)
            d[n++] = '\\';
        memcpy(d + n, from, (size_t)(s - from));
        n += (unsigned)(s - from);
    }
    d[n] = 0;
    return 0;
}

char *lib_path(const char *name, int nr, unsigned *len)
{
    static char p[2][NK_PATHMAX];
    char t[FAPI_PATHLEN];
    *len = *name ? full(t, name) : FAPI_ERR_NOFILE;
    if (*len)
        return 0;
    *len = lib_utf8(p[nr], NK_PATHMAX, t);      /* passt immer */
    return p[nr];
}

/* CON und NUL sind in jedem Verzeichnis und mit jeder Endung das Geraet */
static int device(const char *name)
{
    const char *b = name;
    char t[4];
    unsigned i;
    for (; *name; name++)
        if (is_sep(*name) || *name == ':')
            b = name + 1;
    for (i = 0; i < 3 && b[i]; i++)
        t[i] = lib_up(b[i]);
    if (i < 3 || (b[3] && b[3] != '.' && b[3] != ':'))
        return -1;
    if (t[0] == 'N' && t[1] == 'U' && t[2] == 'L')
        return NKO_NULL;
    return t[0] == 'C' && t[1] == 'O' && t[2] == 'N' ? NKO_CONSOLE : -1;
}

/* Bei Pfaden heisst FORMAT: das Laufwerk hat kein Dateisystem */
static unsigned file_err(int32_t r)
{
    return r == NK_E_FORMAT ? FAPI_ERR_NOFS : lib_err(r);
}

static unsigned open(const char *name, uint32_t fl)
{
    struct nk_fileinfo i;
    unsigned n;
    int dev = device(name);
    char *p;
    int32_t h;

    if (lib_com_open && (lib_com_open(name, &n) || lib_npipe_open(name, &n)))
        return n;
    if (dev >= 0)
        return lib_made(nk2(NK_CREATE, dev, 0),
                    dev == NKO_NULL ? NKH_NULL : NKH_CONSOLE);
    p = lib_path(name, 0, &n);
    if (!p)
        return n;
    h = nk3(NK_OPEN, p, n, fl | NKF_ALONE);
    if (h < 0)
        return file_err(h);
    if (!(fl & NKF_WRITE)) {
        nk2(NK_FILEINFO, h, &i);
        if (i.attr & NKA_DIR) {
            nk1(NK_CLOSE, h);
            h = NK_E_DENIED;
        }
    }
    return lib_made(h, NKH_FILE);
}

unsigned DosOpen(const char *n)   { return open(n, 0); }
unsigned DosOpenRW(const char *n) { return open(n, NKF_WRITE); }
unsigned DosCreate(const char *n)
{
    return open(n, NKF_WRITE | NKF_CREATE | NKF_TRUNC);
}
unsigned DosAppend(const char *n)
{
    unsigned long end = 0xFFFFFFFF;     /* DosSeek nimmt hoechstens das Ende */
    unsigned h = open(n, NKF_WRITE | NKF_CREATE);
    if (!FAPI_FAILED(h))                /* ohne NKF_APPEND: DosSeek gilt danach wie in der 6.x */
        DosSeek(h, &end);
    return h;
}

/* Schreibfehler: der naechste, der sichert, erfaehrt es */
static unsigned wr_err(int32_t r) { return r == NK_E_IO ? FAPI_ERR_WRITE : lib_err(r); }

unsigned DosClose(unsigned h)
{
    unsigned i;
    for (i = 0; i < 4; i++)
        if (h && drv[i].h == h)
            drv[i].h = 0;
    if (lib_dev_close)
        lib_dev_close(h);
    if (h < sizeof kind)
        kind[h] = 0;
    return wr_err(nk1(NK_CLOSE, h));
}

/* Eine Zeile von der Tastatur, wie DOS mit CR LF; Rest beim naechsten Mal */
static unsigned read_line(char *buf, unsigned n)
{
    static char b[132];
    static uint8_t at, len;
    unsigned k;

    if (at == len) {
        at = len = 0;
        for (;;) {
            char c = (char)(k = KbdCharIn());
            if (!k)
                return 0;               /* Strg+C */
            if (c == 26 && !len) {
                VioWrtTTY("^Z\r\n", 4);
                return 0;
            }
            if (c == 13)
                break;
            if (c == 8 && len) {
                len--;
                VioWrtTTY("\b \b", 3);
            } else if (((uint8_t)c >= 32 || c == 9 || c == 26) && len < 128) {
                b[len++] = c;
                VioWrtTTY(&c, 1);
            }
        }
        b[len++] = 13;
        b[len++] = 10;
        VioWrtTTY("\n", 1);
    }
    for (k = 0; k < n && at < len; k++)
        buf[k] = b[at++];
    return k;
}

/* --- ganze Laufwerke --- */

static unsigned drive_io(unsigned nr, unsigned h, const void *buf, unsigned n)
{
    unsigned i;
    int32_t r;
    for (i = 0; i < 4 && (drv[i].h != h || !h); i++)
        ;
    if (i == 4)
        return FAPI_ERR_HANDLE;
    r = nk5(nr, h, NK_U(buf), n, (uint32_t)drv[i].pos,
            (uint32_t)(drv[i].pos >> 32));
    if (r > 0)
        drv[i].pos += (uint32_t)r;
    return lib_err(r);
}

/* "X:" oder "#0" */
static unsigned open_raw(char a, char b, unsigned mode)
{
    char p[2] = { a, b };
    unsigned i;
    int32_t h;
    for (i = 0; i < 4 && drv[i].h; i++)
        ;
    if (i == 4)
        return FAPI_ERR(4);             /* TOO_MANY_OPEN_FILES */
    lib_find_end();
    h = nk3(NK_OPEN, p, 2, NKF_VOLUME | (mode & (DRV_OPEN_LOCK | DRV_OPEN_TABLE) ? NKF_WRITE : 0));
    if (h < 0)
        return h == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE :
               h == NK_E_DENIED ? FAPI_ERR_WP : lib_err(h);
    drv[i].h = (unsigned)h;             /* nie 0: das ist die Eingabe */
    drv[i].lba = (mode & DRV_OPEN_LBA) != 0;
    drv[i].pos = 0;
    return lib_made(h, NKH_VOLUME);
}

unsigned DosOpenDrive(unsigned d, unsigned mode)
{
    if (d > 25)
        return FAPI_ERR_NODRIVE;
    if (mode & ~(unsigned)(DRV_OPEN_LOCK | DRV_OPEN_LBA))
        return FAPI_ERR_NOSUPPORT;
    return open_raw((char)('A' + d), ':', mode);
}

unsigned DosOpenDisk(unsigned n, unsigned mode)
{
    if (n > 9)
        return FAPI_ERR_NODRIVE;
    if (mode & ~(unsigned)(DRV_OPEN_LOCK | DRV_OPEN_LBA | DRV_OPEN_TABLE))
        return FAPI_ERR_NOSUPPORT;
    return open_raw('#', (char)('0' + n), mode);
}

unsigned DosRescanDisk(unsigned n)
{
    unsigned h = DosOpenDisk(n, DRV_OPEN_TABLE), r;
    if (FAPI_FAILED(h))
        return h;
    r = lib_err(nk1(NK_DISKSCAN, h));
    DosClose(h);
    return r;
}

unsigned DosDiskInfo(unsigned n, struct fapi_diskinfo *di)
{
    struct nk_diskinfo d;
    int32_t r = nk2(NK_DISKINFO, n, &d);
    unsigned cyl;
    if (r)
        return r == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE : lib_err(r);
    memset(di, 0, sizeof *di);
    di->sectors = d.sectors_hi ? 0xFFFFFFFFUL : d.sectors_lo;  /* bis 2 TB */
    di->bsize = d.sector ? d.sector : 512;
    memcpy(di->driver, d.name, sizeof d.name);
    di->nvol = (unsigned char)d.volumes;
    di->heads = d.heads;
    di->spt = d.spt;
    cyl = (unsigned)d.heads * d.spt;
    if (cyl && d.cyls < 1024 && !d.sectors_hi) {
        cyl = d.sectors_lo / cyl - d.cyls;
        di->rsv = (unsigned char)(cyl > 255 ? 255 : cyl);
    }
    return 0;
}

unsigned DosRead(unsigned h, void *buf, unsigned n)
{
    if (lib_brk_poll())
        return kind_of(h) == NKH_CONSOLE ? 0 : FAPI_ERR_INTR;
    if (kind_of(h) == NKH_CONSOLE)
        return read_line(buf, n);
    if (kind_of(h) == NKH_VOLUME)
        return drive_io(NK_READ, h, buf, n);
    if (kind_of(h) >= LIBH_COM && lib_dev_read)
        return lib_dev_read(h, buf, n);
    return lib_err(nk5(NK_READ, h, NK_U(buf), n, NK_POS, NK_POS));
}

unsigned DosWrite(unsigned h, const void *buf, unsigned n)
{
    lib_brk_poll();
    if (kind_of(h) == NKH_VOLUME)
        return drive_io(NK_WRITE, h, buf, n);
    if (kind_of(h) >= LIBH_COM && lib_dev_write)
        return lib_dev_write(h, buf, n);
    return wr_err(nk_write((int32_t)h, buf, n));
}

unsigned DosSeek(unsigned h, unsigned long *pos)
{
    struct nk_fileinfo i;
    int32_t r = nk2(NK_FILEINFO, h, &i);
    if (!r && i.kind == NKH_VOLUME) {
        unsigned k, s;
        for (k = 0; k < 4; k++)
            if (drv[k].h == h) {
                s = drv[k].lba ? 9 : 0;
                drv[k].pos = (uint64_t)*pos << s;
                if (drv[k].pos > ((uint64_t)i.size_hi << 32 | i.size_lo)) {
                    drv[k].pos = (uint64_t)i.size_hi << 32 | i.size_lo;
                    *pos = (unsigned long)(drv[k].pos >> s);
                }
                return 0;
            }
    }
    if (r || i.kind != NKH_FILE)
        return FAPI_ERR_HANDLE;
    if (*pos > i.size_lo)
        *pos = i.size_lo;
    i.pos_lo = *pos;
    i.pos_hi = 0;
    return lib_err(nk3(NK_SETINFO, h, &i, NKI_POS));
}
/* Dateien ueber 4 GB: how 0 ab Anfang, 1 ab hier, 2 ab Ende */
unsigned DosSetFilePtrL(unsigned h, unsigned long *pos, unsigned how)
{
    struct nk_fileinfo i;
    int64_t p = (int64_t)((uint64_t)pos[1] << 32 | pos[0]), z;
    if (nk2(NK_FILEINFO, h, &i) || i.kind != NKH_FILE)
        return FAPI_ERR_HANDLE;
    z = (int64_t)((uint64_t)i.size_hi << 32 | i.size_lo);
    p += how == 1 ? (int64_t)((uint64_t)i.pos_hi << 32 | i.pos_lo) : how == 2 ? z : 0;
    if (p < 0)
        return FAPI_ERR_ARG;
    if (p > z)
        p = z;
    pos[0] = i.pos_lo = (uint32_t)p;
    pos[1] = i.pos_hi = (uint32_t)((uint64_t)p >> 32);
    return lib_err(nk3(NK_SETINFO, h, &i, NKI_POS));
}
unsigned DosNewSize(unsigned h, unsigned long *size)
{
    struct nk_fileinfo i;
    memset(&i, 0, sizeof i);
    i.size_lo = *size;
    return lib_err(nk3(NK_SETINFO, h, &i, NKI_SIZE));
}
unsigned DosBufReset(unsigned h)
{
    struct nk_volinfo v;
    unsigned d, n = 0;
    int32_t r;
    if (h == BUFR_LAST)
        return 0;
    r = nk1(NK_SYNC, h == BUFR_ALL || h == BUFR_COUNT ? -1 : (int32_t)h);
    if (r == NK_E_HANDLE && h != BUFR_ALL && h != BUFR_COUNT)
        return 0;                       /* Drucker, COM, NUL: nichts zu sichern */
    if (h != BUFR_COUNT)
        return wr_err(r);
    for (d = 0; d < 26; d++)            /* Laufwerke, auf denen etwas verloren ging */
        n += !nk2(NK_VOLINFO, 'A' + d, &v) && (v.flags & (NKV_FAILED | NKV_LOST));
    return n;
}

unsigned DosDup(unsigned h) { return lib_err(nk2(NK_DUP, h, -1)); }
unsigned DosDup2(unsigned h, unsigned std)
{
    int32_t t = h == 0xFFFF ? nk2(NK_CREATE, NKO_CONSOLE, 0) : (int32_t)h, r;
    if (std > 2)
        return FAPI_ERR_HANDLE;
    r = t < 0 ? t : nk2(NK_DUP, t, std);
    if (h == 0xFFFF && t >= 0 && t != (int32_t)std)
        nk1(NK_CLOSE, t);
    kind[std] = 0;
    return r < 0 ? lib_err(r) : 0;
}
unsigned DosPipe(unsigned *hh)
{
    unsigned r = lib_err(nk1(NK_PIPE, hh));
    if (!r) {
        lib_made((int32_t)hh[0], NKH_PIPE);
        lib_made((int32_t)hh[1], NKH_PIPE);
    }
    return r;
}
unsigned DosQHandType(unsigned h)
{
    unsigned k = kind_of(h);
    return FAPI_FAILED(k) ? k : k == NKH_CONSOLE ? HT_CONSOLE :
           k == NKH_PIPE || k == LIBH_NMPIPE ? HT_PIPE :
           k == LIBH_COM || k == NKH_SERIAL || k == NKH_PARALLEL ? HT_DEVICE :
           k == NKH_VOLUME ? HT_DRIVE : k == NKH_NULL ? HT_DEVICE : HT_FILE;
}

/* --- Verzeichnisse ------------------------------------------------------ */

/* Angaben zu einem Pfad, der Pfad steht danach in *p; 0 = gut */
static unsigned info(const char *name, char **p, unsigned *n,
                     struct nk_fileinfo *i)
{
    int32_t h;
    *p = lib_path(name, 0, n);
    if (!*p)
        return *n;
    lib_find_end();                     /* sonst waere es selbst "offen" */
    h = nk3(NK_OPEN, *p, *n, 0);
    if (h < 0)
        return file_err(h);
    nk2(NK_FILEINFO, h, i);
    nk1(NK_CLOSE, h);
    return 0;
}

unsigned DosDelete(const char *name)
{
    struct nk_fileinfo i;
    unsigned n, r;
    char *p;
    r = info(name, &p, &n, &i);
    if (r)
        return r;
    if (i.attr & NKA_DIR)
        return FAPI_ERR_NOFILE;
    if (i.attr & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM))
        return FAPI_ERR_DENIED;
    return lib_err(nk2(NK_REMOVE, p, n));
}

/* liegt das aktuelle Verzeichnis des Laufwerks dort oder darunter? */
static int is_current(const char *name)
{
    char t[FAPI_PATHLEN];
    const char *c;
    unsigned i;
    if (full(t, name))
        return 0;
    c = lib_cur[t[0] - 'A'];
    for (i = 3; t[i] && lib_up(t[i]) == lib_up(c[i - 3]); i++)
        ;
    return !t[i] && i > 3 && (!c[i - 3] || c[i - 3] == '\\');
}

unsigned DosRmDir(const char *name)
{
    struct nk_fileinfo i;
    unsigned n, r;
    char *p;
    r = info(name, &p, &n, &i);
    if (r)
        return r == FAPI_ERR_NOFILE ? FAPI_ERR_NOPATH : r;
    if (!(i.attr & NKA_DIR))
        return FAPI_ERR_NOPATH;
    if (is_current(name))
        return FAPI_ERR_INUSE;
    return lib_err(nk2(NK_REMOVE, p, n));
}

unsigned DosMkDir(const char *name)
{
    unsigned n;
    char *p = lib_path(name, 0, &n);
    int32_t h;
    if (!p)
        return n;
    h = nk3(NK_OPEN, p, n, NKF_CREATE | NKF_EXCL | NKF_DIR);
    if (h < 0)
        return file_err(h);
    nk1(NK_CLOSE, h);
    return 0;
}

unsigned DosMove(const char *from, const char *to)
{
    unsigned n, m;
    char *a = lib_path(from, 0, &n), *b = lib_path(to, 1, &m);
    if (!a || !b)
        return a ? m : n;
    if (is_current(from))
        return FAPI_ERR_INUSE;
    lib_find_end();
    return lib_err(nk5(NK_RENAME, NK_U(a), n, NK_U(b), m, 0));
}

unsigned DosSetFInfo(const char *name, const struct fapi_finfo *fi)
{
    struct nk_fileinfo i;
    unsigned n;
    char *p = lib_path(name, 0, &n);
    int32_t h, r;
    if (!p)
        return n;
    memset(&i, 0, sizeof i);
    i.attr = fi->attr & (NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE);
    i.mtime = fi->mask & 2 ? lib_unix(fi->date, fi->time) : 0;
    if (fi->mask & 2 && !i.mtime)
        return FAPI_ERR_ARG;
    h = nk3(NK_OPEN, p, n, 0);
    if (h < 0)
        return file_err(h);
    r = nk3(NK_SETINFO, h, &i, (fi->mask & 1 ? NKI_ATTR : 0) |
                               (fi->mask & 2 ? NKI_TIME : 0));
    nk1(NK_CLOSE, h);
    return lib_err(r);
}

/* Aufgezaehlt wird fast immer der Reihe nach: das Verzeichnis bleibt dafuer
 * offen, bis ein anderes drankommt oder etwas es braucht */
static char *f_name;                    /* Pfad, erst beim ersten Gebrauch */
static int32_t f_h = -1;
static unsigned f_next;

void lib_find_end(void)
{
    if (f_h >= 0)
        nk1(NK_CLOSE, f_h);
    f_h = -1;
}

static void entry(struct fapi_dirent *e, const struct nk_dirent *d)
{
    unsigned k, t;
    lib_cp437(e->name, sizeof e->name, d->name, d->name_len);
    for (k = 0; e->name[k]; k++)        /* fehlt in CP437: wie 6.x; '?' */
        if (e->name[k] == '?')          /* waere ein Platzhalter */
            e->name[k] = '_';
    e->attr = (unsigned char)d->i.attr;
    e->size = d->i.size_lo;
    t = lib_fat(d->i.mtime);
    e->date = (unsigned short)(t >> 16);
    e->time = (unsigned short)t;
}

unsigned DosFindEntry(struct fapi_dirent *e, unsigned nr, const char *dir)
{
    static struct nk_dirent d;
    static char name[NK_PATHMAX];
    unsigned n, k, kurz = nr & FIND_SNAME;
    char *p = lib_path(dir && *dir ? dir : ".", 0, &n);
    int32_t r;

    if (!p)
        return n;
    lib_brk_poll();
    nr &= ~(unsigned)(FIND_SNAME | FIND_LNAME);
    f_name = name;
    for (k = 0; k <= n && f_name[k] == p[k]; k++)
        ;
    if (f_h < 0 || k <= n || nr < f_next) {
        lib_find_end();
        r = nk3(NK_OPEN, p, n, 0);
        if (r < 0)
            return r == NK_E_NOTFOUND ? FAPI_ERR_NOPATH : file_err(r);
        f_h = r;
        f_next = 0;
        memcpy(f_name, p, n + 1);
    }
    do {
        r = nk2(NK_READDIR, f_h, &d);
        if (r) {
            lib_find_end();
            return r == NK_E_NOTFOUND ? FAPI_ERR_NOMORE :
                   r == NK_E_HANDLE ? FAPI_ERR_NOPATH : lib_err(r);
        }
    } while (f_next++ < nr);
    entry(e, &d);
    if (kurz) {                         /* wie 6.x: "" = keiner bekannt */
        struct fapi_dirent_s *s = (struct fapi_dirent_s *)e;
        for (k = 0; k < 12 && d.name_len + 1 + k < sizeof d.name && d.name[d.name_len + 1 + k]; k++)
            s->sname[k] = d.name[d.name_len + 1 + k];
        s->sname[k] = 0;
    }
    return 0;
}

/* Dasselbe mit eigenem Handle, fuer mehrere Verzeichnisse zugleich. Solange es
 * offen ist, laesst sich das Verzeichnis nicht loeschen oder umbenennen. */
unsigned DosFindFirst(const char *dir, unsigned *h, struct fapi_dirent *e)
{
    unsigned n, r;
    char *p = lib_path(dir && *dir ? dir : ".", 0, &n);
    int32_t f;
    if (!p)
        return n;
    f = nk3(NK_OPEN, p, n, 0);
    if (f < 0)
        return f == NK_E_NOTFOUND ? FAPI_ERR_NOPATH : file_err(f);
    r = DosFindNext((unsigned)f, e);
    if (r)
        nk1(NK_CLOSE, f);
    else
        *h = (unsigned)f;
    return r;
}
unsigned DosFindNext(unsigned h, struct fapi_dirent *e)
{
    struct nk_dirent d;
    int32_t r = nk2(NK_READDIR, h, &d);
    if (r)
        return r == NK_E_NOTFOUND ? FAPI_ERR_NOMORE :
               r == NK_E_HANDLE ? FAPI_ERR_NOPATH : lib_err(r);
    entry(e, &d);
    return 0;
}
/* Angaben zu einem Pfad, wie DosFindNext; name bleibt leer */
unsigned DosQPathInfo(const char *name, struct fapi_dirent *e)
{
    struct nk_dirent d;
    unsigned n, r;
    char *p;
    r = info(name, &p, &n, &d.i);
    if (r)
        return r;
    d.name[0] = 0;
    d.name_len = 0;
    entry(e, &d);
    return 0;
}
unsigned DosFindClose(unsigned h) { return lib_err(nk1(NK_CLOSE, h)); }

unsigned DosChDir(const char *name)
{
    struct nk_fileinfo i;
    char t[FAPI_PATHLEN];
    unsigned n, r = full(t, name);
    char *p;
    if (!r)
        r = info(name, &p, &n, &i);
    if (r)
        return r == FAPI_ERR_NOFILE ? FAPI_ERR_NOPATH : r;
    if (!(i.attr & NKA_DIR))
        return FAPI_ERR_NOPATH;
    memcpy(lib_cur[t[0] - 'A'], t + 3, lib_len(t + 3) + 1);
    return 0;
}

unsigned DosQCurDirD(unsigned d, char *buf)
{
    struct nk_volinfo v;
    if (nk2(NK_VOLINFO, 'A' + d, &v))
        return FAPI_ERR_NODRIVE;
    buf[0] = (char)('A' + d);
    buf[1] = ':';
    buf[2] = '\\';
    memcpy(buf + 3, lib_cur[d], lib_len(lib_cur[d]) + 1);
    return 0;
}
unsigned DosQCurDir(char *buf)
{
    unsigned r = DosQCurDirD(lib_disk, buf);
    if (r) {                            /* ganz ohne Platte */
        buf[0] = (char)('A' + lib_disk);
        memcpy(buf + 1, ":\\", 3);
    }
    return 0;
}

/* --- Laufwerke ---------------------------------------------------------- */

unsigned DosSelectDisk(unsigned d)
{
    struct nk_volinfo v;
    if (d > 25 || nk2(NK_VOLINFO, 'A' + d, &v))
        return FAPI_ERR_NODRIVE;
    lib_disk = d;
    return 0;
}
unsigned DosQCurDisk(void) { return lib_disk; }

static unsigned vol(unsigned d, struct nk_volinfo *v)
{
    int32_t r = d > 25 ? NK_E_NOTFOUND : nk2(NK_VOLINFO, 'A' + d, v);
    return r == NK_E_NOTFOUND ? FAPI_ERR_NODRIVE : lib_err(r);
}
/* dasselbe, aber nur mit Dateisystem */
static unsigned fvol(unsigned d, struct nk_volinfo *v)
{
    unsigned r = vol(d, v);
    if (!r && v->flags & NKV_NOMEDIA)
        return lib_err(NK_E_NOMEDIA);
    return !r && v->flags & NKV_RAW ? FAPI_ERR_NOFS : r;
}

unsigned DosFreeSpaceKB(unsigned d, unsigned long *p)
{
    struct nk_volinfo v;
    unsigned r = fvol(d, &v);
    if (!r) {
        p[1] = v.free_kb;
        p[0] = v.free_kb >> 22 ? 0xFFFFFFFFUL : v.free_kb << 10;
    }
    return r;
}
unsigned DosFreeSpace(unsigned d, unsigned long *p)
{
    unsigned long f[2];
    unsigned r = DosFreeSpaceKB(d, f);
    if (!r)
        *p = f[0];
    return r;
}
unsigned DosQFSInfo(unsigned d, struct fapi_fsinfo *fi)
{
    struct nk_volinfo v;
    unsigned r = vol(d & 0xFF, &v), i;
    if (r)
        return r;
    memset(fi, 0, sizeof *fi);
    for (i = 0; i < 8 && v.fs[i]; i++)
        fi->fsname[i] = v.fs[i];
    if (i == 5 && fi->fsname[3] == '1')         /* FAT12, FAT16: "FAT" */
        fi->fsname[3] = fi->fsname[4] = 0;
    if (v.flags & NKV_RAW)
        memcpy(fi->fsname, "RAW", 4);
    fi->sectors = v.sectors_lo;
    fi->hidden = v.start_lo;
    fi->ptype = v.type;
    fi->bsize = v.flags & NKV_CD ? 2048 : 512;
    fi->disk = (unsigned char)(v.disk + 1);
    fi->flags = v.flags & NKV_DIRTY ? FSI_DIRTY : 0;
    if (v.flags & (NKV_FAILED | NKV_READONLY))
        fi->flags |= FSI_READONLY;
    if (v.flags & NKV_SERVED)
        fi->flags |= FSI_REMOTE;
    if (v.flags & NKV_GPT)
        fi->flags |= FSI_GPT;
    if (v.flags & NKV_FLOPPY)
        fi->flags |= FSI_REMOVABLE;
    if (v.flags & NKV_NOMEDIA)
        fi->flags |= FSI_NOMEDIA;
    return 0;
}
unsigned DosQGeometry(unsigned d, unsigned *heads, unsigned *spt)
{
    struct nk_volinfo v;
    unsigned r = vol(d, &v);
    if (!r) {
        *heads = v.heads;
        *spt = v.spt;
    }
    return r;
}
unsigned DosLabel(unsigned d, struct fapi_label *out, const char *neu)
{
    struct nk_volinfo v;
    unsigned r = fvol(d, &v);
    if (r)
        return r;
    if (neu) {
        if (!lib_utf8(v.label, sizeof v.label, neu) && *neu)
            return FAPI_ERR_ARG;
        r = lib_err(nk3(NK_VOLSET, 'A' + d, &v, NKVI_LABEL));
        return r == FAPI_ERR_DENIED ? FAPI_ERR_WP : r;
    }
    lib_cp437(out->label, 12, v.label, lib_len(v.label));
    out->serial = v.serial;
    return 0;
}
