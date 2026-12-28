/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MEM.EXE: zeigt den Arbeitsspeicher von AT-DOS ueber DosMemInfo(),
 * DosCacheInfo() und DosProc(), als Tabelle im Stil des MEM von FreeDOS/
 * MS-DOS (in der DOS-Box laeuft dessen MEM aus \DOS\MDOS, wie \OS2\MDOS
 * bei OS/2).
 *
 *   MEM [/F] [/C] [/P]
 *     ohne            kurze Uebersicht (passt auf einen Bildschirm)
 *     /F  (/FULL)     alle Bereiche einzeln, Speicherarten, Cache
 *     /C  (/CLASSIFY) Programme im Speicher mit Code, Daten, AllocSeg
 *     /P  (/PAGE)     nach jeder Bildschirmseite anhalten
 *
 * Gleiche Quelle fuer 6.x und 5.x. Ein Kernel ohne MEMINFO_V65 laesst die
 * Gruppen auf 0 - dann die alte Aufteilung (alles Weitere als Rest).
 */
#include "fapi.h"

static unsigned char page, nl, rows;    /* /P: angehalten nach rows Zeilen */

static void out(const char *s, unsigned n)
{
    DosWrite(STDOUT, s, n);
}

/* jede Ausgabe geht hier durch: zaehlt Zeilen fuer /P */
static void put(const char *s)
{
    const char *b = s;
    for (; *s; s++)
        if (*s == '\n') {
            out(b, (unsigned)(s - b + 1));
            b = s + 1;
            if (page && ++nl >= rows) {
                static const char m[] = "Weiter mit beliebiger Taste . . .";
                static const char c[] = "\r                                 \r";
                out(m, sizeof(m) - 1);
                KbdCharIn();
                out(c, sizeof(c) - 1);
                nl = 0;
            }
        }
    if (s > b)
        out(b, (unsigned)(s - b));
}

static void putc(char c)
{
    char b[2];
    b[0] = c;
    b[1] = 0;
    put(b);
}

static void spaces(int n)
{
    while (n-- > 0)
        putc(' ');
}

/* v / d ohne 32-Bit-Hilfsroutine (Programme bleiben 286) */
static unsigned long udiv(unsigned long v, unsigned long d, unsigned long *r)
{
    unsigned long q = 0, m = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        m = (m << 1) | ((v >> i) & 1);
        if (m >= d) {
            m -= d;
            q |= 1UL << i;
        }
    }
    if (r)
        *r = m;
    return q;
}

/* v mit Tausenderpunkt; w > 0 rechtsbuendig in w Zeichen */
static void put_num(unsigned long v, int w)
{
    char d[12], o[16];
    int n = 0, k = 0, j;
    unsigned long r;

    do { v = udiv(v, 10, &r); d[n++] = (char)('0' + (unsigned)r); } while (v);
    for (j = n - 1; j >= 0; j--) {
        o[k++] = d[j];
        if (j % 3 == 0 && j != 0)
            o[k++] = '.';
    }
    o[k] = 0;
    spaces(w - k);
    put(o);
}

/* Anteil in Prozent, gerundet, rechtsbuendig in 4 Zeichen + " %" */
static void put_pct(unsigned long v, unsigned long total)
{
    unsigned long p;
    if (!total) {
        spaces(6);
        return;
    }
    /* v * 1000 kann ueberlaufen: erst passend verkleinern */
    while (v > 0x400000UL || total > 0x400000UL) {
        v >>= 1;
        total >>= 1;
    }
    p = udiv((v << 10) - (v << 4) - (v << 3) + (total >> 1), total, 0); /* v * 1000 */
    p = udiv(p + 5, 10, 0);
    put_num(p, 4);
    put(" %");
}

/* Zeile "Name  ....K  ...%": Name auf 34 Zeichen, KB in 10 + "K" */
static void row(const char *name, unsigned long kb, unsigned long total)
{
    int n = 0;
    put(name);
    while (name[n])
        n++;
    spaces(34 - n);
    put_num(kb, 10);
    putc('K');
    spaces(3);
    put_pct(kb, total);
    put("\n");
}

static void line(void)
{
    put("--------------------------------  -----------   ------\n");
}

/* Feld der Breite w, links (Text) */
static void col(const char *s, int w)
{
    int n = 0;
    put(s);
    while (s[n])
        n++;
    spaces(w - n);
}

