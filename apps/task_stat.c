/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * STAT.EXE - Angaben zu Dateien und Laufwerken, Bedienung wie stat von
 * Linux:
 *   STAT [-c Format] Datei...       STAT -f Laufwerk:...
 */
#include "fapi.h"
#include "util.h"
#define PROG "STAT"
#include "targ.h"
#include "arcutil.h"

static char *fmt;
static char fbuf[FAPI_PATHLEN], full[FAPI_PATHLEN], dir[FAPI_PATHLEN], pat[FAPI_PATHLEN];
static struct fapi_dirent e;
static int rc;

static void usage(void)
{
    puts("Zeigt Angaben zu Dateien oder Laufwerken (wie stat von Linux).\r\n\r\n"
         "STAT [-c Format] Datei...        STAT -f Laufwerk: ...\r\n\r\n"
         "  -c  nur das Gew\x81nschte: %n Name, %s Gr\x94\xE1" "e in Bytes, %A Attribute,\r\n"
         "      %F Art, %y ge\x84ndert, %Y dasselbe in Sekunden seit 1970, %% Prozent\r\n"
         "  -f  Dateisystem, Gr\x94\xE1" "e und freier Platz des Laufwerks\r\n\r\n"
         "Beispiel: STAT -c \"%s %n\" *.TXT      (in Stapeldateien %% statt %)\r\n");
}

static void two(unsigned v)
{
    putc((char)('0' + v / 10));
    putc((char)('0' + v % 10));
}

static void when(void)
{
    if (!e.date) {
        putc('-');
        return;
    }
    put_num(1980 + (e.date >> 9), 0, 0);
    putc('-');
    two((e.date >> 5) & 15);
    putc('-');
    two(e.date & 31);
    putc(' ');
    two(e.time >> 11);
    putc(':');
    two((e.time >> 5) & 63);
    putc(':');
    two((e.time & 31) << 1);
}

static void attrs(void)
{
    putc((char)(e.attr & 0x10 ? 'D' : '-'));
    putc((char)(e.attr & 0x20 ? 'A' : '-'));
    putc((char)(e.attr & 0x04 ? 'S' : '-'));
    putc((char)(e.attr & 0x02 ? 'H' : '-'));
    putc((char)(e.attr & 0x01 ? 'R' : '-'));
}

static const char *kind(void)
{
    return e.attr & DIRA_LINK ? "symbolischer Link" : e.attr & 0x10 ? "Verzeichnis" :
           e.size ? "Datei" : "leere Datei";
}

static void show(void)
{
    char *p;
    if (fmt) {
        for (p = fmt; *p; p++) {
            if (*p != '%' || !p[1]) {
                putc(*p);
                continue;
            }
            switch (*++p) {
            case 'n': puts(full); break;
            case 's': put_num(e.size, 0, 0); break;
            case 'A': attrs(); break;
            case 'F': puts(kind()); break;
            case 'y': when(); break;
            case 'Y': put_num(fat2unix(e.date, e.time), 0, 0); break;
            case '%': putc('%'); break;
            default: putc('%'); putc(*p);
            }
        }
        puts("\r\n");
        return;
    }
    puts("     Datei: ");
    puts(full);
    if ((e.attr & DIRA_LINK) && !FAPI_FAILED(DosReadLink(full, pat))) {
        puts(" -> ");
        puts(pat);
    }
    puts("\r\n     Gr\x94\xE1" "e: ");
    put_num(e.size, 0, 1);
    puts(" Bytes, ");
    puts(kind());
    puts("\r\n Attribute: ");
    attrs();
    puts("\r\n  Ge\x84ndert: ");
    when();
    puts("\r\n");
}

static void file(const char *name)
{
    static struct fapi_dirent d;        /* match() unten braucht pat     */
    unsigned n, any = 0;
    char *b;

    scopy(full, name, sizeof(full));
    b = base_name(full);
    if (!*b || (b[0] == '.' && (!b[1] || (b[1] == '.' && !b[2])))) {
        abs_path(name, dir);            /* C:\ . ..                      */
        if (slen(dir) <= 3) {
            fail("das Stammverzeichnis hat keinen Eintrag: ", name);
            rc = 1;
            return;
        }
    } else
        abs_path(name, dir);
    b = base_name(dir);
    if (!*b && slen(dir) > 3) {
        dir[slen(dir) - 1] = 0;
        b = base_name(dir);
    }
    scopy(pat, b, sizeof(pat));
    *b = 0;
    if (slen(dir) > 3)
        dir[slen(dir) - 1] = 0;
    for (n = 0; DosFindEntry(&d, n, dir) != FAPI_ERROR; n++) {
        if ((d.attr & 8) || !match(d.name, pat))
            continue;
        if (d.name[0] == '.' && (!d.name[1] || d.name[1] == '.'))
            continue;
        any = 1;
        scopy(e.name, d.name, sizeof(e.name));
        e.attr = d.attr;
        e.size = d.size;
        e.date = d.date;
        e.time = d.time;
        join(full, dir, d.name, sizeof(full));
        show();
        if (!has_wild(name))
            break;
        b = base_name(full);            /* pat kann readlink ueberschreiben */
        scopy(pat, base_name((char *)name), sizeof(pat));
    }
    if (!any) {
        fail("Datei nicht gefunden: ", name);
        rc = 1;
    }
}

static void drive(const char *name)
{
    static struct fapi_fsinfo fi;
    static struct fapi_label lb;
    static unsigned long fr[2];
    unsigned d;
    unsigned long kb;

    abs_path(name, full);
    d = (unsigned)(up(full[0]) - 'A');
    if (d > 25 || FAPI_FAILED(DosQFSInfo(d, &fi)) || (fi.flags & FSI_NOMEDIA)) {
        fail("Laufwerk nicht bereit: ", name);
        rc = 1;
        return;
    }
    puts("  Laufwerk: ");
    putc((char)('A' + d));
    puts(":");
    lb.label[0] = 0;
    lb.serial = 0;
    if (!FAPI_FAILED(DosLabel(d, &lb, 0)) && lb.label[0]) {
        putc(' ');
        puts(lb.label);
    }
    puts("\r\nDateisystem: ");
    puts(fi.fsname);
    if (fi.flags & FSI_REMOTE)
        puts(", Netzlaufwerk");
    if (fi.flags & FSI_READONLY)
        puts(", nur lesen");
    if (fi.flags & FSI_REMOVABLE)
        puts(", Wechselmedium");
    kb = fi.bsize == 2048 ? fi.sectors << 1 : fi.bsize == 4096 ? fi.sectors << 2 : fi.sectors >> 1;
    puts("\r\n     Gr\x94\xE1" "e: ");
    put_num(kb, 0, 1);
    puts(" KB in Sektoren zu ");
    put_num(fi.bsize, 0, 0);
    puts(" Bytes\r\n");
    if (!FAPI_FAILED(DosFreeSpaceKB(d, fr))) {
        puts("      Frei: ");
        put_num(fr[1], 0, 1);
        puts(" KB\r\n");
    }
}

void main(void)
{
    char o;
    unsigned i;
    int o_f = 0;

    ta_open();
    while ((o = opt_next("c:f")) != 0)
        if (o == 'f')
            o_f = 1;
        else {
            scopy(fbuf, opt_arg, sizeof(fbuf));
            fmt = fbuf;
        }
    if (!nops) {
        usage();
        DosExit(2);
    }
    for (i = 0; i < nops; i++)
        if (o_f)
            drive(op(i));
        else
            file(op(i));
    DosExit(rc);
}
