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
 * den Partitionsanfang, Byte 28: SYS setzt ihn absolut, 12.12.2026 -
 * Start von logischen Laufwerken). HPFS (6.6):
 * der ganze Bootblock (Sektoren 0-15, boot/hpfsboot.asm mit Micro-FSD)
 * aus \DOS\SYSTEM\HPFSBOOT.BIN der Quelle, ebenfalls ohne den BPB
 * (eingebaut waere SYS.EXE 8 KB groesser - Diskette 1 ist voll).
 * ext2/ext3 (6.6): UEXT /BOOT schreibt den Startcode (boot/extboot.asm,
 * \DOS\SYSTEM\EXTBOOT.BIN der Quelle) in den Bootbereich und Inode 5;
 * EXT.IFS muss danach in \DOS\SYSTEM des Ziels liegen. exFAT ebenso
 * ueber UEXFAT /BOOT (boot/exfatboot.asm, EXFATBOO.BIN, EXFAT.IFS) - nur
 * in der Fassung mit EXFAT_RW (ein Startlaufwerk muss beschreibbar sein).
 * 7.x: kein exFAT, UEXT /BOOT ist hier eingebaut, Module gibt es nicht.
 * Disketten: ATDOS.SYS muss als erste Datei zusammenhaengend am Anfang
 * liegen - deshalb nur auf eine leere Diskette (FORMAT A: /S).
 * /A kopiert zusaetzlich alle Programme aus \DOS (vollstaendige Installation),
 * die DOS-Box, Klangbaenke, Schriften (\DOS\FONTS) und \DEMO. Was Win16-
 * Programme in \DOS und \DOS\SYSTEM abgelegt haben (DLLs, Schriften,
 * NE-Programme), bleibt liegen (foreign, 14.12.2026).
 * Textprogramme liegen seit 6.10 in \DOS\COMMAND; ihre alte Fassung in \DOS
 * raeumt SYS auf dem Ziel weg (cmddir.h). Eigene Regeln und Einstellungen
 * des Ziels (FIREWALL.INI, HOSTS, DOSBOX.INI ...) bleiben (keepcfg.h).
 * Quelle ist das Startlaufwerk. ERRORLEVEL 0 ok, 1 Fehler.
 */
#include "fapi.h"
#include "util.h"
#include "cmddir.h"
#include "keepcfg.h"
#define BOOT32
#ifdef FAPI32                           /* 7.x: dieselbe Quelle (kernel7/) */
#include "bootcode.h"
int boot_ext(unsigned drive, const char *file);     /* chk/uext.c */
#else
#include "../build/bootcode.h"
#endif

static char args[FAPI_ARGLEN], from[FAPI_PATHLEN], to[FAPI_PATHLEN];
static char sdir[FAPI_PATHLEN], ddir[FAPI_PATHLEN], cs[FAPI_PATHLEN];
static unsigned char bs[512];
static unsigned char hb[8192];          /* HPFS-Bootblock (BSS)          */
static struct fapi_fsinfo fi;
static struct fapi_finfo ff;
static unsigned src = 0xFFFF, dst = 0xFFFF, all, hp, ex;
static unsigned nt;                     /* NTFS, nur 7.x; hp ist dann auch 1 */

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

/* BOXCODE.BIN gehoert zu genau einer ATDOS.SYS (6.8); auf der Setup-
   Diskette 1 ist dafuer kein Platz - dann Bescheid sagen. Gleich nach dem
   Kopieren: am Startlaufwerk endet SYS ohne den Bootsektor. SETUP ruft
   SYS mit /SETUP: es kopiert Diskette 7 (CD: \DISK7) erst danach und
   listet Fehlendes selbst auf */
static unsigned char from_setup;

#ifndef FAPI32
static void box_hint(void)
{
    unsigned h;
    if (from_setup)
        return;
    mk(from, src, "DOS\\SYSTEM\\BOXCODE.BIN");
    if (!FAPI_FAILED(h = DosOpen(from)))
        DosClose(h);
    else if (!(fi.flags & FSI_REMOVABLE))
        puts("F\x81r DOS-Programme fehlt noch BOXCODE.BIN: von Setup-Diskette 7\r\n"
             "nach \\DOS\\SYSTEM kopieren.\r\n");
}
#endif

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

