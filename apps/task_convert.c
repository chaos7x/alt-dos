/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CONVERT.EXE - Dateisystem eines Laufwerks umwandeln (wie Windows NT):
 *
 *   CONVERT Laufwerk: /FS:FAT32 [/LFN:VFAT|EA] [/V]
 *   CONVERT Laufwerk: /FS:FAT16 [/LFN:VFAT|EA] [/V]  FAT32 -> FAT16 (ufat32_to16.c)
 *   CONVERT Laufwerk: /LFN:VFAT | /LFN:EA   lange Namen umwandeln
 *   CONVERT Laufwerk: /FS:HPFS         FAT12/16/32 -> HPFS (uhpfs_conv.c, 6.6)
 *   CONVERT Laufwerk: /FS:FAT16|FAT32 [/NOEA]  HPFS -> FAT (uhpfs_tofat.c)
 *   CONVERT Laufwerk: /FS:FAT16|FAT32 [/NOEA]  ext2/ext3 -> FAT (uext_tofat.c)
 *   CONVERT Laufwerk: /FS:EXT2|EXT3    FAT12/16/32 -> ext2/ext3 (UEXTCV.EXE,
 *                                      uext_conv.c, 6.6)
 *   CONVERT Laufwerk: /GROW            Dateisystem auf die Groesse der
 *                                      Partition wachsen lassen (UGROW.EXE, 6.7)
 *
 * Wie FORMAT und CHKDSK nur der Verteiler: erst CHKDSK Laufwerk: (bricht
 * bei Fehlern ab), dann U<Ziel>.EXE Laufwerk: /CONVERT aus \DOS\SYSTEM
 * des Startlaufwerks. Heute: FAT16 -> FAT32 (UFAT32.EXE, ufat32_conv.c),
 * lange Namen auf FAT12/16 (UFAT.EXE) und FAT32 (UFAT32.EXE, ufat_e2v.c).
 * ERRORLEVEL: 0 umgewandelt, 3 abgebrochen/Fehler, 4 falscher Aufruf.
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN], cmd[FAPI_ARGLEN], fs[12], lfn[8], path[FAPI_PATHLEN], chk[FAPI_PATHLEN], cs[FAPI_PATHLEN];
static struct fapi_fsinfo fi;

/* Programm auf dem Startlaufwerk: <sys>\DOS\<sub><name> */
static int sys_prog(char *out, const char *sub, const char *name)
{
    unsigned h;
    out[0] = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        out[0] = up(cs[0]);
    out[1] = 0;
    scat(out, ":\\DOS\\", FAPI_PATHLEN);
    scat(out, sub, FAPI_PATHLEN);
    scat(out, name, FAPI_PATHLEN);
    h = DosOpen(out);
    if (FAPI_FAILED(h))
        return -1;
    DosClose(h);
    return 0;
}

static int aut;                         /* /AUTO: beim Start, ohne Fragen */
static int grow;                        /* /GROW                         */
static char gpath[FAPI_PATHLEN];        /* UGROW.EXE                     */
static int noea;                        /* /NOEA: HPFS-EAs aufgeben      */

/* EXT.IFS laden (wie need_hpfs) */
static void need_ext(void)
{
    static struct fapi_drvinfo di;
    static char p[FAPI_PATHLEN];
    unsigned i;
    for (i = 0; DosDrvInfo(i, &di) == 0; i++)
        if (di.kind == 2 && (same(di.name, "EXT.IFS") || same(di.name, "EXT2.IFS")))
            return;
    if (sys_prog(p, "SYSTEM\\", "EXT.IFS") == 0)
        DosLoadDriver(p, DRVL_IFS);
}

/* IFS=EXT.IFS in der CONFIG.SYS des Startlaufwerks einschalten: eine
   REM-Zeile "REM IFS=EXT.IFS" (bzw. EXT2.IFS) verliert ihr REM, sonst
   kommt die Zeile ans Ende */
