/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Bruecke zu nachgeladenen Dateisystemen (KTEXT5; bis 6.5 in
 * kernel.c, dort ist das erste Codesegment voll)
 *
 * mod_driver ist der struct ifs_driver aller Laufwerke, die ein IFS-Modul
 * bedient (CDs mit ISO9660.IFS, seit 6.6 auch Partitionen, z. B. HPFS).
 * Jeder Aufruf fuellt ireq (liegt im Kontext je Task, kernel.c) und ruft
 * das Modul ueber kt_modreq. Das Modul haelt seinen Zustand je Geraet und
 * Startsektor; die Laufwerkssperre (vol_lock) reicht als Schutz.
 *
 * Schreibende Aufrufe (6.6, docs/HPFS-NTFS.md Stufe 0): vor dem Aufruf
 * steht in ireq.result die Antwort fuer ein Modul, das den Befehl nicht
 * kennt (ISO9660.IFS: IFS_WP) - es laesst status auf 1 und result stehen.
 *
 * mod_part fragt beim Einhaengen einer Partition, die kein FAT ist, alle
 * Module mit IFS_CLASS_DISK (IFSM_PROBE); mount_mods holt das fuer alle
 * Platten nach, wenn ein Modul erst nach dem Plattentreiber geladen wurde.
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "mem.h"
#include "k2.h"
#include "task.h"
#define vol_lock(d) kf_vol_lock(d)     /* kernel.c, fern (k2thunk.c)   */

extern struct ifs_req ireq;             /* kernel.c, Kontext je Task     */
extern unsigned char ifs_notready;      /* fat.c                          */
void __far kt_modreq(int d);            /* kernel.c: Modul d rufen        */
int __far nd_free(void);                /* blkmnt.c                       */
extern int next_drive;
extern struct ifsmodent ifsmod[];
extern int nifsmod;

/* DH_TZ (6.6, docs/EXT-SCHREIBEN.md): Wert von TZ aus der Umgebung e
   nach ds:bx kopieren (hoechstens n - 1 Zeichen + Null) -> Laenge,
   0 = nicht gesetzt. Hier statt in kernel.c, dort ist _TEXT voll. */
unsigned __far mod_tz(char __far *e, unsigned ds, unsigned bx, unsigned n)
{
    char __far *d = (char __far *)MK_FP(ds, bx);
    unsigned i = 0, k;
    if (!n)
        return 0;
    while (e[i]) {
        if (e[i] == 'T' && e[i + 1] == 'Z' && e[i + 2] == '=') {
            e += i + 3;
            for (k = 0; e[k] && k + 1 < n; k++)
                d[k] = e[k];
            d[k] = 0;
            return k;
        }
        while (e[i++])
            ;
    }
    return 0;
}

static void cpy(char *d, const char *s, unsigned max)
{
    while (--max && *s)
        *d++ = *s++;
    *d = 0;
}

/* Fehlercode aus der Antwort: status 0 -> 0, sonst result als IFS_* */
static int rc(void)
{
    int r = (int)ireq.result;
    if (!ireq.status)
        return 0;
    return r < 0 && r >= IFS_INUSE ? r : IFS_ERR;
}

static int mod_call(int drive, unsigned char cmd)
{
    ireq.cmd = cmd;
    ireq.status = 1;
    ireq.dev = (unsigned short)vol[drive].blk;
    ireq.start = vol[drive].start;
    if (cmd >= IFSM_CREATE)
        ireq.ftime = rtc_stamp();
    kt_modreq(vol[drive].mod);
    return ireq.status ? -1 : 0;
}

static void f_in(struct ifs_file __far *f)
{
    far_copy(KDATA, (unsigned)&ireq.f, FP_SEG(f), FP_OFF(f), sizeof(*f));
}

static void f_out(struct ifs_file __far *f)
{
    unsigned char d = f->drive;
    far_copy(FP_SEG(f), FP_OFF(f), KDATA, (unsigned)&ireq.f, sizeof(*f));
    f->drive = d;
}

