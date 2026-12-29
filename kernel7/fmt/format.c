/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - FORMAT.EXE: Datentraeger formatieren, wie in der 6.x
 *
 *   FORMAT Laufwerk: [/V[:Bezeichnung]] [/Q] [/S] [/FS:Dateisystem]
 *
 * FAT legt mkfat.c an, HPFS und ext2/ext3 die Quellen der 6.x (chk/uhpfs.c,
 * chk/uext.c). Disketten muessen Spuren haben (sind heute immer
 * vorformatiert), die legt es nicht an. ERRORLEVEL: 0 gut, 3 abgebrochen oder
 * Fehler, 4 falscher Aufruf. */
#include "mkfat.h"
#include "fapi32.h"
#include "chk.h"
#include "../../apps/util.h"

uint8_t fmt_buf[FMT_BUF * 512];
static char args[FAPI_ARGLEN], cs[FAPI_PATHLEN];
static struct fmt f;
static unsigned hd, drive = 26;
enum { HPFS = 100, EXT2, EXT3 };          /* statt der Bits von FAT */

/* --- fuer mkfat.c --- */

int fmt_read(uint32_t sec, uint32_t n, void *buf)
{
    unsigned long at = sec;
    return DosSeek(hd, &at) || at != sec || DosRead(hd, buf, n * 512) != n * 512;
}
int fmt_write(uint32_t sec, uint32_t n, const void *buf)
{
    unsigned long at = sec;
    return DosSeek(hd, &at) || at != sec || DosWrite(hd, buf, n * 512) != n * 512;
}
int  fmt_sync(void) { return DosBufReset(BUFR_ALL) != 0; }
void fmt_progress(unsigned p)
{
    putc('\r');
    put_num(p, 3, 0);
    puts(" Prozent gepr\x81" "ft");
    if (p == 100)
        puts("\n");
}

/* --- fuer uhpfs.c und uext.c --- */
void chk_out(const char *s) { puts(s); }

/* --- Programm --- */

static void __attribute__((noreturn)) stop(unsigned rc, const char *msg)
{
    puts(msg);
    DosExit(rc);
}

static void letter(const char *a, const char *b)
{
    puts(a);
    putc((char)('A' + drive));
    puts(b);
}

/* gross und nur, was in eine Bezeichnung darf; 0 = gut. ext: 16 Zeichen, wie
 * getippt */
static int clean(char *s, int ext)
{
    const char *p;
    unsigned i;
    for (i = 0; s[i]; i++) {
        for (p = "*?/\\|.,;:+=<>[]\""; *p; p++)
            if (s[i] == *p)
                return -1;
        if ((uint8_t)s[i] < ' ' || i >= (ext ? 16U : 11U))
            return -1;
        if (!ext)
            s[i] = up(s[i]);
    }
    return 0;
}

static void help(void)
{
    puts("Formatiert einen Datentr\x84ger.\n\n"
         "FORMAT Laufwerk: [/V[:Bezeichnung]] [/Q] [/S] [/FS:Dateisystem]\n\n"
         "  /V   Datentr\x84gerbezeichnung\n"
         "  /Q   Schnellformatierung, ohne die Oberfl\x84" "che zu pr\x81" "fen\n"
         "  /S   Systemdateien \x81" "bertragen (SYS)\n"
         "  /FS  FAT, FAT12, FAT16, FAT32, HPFS, EXT2 oder EXT3\n"
         "       (Vorgabe nach Partitionstyp und Gr\x94\xE1" "e)\n");
    DosExit(0);
}

static void bytes(uint32_t clusters, const char *text)
{
    /* Zahlen von apps/util.c haben 32 Bit: ab 4 GB in KB */
    uint32_t kb = (clusters * (uint64_t)f.spc) >> 1;
    if (kb >> 22) {
        put_num(kb, 14, 1);
        puts(" KB");
    } else {
        put_num(clusters * f.spc * 512, 14, 1);
        puts(" Byte");
    }
    puts(text);
}