/* Dateien, die Win16-Programme in \DOS (Windows-Verzeichnis) und
   \DOS\SYSTEM (Systemverzeichnis) ablegen, gehoeren nicht zum System -
   SYS laesst sie liegen (mit Office waeren es Megabytes, die Diskette
   liefe voll; docs/SYSTEM-DATEN.md "Systemverzeichnisse"). Fremd ist:
   eine der Endungen unten, oder ein Programm mit NE-/PE-Kopf (unsere
   Programme und Treiber sind FX) - ausser den eigenen in own_ne, die /A
   mitnimmt (ohne /A keine davon: GUI.EXE und WIN16.DLL gehoeren
   zusammen). Neue eigene NE-Dateien und solche mit einer der Endungen
   dort eintragen (tools/syscheck.py prueft es beim Bauen). */
static const char fr_ext[] = "DLLDRVTTFFOTFONTTCOTF386VBXOCXCPLHLPOLBTLBCNTGRP";
static unsigned char fr_hd[64];
static const char own_ne[] =
    "GUI.EXE\0WIN16.DLL\0WIN32S.DLL\0KERNEL32.DLL\0CRTDLL.DLL\0COMCTL32.DLL\0OLE32.DLL\0OLEAUT32.DLL\0OLEDLG.DLL\0WSOCK32.DLL\0VERSION.DLL\0RICHED32.DLL\0CPLRUN.EXE\0"
    "CARDFILE.EXE\0PBRUSH.EXE\0PACKAGER.EXE\0DOSCALLS.DLL\0VIOCALLS.DLL\0KBDCALLS.DLL\0MOUCALLS.DLL\0"
    "NLS.DLL\0MSG.DLL\0QUECALLS.DLL\0SESMGR.DLL\0NETAPI.DLL\0"
    "MONCALLS.DLL\0NAMPIPES.DLL\0MSACM.DLL\0WAVEDEC.DLL\0W32GDI.DLL\0WING32.DLL\0"
    "ATDOSDE.HLP\0ATDOSEN.HLP\0";         /* Hilfe der Oberflaeche */

static int foreign(const char *path, const char *n)
{
    unsigned long pos;
    unsigned h, i;
    const char *x = n + slen(n) - 4;
    if (x < n || *x++ != '.')
        return 0;
    if (all)
        for (i = 0; own_ne[i]; i += slen(own_ne + i) + 1)
            if (same(own_ne + i, n))
                return 0;
    for (i = 0; fr_ext[i]; i += 3)
        if (up(x[0]) == fr_ext[i] && up(x[1]) == fr_ext[i + 1] && up(x[2]) == fr_ext[i + 2])
            return 1;
    if (!match(n, "*.EXE") || FAPI_FAILED(h = DosOpen(path)))
        return 0;
    i = 0;
    if (DosRead(h, fr_hd, 64) == 64 && fr_hd[0] == 'M' && fr_hd[1] == 'Z') {
        pos = fr_hd[0x3C] | ((unsigned long)fr_hd[0x3D] << 8)
            | ((unsigned long)fr_hd[0x3E] << 16) | ((unsigned long)fr_hd[0x3F] << 24);
        if (pos >= 64 && !FAPI_FAILED(DosSeek(h, &pos)) && DosRead(h, fr_hd, 2) == 2)
            i = (fr_hd[0] == 'N' || fr_hd[0] == 'P') && fr_hd[1] == 'E';
    }
    DosClose(h);
    return i;
}

