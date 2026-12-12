/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EXT2.IFS - ext2, ext3 und ext4 (Linux) fuer AT-DOS 6.6, nur lesend
 *
 * CONFIG.SYS:  IFS=EXT2.IFS
 *
 * Plattenmodul (IFS_CLASS_DISK): der Kernel bietet ihm jede Partition an,
 * die kein FAT ist (meist Typ 83h); erkannt wird ext am Superblock (Byte
 * 1024 der Partition, Kennung EF53h). Geschrieben wird nicht - ext3/4
 * haben ein Journal und ext4 Pruefsummen, das waere ein eigenes Vorhaben
 * (docs/DATEISYSTEME.md). Ein Journal, das noch nachzuspielen ist
 * (RECOVER), wird nicht nachgespielt: man sieht den Stand vor dem
 * Absturz.
 *
 * Aufbau (nach der Beschreibung im Linux-Quelltext Documentation/
 * filesystems/ext4 und e2fsprogs lib/ext2fs/ext2_fs.h - nur gelesen,
 * eigener Code): Superblock, Gruppendeskriptoren (32 oder 64 Byte) im
 * Block hinter dem Superblock, Inodes in der Inode-Tabelle ihrer Gruppe,
 * Daten ueber den Extent-Baum (ext4) oder 12 direkte + einfach/doppelt/
 * dreifach indirekte Bloecke (ext2/3). Verzeichnisse liest das Modul
 * linear (auch htree-Verzeichnisse: deren Indexbloecke sehen wie leere
 * Eintraege aus). Blocknummern 32 Bit, Bloecke bis 4 KB, Partitionen bis
 * 2 TB. Namen sind UTF-8; Gross/Klein spielt beim Suchen keine Rolle
 * (Linux unterscheidet - bei zwei Namen, die sich nur darin
 * unterscheiden, gewinnt der erste).
 *
 * Gebaut mit -zu wie die Treiber: SS ist der Kernelstack, keine Adressen
 * lokaler Variablen weitergeben. Zustand je (Geraet, Startsektor) in
 * einem Platz (NSLOT); S wird nach jedem Plattenzugriff neu gesetzt.
 */
#include "../drivers/drvlib.h"
#include "../include/ifsmod.h"
#include "modutil.h"

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

#define EXT_MAGIC   0xEF53
#define EXTENT_MAGIC 0xF30A
#define ROOT_INO    2

/* Incompat-Merkmale, die das Modul lesen kann */
#define INC_FILETYPE 0x0002UL
#define INC_RECOVER  0x0004UL
#define INC_EXTENTS  0x0040UL
#define INC_64BIT    0x0080UL
#define INC_MMP      0x0100UL
#define INC_FLEX_BG  0x0200UL
#define INC_EA_INODE 0x0400UL
#define INC_CSUMSEED 0x2000UL
#define INC_LARGEDIR 0x4000UL
#define INC_INLINE   0x8000UL
#define INC_CASEFOLD 0x20000UL
#define INC_OK  (INC_FILETYPE | INC_RECOVER | INC_EXTENTS | INC_64BIT | INC_MMP | \
                 INC_FLEX_BG | INC_EA_INODE | INC_CSUMSEED | INC_LARGEDIR | \
                 INC_INLINE | INC_CASEFOLD)

/* Inode */
#define I_MODE      0
#define I_SIZE      4
#define I_MTIME     16
#define I_FLAGS     32
#define I_BLOCK     40
#define I_SIZEHI    108
#define I_XISIZE    128             /* i_extra_isize (Inodes > 128 Byte) */
#define I_MTIMEX    0x88            /* i_mtime_extra: Bit 0-1 Epoche     */
#define IF_EXTENTS  0x00080000UL
#define IF_INLINE   0x10000000UL
#define S_IFMT      0xF000
#define S_IFDIR     0x4000
#define S_IFLNK     0xA000
#define INO_COPY    160             /* so viel vom Inode braucht das Modul */

#define NSLOT 2

