/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SYS.EXE - AT-DOS auf einen Datentraeger uebertragen (wie MS-DOS SYS):
 *
 *   SYS [Quelle:] Ziel: [/A]
 *
 * Kopiert ATDOS.SYS (versteckt, System, schreibgeschuetzt) und CMD.EXE,
 * dazu \DOS\SYSTEM (die Treiber braucht der Start von Platte), CHKDSK.EXE
 * (Pruefung beim Start), \DOS\CONFIG.TXT (fuer SETUP /HW) und - wenn
 * auf dem Ziel noch nicht vorhanden - CONFIG.SYS und AUTOEXEC.CMD. Danach
 * bekommt der Bootsektor den AT-DOS-Startcode, der BPB bleibt (bis auf
 * den Partitionsanfang, Byte 28: SYS setzt ihn absolut, 14.12.2026 -
 * Start von logischen Laufwerken, Rueckport main b27f2df). HPFS
 * (Rueckport main 5cbea5f): der ganze Bootblock (Sektoren 0-15,
 * boot/hpfsboot.asm mit Micro-FSD) aus \DOS\SYSTEM\HPFSBOOT.BIN der
 * Quelle, ohne den BPB.
 * Disketten: ATDOS.SYS muss als erste Datei zusammenhaengend am Anfang
 * liegen - deshalb nur auf eine leere Diskette (FORMAT A: /S).
 * /A kopiert zusaetzlich alle Programme aus \DOS (vollstaendige Installation).
 * Textprogramme liegen seit 5.10 in \DOS\COMMAND; ihre alte Fassung in \DOS
 * raeumt SYS auf dem Ziel weg (cmddir.h). Eigene Regeln und Einstellungen
 * des Ziels (FIREWALL.INI, DOSBOX.INI, LINUX.MAC) bleiben (keepcfg.h).
 * Quelle ist das Startlaufwerk. ERRORLEVEL 0 ok, 1 Fehler.
 */
#include "fapi.h"
#include "util.h"
#include "cmddir.h"
#include "keepcfg.h"
#include "../build/bootcode.h"

static char args[FAPI_ARGLEN], from[FAPI_PATHLEN], to[FAPI_PATHLEN];
static char sdir[FAPI_PATHLEN], ddir[FAPI_PATHLEN], cs[FAPI_PATHLEN];
static unsigned char bs[512];
static struct fapi_fsinfo fi;
static struct fapi_finfo ff;
static unsigned char hb[8192];          /* HPFS-Bootblock (BSS)          */
static unsigned src = 0xFFFF, dst = 0xFFFF, all, hp;

static void mk(char *p, unsigned d, const char *rest)
{
    p[0] = (char)('A' + d);
    p[1] = ':';
    p[2] = '\\';
    p[3] = 0;
    scat(p, rest, FAPI_PATHLEN);
}

/* ATDOS.SYS auf eine Platte (18.12.2026, wie OS/2 OS2KRNL): die alte Datei
   zuerst loeschen, damit ihr Platz frei ist, dann die neue mit DosNewSize
   auf volle Groesse bringen - FAT, HPFS und exFAT suchen dafuer einen
   freien Lauf (IFSM_PREALLOC), der Kernel liegt am Stueck und der Start
   liest ihn in einem Zug. Erst danach die Daten. -1: wie bisher kopieren */
static int cp_kernel(void)
{
    unsigned long sz = 0xFFFFFFFFUL, p = 0;
    unsigned hi, ho, n;
    int rc = 0;

    hi = DosOpen(from);
    if (FAPI_FAILED(hi))
        return -1;
    DosSeek(hi, &sz);                   /* hinter das Ende: Groesse      */
    DosSeek(hi, &p);
    DosDelete(to);
    ho = DosCreate(to);
    if (FAPI_FAILED(ho)) {
        DosClose(hi);
        return -1;
    }
    if (DosNewSize(ho, &sz))            /* zu wenig Platz o. ae.          */
        rc = -1;
    p = 0;
    DosSeek(ho, &p);
    while (!rc && (n = DosRead(hi, hb, sizeof(hb))) != 0)
        if (FAPI_FAILED(n) || DosWrite(ho, hb, n) != n)
            rc = -1;
    DosClose(hi);
    if (FAPI_FAILED(DosClose(ho)))
        rc = -1;
    if (rc)
        DosDelete(to);
    return rc;
}