#ifdef FAPI32                           /* Dekoder AV*.COD (rund 8 MB): zuletzt */
static unsigned char av_now, av_left;
static int av_skip(const struct fapi_dirent *e)
{
    static unsigned long fr[2];
    if (match(e->name, "AV*.COD") != av_now)
        return 1;
    if (!av_now)
        return 0;
    if (!FAPI_FAILED(DosFreeSpaceKB(dst, fr)) && fr[1] < (e->size >> 10) + 1024) {
        av_left = 1;                    /* 1 MB bleibt dem Benutzer */
        return 1;
    }
    return 0;
}
#endif
static int copy_dir(const char *rel)
{
    static struct fapi_dirent e;
    static char name[FAPI_PATHLEN];
    unsigned n, filt = same(rel, "DOS") || same(rel, "DOS\\SYSTEM");
    mk(sdir, src, rel);
    mk(ddir, dst, rel);
    if (!is_dir(sdir))                  /* gibt es auf der Quelle nicht  */
        return 0;
    if (!is_dir(ddir))
        DosMkDir(ddir);
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, sdir)); n++) {
        if (e.attr & 0x1C)              /* Verzeichnisse, Bezeichnung,   */
            continue;                   /* Systemdateien (SWAPPER.DAT)   */
#ifdef FAPI32
        if (av_skip(&e))
            continue;
#endif
        scopy(name, rel, sizeof(name));
        scat(name, "\\", sizeof(name));
        scat(name, e.name, sizeof(name));
        if (filt) {                     /* \DOS, \DOS\SYSTEM: ohne das, */
            mk(from, src, name);        /* was Win16-Programme ablegen  */
            if (foreign(from, e.name))
                continue;
        }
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
    unsigned h, i, k;
    int f32;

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
        if (a[0] == '/' && up(a[1]) == 'S') {   /* /SETUP: siehe box_hint */
            from_setup = 1;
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
#ifdef FAPI32
    if (DosQFSInfo(dst, &fi) || (!same(fi.fsname, "FAT") && !same(fi.fsname, "FAT32") &&
                                 !(hp = same(fi.fsname, "HPFS")) &&
                                 !(hp = nt = same(fi.fsname, "NTFS")) &&
                                 !(ex = fi.fsname[0] == 'E' && fi.fsname[2] == 'T'))) {
        puts("AT-DOS startet von FAT, FAT32, HPFS, NTFS und ext2 bis ext4 (zuerst FORMAT).\r\n");
        DosExit(1);
    }
#else
    if (DosQFSInfo(dst, &fi) || (!same(fi.fsname, "FAT") && !same(fi.fsname, "FAT32") &&
                                 !(hp = same(fi.fsname, "HPFS")) &&
                                 !(ex = same(fi.fsname, "EXT")) &&
                                 !(ex = same(fi.fsname, "EXFAT") ? 2 : 0))) {
        puts("Ziel ist kein FAT-, HPFS-, ext- oder exFAT-Datentr\x84ger (zuerst FORMAT).\r\n");
        DosExit(1);
    }
#endif
    h = DosOpenDrive(dst, DRV_OPEN_READ);       /* FAT12 oder FAT16?     */
    if (FAPI_FAILED(h) || DosRead(h, bs, 512) != 512) {
        puts("Bootsektor nicht lesbar.\r\n");
        DosExit(1);
    }
    DosClose(h);
    i = (bs[54 + 3] == '1' && bs[54 + 4] == '6') ||     /* "FAT16   "  */
        (bs[82 + 3] == '3' && bs[82 + 4] == '2') ||     /* "FAT32   "  */
        (hp && bs[54] == 'H' && bs[55] == 'P') ||       /* "HPFS    "  */
        (nt && bs[3] == 'N' && bs[4] == 'T') ||         /* "NTFS    "  */
        ex;                             /* ext2/3, exFAT: U* /BOOT       */
    if (!(fi.flags & FSI_REMOVABLE) && !i) {
        puts("Startf\x84hig sind nur FAT16-/FAT32-/HPFS-/ext-/exFAT-Partitionen und Disketten.\r\n");
        DosExit(1);
    }
#ifdef FAPI32
    if (fi.flags & FSI_REMOVABLE) {
        puts("Startdisketten legt die 7.x noch nicht an.\n");
        DosExit(1);
    }
#endif
    if ((fi.flags & FSI_REMOVABLE) && !ex) {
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
#ifndef FAPI32                          /* 7.x: alles in \DOS             */
    mk(ddir, dst, "DOS\\COMMAND");
    if (!is_dir(ddir))
        DosMkDir(ddir);
#endif
    if (copy_dir("DOS\\SYSTEM"))
        DosExit(1);
    if (all) {                          /* /A: alle Werkzeuge, DOS-Box,
                                           Klangbaenke, Schriften, Demos */
        if (copy_dir("DOS") || copy_dir("DOS\\COMMAND") || copy_dir("DOS\\MDOS") ||
            copy_dir("DOS\\SYSTEM\\SFBANK") || copy_dir("DOS\\FONTS") ||
            copy_dir("DOS\\GUI") || copy_dir("DEMO"))
            DosExit(1);
#ifdef FAPI32
        av_now = 1;
        if (copy_dir("DOS\\SYSTEM"))
            DosExit(1);
        av_now = 0;
        if (av_left)
            puts("Der Platz reicht nicht f\x81r alle Dekoder des Medienplayers\r\n"
                 "(AV*.COD in \\DOS\\SYSTEM), der Rest ist kopiert.\r\n");
#endif
    } else {
#ifdef FAPI32                           /* 7.x: alles in \DOS */
        cp("DOS\\CHKDSK.EXE", 0, 0);  /* Pruefung beim Start braucht es */
#else
        if (!cp(CMD_DIR "CHKDSK.EXE", 0, 0))    /* Pruefung beim Start   */
            cmd_moved(to);              /* braucht es                    */
        cp("DOS\\CONFIG.TXT", 0, 0);  /* Treiberbloecke fuer SETUP /HW  */
        cp("DOS\\CONFIGEN.TXT", 0, 0);
#endif
    }

#ifdef FAPI32                           /* Start ohne BIOS */
    mk(sdir, src, "EFI\\BOOT");
    mk(ddir, dst, "EFI");
    if (is_dir(sdir)) {
        if (!is_dir(ddir))
            DosMkDir(ddir);
        if (copy_dir("EFI\\BOOT"))
            DosExit(1);
    }
#endif
#ifndef FAPI32
    box_hint();
#endif

#ifdef FAPI32
    if (ex) {
        mk(from, src, "DOS\\SYSTEM\\EXTBOOT.BIN");
        if (boot_ext(dst, from))
            DosExit(1);
        puts("System \x81" "bertragen\r\n");
        return;
    }
#else
    if (ex) {                           /* ext2/3: UEXT, exFAT: UEXFAT   */
        static char cmd[FAPI_ARGLEN];
        mk(to, dst, ex == 2 ? "DOS\\SYSTEM\\EXFAT.IFS" : "DOS\\SYSTEM\\EXT.IFS");
        if (FAPI_FAILED(h = DosOpen(to))) {
            puts(ex == 2 ? "EXFAT.IFS" : "EXT.IFS");
            puts(" fehlt in \\DOS\\SYSTEM der Quelle (Setup-Diskette 5) - ohne\r\n"
                 "das Modul startet AT-DOS nicht von diesem Datentr\x84ger.\r\n");
            DosExit(1);
        }
        DosClose(h);
        mk(cmd, src, ex == 2 ? "DOS\\SYSTEM\\UEXFAT.EXE " : "DOS\\SYSTEM\\UEXT.EXE ");
        k = slen(cmd);
        cmd[k++] = (char)('A' + dst);
        cmd[k++] = ':';
        cmd[k] = 0;
        scat(cmd, " /BOOT:", sizeof(cmd));
        k = slen(cmd);
        mk(cmd + k, src, ex == 2 ? "DOS\\SYSTEM\\EXFATBOO.BIN" : "DOS\\SYSTEM\\EXTBOOT.BIN");
        if (DosExecPgm(cmd, EXEC_SYNC) || DosQChildRC()) {
            puts(ex == 2 ? "Startcode nicht geschrieben (exFAT-Start nur in der Fassung mit\r\n"
                           "Schreiben: UEXFAT.EXE, EXFATBOO.BIN in \\DOS\\SYSTEM).\r\n"
                         : "Startcode nicht geschrieben (UEXT.EXE, EXTBOOT.BIN in \\DOS\\SYSTEM).\r\n");
            DosExit(1);
        }
        puts("System \x81" "bertragen\r\n");
        return;
    }
#endif
    if (hp) {                           /* Bootblock aus der Quelle      */
        mk(from, src, nt ? "DOS\\SYSTEM\\NTFSBOOT.BIN" : "DOS\\SYSTEM\\HPFSBOOT.BIN");
        h = DosOpen(from);
        if (FAPI_FAILED(h) || DosRead(h, hb, sizeof(hb)) != sizeof(hb)) {
            if (!FAPI_FAILED(h))
                DosClose(h);
            puts(nt ? "NTFSBOOT.BIN" : "HPFSBOOT.BIN");
            puts(" fehlt oder ist kaputt - Bootblock nicht ge\x84ndert.\r\n");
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
#ifdef FAPI32
    if (bs[12] > 2) {                   /* Sektoren ueber 512 Byte: das BIOS kann es
                                           nicht, der Lader von UEFI braucht nichts */
        DosClose(h);
        puts("System \x81" "bertragen, es startet nur mit UEFI.\r\n");
        DosExit(0);
    }
#endif
    f32 = fi.fsname[3] == '3' && fi.fsname[4] == '2';  /* "FAT32"   */
    for (i = 0; i < 512; i++)           /* FAT32: BPB bis 59h            */
        if (i < 3 || i >= (nt ? 0x54 : f32 ? 0x5A : 0x3E))
            bs[i] = (hp ? hb : f32 ? boot_32 :
                     (fi.flags & FSI_REMOVABLE) ? boot_fd : boot_hd)[i];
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
#ifdef FAPI32
        if (nt) {                       /* Kopien: hinten (Windows ab 2000) */
            unsigned long n = (bs[40] | (unsigned long)bs[41] << 8 | (unsigned long)bs[42] << 16 |
                               (unsigned long)bs[43] << 24);
            unsigned s = bs[13] <= 0x80 ? bs[13] : 1U << (256 - bs[13]);
            DosClose(h);                /* Stellen in Sektoren: hinter 4 GB */
            h = DosOpenDrive(dst, DRV_OPEN_LOCK | DRV_OPEN_LBA);
            if (FAPI_FAILED(h)) {
                puts("Kopie des Bootsektors nicht schreibbar.\r\n");
                DosExit(1);
            }
            for (i = 0; i < 2; i++) {   /* und in der Mitte (NT 3.51), wenn dort eine steht */
                pos = i ? n / s / 2 * s : n;
                if (i && (DosSeek(h, &pos) || DosRead(h, hb, 512) != 512 || hb[3] != 'N' || hb[4] != 'T' ||
                          hb[5] != 'F' || hb[6] != 'S' || hb[510] != 0x55))
                    break;
                pos = i ? n / s / 2 * s : n;
                if (DosSeek(h, &pos) || DosWrite(h, bs, 512) != 512)
                    puts("Kopie des Bootsektors nicht schreibbar.\r\n");
            }
        }
#endif
        if (f32) {                      /* zweiter Teil des Startcodes   */
            pos = 2UL << 9;             /* in den reservierten Sektor 2  */
            if (DosSeek(h, &pos) || DosWrite(h, (void *)boot_32b, 512) != 512) {
                DosClose(h);
                puts("Sektor 2 nicht schreibbar.\r\n");
                DosExit(1);
            }
        }
        k = bs[50] | (bs[51] << 8);     /* FAT32: Kopie (meist Sektor 6) */
        if (f32 && k && k < (bs[14] | (bs[15] << 8))) {
            pos = (unsigned long)k << 9;
            if (DosSeek(h, &pos) || DosWrite(h, bs, 512) != 512)
                puts("Kopie des Bootsektors nicht schreibbar.\r\n");
        }
    }
    DosClose(h);
    puts("System \x81" "bertragen\r\n");
}