struct cur {                        /* Stelle in einem Verzeichnis         */
    unsigned long dir;              /* Inode, 0 = keine                    */
    unsigned long pos;              /* Byte im Verzeichnis                 */
    unsigned      n;                /* Nummer des naechsten Eintrags       */
};

struct st {
    unsigned      dev;              /* FFFFh = frei                        */
    unsigned long start;
    unsigned char busy, ok;
    unsigned      age;
    unsigned long nsec;
    unsigned char sh;               /* Sektoren je Block = 1 << sh         */
    unsigned char bshift;           /* Blockgroesse = 1 << bshift          */
    unsigned char dshift;           /* Gruppendeskriptor 1 << dshift Byte  */
    unsigned char ishift;           /* Inode 1 << ishift Byte              */
    unsigned long ipg, first_data, nfree;
    char          label[12];
    unsigned long serial;
    /* Inodes: din = Verzeichnis beim Durchgehen, in = Eintrag/Datei */
    unsigned long din_no, in_no;
    unsigned char din[INO_COPY], in[INO_COPY];
    /* gefundener Eintrag */
    struct {
        unsigned short u[IFS_NAMELEN];
        unsigned       nlen;
        char           name[IFS_NAMELEN];
        unsigned long  ino;
        unsigned char  lossy;
    } ent;
    unsigned long parent;
    struct cur    rc, fc;           /* READDIR, Suchen                     */
    unsigned long got;              /* bmap: zusammenhaengende Bloecke     */
    /* Puffer */
    unsigned long db_ino, db_fb;    /* welcher Verzeichnisblock in db      */
    unsigned long xb_blk;           /* welcher Extent-Block in xb          */
    unsigned char db[4096];
    unsigned char xb[4096];
    char          comp[IFS_NAMELEN], alias[13];
    char          np[IFS_PATHLEN];
};
static struct st st_tab[NSLOT];
static struct st *S;
static unsigned clock_;

/* Sektor (relativ zur Partition) in den DMA-Puffer - Schlafpunkt */
static int rd(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (me->nsec && sec >= me->nsec)
        return -1;
    r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    return r;
}

/* ganzen Block nach p (nah, im Platz) */
static int rd_blk(unsigned long blk, unsigned char *p)
{
    unsigned i, n = 1u << S->sh;
    unsigned long sec = blk << S->sh;
    for (i = 0; i < n; i++) {
        if (rd(sec + i))
            return -1;
        far_cpy(p + i * 512, dma(), 512);
    }
    return 0;
}

/* Inode ino nach buf (INO_COPY Byte); *no merkt, welcher drin steht */
static int rd_inode(unsigned long ino, unsigned char *buf, unsigned long *no)
{
    unsigned long g, idx, off, gdblk, itab;
    const unsigned char __far *p;

    if (*no == ino)
        return 0;
    *no = 0;
    if (ino == 0)
        return -1;
    g = udivmod(ino - 1, S->ipg);
    idx = dm_rem;
    off = g << S->dshift;                       /* Deskriptor im Bereich  */
    gdblk = S->first_data + 1 + (off >> S->bshift);
    off &= (1UL << S->bshift) - 1;
    if (rd((gdblk << S->sh) + (off >> 9)))
        return -1;
    p = dma() + ((unsigned)off & 511);
    itab = le32f(p + 8);
    if (S->dshift > 5 && le32f(p + 0x28))
        return -1;                              /* ueber 2^32 Bloecke    */
    off = idx << S->ishift;
    if (rd((itab << S->sh) + (off >> 9)))
        return -1;
    far_cpy(buf, dma() + ((unsigned)off & 511), INO_COPY);
    *no = ino;
    return 0;
}

static unsigned long i_size(const unsigned char *in)
{
    return le32(in + I_SIZEHI) ? 0xFFFFFFFFUL : le32(in + I_SIZE);
}

/* Daten stehen im Inode selbst (kurzer Symlink, inline_data)? */
static int i_inline(const unsigned char *in)
{
    unsigned long fl = le32(in + I_FLAGS);
    if (fl & IF_INLINE)
        return 1;
    return (le16(in + I_MODE) & S_IFMT) == S_IFLNK && !(fl & IF_EXTENTS) &&
           le32(in + I_SIZE) < 60;
}

