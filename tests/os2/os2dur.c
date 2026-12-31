/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OS2DUR.EXE - Pruefprogramm der OS/2-1.x-Schicht zur Fehlerdurchsicht vom
 * 31.12.2026 (docs/OS2-1X.md "Durchsicht"): Zeiger hinter dem Dateiende,
 * lange Namen, Stammverzeichnis, Programme, Bildschirm. Aufruf und
 * Datentraeger: tests/durchsicht/kern/os2.sh auf main. Fassung der 5.x: ohne
 * Threads, DosCopy, Named Pipes und VioPopUp, die es hier nicht gibt.
 *   OS2DUR        alles ausser Maus
 *   OS2DUR M      Maus: wartet 8 s auf Bewegung und Taste
 *   OS2DUR W ms n (Kind) wartet und endet mit n
 */
#define INCL_BASE
#include <os2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad, zahl;

static void soll(const char *w, unsigned long ist, unsigned long s)
{
    zahl++;
    if (ist != s) {
        printf("%-34s FEHLER: %lu statt %lu\n", w, ist, s);
        bad++;
    } else
        printf("%-34s ok\n", w);
    fflush(stdout);
}

static char *selbst;
static char b[512];

static unsigned long groesse(HFILE h)
{
    FILESTATUS fs;
    DosQFileInfo(h, 1, (PBYTE)&fs, sizeof(fs));
    return fs.cbFile;
}

/* ---- Dateien ----------------------------------------------------------- */
static void dateien(void)
{
    HFILE h, h2;
    USHORT n, a;
    ULONG z;
    FILESTATUS fs;
    static FILEFINDBUF ff;
    HDIR hd;

    DosDelete("C:\\DUR.TMP", 0L);
    DosOpen("C:\\DUR.TMP", &h, &a, 0L, 0, 0x12, 0x42, 0L);
    DosWrite(h, "0123456789", 10, &n);
    DosChgFilePtr(h, 100L, 0, &z);
    soll("Zeiger hinter dem Ende", z, 100);
    DosRead(h, b, 50, &n);
    soll("  lesen: Ende", n, 0);
    DosNewSize(h, 200L);
    DosRead(h, b, 50, &n);
    soll("  nach DosNewSize lesen", n, 50);
    DosChgFilePtr(h, 300L, 0, &z);
    DosNewSize(h, 1000L);
    DosWrite(h, "x", 1, &n);
    soll("  schreiben kuerzt nicht", groesse(h), 1000);
    DosChgFilePtr(h, 2000L, 0, &z);
    DosWrite(h, "x", 1, &n);
    soll("  schreiben verlaengert", groesse(h), 2001);
    DosChgFilePtr(h, 0L, 1, &z);
    soll("  Stelle danach", z, 2001);
    h2 = 0xFFFF;
    DosDupHandle(h, &h2);
    DosChgFilePtr(h2, 5L, 0, &z);
    DosRead(h, b, 1, &n);
    soll("DosDupHandle teilt den Zeiger", b[0], '5');
    DosRead(h2, b, 1, &n);
    soll("  und zurueck", b[0], '6');
    DosClose(h2);
    DosRead(h, b, 1, &n);
    soll("  nach DosClose der Kopie", b[0], '7');
    h2 = 0;                             /* Handle 0 auf die Datei          */
    soll("DosDupHandle auf 0", DosDupHandle(h, &h2), 0);
    DosClose(h);
    DosRead(0, b, 1, &n);
    soll("  liest weiter", b[0], '8');
    DosClose(0);
    DosDelete("C:\\DUR.TMP", 0L);

    soll("DosQFileInfo falsches Handle", DosQFileInfo(77, 1, (PBYTE)&fs, sizeof(fs)), 6);
    soll("DosOpen zu gross", DosOpen("C:\\DUR.TMP", &h, &a, 0x70000000L, 0, 0x12, 0x42, 0L), 112);
    soll("  nichts bleibt da", DosQFileMode("C:\\DUR.TMP", &a, 0L), 2);
    soll("DosOpen mit Groesse", DosOpen("C:\\DUR.TMP", &h, &a, 5000L, 1, 0x12, 0x42, 0L), 0);
    soll("  Groesse", groesse(h), 5000);
    DosClose(h);
    DosQFileMode("C:\\DUR.TMP", &a, 0L);
    soll("  Attribut Nur-Lesen", a & 7, 1);
    DosSetFileMode("C:\\DUR.TMP", 0, 0L);
    DosDelete("C:\\DUR.TMP", 0L);

    a = 0;
    soll("DosQFileMode C:\\", DosQFileMode("C:\\", &a, 0L), 0);
    soll("  Verzeichnis", a, 0x10);
    soll("DosQFileMode \\", DosQFileMode("\\", &a, 0L), 0);
    soll("DosQPathInfo C:\\DOS", DosQPathInfo("C:\\DOS", 1, (PBYTE)&fs, sizeof(fs), 0L), 0);
    soll("DosQFileMode fehlt", DosQFileMode("C:\\GIBTSNIC.HT", &a, 0L), 2);
    soll("DosQFileMode langer Name", DosQFileMode("C:\\LANGER DATEINAME.TEXT", &a, 0L), 0);
    soll("  anderer langer Name", DosQFileMode("C:\\LANGER DATEXXXXX.TEXT", &a, 0L), 2);
    hd = HDIR_CREATE;
    n = 1;
    soll("DosFindFirst langes Muster", DosFindFirst("C:\\LANGER DATEI*.TEXT", &hd, 0, &ff,
         sizeof(ff), &n, 0L), 0);
    DosFindClose(hd);
    hd = HDIR_CREATE;
    n = 1;
    soll("  passt nicht", DosFindFirst("C:\\LANGER DATEI*.TXT", &hd, 0, &ff,
         sizeof(ff), &n, 0L), 18);
    hd = HDIR_CREATE;
    n = 1;
    soll("DosFindFirst C:\\CONFIG.*", DosFindFirst("C:\\CONFIG.*", &hd, 0, &ff,
         sizeof(ff), &n, 0L), 0);
    DosFindClose(hd);
}

