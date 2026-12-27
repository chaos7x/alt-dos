/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * FILE.EXE - Art von Dateien am Inhalt erkennen, wie file von Linux:
 *   FILE [-b] [-f Liste] Datei...
 * Eigene kleine Tabelle (bekannte Kennungen am Anfang, kein libmagic);
 * Programme, Bilder, Klaenge und Abbilder werden etwas genauer angesehen.
 */
#include "fapi.h"
#include "util.h"
#define PROG "FILE"
#define TA_FILES
#include "targ.h"
#include "txtkind.h"

static unsigned char b[4096], x[512];
static unsigned n, h;
static unsigned long size;
static int o_b, rc;

static void usage(void)
{
    puts("Erkennt die Art von Dateien an ihrem Inhalt (wie file von Linux).\r\n\r\n"
         "FILE [-b] [-f Liste] Datei...\r\n\r\n"
         "  -b  ohne den Dateinamen davor\r\n"
         "  -f  Namen aus dieser Datei nehmen (je Zeile einer, - = Standardeingabe)\r\n\r\n"
         "Beispiel: FILE *.*\r\n");
}

static unsigned w16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned b16(const unsigned char *p) { return p[1] | (unsigned)p[0] << 8; }
static unsigned long w32(const unsigned char *p) { return w16(p) | (unsigned long)w16(p + 2) << 16; }
static unsigned long b32(const unsigned char *p) { return b16(p + 2) | (unsigned long)b16(p) << 16; }

static unsigned at(unsigned long pos, unsigned k)   /* k Bytes ab pos nach x */
{
    unsigned r;
    for (r = 0; r < sizeof(x); r++)
        x[r] = 0;
    if (pos >= size || DosSeek(h, &pos))
        return 0;
    r = DosRead(h, x, k);
    return FAPI_FAILED(r) ? 0 : r;
}

static int eq(const unsigned char *p, const char *s, unsigned k)
{
    while (k--)
        if (*p++ != (unsigned char)*s++)
            return 0;
    return 1;
}

static int same_n(const unsigned char *p, const char *s)   /* s gross     */
{
    while (*s)
        if (up((char)*p++) != *s++)
            return 0;
    return 1;
}

static void dim(unsigned long a, unsigned long c)       /* ", 640 x 480" */
{
    puts(", ");
    put_num(a, 0, 0);
    puts(" x ");
    put_num(c, 0, 0);
}

static void bits(unsigned v)
{
    puts(", ");
    put_num(v, 0, 0);
    puts(" Bit");
}

static void ztext(const unsigned char *p, unsigned max)   /* druckbarer Name */
{
    while (max-- && *p >= 32)
        putc((char)*p++);
}