static int mod_mount_(int drive)
{
    unsigned n = ireq.n;                /* path_op: SETINFO-Maske liegt
                                           schon in ireq.n             */
    int rc;

    /* Diskette koennte gewechselt sein. CDs stehen nicht im Platten-Cache:
       dafuer nicht bei jedem Oeffnen den ganzen Cache durchsuchen         */
    if (!vol[drive].start && blk[vol[drive].blk].bsize == 512)
        blk_invalidate();
    ireq.n = 0;
    rc = mod_call(drive, IFSM_MOUNT);
    ireq.n = n;
    if (rc == 0)
        return 0;
    if (blk_nomedia(vol[drive].blk))
        ifs_notready = 1;               /* FAPI meldet "nicht bereit"   */
    return -1;
}

int __far mod_mount(int drive)
{
    vol_lock(drive);
    return mod_mount_(drive);
}

/* vol_reset (nach CHKDSK /F, FORMAT ueber DosOpenDrive): n = 1 laesst das
   Modul alles neu einlesen - auf der Platte kann sich alles geaendert haben */
int __far mod_remount(int drive)
{
    vol_lock(drive);
    if (!vol[drive].start)
        blk_invalidate();
    ireq.n = 1;
    return mod_call(drive, IFSM_MOUNT);
}

static int __far mod_open(int drive, const char *path, struct ifs_file __far *f)
{
    vol_lock(drive);
    cpy(ireq.path, path, IFS_PATHLEN);
    if (mod_mount_(drive) || mod_call(drive, IFSM_OPEN))
        return -1;
    f_out(f);
    f->drive = (unsigned char)drive;
    f->flags = 0;
    return 0;
}

/* Wird f der Reihe nach gelesen? Dann sagt ireq.n dem Modul, wie viel es
   voraus holen darf (6.10; fuer FAT macht es fat_read selbst). Gemerkt wird,
   wo die letzten vier Leser aufgehoert haben - vier, weil FC und zwei Kopien
   zugleich abwechselnd lesen. Eine Verwechslung kostet nur Vorauslesen. */
#define SQ_N 4
unsigned __far ra_max(int dev);         /* cdra.c                         */
static struct { unsigned f; unsigned long pos; } sq[SQ_N];
static unsigned char sq_hand;

static unsigned seq_ra(struct ifs_file __far *f, unsigned long pos, unsigned len)
{
    unsigned k, lim = ra_max(vol[f->drive].blk), n = 0;

    if (lim <= 16 || len < 4096)        /* wenig RAM, Treiber mit 8 KB    */
        return 0;
    for (k = 0; k < SQ_N && sq[k].f != FP_OFF(f); k++)
        ;
    if (k == SQ_N)
        k = sq_hand++ & (SQ_N - 1);
    else if (sq[k].pos == pos)
        n = lim;
    sq[k].f = FP_OFF(f);
    sq[k].pos = pos + len;
    return n;
}

static int __far mod_read(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                          unsigned off, unsigned len)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.n = (unsigned short)seq_ra(f, pos, len);
    ireq.pos = pos;
    ireq.sel = (unsigned short)sel;
    ireq.off = (unsigned short)off;
    ireq.len = (unsigned short)len;
    if (mod_call(f->drive, IFSM_READ))
        return -1;
    f_out(f);
    return ireq.result;
}

static int __far mod_readdir(int drive, const char *dir, unsigned n, struct ifs_dirent *de)
{
    vol_lock(drive);
    cpy(ireq.path, dir, IFS_PATHLEN);
    ireq.n = (unsigned short)n;
    if ((n == 0 && mod_mount_(drive)) || mod_call(drive, IFSM_READDIR))
        return -1;
    far_copy(KDATA, (unsigned)de, KDATA, (unsigned)&ireq.de, sizeof(*de));
    return 0;
}

static int __far mod_isdir(int drive, const char *path)
{
    vol_lock(drive);
    cpy(ireq.path, path, IFS_PATHLEN);
    return mod_mount_(drive) == 0 && mod_call(drive, IFSM_ISDIR) == 0;
}

/* Bezeichnung lesen (de.name) bzw. setzen (n = 1, de.name = neu);
   Seriennummer in de.size (0, wenn das Modul keine kennt) */
