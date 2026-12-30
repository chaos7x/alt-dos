/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - SETUP.EXE: das laufende System, von CD oder Festplatte
 * gestartet, auf einer (anderen) Festplatte einrichten, die dann allein startet
 *
 * Eine Partition ueber die ganze Platte, aktiv und mit Startcode im MBR, dann
 * FORMAT und SYS /A. Das Dateisystem waehlt man wie bei NT; Vorgabe FAT32 ab
 * 512 MB, sonst FAT. Wer es anders aufteilen will, nimmt FDISK und
 * FORMAT x: /S.
 *
 * Laeuft der Rechner gerade mit UEFI, kommt hinter HPFS, NTFS und ext eine kleine
 * EFI-Partition mit Lader und Kernel dazu: die Firmware liest nur FAT. Der Kernel
 * nimmt dann das Laufwerk daneben als C: (blk.c, boot_first).
 *
 * Alles kommt vom Startlaufwerk. ERRORLEVEL: 0 gut, 1 Fehler, 3 abgebrochen. */
#include "fapi32.h"
#include "util.h"
#include "partlib.h"

#define MINSEC  (8UL << 11)             /* 8 MB */
#define ESPSEC  (33UL << 11)            /* EFI-Partition: FAT16 */

enum { FAT = 1, FAT32, HPFS, NTFS, EXT2, EXT3, EXT4 };
static const char *const fsn[] = { "", "FAT", "FAT32", "HPFS", "NTFS", "EXT2", "EXT3", "EXT4" };
static unsigned want;                   /* eins davon */
static char efi;                        /* ihr Buchstabe */
static int esp;                         /* mit EFI-Partition dahinter */

static struct fapi_fsinfo fs;
static unsigned own;                    /* Nummer der Startplatte, ~0 = CD */
static unsigned char old[512];          /* ihr MBR vor der Aenderung */

static void __attribute__((noreturn)) stop(unsigned rc, const char *msg)
{
    puts(msg);
    DosExit(rc);
}

static void name(unsigned n)
{
    puts("Festplatte ");
    put_num(n + 1, 0, 0);
}

/* Laufwerke auf Platte n: nennen oder pruefen, ob dort etwas offen ist */
static unsigned drives(unsigned n, int test)
{
    unsigned d, h, k = 0;
    for (d = 2; d < 26; d++) {
        if (DosQFSInfo(d, &fs) || fs.disk != n + 1)
            continue;
        if (!test) {
            puts(k ? ", " : " ");
            putc((char)('A' + d));
            puts(": ");                 /* damit man seine Platte erkennt */
            puts(fs.fsname[0] ? fs.fsname : "nicht formatiert");
            k++;
            continue;
        }
        h = DosOpenDrive(d, DRV_OPEN_LOCK);
        if (FAPI_FAILED(h)) {
            putc((char)('A' + d));
            stop(1, ": wird gerade benutzt. Es wurde nichts ge\x84ndert.\n");
        }
        DosClose(h);
        k++;
    }
    return k;
}

/* Eine Zeile je Platte -> ist etwas darauf? */
static int show(unsigned n)
{
    unsigned i, k = 0;
    puts("  ");
    put_num(n + 1, 0, 0);
    if (open_disk(n, 0)) {
        puts("   nicht lesbar\n");
        return 1;
    }
    put_num(raw_secs >> 11, 10, 0);
    puts(" MB   ");
    puts(di.driver);
    puts("   ");
    for (i = 0; i < 4; i++)
        k += pt[i].type != 0;
    if (n == own)
        puts("Startplatte");
    else if (gpt)
        puts("belegt (GPT, z. B. von Windows oder Linux)");
    else if (k || nopart) {
        puts("belegt, Laufwerke:");
        if (!drives(n, 0))
            puts(" keine bekannten");
    } else
        puts("leer");
    puts("\n");
    close_disk();
    return k || gpt || nopart;
}

static void run(char *cmd)
{
    puts("\n> ");
    puts(cmd);
    puts("\n");
    if (DosExecPgm(cmd, EXEC_SYNC))
        stop(1, "Das Programm fehlt - die Festplatte ist noch nicht startf\x84hig.\n");
    if (DosQChildRC())
        stop(1, "\nEinrichten fehlgeschlagen - die Festplatte ist noch nicht startf\x84hig.\n");
}

/* Geht Dateisystem k auf einer Platte mit n Sektoren? Unter 4 MB RAM kann der
 * Kernel HPFS, NTFS und ext erst nach einem Neustart (fs_tidy in blk.c), ausser er
 * kommt von der CD */