static void result(void)
{
    puts("Formatierung abgeschlossen (FAT");
    put_num(f.bits, 0, 0);
    puts(").\n\n");
    bytes(f.nclus, " Speicherplatz insgesamt\n");
    if (f.bad)
        bytes(f.bad, " in fehlerhaften Sektoren\n");
    bytes(f.nclus - f.bad - (f.bits == 32), " verf\x81gbar\n\n");
    put_num(f.spc * 512, 14, 1);
    puts(" Byte in jeder Zuordnungseinheit\n");
}

static void ask_label(void)
{
    static char in[40];
    struct fapi_label l;
    unsigned n;
    for (;;) {
        puts("\nDatentr\x84gerbezeichnung (11 Zeichen, EINGABETASTE f\x81r keine)? ");
        n = DosRead(STDIN, in, sizeof in - 1);
        in[FAPI_FAILED(n) ? 0 : n] = 0;
        for (n = 0; in[n] && in[n] != '\r' && in[n] != '\n'; n++)
            ;
        in[n] = 0;
        if (!n)
            return;
        if (!clean(in, 0) && !DosLabel(drive, &l, in))
            return;
        puts("Ung\x81ltige Zeichen in der Bezeichnung (h\x94" "chstens 11).\n");
    }
}

static void sure(void)
{
    letter(f.floppy ? "ACHTUNG: ALLE DATEN AUF DER DISKETTE IN LAUFWERK " :
           "ACHTUNG: ALLE DATEN AUF DEM LAUFWERK ", ": GEHEN VERLOREN!\n");
    puts("Formatierung durchf\x81hren (J/N)? ");
    if (!ask_yn())
        DosExit(3);
}

static void system(void)
{
    char c = cs[1] == ':' ? cs[0] : 'C';
    scopy(cs, "C:\\DOS\\SYS.EXE X:", sizeof cs);
    cs[0] = c;
    cs[15] = (char)('A' + drive);
    puts("\n");
    if (DosExecPgm(cs, EXEC_SYNC))
        stop(3, "SYS.EXE fehlt - System nicht \x81" "bertragen.\n");
    if (DosQChildRC())
        DosExit(3);
}