static void cfg_ext(void)
{
    static char cfg[16384], p[16], w[20];
    unsigned h, k, i, j, ln, o, rem_at = 0xFFFF;
    p[0] = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        p[0] = up(cs[0]);
    p[1] = 0;
    scat(p, ":\\CONFIG.SYS", sizeof(p));
    h = DosOpen(p);
    if (FAPI_FAILED(h))
        return;
    k = DosRead(h, cfg, sizeof(cfg) - 1);
    DosClose(h);
    if (FAPI_FAILED(k) || k + 16 >= sizeof(cfg) - 1) {
        if (!FAPI_FAILED(k))
            puts("CONFIG.SYS zu gro\xE1 - IFS=EXT.IFS bitte von Hand eintragen.\r\n");
        return;
    }
    for (i = 0; i < k; i = ln) {
        for (ln = i; ln < k && cfg[ln] != '\n'; ln++)
            ;
        if (ln < k)
            ln++;
        for (o = i; o < ln && (cfg[o] == ' ' || cfg[o] == '\t'); o++)
            ;
        for (j = 0; j < sizeof(w) - 1 && o + j < ln && cfg[o + j] > ' '; j++)
            w[j] = up(cfg[o + j]);
        w[j] = 0;
        if (same(w, "REM") && o + 4 < ln) {
            unsigned q = o + 4;
            for (j = 0; j < sizeof(w) - 1 && q + j < ln && cfg[q + j] > ' '; j++)
                w[j] = up(cfg[q + j]);
            w[j] = 0;
            if ((same(w, "IFS=EXT.IFS") || same(w, "IFS=EXT2.IFS")) && rem_at == 0xFFFF)
                rem_at = o;
        } else if (same(w, "IFS=EXT.IFS") || same(w, "IFS=EXT2.IFS"))
            return;                     /* schon eingeschaltet           */
    }
    if (rem_at != 0xFFFF) {             /* "REM " herausnehmen           */
        for (i = rem_at; i + 4 < k; i++)
            cfg[i] = cfg[i + 4];
        k -= 4;
    } else {
        if (k && cfg[k - 1] != '\n') {
            cfg[k++] = '\r';
            cfg[k++] = '\n';
        }
        for (i = 0; "IFS=EXT.IFS\r\n"[i]; i++)
            cfg[k++] = "IFS=EXT.IFS\r\n"[i];
    }
    h = DosCreate(p);
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, cfg, k);
    DosClose(h);
    puts("IFS=EXT.IFS in CONFIG.SYS eingeschaltet.\r\n");
}

/* HPFS.IFS laden, falls noch nicht da - sonst verschwindet das Laufwerk
   nach der Umwandlung bis zum Neustart */
static void need_hpfs(void)
{
    static struct fapi_drvinfo di;
    static char p[FAPI_PATHLEN];
    unsigned i;
    for (i = 0; DosDrvInfo(i, &di) == 0; i++)
        if (di.kind == 2 && same(di.name, "HPFS.IFS"))
            return;
    if (sys_prog(p, "SYSTEM\\", "HPFS.IFS") == 0)
        DosLoadDriver(p, DRVL_IFS);
}

/* IFS=HPFS.IFS in der CONFIG.SYS des Startlaufwerks als erste Zeile nach
   den einleitenden REM-Zeilen - wie OS/2, das HPFS.IFS in Zeile 1
   schreibt. Eine schon eingeschaltete Zeile (mit Schaltern) wandert nach
   vorn, weitere fallen weg; die REM-Beispielzeile bleibt stehen. Der
   Kernel braucht es nicht (er laedt HPFS.IFS beim Start von HPFS ohnehin
   gleich nach BASEDEV=), es zeigt nur, wovon das System startet. */
static unsigned cfg_line(const char *cfg, unsigned k, unsigned i, int *rem)
{                                       /* -> Ende der Zeile ab i       */
    static char w[16];
    unsigned j, o = i, ln;
    for (ln = i; ln < k && cfg[ln] != '\n'; ln++)
        ;
    if (ln < k)
        ln++;
    for (j = 0; j < 4 && o + j < k; j++)
        w[j] = up(cfg[o + j]);
    *rem = 0;
    if (j == 4 && w[0] == 'R' && w[1] == 'E' && w[2] == 'M' &&
        (w[3] == ' ' || w[3] == '\r' || w[3] == '\n'))
        *rem = 1;                       /* REM-Zeile                     */
    else if (o >= k || cfg[o] == '\r' || cfg[o] == '\n' || cfg[o] == ';')
        *rem = 2;                       /* leer oder Kommentar           */
    if (*rem == 1)
        o += 4;
    for (j = 0; j < 12 && o + j < k; j++)
        w[j] = up(cfg[o + j]);
    w[j] = 0;
    if (same(w, "IFS=HPFS.IFS") && (o + 12 >= k || cfg[o + 12] <= ' '))
        *rem |= 4;                      /* HPFS-Zeile                    */
    return ln;
}