static int __far mod_label(int drive, char *lbl, unsigned long *serial, const char *newlbl)
{
    vol_lock(drive);
    if (mod_mount_(drive))
        return IFS_ERR;
    ireq.n = newlbl ? 1 : 0;
    ireq.de.size = 0;
    ireq.result = (unsigned short)IFS_WP;
    if (newlbl) {
        cpy(ireq.de.name, newlbl, 12);
        if (mod_call(drive, IFSM_LABEL) || ireq.n != 1)
            return ireq.status ? rc() : IFS_WP;     /* ISO kennt n = 1 nicht */
        return 0;
    }
    if (mod_call(drive, IFSM_LABEL))
        return IFS_ERR;
    cpy(lbl, ireq.de.name, 12);
    *serial = ireq.de.size;
    return 0;
}

static int __far mod_namepath(int drive, const char *path, char *out, int shortn)
{
    vol_lock(drive);
    cpy(ireq.path, path, IFS_PATHLEN);
    ireq.n = (unsigned short)shortn;
    if (mod_mount_(drive) || mod_call(drive, IFSM_NAMEPATH))
        return -1;
    cpy(out, ireq.path, IFS_PATHLEN);
    return 0;
}

/* ---- schreibende Aufrufe (6.6) ---------------------------------------- */
static int path_op(int drive, const char *path, unsigned char cmd)
{
    vol_lock(drive);
    cpy(ireq.path, path, IFS_PATHLEN);
    if (mod_mount_(drive))
        return IFS_ERR;
    ireq.result = (unsigned short)IFS_WP;
    /* letzter Teil in Originalschreibung (CREATE, MKDIR, Ziel von MOVE):
       kanonische Pfade sind gross geschrieben */
    if (cmd == IFSM_CREATE || cmd == IFSM_MKDIR || cmd == IFSM_MOVE)
        cpy(ireq.de.name, ifs_orig, IFS_NAMELEN);
    mod_call(drive, cmd);
    return rc();
}

static int __far mod_create(int drive, const char *path, struct ifs_file __far *f)
{
    int r = path_op(drive, path, IFSM_CREATE);
    if (r)
        return r;
    f_out(f);
    f->drive = (unsigned char)drive;
    f->flags = IFS_F_WRITE;
    return 0;
}

static int __far mod_write(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                           unsigned off, unsigned len)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.pos = pos;
    ireq.sel = (unsigned short)sel;
    ireq.off = (unsigned short)off;
    ireq.len = (unsigned short)len;
    ireq.result = (unsigned short)IFS_WP;
    if (mod_call(f->drive, IFSM_WRITE))
        return rc();
    f_out(f);
    return ireq.result;
}

static int __far mod_close(struct ifs_file __far *f)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.result = 0;                    /* ISO: nichts zu tun            */
    mod_call(f->drive, IFSM_CLOSE);
    return rc();
}

static int __far mod_remove(int drive, const char *path)
{
    return path_op(drive, path, IFSM_REMOVE);
}

static int __far mod_mkdir(int drive, const char *path)
{
    return path_op(drive, path, IFSM_MKDIR);
}

static int __far mod_rmdir(int drive, const char *path)
{
    return path_op(drive, path, IFSM_RMDIR);
}

static int __far mod_move(int drive, const char *from, const char *to)
{
    cpy(ireq.path2, to, IFS_PATHLEN);
    return path_op(drive, from, IFSM_MOVE);
}

static int __far mod_space(int drive, unsigned long *r)
{
    vol_lock(drive);
    r[0] = r[1] = 0;
    if (mod_mount_(drive) || mod_call(drive, IFSM_SPACE))
        return 0;                       /* nur lesbar (CD): nichts frei  */
    r[0] = ireq.pos;
    r[1] = ireq.f.size;
    return 0;
}

static int __far mod_setinfo(int drive, const char *path, unsigned mask, unsigned attr,
                             unsigned date, unsigned time)
{
    ireq.n = (unsigned short)mask;
    ireq.f.attr = (unsigned char)attr;
    ireq.de.date = (unsigned short)date;
    ireq.de.time = (unsigned short)time;
    return path_op(drive, path, IFSM_SETINFO);
}

static int __far mod_truncate(struct ifs_file __far *f, unsigned long size)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.pos = size;
    ireq.result = (unsigned short)IFS_DENIED;
    if (mod_call(f->drive, IFSM_TRUNCATE))
        return rc();
    f_out(f);
    return 0;
}