/* Kennung an fester Stelle -> Text; off < 4096 */
struct sig { unsigned short off; unsigned char len; const char *m; const char *t; };
static const struct sig sigs[] = {
    { 0, 6, "\xFD" "7zXZ\0", "XZ-gepackt" },
    { 0, 3, "\x1F\x8B\x08", "gzip-gepackt" },
    { 0, 3, "BZh", "bzip2-gepackt" },
    { 0, 2, "\x1F\x9D", "compress-gepackt (.Z)" },
    { 0, 4, "\x28\xB5\x2F\xFD", "Zstandard-gepackt" },
    { 0, 6, "7z\xBC\xAF\x27\x1C", "7-Zip-Archiv" },
    { 0, 4, "PK\5\6", "ZIP-Archiv, leer" },
    { 0, 4, "Rar!", "RAR-Archiv" },
    { 0, 2, "\x60\xEA", "ARJ-Archiv" },
    { 20, 4, "\xDC\xA7\xC4\xFD", "ZOO-Archiv" },
    { 0, 4, "MSCF", "Microsoft-Cabinet-Archiv" },
    { 0, 8, "SZDD\x88\xF0\x27\x33", "mit COMPRESS gepackt (EXPAND entpackt)" },
    { 0, 4, "KWAJ", "mit COMPRESS gepackt (KWAJ)" },
    { 0, 8, "!<arch>\n", "Bibliothek (ar)" },
    { 0, 5, "%PDF-", "PDF-Dokument" },
    { 0, 4, "%!PS", "PostScript-Dokument" },
    { 0, 4, "\xC5\xD0\xD3\xC6", "EPS-Bild mit Vorschau" },
    { 0, 5, "{\\rtf", "RTF-Dokument" },
    { 0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", "OLE-2-Dokument (Office)" },
    { 0, 4, "\xDB\xA5-\0", "Word-2-Dokument" },
    { 0, 4, "\x31\xBE\0\0", "Write-Dokument" },
    { 0, 4, "\x32\xBE\0\0", "Write-Dokument mit OLE" },
    { 0, 4, "\xFFWPC", "WordPerfect-Datei" },
    { 0, 4, "\x3F\x5F\x03\0", "Windows-Hilfedatei" },
    { 0, 4, "PMCC", "Programmgruppe von Windows 3.x" },
    { 0, 4, "REGE", "Registrierungsdatei" },
    { 0, 4, "\xD7\xCD\xC6\x9A", "Windows-Metadatei (platzierbar)" },
    { 0, 4, "\1\0\x09\0", "Windows-Metadatei" },
    { 40, 4, " EMF", "erweiterte Metadatei (EMF)" },
    { 0, 4, "II*\0", "TIFF-Bild, Intel-Reihenfolge" },
    { 0, 4, "MM\0*", "TIFF-Bild, Motorola-Reihenfolge" },
    { 0, 6, "\0\0\2\0\1\0", "Mauszeiger" },
    { 0, 4, "\0\1\0\0", "TrueType-Schrift" },
    { 0, 4, "ttcf", "TrueType-Schriftensammlung" },
    { 0, 4, "OTTO", "OpenType-Schrift" },
    { 0, 4, ".snd", "Klang (Sun/NeXT)" },
    { 0, 19, "Creative Voice File", "Klang (Creative VOC)" },
    { 0, 3, "ID3", "MP3-Klang mit ID3-Angaben" },
    { 0, 4, "OggS", "Ogg-Datei" },
    { 0, 4, "fLaC", "FLAC-Klang" },
    { 1080, 4, "M.K.", "Musikmodul (MOD)" },
    { 44, 4, "SCRM", "Musikmodul (S3M)" },
    { 0, 17, "Extended Module: ", "Musikmodul (XM)" },
    { 0, 4, "\0\0\1\xBA", "MPEG-Film" },
    { 0, 4, "\0\0\1\xB3", "MPEG-Video" },
    { 4, 4, "moov", "QuickTime-Film" },
    { 4, 4, "ftyp", "MP4/QuickTime-Datei" },
    { 0, 2, "\xAF\x11", "FLI-Animation" },
    { 4, 2, "\x11\xAF", "FLI-Animation" },
    { 4, 2, "\x12\xAF", "FLC-Animation" },
    { 0, 4, "KBL\1", "AT-DOS-Tastaturbelegung" },
    { 0, 4, "KBL\2", "AT-DOS-Tastaturbelegung" },
    { 0, 4, "\xCA\xFE\xBA\xBE", "Java-Klasse" },
    { 0, 16, "SQLite format 3\0", "SQLite-Datenbank" },
    { 0, 5, "<?xml", "XML-Text" },
    { 0, 4, "\xD4\xC3\xB2\xA1", "Netzmitschnitt (pcap)" },
    { 257, 5, "ustar", "TAR-Archiv" }
};

static void riff(void)
{
    unsigned long p = 12;
    unsigned i, f;
    if (eq(b + 8, "WAVE", 4)) {
        puts("WAV-Klang");
        for (i = 0; i < 8 && at(p, 24) >= 16; i++) {
            if (eq(x, "fmt ", 4)) {
                f = w16(x + 8);
                puts(f == 1 ? ", PCM" : f == 2 || f == 17 ? ", ADPCM" : f == 85 ? ", MP3" : "");
                puts(w16(x + 10) == 1 ? ", mono, " : ", stereo, ");
                put_num(w32(x + 12), 0, 0);
                puts(" Hz");
                if (w16(x + 22))
                    bits(w16(x + 22));
                break;
            }
            p += 8 + ((w32(x + 4) + 1) & ~1UL);
        }
    } else if (eq(b + 8, "AVI ", 4)) {
        puts("AVI-Film");
        if (eq(b + 24, "avih", 4))
            dim(w32(b + 32 + 32), w32(b + 32 + 36));
    } else if (eq(b + 8, "RMID", 4))
        puts("MIDI-Musik (RIFF)");
    else if (eq(b + 8, "sfbk", 4))
        puts("SoundFont-Klangbank");
    else if (eq(b + 8, "ACON", 4))
        puts("animierter Mauszeiger");
    else if (eq(b + 8, "RMMP", 4))
        puts("Multimedia-Film (MMM)");
    else {
        puts("RIFF-Datei, Art ");
        ztext(b + 8, 4);
    }
}

static void jpeg(void)
{
    unsigned long p = 2;
    unsigned i;
    puts("JPEG-Bild");
    for (i = 0; i < 40 && at(p, 12) == 12 && x[0] == 0xFF; i++) {
        if (x[1] >= 0xC0 && x[1] <= 0xCF && x[1] != 0xC4 && x[1] != 0xC8 && x[1] != 0xCC) {
            dim(b16(x + 7), b16(x + 5));
            break;
        }
        p += 2 + (unsigned long)b16(x + 2);
    }
}

/* Programm: MZ und was dahinter haengt */
static void mz(void)
{
    unsigned long ne = w32(b + 0x3C), lib;
    unsigned v;
    if (w16(b + 0x18) < 0x40 && !eq(b + 0x1C, "LZ", 2))
        ne = 0;
    if (!ne || !at(ne, 128))
        x[0] = 0;
    if (x[0] == 'C' && x[1] == 'H' && (w16(x + 2) == 1 || w16(x + 2) == 2)) {
        v = w16(x + 14);
        if (v & 1)
            puts("AT-DOS-Treiber oder Dateisystem");
        else {
            puts("AT-DOS-Programm");
            if (v & 0x10)
                puts(" der Oberfl\x84" "che");
            if (v & 4)
                puts(", l\x84uft auch unter DOS");
        }
    } else if (x[0] == 'N' && x[1] == 'E') {
        lib = w16(x + 0x0C) & 0x8000U;
        v = x[0x36];
        puts(v == 1 ? "OS/2-1.x-" : v == 2 || v == 4 ? "Windows-" : "NE-");
        puts(lib ? "Bibliothek (DLL), 16 Bit" : "Programm, 16 Bit");
        if (v == 2) {
            puts(", ab Windows ");
            put_num(x[0x3F], 0, 0);
            putc('.');
            put_num(x[0x3E], 0, 0);
        }
    } else if (x[0] == 'P' && x[1] == 'E' && !x[2]) {
        lib = w16(x + 22) & 0x2000;
        v = w16(x + 4);
        puts(lib ? "Windows-Bibliothek (DLL)" : "Windows-Programm");
        puts(v == 0x14C ? ", 32 Bit" : v == 0x8664U ? ", 64 Bit" : ", fremder Prozessor");
        v = lib ? 0 : w16(x + 24 + 68);
        puts(v == 3 ? ", Textkonsole" : v == 2 ? ", mit Fenster" : v == 1 ? ", ohne Subsystem" :
             v >= 10 && v <= 13 ? ", f\x81r UEFI" : "");
    } else if (x[0] == 'L' && x[1] == 'E')
        puts(w16(x + 0x0A) == 4 ? "Windows-Treiber (VxD)" : "DOS-Programm mit DOS-Extender (LE)");
    else if (x[0] == 'L' && x[1] == 'X')
        puts("OS/2-Programm, 32 Bit (LX)");
    else {
        puts("DOS-Programm (EXE)");
        if (eq(b + 0x1E, "PKLITE", 6))
            puts(", mit PKLITE gepackt");
        else if (eq(b + 0x1C, "LZ91", 4) || eq(b + 0x1C, "LZ09", 4))
            puts(", mit LZEXE gepackt");
        else if (eq(b + 0x1C, "RJSX", 4))
            puts(", ARJ-Selbstentpacker");
        /* Archiv oder COFF hinter dem Programm (Selbstentpacker, DJGPP) */
        lib = (unsigned long)w16(b + 4) << 9;
        if (w16(b + 2))
            lib = lib - 512 + w16(b + 2);
        if (lib < size && at(lib, 4)) {
            if (x[0] == 0x4C && x[1] == 1)
                puts(", 32 Bit (DJGPP)");
            else if (eq(x, "PK\3\4", 4))
                puts(", ZIP-Selbstentpacker");
        }
    }
}

static void zip(void)
{
    static const struct { const char *n; unsigned char k; const char *t; } in[] = {
        { "word/", 5, "Word-Dokument (DOCX)" }, { "xl/", 3, "Excel-Tabelle (XLSX)" },
        { "ppt/", 4, "PowerPoint-Pr\x84sentation (PPTX)" }, { "META-INF/", 9, "Java-Archiv (JAR)" } };
    unsigned i, j;
    if (eq(b + 30, "mimetype", 8)) {
        puts(eq(b + 38, "application/epub", 16) ? "EPUB-Buch" : "OpenDocument-Datei");
        return;
    }
    if (eq(b + 30, "[Content_Types]", 15))
        for (i = 30; i < n - 16; i++)
            for (j = 0; j < 3; j++)
                if (eq(b + i, in[j].n, in[j].k)) {
                    puts(in[j].t);
                    return;
                }
    puts(eq(b + 30, in[3].n, 9) ? in[3].t : "ZIP-Archiv");
}

/* Bootsektor, Datentraegerabbilder; 0 = nichts davon */
static int image(void)
{
    if (size >= 34816UL && at(32768UL, 80) && eq(x + 1, "CD001", 5)) {
        puts("CD-Abbild (ISO 9660), Name ");
        for (n = 40 + 32; n > 40 && x[n - 1] == ' '; n--)
            ;
        x[n] = 0;
        ztext(x + 40, 32);
        return 1;
    }
    if (n >= 512 && b[510] == 0x55 && b[511] == 0xAA) {
        if (n >= 520 && eq(b + 512, "EFI PART", 8))
            puts("Plattenabbild mit GPT");
        else if (eq(b + 3, "NTFS", 4))
            puts("Abbild eines NTFS-Laufwerks");
        else if (eq(b + 3, "EXFAT", 5))
            puts("Abbild eines exFAT-Laufwerks");
        else if (eq(b + 82, "FAT32", 5))
            puts("Abbild eines FAT32-Laufwerks");
        else if (eq(b + 54, "FAT12", 5) || eq(b + 54, "FAT16", 5)) {
            puts(b[21] == 0xF8 ? "Abbild eines FAT-Laufwerks, " : "Diskettenabbild, ");
            put_num(w16(b + 19) ? w16(b + 19) >> 1 : w32(b + 32) >> 1, 0, 0);
            puts(" KB");
        } else if (!(b[446] & 0x7F) && !(b[462] & 0x7F) && (b[450] || b[466]))
            puts("Plattenabbild mit Partitionstabelle");
        else
            puts("Bootsektor");
        return 1;
    }
    if (n >= 1082 && b[1080] == 0x53 && b[1081] == 0xEF) {
        puts("Abbild eines Linux-Laufwerks (ext2/3/4)");
        return 1;
    }
    return 0;
}

static void text(int k)
{
    unsigned i, crlf = 0, lf = 0, cr = 0, esc = 0;
    if (b[0] == '#' && b[1] == '!') {
        puts("Skript f\x81r ");
        i = 2;
        while (b[i] == ' ')
            i++;
        ztext(b + i, 60);
        puts(", ");
    } else if (same_n(b, "<!DOCTYPE HTML") || same_n(b, "<HTML"))
        puts("HTML-Seite, ");
    else if (same_n(b, "@ECHO OFF"))
        puts("Stapeldatei, ");
    for (i = 0; i < n; i++) {
        if (b[i] == '\n')
            lf++;
        else if (b[i] == '\r') {
            if (i + 1 < n && b[i + 1] == '\n') {
                crlf++;
                i++;
            } else if (i + 1 < n)
                cr++;
        } else if (b[i] == 27)
            esc = 1;
    }
    puts(k == TK_ASCII ? "ASCII-Text" : k == TK_UTF8 ? "UTF-8-Text" : k == TK_UTF16L ?
         "UTF-16-Text, Intel-Reihenfolge" : k == TK_UTF16B ? "UTF-16-Text, Motorola-Reihenfolge" :
         k == TK_ANSI ? "Text, Windows-Zeichensatz (ANSI)" : "Text, DOS-Zeichensatz (OEM)");
    if (k == TK_UTF8 && b[0] == 0xEF && b[1] == 0xBB)
        puts(" mit Kennung");
    if (k != TK_UTF16L && k != TK_UTF16B) {
        if (crlf + lf + cr == 0)
            puts(", ohne Zeilenende");
        else if ((crlf != 0) + (lf != 0) + (cr != 0) > 1)
            puts(", gemischte Zeilenenden");
        else
            puts(crlf ? ", Zeilenenden CR LF (DOS)" : lf ? ", Zeilenenden LF (Unix)" :
                 ", Zeilenenden CR (Mac)");
    }
    if (esc)
        puts(", mit Escape-Folgen");
}

static int is_com(const char *s)        /* COM hat keine Kennung         */
{
    unsigned k = slen(s);
    return k > 4 && same(s + k - 4, ".COM");
}

static void what(const char *name)
{
    unsigned i;
    int k;
    if (!size) {
        puts("leer");
        return;
    }
    if (eq(b, "MZ", 2) || eq(b, "ZM", 2)) {
        mz();
        return;
    }
    if (eq(b, "\x7F" "ELF", 4)) {
        puts(b[4] == 2 ? "ELF-Datei, 64 Bit" : "ELF-Datei, 32 Bit");
        i = b[5] == 2 ? b16(b + 16) : w16(b + 16);
        puts(i == 1 ? ", Objektdatei" : i == 2 ? ", Programm" : i == 3 ? ", Programm oder Bibliothek" : "");
        i = b[5] == 2 ? b16(b + 18) : w16(b + 18);
        puts(i == 3 ? ", Intel 386" : i == 62 ? ", x86-64" : i == 40 ? ", ARM" : i == 183 ? ", ARM64" : "");
        return;
    }
    if (eq(b, "\x89PNG\r\n\x1A\n", 8)) {
        puts("PNG-Bild");
        dim(b32(b + 16), b32(b + 20));
        i = b[25];
        bits(b[24] * (i == 2 ? 3 : i == 4 ? 2 : i == 6 ? 4 : 1));
        return;
    }
    if (eq(b, "GIF8", 4)) {
        puts(b[4] == '9' ? "GIF-Bild (89a)" : "GIF-Bild (87a)");
        dim(w16(b + 6), w16(b + 8));
        return;
    }
    if (eq(b, "\xFF\xD8\xFF", 3)) {
        jpeg();
        return;
    }
    if (b[0] == 'B' && b[1] == 'M' && !w16(b + 6) && w32(b + 14) >= 12 && w32(b + 14) <= 124) {
        puts("BMP-Bild");
        if (w32(b + 14) == 12) {
            puts(" (OS/2)");
            dim(w16(b + 18), w16(b + 20));
            bits(w16(b + 24));
        } else {
            dim(w32(b + 18), (long)w32(b + 22) < 0 ? 0 - w32(b + 22) : w32(b + 22));
            bits(w16(b + 28));
        }
        return;
    }
    if (b[0] == 10 && b[1] <= 5 && b[2] == 1 && n >= 128) {
        puts("PCX-Bild");
        dim(w16(b + 8) - w16(b + 4) + 1U, w16(b + 10) - w16(b + 6) + 1U);
        bits(b[3] * b[65]);
        return;
    }
    if (eq(b, "\0\0\1\0", 4) && b[4] && !b[5]) {
        puts("Symbol (ICO), ");
        put_num(b[4], 0, 0);
        puts(b[4] == 1 ? " Bild" : " Bilder");
        return;
    }
    if (eq(b, "RIFF", 4)) {
        riff();
        return;
    }
    if (eq(b, "MThd", 4)) {
        puts("MIDI-Musik, Format ");
        put_num(b[9], 0, 0);
        puts(", Spuren: ");
        put_num(b16(b + 10), 0, 0);
        return;
    }
    if (eq(b, "PK\3\4", 4)) {
        zip();
        return;
    }
    if (eq(b + 2, "-lh", 3) || eq(b + 2, "-lz", 3)) {
        puts("LHA-Archiv");
        return;
    }
    for (i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++)
        if (sigs[i].off + sigs[i].len <= n && eq(b + sigs[i].off, sigs[i].m, sigs[i].len)) {
            puts(sigs[i].t);
            return;
        }
    if (image())
        return;
    k = txt_kind(b, n, n == size);
    if (k == TK_BIN) {
        if (b[0] == 0xFF && b[1] == 0xFB)
            puts("MP3-Klang");
        else if (b[0] == 0xFF && b[1] == 0xFF && b[2] == 0xFF && b[3] == 0xFF)
            puts("DOS-Ger\x84tetreiber");
        else if (size < 65281UL && (b[0] == 0xE9 || b[0] == 0xEB || is_com(name)))
            puts("DOS-Programm (COM)");
        else if (b[0] == 0x80 && w16(b + 1) < 64 && b[3] < 60)
            puts("Objektdatei (OMF)");
        else if (b[0] == 0xF0 && !((w16(b + 1) + 3) & (w16(b + 1) + 2)))
            puts("Objektbibliothek (OMF)");
        else
            puts("Daten");
        return;
    }
    text(k);
}

static void one(const char *name)
{
    unsigned i;
    if (!o_b) {
        const char *t = name[0] == '-' && !name[1] ? "Standardeingabe" : name;
        puts(t);
        putc(':');
        for (i = slen(t) + 1; i < 16; i++)
            putc(' ');
        putc(' ');
    }
    if (is_dir(name)) {
        puts("Verzeichnis\r\n");
        return;
    }
    h = name[0] == '-' && !name[1] ? STDIN : DosOpen(name);
    if (FAPI_FAILED(h)) {
        puts("nicht zu \x94" "ffnen\r\n");
        rc = 1;
        return;
    }
    for (i = 0; i < sizeof(b); i++)
        b[i] = 0;
    for (n = 0; n < sizeof(b); n += i) {    /* Pipes liefern in Stuecken */
        i = DosRead(h, b + n, sizeof(b) - n);
        if (FAPI_FAILED(i) || !i)
            break;
    }
    size = 0;
    if (h == STDIN || fapi_call(FAPI_SEEK, h, (unsigned short)&size, 2))
        size = n;
    what(name);
    puts("\r\n");
    if (h != STDIN)
        DosClose(h);
}

static void from_list(const char *name)
{
    static char l[FAPI_PATHLEN];
    unsigned lh = open_in(name), k = 0, r;
    char c;
    if (FAPI_FAILED(lh))
        DosExit(1);
    do {
        r = DosRead(lh, &c, 1);
        if (r != 1 || c == '\n') {
            l[k] = 0;
            if (k)
                one(l);
            k = 0;
        } else if (c != '\r' && k < sizeof(l) - 1)
            l[k++] = c;
    } while (r == 1);
    if (lh != STDIN)
        DosClose(lh);
}

void main(void)
{
    static char lname[FAPI_PATHLEN];
    char o;

    ta_open();
    while ((o = opt_next("bf:")) != 0)
        if (o == 'b')
            o_b = 1;
        else
            scopy(lname, opt_arg, sizeof(lname));
    if (!nops && !lname[0]) {
        usage();
        DosExit(2);
    }
    if (lname[0])
        from_list(lname);
    if (nops)
        each_file(one);
    DosExit(rc);
}