/* ---- Bloecke einer Datei ---------------------------------------------- */
/* Eintrag idx eines indirekten Blocks; zaehlt, wie viele folgende Eintraege
   im selben Sektor direkt dahinter liegen (S->got) */
static unsigned long ind(unsigned long blk, unsigned long idx)
{
    const unsigned char __far *p;
    unsigned long b;
    unsigned i;
    if (!blk || rd((blk << S->sh) + (idx >> 7)))
        return 0;
    p = dma();
    i = (unsigned)idx & 127;
    b = le32f(p + 4 * i);
    S->got = 1;
    while (b && i + S->got < 128 && le32f(p + 4 * (i + S->got)) == b + S->got)
        S->got++;
    return b;
}

/* Dateiblock fb -> Block auf dem Datentraeger, 0 = Loch (Nullen);
   S->got = so viele Bloecke liegen ab dort zusammen. -1 = Fehler */
static unsigned long bmap(const unsigned char *in, unsigned long fb)
{
    const unsigned char *n;
    unsigned i, cnt, depth, guard = 0;
    unsigned long b, len, per, pshift;

    S->got = 1;
    if (le32(in + I_FLAGS) & IF_EXTENTS) {
        n = in + I_BLOCK;
        for (;;) {
            if (le16(n) != EXTENT_MAGIC || ++guard > 6)
                return 0xFFFFFFFFUL;
            cnt = le16(n + 2);
            depth = le16(n + 6);
            if (cnt > 340)
                return 0xFFFFFFFFUL;
            if (depth) {                    /* letzter Index mit Anfang <= fb */
                if (!cnt || le32(n + 12) > fb)
                    return 0;
                for (i = 0; i + 1 < cnt && le32(n + 12 + 12 * (i + 1)) <= fb; i++)
                    ;
                if (le16(n + 12 + 12 * i + 8))
                    return 0xFFFFFFFFUL;
                b = le32(n + 12 + 12 * i + 4);
                if (S->xb_blk != b) {
                    S->xb_blk = 0;
                    if (rd_blk(b, S->xb))
                        return 0xFFFFFFFFUL;
                    S->xb_blk = b;
                }
                n = S->xb;
                continue;
            }
            for (i = 0; i < cnt; i++) {
                const unsigned char *e = n + 12 + 12 * i;
                unsigned long eb = le32(e);
                len = le16(e + 4);
                if (fb < eb)
                    break;
                if (len > 32768U) {         /* nicht initialisiert: Nullen */
                    len -= 32768U;
                    if (fb - eb < len) {
                        S->got = eb + len - fb;
                        return 0;
                    }
                    continue;
                }
                if (fb - eb < len) {
                    if (le16(e + 6))
                        return 0xFFFFFFFFUL;
                    S->got = eb + len - fb;
                    return le32(e + 8) + (fb - eb);
                }
            }
            return 0;                       /* Loch                     */
        }
    }
    /* ext2/3: 12 direkte, dann einfach, doppelt, dreifach indirekt */
    if (fb < 12) {
        b = le32(in + I_BLOCK + 4 * (unsigned)fb);
        while (b && fb + S->got < 12 &&
               le32(in + I_BLOCK + 4 * (unsigned)(fb + S->got)) == b + S->got)
            S->got++;
        return b;
    }
    fb -= 12;
    pshift = S->bshift - 2;
    per = 1UL << pshift;
    if (fb < per)
        return ind(le32(in + I_BLOCK + 48), fb);
    fb -= per;
    if (fb < (per << pshift)) {
        b = ind(le32(in + I_BLOCK + 52), fb >> pshift);
        return ind(b, fb & (per - 1));
    }
    fb -= per << pshift;
    b = ind(le32(in + I_BLOCK + 56), fb >> (2 * pshift));
    b = ind(b, (fb >> pshift) & (per - 1));
    return ind(b, fb & (per - 1));
}

