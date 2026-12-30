/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * BZIP2.EXE / BUNZIP2.EXE / BZCAT.EXE - Dateien im bzip2-Format packen und
 * entpacken, Bedienung wie bzip2 1.0.8 (Kern bz2.c/bz2enc.c, geaenderte
 * Fassung des Originals von Julian Seward):
 *
 *   BZIP2 [-d|-z|-t] [-c] [-k] [-f] [-s] [-v] [-q] [-1..-9] [Datei...]
 *   BUNZIP2 = BZIP2 -d, BZCAT = BZIP2 -dc (beide ohne den Packer)
 *
 * Ohne Datei: Standardeingabe -> Standardausgabe. BRIEF.TXT wird zu
 * BRIEF.TXT.bz2; geht das nicht (8.3-Laufwerk), zu BRIEF.BZ2, ein .TAR
 * zu .TBZ. Die Quelle wird danach geloescht (nicht mit -k oder -c), das
 * Ziel bekommt ihr Datum.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "bz2.h"
#include "arcutil.h"
#include "flist.h"

bu8 bz_work[BZ_WORK];

static char args[FAPI_ARGLEN], spec[FAPI_PATHLEN], dir[FAPI_PATHLEN], pat[FAPI_PATHLEN];
static char full[FAPI_PATHLEN], tgt[FAPI_PATHLEN];
static int o_d, o_c, o_k, o_f, o_t, o_v, o_q, o_s, level;
static unsigned hin, hout, errors;
static int rderr;                       /* Lesefehler in der Quelle      */
#define BZ_EREAD -90
static struct fapi_dirent e;

/* Treffer eines Musters: erst alle sammeln, dann bearbeiten - sonst zaehlt
   DosFindEntry neu angelegte und geloeschte Dateien mit */
#define LISTSZ 16384
static unsigned lsel;
static char __far *list;                /* Datum, Zeit, Name mit 0       */

static void out(const char *s)
{
    if (o_c && s)                       /* Daten gehen nach STDOUT       */
        DosWrite(STDERR, s, slen(s));
    else if (s)
        puts(s);
}

static void say(const char *a, const char *b, const char *c)
{
    out(a);
    out(b);
    out(c);
}

static unsigned rd(bu8 *b, unsigned n)
{
    unsigned r = DosRead(hin, b, n);
    if (FAPI_FAILED(r)) {
        rderr = 1;                      /* nicht mit dem Ende verwechseln */
        return 0;
    }
    return r;
}

static int wr(const bu8 *p, unsigned n)         /* n <= 4096            */
{
    return o_t ? 0 : DosWrite(hout, p, n) != n;
}

static const char *why(int rc)
{
    return rc == BZ_EREAD ? ": Lesefehler\r\n" :
           rc == BZ_EWRITE ? ": Schreibfehler (Datentr\x84ger voll?)\r\n" :
           rc == BZ_EMEM ? ": nicht gen\x81gend Arbeitsspeicher\r\n" :
           rc == BZ_EEOF ? ": unerwartetes Ende der Daten\r\n" :
           rc == BZ_EMAGIC ? ": kein bzip2-Format\r\n" :
           ": Daten fehlerhaft\r\n";
}

/* Endung weg: .bz2 .bz; .tbz2/.tbz -> .tar; sonst .out anhaengen (0) */
static int strip_name(const char *in)
{
    unsigned k;
    scopy(tgt, in, sizeof(tgt));
    k = slen(tgt);
    if (k > 5 && same(tgt + k - 5, ".TBZ2"))
        k -= 5;
    else if (k > 4 && same(tgt + k - 4, ".TBZ"))
        k -= 4;
    else {
        if (k > 4 && same(tgt + k - 4, ".BZ2"))
            tgt[k - 4] = 0;
        else if (k > 3 && same(tgt + k - 3, ".BZ"))
            tgt[k - 3] = 0;
        else {
            scat(tgt, ".out", sizeof(tgt));
            return 0;
        }
        return 1;
    }
    scopy(tgt + k, ".tar", 5);
    return 1;
}

/* 0xFFFE: gibt es schon */
static unsigned create(void)
{
    unsigned h;
    if (!o_f && !FAPI_FAILED(h = DosOpen(tgt))) {
        DosClose(h);
        return 0xFFFE;
    }
    return DosCreate(tgt);
}

#ifndef BUNZIP2
static unsigned create_bz(const char *from)
{
    unsigned h, i, dot;

    scopy(tgt, from, sizeof(tgt));
    scat(tgt, ".bz2", sizeof(tgt));
    h = create();
    if (!FAPI_FAILED(h) || h == 0xFFFE)
        return h;
    scopy(tgt, from, sizeof(tgt));      /* 8.3: Endung ersetzen         */
    for (i = 0, dot = 0xFFFF; tgt[i]; i++)
        if (tgt[i] == '.')
            dot = i;
        else if (tgt[i] == '\\')
            dot = 0xFFFF;
    if (dot == 0xFFFF)
        return FAPI_ERROR;
    h = same(tgt + dot, ".TAR");
    tgt[dot] = 0;
    scat(tgt, h ? ".tbz" : ".bz2", sizeof(tgt));
    return create();
}