/* /C: Programme im Speicher (PROC_INFO3) */
static void classify(void)
{
    static struct fapi_proc3 q;
    static unsigned long sc, sd, sa, sb, tot;
    unsigned i, mark = 0;
    put("\nProgramme im Speicher:\n\n"
        "  Name          Sitzung      Code     Daten  AllocSeg    Gesamt\n"
        "  ------------  -------  --------  --------  --------  --------\n");
    for (i = 0; i < 255; i++) {
        unsigned long c;
        if (FAPI_FAILED(DosProc(PROC_INFO3, i, &q)))
            break;                      /* hinter dem letzten Platz      */
        if (!q.p2.p.state || q.p2.p.kind == 3)
            continue;                   /* frei, Thread eines Programms  */
        put("  ");
        col(q.p2.p.name, 14);
        if (q.p2.p.session == 0xFF)     /* 7.x: Dienst ohne Sitzung */
            puts("      -");
        else
            put_num(q.p2.p.session + 1, 7);
        if (q.p2.p.kind == 1 || q.p2.p.kind == 2) {
            col(q.p2.p.kind == 1 ? "    (DOS-Box)" : "    (DOS-Box, geparkt)", 30);
            put_num(q.alloc_kb, 9);
            put("K\n");
            sb += q.alloc_kb;
            continue;
        }
        /* geteilter Code: jeder Teilhaber traegt seinen Anteil bei, in
           der Summe steht er so genau einmal */
        c = q.shared ? udiv(q.code_kb, q.shared + 1, 0) : q.code_kb;
        put_num(q.code_kb, 8);
        put(q.shared ? "K*" : "K ");
        if (q.shared)
            mark = 1;
        put_num(q.data_kb, 9);
        putc('K');
        put_num(q.alloc_kb, 9);
        putc('K');
        put_num(q.code_kb + q.data_kb + q.alloc_kb, 9);
        put("K\n");
        sc += c;
        sd += q.data_kb;
        sa += q.alloc_kb;
    }
    tot = sc + sd + sa + sb;
    put("  ------------  -------  --------  --------  --------  --------\n"
        "  Summe                ");
    put_num(sc, 8);
    put("K ");
    put_num(sd, 9);
    putc('K');
    put_num(sa, 9);
    putc('K');
    put_num(tot, 9);
    put("K\n");
    if (mark)
        put("\n  * Code mit anderen Sitzungen geteilt (Summe: einmal).\n");
    put("  DLLs und gemeinsame Segmente stehen in der Tabelle.\n");
}