/* ---- Einhaengen -------------------------------------------------------- */
static int mount(void)
{
    unsigned char __far *p;
    unsigned long inc, nblk;
    unsigned lb, is, ds, k;

    S->ok = 0;
    S->nsec = 0;
    S->din_no = S->in_no = 0;
    S->db_ino = 0;
    S->xb_blk = 0;
    S->rc.dir = S->fc.dir = 0;
    if (rd(2))                              /* Superblock ab Byte 1024  */
        return -1;
    p = dma();
    if ((p[56] | ((unsigned)p[57] << 8)) != EXT_MAGIC)
        return -1;
    lb = (unsigned)le32f(p + 24);
    if (lb > 2)                             /* Bloecke bis 4 KB         */
        return -1;
    S->bshift = (unsigned char)(10 + lb);
    S->sh = (unsigned char)(1 + lb);
    nblk = le32f(p + 4);
    S->nfree = le32f(p + 12);
    S->first_data = le32f(p + 20);
    S->ipg = le32f(p + 40);
    inc = le32f(p + 76) ? le32f(p + 96) : 0;    /* Revision 0: keine  */
    is = le32f(p + 76) ? p[88] | ((unsigned)p[89] << 8) : 128;
    ds = (inc & INC_64BIT) ? p[254] | ((unsigned)p[255] << 8) : 32;
    if ((inc & ~INC_OK) || !S->ipg || (nblk >> (32 - S->sh)))
        return -1;
    if ((inc & INC_64BIT) && le32f(p + 0x150))  /* blocks_count_hi       */
        return -1;
    for (k = 7; k <= 10 && (1u << k) != is; k++)
        ;
    if (k > 10)
        return -1;
    S->ishift = (unsigned char)k;
    if (ds != 32 && ds != 64)
        return -1;
    S->dshift = (unsigned char)(ds == 64 ? 6 : 5);
    for (k = 0; k < 11 && p[120 + k]; k++)  /* Bezeichnung (UTF-8: nur ASCII) */
        S->label[k] = (char)(p[120 + k] < 0x80 ? upcp(p[120 + k]) : '_');
    S->label[k] = 0;
    S->serial = ((unsigned long)p[104] << 24) | ((unsigned long)p[105] << 16) |
                ((unsigned)p[106] << 8) | p[107];
    S->nsec = nblk << S->sh;
    if (rd_inode(ROOT_INO, S->in, &S->in_no) ||
        (le16(S->in + I_MODE) & S_IFMT) != S_IFDIR)
        return -1;
    S->ok = 1;
    return 0;
}

/* Aenderungszeit des Inodes -> g_date/g_time. ext speichert Sekunden seit
   1970 als vorzeichenbehaftete 32 Bit (Ende 19.01.2038); Inodes ab 256 Byte
   tragen in i_mtime_extra zwei Bits Epoche dazu (Sekunden = (s32)mtime +
   Epoche * 2^32, bis 2446). Ohne Epoche wurden Zeiten vor 1970 als 2038-
   2106 gezeigt. FAT reicht von 1980 bis 2107: frueher -> 1.1.1980,
   spaeter als 2106 -> 31.12.2107 23:59:58. */
static void mtime_fat(const unsigned char *in)
{
    unsigned long t = le32(in + I_MTIME);
    unsigned ep = 0;
    if (S->ishift > 7 && le16(in + I_XISIZE) >= I_MTIMEX + 4 - 128)
        ep = in[I_MTIMEX] & 3;
    if (t & 0x80000000UL)                   /* negativ ohne Epoche: vor 1970 */
        ep = ep ? ep - 1 : 0xFFFF;
    if (ep == 0xFFFF)
        t = 0;                              /* -> 1.1.1980                 */
    else if (ep) {
        g_date = (unsigned short)((127 << 9) | (12 << 5) | 31);
        g_time = (unsigned short)((23 << 11) | (59 << 5) | 29);
        return;
    }
    to_fat(t);
}