static int fits(unsigned k, unsigned long n)
{
    unsigned long mb = n >> 11;
    struct fapi_meminfo m;
    if (k >= HPFS && own != ~0U && !DosMemInfo(&m) && m.total_kb32 < 2640)
        return 0;
    return k == FAT ? mb < 2048 : k == FAT32 ? mb >= 512 :
           k == HPFS ? mb < 32768 : k == EXT4 || mb < 131072;
}

static void ask_fs(unsigned long n)
{
    static const char *const about[] = { "",
        "bis 2 GB, auch f\x81r MS-DOS und Windows lesbar\n",
        "ab 512 MB, auch f\x81r Windows lesbar\n",
        "wie OS/2: lange Namen, schnell bei gro\xE1" "en Verzeichnissen\n",
        "wie Windows NT: lange Namen, \x81" "bersteht einen Stromausfall\n",
        "wie Linux\n",
        "wie Linux, mit Journal: \x81" "bersteht einen Stromausfall\n",
        "wie Linux heute, mit Journal und Pr\x81" "fsummen\n" };
    unsigned k, c;
    puts("\nWelches Dateisystem?\n");
    for (k = FAT; k <= EXT4; k++) {
        if (!fits(k, n))
            continue;
        if (!want)
            want = k;
        if (k == FAT32)
            want = k;
        puts("  ");
        putc((char)('0' + k));
        puts("  ");
        puts(fsn[k]);
        for (c = slen(fsn[k]); c < 7; c++)
            putc(' ');
        puts(about[k]);
    }
    puts("Nummer, EINGABETASTE = ");
    puts(fsn[want]);
    puts(", Esc = Ende? ");
    do {
        c = KbdCharIn() & 0xFF;
        if (c == 27 || !c)
            stop(3, "\n");
    } while (c != 13 && (c < '1' || c > '0' + EXT4 || !fits(c - '0', n)));
    if (c != 13)
        want = c - '0';
    puts(fsn[want]);
    puts("\n");
}

/* Lader und Kernel in die EFI-Partition von Platte n */
static void fill_esp(unsigned n)
{
    char fmt[] = "C:\\DOS\\FORMAT.EXE X: /Q /BACKUP /V:EFI /FS:FAT16";
    char to[] = "X:\\EFI\\BOOT\\BOOTX64.EFI", sys[] = "X:\\ATDOS.SYS";
    fmt[18] = to[0] = sys[0] = efi;
    run(fmt);
    to[6] = 0;
    DosMkDir(to);
    to[6] = '\\';
    to[11] = 0;
    DosMkDir(to);
    to[11] = '\\';
    if (copy_file("C:\\EFI\\BOOT\\BOOTX64.EFI", to) || copy_file("C:\\ATDOS.SYS", sys) ||
        DosBufReset(BUFR_ALL))
        stop(1, "Die EFI-Partition l\x84\xE1t sich nicht f\x81llen.\n");
    if (!open_disk(n, 2)) {
        pt[1].type = GT_EFI;
        n = write_mbr() ? ~0U : n;
        close_disk();
        if (n != ~0U && !DosRescanDisk(n))
            return;
    }
    stop(1, "Die Festplatte l\x84\xE1t sich nicht beschreiben.\n");
}