struct ifs_driver mod_driver = {
    "IFS", mod_mount, mod_open, mod_read, mod_readdir, mod_isdir,
    mod_create, mod_write, mod_close, mod_remove, mod_mkdir, mod_rmdir,
    mod_move, mod_space, mod_setinfo, mod_label, mod_namepath, mod_truncate
};

/* Plattenbereiche einer Datei (Loop, Auslagerung, Panik-Abzug): wie
   ifs_bmap in fat.c -> Anzahl, -1 = kann das Modul nicht */
int __far mod_bmap(struct ifs_file __far *f, unsigned sel, unsigned off, unsigned max)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.sel = (unsigned short)sel;
    ireq.off = (unsigned short)off;
    ireq.n = (unsigned short)max;
    if (mod_call(f->drive, IFSM_BMAP))
        return -1;
    return (int)ireq.result;
}

/* ---- Links (6.8, FAPI_LINK, docs/DATEISYSTEME.md) ---------------------- */
int __far kf_upath(unsigned usel, unsigned off, int *d, char *out);  /* kernel.c */
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);

#define ISMOD(d) ((d) >= 0 && (d) < NVOL && vol[d].used && vol[d].drv == &mod_driver && \
                  vol[d].start && vol[d].locked != 1)

/* Zeigt canon ueber einen Link auf eine Datei, die unter anderem Namen
   offen ist (wr: ueberhaupt, sonst zum Schreiben)? in_use vergleicht nur
   Pfade - COPY einer Datei auf ihren eigenen Link kuerzte sie sonst */
int __far mod_same(int d, const char *canon, int wr)
{
    unsigned k;
    if (!ISMOD(d))
        return fat_same(d, canon, wr);  /* FAT: Kurzname / langer Name   */
    for (k = 0; ; k++) {                /* meist ist nichts offen        */
        if (k >= nfiles)
            return 0;
        if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == d &&
            files[k].f.first && (wr || (files[k].f.flags & IFS_F_WRITE)))
            break;
    }
    vol_lock(d);
    cpy(ireq.path, canon, IFS_PATHLEN);
    if (mod_mount_(d) || mod_call(d, IFSM_OPEN))
        return 0;
    for (k = 0; k < nfiles; k++)
        if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == d &&
            files[k].f.first == ireq.f.first && ireq.f.first &&
            (wr || (files[k].f.flags & IFS_F_WRITE)))
            return 1;
    return 0;
}

static unsigned lnk_rc(void)
{
    switch (rc()) {
    case 0:          return 0;
    case IFS_WP:     return FAPI_ERR_WP;
    case IFS_FULL:   return FAPI_ERR_FULL;
    case IFS_EXIST:  return FAPI_ERR_EXIST;
    case IFS_DENIED: return FAPI_ERR_DENIED;
    }
    return FAPI_ERROR;
}