/* ---- Verzeichnisse ----------------------------------------------------- */
/* UTF-8 (p, l) -> ent.u/nlen, ent.name (Codepage), ent.lossy */
static void take_name(const unsigned char *p, unsigned l)
{
    unsigned i = 0, k = 0, c;
    while (i < l && k < IFS_NAMELEN - 1) {
        c = p[i++];
        if (c < 0x80)
            ;
        else if (c >= 0xC0 && c < 0xE0 && i < l && (p[i] & 0xC0) == 0x80) {
            c = ((c & 31) << 6) | (p[i] & 63);
            i++;
        } else if (c >= 0xE0 && c < 0xF0 && i + 1 < l &&
                   (p[i] & 0xC0) == 0x80 && (p[i + 1] & 0xC0) == 0x80) {
            c = ((c & 15) << 12) | ((p[i] & 63) << 6) | (p[i + 1] & 63);
            i += 2;
        } else {                            /* ausserhalb UCS-2, kaputt */
            while (i < l && (p[i] & 0xC0) == 0x80)
                i++;
            c = 0xFFFD;
        }
        S->ent.u[k++] = (unsigned short)c;
    }
    S->ent.nlen = k;
    S->ent.lossy = (unsigned char)uni_to_cp(S->ent.u, k, S->ent.name);
}

/* naechster Eintrag des Verzeichnisses c->dir -> 0 (ent.ino, Name), -1 Ende */
static int dir_next(struct cur *c)
{
    unsigned long fb, b, dsize;
    unsigned off, rl, nl;
    unsigned char *de;

    for (;;) {
        if (rd_inode(c->dir, S->din, &S->din_no))
            return -1;
        dsize = i_size(S->din);
        if (c->pos >= dsize)
            return -1;
        fb = c->pos >> S->bshift;
        if (S->db_ino != c->dir || S->db_fb != fb) {
            S->db_ino = 0;
            b = bmap(S->din, fb);
            if (b == 0xFFFFFFFFUL || !b || rd_blk(b, S->db))
                return -1;
            S->db_ino = c->dir;
            S->db_fb = fb;
        }
        off = (unsigned)c->pos & ((1u << S->bshift) - 1);
        de = S->db + off;
        rl = le16(de + 4);
        if (rl < 8 || (rl & 3) || off + rl > (1u << S->bshift))
            return -1;
        c->pos += rl;
        nl = de[6];
        if (!le32(de) || !nl || nl + 8 > rl)
            continue;
        if (c->dir == ROOT_INO && de[8] == '.' && (nl == 1 || (nl == 2 && de[9] == '.')))
            continue;                       /* Stamm: ohne . und ..     */
        S->ent.ino = le32(de);
        take_name(de + 8, nl);
        return 0;
    }
}

static void cur_start(struct cur *c, unsigned long dir)
{
    c->dir = dir;
    c->pos = 0;
    c->n = 0;
}

/* n-ter Eintrag (ab 0) im Verzeichnis dir -> ent, Inode in S->in */
static int nth(unsigned long dir, unsigned n)
{
    if (S->rc.dir != dir || n < S->rc.n)
        cur_start(&S->rc, dir);
    while (S->rc.n <= n) {
        if (dir_next(&S->rc)) {
            S->rc.dir = 0;
            return -1;
        }
        S->rc.n++;
    }
    return rd_inode(S->ent.ino, S->in, &S->in_no);
}

/* Name im Verzeichnis dir suchen (ohne Gross/Klein, oder Kurzname) */
static int find(unsigned long dir, const char *n, unsigned l, int alias)
{
    cur_start(&S->fc, dir);
    while (dir_next(&S->fc) == 0) {
        if (alias) {
            unsigned i;
            make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
            if (!S->alias[0])
                continue;
            for (i = 0; S->alias[i] && S->alias[i] == n[i]; i++)
                ;
            if (S->alias[i] || n[i])
                continue;
        } else if (!name_eq(n, l, S->ent.u, S->ent.nlen) &&
                   !(S->ent.lossy && cp_eq(n, l, S->ent.name, S->ent.nlen)))
            continue;
        return rd_inode(S->ent.ino, S->in, &S->in_no);
    }
    return -1;
}

static int is_dir(void)
{
    return (le16(S->in + I_MODE) & S_IFMT) == S_IFDIR;
}

/* Pfad "\A\B" -> ent (Inode in S->in); mode 1: S->np = Namen vom
   Datentraeger, 2: Kurznamen */