void main(void)
{
    static struct fapi_fsinfo fi;
    static const char *const fs[] = { "FAT", "FAT12", "FAT16", "FAT32", "HPFS", "EXT2", "EXT3" };
    static const uint8_t bits[] = { 0, 12, 16, 32, HPFS, EXT2, EXT3 };
    unsigned heads = 255, spt = 63, k, bk = 0, sys = 0, lab = 0, given = 0, want = 0;
    unsigned short t[2];
    const char *e;
    char *a, w[40], label[40] = "";

    DosGetArgs(args);
    for (a = args; *(a = word(skip(a), w, sizeof w), w);) {
        if (up(w[0]) >= 'A' && up(w[0]) <= 'Z' && w[1] == ':' && !w[2] && drive == 26)
            drive = (unsigned)(up(w[0]) - 'A');
        else if (same(w, "/?"))
            help();
        else if (same(w, "/Q"))
            f.quick = 1;
        else if (same(w, "/S"))
            sys = 1;
        else if (same(w, "/BACKUP"))    /* ohne Rueckfragen */
            bk = 1;
        else if (w[0] == '/' && up(w[1]) == 'V' && (!w[2] || w[2] == ':')) {
            if (w[2] && w[3]) {
                scopy(label, w + 3, sizeof label);
            }
            lab = w[2] != 0;
        } else if (w[0] == '/' && up(w[1]) == 'F' && up(w[2]) == 'S' && w[3] == ':') {
            for (k = 0; k < 7 && !same(w + 4, fs[k]); k++)
                ;
            if (k == 7)
                stop(3, "FORMAT kennt FAT, FAT12, FAT16, FAT32, HPFS, EXT2 und EXT3.\n");
            want = bits[k];
            given = 1;
        } else {
            puts("Ung\x81ltiger Parameter - ");
            puts(w);
            stop(4, "\n");
        }
    }
    if (drive == 26)
        stop(4, "Laufwerksangabe fehlt.\n");
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof cs)) && cs[1] == ':' &&
        (unsigned)(up(cs[0]) - 'A') == drive)
        stop(3, "Das Startlaufwerk kann nicht formatiert werden.\n");
    if (DosQFSInfo(drive, &fi))
        stop(3, "Ung\x81ltiges Laufwerk.\n");
    if (fi.flags & FSI_NOMEDIA)
        stop(3, "Laufwerk nicht bereit - kein Datentr\x84ger eingelegt.\n");
    f.floppy = (fi.flags & FSI_REMOVABLE) != 0;
    if (f.floppy && sys)
        stop(3, "Startdisketten legt die 7.x noch nicht an.\n");
    if (fi.flags & FSI_READONLY)
        stop(3, "Der Datentr\x84ger ist schreibgesch\x81tzt.\n");
    DosQGeometry(drive, &heads, &spt);
    f.sectors = fi.sectors;
    f.hidden = fi.hidden;
    f.heads = (uint16_t)heads;
    f.spt = (uint16_t)spt;
    if (!given && same(fi.fsname, "RAW"))       /* mit FDISK angelegt */
        want = fi.ptype == 0x83 ? EXT2 :
               fi.ptype == 0x07 && !(fi.flags & FSI_GPT) ? HPFS : 0;
    if (clean(label, want > HPFS))
        stop(4, want > HPFS ? "Ung\x81ltige Zeichen in der Bezeichnung (h\x94" "chstens 16).\n" :
             "Ung\x81ltige Zeichen in der Bezeichnung (h\x94" "chstens 11).\n");
    if (want >= HPFS) {
        if (!bk)
            sure();
        if (want == HPFS ? fmt_hpfs(drive, f.quick, label, !lab && !bk) :
            fmt_ext(drive, want == EXT3, f.quick, label, !lab && !bk))
            DosExit(3);
        /* mit C: allein auf einer Platte oder unter 4 MB hat der Start den Teil
         * des Kernels dafuer weggeworfen (fs.c); beim naechsten bleibt er */
        if (DosQFSInfo(drive, &fi) || same(fi.fsname, "RAW")) {
            puts("Das Laufwerk ist nach dem n\x84" "chsten Neustart benutzbar.\n");
            if (sys)
                stop(3, "Danach SYS aufrufen, um das System zu \x81" "bertragen.\n");
        } else if (sys)
            system();
        return;
    }
    scopy(f.label, label, sizeof f.label);
    f.bits = (uint8_t)want;
    if (!given && (fi.ptype == 0x0B || fi.ptype == 0x0C || same(fi.fsname, "FAT32")))
        f.bits = 32;
    else if (!given && fi.ptype == 1)
        f.bits = 12;
    e = fmt_plan(&f);
    if (e && !given && f.bits) {        /* passt nicht zur Groesse */
        f.bits = 0;
        e = fmt_plan(&f);
    }
    if (e)
        stop(3, e);

    if (!bk)
        sure();
    hd = DosOpenDrive(drive, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd))
        stop(3, hd == FAPI_ERR_WP ? "Der Datentr\x84ger ist schreibgesch\x81tzt.\n" :
             "Das Laufwerk kann nicht gesperrt werden (Dateien ge\x94" "ffnet?).\n");
    puts(f.quick ? "Schnellformatierung " : "Formatierung ");
    put_num(f.sectors >> (f.floppy ? 1 : 11), 0, 0);
    puts(f.floppy ? " KB ...\n" : " MB ...\n");
    DosGetDateTime(t);
    f.stamp = (uint32_t)t[0] << 16 | t[1];
    /* Uhrzeit in Sekunden und Takte seit dem Start: auch zwei Laufwerke in
     * derselben Sekunde bekommen verschiedene. Danach findet der Kernel das
     * Startlaufwerk. */
    f.serial = (f.stamp ^ DosQTicks() * 0x9E3779B1UL) | 1;
    e = fmt_fat(&f);
    DosClose(hd);
    if (e)
        stop(3, e);
    result();
    if (!lab && !bk)
        ask_label();
    DosQFSInfo(drive, &fi);             /* haengt es wieder ein */
    if (sys)
        system();
}
