/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EXT.IFS (bis 17.12.2026 EXT2.IFS) - ext2, ext3 und ext4 (Linux) fuer AT-DOS 6.6
 *
 * CONFIG.SYS:  IFS=EXT.IFS [/RO] [/UID:n] [/GID:n]
 *
 * Plattenmodul (IFS_CLASS_DISK): der Kernel bietet ihm jede Partition an,
 * die kein FAT ist (meist Typ 83h); erkannt wird ext am Superblock (Byte
 * 1024 der Partition, Kennung EF53h). Lesen: ext2, ext3, ext4. Schreiben
 * (seit 12.12.2026, docs/EXT-SCHREIBEN.md Stufe 1): ext2 ohne Journal und
 * ohne ext4-Merkmale, sauber abgemeldet; alles andere haengt das Modul
 * nur lesend ein (Journal Stufe 2/3, ext4 Stufe 4). Ein Journal, das noch
 * nachzuspielen ist (RECOVER), wird noch nicht nachgespielt: man sieht
 * den Stand vor dem Absturz. Zeiten rechnet das Modul ueber TZ der
 * aufrufenden Sitzung (DH_TZ) zwischen UTC und Ortszeit um.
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
#define MU_FARONLY
#include "modutil.h"
/* Puffer db/xb liegen fern (DH_KSEG, Platz im Modul fuer das Journal):
   alle Lese-/Schreibhilfen nehmen ferne Zeiger */
typedef unsigned char __far *FB;
#define le16 le16f
#define le32 le32f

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
/* schreibbar (Stufe 1): nur diese Merkmale */
#define INC_RW       INC_FILETYPE
#define CMP_JOURNAL  0x0004UL
#define CMP_DIRINDEX 0x0020UL
#define RO_SPARSE    0x0001UL
#define RO_LARGE     0x0002UL
#define RO_RW        (RO_SPARSE | RO_LARGE)
#define IF_INDEX     0x00001000UL       /* htree-Verzeichnis              */
#define IF_HUGE      0x00040000UL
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
#define S_IFREG     0x8000
#define INO_COPY    160             /* so viel vom Inode braucht das Modul */
#define I_UID       2
#define I_ATIME     8
#define I_CTIME     12
#define I_DTIME     20
#define I_GID       24
#define I_LINKS     26
#define I_BLOCKS    28
#define I_GEN       100
#define I_ACL       104
#define I_CTIMEX    0x84
#define I_ATIMEX    0x8C
#define I_CRTIME    0x90

#define NSLOT 2

struct cur {                        /* Stelle in einem Verzeichnis         */
    unsigned long dir;              /* Inode, 0 = keine                    */
    unsigned long pos;              /* Byte im Verzeichnis                 */
    unsigned      n;                /* Nummer des naechsten Eintrags       */
    unsigned long lfb;              /* Block und Stelle des vorigen        */
    unsigned      loff;             /* Eintrags (Loeschen: anhaengen)      */
};

struct tzr {                        /* Zeitzone (POSIX-TZ, wie apps/tz.c)  */
    long          std, dst;         /* Ortszeit = UTC + Versatz (Sek.)     */
    unsigned char has;              /* Sommerzeit-Regeln da                */
    unsigned char m[2], w[2], d[2]; /* Mm.w.d                              */
    long          t[2];             /* Uhrzeit des Wechsels                */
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
        unsigned long  fb;          /* Verzeichnisblock des Eintrags       */
        unsigned       off, prev;   /* Stelle, vorige (FFFFh = erster)     */
        unsigned char  raw[256];    /* Name wie gespeichert (UTF-8)        */
        unsigned       rawl;
    } ent;
    /* Schreiben (Stufe 1) */
    unsigned char rw;               /* schreibbar                          */
    unsigned char jtried;           /* Journal schon versucht              */
    /* ext3 schreibend (Stufe 3): Metadaten gehen durchs Journal */
    unsigned char jn;               /* Journal aktiv                       */
    unsigned char jbusy;            /* am Journal vorbei (Commit, Zustand) */
    unsigned char jdata;            /* Dateidaten: direkt an ihre Stelle   */
    unsigned char jsbw;             /* Journal-Superblock vor dem Commit   */
    unsigned      js_sel, js_n;     /* gesammelte Sektoren (DH_KSEG 64 KB) */
    unsigned      jrv_n;            /* Widerrufe dieser Transaktion        */
    unsigned char jrvall;           /* Kuerzen: alle Bloecke widerrufen    */
    unsigned long jmax, jfirst, jseq, jpos;
    unsigned char juuid[16];
    unsigned char jin[INO_COPY];    /* Journal-Inode                       */
    unsigned char dirty;            /* nicht sauber abgemeldet             */
    unsigned char err;              /* Schreibfehler im Auftrag            */
    unsigned char bpgsh;            /* Bloecke je Gruppe = 1 << bpgsh      */
    unsigned char hver, hsig;       /* htree: Hash-Art, mit Vorzeichen     */
    unsigned      isize;            /* Inode-Groesse                       */
    unsigned long nblk, ngrp, first_ino, rblk, nfino;
    unsigned long hseed[4];
    long          d_fblk, d_fino;   /* Zaehler bis Auftragsende            */
    unsigned long now;              /* Auftragszeit, UTC                   */
    unsigned long gen;              /* i_generation fuer neue Inodes       */
    unsigned long bm_sec, gd_sec;   /* Sektor im Puffer, 0 = keiner        */
    unsigned char bm_dirty, gd_dirty;
    unsigned char bm[512], gd[512]; /* Bitmap-, Deskriptorsektor           */
    unsigned char pb[3][512];       /* Kuerzen: Zeiger je Stufe            */
    unsigned char nm[256];          /* neuer Name (UTF-8)                  */
    unsigned      nml;
    char          wp[IFS_PATHLEN];  /* Elternpfad                          */
    struct tzr    tz;
    char          tzs[48];          /* TZ, aus der tz stammt               */
    unsigned long parent;
    struct cur    rc, fc;           /* READDIR, Suchen                     */
    unsigned long got;              /* bmap: zusammenhaengende Bloecke     */
    /* Puffer */
    unsigned long db_ino, db_fb;    /* welcher Verzeichnisblock in db      */
    unsigned long xb_blk;           /* welcher Extent-Block in xb          */
    FB            db;               /* 4 KB im Segment kseg (DH_KSEG)      */
    FB            xb;
    char          comp[IFS_NAMELEN], alias[13];
    char          np[IFS_PATHLEN];
    char          lt[IFS_PATHLEN];  /* Text eines Links                    */
    char          lw[IFS_PATHLEN];  /* Weg hinter einem Link               */
};
static struct st st_tab[NSLOT];
static struct st *S;

/* ext2-Partitionen, die wir selbst als "in Benutzung" gekennzeichnet haben
   (do_state): bei mehr Partitionen als Plaetzen haengt mount() sie neu ein
   und hielte das fehlende VALID-Bit sonst fuer einen Absturz - das Laufwerk
   waere bis zum Neustart nur noch lesbar */
#define NOWN 16
static struct { unsigned dev; unsigned long start; } own[NOWN];  /* start 0: frei */

static int own_is(unsigned dev, unsigned long start)
{
    unsigned k;
    for (k = 0; k < NOWN; k++)
        if (own[k].start == start && own[k].dev == dev)
            return 1;
    return 0;
}

static void own_set(unsigned dev, unsigned long start, int on)
{
    unsigned k;
    if (on && own_is(dev, start))
        return;
    for (k = 0; k < NOWN; k++)
        if (on ? !own[k].start : own[k].start == start && own[k].dev == dev) {
            own[k].dev = dev;
            own[k].start = on ? start : 0;
            return;
        }
}
static unsigned clock_;
static unsigned char ro_all;            /* /RO: alles nur lesend          */
static unsigned uid_new, gid_new;       /* /UID: /GID: fuer neue Dateien  */

/* Sektor (relativ zur Partition) in den DMA-Puffer - Schlafpunkt */
/* Stufe 3: Sammelpuffer - Tabelle der Sektoren bei 0, Daten ab 1 KB,
   Platz JS_MAX dient beim Ueberlauf als Ablage, Deskriptor dahinter */
#define JS_MAX   110
#define JSD(m, k) ((FB)MK_FP((m)->js_sel, 1024 + (k) * 512))
#define JS_TAB(m) ((unsigned long __far *)MK_FP((m)->js_sel, 0))
#define JRV_MAX  128                    /* Widerrufe je Transaktion       */
#define JRV_TAB(m) ((unsigned long __far *)MK_FP((m)->js_sel, 512))
#define JS_DESC(m) ((FB)MK_FP((m)->js_sel, 1024 + (JS_MAX + 1) * 512))

static int js_find(unsigned long sec)
{
    unsigned long __far *t = JS_TAB(S);
    unsigned i;
    for (i = 0; i < S->js_n; i++)
        if (t[i] == sec)
            return (int)i;
    return -1;
}

/* Das Modul hat den DMA-Puffer selbst gefuellt: der Kernel darf nicht
   mehr glauben, dort stehe noch der zuletzt gelesene Sektor (blk_read
   liest ihn sonst nicht neu) - Schlafpunkt */
static void dma_mine(void)
{
    struct st *me = S;
    devhlp(DH_BLKSYNC, 0, 1, 0);
    S = me;
}

static int rd(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (me->nsec && sec >= me->nsec)
        return -1;
    if (me->js_n && !me->jbusy && (r = js_find(sec)) >= 0) {
        far_cpy(dma(), JSD(me, r), 512);    /* Stufe 3: neuer Stand     */
        dma_mine();
        return 0;
    }
    r = devhlp(DH_BLKREAD, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    return r;
}

/* ganzen Block nach p (nah, im Platz) */
static int rd_blk(unsigned long blk, FB p)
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
    const unsigned char __far *n;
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
                const unsigned char __far *e = n + 12 + 12 * i;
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
static int j_replay(void);
static int j_sync(void);
static int j_commit(void);
static int j_mount(unsigned long jino);
static const char j_ok[] = "EXT.IFS: Journal nachgespielt\n";
static const char j_no[] = "EXT.IFS: Journal nicht nachgespielt (mit Linux e2fsck pr\x81" "fen) - nur lesend\n";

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
    /* fuers Schreiben (Stufe 1, docs/EXT-SCHREIBEN.md) */
    S->nblk = nblk;
    S->rblk = le32f(p + 8);
    S->nfino = le32f(p + 16);
    S->first_ino = le32f(p + 76) ? le32f(p + 84) : 11;
    S->gen = le32f(p + 48);
    S->isize = is;
    for (k = 0; k < 31 && (1UL << k) != le32f(p + 32); k++)
        ;
    S->bpgsh = (unsigned char)k;
    S->ngrp = nblk > S->first_data ?
              (nblk - S->first_data + (1UL << k) - 1) >> k : 0;
    for (k = 0; k < 4; k++)
        S->hseed[k] = le32f(p + 0xEC + 4 * k);
    S->hver = p[0xFC];
    S->hsig = !(p[0x160] & 2);              /* ohne Angabe: mit Vorzeichen */
    if ((inc & INC_RECOVER) && (le32f(p + 92) & CMP_JOURNAL) && !S->jtried) {
        S->jtried = 1;                      /* Stufe 2: nachspielen     */
        S->nsec = nblk << S->sh;
        S->nblk = nblk;
        k = j_replay();
        if ((int)k < 0)
            return -1;
        devhlp(DH_KLOG, 0, k ? (unsigned)j_no : (unsigned)j_ok,
               k ? sizeof(j_no) - 1 : sizeof(j_ok) - 1);
        if (!k)
            return mount();                 /* Superblock neu lesen     */
        if (rd(2))
            return -1;
        p = dma();
    }
    lb = p[58] | ((unsigned)p[59] << 8);    /* s_state: 1 sauber, 2 Fehler */
    if (own_is(S->dev, S->start))
        lb |= 1;                            /* von uns, Platz war vergeben */
    S->dirty = (unsigned char)((lb & 3) != 1);
    S->rw = (unsigned char)(!ro_all && !S->dirty && !(inc & ~INC_RW) &&
            le32f(p + 76) <= 1 &&
            !(le32f(p + 100) & ~RO_RW) && S->bpgsh < 31 && S->bpgsh &&
            (1UL << S->bpgsh) <= (8UL << S->bshift) && S->ngrp);
    S->jn = 0;
    if (S->rw && (le32f(p + 92) & CMP_JOURNAL)) {   /* ext3: Stufe 3   */
        nblk = le32f(p + 0xE0);             /* s_journal_inum           */
        S->rw = (unsigned char)(!le32f(p + 0xE8) && /* keine Waisen     */
                                j_mount(nblk) == 0);
    }
    S->bm_sec = S->gd_sec = 0;
    S->bm_dirty = S->gd_dirty = 0;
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
static unsigned long utc2loc(unsigned long u);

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
    to_fat(t ? utc2loc(t) : 0);
}

/* ---- Verzeichnisse ----------------------------------------------------- */
/* UTF-8 (p, l) -> ent.u/nlen, ent.name (Codepage), ent.lossy */
static void take_name(const unsigned char __far *p, unsigned l)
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
    unsigned off, rl, nl, prev;
    FB de;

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
        if (!off || c->lfb != fb)
            prev = 0xFFFF;
        else
            prev = c->loff;
        c->lfb = fb;
        c->loff = off;
        nl = de[6];
        if (!le32(de) || !nl || nl + 8 > rl)
            continue;
        if (c->dir == ROOT_INO && de[8] == '.' && (nl == 1 || (nl == 2 && de[9] == '.')))
            continue;                       /* Stamm: ohne . und ..     */
        S->ent.ino = le32(de);
        S->ent.fb = fb;
        S->ent.off = off;
        S->ent.prev = prev;
        for (S->ent.rawl = 0; S->ent.rawl < nl; S->ent.rawl++)
            S->ent.raw[S->ent.rawl] = de[8 + S->ent.rawl];
        take_name(de + 8, nl);
        return 0;
    }
}