/* Neue Tabelle mit einer aktiven Partition -> ihr Buchstabe */
static char divide(unsigned n)
{
    unsigned long start, size;
    struct gpt g;
    unsigned i;
    int bad;

    if (open_disk(n, 2) || rw(0, 0))
        stop(1, "Die Festplatte l\x84\xE1t sich nicht beschreiben.\n");
    for (i = 0; i < 512; i++) {
        old[i] = sec[i];
        sec[i] = 0;
    }
    g = gp;
    /* leer neu lesen: dann gilt wieder die Geometrie des BIOS, und write_mbr
     * legt den Startcode mit an */
    bad = rw(0, 1) || load_disk();
    size = bad ? 0 : best_gap(0, &start);
    if (size) {
        if (esp) {
            size -= ESPSEC;
            pt[1].start = start + size;
            pt[1].size = ESPSEC;
            pt[1].type = 0x06;          /* bis sie gefuellt ist */
        }
        pt[0].start = start;
        pt[0].size = size;
        pt[0].boot = 0x80;
        /* auch fuer HPFS, NTFS und ext: FAT bekommt immer einen Buchstaben, was
         * dort auch stand, und FORMAT setzt den richtigen Typ */
        pt[0].type = fat_type(want == FAT ? FS_FAT : FS_FAT32, size, start + size);
        bad = write_mbr() || (g.state != GPT_NONE && gpt_kill(&g)) || DosBufReset(BUFR_ALL);
    }
    close_disk();
    if (!bad && size && !DosRescanDisk(n)) {
        disk = n;
        if (esp && !(efi = letter(start + size, ESPSEC)))
            stop(1, "Die EFI-Partition hat kein Laufwerk bekommen.\n");
        return letter(start, size);
    }
    /* zurueck; die Laufwerke darauf hat noch niemand angefasst */
    if (!open_disk(n, 2)) {
        for (i = 0; i < 512; i++)
            sec[i] = old[i];
        rw(0, 1);
    }
    stop(1, "Die Festplatte l\x84\xE1t sich nicht neu aufteilen, die alte Aufteilung gilt weiter.\n");
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    static struct fapi_sysinfo si;
    char fmt[] = "C:\\DOS\\FORMAT.EXE X: /Q /BACKUP /V:ATDOS7 /FS:EXT32";
    char sys[] = "C:\\DOS\\SYS.EXE C: X: /A";
    unsigned n, k, c, full = 0, can = 0, pick = 0, uefi;
    char d;

    DosGetArgs(args);
    if (*skip(args))
        stop(same(skip(args), "/?") ? 0 : 3,
             "Richtet AT-DOS von der CD oder der laufenden Festplatte aus auf einer\n"
             "(anderen) Festplatte ein, die danach allein startet.\n\n"
             "SETUP\n\nEs fragt nach der Festplatte. ALLES darauf wird gel\x94scht.\n");
    if (DosQFSInfo(2, &fs))
        stop(1, "Kein Startlaufwerk.\n");
    own = fs.disk - 1U;
    n = count_disks();
    puts("AT-DOS " ATDOS_VER " einrichten\n\nFestplatten:\n");
    for (k = 0; k < n && k < 9; k++) {
        if (show(k))
            full |= 1U << k;
        if (k != own) {
            can |= 1U << k;
            pick = k;
        }
    }
    if (!can)
        stop(1, own == ~0U ? "  keine gefunden\n\nSETUP braucht eine Festplatte an IDE, SATA (AHCI) oder VirtIO.\n"
             : "\nSETUP braucht eine zweite Festplatte, auf die es AT-DOS einrichten kann.\n");
    if (can & (can - 1)) {              /* mehr als eine */
        puts("\nAuf welche Festplatte (Nummer, Esc = Ende)? ");
        do {
            c = KbdCharIn() & 0xFF;
            if (c == 27 || !c)
                stop(3, "\n");
        } while (c < '1' || c > '9' || !(can >> (c - '1') & 1));
        pick = c - '1';
        putc((char)c);
        puts("\n");
    }
    DosDiskInfo(pick, &di);
    if (di.sectors < MINSEC)
        stop(1, "\nDie Festplatte ist zu klein (mindestens 8 MB).\n");
    uefi = !DosSysInfo(&si) && same(si.bios_name, "UEFI");
    if (di.bsize > 512 && !uefi)
        stop(1, "\nVon dieser Festplatte kann der Rechner nur mit UEFI starten. FDISK und FORMAT\n"
                "richten sie f\x81r Daten ein.\n");
    puts("\n");
    if (full >> pick & 1) {
        puts("ACHTUNG: ALLE DATEN AUF ");
        name(pick);
        puts(" GEHEN VERLOREN, auch die anderer Systeme!\n");
    } else {
        name(pick);
        puts(" wird ganz f\x81r AT-DOS benutzt.\n");
    }
    ask_fs(di.sectors);
    esp = want >= HPFS && uefi;
    if (di.bsize > 512 && want == HPFS)
        stop(1, "HPFS geht nur auf Platten mit Sektoren zu 512 Byte.\n");
    puts("\nFortfahren (J/N)? ");
    if (!ask_yn())
        stop(3, "Es wurde nichts ge\x84ndert.\n");
    drives(pick, 1);
    d = divide(pick);
    if (!d)
        stop(1, "Die neue Partition hat kein Laufwerk bekommen.\n");
    name(pick);
    puts(" ist aufgeteilt, die neue Partition ist Laufwerk ");
    putc(d);
    puts(":\n");
    fmt[18] = sys[18] = d;
    scopy(fmt + sizeof fmt - 6, fsn[want], 6);
    if (esp)
        fill_esp(pick);
    run(fmt);
    run(sys);
    if (DosBufReset(BUFR_ALL))
        stop(1, "Fehler beim Schreiben.\n");
    puts("\nFertig. ");
    name(pick);
    puts(own == ~0U ? " startet jetzt allein, die CD kann heraus.\n"
         : " startet jetzt allein. Welche Platte der Rechner nimmt,\n"
           "bestimmt das BIOS: dort die Reihenfolge \x84ndern oder die alte Platte abklemmen.\n");
    puts("\nJetzt neu starten (J/N)? ");
    if (ask_yn())
        DosShutdown(1);
}