/* CD: die Groesse kennt die 5.x nicht (Umgebung CDKB = es liegt eine drin) */
static void voll(void)
{
    USHORT i;
    FSALLOCATE fa;
    char *cd = getenv("CDKB");
    if (cd)
        for (i = 4; i < 9; i++)
            if (!DosQFSInfo(i, 1, (PBYTE)&fa, sizeof(fa)) && !fa.cUnitAvail) {
                soll("DosQFSInfo CD in KB", fa.cUnit * fa.cSectorUnit / 2, 0);
                break;
            }
}

/* ---- Programme --------------------------------------------------------- */
static void programme(void)
{
    static char f[80];
    static char a[60];
    RESULTCODES r, r2;
    PID p, kind1;
    USHORT a2, n;
    HFILE h, h2;

    memcpy(a, "OS2DUR\0W 1500 11\0", 18);
    DosExecPgm(f, sizeof(f), EXEC_ASYNCRESULT, a, 0L, &r, selbst);
    kind1 = r.codeTerminate;
    memcpy(a, "OS2DUR\0W 700 22\0", 17);
    DosExecPgm(f, sizeof(f), EXEC_ASYNCRESULT, a, 0L, &r, selbst);
    soll("DosCWait zweites Kind", DosCwait(0, 0, &r2, &p, r.codeTerminate), 0);
    soll("  Rueckgabe", r2.codeResult, 22);
    soll("DosCWait erstes Kind", DosCwait(0, 0, &r2, &p, kind1), 0);
    soll("  sein Kind", p, kind1);
    soll("  Rueckgabe", r2.codeResult, 11);

    DosMkDir("C:\\MIT LEER", 0L);
    DosOpen(selbst, &h, &a2, 0L, 0, 1, 0x40, 0L);
    DosOpen("C:\\MIT LEER\\KIND.EXE", &h2, &a2, 0L, 0, 0x12, 0x42, 0L);
    while (!DosRead(h, b, sizeof(b), &n) && n)
        DosWrite(h2, b, n, &a2);
    DosClose(h);
    DosClose(h2);
    memcpy(a, "KIND\0W 10 33\0", 14);
    r.codeResult = 0;
    soll("DosExecPgm Name mit Leerzeichen", DosExecPgm(f, sizeof(f), EXEC_SYNC, a, 0L, &r,
         "C:\\MIT LEER\\KIND.EXE"), 0);
    soll("  Rueckgabe", r.codeResult, 33);
    DosDelete("C:\\MIT LEER\\KIND.EXE", 0L);
    DosRmDir("C:\\MIT LEER", 0L);
}

