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

    if (!vol[drive].start)
        blk_invalidate();               /* CD koennte gewechselt sein  */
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