static int pack(void)
{
    static bu8 ib[2048];
    unsigned n;
    int rc = bz_open(level ? level : o_s ? 2 : 0);

    if (rc)
        return rc;
    if (o_v) {
        puts("  (Bl\x94" "cke zu ");
        put_num(au_div(bz_blk, 1000, 0), 0, 0);
        puts(" KB) ");
    }
    while (!rc && (n = rd(ib, sizeof(ib))) != 0)
        rc = bz_feed(ib, n);
    if (!rc)
        rc = bz_end();
    bz_close();
    return rc;
}
#endif

static int unpack(const char *name)
{
    int rest, rc = bz_unpack(o_s, &rest);
    if (!rc && rest && !o_q)
        say("bzip2: ", name, ": Rest hinter den Daten \x81" "bergangen\r\n");
    return rc;
}

/* Fremdes mit -dcf unveraendert durchreichen (wie das Original) */
static int copy_raw(void)
{
    static unsigned long z;
    unsigned n;
    z = 0;
    if (FAPI_FAILED(DosSeek(hin, &z)))
        return BZ_EMAGIC;
    while ((n = rd(bz_work, 4096)) != 0)
        if (wr(bz_work, n))
            return BZ_EWRITE;
    return 0;
}

static void one(const char *path, unsigned date, unsigned time)
{
    static struct fapi_finfo fi;
    unsigned k = slen(path);
    int rc;

    if (!o_d && ((k > 4 && (same(path + k - 4, ".BZ2") || same(path + k - 4, ".TBZ"))) ||
                 (k > 3 && same(path + k - 3, ".BZ")) || (k > 5 && same(path + k - 5, ".TBZ2")))) {
        say("bzip2: ", path, " hat schon die Endung .bz2 -- unver\x84ndert\r\n");
        errors++;
        return;
    }
    hin = DosOpen(path);
    if (FAPI_FAILED(hin)) {
        say("bzip2: ", path, ": nicht gefunden\r\n");
        errors++;
        return;
    }
    rderr = 0;
    if (o_c)
        hout = STDOUT;
    else if (!o_t) {
#ifndef BUNZIP2
        if (!o_d)
            hout = create_bz(path);
        else
#endif
        {
            if (!strip_name(path) && !o_q)
                say("bzip2: ", path, ": unbekannte Endung, Ziel mit .out\r\n");
            hout = create();
        }
        if (hout == 0xFFFE || FAPI_FAILED(hout)) {
            say("bzip2: ", tgt, hout == 0xFFFE ?
                " existiert bereits; nicht \x81" "berschrieben (-f)\r\n" :
                ": kann nicht angelegt werden\r\n");
            DosClose(hin);
            errors++;
            return;
        }
    }
    if (o_v && !o_c)
        say(path, ":\t", 0);
#ifndef BUNZIP2
    if (!o_d)
        rc = pack();
    else
#endif
        rc = unpack(path);
    if (rc == BZ_EMAGIC && o_c && o_f && !rderr)
        rc = copy_raw();
    if (rderr)
        rc = BZ_EREAD;
    DosClose(hin);
    if (!o_c && !o_t && end_file(hout, !o_k) && !rc)
        rc = BZ_EWRITE;
    if (rc) {
        if (o_v && !o_c)
            puts("\r\n");
        if (!o_c && !o_t)
            DosDelete(tgt);
        say("bzip2: ", path, why(rc));
        errors++;
        return;
    }
    if (o_c)
        return;
    if (o_t) {
        if (o_v)
            puts("OK\r\n");
        return;
    }
    fi.mask = 2;
    fi.date = date;
    fi.time = time;
    DosSetFInfo(tgt, &fi);
    if (o_v) {
        put_ratio(o_d ? bz_nout : bz_nin, o_d ? bz_nin : bz_nout);
        say(" -- ", o_k ? "erzeugt " : "ersetzt durch ", tgt);
        puts("\r\n");
    }
    if (!o_k)
        DosDelete(path);
}

/* ---- Hauptprogramm ------------------------------------------------------- */
static void usage(void)
{
    puts("Packt Dateien im bzip2-Format (Endung .bz2) bzw. entpackt sie.\r\n\r\n"
         "BZIP2 [Optionen] [Datei...]    BUNZIP2 [Optionen] [Datei...]    BZCAT [Datei...]\r\n\r\n"
         "  -d  entpacken              -z  packen\r\n"
         "  -c  auf die Standardausgabe\r\n"
         "  -k  Quelle behalten        -f  vorhandenes Ziel \x81" "berschreiben\r\n"
         "  -t  pr\x81" "fen                 -s  weniger Speicher, langsamer\r\n"
         "  -v  ausf\x81hrlich            -q  still\r\n"
         "  -1 ... -9  Blockgr\x94\xE1" "e 100 bis 900 KB (Speicher zum Packen: das 8-fache;\r\n"
         "             Vorgabe: so gro\xE1, wie der freie Speicher erlaubt)\r\n\r\n"
         "Ohne Datei: Standardeingabe -> Standardausgabe.\r\n"
         "Nach bzip2 1.0.8, Copyright (C) 1996-2019 Julian Seward; ge\x84nderte Fassung.\r\n");
}