static void cfg_hpfs(void)
{
    static char cfg[16384], line[160];
    static char p[16];
    static const char note[] = "REM --- HPFS (von CONVERT eingetragen): Dateisystem zuerst, wie OS/2 ---\r\n";
    unsigned h, k, i, j, ln, ins = 0xFFFF, n = 0;
    int r, have = 0;
    p[0] = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        p[0] = up(cs[0]);
    p[1] = 0;
    scat(p, ":\\CONFIG.SYS", sizeof(p));
    h = DosOpen(p);
    if (FAPI_FAILED(h))
        return;
    k = DosRead(h, cfg, sizeof(cfg) - 1);
    DosClose(h);
    if (FAPI_FAILED(k) || k >= sizeof(cfg) - 1) {
        if (!FAPI_FAILED(k))
            puts("CONFIG.SYS zu gro\xE1 - IFS=HPFS.IFS bitte von Hand vorn eintragen.\r\n");
        return;
    }
    cfg[k] = 0;
    for (i = 0; i < k; i = ln) {        /* erste Zeile nach den REMs     */
        ln = cfg_line(cfg, k, i, &r);
        if ((r & 3) == 0) {
            if (r == 4)
                return;                 /* steht schon vorn              */
            if (ins == 0xFFFF)
                ins = i;                /* kein Abschnitt davor          */
            break;
        }
        if ((cfg[i] == '\r' || cfg[i] == '\n') && ln < k)
            ins = ln;                   /* vor den Abschnitt (Leerzeile) */
    }
    if (ins == 0xFFFF || i >= k)
        ins = k;
    for (i = ins; i < k; ) {            /* eingeschaltete Zeilen holen   */
        ln = cfg_line(cfg, k, i, &r);
        if (r != 4) {
            i = ln;
            continue;
        }
        if (!have) {
            for (j = 0; i + j < ln && j < sizeof(line) - 3; j++)
                line[j] = cfg[i + j];
            n = j;
            have = 1;
        }
        for (j = ln; j <= k; j++)       /* Zeile herausnehmen (mit 0)    */
            cfg[i + j - ln] = cfg[j];
        k -= ln - i;
    }
    if (!have) {
        scopy(line, "IFS=HPFS.IFS\r\n", sizeof(line));
        n = slen(line);
    } else if (!n || line[n - 1] != '\n') {
        line[n++] = '\r';
        line[n++] = '\n';
    }
    j = slen(note);
    if (ins == k && k && cfg[k - 1] != '\n') {
        cfg[k++] = '\r';
        cfg[k++] = '\n';
        ins = k;
    }
    if (k + j + n >= sizeof(cfg)) {
        puts("CONFIG.SYS zu gro\xE1 - IFS=HPFS.IFS bitte von Hand vorn eintragen.\r\n");
        return;
    }
    for (i = k; i > ins; i--)           /* Platz schaffen                */
        cfg[i - 1 + j + n] = cfg[i - 1];
    for (i = 0; i < j; i++)
        cfg[ins + i] = note[i];
    for (i = 0; i < n; i++)
        cfg[ins + j + i] = line[i];
    k += j + n;
    if (ins + j + n < k && cfg[ins + j + n] != '\r' && k + 2 < sizeof(cfg)) {
        for (i = k; i > ins + j + n; i--)   /* Leerzeile dahinter        */
            cfg[i + 1] = cfg[i - 1];
        cfg[ins + j + n] = '\r';
        cfg[ins + j + n + 1] = '\n';
        k += 2;
    }
    h = DosCreate(p);
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, cfg, k);
    DosClose(h);
    puts("IFS=HPFS.IFS in CONFIG.SYS vorn eingetragen (wie OS/2).\r\n");
}

static unsigned run(const char *prog, unsigned d, const char *opt)
{
    unsigned k;
    scopy(cmd, prog, sizeof(cmd));
    k = slen(cmd);
    cmd[k++] = ' ';
    cmd[k++] = (char)('A' + d);
    cmd[k++] = ':';
    cmd[k] = 0;
    scat(cmd, opt, sizeof(cmd));
    if (aut && *opt)                    /* U*.EXE: alle Fragen mit Ja    */
        scat(cmd, " /AUTO", sizeof(cmd));
    if (DosExecPgm(cmd, EXEC_SYNC)) {
        puts("Programm kann nicht gestartet werden: ");
        puts(prog);
        puts("\r\n");
        return 3;
    }
    return DosQChildRC();
}