unsigned __far lnk_fapi(unsigned usel, unsigned op, unsigned p1, unsigned p2)
{
    int d, d1;
    unsigned k;

    if (op == LNK_READ || op == LNK_CAPS) {
        if (kf_upath(usel, p1, &d, ireq.path))
            return FAPI_ERROR;
        ifs_orig[0] = 0;
        if (!ISMOD(d))
            return op == LNK_CAPS ? 0 : FAPI_ERROR;
        vol_lock(d);
        if (mod_mount_(d))
            return FAPI_ERROR;
        ireq.n = (unsigned short)op;
        ireq.result = 0;
        if (mod_call(d, IFSM_LINK))
            return op == LNK_CAPS ? 0 : FAPI_ERROR;
        if (op == LNK_CAPS)
            return ireq.result;
        for (k = 0; ireq.path2[k]; k++)
            ;
        if (!kf_user_ok(usel, p2, k + 1, 1))
            return FAPI_ERROR;
        far_copy(usel, p2, KDATA, (unsigned)ireq.path2, k + 1);
        return 0;
    }
    if (op != LNK_HARD && op != LNK_SYM)
        return FAPI_ERROR;
    d1 = -1;
    if (op == LNK_SYM && kf_upath(usel, p1, 0, ireq.path2))
        return FAPI_ERROR;
    if (op == LNK_HARD || ireq.path2[0] == '\\' || ireq.path2[0] == '/' ||
        (ireq.path2[0] && ireq.path2[1] == ':')) {
        if (kf_upath(usel, p1, &d1, ireq.path2) || !ISMOD(d1))
            return FAPI_ERROR;
        if (op == LNK_SYM) {            /* Schreibung vom Datentraeger:  */
            cpy(ireq.path, ireq.path2, IFS_PATHLEN);    /* Linux trennt  */
            ireq.n = 0;                                 /* gross/klein   */
            if (!mod_mount_(d1) && !mod_call(d1, IFSM_NAMEPATH))
                cpy(ireq.path2, ireq.path, IFS_PATHLEN);
        }
    }
    if (kf_upath(usel, p2, &d, ireq.path) || !ISMOD(d) || (d1 >= 0 && d1 != d)) {
        ifs_orig[0] = 0;
        return FAPI_ERROR;
    }
    vol_lock(d);
    if (!mod_mount_(d)) {
        ifs_mark(d);
        ireq.n = (unsigned short)op;
        ireq.result = (unsigned short)IFS_ERR;
        cpy(ireq.de.name, ifs_orig, IFS_NAMELEN);
        mod_call(d, IFSM_LINK);
    } else {
        ireq.status = 1;
        ireq.result = (unsigned short)IFS_ERR;
    }
    ifs_orig[0] = 0;
    return lnk_rc();
}

/* Platz fuer eine leere Datei moeglichst am Stueck vorbereiten (DosNewSize,
   SYS fuer ATDOS.SYS); Module ohne IFSM_PREALLOC: nichts */
void __far kf_kseg_free(unsigned sel);
void __far kf_blk_flush(void);

void __far mod_prealloc(struct ifs_file __far *f, unsigned long size)
{
    unsigned z;
    vol_lock(f->drive);
    f_in(f);
    ireq.pos = size;
    if (!mod_call(f->drive, IFSM_PREALLOC))
        f_out(f);
    /* mit Nullen fuellen: ifs_setsize schreibt 512 Byte je Auftrag, und auf
       ext3 ist jeder Auftrag eine Transaktion mit Schranken (8 MB: 40 s).
       Hier 16 KB je Auftrag; was fehlt, und Fehler, holt ifs_setsize nach */
    if (size > 0x8000UL && (z = kseg_alloc(0x4000UL)) != 0) {
        while (size - f->size >= 0x4000UL &&
               mod_write(f, f->size, z, 0, 0x4000U) == 0x4000)
            ;
        kf_kseg_free(z);
    }
}

/* Sauber-Bit: on = 1 "in Benutzung" (vor dem ersten Schreiben), 0 sauber.
   Beides sofort auf die Platte wie bei FAT: "in Benutzung" vor allen
   verzoegerten Daten, "sauber" erst nach ihnen. Blieb die Marke im Cache,
   war HPFS nach einem harten Ende kaputt und galt als sauber (31.12.2026) */
void __far mod_state(int drive, int on)
{
    if (!on)
        kf_blk_flush();
    vol_lock(drive);
    ireq.n = (unsigned short)on;
    mod_call(drive, IFSM_STATE);
    kf_blk_flush();
}

/* vor dem Sperren (DosOpenDrive/DosOpenDisk mit DRV_OPEN_LOCK): ein
   beschriebenes Modul-Laufwerk sauber abmelden. Das Werkzeug (UEXT /BOOT
   aus SYS, CHKDSK) sieht dann ein sauberes Dateisystem, und beim
   Entsperren haengt vol_reset es wieder schreibbar ein - ext2 blieb sonst
   mit geloeschtem VALID-Bit nur lesend (SETUP auf ext2, 17.12.2026) */
void __far mod_unbusy(int d)
{
    if (vol[d].used && vol[d].in_use && vol[d].drv == &mod_driver && !vol[d].locked &&
        !vol[d].wbad) {                 /* (Schreibfehler: wie ifs_clean) */
        mod_state(d, 0);
        vol[d].in_use = 0;
    }
}