/* ---- Zeit -------------------------------------------------------------- */
static void zeit(void)
{
    SEL g, l;
    ULONG z;
    ULONG far *ms;

    DosGetInfoSeg(&g, &l);
    ms = MAKEP(g, 4);
    z = *ms;
    DosSleep(300L);
    DosGetInfoSeg(&g, &l);
    z = *ms - z;
    soll("Infosegment zaehlt Millisekunden", z >= 280 && z <= 900, 1);
}

/* ---- Meldungen, Bildschirm --------------------------------------------- */
static void bild(void)
{
    static CHAR FAR *iv[1];
    static struct { USHORT cb, type, first, c[16]; } pal;
    USHORT n = 99, a;

    iv[0] = "ABCDE";
    memset(b, 0, sizeof(b));
    soll("DosInsMessage", DosInsMessage(iv, 1, "x%1y", 4, b, 20, &n), 0);
    soll("  Laenge", n, 7);
    n = 99;
    soll("DosInsMessage zu kurz", DosInsMessage(iv, 1, "x%1y", 4, b, 4, &n), 316);
    soll("  Laenge", n, 4);
    VioSetAnsi(0, 0);
    VioGetAnsi(&a, 0);
    soll("VioGetAnsi aus", a, 0);
    VioSetAnsi(1, 0);
    VioGetAnsi(&a, 0);
    soll("VioGetAnsi an", a, 1);
    pal.cb = 6 + 32;
    pal.type = 0;
    pal.first = 0;
    memset(pal.c, 0xEE, sizeof(pal.c));
    VioGetState(&pal, 0);
    soll("VioGetState Palette", pal.c[15], 0x3F);
}

/* ---- Maus --------------------------------------------------------------- */
static void maus(void)
{
    HMOU h;
    MOUEVENTINFO e;
    PTRLOC p, p0;
    USHORT m = 0x54, nw = 0, i, drueck = 0, los = 0;    /* nur Tasten      */
    if (MouOpen(0L, &h)) {
        printf("keine Maus\n");
        return;
    }
    MouGetPtrPos(&p0, h);
    MouSetEventMask(&m, h);
    printf("bereit\n");
    fflush(stdout);
    for (i = 0; i < 80; i++) {
        DosSleep(100L);
        MouGetPtrPos(&p, h);
        if (p.row != p0.row || p.col != p0.col)
            break;
    }
    soll("MouGetPtrPos folgt", i < 80, 1);
    for (i = 0; i < 80 && !los; i++) {
        DosSleep(100L);
        for (;;) {
            MouReadEventQue(&e, &nw, h);
            if (!e.fs && !e.time)
                break;
            if (e.fs & 4)
                drueck = 1;
            else if (drueck && !e.fs)
                los = 1;
        }
    }
    soll("Druck", drueck, 1);
    soll("Loslassen", los, 1);
    MouClose(h);
}

int main(int argc, char **argv)
{
    char *e;
    if (argc > 3 && argv[1][0] == 'W') {
        DosSleep(atol(argv[2]));
        return atoi(argv[3]);
    }
    selbst = argv[0];
    for (e = argc > 1 ? argv[1] : "DVPQB"; *e; e++)
        switch (*e) {
        case 'D': dateien(); break;
        case 'V': voll(); break;
        case 'P': programme(); break;
        case 'Q': zeit(); break;
        case 'B': bild(); break;
        case 'M': maus(); break;
        }
    printf("%d Werte, %d falsch\n", zahl, bad);
    return bad;
}
