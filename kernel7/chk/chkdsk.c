/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - CHKDSK.EXE: Datentraeger pruefen, wie in der 6.x
 *
 *   CHKDSK [Laufwerk:] [/F] [/V]
 *
 * /F braucht das Laufwerk fuer sich. Geht das nicht (auf C: laeuft immer
 * etwas), traegt CHKDSK es auf Wunsch in C:\AUTOCHK.LST ein, und AUTOCHK.EXE
 * prueft es beim naechsten Start. ERRORLEVEL: siehe chk_fat. */
#include "chk.h"
#include "fapi32.h"

static char args[FAPI_ARGLEN];
static unsigned hd;
static int autom;

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* --- fuer den Pruefkern --- */

int chk_read(uint32_t sec, uint32_t n, void *buf)
{
    unsigned long at = sec;
    return DosSeek(hd, &at) || at != sec || DosRead(hd, buf, n * 512) != n * 512;
}
int chk_write(uint32_t sec, const void *buf)
{
    unsigned long at = sec;
    return DosSeek(hd, &at) || at != sec || DosWrite(hd, buf, 512) != 512;
}
int  chk_sync(void) { return DosBufReset(BUFR_ALL) != 0; }
void chk_out(const char *s) { puts(s); }
void *chk_mem(uint32_t n)
{
    unsigned a = DosAllocMem(n);
    return FAPI_FAILED(a) ? 0 : (void *)a;
}
void chk_free(void *p)
{
    if (p)
        DosFreeMem((unsigned)p);
}
int chk_yes(void)
{
    char c = autom ? 'J' : 0;
    while (c != 'J' && c != 'Y' && c != 'N')
        c = up((char)KbdCharIn());
    puts(c == 'N' ? "N\n" : "J\n");
    return c != 'N';
}

/* --- Programm --- */

static void schedule(char drive)
{
    char l[] = "C: /F\r\n";
    unsigned h = DosAppend("C:\\AUTOCHK.LST"), n = 0;
    l[0] = drive;
    if (!FAPI_FAILED(h)) {
        n = DosWrite(h, l, sizeof l - 1);
        DosClose(h);
    }
    puts(n == sizeof l - 1 ?
         "Das Laufwerk wird beim n\x84" "chsten Neustart gepr\x81" "ft.\n" :
         "AUTOCHK.LST kann nicht geschrieben werden.\n");
}

static void __attribute__((noreturn)) stop(const char *msg)
{
    puts(msg);
    DosExit(3);
}

static void open_drive(unsigned d, int fix)
{
    hd = DosOpenDrive(d, DRV_OPEN_LBA | (fix ? DRV_OPEN_LOCK : DRV_OPEN_READ));
    if (!FAPI_FAILED(hd))
        return;
    if (hd == FAPI_ERR_NODRIVE)
        stop("Ung\x81ltiges Laufwerk.\n");
    if (hd == FAPI_ERR_WP)
        stop("Der Datentr\x84ger ist schreibgesch\x81tzt.\n");
    if (hd != FAPI_ERR_INUSE)
        stop("Laufwerk kann nicht ge\x94" "ffnet werden.\n");
    if (autom || !fix)
        stop("Das Laufwerk ist gesperrt oder in Benutzung - keine Pr\x81" "fung.\n");
    puts("Das Laufwerk kann nicht gesperrt werden, weil Dateien darauf\n"
         "ge\x94" "ffnet sind. Soll es beim n\x84" "chsten Neustart gepr\x81" "ft werden (J/N)? ");
    if (chk_yes())
        schedule((char)('A' + d));
    DosExit(3);
}

void main(void)
{
    static struct fapi_fsinfo fi;
    static struct fapi_meminfo mi;
    struct chk c = { 0 };
    unsigned d = DosQCurDisk();
    unsigned long at = 0xFFFFFFFFUL;
    unsigned short t[2];
    char *a = args;
    int r;

    DosGetArgs(args);
    for (;;) {
        while (*a == ' ')
            a++;
        if (!*a)
            break;
        if (a[1] == ':' && up(*a) >= 'A' && up(*a) <= 'Z')
            d = (unsigned)(up(*a) - 'A');
        else if (*a == '/' && up(a[1]) == 'F')
            c.fix = 1;
        else if (*a == '/' && up(a[1]) == 'V')
            c.verbose = 1;
        else if (*a == '/' && up(a[1]) == 'A')
            autom = 1;                  /* /AUTO: nie fragen */
        else if (*a == '/' && up(a[1]) == 'R')
            stop("CHKDSK /R (fehlerhafte Sektoren suchen) gibt es in der 7.x noch nicht.\n");
        else if (*a == '/' && a[1] == '?') {
            puts("Pr\x81" "ft einen Datentr\x84ger und zeigt einen Statusbericht an.\n\n"
                 "CHKDSK [Laufwerk:] [/F] [/V]\n\n"
                 "  /F  Fehler auf dem Datentr\x84ger beheben\n"
                 "  /V  jede Datei mit Pfad anzeigen\n");
            return;
        } else
            stop("Ung\x81ltiger Parameter. Hilfe: CHKDSK /?\n");
        while (*a && *a != ' ')
            a++;
    }
    r = !DosQFSInfo(d, &fi);
    open_drive(d, c.fix);
    if (r) {
        puts("Der Typ des Dateisystems ist ");  /* wie Windows NT/95 */
        puts(fi.fsname);
        puts(".\n");
        if (fi.fsname[0] && fi.fsname[0] != 'F') {
            DosClose(hd);
            puts("CHKDSK pr\x81" "ft in dieser Fassung nur FAT und FAT32.\n");
            if (fi.flags & FSI_DIRTY)
                puts("Das Laufwerk wurde nicht sauber abgemeldet und wird deshalb nur gelesen.\n");
            puts(fi.fsname[0] == 'H' ? "HPFS pr\x81" "fen AT-DOS 5.x und 6.x (CHKDSK /F).\n" :
                 fi.fsname[1] == 'X' && fi.fsname[2] == 'T' ?
                 "ext2, ext3 und ext4 pr\x81" "ft Linux (e2fsck), ext2 und ext3 auch AT-DOS 6.x.\n" :
                 "exFAT pr\x81" "fen Windows und Linux.\n");
            DosExit(3);
        }
    }
    DosSeek(hd, &at);                   /* bleibt am Ende stehen */
    c.sectors = at;
    c.drive = (char)('A' + d);
    DosGetDateTime(t);
    c.stamp = (uint32_t)t[0] << 16 | t[1];
    r = chk_fat(&c);
    DosClose(hd);
    if (!DosMemInfo(&mi)) {
        puts("\n");
        chk_num((uint64_t)mi.total_kb32 << 10, " Byte Arbeitsspeicher insgesamt\n");
        chk_num((uint64_t)mi.free_kb32 << 10, " Byte Arbeitsspeicher frei\n");
    }
    DosExit((unsigned)r);
}