void main(void)
{
    static struct fapi_meminfo mi;
    static struct fapi_cacheinfo ci;
    static char args[FAPI_ARGLEN];
    unsigned long used, total, fr, rest, boxes, swk, sk, apps, grp;
    char *a;
    int cls = 0, det, full = 0;

    DosGetArgs(args);
    for (a = args; *a; a++)
        if (a[0] != '/')
            continue;
        else if ((a[1] | 0x20) == 'c')
            cls = 1;
        else if ((a[1] | 0x20) == 'p')
            page = 1;
        else if ((a[1] | 0x20) == 'f')
            full = 1;
        else if (a[1] == '?') {
            put("Zeigt den Arbeitsspeicher von AT-DOS.\n\n"
                "MEM [/F] [/C] [/P]\n\n"
                "  ohne            kurze \x9A" "bersicht\n"
                "  /F  (/FULL)     alle Bereiche einzeln, Speicherarten, Cache\n"
                "  /C  (/CLASSIFY) Programme im Speicher: Code, Daten, AllocSeg\n"
                "  /P  (/PAGE)     nach jeder Bildschirmseite anhalten\n\n"
                "In der DOS-Box zeigt MEM den DOS-Speicher der Box (MEM von\n"
                "FreeDOS aus \\DOS\\MDOS).\n");
            return;
        } else {
            put("Ung\x81ltiger Schalter - ");
            out(a, 2);
            put("\n");
            DosExit(1);
        }
    if (page) {                         /* nur auf dem Bildschirm anhalten */
        rows = (unsigned char)VioGetRows();
        if (DosQHandType(STDOUT) != HT_CONSOLE || rows < 4)
            page = 0;
        else
            rows--;
    }

    if (FAPI_FAILED(DosMemInfo(&mi))) {
        put("DosMemInfo fehlgeschlagen.\n");
        return;
    }
    total = mi.total_kb32 ? mi.total_kb32 : mi.total_kb;   /* 5.x: 16 Bit */
    fr = mi.total_kb32 ? mi.free_kb32 : mi.free_kb;
    boxes = mi.box_kb;
    used = total - fr;
    if (DosCacheInfo(&ci) != 0)
        ci.kb = 0;
    det = mi.conv_kb != 0;              /* Kernel kennt die Gruppen       */
    apps = mi.apps_kb > mi.dll_kb ? mi.apps_kb - mi.dll_kb : mi.apps_kb;

    grp = mi.kernel_kb + mi.apps_kb + mi.alloc_kb + ci.kb + boxes;
    if (det)
        grp += mi.ktab_kb + mi.drv_kb + mi.task_kb + mi.ses_kb + mi.pgt_kb + mi.shr_kb;
    rest = used > grp ? used - grp : 0;
    if (!full) {                        /* kurz: Gruppen zusammengefasst */
        put("\nSpeicher von AT-DOS                     Gr\x94\xE1" "e   Anteil\n");
        line();
        row("Kernel und Kernel-Tabellen", mi.kernel_kb + mi.ktab_kb, total);
        if (det)
            row("Treiber und Dateisysteme", mi.drv_kb, total);
        row("Programme, DLLs, AllocSeg", mi.apps_kb + mi.alloc_kb + mi.shr_kb, total);
        row("Platten-Cache", ci.kb, total);
        if (boxes)
            row("DOS-Boxen", boxes, total);
        row("System (Tasks, Bildschirm, BIOS)", mi.task_kb + mi.ses_kb + mi.pgt_kb + rest, total);
        line();
        row("Belegt", used, total);
        row("Frei", fr, total);
        row("Gesamt", total, total);
        if (ci.max_kb > ci.min_kb && ci.kb > ci.min_kb) {
            put("Verf\x81gbar                         ");
            put_num(fr + ci.kb - ci.min_kb, 10);
            put("K   (frei + Cache, den er abgibt)\n");
        }
        if (det) {
            put("\nKonventionell ");
            put_num(mi.conv_kb, 0);
            put("K, frei ");
            put_num(mi.conv_free_kb, 0);
            put("K");
        } else
            put("\n");
        if (mi.swap_kb) {
            put(" - Auslagerungsdatei ");
            put_num(mi.swap_kb, 0);
            put("K, belegt ");
            put_num(mi.swapped_kb, 0);
            put("K");
        }
        put("\nMEM /F zeigt alle Bereiche einzeln, MEM /C die Programme.\n");
        if (cls)
            classify();
        return;
    }
    put("\nSpeicher von AT-DOS                     Gr\x94\xE1" "e   Anteil\n");
    line();
    row("Kernel (Code und Daten)", mi.kernel_kb, total);
    if (det) {
        row("Kernel-Tabellen", mi.ktab_kb, total);
        row("Treiber und Dateisysteme", mi.drv_kb, total);
        row("Taskverwaltung (Stapel, LDT ...)", mi.task_kb, total);
        row("Sitzungen (Bildschirm, Grafik)", mi.ses_kb, total);
        if (mi.pgt_kb)
            row("Seitentabellen", mi.pgt_kb, total);
    }
    row("Programme (Code und Daten)", apps, total);
    if (det && mi.dll_kb)
        row("DLLs", mi.dll_kb, total);
    row("Angefordert (AllocSeg)", mi.alloc_kb, total);
    if (det && mi.shr_kb)
        row("Gemeinsame Segmente", mi.shr_kb, total);
    row("Platten-Cache", ci.kb, total);
    if (boxes)
        row("DOS-Boxen", boxes, total);
    row(det ? "BIOS, Startbereich, Sonstiges" : "BIOS, Boot, Puffer", rest, total);
    line();
    row("Belegt", used, total);
    row("Frei", fr, total);
    line();
    row("Gesamt", total, total);
    if (ci.max_kb > ci.min_kb && ci.kb > ci.min_kb) {   /* dynamischer Cache */
        put("Verf\x81gbar                         ");
        put_num(fr + ci.kb - ci.min_kb, 10);
        put("K   (frei + Cache, den er abgibt)\n");
    }

    put("\nBereich                       Gesamt        Frei\n");
    if (det) {
        put("Konventionell (bis 640 KB)");
        put_num(mi.conv_kb, 10);
        putc('K');
        put_num(mi.conv_free_kb, 11);
        put("K\n");
    }
    put("Erweitert (ab 1 MB)       ");
    sk = det ? total - mi.conv_kb : total;
    put_num(sk, 10);
    putc('K');
    put_num(det && fr > mi.conv_free_kb ? fr - mi.conv_free_kb : fr, 11);
    put("K\n");
    put("Systembereich 640 KB - 1 MB (Video, ROMs) ist ausgespart.\n");
    swk = mi.swap_kb;
    if (swk) {                          /* Auslagerungsdatei (SWAPPATH=)  */
        put("Auslagerungsdatei         ");
        put_num(swk, 10);
        putc('K');
        put_num(swk - mi.swapped_kb, 11);
        put("K\n");
    }

    if (ci.kb) {
        unsigned long h = ci.hits, t = ci.hits + ci.misses;
        put("\nPlatten-Cache (CACHE=)  ");
        put_num(ci.kb, 0);
        put("K");
        if (ci.max_kb > ci.min_kb) {    /* dynamisch                     */
            put(", dynamisch ");
            put_num(ci.min_kb, 0);
            put("K - ");
            put_num(ci.max_kb, 0);
            put("K");
        }
        put("\n  Schreiben             ");
        if (ci.delay_s) {
            put("verz\x94gert ");
            put_num(ci.delay_s, 0);
            put(" s");
        } else
            put("sofort");
        put("\n  Treffer               ");
        if (t) {
            while (t > 0x400000UL) {
                h >>= 1;
                t >>= 1;
            }
            put_num(udiv((h << 6) + (h << 5) + (h << 2) + (t >> 1), t, 0), 0);
            put(" %");
        } else
            put("-");
        put("\n");
    }
    if (cls)
        classify();
    put("\n");
}