static int walk(const char __far *path, int mode)
{
    unsigned long dir;
    unsigned i, k, p;
    int tilde;

    S->ent.ino = ROOT_INO;
    S->ent.nlen = 0;
    S->ent.name[0] = 0;
    S->parent = ROOT_INO;
    S->np[0] = '\\';
    S->np[1] = 0;
    if (rd_inode(ROOT_INO, S->in, &S->in_no))
        return -1;
    for (i = 0; path[i] == '\\'; i++)
        ;
    while (path[i]) {
        if (!is_dir())
            return -1;
        tilde = 0;
        for (k = 0; path[i] && path[i] != '\\' && k < IFS_NAMELEN - 1; i++) {
            if (path[i] == '~')
                tilde = 1;
            S->comp[k++] = path[i];
        }
        S->comp[k] = 0;
        while (path[i] == '\\')
            i++;
        dir = S->ent.ino;
        if (find(dir, S->comp, k, 0) && (!tilde || find(dir, S->comp, k, 1)))
            return -1;
        S->parent = dir;
        if (mode) {
            const char *nm = S->ent.name;
            if (mode == 2) {
                make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
                if (S->alias[0])
                    nm = S->alias;
            }
            for (p = 0; S->np[p]; p++)
                ;
            if (p > 1)
                S->np[p++] = '\\';
            for (k = 0; nm[k] && p < IFS_PATHLEN - 1; k++)
                S->np[p++] = nm[k];
            S->np[p] = 0;
        }
    }
    return 0;
}

/* ---- Dateien lesen ------------------------------------------------------ */
static void do_read(struct ifs_req __far *r)
{
    unsigned long pos = r->pos, fb, b;
    unsigned done = 0, o, n, bmask = (1u << S->bshift) - 1;
    struct ifs_file __far *f = &r->f;

    if (rd_inode(f->first, S->in, &S->in_no))
        return;
    while (done < r->len && pos < f->size) {
        o = (unsigned)pos & 511;
        n = 512 - o;
        if (n > r->len - done)
            n = r->len - done;
        if ((unsigned long)n > f->size - pos)
            n = (unsigned)(f->size - pos);
        if (i_inline(S->in)) {
            if (pos >= 60)
                return;
            if ((unsigned long)n > 60 - pos)
                n = (unsigned)(60 - pos);
            far_cpy(MK_FP(r->sel, r->off + done), S->in + I_BLOCK + (unsigned)pos, n);
        } else {
            fb = pos >> S->bshift;
            if (f->cache_clus && fb >= f->cache_pos && fb - f->cache_pos < f->cache_clus) {
                b = f->fsdata ? f->fsdata + (fb - f->cache_pos) : 0;
            } else {
                b = bmap(S->in, fb);
                if (b == 0xFFFFFFFFUL)
                    return;
                f->cache_pos = fb;
                f->cache_clus = S->got;
                f->fsdata = b;
            }
            if (!b) {                       /* Loch: Nullen             */
                unsigned char __far *d = MK_FP(r->sel, r->off + done);
                unsigned k;
                for (k = 0; k < n; k++)
                    d[k] = 0;
            } else {
                if (rd((b << S->sh) + (((unsigned)pos & bmask) >> 9)))
                    return;
                far_cpy(MK_FP(r->sel, r->off + done), dma() + o, n);
            }
        }
        done += n;
        pos += n;
    }
    r->result = done;
    r->status = 0;
}

/* ---- Auftraege ------------------------------------------------------ */
static struct st *slot(unsigned dev, unsigned long start)
{
    struct st *best = 0;
    unsigned k;
    for (k = 0; k < NSLOT; k++)
        if (st_tab[k].dev == dev && st_tab[k].start == start) {
            st_tab[k].age = ++clock_;
            return st_tab[k].busy ? 0 : &st_tab[k];
        }
    for (k = 0; k < NSLOT; k++)
        if (!st_tab[k].busy && (!best || st_tab[k].dev == 0xFFFF ||
                                (best->dev != 0xFFFF && st_tab[k].age < best->age)))
            best = &st_tab[k];
    if (best) {
        best->dev = dev;
        best->start = start;
        best->ok = 0;
        best->age = ++clock_;
    }
    return best;
}