/* Vergroessern unterbrochen (UGROW.EXE, 6.7)? Dann gehoert die Partition
   bis zum Ende keinem Dateisystem, auch wenn ein Superblock (ext) schon
   oder noch passt: UGROW setzt aus seinem Protokoll fort */
static int grow_open(int dev, unsigned long start)
{
    const unsigned char __far *b = MK_FP(DMABUF, 3);
    return !blk_read(dev, start) && b[0] == 'A' && b[1] == 'T' && b[2] == 'G' &&
           b[3] == 'R' && b[4] == 'O' && b[5] == 'W' && b[6] == '1';
}

/* Laufwerk d (Partition, FAT passt nicht mehr - FORMAT /FS:HPFS) einem
   Modul anbieten -> 0: gehoert jetzt dem Modul */
int __far mod_reprobe(int d)
{
    int m;
    struct volume *v = &vol[d];
    if (!v->start || grow_open(v->blk, v->start))
        return -1;
    for (m = 0; m < nifsmod; m++) {
        if (!(ifsmod[m].classes & IFS_CLASS_DISK))
            continue;
        ireq.cmd = IFSM_PROBE;
        ireq.status = 1;
        ireq.dev = (unsigned short)v->blk;
        ireq.start = v->start;
        ireq.psize = v->psize;
        ireq.n = v->ptype;
        ireq.result = 0;
        kt_modreq(ifsmod[m].drv);
        if (ireq.status)
            continue;
        v->drv = &mod_driver;
        v->mod = ifsmod[m].drv;
        v->was_dirty = (unsigned char)(ireq.result & 1);
        return 0;
    }
    return -1;
}

/* ---- Partitionen einhaengen (6.6) ------------------------------------- */
/* Partition 07h/83h, die kein Modul und kein FAT nimmt: Buchstabe ohne
   Dateisystem fuer FORMAT behalten? (mount_ent in blkmnt.c, liegt hier
   wegen des Platzes) 07h: ohne Bootsektor (frisch aus FDISK);
   83h: Anfang, Superblock (ext) und 64 KB (btrfs) nur Nullen - sonst
   gehoert sie einem fremden Dateisystem */
int __far mod_rawok(int dev, unsigned long st, unsigned long sz, unsigned char t)
{
    static const unsigned char at[3] = { 0, 2, 128 };
    unsigned char __far *b = MK_FP(DMABUF, 0);
    unsigned i, k;
    if (grow_open(dev, st))
        return 1;
    if (t != 0x83)
        return !blk_read(dev, st) && (b[510] != 0x55 || b[511] != 0xAA);
    for (k = 0; k < 3; k++) {
        if (at[k] >= sz || blk_read(dev, st + at[k]))
            return 0;
        for (i = 0; i < 512; i++)
            if (b[i])
                return 0;
    }
    return 1;
}

/* nach vol_reset (fat.c): FORMAT /FS:HPFS auf FAT, /FS:EXT2 auf HPFS ...
   - passt das bisherige nicht mehr, Module fragen; m = war ein Modul */
void __far mod_refit(int d, int m)
{
    struct volume *v = &vol[d];
    if (!v->used && v->drv == &fat_driver && v->start && mod_reprobe(d) == 0)
        v->used = mod_remount(d) == 0;
    if (!v->used && m)                  /* nichts passt: bleibt beim Modul */
        v->drv = &mod_driver;
}

/* Partition (kein FAT) einem Modul geben, das sie erkennt -> 0 ok */
int __far mod_part(int dev, unsigned long start, unsigned long size,
                   unsigned char type, unsigned part)
{
    int m, d;
    struct volume *v;

    for (d = 2; d < NVOL; d++)          /* schon eingehaengt (mount_mods) */
        if ((vol[d].used || vol[d].present) && vol[d].blk == dev && vol[d].start == start)
            return 0;
    if (grow_open(dev, start))
        return -1;
    for (m = 0; m < nifsmod; m++) {
        if (!(ifsmod[m].classes & IFS_CLASS_DISK))
            continue;
        ireq.cmd = IFSM_PROBE;
        ireq.status = 1;
        ireq.dev = (unsigned short)dev;
        ireq.start = start;
        ireq.psize = size;
        ireq.n = type;
        ireq.result = 0;
        kt_modreq(ifsmod[m].drv);
        if (ireq.status)
            continue;
        if (!nd_free())
            return -1;
        v = &vol[next_drive];
        v->blk = dev;
        v->start = start;
        v->drv = &mod_driver;
        v->mod = ifsmod[m].drv;
        v->locked = 0;
        v->used = 1;
        v->present = 1;
        v->ptype = type;
        v->part = (unsigned char)part;
        v->psize = size;
        v->sectors = size;
        v->was_dirty = (unsigned char)(ireq.result & 1);
        v->in_use = 0;
        next_drive++;
        return 0;
    }
    return -1;
}