/* Wie NT: laesst sich das Laufwerk nicht sperren (Startlaufwerk mit
   Auslagerungsdatei, offene Dateien), fuer den naechsten Start in
   \AUTOCHK.LST vormerken - CMD.EXE /P ruft dann CONVERT ... /AUTO,
   bevor Auslagerungsdatei und LOOP= die Platte belegen */
static void need_lock(unsigned d)
{
    static char line[48];
    unsigned h = DosOpenDrive(d, DRV_OPEN_LOCK);
    if (!FAPI_FAILED(h)) {
        DosClose(h);
        return;
    }
    if (h == FAPI_ERR_WP) {
        puts("Der Datentr\x84ger ist schreibgesch\x81tzt.\r\n");
        DosExit(3);
    }
    if (aut) {
        puts("Das Laufwerk kann nicht gesperrt werden.\r\n");
        DosExit(3);
    }
    puts(grow && !fs[0] ?
         "Das Laufwerk kann nicht gesperrt werden, weil Dateien darauf ge\x94" "ffnet\r\n"
         "sind (z. B. Startlaufwerk). Soll es beim n\x84" "chsten Neustart wachsen\r\n"
         "(J/N)? " :
         "Das Laufwerk kann nicht gesperrt werden, weil Dateien darauf ge\x94" "ffnet\r\n"
         "sind (z. B. Startlaufwerk). Soll es beim n\x84" "chsten Neustart umgewandelt\r\n"
         "werden (J/N)? ");
    if (!ask_yn())
        DosExit(3);
    line[0] = (char)('A' + d);
    line[1] = 0;
    scat(line, ": /CONVERT", sizeof(line));
    if (fs[0]) {
        scat(line, " /FS:", sizeof(line));
        scat(line, fs, sizeof(line));
    }
    if (grow)
        scat(line, " /GROW", sizeof(line));
    if (noea)
        scat(line, " /NOEA", sizeof(line));
    if (lfn[0]) {
        scat(line, " /LFN:", sizeof(line));
        scat(line, lfn, sizeof(line));
    }
    scat(line, "\r\n", sizeof(line));
    path[0] = 'C';                      /* Liste auf dem Startlaufwerk   */
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':')
        path[0] = up(cs[0]);
    path[1] = 0;
    scat(path, ":\\AUTOCHK.LST", sizeof(path));
    h = DosAppend(path);
    if (FAPI_FAILED(h)) {
        puts("AUTOCHK.LST kann nicht geschrieben werden.\r\n");
        DosExit(3);
    }
    DosWrite(h, line, slen(line));
    DosClose(h);
    puts(grow && !fs[0] ? "Das Laufwerk w\x84" "chst beim n\x84" "chsten Neustart.\r\n" :
                          "Das Laufwerk wird beim n\x84" "chsten Neustart umgewandelt.\r\n");
    DosExit(0);
}

/* HPFS <-> ext2/ext3 geht nur ueber FAT: beide Schritte nennen. Bis
   260 MB nimmt FAT32 Cluster zu 512 Byte (uhpfs_tofat.c, uext_tofat.c),
   die UEXTCV ablehnt - dort ueber FAT16. */
static void via_fat(unsigned d)
{
    puts("Direkt geht das nicht, nur in zwei Schritten \x81" "ber FAT. Zuerst:\r\n  CONVERT ");
    putc((char)('A' + d));
    puts(fi.sectors <= 532480UL ? ": /FS:FAT16" : ": /FS:FAT32");
    puts("\r\nund wenn das fertig ist:\r\n  CONVERT ");
    putc((char)('A' + d));
    puts(": /FS:");
    puts(fs);
    puts("\r\n");
    DosExit(3);
}

static void grow_prog(void)
{
    if (sys_prog(gpath, "COMMAND\\", "UGROW.EXE")) {
        puts("UGROW.EXE fehlt (Setup-Diskette 6).\r\n");
        DosExit(3);
    }
}