static int opt(char *a)
{
    if (a[1] == '-') {                  /* lange Formen                 */
        a += 2;
        if (same(a, "decompress")) o_d = 1;
        else if (same(a, "compress")) o_d = 0;
        else if (same(a, "stdout")) o_c = 1;
        else if (same(a, "keep")) o_k = 1;
        else if (same(a, "force")) o_f = 1;
        else if (same(a, "test")) o_t = 1;
        else if (same(a, "small")) o_s = 1;
        else if (same(a, "verbose")) o_v = 1;
        else if (same(a, "quiet")) o_q = 1;
        else if (same(a, "fast")) level = 1;
        else if (same(a, "best")) level = 9;
        else if (same(a, "help")) { usage(); DosExit(0); }
        else return 0;
        return 1;
    }
    for (a++; *a && *a != ' '; a++) {
        switch (*a) {
        case 'd': case 'D': o_d = 1; break;
        case 'z': case 'Z': o_d = 0; break;
        case 'c': case 'C': o_c = 1; break;
        case 'k': case 'K': o_k = 1; break;
        case 'f': case 'F': o_f = 1; break;
        case 't': case 'T': o_t = 1; break;
        case 's': case 'S': o_s = 1; break;
        case 'v': case 'V': o_v = 1; break;
        case 'q': case 'Q': o_q = 1; break;
        case 'h': case 'H': case '?': usage(); DosExit(0);
        default:
            if (*a >= '1' && *a <= '9')
                level = *a - '0';
            else
                return 0;
        }
    }
    return 1;
}

static int is_opt(const char *a)
{
    return (a[0] == '-' && a[1] && a[1] != ' ') || (a[0] == '/' && a[1] == '?');
}

void main(void)
{
    char *a, *b;
    unsigned n, found, d, t;
    int any = 0, rc;

#ifdef BUNZIP2
    o_d = 1;
#endif
#ifdef BZCAT
    o_c = 1;
#endif
    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (!is_opt(a))
            continue;
        word(a, spec, sizeof(spec));
        if (!opt(spec)) {
            say("bzip2: unbekannte Option ", spec, " (-h zeigt die Optionen)\r\n");
            DosExit(1);
        }
    }
    if (o_t)
        o_d = 1;
#ifdef BUNZIP2
    if (!o_d) {
        puts("bzip2: packen kann nur BZIP2\r\n");
        DosExit(1);
    }
#endif
    bz_read = rd;
    bz_write = wr;
    for (a = skip(args); *a; a = next_word(a)) {
        if (is_opt(a))
            continue;
        if (!any++) {
            lsel = DosAllocSeg(LISTSZ);
            if (FAPI_FAILED(lsel) || !lsel) {
                say("bzip2", why(BZ_EMEM), 0);
                DosExit(1);
            }
            list = MK_FP(lsel, 0);
        }
        word(a, spec, sizeof(spec));
        abs_path(spec, dir);
        b = base_name(dir);
        scopy(pat, b, sizeof(pat));
        *b = 0;
        if (slen(dir) > 3)
            dir[slen(dir) - 1] = 0;
        for (n = 0, found = 0; !FAPI_FAILED(DosFindEntry(&e, n, dir)); n++) {
            if ((e.attr & 0x18) || !match(e.name, pat))
                continue;
            if (found + slen(e.name) + 5 > LISTSZ) {
                say("bzip2: ", spec, ": zu viele Dateien, den Rest noch einmal aufrufen\r\n");
                errors++;
                break;
            }
            *(unsigned __far *)(list + found) = e.date;
            *(unsigned __far *)(list + found + 2) = e.time;
            found += 4;
            for (b = e.name; (list[found++] = *b) != 0; b++)
                ;
        }
        for (n = 0; n < found; ) {
            d = *(unsigned __far *)(list + n);
            t = *(unsigned __far *)(list + n + 2);
            n += 4;
            for (b = e.name; (*b = list[n++]) != 0; b++)
                ;
            join(full, dir, e.name, sizeof(full));
            one(full, d, t);
        }
        if (!found) {
            say("bzip2: ", spec, ": nicht gefunden\r\n");
            errors++;
        }
    }
    if (!any) {                         /* Filter                        */
        hin = STDIN;
        hout = STDOUT;
        o_v = 0;
#ifndef BUNZIP2
        if (!o_d) {
            if (!o_f && DosQHandType(STDOUT) == HT_CONSOLE) {
                puts("bzip2: gepackte Daten nicht auf den Bildschirm (-f erzwingt; Hilfe: -h)\r\n");
                DosExit(1);
            }
            rc = pack();
        } else
#endif
        rc = unpack("Standardeingabe");
        if (rc) {
            say("bzip2: Standardeingabe", why(rc), 0);
            errors++;
        }
    }
    DosExit(errors ? 1 : 0);
}