/* ---- Abbild der Treiber und IFS-Module (load_driver, drv_unload) -------
   FX 1: Code und Daten in denselben Seiten, beide Deskriptoren gleiche
   Basis. FX 2 (IFS-Module seit 6.6): Code in eigenen Seiten (Basis des
   Codedeskriptors weicht ab), Daten wie bisher unter 16 MB. Die Groessen
   ergeben sich aus den Grenzen der Deskriptoren - nichts merken. */
#define ACC_KCODE   0x9A
pg_t __far kf_mem_get(unsigned n);    /* kernel.c */
extern unsigned char k_alias;

static unsigned long dsc_base(const struct desc __far *d)
{
    unsigned long b = d->base_lo | ((unsigned long)d->base_hi << 16) |
                      ((unsigned long)(d->rsv & 0xFF00) << 16);
    return k_alias ? b - KALIAS : b;
}

/* FX 2: Code aus dem Zwischenpuffer (SCRATCH, ab off) in eigene Seiten;
   SCRATCH2 zeigt danach auf den Code (load_driver liest dort den Kopf)
   -> erste Seite, 0 = kein Speicher */
pg_t __far drv_cload(unsigned off, unsigned csz)
{
    unsigned n = PAGES(csz);
    pg_t c = kf_mem_get(n);
    if (c) {
        scratch2_map(PG_LIN(c), n * MEM_PAGE - 1);
        far_copy(SCRATCH2, 0, SCRATCH, off, csz);
    }
    return c;
}

/* Deskriptoren setzen: Daten ab base (seg Bytes), Code bei cu != 0 in
   eigenen Seiten (csz Bytes, FX 2), sonst in den Datenseiten (FX 1) */
void __far drv_desc(int d, unsigned long base, unsigned long seg, pg_t cu, unsigned csz)
{
    set_desc(DRVC_IDX(d) + 1, base, (unsigned)(seg - 1), ACC_KDATA);
    if (cu)
        set_desc(DRVC_IDX(d), PG_LIN(cu), csz - 1, ACC_KCODE);
    else
        set_desc(DRVC_IDX(d), base, (unsigned)(seg - 1), ACC_KCODE);
}

/* Startcode weg (DRV_KEEP, docs/INIT-SEGMENT.md): ab keep (Offset im
   Code) kuerzen und die Seiten dahinter freigeben. FX 1: ITEXT liegt
   hinter dem BSS, Daten werden mitgekuerzt; FX 2: nur der Code. */
void __far drv_trim(int d, unsigned keep)
{
    struct desc __far *c = &gdt[DRVC_IDX(d)];
    unsigned long cb = dsc_base(c), db = dsc_base(c + 1);
    unsigned k = PAGES(keep), n = PAGES((unsigned long)c->limit + 1);

    if (keep == 0 || keep > c->limit)
        return;
    set_desc(DRVC_IDX(d), cb, keep - 1, ACC_KCODE);
    if (cb == db)
        set_desc(DRVC_IDX(d) + 1, db, keep - 1, ACC_KDATA);
    if (k < n)
        mem_free((pg_t)(cb >> 12) + k, n - k);
}

/* Abbild freigeben und Deskriptoren leeren */
void __far drv_free(int d)
{
    struct desc __far *c = &gdt[DRVC_IDX(d)];
    unsigned long cb = dsc_base(c), db = dsc_base(c + 1);

    mem_free((pg_t)(db >> 12), PAGES((unsigned long)c[1].limit + 1));
    if (cb != db)
        mem_free((pg_t)(cb >> 12), PAGES((unsigned long)c->limit + 1));
    c->access = c[1].access = 0;
}