static unsigned char attr_of(void)
{
    unsigned m = le16(S->in + I_MODE);
    unsigned char a = 0;
    if ((m & S_IFMT) == S_IFDIR)
        a |= ATTR_DIR;
    if (!(m & 0x80))                        /* Eigentuemer darf nicht schreiben */
        a |= ATTR_RO;
    if (S->ent.name[0] == '.' && S->ent.nlen > 2)
        a |= ATTR_HIDDEN;
    return a;
}

static void request(void)
{
    struct ifs_req __far *r = IREQ;
    unsigned n;

    r->status = 1;
    if (r->start == 0)                      /* nur Partitionen          */
        return;
    S = slot(r->dev, r->start);
    if (!S)
        return;
    S->busy = 1;
    cp_fetch();
    if (r->cmd == IFSM_PROBE) {
        if (mount() == 0) {
            r->result = 0;                  /* (nur lesend: kein CHKDSK) */
            r->status = 0;
        }
        S->busy = 0;
        return;
    }
    if (r->cmd == IFSM_MOUNT && r->n == 1)
        S->ok = 0;
    if (!S->ok && mount()) {
        S->busy = 0;
        return;
    }
    switch (r->cmd) {
    case IFSM_MOUNT:
        r->status = 0;
        break;
    case IFSM_OPEN:
        if (walk(r->path, 0) || is_dir())
            break;
        r->f.attr = attr_of();
        r->f.first = S->ent.ino;
        r->f.size = i_size(S->in);
        r->f.cache_clus = 0;
        r->f.cache_pos = 0;
        r->f.fsdata = 0;
        r->f.dir_clus = S->parent;
        r->f.dir_idx = 0;
        r->status = 0;
        break;
    case IFSM_READ:
        do_read(r);
        break;
    case IFSM_READDIR:
        if (walk(r->path, 0) || !is_dir())
            break;
        if (nth(S->ent.ino, r->n))
            break;
        copy_name(r->de.name, S->ent.name, IFS_NAMELEN);
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
        if (S->ent.name[0] == '.' && S->ent.nlen <= 2)
            S->alias[0] = 0;
        copy_name(r->de.sname, S->alias, 13);
        r->de.attr = attr_of();
        r->de.size = (r->de.attr & ATTR_DIR) ? 0 : i_size(S->in);
        mtime_fat(S->in);
        r->de.date = g_date;
        r->de.time = g_time;
        if (S->ent.lossy) {                 /* Original fuer Kopien merken */
            n = S->ent.nlen;
            devhlp(DH_UNINOTE, n, (unsigned)S->ent.name, (unsigned)S->ent.u);
        }
        r->status = 0;
        break;
    case IFSM_ISDIR:
        if (walk(r->path, 0) == 0 && is_dir())
            r->status = 0;
        break;
    case IFSM_LABEL:
        if (r->n)
            break;                          /* nur lesend               */
        copy_name(r->de.name, S->label, 12);
        r->de.size = S->serial;
        r->status = 0;
        break;
    case IFSM_NAMEPATH:
        if (walk(r->path, r->n ? 2 : 1))
            break;
        copy_name(r->path, S->np, IFS_PATHLEN);
        r->status = 0;
        break;
    case IFSM_SPACE:
        r->f.size = S->nfree << (S->bshift - 10);   /* KB               */
        r->pos = (S->nfree >> (32 - S->bshift)) ? 0xFFFFFFFFUL : S->nfree << S->bshift;
        r->status = 0;
        break;
    }
    S->busy = 0;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;

    if (r->cmd == DRV_INIT) {
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        dmasel = r->buf_sel;
        for (k = 0; k < NSLOT; k++)
            st_tab[k].dev = 0xFFFF;
        r->units = IFS_CLASS_DISK;
        r->status = DRV_OK;
        dputs("  ext2, ext3, ext4 (Linux) f\x81r Plattenpartitionen, nur lesend\n");
        return;
    }
    request();
}