static int cp(const char *name, int only_new, unsigned attr)
{
    unsigned h;
    mk(from, src, name);
    mk(to, dst, name);
    if (only_new && !FAPI_FAILED(h = DosOpen(to))) {
        DosClose(h);
        return 0;                       /* vorhandene Konfiguration bleibt */
    }
    if (keep_cfg(to) == 1)              /* eigene Einstellungen ebenso   */
        return 0;
    if (!FAPI_FAILED(h = DosOpen(to))) {    /* altes ATDOS.SYS: Schutz weg */
        DosClose(h);
        ff.mask = 1;
        ff.attr = 0;
        DosSetFInfo(to, &ff);
    }
    if (attr == 0x07 && !(fi.flags & FSI_REMOVABLE) && !cp_kernel())
        ;                               /* ATDOS.SYS am Stueck geschrieben */
    else if (copy_file(from, to)) {
        if (only_new)
            return 0;                   /* Quelle hat keine: egal        */
        puts("Fehler beim Kopieren von ");
        puts(from);
        puts("\r\n");
        return -1;
    }
    if (attr) {
        ff.mask = 1;
        ff.attr = attr;
        DosSetFInfo(to, &ff);
    }
    return 0;
}

static int copy_dir(const char *rel)
{
    static struct fapi_dirent e;
    static char name[FAPI_PATHLEN];
    unsigned n;
    mk(sdir, src, rel);
    mk(ddir, dst, rel);
    if (!is_dir(sdir))                  /* gibt es auf der Quelle nicht  */
        return 0;
    if (!is_dir(ddir))
        DosMkDir(ddir);
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, sdir)); n++) {
        if (e.attr & 0x1C)              /* Verzeichnisse, Bezeichnung,   */
            continue;                   /* Systemdateien (SWAPPER.DAT)   */
        scopy(name, rel, sizeof(name));
        scat(name, "\\", sizeof(name));
        scat(name, e.name, sizeof(name));
        if (cp(name, 0, 0))
            return -1;
        if (same(rel, "DOS\\COMMAND"))
            cmd_moved(to);
    }
    return 0;
}