static void cur_start(struct cur *c, unsigned long dir)
{
    c->dir = dir;
    c->pos = 0;
    c->n = 0;
    c->lfb = 0xFFFFFFFFUL;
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
#define W_FOLLOW 4                      /* auch dem letzten Teil folgen    */
#define LINK_MAX 16                     /* Kette von Links (Schleifen)     */

static int is_lnk(void)
{
    return (le16(S->in + I_MODE) & S_IFMT) == S_IFLNK;
}

/* Text des Links (Inode in S->in) nach S->lt: Codepage, '/' -> '\\'.
   Ueberschreibt den Namen in S->ent. -> 0 oder -1 */
static int link_text(void)
{
    const unsigned char __far *p;
    unsigned long b;
    unsigned l, i, j, k = 0, n;

    if (le32(S->in + I_SIZE) > 511 || !le32(S->in + I_SIZE))
        return -1;
    l = (unsigned)le32(S->in + I_SIZE);
    if (i_inline(S->in))
        p = S->in + I_BLOCK;
    else {
        b = bmap(S->in, 0);
        if (!b || b == 0xFFFFFFFFUL || rd(b << S->sh))
            return -1;
        p = dma();
    }
    for (i = 0; i < l; ) {
        if (p[i] == '/') {
            if (k >= IFS_PATHLEN - 1)
                return -1;
            S->lt[k++] = '\\';
            i++;
            continue;
        }
        for (j = i; j < l && p[j] != '/'; j++)
            ;
        take_name(p + i, j - i);
        for (n = 0; n < S->ent.nlen; n++) {
            if (k >= IFS_PATHLEN - 1)
                return -1;
            S->lt[k++] = S->ent.name[n];
        }
        i = j;
    }
    S->lt[k] = 0;
    return 0;
}

/* wie walk, ab Verzeichnis dir. Symbolischen Links folgt der Weg wie
   Linux: relativ zum Verzeichnis des Links, "/" = Stamm des Datentraegers.
   Den Teilen aus einem Link gehoert kein Name in S->np (tl Zeichen) */
static int walk_at(unsigned long dir, const char __far *path, int mode)
{
    unsigned i, k, p, tl = 0, at, hops = 0;
    int tilde;

    S->ent.ino = dir;
    S->parent = dir;
    if (rd_inode(dir, S->in, &S->in_no))
        return -1;
    for (i = 0; path[i] == '\\'; i++)
        ;
    while (path[i]) {
        if (!is_dir())
            return -1;
        tilde = 0;
        at = i;
        for (k = 0; path[i] && path[i] != '\\' && k < IFS_NAMELEN - 1; i++) {
            if (path[i] == '~')
                tilde = 1;
            S->comp[k++] = path[i];
        }
        S->comp[k] = 0;
        while (path[i] == '\\')
            i++;
        dir = S->ent.ino;
        if (S->comp[0] == '.' && (k == 1 || (k == 2 && S->comp[1] == '.' && dir == ROOT_INO)))
            continue;                       /* nur aus Links: ".", "/.."  */
        if (find(dir, S->comp, k, 0) && (!tilde || find(dir, S->comp, k, 1)))
            return -1;
        S->parent = dir;
        if ((mode & 3) && at >= tl) {
            const char *nm = S->ent.name;
            if ((mode & 3) == 2) {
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
        if (is_lnk() && (path[i] || (mode & W_FOLLOW))) {
            if (++hops > LINK_MAX || link_text())
                return -1;
            for (k = 0; S->lt[k]; k++)
                ;
            tl = i < tl ? k + 1 + tl - i : k;
            if (path[i]) {                  /* Rest dahinter             */
                if (k < IFS_PATHLEN - 1)
                    S->lt[k++] = '\\';
                for (p = i; path[p]; p++) {
                    if (k >= IFS_PATHLEN - 1)
                        return -1;
                    S->lt[k++] = path[p];
                }
                S->lt[k] = 0;
            }
            for (k = 0; (S->lw[k] = S->lt[k]) != 0; k++)
                ;
            path = S->lw;
            S->ent.ino = path[0] == '\\' ? ROOT_INO : dir;
            if (rd_inode(S->ent.ino, S->in, &S->in_no))
                return -1;
            for (i = 0; path[i] == '\\'; i++)
                ;
        }
    }
    return 0;
}

static int walk(const char __far *path, int mode)
{
    S->ent.nlen = 0;
    S->ent.name[0] = 0;
    S->np[0] = '\\';
    S->np[1] = 0;
    return walk_at(ROOT_INO, path, mode);
}

/* dem Link in S->in (steht im Verzeichnis dir) bis zum Ende folgen */
static int follow(unsigned long dir)
{
    unsigned k;
    if (link_text())
        return -1;
    for (k = 0; (S->lw[k] = S->lt[k]) != 0; k++)
        ;
    return walk_at(S->lw[0] == '\\' ? ROOT_INO : dir, S->lw, W_FOLLOW);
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
            /* fsdata gehoert mit IFS_F_TIME dem Kernel (Datum/Uhrzeit, 5701h) */
            if (f->cache_clus && !(f->flags & IFS_F_TIME) && fb >= f->cache_pos &&
                fb - f->cache_pos < f->cache_clus) {
                b = f->fsdata ? f->fsdata + (fb - f->cache_pos) : 0;
            } else {
                b = bmap(S->in, fb);
                if (b == 0xFFFFFFFFUL)
                    return;
                if (!(f->flags & IFS_F_TIME)) {
                    f->cache_pos = fb;
                    f->cache_clus = S->got;
                    f->fsdata = b;
                }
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
/* ==== Schreiben (Stufe 1, docs/EXT-SCHREIBEN.md) =========================
 * Was geschrieben wird, geht sofort auf die Platte (ueber den Blockcache
 * des Kernels); Bitmap- und Deskriptorsektor halten je einen Sektor bis
 * zum Wechsel oder Auftragsende, die Zaehler im Superblock kommen am
 * Auftragsende dazu - nach jedem Auftrag ist das Dateisystem stimmig.
 * Nur ext2 ohne Journal/ext4-Merkmale (S->rw, mount). */

static void put32(FB p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void put16(FB p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32f(unsigned char __far *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void mset0(FB d, unsigned n)
{
    while (n--)
        *d++ = 0;
}

static unsigned long mul16(unsigned long a, unsigned b)
{
    unsigned long r = 0;
    while (b) {
        if (b & 1)
            r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

/* DMA-Puffer auf Sektor sec - Schlafpunkt */
static int js_put(unsigned long sec);

static int wr(unsigned long sec)
{
    struct st *me = S;
    unsigned long lba = me->start + sec;
    int r;
    if (me->jn && !me->jbusy && !me->jdata && me->rw && sec < me->nsec) {
        r = js_put(sec);                    /* Metadaten: ins Journal   */
        dma_mine();
        return r;
    }
    if (!me->rw || sec >= me->nsec)
        r = -1;
    else
        r = devhlp(DH_BLKWRITE, (unsigned)(lba >> 16), me->dev, (unsigned)lba) ? -1 : 0;
    S = me;
    if (r)
        me->err = 1;
    return r;
}

static void dma_zero(void)
{
    unsigned char __far *p = dma();
    unsigned i;
    for (i = 0; i < 512; i++)
        p[i] = 0;
}

static int wr_from(unsigned long sec, const unsigned char __far *p)
{
    far_cpy(dma(), p, 512);
    return wr(sec);
}

/* Block aus p (nah, im Platz) schreiben */
static int wr_blk(unsigned long blk, const unsigned char __far *p)
{
    unsigned i, n = 1u << S->sh;
    for (i = 0; i < n; i++)
        if (wr_from((blk << S->sh) + i, p + i * 512))
            return -1;
    return 0;
}

static int zero_blk(unsigned long blk)
{
    unsigned i, n = 1u << S->sh;
    for (i = 0; i < n; i++) {
        dma_zero();
        if (wr((blk << S->sh) + i))
            return -1;
    }
    return 0;
}

/* ---- Zeit: Zeitzone (POSIX-TZ wie apps/tz.c, eigene Fassung) ---------- */
#define SCHALT(y)  (!((y) & 3) && ((y) % 100 || !((y) % 400)))
static char tz_buf[48];

static const char *tz_hms(const char *p, long *v)
{
    int neg = 0;
    long r = 0;
    unsigned x, f = 3600;
    if (*p == '+' || *p == '-')
        neg = *p++ == '-';
    for (;;) {
        for (x = 0; *p >= '0' && *p <= '9'; p++)
            x = x * 10 + (*p - '0');
        r += (long)mul16(x, f);
        if (*p != ':' || f == 1)
            break;
        p++;
        f /= 60;
    }
    *v = neg ? -r : r;
    return p;
}

static const char *tz_name(const char *p)
{
    if (*p == '<') {
        while (*p && *p != '>')
            p++;
        return *p ? p + 1 : p;
    }
    while ((*p | 32) >= 'a' && (*p | 32) <= 'z')
        p++;
    return p;
}

static const char *tz_rule(const char *p, int i)
{
    struct tzr *z = &S->tz;
    unsigned v;
    z->t[i] = 7200;
    if (*p++ != 'M')
        return 0;
    for (v = 0; *p >= '0' && *p <= '9'; p++)
        v = v * 10 + (*p - '0');
    z->m[i] = (unsigned char)v;
    if (*p++ != '.')
        return 0;
    z->w[i] = (unsigned char)(*p++ - '0');
    if (*p++ != '.')
        return 0;
    z->d[i] = (unsigned char)(*p++ - '0');
    if (*p == '/')
        p = tz_hms(p + 1, &z->t[i]);
    if (v < 1 || v > 12 || z->w[i] < 1 || z->w[i] > 5 || z->d[i] > 6)
        return 0;
    return p;
}

/* TZ der aufrufenden Sitzung holen, bei Aenderung neu zerlegen */
static void tz_fetch(void)
{
    struct tzr *z = &S->tz;
    const char *p;
    static long v;
    unsigned k;
    static const char cet[] = "CET-1CEST,M3.5.0,M10.5.0/3";
    if (!devhlp(DH_TZ, 0, (unsigned)tz_buf, sizeof(tz_buf)))
        for (k = 0; (tz_buf[k] = cet[k]) != 0; k++)
            ;
    for (k = 0; tz_buf[k] && tz_buf[k] == S->tzs[k]; k++)
        ;
    if (!tz_buf[k] && !S->tzs[k] && k)
        return;
    for (k = 0; (S->tzs[k] = tz_buf[k]) != 0; k++)
        ;
    p = tz_hms(tz_name(S->tzs), &v);
    z->std = -v;                            /* POSIX: Westen positiv     */
    z->has = 0;
    if (((*p | 32) >= 'a' && (*p | 32) <= 'z') || *p == '<') {
        p = tz_name(p);
        z->dst = z->std + 3600;
        if (*p && *p != ',') {
            p = tz_hms(p, &v);
            z->dst = -v;
        }
        if (*p == ',' && (p = tz_rule(p + 1, 0)) != 0 && *p == ',' && tz_rule(p + 1, 1))
            z->has = 1;
    }
}

/* Tage seit 1970 bis zum 1. des Monats m (1-12) im Jahr y */
static unsigned long days_to(unsigned y, unsigned m)
{
    unsigned long n = 0;
    unsigned k;
    for (k = 1970; k < y; k++)
        n += SCHALT(k) ? 366 : 365;
    for (k = 0; k + 1 < m; k++)
        n += mdays[k] + (k == 1 && SCHALT(y));
    return n;
}

/* Wechsel i im Jahr y, Ortszeit-Sekunden seit 1970 ohne Versatz */
static unsigned long rule_at(unsigned y, int i)
{
    struct tzr *z = &S->tz;
    unsigned long d0 = days_to(y, z->m[i]);
    unsigned wd, day, ml;
    udivmod(d0 + 4, 7);                     /* 1.1.1970 war Donnerstag   */
    wd = (unsigned)dm_rem;
    day = (z->d[i] + 7 - wd) % 7 + 1 + (z->w[i] - 1) * 7;
    ml = mdays[z->m[i] - 1] + (z->m[i] == 2 && SCHALT(y));
    while (day > ml)
        day -= 7;
    return (mul16(d0 + day - 1, 43200U) << 1) + z->t[i];
}

/* Versatz Ortszeit - UTC zur UTC-Zeit u */
static long tz_off(unsigned long u)
{
    struct tzr *z = &S->tz;
    unsigned long b, e;
    unsigned y;
    if (!z->has)
        return z->std;
    to_fat(u + z->std);
    y = 1980 + (g_date >> 9);
    b = rule_at(y, 0) - z->std;
    e = rule_at(y, 1) - z->dst;
    if (b < e ? (u >= b && u < e) : (u >= b || u < e))
        return z->dst;
    return z->std;
}

static unsigned long utc2loc(unsigned long u)
{
    return u + tz_off(u);
}

static unsigned long loc2utc(unsigned long l)
{
    unsigned long u = l - S->tz.std;
    return l - tz_off(u);
}

/* FAT-Datum << 16 | Uhrzeit (Ortszeit) -> Sekunden seit 1970, UTC */
static unsigned long from_fat(unsigned long ft)
{
    unsigned date = (unsigned)(ft >> 16), tm = (unsigned)ft;
    unsigned m = (date >> 5) & 15, d = date & 31;
    if (!date)
        return 0;
    if (m < 1 || m > 12)
        m = 1;
    if (!d)
        d = 1;
    return loc2utc((mul16(days_to(1980 + (date >> 9), m) + d - 1, 43200) << 1) +
                   mul16(tm >> 11, 3600) + ((tm >> 5) & 63) * 60U + (tm & 31) * 2U);
}

/* Zeit t (UTC) in Feld off, Epoche ins _extra-Feld xo (wenn vorhanden) */
static void put_time(unsigned char *in, unsigned off, unsigned xo, unsigned long t)
{
    put32(in + off, t);
    if (S->isize > 128 && le16(in + I_XISIZE) >= xo + 4 - 128)
        put32(in + xo, t >= 0x80000000UL ? 1 : 0);  /* Epoche 1 ab 2038  */
}

/* ---- Bitmap- und Deskriptorsektor ------------------------------------- */
static int bm_flush(void)
{
    if (S->bm_dirty && wr_from(S->bm_sec, S->bm))
        return -1;
    S->bm_dirty = 0;
    return 0;
}

static int bm_load(unsigned long sec)
{
    if (S->bm_sec == sec)
        return 0;
    if (bm_flush())
        return -1;
    S->bm_sec = 0;
    if (rd(sec))
        return -1;
    far_cpy(S->bm, dma(), 512);
    S->bm_sec = sec;
    return 0;
}

static int gd_flush(void)
{
    if (S->gd_dirty && wr_from(S->gd_sec, S->gd))
        return -1;
    S->gd_dirty = 0;
    return 0;
}

/* Deskriptor der Gruppe g in S->gd -> Zeiger darauf, 0 = Fehler */
static unsigned char *gd_get(unsigned long g)
{
    unsigned long off = g << S->dshift, sec;
    sec = ((S->first_data + 1) << S->sh) + (off >> 9);
    if (S->gd_sec != sec) {
        if (gd_flush())
            return 0;
        S->gd_sec = 0;
        if (rd(sec))
            return 0;
        far_cpy(S->gd, dma(), 512);
        S->gd_sec = sec;
    }
    return S->gd + ((unsigned)off & 511);
}

/* 16-Bit-Zaehler im Deskriptor um d aendern (12 Bloecke, 14 Inodes,
   16 Verzeichnisse) */
static int gd_add(unsigned long g, unsigned fld, int d)
{
    unsigned char *p = gd_get(g);
    if (!p)
        return -1;
    put16(p + fld, le16(p + fld) + d);
    S->gd_dirty = 1;
    return 0;
}

/* Bit n der Bitmap ab Block bb: v = 1 setzen, 0 loeschen, 2 nur lesen
   -> alter Wert, -1 Fehler */
static int bm_bit(unsigned long bb, unsigned long n, int v)
{
    unsigned i;
    unsigned char m;
    int old;
    if (bm_load((bb << S->sh) + (n >> 12)))
        return -1;
    i = (unsigned)(n >> 3) & 511;
    m = (unsigned char)(1 << ((unsigned)n & 7));
    old = (S->bm[i] & m) != 0;
    if (v == 2 || old == v)
        return old;
    if (v)
        S->bm[i] |= m;
    else
        S->bm[i] &= (unsigned char)~m;
    S->bm_dirty = 1;
    return old;
}

/* erstes freies Bit ab n (unter lim) -> Nummer, lim = keins, FFFFFFFF Fehler */
static unsigned long bm_find(unsigned long bb, unsigned long n, unsigned long lim)
{
    unsigned i;
    while (n < lim) {
        if (bm_load((bb << S->sh) + (n >> 12)))
            return 0xFFFFFFFFUL;
        i = (unsigned)(n >> 3) & 511;
        if (!(n & 7) && S->bm[i] == 0xFF && n + 8 <= lim) {
            n += 8;
            continue;
        }
        if (!(S->bm[i] & (1 << ((unsigned)n & 7))))
            return n;
        n++;
    }
    return lim;
}

/* ---- Bloecke belegen/freigeben ---------------------------------------- */
static unsigned long blk_alloc(unsigned long goal)
{
    unsigned long g, bit, lim, n, k, bb;
    unsigned char *p;

    if ((long)S->nfree + S->d_fblk <= (long)S->rblk)
        return 0;                               /* Reserve fuer root   */
    if (goal < S->first_data || goal >= S->nblk)
        goal = S->first_data;
    g = (goal - S->first_data) >> S->bpgsh;
    bit = (goal - S->first_data) & ((1UL << S->bpgsh) - 1);
    for (k = 0; k <= S->ngrp; k++) {
        p = gd_get(g);
        if (!p)
            return 0;
        if (le16(p + 12)) {
            bb = le32(p);
            lim = S->nblk - S->first_data - (g << S->bpgsh);
            if (lim > (1UL << S->bpgsh))
                lim = 1UL << S->bpgsh;
            n = bm_find(bb, bit, lim);
            if (n == 0xFFFFFFFFUL)
                return 0;
            if (n < lim) {
                if (bm_bit(bb, n, 1) < 0 || gd_add(g, 12, -1))
                    return 0;
                S->d_fblk--;
                return S->first_data + (g << S->bpgsh) + n;
            }
        }
        bit = 0;
        if (++g >= S->ngrp)
            g = 0;
    }
    return 0;
}

static int j_commit(void);
static int blk_free_(unsigned long b);

/* Block freigeben; meta: war Metadatum (stand evtl. im Journal) - dann
   ein Widerruf in die Transaktion, damit Nachspielen ihn nicht ueber
   eine spaetere Verwendung als Dateidaten schreibt (Stufe 3) */
static int blk_free(unsigned long b, int meta)
{
    unsigned long __far *t;
    unsigned i;
    if (blk_free_(b))
        return -1;
    if (!S->jn || !(meta || S->jrvall))
        return 0;
    t = JRV_TAB(S);
    for (i = 0; i < S->jrv_n; i++)
        if (t[i] == b)
            return 0;
    if (S->jrv_n >= JRV_MAX && j_commit())
        return -1;
    t = JRV_TAB(S);
    t[S->jrv_n++] = b;
    return 0;
}

static int blk_free_(unsigned long b)
{
    unsigned long g;
    unsigned char *p;
    int o;
    if (b < S->first_data || b >= S->nblk)
        return -1;
    g = (b - S->first_data) >> S->bpgsh;
    p = gd_get(g);
    if (!p)
        return -1;
    o = bm_bit(le32(p), (b - S->first_data) & ((1UL << S->bpgsh) - 1), 0);
    if (o < 0)
        return -1;
    if (o) {
        if (gd_add(g, 12, 1))
            return -1;
        S->d_fblk++;
    }
    return 0;
}

/* ---- Inodes ------------------------------------------------------------ */
/* Sektor und Stelle des Inodes ino */
static unsigned long ino_sec(unsigned long ino, unsigned *at)
{
    unsigned long g, idx, off;
    unsigned char *p;
    g = udivmod(ino - 1, S->ipg);
    idx = dm_rem;
    p = gd_get(g);
    if (!p)
        return 0;
    off = idx << S->ishift;
    *at = (unsigned)off & 511;
    return (le32(p + 8) << S->sh) + (off >> 9);
}

static int wr_inode(unsigned long ino, const unsigned char *buf)
{
    unsigned long sec;
    static unsigned at;
    unsigned n = S->isize < INO_COPY ? S->isize : INO_COPY;
    sec = ino_sec(ino, &at);
    if (!sec || rd(sec))
        return -1;
    far_cpy(dma() + at, buf, n);
    if (wr(sec))
        return -1;
    if (S->in_no == ino && buf != S->in)
        S->in_no = 0;
    if (S->din_no == ino && buf != S->din)
        S->din_no = 0;
    return 0;
}

/* freien Inode belegen: Dateien bei ihrem Verzeichnis, Verzeichnisse in
   einer Gruppe mit ueberdurchschnittlich vielen freien Inodes */
static unsigned long ino_alloc(unsigned long dir, int isdir)
{
    unsigned long g, k, n, avg, lim;
    unsigned char *p;
    int pass;

    if ((long)S->nfino + S->d_fino <= 0)
        return 0;
    avg = udivmod((unsigned long)((long)S->nfino + S->d_fino), S->ngrp);
    g = udivmod(dir - 1, S->ipg);
    for (pass = isdir ? 0 : 1; pass < 2; pass++)
        for (k = 0; k < S->ngrp; k++, g = g + 1 >= S->ngrp ? 0 : g + 1) {
            p = gd_get(g);
            if (!p)
                return 0;
            if (!le16(p + 14) || (!pass && le16(p + 14) < avg))
                continue;
            lim = S->ipg;
            n = bm_find(le32(p + 4), 0, lim);
            if (n == 0xFFFFFFFFUL)
                return 0;
            if (n >= lim)
                continue;
            n += mul16(S->ipg, (unsigned)g) + 1;
            if (n < S->first_ino) {             /* reservierte: belegt */
                n = bm_find(le32(p + 4), S->first_ino - 1, lim);
                if (n >= lim)
                    continue;
                n += mul16(S->ipg, (unsigned)g) + 1;
            }
            if (bm_bit(le32(p + 4), n - 1 - mul16(S->ipg, (unsigned)g), 1) < 0 ||
                gd_add(g, 14, -1) || (isdir && gd_add(g, 16, 1)))
                return 0;
            S->d_fino--;
            return n;
        }
    return 0;
}

static int ino_free(unsigned long ino, int isdir)
{
    unsigned long g = udivmod(ino - 1, S->ipg), idx = dm_rem;
    unsigned char *p = gd_get(g);
    int o;
    if (!p)
        return -1;
    o = bm_bit(le32(p + 4), idx, 0);
    if (o < 0)
        return -1;
    if (o) {
        if (gd_add(g, 14, 1) || (isdir && gd_add(g, 16, -1)))
            return -1;
        S->d_fino++;
    }
    return 0;
}

/* neuen Inode in buf aufbauen */
static void ino_init(unsigned char *buf, unsigned mode, unsigned links)
{
    mset0(buf, INO_COPY);
    put16(buf + I_MODE, mode);
    put16(buf + I_UID, uid_new);
    put16(buf + I_GID, gid_new);
    put16(buf + I_LINKS, links);
    put32(buf + I_GEN, ++S->gen);
    if (S->isize >= 160)
        put16(buf + I_XISIZE, 32);
    put_time(buf, I_ATIME, I_ATIMEX, S->now);
    put_time(buf, I_CTIME, I_CTIMEX, S->now);
    put_time(buf, I_MTIME, I_MTIMEX, S->now);
    if (S->isize >= 160)
        put_time(buf, I_CRTIME, I_CRTIME + 4, S->now);
}

static void blocks_add(unsigned char *in, long n)
{
    put32(in + I_BLOCKS, le32(in + I_BLOCKS) + (n << S->sh));
}

/* ---- Bloecke einer Datei anlegen / kappen ------------------------------ */
/* Zeiger idx im indirekten Block blk setzen */
static int ptr_set(unsigned long blk, unsigned long idx, unsigned long v)
{
    unsigned long sec = (blk << S->sh) + (idx >> 7);
    if (rd(sec))
        return -1;
    put32f(dma() + 4 * ((unsigned)idx & 127), v);
    return wr(sec);
}

/* neuen Block fuer Zeiger: belegt und genullt */
static unsigned long blk_new(unsigned char *in, unsigned long goal)
{
    unsigned long b = blk_alloc(goal);
    if (!b)
        return 0;
    if (zero_blk(b)) {
        blk_free(b, 1);
        return 0;
    }
    blocks_add(in, 1);
    return b;
}

/* Dateiblock fb der Datei in (ext2-Zeiger) belegen -> Block, 0 = voll
   oder Fehler; in wird geaendert (Aufrufer schreibt den Inode) */
static unsigned long map_alloc(unsigned char *in, unsigned long fb, unsigned long goal)
{
    unsigned long per, b, t, idx[3];
    unsigned pshift = S->bshift - 2, lv, k, slot;

    if (fb < 12) {
        b = blk_alloc(goal);
        if (!b)
            return 0;
        put32(in + I_BLOCK + 4 * (unsigned)fb, b);
        blocks_add(in, 1);
        return b;
    }
    fb -= 12;
    per = 1UL << pshift;
    if (fb < per) {
        lv = 1;
        slot = 48;
    } else if ((fb -= per) < (per << pshift)) {
        lv = 2;
        slot = 52;
    } else {
        fb -= per << pshift;
        lv = 3;
        slot = 56;
    }
    for (k = 0; k < lv; k++)
        idx[k] = (fb >> (pshift * (lv - 1 - k))) & (per - 1);
    t = le32(in + I_BLOCK + slot);
    if (!t) {
        t = blk_new(in, goal);
        if (!t)
            return 0;
        put32(in + I_BLOCK + slot, t);
    }
    for (k = 0; k < lv; k++) {
        b = ind(t, idx[k]);
        if (!b) {
            b = k + 1 < lv ? blk_new(in, t + 1) : blk_alloc(goal);
            if (!b)
                return 0;
            if (k + 1 == lv)
                blocks_add(in, 1);
            if (ptr_set(t, idx[k], b))
                return 0;
        }
        t = b;
    }
    return t;
}

/* Teilbaum unter blk (Stufe lv, 1 = Eintraege sind Datenbloecke) ab
   Index start (in Datenbloecken, relativ) kappen -> 1 = blk ganz frei */
static int cut(unsigned char *in, unsigned long blk, unsigned lv, unsigned long start)
{
    unsigned pshift = S->bshift - 2, ns = 1u << S->sh, k, j, sh = pshift * (lv - 1);
    unsigned long i0 = start >> sh, i, v, sub;
    unsigned char *pb = S->pb[lv - 1];
    int ch;

    for (k = (unsigned)(i0 >> 7); k < ns; k++) {
        if (rd((blk << S->sh) + k))
            return -1;
        far_cpy(pb, dma(), 512);
        ch = 0;
        for (j = 0; j < 128; j++) {
            i = ((unsigned long)k << 7) + j;
            if (i < i0)
                continue;
            v = le32(pb + 4 * j);
            if (!v)
                continue;
            sub = i == i0 ? start & ((1UL << sh) - 1) : 0;
            if (lv == 1 || cut(in, v, lv - 1, sub) == 1) {
                if (blk_free(v, lv > 1))
                    return -1;
                blocks_add(in, -1);
                put32(pb + 4 * j, 0);
                ch = 1;
            }
            pb = S->pb[lv - 1];             /* (S kann gewechselt sein) */
        }
        if (ch && wr_from((blk << S->sh) + k, pb))
            return -1;
    }
    return start == 0;
}

/* alle Dateibloecke ab keep freigeben (in wird geaendert) */
static int trunc_do(unsigned char *in, unsigned long keep, unsigned pshift, unsigned long per);

static int trunc_blocks(unsigned char *in, unsigned long keep)
{
    unsigned pshift = S->bshift - 2;
    unsigned long per = 1UL << pshift;
    int r;

    if (i_inline(in))
        return 0;                           /* kurzer Verweis: keine Bloecke */
    /* Verzeichnisse, Verweise: alle Bloecke liefen durchs Journal */
    S->jrvall = (unsigned char)((le16(in + I_MODE) & S_IFMT) != S_IFREG);
    r = trunc_do(in, keep, pshift, per);
    S->jrvall = 0;
    return r;
}

static int trunc_do(unsigned char *in, unsigned long keep, unsigned pshift, unsigned long per)
{
    unsigned long b, base = 12, span;
    unsigned k;
    int r;

    for (k = (unsigned)(keep < 12 ? keep : 12); k < 12; k++) {
        b = le32(in + I_BLOCK + 4 * k);
        if (b) {
            if (blk_free(b, 0))
                return -1;
            blocks_add(in, -1);
            put32(in + I_BLOCK + 4 * k, 0);
        }
    }
    for (k = 0; k < 3; k++) {
        span = per << (pshift * k);
        b = le32(in + I_BLOCK + 48 + 4 * k);
        if (b && keep < base + span) {
            r = cut(in, b, k + 1, keep > base ? keep - base : 0);
            if (r < 0)
                return -1;
            if (r == 1) {
                if (blk_free(b, 1))
                    return -1;
                blocks_add(in, -1);
                put32(in + I_BLOCK + 48 + 4 * k, 0);
            }
        }
        base += span;
    }
    return 0;
}

/* EA-Block freigeben (Referenzzaehler) */
static int acl_free(unsigned char *in)
{
    unsigned long b = le32(in + I_ACL), n;
    if (!b)
        return 0;
    if (rd(b << S->sh))
        return -1;
    n = le32f(dma() + 4);
    if (le32f(dma()) == 0xEA020000UL && n > 1) {
        put32f(dma() + 4, n - 1);
        if (wr(b << S->sh))
            return -1;
    } else if (blk_free(b, 1))
        return -1;
    blocks_add(in, -1);
    put32(in + I_ACL, 0);
    return 0;
}

/* ---- htree (dir_index) ------------------------------------------------- */
static unsigned long rol(unsigned long x, unsigned s)
{
    return (x << s) | (x >> (32 - s));
}

/* Name -> 32-Bit-Woerter wie str2hashbuf (num Woerter ab p) */
static void hbuf(const unsigned char *p, unsigned len, unsigned long *out, int num)
{
    unsigned long pad, val;
    unsigned i;
    long c;
    pad = (unsigned long)len | ((unsigned long)len << 8);
    pad |= pad << 16;
    val = pad;
    if (len > (unsigned)num * 4)
        len = num * 4;
    for (i = 0; i < len; i++) {
        c = S->hsig ? (long)(signed char)p[i] : (long)p[i];
        val = (unsigned long)c + (val << 8);
        if ((i & 3) == 3) {
            *out++ = val;
            val = pad;
            num--;
        }
    }
    if (--num >= 0)
        *out++ = val;
    while (--num >= 0)
        *out++ = pad;
}

#define HF(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define HG(x, y, z) (((x) & (y)) + (((x) ^ (y)) & (z)))
#define HH(x, y, z) ((x) ^ (y) ^ (z))
#define HR(f, a, b, c, d, x, s) a = rol(a + f(b, c, d) + (x), s)

static void hmd4(unsigned long *bf, const unsigned long *x)
{
    unsigned long a = bf[0], b = bf[1], c = bf[2], d = bf[3];
    const unsigned long K2 = 0x5A827999UL, K3 = 0x6ED9EBA1UL;
    HR(HF, a, b, c, d, x[0], 3);  HR(HF, d, a, b, c, x[1], 7);
    HR(HF, c, d, a, b, x[2], 11); HR(HF, b, c, d, a, x[3], 19);
    HR(HF, a, b, c, d, x[4], 3);  HR(HF, d, a, b, c, x[5], 7);
    HR(HF, c, d, a, b, x[6], 11); HR(HF, b, c, d, a, x[7], 19);
    HR(HG, a, b, c, d, x[1] + K2, 3);  HR(HG, d, a, b, c, x[3] + K2, 5);
    HR(HG, c, d, a, b, x[5] + K2, 9);  HR(HG, b, c, d, a, x[7] + K2, 13);
    HR(HG, a, b, c, d, x[0] + K2, 3);  HR(HG, d, a, b, c, x[2] + K2, 5);
    HR(HG, c, d, a, b, x[4] + K2, 9);  HR(HG, b, c, d, a, x[6] + K2, 13);
    HR(HH, a, b, c, d, x[3] + K3, 3);  HR(HH, d, a, b, c, x[7] + K3, 9);
    HR(HH, c, d, a, b, x[2] + K3, 11); HR(HH, b, c, d, a, x[6] + K3, 15);
    HR(HH, a, b, c, d, x[1] + K3, 3);  HR(HH, d, a, b, c, x[5] + K3, 9);
    HR(HH, c, d, a, b, x[0] + K3, 11); HR(HH, b, c, d, a, x[4] + K3, 15);
    bf[0] += a; bf[1] += b; bf[2] += c; bf[3] += d;
}

static void htea(unsigned long *bf, const unsigned long *x)
{
    unsigned long sum = 0, b0 = bf[0], b1 = bf[1];
    unsigned n = 16;
    do {
        sum += 0x9E3779B9UL;
        b0 += ((b1 << 4) + x[0]) ^ (b1 + sum) ^ ((b1 >> 5) + x[1]);
        b1 += ((b0 << 4) + x[2]) ^ (b0 + sum) ^ ((b0 >> 5) + x[3]);
    } while (--n);
    bf[0] += b0;
    bf[1] += b1;
}

/* c * 7152373 (6D22F5h) ohne 32-Bit-Multiplikation */
static unsigned long m7152373(long c)
{
    unsigned long r;
    unsigned u = (unsigned)(c < 0 ? -c : c);
    r = ((unsigned long)(u * 0x6DU) << 16) + mul16(u, 0x22F5U);
    return c < 0 ? 0UL - r : r;
}

static unsigned long dx_hash(const unsigned char *p, unsigned len, unsigned ver)
{
    static unsigned long bf[4], x[8];       /* (keine Adressen auf SS) */
    unsigned long h, h0 = 0x12A3FE2DUL, h1 = 0x37ABE8F9UL;
    unsigned i;
    int any = 0;
    for (i = 0; i < 4; i++) {
        bf[i] = S->hseed[i];
        any |= bf[i] != 0;
    }
    if (!any) {
        bf[0] = 0x67452301UL; bf[1] = 0xEFCDAB89UL;
        bf[2] = 0x98BADCFEUL; bf[3] = 0x10325476UL;
    }
    if (ver == 0) {                         /* legacy                  */
        for (i = 0; i < len; i++) {
            h = h1 + (h0 ^ m7152373(S->hsig ? (long)(signed char)p[i] : (long)p[i]));
            if (h & 0x80000000UL)
                h -= 0x7FFFFFFFUL;
            h1 = h0;
            h0 = h;
        }
        h = h0 << 1;
    } else if (ver == 1) {                  /* half_md4                */
        for (;;) {
            hbuf(p, len, x, 8);
            hmd4(bf, x);
            if (len <= 32)
                break;
            len -= 32;
            p += 32;
        }
        h = bf[1];
    } else {                                /* tea                     */
        for (;;) {
            hbuf(p, len, x, 4);
            htea(bf, x);
            if (len <= 16)
                break;
            len -= 16;
            p += 16;
        }
        h = bf[0];
    }
    h &= ~1UL;
    if (h == 0xFFFFFFFEUL)
        h = 0xFFFFFFFCUL;
    return h;
}

/* Blatt des htree-Verzeichnisses (Inode in S->din) fuer Hash h ->
   logischer Block, FFFFFFFF = Index nicht verstanden */
static unsigned long dx_leaf(void)
{
    unsigned long b, lb = 0, h;
    FB q;
    unsigned lev, levels, cnt, i, at = 32;

    b = bmap(S->din, 0);
    if (!b || b == 0xFFFFFFFFUL || rd_blk(b, S->xb))
        return 0xFFFFFFFFUL;
    S->xb_blk = 0;
    q = S->xb;
    if (le32(q + 24) || q[28] > 2 || q[29] != 8 || q[30] > 2)
        return 0xFFFFFFFFUL;
    levels = q[30];
    h = dx_hash(S->nm, S->nml, q[28]);
    for (lev = 0;; lev++) {
        cnt = le16(q + at + 2);
        if (!cnt || cnt > le16(q + at))
            return 0xFFFFFFFFUL;
        for (i = 1; i < cnt && le32(q + at + 8 * i) <= h; i++)
            ;
        lb = le32(q + at + 8 * (i - 1) + 4) & 0x0FFFFFFFUL;
        if (lev == levels)
            return lb;
        b = bmap(S->din, lb);
        if (!b || b == 0xFFFFFFFFUL || rd_blk(b, S->xb))
            return 0xFFFFFFFFUL;
        S->xb_blk = 0;
        at = 8;
    }
}

/* ---- Verzeichniseintraege --------------------------------------------- */
/* Verzeichnisblock fb (Inode dir in S->din) nach S->db */
static long db_load(unsigned long dir, unsigned long fb)
{
    unsigned long b;
    if (S->db_ino == dir && S->db_fb == fb)
        return (long)bmap(S->din, fb);
    S->db_ino = 0;
    b = bmap(S->din, fb);
    if (!b || b == 0xFFFFFFFFUL || rd_blk(b, S->db))
        return -1;
    S->db_ino = dir;
    S->db_fb = fb;
    return (long)b;
}

/* Eintrag (S->nm, S->nml, ino, ft) in Block fb einfuegen -> 1 eingefuegt,
   0 kein Platz, -1 Fehler */
static int try_blk(unsigned long dir, unsigned long fb, unsigned long ino, unsigned char ft)
{
    unsigned need = (8 + S->nml + 3) & ~3u, bs = 1u << S->bshift, off = 0, rl, used;
    FB de;
    long b = db_load(dir, fb);
    if (b < 0)
        return -1;
    while (off + 8 <= bs) {
        de = S->db + off;
        rl = le16(de + 4);
        if (rl < 8 || (rl & 3) || off + rl > bs)
            return -1;
        used = le32(de) ? (8 + de[6] + 3) & ~3u : 0;
        if (rl >= used + need) {
            if (used) {
                put16(de + 4, used);
                de += used;
                rl -= used;
            }
            put32(de, ino);
            put16(de + 4, rl);
            de[6] = (unsigned char)S->nml;
            de[7] = ft;
            for (used = 0; used < S->nml; used++)
                de[8 + used] = S->nm[used];
            return wr_blk((unsigned long)b, S->db) ? -1 : 1;
        }
        off += rl;
    }
    return 0;
}

/* Verzeichnis geaendert: mtime/ctime setzen (wie Linux) */
static int dir_touch(unsigned long dir)
{
    if (rd_inode(dir, S->din, &S->din_no))
        return IFS_ERR;
    put_time(S->din, I_MTIME, I_MTIMEX, S->now);
    put_time(S->din, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(dir, S->din) ? IFS_ERR : 0;
}

/* Name S->nm in Verzeichnis dir eintragen */
static int dir_add(unsigned long dir, unsigned long ino, unsigned char ft)
{
    unsigned long nb, fb, b, lb;
    unsigned bs = 1u << S->bshift;
    int k;

    if (rd_inode(dir, S->din, &S->din_no))
        return IFS_ERR;
    nb = i_size(S->din) >> S->bshift;
    if (le32(S->din + I_FLAGS) & IF_INDEX) {
        lb = dx_leaf();
        if (lb != 0xFFFFFFFFUL && lb < nb) {
            k = try_blk(dir, lb, ino, ft);
            if (k)
                return k < 0 ? IFS_ERR : dir_touch(dir);
        }
        /* Blatt voll: Index aufgeben (Linux liest das Verzeichnis dann
           linear, e2fsck -D baut ihn neu) */
        if (rd_inode(dir, S->din, &S->din_no))
            return IFS_ERR;
        put32(S->din + I_FLAGS, le32(S->din + I_FLAGS) & ~IF_INDEX);
        if (wr_inode(dir, S->din))
            return IFS_ERR;
    }
    for (fb = 0; fb < nb; fb++) {
        k = try_blk(dir, fb, ino, ft);
        if (k)
            return k < 0 ? IFS_ERR : dir_touch(dir);
    }
    /* neuer Block hinten */
    if (rd_inode(dir, S->din, &S->din_no))
        return IFS_ERR;
    b = nb ? bmap(S->din, nb - 1) : 0;
    b = map_alloc(S->din, nb, b ? b + 1 : 0);
    if (!b)                                 /* (Block fuer Zeiger: do_write) */
        return S->err || wr_inode(dir, S->din) ? IFS_ERR : IFS_FULL;
    S->db_ino = 0;
    mset0(S->db, bs);
    put32(S->db, ino);
    put16(S->db + 4, bs);
    S->db[6] = (unsigned char)S->nml;
    S->db[7] = ft;
    for (k = 0; k < (int)S->nml; k++)
        S->db[8 + k] = S->nm[k];
    if (wr_blk(b, S->db))
        return IFS_ERR;
    put32(S->din + I_SIZE, (nb + 1) << S->bshift);
    put_time(S->din, I_MTIME, I_MTIMEX, S->now);
    put_time(S->din, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(dir, S->din) ? IFS_ERR : 0;
}

/* gefundenen Eintrag (S->ent im Verzeichnis dir) entfernen */
static int dir_del(unsigned long dir)
{
    FB de, pv;
    long b;
    if (rd_inode(dir, S->din, &S->din_no))
        return IFS_ERR;
    b = db_load(dir, S->ent.fb);
    if (b < 0)
        return IFS_ERR;
    de = S->db + S->ent.off;
    if (S->ent.prev != 0xFFFF) {
        pv = S->db + S->ent.prev;
        put16(pv + 4, le16(pv + 4) + le16(de + 4));
    } else
        put32(de, 0);
    if (wr_blk((unsigned long)b, S->db))
        return IFS_ERR;
    put_time(S->din, I_MTIME, I_MTIMEX, S->now);
    put_time(S->din, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(dir, S->din) ? IFS_ERR : 0;
}

/* Eintrag mit Inode ino und Rohnamen (raw) in dir wiederfinden -> 0 */
static int find_raw(unsigned long dir, unsigned long ino, const unsigned char *raw, unsigned rl)
{
    unsigned i;
    cur_start(&S->fc, dir);
    while (dir_next(&S->fc) == 0) {
        if (S->ent.ino != ino || S->ent.rawl != rl)
            continue;
        for (i = 0; i < rl && S->ent.raw[i] == raw[i]; i++)
            ;
        if (i == rl)
            return 0;
    }
    return -1;
}

/* Verweiszaehler des Inodes ino um d aendern */
static int links_add(unsigned long ino, int d)
{
    if (rd_inode(ino, S->din, &S->din_no))
        return -1;
    put16(S->din + I_LINKS, le16(S->din + I_LINKS) + d);
    put_time(S->din, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(ino, S->din);
}

/* Pfad zerlegen: Eltern -> S->wp, letzter Teil -> S->comp (gross) und
   S->nm (UTF-8 in Originalschreibung aus orig); Eltern durchlaufen ->
   Inode in S->ent.ino */
static int split_path(const char __far *p, const char __far *orig)
{
    unsigned i, l = 0, k, u, j, ol;
    static char on[IFS_NAMELEN];

    for (i = 0; p[i] && i < IFS_PATHLEN - 1; i++) {
        S->wp[i] = p[i];
        if (p[i] == '\\')
            l = i;
    }
    S->wp[i] = 0;
    if (S->wp[l] != '\\' || !S->wp[l + 1])
        return IFS_ERR;
    for (k = 0; S->wp[l + 1 + k] && k < IFS_NAMELEN - 1; k++)
        S->comp[k] = S->wp[l + 1 + k];
    S->comp[k] = 0;
    S->wp[l ? l : 1] = 0;
    for (i = 0; orig[i] && i < IFS_NAMELEN - 1; i++)
        on[i] = orig[i];
    on[i] = 0;
    ol = i;
    if (S->comp[0] == '.' && (k == 1 || (k == 2 && S->comp[1] == '.')))
        return IFS_ERR;
    cp_fetch();
    j = 0;
    for (i = 0; i < k; i++) {
        u = cp2uni((unsigned char)((ol == k && cp_eq(on, k, S->comp, k)) ? on[i] : S->comp[i]));
        if (u < ' ' || u == '/')
            return IFS_ERR;
        if (u < 0x80)
            S->nm[j++] = (unsigned char)u;
        else if (u < 0x800) {
            S->nm[j++] = (unsigned char)(0xC0 | (u >> 6));
            S->nm[j++] = (unsigned char)(0x80 | (u & 63));
        } else {
            S->nm[j++] = (unsigned char)(0xE0 | (u >> 12));
            S->nm[j++] = (unsigned char)(0x80 | ((u >> 6) & 63));
            S->nm[j++] = (unsigned char)(0x80 | (u & 63));
        }
        if (j > 252)
            return IFS_ERR;
    }
    S->nml = j;
    if (walk(S->wp, W_FOLLOW) || !is_dir())
        return IFS_ERR;
    for (i = 0; i < k; i++)                 /* walk braucht S->comp mit */
        S->comp[i] = p[l + 1 + i];
    S->comp[k] = 0;
    return 0;
}

/* letzten Teil (S->comp) im Verzeichnis dir suchen -> 0 gefunden (S->in) */
static int find_last(unsigned long dir)
{
    unsigned k, t = 0;
    for (k = 0; S->comp[k]; k++)
        if (S->comp[k] == '~')
            t = 1;
    if (find(dir, S->comp, k, 0) == 0)
        return 0;
    return t ? find(dir, S->comp, k, 1) : -1;
}

/* ---- Auftraege ---------------------------------------------------------- */
static void set_ro(unsigned char *in, int ro)
{
    unsigned m = le16(in + I_MODE);
    if (ro)
        m &= ~0x92u;                        /* alle Schreibbits weg     */
    else
        m |= 0x80;                          /* Eigentuemer darf         */
    put16(in + I_MODE, m);
}

static int unlink_ino(unsigned long ino, int isdir);

static int do_create(struct ifs_req __far *r)
{
    unsigned long dir, ino;
    int k;

    if (split_path(r->path, r->de.name))
        return IFS_ERR;
    dir = S->ent.ino;
    if (find_last(dir) == 0) {              /* vorhanden: auf 0 kuerzen */
        if (is_lnk()) {                     /* Link: sein Ziel          */
            if (follow(dir))
                return IFS_ERR;
            dir = S->parent;
        }
        if (is_dir() || !(le16(S->in + I_MODE) & 0x80))
            return IFS_DENIED;
        ino = S->ent.ino;
        if (rd_inode(ino, S->in, &S->in_no))
            return IFS_ERR;
        if (trunc_blocks(S->in, 0))
            return IFS_ERR;
        put32(S->in + I_SIZE, 0);
        put32(S->in + I_SIZEHI, 0);
        put_time(S->in, I_MTIME, I_MTIMEX, S->now);
        put_time(S->in, I_CTIME, I_CTIMEX, S->now);
        if (wr_inode(ino, S->in))
            return IFS_ERR;
    } else {
        ino = ino_alloc(dir, 0);
        if (!ino)
            return S->err ? IFS_ERR : IFS_FULL;
        ino_init(S->in, 0x81A4, 1);         /* Datei, rw-r--r--         */
        if (wr_inode(ino, S->in))
            return IFS_ERR;
        S->in_no = ino;
        k = dir_add(dir, ino, 1);
        if (k) {
            if (k == IFS_FULL)
                unlink_ino(ino, 0);
            return k;
        }
    }
    r->f.attr = 0;
    r->f.first = ino;
    r->f.size = 0;
    r->f.cache_clus = 0;
    r->f.cache_pos = 0;
    r->f.fsdata = 0;
    r->f.dir_clus = dir;
    r->f.dir_idx = 0;
    r->f.flags = IFS_F_WRITE;
    return 0;
}

static void do_write(struct ifs_req __far *r)
{
    unsigned long pos = r->pos, end, fb, b, sec, goal = 0;
    unsigned done = 0, o, n, bmask = (1u << S->bshift) - 1;
    int full = 0, chg = 0, k;
    struct ifs_file __far *f = &r->f;

    r->result = (unsigned short)IFS_ERR;
    if (!(f->flags & IFS_F_WRITE) || pos > f->size)
        return;
    if (!r->len) {
        r->result = 0;
        r->status = 0;
        return;
    }
    end = pos + r->len;
    if (end < pos)
        return;
    if (rd_inode(f->first, S->in, &S->in_no) || i_inline(S->in) ||
        (le32(S->in + I_FLAGS) & (IF_EXTENTS | IF_HUGE)))
        return;
    while (pos < end) {
        fb = pos >> S->bshift;
        b = bmap(S->in, fb);
        if (b == 0xFFFFFFFFUL)
            break;
        if (!b) {
            if (!goal && fb)
                goal = bmap(S->in, fb - 1);
            b = map_alloc(S->in, fb, goal ? goal + 1 : S->first_data +
                          (udivmod(f->first - 1, S->ipg) << S->bpgsh));
            if (!b) {                       /* der Inode geht trotzdem auf */
                full = !S->err;             /* die Platte: ein Block fuer  */
                chg = 1;                    /* Zeiger kann schon belegt    */
                break;                      /* sein                        */
            }
            chg = 1;
            if ((fb << S->bshift) < f->size) {
                /* Luecke in der Datei: was hier nicht beschrieben wird,
                   muss Null sein, nicht der alte Inhalt der Platte       */
                S->jdata = 1;               /* am Journal vorbei        */
                k = zero_blk(b);
                S->jdata = 0;
                if (k)
                    break;
            }
        }
        goal = b;
        sec = (b << S->sh) + (((unsigned)pos & bmask) >> 9);
        o = (unsigned)pos & 511;
        n = 512 - o;
        if ((unsigned long)n > end - pos)
            n = (unsigned)(end - pos);
        if (o || n < 512) {
            if ((pos & ~511UL) < f->size) {
                if (rd(sec))
                    break;
            } else
                dma_zero();
        }
        far_cpy(dma() + o, MK_FP(r->sel, r->off + done), n);
        S->jdata = 1;                       /* Daten: am Journal vorbei */
        k = wr(sec);
        S->jdata = 0;
        if (k)
            break;
        done += n;
        pos += n;
    }
    if (pos > f->size) {
        put32(S->in + I_SIZE, pos);
        f->size = pos;
        chg = 1;
    }
    if (chg) {
        put_time(S->in, I_MTIME, I_MTIMEX, S->now);
        put_time(S->in, I_CTIME, I_CTIMEX, S->now);
        if (wr_inode(f->first, S->in))
            return;
        f->flags |= IFS_F_DIRTY;
    }
    f->cache_clus = 0;
    if (done) {
        r->result = done;
        r->status = 0;
    } else if (full)
        r->result = (unsigned short)IFS_FULL;
}

static int do_close(struct ifs_req __far *r)
{
    unsigned char fl = r->f.flags;
    if (!(fl & (IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR)))
        return 0;
    if (rd_inode(r->f.first, S->in, &S->in_no))
        return IFS_ERR;
    if (fl & IFS_F_DIRTY) {
        put_time(S->in, I_MTIME, I_MTIMEX, S->now);
        put_time(S->in, I_CTIME, I_CTIMEX, S->now);
    }
    if (fl & IFS_F_TIME)
        put_time(S->in, I_MTIME, I_MTIMEX, from_fat(r->f.fsdata));
    if (fl & IFS_F_ATTR)
        set_ro(S->in, r->f.attr & ATTR_RO);
    if (wr_inode(r->f.first, S->in))
        return IFS_ERR;
    r->f.flags &= (unsigned char)~(IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR);
    return 0;
}

static int do_truncate(struct ifs_req __far *r)
{
    unsigned long keep = (r->pos + (1UL << S->bshift) - 1) >> S->bshift;
    if (!(r->f.flags & IFS_F_WRITE) || r->pos > r->f.size)
        return IFS_ERR;
    if (rd_inode(r->f.first, S->in, &S->in_no) || i_inline(S->in) ||
        (le32(S->in + I_FLAGS) & (IF_EXTENTS | IF_HUGE)))
        return IFS_ERR;
    if (trunc_blocks(S->in, keep))
        return IFS_ERR;
    put32(S->in + I_SIZE, r->pos);
    put_time(S->in, I_MTIME, I_MTIMEX, S->now);
    put_time(S->in, I_CTIME, I_CTIMEX, S->now);
    if (wr_inode(r->f.first, S->in))
        return IFS_ERR;
    r->f.size = r->pos;
    r->f.flags |= IFS_F_DIRTY;
    r->f.cache_clus = 0;
    return 0;
}

/* Inode ino nach dem Loeschen eines Namens: Verweis weg, ggf. freigeben */
static int unlink_ino(unsigned long ino, int isdir)
{
    unsigned l;
    if (rd_inode(ino, S->in, &S->in_no))
        return IFS_ERR;
    l = le16(S->in + I_LINKS);
    if (!isdir && l > 1) {
        put16(S->in + I_LINKS, l - 1);
        put_time(S->in, I_CTIME, I_CTIMEX, S->now);
        return wr_inode(ino, S->in) ? IFS_ERR : 0;
    }
    if (trunc_blocks(S->in, 0) || acl_free(S->in))
        return IFS_ERR;
    put16(S->in + I_LINKS, 0);
    put32(S->in + I_DTIME, S->now);
    if (wr_inode(ino, S->in) || ino_free(ino, isdir))
        return IFS_ERR;
    return 0;
}

static int do_remove(const char __far *path)
{
    unsigned long dir;
    if (walk(path, 0) || S->ent.ino == ROOT_INO || is_dir())
        return IFS_ERR;
    if (!(le16(S->in + I_MODE) & 0x80))
        return IFS_DENIED;
    dir = S->parent;
    if (dir_del(dir))
        return IFS_ERR;
    return unlink_ino(S->ent.ino, 0);
}

static int do_mkdir(struct ifs_req __far *r)
{
    unsigned long dir, ino, b;
    unsigned bs = 1u << S->bshift;
    int k;

    if (split_path(r->path, r->de.name))
        return IFS_ERR;
    dir = S->ent.ino;
    if (find_last(dir) == 0)
        return IFS_EXIST;
    ino = ino_alloc(dir, 1);
    if (!ino)
        return S->err ? IFS_ERR : IFS_FULL;
    ino_init(S->in, 0x41ED, 2);             /* Verzeichnis, rwxr-xr-x   */
    b = blk_alloc(S->first_data + (udivmod(ino - 1, S->ipg) << S->bpgsh));
    if (!b) {
        ino_free(ino, 1);
        return S->err ? IFS_ERR : IFS_FULL;
    }
    put32(S->in + I_BLOCK, b);
    blocks_add(S->in, 1);
    put32(S->in + I_SIZE, bs);
    S->db_ino = 0;
    mset0(S->db, bs);
    put32(S->db, ino);
    put16(S->db + 4, 12);
    S->db[6] = 1;
    S->db[7] = 2;
    S->db[8] = '.';
    put32(S->db + 12, dir);
    put16(S->db + 16, bs - 12);
    S->db[18] = 2;
    S->db[19] = 2;
    S->db[20] = S->db[21] = '.';
    if (wr_blk(b, S->db) || wr_inode(ino, S->in))
        return IFS_ERR;
    S->in_no = ino;
    k = dir_add(dir, ino, 2);
    if (k) {
        if (k == IFS_FULL)                  /* sonst bliebe ein Verzeichnis */
            unlink_ino(ino, 1);             /* ohne Namen zurueck           */
        return k;
    }
    return links_add(dir, 1) ? IFS_ERR : 0;
}

static int do_rmdir(const char __far *path)
{
    unsigned long dir, ino, fb;
    unsigned off;
    unsigned prev;

    if (walk(path, 0) || S->ent.ino == ROOT_INO)
        return IFS_ERR;
    if (is_lnk())                           /* Link auf ein Verzeichnis: */
        return do_remove(path);             /* nur er selbst             */
    if (!is_dir())
        return IFS_ERR;
    ino = S->ent.ino;
    dir = S->parent;
    fb = S->ent.fb;
    off = S->ent.off;
    prev = S->ent.prev;
    cur_start(&S->fc, ino);
    while (dir_next(&S->fc) == 0)           /* leer? (nur . und ..)     */
        if (!(S->ent.rawl == 1 && S->ent.raw[0] == '.') &&
            !(S->ent.rawl == 2 && S->ent.raw[0] == '.' && S->ent.raw[1] == '.'))
            return IFS_DENIED;
    S->ent.fb = fb;
    S->ent.off = off;
    S->ent.prev = prev;
    if (dir_del(dir) || unlink_ino(ino, 1))
        return IFS_ERR;
    return links_add(dir, -1) ? IFS_ERR : 0;
}

static int do_move(struct ifs_req __far *r)
{
    static unsigned char raw[256];
    unsigned long ino, sdir, ddir, up, b;
    unsigned rl, k;
    unsigned char ft;
    int isdir;

    if (walk(r->path, 0) || S->ent.ino == ROOT_INO)
        return IFS_ERR;
    ino = S->ent.ino;
    sdir = S->parent;
    isdir = is_dir();
    ft = (unsigned char)(isdir ? 2 : ((le16(S->in + I_MODE) & S_IFMT) == S_IFLNK ? 7 : 1));
    rl = S->ent.rawl;
    for (k = 0; k < rl; k++)
        raw[k] = S->ent.raw[k];
    if (split_path(r->path2, r->de.name))
        return IFS_ERR;
    ddir = S->ent.ino;
    if (find_last(ddir) == 0) {
        if (S->ent.ino != ino || ddir != sdir || S->ent.rawl != rl)
            return IFS_EXIST;
        for (k = 0; k < rl; k++)            /* nur derselbe Eintrag (Gross/ */
            if (S->ent.raw[k] != raw[k])    /* Klein), kein harter Link     */
                return IFS_EXIST;
    }
    if (isdir)                              /* nicht in sich selbst     */
        for (up = ddir, k = 0; up != ROOT_INO; k++) {
            if (up == ino || k > 64)
                return IFS_DENIED;
            if (find(up, "..", 2, 0))
                return IFS_ERR;
            up = S->ent.ino;
        }
    k = dir_add(ddir, ino, ft);
    if (k)
        return (int)k;
    if (find_raw(sdir, ino, raw, rl) || dir_del(sdir))
        return IFS_ERR;
    if (isdir && sdir != ddir) {            /* ".." umsetzen            */
        if (rd_inode(ino, S->din, &S->din_no))
            return IFS_ERR;
        b = bmap(S->din, 0);
        if (!b || b == 0xFFFFFFFFUL || rd(b << S->sh))
            return IFS_ERR;
        k = dma()[4] | (unsigned)dma()[5] << 8;
        if (k + 8 > 512 || dma()[k + 6] != 2)
            return IFS_ERR;
        put32f(dma() + k, ddir);
        if (wr(b << S->sh))
            return IFS_ERR;
        S->db_ino = 0;
        if (links_add(sdir, -1) || links_add(ddir, 1))
            return IFS_ERR;
    }
    if (rd_inode(ino, S->in, &S->in_no))
        return IFS_ERR;
    put_time(S->in, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(ino, S->in) ? IFS_ERR : 0;
}

static int do_setinfo(struct ifs_req __far *r)
{
    unsigned long ino;
    if (walk(r->path, 0) || S->ent.ino == ROOT_INO)
        return IFS_ERR;
    if (is_lnk()) {                         /* Links haben keine Attribute: */
        if (!(r->n & 2))                    /* wer sie vor dem Loeschen     */
            return 0;                       /* abstreift, meint nicht das   */
        if (follow(S->parent))              /* Ziel. Die Zeit gilt dem Ziel */
            return IFS_ERR;                 /* (COPY auf einen Link)        */
        r->n = 2;
    }
    ino = S->ent.ino;
    if (r->n & 1)
        set_ro(S->in, r->f.attr & ATTR_RO);
    if (r->n & 2)
        put_time(S->in, I_MTIME, I_MTIMEX,
                 from_fat(((unsigned long)r->de.date << 16) | r->de.time));
    put_time(S->in, I_CTIME, I_CTIMEX, S->now);
    return wr_inode(ino, S->in) ? IFS_ERR : 0;
}

/* neuer Name fuer eine vorhandene Datei bzw. symbolischer Link (6.8) */
static int do_link(struct ifs_req __far *r)
{
    unsigned long dir, ino = 0, b;
    unsigned i, j, u, bs = 1u << S->bshift;
    unsigned char ft = 7, *t;
    int k;

    if (r->n == IFSL_HARD) {
        if (walk(r->path2, 0) || S->ent.ino == ROOT_INO)
            return IFS_ERR;
        if (is_dir())
            return IFS_DENIED;
        if (le16(S->in + I_LINKS) >= 32000)
            return IFS_FULL;
        ino = S->ent.ino;
        if (!is_lnk())
            ft = 1;
    } else if (r->n != IFSL_SYM)
        return IFS_ERR;
    if (split_path(r->path, r->de.name))
        return IFS_ERR;
    dir = S->ent.ino;
    if (find_last(dir) == 0)
        return IFS_EXIST;
    if (ino) {
        k = dir_add(dir, ino, ft);
        if (k)
            return k;
        return links_add(ino, 1) ? IFS_ERR : 0;
    }
    t = (unsigned char *)S->lt;             /* Text: UTF-8 mit '/'      */
    for (i = j = 0; r->path2[i]; i++) {
        u = cp2uni((unsigned char)r->path2[i]);
        if (u == '\\')
            u = '/';
        if (u < ' ' || j > IFS_PATHLEN - 4)
            return IFS_ERR;
        if (u < 0x80)
            t[j++] = (unsigned char)u;
        else if (u < 0x800) {
            t[j++] = (unsigned char)(0xC0 | (u >> 6));
            t[j++] = (unsigned char)(0x80 | (u & 63));
        } else {
            t[j++] = (unsigned char)(0xE0 | (u >> 12));
            t[j++] = (unsigned char)(0x80 | ((u >> 6) & 63));
            t[j++] = (unsigned char)(0x80 | (u & 63));
        }
    }
    if (!j)
        return IFS_ERR;
    ino = ino_alloc(dir, 0);
    if (!ino)
        return S->err ? IFS_ERR : IFS_FULL;
    ino_init(S->in, 0xA1FF, 1);             /* lrwxrwxrwx               */
    put32(S->in + I_SIZE, j);
    if (j < 60)                             /* kurz: im Inode           */
        for (i = 0; i < j; i++)
            S->in[I_BLOCK + i] = t[i];
    else {
        b = blk_alloc(S->first_data + (udivmod(ino - 1, S->ipg) << S->bpgsh));
        if (!b) {
            ino_free(ino, 0);
            return S->err ? IFS_ERR : IFS_FULL;
        }
        put32(S->in + I_BLOCK, b);
        blocks_add(S->in, 1);
        S->db_ino = 0;
        mset0(S->db, bs);
        for (i = 0; i < j; i++)
            S->db[i] = t[i];
        if (wr_blk(b, S->db))
            return IFS_ERR;
    }
    if (wr_inode(ino, S->in))
        return IFS_ERR;
    S->in_no = ino;
    k = dir_add(dir, ino, 7);
    if (k == IFS_FULL)
        unlink_ino(ino, 0);
    return k;
}

/* Superblock-Sektor (Byte 1024..1535 der Partition) aendern */
static unsigned char __far *sb_get(void)
{
    if (rd(2))
        return 0;
    return dma();
}

static int sb_flush(void)
{
    unsigned char __far *p;
    if (!S->d_fblk && !S->d_fino)
        return 0;
    p = sb_get();
    if (!p)
        return -1;
    S->nfree = le32f(p + 12) + S->d_fblk;
    S->nfino = le32f(p + 16) + S->d_fino;
    put32f(p + 12, S->nfree);
    put32f(p + 16, S->nfino);
    S->d_fblk = S->d_fino = 0;
    return wr(2);
}

static int do_label(struct ifs_req __far *r)
{
    unsigned char __far *p = sb_get();
    unsigned k;
    if (!p)
        return IFS_ERR;
    for (k = 0; k < 16; k++)
        p[120 + k] = 0;
    for (k = 0; k < 11 && r->de.name[k]; k++)
        p[120 + k] = (unsigned char)(r->de.name[k] & 0x7F);
    if (wr(2))
        return IFS_ERR;
    for (k = 0; k < 11 && r->de.name[k]; k++)
        S->label[k] = (char)upcp((unsigned char)(r->de.name[k] & 0x7F));
    S->label[k] = 0;
    return 0;
}

/* n = 1: in Benutzung (s_state ohne VALID), 0: sauber abgemeldet */
static int jsb_set(unsigned long start);

static int do_state(unsigned on)
{
    unsigned char __far *p;
    unsigned st;
    int r;
    if (S->jn) {                            /* ext3: needs_recovery statt */
        S->jbusy = 1;                       /* s_state, direkt geschrieben */
        r = -1;
        if (!on) {                          /* Abmelden: Journal leer     */
            if (j_sync() || jsb_set(0) || j_sync())
                goto jout;
            S->jpos = S->jfirst;
            S->jsbw = 1;
        }
        p = sb_get();
        if (!p)
            goto jout;
        if (on) {
            p[96] |= (unsigned char)INC_RECOVER;
            p[52]++;
            if (!p[52])
                p[53]++;
            put32f(p + 44, S->now);
        } else
            p[96] &= (unsigned char)~INC_RECOVER;
        put32f(p + 48, S->now);
        r = wr(2);
        if (!on && j_sync())
            r = -1;
    jout:
        S->jbusy = 0;
        return r ? IFS_ERR : 0;
    }
    p = sb_get();
    if (!p)
        return IFS_ERR;
    st = p[58] | ((unsigned)p[59] << 8);
    if (on) {
        st &= ~1u;
        p[52]++;                            /* s_mnt_count            */
        if (!p[52])
            p[53]++;
        put32f(p + 44, S->now);             /* s_mtime                */
    } else
        st |= 1;
    put32f(p + 48, S->now);                 /* s_wtime                */
    p[58] = (unsigned char)st;
    p[59] = (unsigned char)(st >> 8);
    if (wr(2))
        return IFS_ERR;
    own_set(S->dev, S->start, on);
    return 0;
}

/* Abschnitte der Datei f (8 Byte je: Stelle, Sektor; 512-Byte-Einheiten) */
static void do_bmap(struct ifs_req __far *r)
{
    unsigned long nb = (r->f.size + (1UL << S->bshift) - 1) >> S->bshift, fb = 0, b, nl = 0;
    unsigned n = 0, k;
    if (rd_inode(r->f.first, S->in, &S->in_no) || i_inline(S->in))
        return;
    while (fb < nb) {
        b = bmap(S->in, fb);
        if (!b || b == 0xFFFFFFFFUL)
            return;                         /* Loch: nicht abbildbar    */
        if (!n || S->start + (b << S->sh) != nl) {
            if (n < r->n) {
                k = r->off + n * 8;
                *(unsigned long __far *)MK_FP(r->sel, k) = fb << S->sh;
                *(unsigned long __far *)MK_FP(r->sel, k + 4) = S->start + (b << S->sh);
            }
            if (n < 0x7FFF)
                n++;
        }
        if (S->got > nb - fb)
            S->got = nb - fb;
        nl = S->start + ((b + S->got) << S->sh);
        fb += S->got;
    }
    r->result = n;
    r->status = 0;
}

/* schreibende Auftraege -> 0 oder IFS_*; WRITE setzt status selbst */
static int write_cmd(struct ifs_req __far *r)
{
    switch (r->cmd) {
    case IFSM_CREATE:
        return do_create(r);
    case IFSM_WRITE:
        do_write(r);
        return r->status ? (int)(short)r->result : 0;
    case IFSM_CLOSE:
        return do_close(r);
    case IFSM_REMOVE:
        return do_remove(r->path);
    case IFSM_MKDIR:
        return do_mkdir(r);
    case IFSM_RMDIR:
        return do_rmdir(r->path);
    case IFSM_MOVE:
        return do_move(r);
    case IFSM_SETINFO:
        return do_setinfo(r);
    case IFSM_TRUNCATE:
        return do_truncate(r);
    case IFSM_LINK:
        return do_link(r);
    }
    return IFS_ERR;
}

/* nach einem schreibenden Auftrag: Puffer und Zaehler auf die Platte,
   gemerkte Inodes/Bloecke vergessen */
static int w_end(void)
{
    int e = bm_flush() | gd_flush() | sb_flush();
    if (S->jn && j_commit())                /* Stufe 3: Transaktion      */
        e = 1;
    S->in_no = S->din_no = 0;
    S->db_ino = 0;
    S->xb_blk = 0;
    S->rc.dir = 0;
    S->bm_sec = S->gd_sec = 0;
    return e || S->err;
}

/* ---- Journal nachspielen (Stufe 2, docs/EXT-SCHREIBEN.md) -------------
 * Steht needs_recovery im Superblock, spielt mount() das Journal (JBD2,
 * Inode s_journal_inum) nach, wie e2fsck es taete: drei Laeufe ab s_start
 * mit s_sequence - Ende suchen (erste Transaktion ohne Commit zaehlt
 * nicht), Widerrufe sammeln, Bloecke an ihre Stelle schreiben (ausser
 * sie sind in derselben oder einer spaeteren Transaktion widerrufen).
 * Danach Schranke, Journal-Superblock s_start = 0 und s_sequence = Ende
 * + 1, needs_recovery aus dem Superblock. Pruefsummen im Journal werden
 * nicht geprueft (ohne async_commit schreibt Linux den Commit erst nach
 * den Bloecken); async_commit und fast_commit spielt das Modul nicht nach
 * - dann bleibt das Laufwerk nur lesend (Hinweis im DMESG). Eigener Code
 * nach der Beschreibung in Linux Documentation/filesystems/ext4/journal.rst. */
#define JBD_MAGIC    0xC03B3998UL
#define JI_REVOKE    0x01UL
#define JI_64BIT     0x02UL
#define JI_ASYNC     0x04UL
#define JI_CSUM2     0x08UL
#define JI_CSUM3     0x10UL
#define JT_ESCAPE    1
#define JT_SAMEUUID  2
#define JT_LAST      8
#define RV_MAX       4096           /* Widerrufe, 8 Byte je Eintrag (32 KB) */

static unsigned rv_sel;             /* Tabelle (DH_KSEG, beim 1. Bedarf)    */
static unsigned rv_n;
static unsigned char rv_busy;
static unsigned long j_max, j_first, j_seq, j_end, j_inc, j_start;
static unsigned j_tsz;              /* Groesse eines Tags                   */

/* Schranke: alles Geschriebene auf die Platte (DH_BLKSYNC) - Schlafpunkt.
   != 0: seit der letzten Schranke ging etwas verloren, das der Kernel
   verzoegert geschrieben hatte (6.8). Dann darf kein Commit folgen, und
   der alte Stand im Journal muss stehen bleiben */
static int j_sync(void)
{
    struct st *me = S;
    int r;
    devhlp(DH_BLKSYNC, 0, 0, 0);
    r = devhlp(DH_BLKSYNC, (unsigned)(me->start >> 16), 2 | me->dev << 8, (unsigned)me->start);
    S = me;
    return r;
}

static unsigned long be32f(const unsigned char __far *p)
{
    return ((unsigned long)((p[0] << 8) | p[1]) << 16) | ((unsigned)p[2] << 8) | p[3];
}

static void putbe32(unsigned char __far *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* CRC32C (Castagnoli), bitweise, ohne Schlussumkehr - wie ext4/jbd2 */
static unsigned long crc32c(unsigned long c, const unsigned char __far *p, unsigned n)
{
    unsigned k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c & 1) ? (c >> 1) ^ 0x82F63B78UL : c >> 1;
    }
    return c;
}

/* Journalblock pos (logisch) -> Block auf der Platte, 0 = Fehler */
static unsigned long j_phys(unsigned long pos)
{
    unsigned long b = bmap(S->din, pos);
    return b == 0xFFFFFFFFUL ? 0 : b;
}

static unsigned long j_next(unsigned long pos)
{
    return ++pos >= j_max ? j_first : pos;
}

static int rv_has(unsigned long blk, unsigned long seq)
{
    unsigned long __far *t = (unsigned long __far *)MK_FP(rv_sel, 0);
    unsigned i;
    for (i = 0; i < rv_n; i++, t += 2)
        if (t[0] == blk && t[1] >= seq)
            return 1;
    return 0;
}

static int rv_add(unsigned long blk, unsigned long seq)
{
    unsigned long __far *t = (unsigned long __far *)MK_FP(rv_sel, 0);
    unsigned i;
    for (i = 0; i < rv_n; i++, t += 2)
        if (t[0] == blk) {
            if (t[1] < seq)
                t[1] = seq;
            return 0;
        }
    if (rv_n >= RV_MAX)
        return -1;
    t[0] = blk;
    t[1] = seq;
    rv_n++;
    return 0;
}

/* Journalblock jb an Block hb kopieren (sektorweise ueber den DMA-Puffer) */
static int j_copy(unsigned long jb, unsigned long hb, int esc)
{
    unsigned i, n = 1u << S->sh;
    for (i = 0; i < n; i++) {
        if (rd((jb << S->sh) + i))
            return -1;
        if (esc && !i)
            putbe32(dma(), JBD_MAGIC);
        if (wr((hb << S->sh) + i))
            return -1;
    }
    return 0;
}

/* ein Lauf: 0 Ende suchen (j_end), 1 Widerrufe, 2 nachspielen */
static int j_walk(int pass)
{
    unsigned long pos = j_start, seq = j_seq, b, n, hb;
    unsigned bs = 1u << S->bshift, off, tail, fl;
    long guard = (long)j_max;
    FB d = S->db;

    tail = (j_inc & (JI_CSUM2 | JI_CSUM3)) ? 4 : 0;
    while (guard-- > 0) {
        if (pass && seq >= j_end)
            return 0;
        b = j_phys(pos);
        S->db_ino = 0;
        if (!b || rd_blk(b, d))
            return -1;
        if (be32f(d) != JBD_MAGIC || be32f(d + 8) != seq)
            break;
        switch ((unsigned)be32f(d + 4)) {
        case 1:                             /* Deskriptor               */
            for (off = 12, n = 0;; n++) {
                if (off + j_tsz + tail > bs)
                    return -1;
                hb = be32f(d + off);
                fl = (j_inc & JI_CSUM3) ? (unsigned)be32f(d + off + 4) : d[off + 6] << 8 | d[off + 7];
                if ((j_inc & JI_64BIT) && be32f(d + off + 8))
                    return -1;              /* Block ueber 2^32         */
                pos = j_next(pos);
                if (pass == 2 && !rv_has(hb, seq)) {
                    b = j_phys(pos);        /* db bleibt: Kopie ueber DMA */
                    /* Block 0 ist bei 2/4 KB (s_first_data_block 0) der
                       mit dem Superblock - der wird mitjournalisiert */
                    if (!b || (!hb && S->first_data) || hb >= S->nblk ||
                        j_copy(b, hb, fl & JT_ESCAPE))
                        return -1;
                }
                off += j_tsz + ((fl & JT_SAMEUUID) ? 0 : 16);
                if (fl & JT_LAST)
                    break;
            }
            break;
        case 2:                             /* Commit                   */
            seq++;
            break;
        case 5:                             /* Widerruf                 */
            if (pass == 1) {
                n = be32f(d + 12);
                if (n > bs)
                    return -1;
                for (off = 16; off + 4 <= (unsigned)n; off += (j_inc & JI_64BIT) ? 8 : 4) {
                    hb = be32f(d + off + ((j_inc & JI_64BIT) ? 4 : 0));
                    if (rv_add(hb, seq))
                        return -1;
                }
            }
            break;
        default:
            guard = 0;
            continue;
        }
        pos = j_next(pos);
    }
    if (!pass)
        j_end = seq;
    return 0;
}

/* needs_recovery: Journal nachspielen. 0 = erledigt (mount neu), 1 = nicht
   moeglich (nur lesend lassen), -1 = Lesefehler */
static int j_replay(void)
{
    unsigned char __far *p;
    unsigned long jino, v;
    unsigned char rw = S->rw;
    int r = 1;

    if (rd(2))
        return -1;
    p = dma();
    jino = le32f(p + 0xE0);                 /* s_journal_inum            */
    if (!jino || le32f(p + 96) & 0x0008UL)  /* externes Journal           */
        return 1;
    if (rv_busy)                            /* anderer Platz spielt nach */
        return 1;
    if (!rv_sel && (rv_sel = devhlp(DH_KSEG, 0, (unsigned)(RV_MAX * 8U), 0)) == 0)
        return 1;
    S->din_no = 0;
    if (rd_inode(jino, S->din, &S->din_no))
        return -1;
    S->db_ino = 0;
    v = j_phys(0);
    if (!v || rd_blk(v, S->db))
        return -1;
    p = S->db;                              /* Journal-Superblock        */
    if (be32f(p) != JBD_MAGIC || (be32f(p + 4) != 3 && be32f(p + 4) != 4) ||
        be32f(p + 0x0C) != (1UL << S->bshift))
        return 1;
    j_max = be32f(p + 0x10);
    j_first = be32f(p + 0x14);
    j_seq = be32f(p + 0x18);
    j_start = be32f(p + 0x1C);
    j_inc = be32f(p + 4) == 4 ? be32f(p + 0x28) : 0;
    if (j_inc & ~(JI_REVOKE | JI_64BIT | JI_CSUM2 | JI_CSUM3))
        return 1;                           /* async_commit, fast_commit */
    if (j_inc & JI_CSUM3)                   /* tag3: immer 16 Byte        */
        j_tsz = 16;
    else
        j_tsz = ((j_inc & JI_64BIT) ? 12 : 8) + ((j_inc & JI_CSUM2) ? 2 : 0);
    if (!j_first || j_first >= j_max)
        return 1;
    S->rw = 1;                              /* auch mit /RO (Konzept)    */
    rv_busy = 1;
    rv_n = 0;
    r = -1;
    j_sync();                               /* aeltere Fehler zaehlen nicht */
    if (j_start) {                          /* s_start 0: nichts offen   */
        if (j_walk(0) || j_walk(1) || j_walk(2))
            goto out;
    } else
        j_end = j_seq;
    if (j_sync())
        goto out;
    /* Journal-Superblock: leer, Folgenummer hinter dem Ende */
    S->db_ino = 0;
    v = j_phys(0);
    if (!v || rd_blk(v, S->db))
        goto out;
    p = S->db;
    putbe32(p + 0x1C, 0);
    putbe32(p + 0x18, j_end + 1);
    if (j_inc & (JI_CSUM2 | JI_CSUM3)) {
        putbe32(p + 0xFC, 0);
        putbe32(p + 0xFC, crc32c(0xFFFFFFFFUL, p, 1024));
    }
    if (wr_blk(v, S->db) || j_sync())
        goto out;
    /* Superblock (Sektor 2 und 3): needs_recovery weg, bei
       metadata_csum die Pruefsumme neu */
    if (rd(2))
        goto out;
    far_cpy(p, dma(), 512);
    if (rd(3))
        goto out;
    far_cpy(p + 512, dma(), 512);
    p[96] &= (unsigned char)~INC_RECOVER;
    if (le32f(p + 100) & 0x0400UL)
        put32f(p + 0x3FC, crc32c(0xFFFFFFFFUL, p, 0x3FC));
    if (wr_from(2, p) || wr_from(3, p + 512) || j_sync())
        goto out;
    r = 0;
out:
    S->db_ino = 0;
    S->din_no = 0;
    rv_busy = 0;
    S->rw = rw;
    return r;
}


/* ---- ext3 schreibend (Stufe 3, docs/EXT-SCHREIBEN.md) -----------------
 * Datenmodus "ordered": Dateidaten gehen direkt an ihre Stelle (jdata),
 * alle anderen Schreibzugriffe (Bitmaps, Deskriptoren, Inodes,
 * Verzeichnisse, indirekte Bloecke, Superblock) sammelt wr() sektorweise
 * im Puffer (js_put), rd() liest von dort. Am Ende jedes Auftrags (w_end)
 * eine Transaktion: Deskriptor + Bloecke ins Journal, Schranke, Commit,
 * Schranke, dann an Ort und Stelle (bleibt im Blockcache, bis das Journal
 * umlaeuft). Laeuft der Puffer ueber, wird mittendrin committet. Journal-
 * Superblock: s_start/s_sequence beim ersten Commit und nach jedem
 * Umlauf; beim Abmelden (IFSM_STATE 0) s_start = 0. Nur Journale ohne
 * Pruefsummen und ohne 64bit (ext3); ext4 kommt mit Stufe 4. */
static int j_commit(void);

static int js_put(unsigned long sec)
{
    unsigned long __far *t;
    int k = js_find(sec);
    if (k < 0) {
        if (S->js_n >= JS_MAX) {            /* voll: Zwischen-Commit     */
            far_cpy(JSD(S, JS_MAX), dma(), 512);
            if (j_commit())
                return -1;
            far_cpy(dma(), JSD(S, JS_MAX), 512);
        }
        t = JS_TAB(S);
        k = (int)S->js_n++;
        t[k] = sec;
    }
    far_cpy(JSD(S, k), dma(), 512);
    return 0;
}

static unsigned long jw_phys(unsigned long pos)
{
    unsigned long b = bmap(S->jin, pos);
    return b == 0xFFFFFFFFUL ? 0 : b;
}

/* Journal-Superblock: s_sequence, s_start (Sektor 0 von Journalblock 0) */
static int jsb_set(unsigned long start)
{
    unsigned long b = jw_phys(0);
    int k;
    if (!b || rd(b << S->sh))
        return -1;
    putbe32(dma() + 0x18, S->jseq);
    putbe32(dma() + 0x1C, start);
    dma()[0x2B] |= (unsigned char)JI_REVOKE;    /* wir schreiben Widerrufe */
    if (wr(b << S->sh))
        return -1;
    if (!start)
        return 0;
    k = js_find(2);                             /* Journal belegt: auch nach */
    if (k >= 0)                                 /* CHKDSK /F (in_use bleibt) */
        JSD(S, k)[96] |= (unsigned char)INC_RECOVER;
    if (rd(2) || (dma()[96] & INC_RECOVER))
        return 0;
    dma()[96] |= (unsigned char)INC_RECOVER;
    return wr(2);
}

static int j_commit(void)
{
    unsigned long __far *t = JS_TAB(S);
    unsigned long hb, jp, b, sec;
    unsigned i, k, s, nb = 0, ns = 1u << S->sh, off = 12, fl, lt = 12;
    FB d = JS_DESC(S);
    int esc;

    if (!S->js_n && !S->jrv_n)
        return 0;
    S->jbusy = 1;
    for (i = 0; i < S->js_n; i++) {         /* verschiedene Bloecke      */
        for (k = 0; k < i && (t[k] >> S->sh) != (t[i] >> S->sh); k++)
            ;
        if (k == i)
            nb++;
    }
    if (S->js_n)
        nb++;                               /* Deskriptor                */
    if (S->jrv_n)
        nb++;                               /* Widerrufsblock            */
    if (S->jpos + nb + 1 > S->jmax) {       /* Umlauf: Altes ist an Ort  */
        if (j_sync())                       /* und Stelle angekommen     */
            goto err;
        S->jpos = S->jfirst;
        S->jsbw = 1;
    }
    if (S->jsbw && jsb_set(S->jpos))
        goto err;
    S->jsbw = 0;
    mset0(d, 1u << S->bshift);
    putbe32(d, JBD_MAGIC);
    putbe32(d + 4, 1);
    putbe32(d + 8, S->jseq);
    jp = S->js_n ? S->jpos + 1 : S->jpos;
    for (i = 0; i < S->js_n; i++) {
        hb = t[i] >> S->sh;
        for (k = 0; k < i && (t[k] >> S->sh) != hb; k++)
            ;
        if (k < i)
            continue;                       /* Block schon im Journal    */
        b = jw_phys(jp);
        if (!b)
            goto err;
        esc = 0;
        for (s = 0; s < ns; s++) {          /* Block zusammensetzen      */
            sec = (hb << S->sh) + s;
            k = (unsigned)js_find(sec);
            if (k != 0xFFFFu)
                far_cpy(dma(), JSD(S, k), 512);
            else if (rd(sec))
                goto err;
            if (!s && be32f(dma()) == JBD_MAGIC) {
                esc = 1;
                putbe32(dma(), 0);
            }
            if (wr((b << S->sh) + s))
                goto err;
        }
        fl = (off > 12 ? JT_SAMEUUID : 0) | (esc ? JT_ESCAPE : 0);
        putbe32(d + off, hb);
        d[off + 6] = 0;
        d[off + 7] = (unsigned char)fl;
        lt = off;
        off += 8;
        if (!(fl & JT_SAMEUUID)) {
            far_cpy(d + off, S->juuid, 16);
            off += 16;
        }
        jp++;
    }
    if (S->js_n) {
        d[lt + 7] |= JT_LAST;
        b = jw_phys(S->jpos);               /* Deskriptor                */
        if (!b)
            goto err;
        for (s = 0; s < ns; s++) {
            far_cpy(dma(), d + s * 512, 512);
            if (wr((b << S->sh) + s))
                goto err;
        }
    }
    if (S->jrv_n) {                         /* Widerrufe (r_count Bytes) */
        mset0(d, 1u << S->bshift);
        putbe32(d, JBD_MAGIC);
        putbe32(d + 4, 5);
        putbe32(d + 8, S->jseq);
        putbe32(d + 12, 16 + 4 * S->jrv_n);
        for (i = 0; i < S->jrv_n; i++)
            putbe32(d + 16 + 4 * i, JRV_TAB(S)[i]);
        b = jw_phys(jp++);
        if (!b)
            goto err;
        for (s = 0; s < ns; s++) {
            far_cpy(dma(), d + s * 512, 512);
            if (wr((b << S->sh) + s))
                goto err;
        }
    }
    if (j_sync())                           /* Daten + Journalbloecke    */
        goto err;
    b = jw_phys(jp);                        /* Commit                    */
    if (!b)
        goto err;
    for (s = 0; s < ns; s++) {
        dma_zero();
        if (!s) {
            putbe32(dma(), JBD_MAGIC);
            putbe32(dma() + 4, 2);
            putbe32(dma() + 8, S->jseq);
        }
        if (wr((b << S->sh) + s))
            goto err;
    }
    if (j_sync())
        goto err;
    for (i = 0; i < S->js_n; i++) {         /* an Ort und Stelle         */
        far_cpy(dma(), JSD(S, i), 512);
        if (wr(t[i]))
            goto err;
    }
    S->jpos = jp + 1;
    S->jseq++;
    S->js_n = 0;
    S->jrv_n = 0;
    S->jbusy = 0;
    return 0;
err:
    S->js_n = 0;
    S->jrv_n = 0;
    S->jbusy = 0;
    S->err = 1;
    S->rw = 0;                              /* lieber nur noch lesen     */
    return -1;
}

/* beim Einhaengen: Journal fuers Schreiben vorbereiten -> 0 ok */
static int j_mount(unsigned long jino)
{
    static unsigned long no;
    unsigned long b;
    unsigned char __far *p;

    S->jn = 0;
    no = 0;
    if (!jino || rd_inode(jino, S->jin, &no))
        return -1;
    b = jw_phys(0);
    if (!b || rd(b << S->sh))
        return -1;
    p = dma();
    if (be32f(p) != JBD_MAGIC || be32f(p + 4) != 4 ||  /* v2: Widerrufe */
        be32f(p + 0x0C) != (1UL << S->bshift) || be32f(p + 0x1C))
        return -1;                          /* nicht leer: erst nachspielen */
    if (be32f(p + 0x28) & ~JI_REVOKE)
        return -1;                          /* Pruefsummen/64bit: Stufe 4 */
    S->jmax = be32f(p + 0x10);
    S->jfirst = be32f(p + 0x14);
    S->jseq = be32f(p + 0x18);
    if (!S->jfirst || S->jfirst + 4 > S->jmax)
        return -1;
    if (be32f(p + 4) == 4)
        far_cpy(S->juuid, p + 0x30, 16);
    else
        mset0(S->juuid, 16);
    if (!S->js_sel && (S->js_sel = devhlp(DH_KSEG, 0, 0, 0)) == 0)
        return -1;
    S->jpos = S->jfirst;
    S->jsbw = 1;
    S->js_n = 0;
    S->jrv_n = 0;
    S->jn = 1;
    return 0;
}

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
        best->jtried = 0;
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
    unsigned long dir;
    unsigned n;
    int k;

    r->status = 1;
    if (r->start == 0)                      /* nur Partitionen          */
        return;
    S = slot(r->dev, r->start);
    if (!S)
        return;
    S->busy = 1;
    cp_fetch();
    tz_fetch();
    if (r->cmd == IFSM_PROBE || (r->cmd == IFSM_MOUNT && r->n == 1))
        own_set(r->dev, r->start, 0);       /* die Platte zaehlt        */
    if (r->cmd == IFSM_PROBE) {
        if (mount() == 0) {
            r->result = S->dirty;           /* Bit 0: AUTOCHECK (UEXT) */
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
    if (r->cmd >= IFSM_CREATE && r->cmd != IFSM_SPACE && r->cmd != IFSM_BMAP &&
        r->cmd != IFSM_STATE && r->cmd != IFSM_READ &&
        !(r->cmd == IFSM_LINK && r->n >= IFSL_READ)) {
        if (!S->rw) {
            r->result = (unsigned short)IFS_WP;
            S->busy = 0;
            return;
        }
        S->err = 0;
        S->now = from_fat(r->ftime);
        k = write_cmd(r);
        if (w_end())
            k = IFS_ERR;
        S->err = 0;
        if (k)
            r->result = (unsigned short)k;
        else if (r->cmd != IFSM_WRITE)
            r->status = 0;
        S->busy = 0;
        return;
    }
    switch (r->cmd) {
    case IFSM_MOUNT:
        r->status = 0;
        break;
    case IFSM_OPEN:
        if (walk(r->path, W_FOLLOW) || is_dir())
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
        if (walk(r->path, W_FOLLOW) || !is_dir())
            break;
        dir = S->ent.ino;
        if (nth(dir, r->n))
            break;
        copy_name(r->de.name, S->ent.name, IFS_NAMELEN);
        make_alias((unsigned char *)S->ent.name, S->ent.nlen, S->ent.u, S->alias);
        if (S->ent.name[0] == '.' &&
            (S->ent.nlen == 1 || (S->ent.nlen == 2 && S->ent.name[1] == '.')))
            S->alias[0] = 0;                /* nicht ".a"                */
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
        if (is_lnk()) {                     /* Groesse und Zeit vom Ziel */
            r->de.attr |= ATTR_LINK;
            r->de.size = 0;
            if (follow(dir) == 0) {
                if (!is_dir())
                    r->de.size = i_size(S->in);
                mtime_fat(S->in);
                r->de.date = g_date;
                r->de.time = g_time;
            }
        }
        r->status = 0;
        break;
    case IFSM_ISDIR:
        if (walk(r->path, W_FOLLOW) == 0 && is_dir())
            r->status = 0;
        break;
    case IFSM_LABEL:
        if (r->n) {
            if (!S->rw) {
                r->result = (unsigned short)IFS_WP;
                break;
            }
            S->err = 0;
            k = do_label(r);
            if (w_end())                    /* ext3: ins Journal, sonst ist */
                k = IFS_ERR;                /* der Name beim Abmelden weg   */
            S->err = 0;
            if (k)
                r->result = (unsigned short)k;
            else
                r->status = 0;
            break;
        }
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
    case IFSM_STATE:
        if (S->rw) {
            S->now = r->ftime ? from_fat(r->ftime) : S->now;
            if (do_state(r->n))
                break;
        }
        r->status = 0;
        break;
    case IFSM_BMAP:
        do_bmap(r);
        break;
    case IFSM_LINK:                         /* IFSL_READ, IFSL_CAPS     */
        if (r->n == IFSL_CAPS)
            r->result = S->rw ? 3 : 0;
        else {
            if (walk(r->path, 0) || !is_lnk() || link_text())
                break;
            copy_name(r->path2, S->lt, IFS_PATHLEN);
        }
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

/* Schalter: /RO, /UID:n, /GID:n */
static void args(const char __far *a)
{
    unsigned i, v, *dst;
    for (i = 0; a[i]; i++) {
        if (a[i] != '/')
            continue;
        if ((a[i + 1] | 32) == 'r' && (a[i + 2] | 32) == 'o')
            ro_all = 1;
        dst = 0;
        if ((a[i + 1] | 32) == 'u' && (a[i + 2] | 32) == 'i' && (a[i + 3] | 32) == 'd')
            dst = &uid_new;
        if ((a[i + 1] | 32) == 'g' && (a[i + 2] | 32) == 'i' && (a[i + 3] | 32) == 'd')
            dst = &gid_new;
        if (dst && a[i + 4] == ':') {
            for (v = 0, i += 5; a[i] >= '0' && a[i] <= '9'; i++)
                v = v * 10 + (a[i] - '0');
            *dst = v;
            i--;
        }
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;
    unsigned k, n;

    if (r->cmd == DRV_INIT) {
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        dmasel = r->buf_sel;
        k = devhlp(DH_KSEG, 0, NSLOT * 8192U, 0);
        if (!k) {
            r->status = DRV_ERR_CMD;
            return;
        }
        for (n = 0; n < NSLOT; n++) {
            st_tab[n].dev = 0xFFFF;
            st_tab[n].db = (FB)MK_FP(k, n * 8192U);
            st_tab[n].xb = (FB)MK_FP(k, n * 8192U + 4096);
        }
        r->units = IFS_CLASS_DISK;
        r->status = DRV_OK;
        args(r->args);
        dputs(ro_all ? "  ext2, ext3, ext4 (Linux) f\x81r Plattenpartitionen, nur lesend (/RO)\n"
                     : "  ext2, ext3, ext4 (Linux) f\x81r Plattenpartitionen (ext2/ext3 schreibend)\n");
        return;
    }
    request();
}
