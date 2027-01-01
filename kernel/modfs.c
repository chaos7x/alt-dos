/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Bruecke zu nachgeladenen Dateisystemen (KTEXT5; bis 6.5 in
 * kernel.c, dort ist das erste Codesegment voll)
 *
 * 5.x (Rueckport, 14.12.2026): KTEXT3; kooperativ, also ohne vol_lock;
 * mod_tz entfaellt (EXT2.IFS kommt spaeter).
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
#include "ifs.h"
#include "mem.h"
#include "k2.h"                         /* KTEXT3, k2.h zuletzt           */
#define vol_lock(d) ((void)0)           /* 5.x: kooperativ               */

extern struct ifs_req ireq;             /* kernel.c, Kontext je Task     */
extern unsigned char ifs_notready;      /* fat.c                          */
extern struct ifsmodent ifsmod[];       /* kernel.c                       */
extern int nifsmod;
void __far kt_modreq(int d);            /* kernel.c: Modul d rufen        */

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

static int __far mod_read(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                          unsigned off, unsigned len)
{
    vol_lock(f->drive);
    f_in(f);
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

/* Platz fuer eine leere Datei moeglichst am Stueck vorbereiten (DosNewSize,
   SYS fuer ATDOS.SYS); Module ohne IFSM_PREALLOC: nichts */
void __far mod_prealloc(struct ifs_file __far *f, unsigned long size)
{
    vol_lock(f->drive);
    f_in(f);
    ireq.pos = size;
    if (!mod_call(f->drive, IFSM_PREALLOC))
        f_out(f);
}

/* Sauber-Bit: on = 1 "in Benutzung" (vor dem ersten Schreiben), 0 sauber.
   Beides sofort auf die Platte wie bei FAT: "in Benutzung" vor allen
   verzoegerten Daten, "sauber" erst nach ihnen. Blieb die Marke im Cache,
   war HPFS nach einem harten Ende kaputt und galt als sauber (31.12.2026) */
void __far kf_blk_flush(void);

void __far mod_state(int drive, int on)
{
    if (!on)
        kf_blk_flush();
    vol_lock(drive);
    ireq.n = (unsigned short)on;
    mod_call(drive, IFSM_STATE);
    kf_blk_flush();
}

/* Laufwerk d (Partition, FAT passt nicht mehr - FORMAT /FS:HPFS) einem
   Modul anbieten -> 0: gehoert jetzt dem Modul */
int __far mod_reprobe(int d)
{
    int m;
    struct volume *v = &vol[d];
    if (!v->start)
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
   Dateisystem fuer FORMAT behalten? (mount_ent in blkmnt.c) 07h: ohne Bootsektor (frisch aus FDISK);
   83h: Anfang, Superblock (ext) und 64 KB (btrfs) nur Nullen - sonst
   gehoert sie einem fremden Dateisystem */
int __far mod_rawok(int dev, unsigned long st, unsigned long sz, unsigned char t)
{
    static const unsigned char at[3] = { 0, 2, 128 };
    unsigned char __far *b = MK_FP(DMABUF, 0);
    unsigned i, k;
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

    for (d = 2; d < NDRIVE; d++)        /* schon eingehaengt (mount_mods) */
        if ((vol[d].used || vol[d].present) && vol[d].blk == dev && vol[d].start == start)
            return 0;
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