void main(void)
{
    static char prog[16];
    char *a;
    unsigned d = 0xFFFF, k;
    int verb = 0;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[1] == ':' && a[0] != '/')
            d = (unsigned)(up(a[0]) - 'A');
        else if (a[0] == '/' && up(a[1]) == 'F' && up(a[2]) == 'S' && a[3] == ':') {
            for (k = 0; a[4 + k] && a[4 + k] != ' ' && k < sizeof(fs) - 1; k++)
                fs[k] = up(a[4 + k]);
            fs[k] = 0;
        } else if (a[0] == '/' && up(a[1]) == 'L' && up(a[2]) == 'F' && up(a[3]) == 'N' &&
                   a[4] == ':') {
            for (k = 0; a[5 + k] && a[5 + k] != ' ' && k < sizeof(lfn) - 1; k++)
                lfn[k] = up(a[5 + k]);
            lfn[k] = 0;
        } else if (a[0] == '/' && up(a[1]) == 'V')
            verb = 1;
        else if (a[0] == '/' && up(a[1]) == 'N' && up(a[2]) == 'O' && up(a[3]) == 'E')
            noea = 1;
        else if (a[0] == '/' && up(a[1]) == 'G' && up(a[2]) == 'R')
            grow = 1;
        else if (a[0] == '/' && up(a[1]) == 'A' && up(a[2]) == 'U')
            aut = 1;
        else if (a[0] == '/' && a[1] == '?') {
            puts("Wandelt das Dateisystem eines Laufwerks um, ohne Daten zu l\x94schen.\r\n\r\n"
                 "CONVERT Laufwerk: /FS:FAT32 | /FS:FAT16 [/LFN:VFAT | /LFN:EA] [/V]\r\n"
                 "CONVERT Laufwerk: /FS:HPFS | /FS:FAT16 | /FS:FAT32 [/NOEA]  (HPFS)\r\n"
                 "CONVERT Laufwerk: /FS:EXT2 | /FS:EXT3 bzw. /FS:FAT16 | /FS:FAT32 [/NOEA]  (ext)\r\n"
                 "CONVERT Laufwerk: /LFN:VFAT | /LFN:EA\r\n"
                 "CONVERT Laufwerk: [/FS:FAT32] /GROW\r\n\r\n"
                 "  /FS:FAT32  FAT16-Partition in FAT32 umwandeln (ab AT-DOS 6.0;\r\n"
                 "             kleinere Zuordnungseinheiten)\r\n"
                 "  /FS:FAT16  FAT32-Partition bis etwa 2 GB zur\x81" "ck in FAT16 (gr\x94\xE1" "ere\r\n"
                 "             Zuordnungseinheiten, Dateien werden dazu neu geordnet)\r\n"
                 "  /FS:HPFS   FAT- oder FAT32-Partition in HPFS umwandeln (6.6)\r\n"
                 "             HPFS-Partition mit /FS:FAT16 oder /FS:FAT32 zur\x81" "ck\r\n"
                 "  /NOEA      HPFS -> FAT: erweiterte Attribute aufgeben, ext -> FAT:\r\n"
                 "             Verweise und Ger\x84tedateien aufgeben\r\n"
                 "  /FS:EXT2   FAT- oder FAT32-Partition in ext2 umwandeln (Linux;\r\n"
                 "  /FS:EXT3   mit Journal), 6.6; ext2/ext3 mit /FS:FAT16 oder /FS:FAT32 zur\x81" "ck\r\n"
                 "             HPFS <-> ext2/ext3 geht nur in zwei Schritten: erst /FS:FAT32\r\n"
                 "             (bis 260 MB /FS:FAT16), danach das Ziel\r\n"
                 "  /LFN:VFAT  lange Namen aus EA DATA. SF in VFAT-Eintr\x84ge (wie\r\n"
                 "             Windows 95/98)\r\n"
                 "  /LFN:EA    lange VFAT-Namen nach EA DATA. SF (zur\x81" "ck)\r\n"
                 "             Mit /FS: Form der langen Namen danach (sonst bei\r\n"
                 "             FAT32 nach LONGNAMES=, bei FAT16 wie sie sind)\r\n"
                 "  /GROW      Dateisystem auf die Gr\x94\xE1" "e seiner Partition wachsen lassen\r\n"
                 "             (FAT, FAT32, HPFS, ext2, ext3; ab 6.7)\r\n"
                 "  /V         Einzelheiten anzeigen\r\n\r\n"
                 "Vorher wird das Laufwerk mit CHKDSK gepr\x81" "ft.\r\n");
            return;
        } else {
            puts("Ung\x81ltiger Parameter - ");
            puts(a);
            puts("\r\n");
            DosExit(4);
        }
    }
    if (lfn[0] && !same(lfn, "VFAT") && !same(lfn, "EA")) {
        puts("Aufruf: CONVERT Laufwerk: /LFN:VFAT oder /LFN:EA\r\n");
        DosExit(4);
    }
    /* /FS:FAT32 /GROW auf FAT32 (oder nach einer Unterbrechung): nur wachsen */
    if (d != 0xFFFF && grow && same(fs, "FAT32") && DosQFSInfo(d, &fi) == 0 &&
        (same(fi.fsname, "FAT32") || same(fi.fsname, "RAW")))
        fs[0] = 0;
    if (grow && fs[0] && !same(fs, "FAT32")) {
        puts("/GROW geht nur allein oder mit /FS:FAT32.\r\n");
        DosExit(4);
    }
    if (d != 0xFFFF && grow && !fs[0]) {    /* wachsen (6.7)             */
        if (DosQFSInfo(d, &fi) || (fi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
            puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
            DosExit(3);
        }
        grow_prog();
        if (sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("CHKDSK.EXE fehlt.\r\n");
            DosExit(3);
        }
        need_lock(d);
        if (!same(fi.fsname, "RAW")) {  /* RAW: unterbrochenes Wachsen    */
            puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
            if (run(chk, d, "") != 0) {
                puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK /F ausf\x81hren.\r\n");
                DosExit(3);
            }
            if (same(fi.fsname, "HPFS") && sys_prog(chk, "SYSTEM\\", "UHPFS.EXE") == 0)
                run(chk, d, " /F /AUTO /LAST");
        }
        DosExit(run(gpath, d, " /AUTO"));
    }
    if (d != 0xFFFF && lfn[0] && !fs[0]) {  /* nur lange Namen umwandeln */
        const char *u;
        if (DosQFSInfo(d, &fi) || (fi.flags & FSI_READONLY) ||
            (!same(fi.fsname, "FAT32") && !same(fi.fsname, "FAT"))) {
            puts("Lange Namen umwandeln geht nur auf beschreibbaren FAT-Laufwerken.\r\n");
            DosExit(3);
        }
        u = same(fi.fsname, "FAT32") ? "UFAT32.EXE" : "UFAT.EXE";
        if (sys_prog(path, "SYSTEM\\", u) || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts(u);
            puts(" oder CHKDSK.EXE fehlt.\r\n");
            DosExit(3);
        }
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        DosExit(run(path, d, lfn[0] == 'V' ? " /LFN:VFAT" : " /LFN:EA"));
    }
    if (d == 0xFFFF || !fs[0]) {
        puts("Aufruf: CONVERT Laufwerk: /FS:FAT16|FAT32|HPFS|EXT2|EXT3 [/NOEA] [/V]\r\n"
             "        CONVERT Laufwerk: /LFN:VFAT|EA oder /GROW\r\n"
             "CONVERT /? erkl\x84rt die Parameter.\r\n");
        DosExit(4);
    }
    if (DosGetVersion() < 0x0600 &&     /* 5.x: kein FAT32 im Kernel,    */
        !same(fs, "HPFS") &&            /* HPFS geht (FAT16 <-> HPFS)    */
        !(same(fs, "FAT16") && DosQFSInfo(d, &fi) == 0 &&
          (same(fi.fsname, "HPFS") || same(fi.fsname, "EXT")))) {
        puts("FAT32 gibt es erst ab AT-DOS 6.0.\r\n");
        DosExit(4);
    }
    if ((same(fs, "FAT16") || same(fs, "FAT32")) && DosQFSInfo(d, &fi) == 0 &&
        same(fi.fsname, "EXT")) {       /* ext2/ext3 -> FAT (6.6)        */
        if (fi.flags & (FSI_READONLY | FSI_REMOVABLE)) {
            puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
            DosExit(3);
        }
        if (sys_prog(path, "SYSTEM\\", "UEXTCV.EXE") || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("UEXTCV.EXE oder CHKDSK.EXE fehlt (Setup-Diskette 5).\r\n");
            DosExit(3);
        }
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK ");
            putc((char)('A' + d));
            puts(": /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        DosExit(run(path, d, same(fs, "FAT16") ? (noea ? " /TO16 /NOEA" : " /TO16")
                                               : (noea ? " /TO32 /NOEA" : " /TO32")) ? 3 : 0);
    }
    if ((same(fs, "FAT16") || same(fs, "FAT32")) && DosQFSInfo(d, &fi) == 0 &&
        same(fi.fsname, "HPFS")) {      /* HPFS -> FAT (6.6)             */
        if (fi.flags & (FSI_READONLY | FSI_REMOVABLE)) {
            puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
            DosExit(3);
        }
        if (sys_prog(path, "SYSTEM\\", "UHPFS.EXE") || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("UHPFS.EXE oder CHKDSK.EXE fehlt.\r\n");
            DosExit(3);
        }
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK ");
            putc((char)('A' + d));
            puts(": /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        DosExit(run(path, d, same(fs, "FAT16") ? (noea ? " /TO16 /NOEA" : " /TO16")
                                               : (noea ? " /TO32 /NOEA" : " /TO32")) ? 3 : 0);
    }
    if (same(fs, "FAT16")) {            /* FAT32 -> FAT16                */
        if (DosQFSInfo(d, &fi) || (fi.flags & (FSI_READONLY | FSI_REMOVABLE)) ||
            !same(fi.fsname, "FAT32")) {
            puts("Nur FAT32-Partitionen auf Festplatten lassen sich nach FAT16 umwandeln.\r\n");
            DosExit(3);
        }
        if (sys_prog(path, "SYSTEM\\", "UFAT32.EXE") || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("UFAT32.EXE oder CHKDSK.EXE fehlt.\r\n");
            DosExit(3);
        }
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        if (run(path, d, verb ? " /TO16 /V" : " /TO16"))
            DosExit(3);
        if (lfn[0]) {                   /* danach lange Namen (jetzt FAT16) */
            if (sys_prog(path, "SYSTEM\\", "UFAT.EXE")) {
                puts("UFAT.EXE fehlt - lange Namen nicht umgewandelt.\r\n");
                DosExit(3);
            }
            DosExit(run(path, d, lfn[0] == 'V' ? " /LFN:VFAT" : " /LFN:EA") ? 3 : 0);
        }
        DosExit(0);
    }
    if (same(fs, "EXT2") || same(fs, "EXT3")) {     /* FAT -> ext (6.6)  */
        static char bt[FAPI_PATHLEN], opt[FAPI_PATHLEN + 32];
        if (DosQFSInfo(d, &fi) || (fi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
            puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
            DosExit(3);
        }
        if (same(fi.fsname, "EXT")) {
            puts("Das Laufwerk ist bereits ext2/ext3.\r\n");
            DosExit(3);
        }
        if (same(fi.fsname, "HPFS"))
            via_fat(d);
        if (!same(fi.fsname, "FAT") && !same(fi.fsname, "FAT32")) {
            puts("Nur FAT- und FAT32-Laufwerke lassen sich nach ext2/ext3 umwandeln.\r\n");
            DosExit(3);
        }
        if (sys_prog(path, "SYSTEM\\", "UEXTCV.EXE") || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("UEXTCV.EXE oder CHKDSK.EXE fehlt (Setup-Diskette 5).\r\n");
            DosExit(3);
        }
        scopy(opt, same(fs, "EXT3") ? " /CONVERT /FS:EXT3" : " /CONVERT", sizeof(opt));
        bt[0] = (char)('A' + d);        /* Startlaufwerk: Startcode mit  */
        bt[1] = 0;
        scat(bt, ":\\ATDOS.SYS", sizeof(bt));
        k = DosOpen(bt);
        if (!FAPI_FAILED(k)) {
            DosClose(k);
            bt[3] = 0;
            scat(bt, "DOS\\SYSTEM\\EXTBOOT.BIN", sizeof(bt));
            k = DosOpen(bt);
            if (FAPI_FAILED(k) && sys_prog(bt, "SYSTEM\\", "EXTBOOT.BIN")) {
                puts("EXTBOOT.BIN fehlt - das Laufwerk w\x84re danach nicht startf\x84hig.\r\n");
                DosExit(3);
            }
            if (!FAPI_FAILED(k))
                DosClose(k);
            scat(opt, " /BOOT:", sizeof(opt));
            scat(opt, bt, sizeof(opt));
        }
        need_ext();
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK ");
            putc((char)('A' + d));
            puts(": /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        cfg_ext();                      /* vorher: Startlaufwerk ist     */
        DosExit(run(path, d, opt) ? 3 : 0); /* danach bis zum Neustart weg */
    }
    if (same(fs, "HPFS")) {             /* FAT -> HPFS (6.6)             */
        if (DosQFSInfo(d, &fi) || (fi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
            puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
            DosExit(3);
        }
        if (same(fi.fsname, "HPFS")) {
            puts("Das Laufwerk ist bereits HPFS.\r\n");
            DosExit(3);
        }
        if (same(fi.fsname, "EXT"))
            via_fat(d);
        if (!same(fi.fsname, "FAT") && !same(fi.fsname, "FAT32")) {
            puts("Nur FAT- und FAT32-Laufwerke lassen sich nach HPFS umwandeln.\r\n");
            DosExit(3);
        }
        if (sys_prog(path, "SYSTEM\\", "UHPFS.EXE") || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
            puts("UHPFS.EXE oder CHKDSK.EXE fehlt.\r\n");
            DosExit(3);
        }
        need_hpfs();
        puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
        if ((need_lock(d), run(chk, d, "")) != 0) {
            puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK ");
            putc((char)('A' + d));
            puts(": /F ausf\x81hren.\r\n");
            DosExit(3);
        }
        /* lange Namen in EA DATA. SF liest UHPFS selbst (10.12.2026) */
        if (run(path, d, " /CONVERT"))
            DosExit(3);
        cfg_hpfs();
        DosExit(0);
    }
    if (!same(fs, "FAT32")) {
        puts("Umwandeln nach ");
        puts(fs);
        puts(" wird nicht unterst\x81tzt (FAT32, FAT16, HPFS, EXT2 oder EXT3).\r\n");
        DosExit(4);
    }
    if (DosQFSInfo(d, &fi) || (fi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
        puts("Ung\x81ltiges Laufwerk, Wechseldatentr\x84ger oder schreibgesch\x81tzt.\r\n");
        DosExit(3);
    }
    if (same(fi.fsname, "FAT32")) {
        puts("Das Laufwerk ist bereits FAT32.\r\n");
        DosExit(3);
    }
    if (!same(fi.fsname, "FAT")) {
        puts("Nur FAT16-Laufwerke lassen sich umwandeln.\r\n");
        DosExit(3);
    }
    if (grow)
        grow_prog();
    scopy(prog, "UFAT32.EXE", sizeof(prog));
    if (sys_prog(path, "SYSTEM\\", prog) || sys_prog(chk, "COMMAND\\", "CHKDSK.EXE")) {
        puts("UFAT32.EXE oder CHKDSK.EXE fehlt.\r\n");
        DosExit(3);
    }
    puts("Das Laufwerk wird gepr\x81" "ft ...\r\n");
    if ((need_lock(d), run(chk, d, "")) != 0) {
        puts("CHKDSK hat Fehler gefunden - zuerst CHKDSK ");
        putc((char)('A' + d));
        puts(": /F ausf\x81hren.\r\n");
        DosExit(3);
    }
    if (grow) {                         /* unter 34 MB nimmt UFAT32 es    */
        static unsigned char b[512];    /* nicht: erst als FAT16 wachsen  */
        unsigned h = DosOpenDrive(d, 0);
        unsigned long n = 0;
        if (!FAPI_FAILED(h)) {
            if (DosRead(h, b, 512) == 512 && (n = *(unsigned *)(b + 0x13)) == 0)
                n = *(unsigned long *)(b + 0x20);
            DosClose(h);
        }
        if (n && n < 69632UL && run(gpath, d, " /AUTO") > 1)
            DosExit(3);
    }
    {                                   /* /LFN:EA oder LONGNAMES=EA:     */
        static char ln[8];              /* lange Namen in EA DATA. SF      */
        int ea = lfn[0] ? lfn[0] == 'E' :   /* lassen, sonst nach VFAT    */
                 !FAPI_FAILED(DosGetEnv("LONGNAMES", ln, sizeof(ln))) &&
                 (ln[0] == 'E' || ln[0] == 'e');
        if (run(path, d, verb ? (ea ? " /CONVERT /V /EA" : " /CONVERT /V")
                              : (ea ? " /CONVERT /EA" : " /CONVERT")))
            DosExit(3);
        if (ea && lfn[0] &&             /* /LFN:EA: auch VFAT-Namen der   */
            run(path, d, " /LFN:EA"))   /* Quelle nach EA (oder Merker)   */
            DosExit(3);
        if (grow)
            DosExit(run(gpath, d, " /AUTO"));
    }
}