void main(void)
{
    static struct fapi_dirent e;
    char *a;
    unsigned h, i;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[0] == '/' && a[1] == '?') {
            puts("\x9A" "bertr\x84gt AT-DOS auf einen Datentr\x84ger.\r\n\r\n"
                 "SYS [Quelle:] Ziel: [/A]\r\n\r\n"
                 "  /A  auch alle Programme aus \\DOS, die DOS-Box (\\DOS\\MDOS) und die\r\n"
                 "      Klangb\x84nke, \\DOS\\FONTS und \\DEMO kopieren\r\n");
            return;
        }
        if (a[0] == '/' && up(a[1]) == 'A') {
            all = 1;
            continue;
        }
        if (a[1] == ':') {
            if (dst != 0xFFFF)
                src = dst;
            dst = (unsigned)(up(a[0]) - 'A');
        }
    }
    if (src == 0xFFFF) {
        src = 2;
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
            src = (unsigned)(up(cs[0]) - 'A');
    }
    if (dst == 0xFFFF || dst == src) {
        puts("Aufruf: SYS [Quelle:] Ziel: [/A]\r\n");
        DosExit(1);
    }
    if (DosQFSInfo(dst, &fi) || (!same(fi.fsname, "FAT") &&
                                 !(hp = same(fi.fsname, "HPFS")))) {
        puts("Ziel ist kein FAT- oder HPFS-Datentr\x84ger (zuerst FORMAT).\r\n");
        DosExit(1);
    }
    h = DosOpenDrive(dst, DRV_OPEN_READ);       /* FAT12 oder FAT16?     */
    if (FAPI_FAILED(h) || DosRead(h, bs, 512) != 512) {
        puts("Bootsektor nicht lesbar.\r\n");
        DosExit(1);
    }
    DosClose(h);
    i = (bs[54 + 3] == '1' && bs[54 + 4] == '6') ||     /* "FAT16   "  */
        (hp && bs[54] == 'H' && bs[55] == 'P');         /* "HPFS    "  */
    if (!(fi.flags & FSI_REMOVABLE) && !i) {
        puts("Startf\x84hig sind nur FAT16-/HPFS-Partitionen und Disketten.\r\n");
        DosExit(1);
    }
    if (fi.flags & FSI_REMOVABLE) {
        mk(ddir, dst, "");
        if (!FAPI_FAILED(DosFindEntry(&e, 0, ddir))) {
            puts("Die Diskette ist nicht leer. ATDOS.SYS muss am Anfang liegen:\r\n"
                 "FORMAT ");
            putc((char)('A' + dst));
            puts(": /S benutzen.\r\n");
            DosExit(1);
        }
    }
    if (cp("ATDOS.SYS", 0, 0x07) || cp("CMD.EXE", 0, 0))
        DosExit(1);
    cp("CONFIG.SYS", 1, 0);
    cp("AUTOEXEC.CMD", 1, 0);
    mk(ddir, dst, "DOS");
    if (!is_dir(ddir))
        DosMkDir(ddir);
    mk(ddir, dst, "DOS\\COMMAND");
    if (!is_dir(ddir))
        DosMkDir(ddir);
    if (copy_dir("DOS\\SYSTEM"))
        DosExit(1);
    if (all) {                          /* /A: alle Werkzeuge, DOS-Box,
                                           Klangbaenke, Schriften, Demos */
        if (copy_dir("DOS") || copy_dir("DOS\\COMMAND") || copy_dir("DOS\\MDOS") ||
            copy_dir("DOS\\SYSTEM\\SFBANK") || copy_dir("DOS\\FONTS") ||
            copy_dir("DEMO"))  /* Demos */
            DosExit(1);
    } else {
        if (!cp(CMD_DIR "CHKDSK.EXE", 0, 0))    /* Pruefung beim Start   */
            cmd_moved(to);              /* braucht es                    */
        cp("DOS\\CONFIG.TXT", 0, 0);  /* Treiberbloecke fuer SETUP /HW  */
    }

    if (hp) {                           /* Bootblock aus der Quelle      */
        mk(from, src, "DOS\\SYSTEM\\HPFSBOOT.BIN");
        h = DosOpen(from);
        if (FAPI_FAILED(h) || DosRead(h, hb, sizeof(hb)) != sizeof(hb)) {
            if (!FAPI_FAILED(h))
                DosClose(h);
            puts("HPFSBOOT.BIN fehlt oder ist kaputt - Bootblock nicht ge\x84ndert.\r\n");
            DosExit(1);
        }
        DosClose(h);
    }

    /* Startcode in den Bootsektor, BPB (Bytes 3..61) bleibt */
    h = DosOpenDrive(dst, DRV_OPEN_LOCK);
    if (FAPI_FAILED(h) || DosRead(h, bs, 512) != 512) {
        puts("Laufwerk kann nicht gesperrt werden - Bootsektor nicht ge\x84ndert.\r\n");
        DosExit(1);
    }
    for (i = 0; i < 512; i++)
        if (i < 3 || i >= 0x3E)
            bs[i] = (hp ? hb : (fi.flags & FSI_REMOVABLE) ? boot_fd : boot_hd)[i];
    /* Startcode liest ab dem Anfang im BPB (Byte 28): muss absolut
       sein, auch bei logischen Laufwerken (fremde FORMAT schrieben dort
       den Abstand zur EBR, meist 63) - den Wert des Kernels nehmen */
    if (!(fi.flags & FSI_REMOVABLE) &&
        (bs[28] != (unsigned char)fi.hidden || bs[29] != (unsigned char)(fi.hidden >> 8) ||
         bs[30] != (unsigned char)(fi.hidden >> 16) || bs[31] != (unsigned char)(fi.hidden >> 24))) {
        bs[28] = (unsigned char)fi.hidden;
        bs[29] = (unsigned char)(fi.hidden >> 8);
        bs[30] = (unsigned char)(fi.hidden >> 16);
        bs[31] = (unsigned char)(fi.hidden >> 24);
        puts("Partitionsanfang im Bootsektor berichtigt.\r\n");
    }
    {
        static unsigned long pos;
        pos = 0;
        DosSeek(h, &pos);
        if (DosWrite(h, bs, 512) != 512) {
            DosClose(h);
            puts("Bootsektor nicht schreibbar.\r\n");
            DosExit(1);
        }
        if (hp) {                       /* HPFS: Sektoren 1-15 (Micro-FSD) */
            pos = 512;
            if (DosSeek(h, &pos) || DosWrite(h, hb + 512, 15 * 512) != 15 * 512) {
                DosClose(h);
                puts("Bootblock nicht schreibbar.\r\n");
                DosExit(1);
            }
        }
    }
    DosClose(h);
    puts("System \x81" "bertragen\r\n");
}
