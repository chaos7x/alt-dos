/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OS2DUR.EXE - Pruefprogramm der OS/2-1.x-Schicht zur Fehlerdurchsicht vom
 * 31.12.2026 (docs/OS2-1X.md "Durchsicht"): Zeiger hinter dem Dateiende,
 * lange Namen, Stammverzeichnis, volle Diskette, Threads und ihre Nummern,
 * Warten mit zwei Threads, Vererben, Bildschirm. Aufruf und Datentraeger:
 * tests/durchsicht/kern/os2.sh.
 *   OS2DUR        alles ausser Maus und Thread-Wettlauf
 *   OS2DUR T      3000 Threads nacheinander, jeder fragt seine Nummer
 *   OS2DUR M      Maus: wartet 8 s auf Bewegung und Taste
 *   OS2DUR W ms n (Kind) wartet und endet mit n;  OS2DUR H h (Kind) Pipe-Handle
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
static BYTE st1[4096], st2[4096];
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

/* Diskette in A: mit rund 100 KB Platz, CD in dem Laufwerk, das keine
   512-Byte-Sektoren hat (Groesse in KB als Argument der Umgebung CDKB) */
static void voll(void)
{
    USHORT a, n, i;
    HFILE h;
    FSALLOCATE fa;
    char *cd = getenv("CDKB");
    if (DosQFileMode("A:\\", &a, 0L))
        printf("ohne Diskette: ausgelassen\n");
    else {
        DosOpen("C:\\DURG.TMP", &h, &a, 300000L, 0, 0x12, 0x42, 0L);
        DosClose(h);
        DosDelete("A:\\ZIEL.TMP", 0L);
        soll("DosCopy volle Diskette", DosCopy("C:\\DURG.TMP", "A:\\ZIEL.TMP", 1, 0L), 112);
        soll("  kein halbes Ziel", DosQFileMode("A:\\ZIEL.TMP", &a, 0L), 2);
        DosCopy("C:\\CONFIG.SYS", "A:\\ZIEL.TMP", 1, 0L);
        DosOpen("A:\\ZIEL.TMP", &h, &a, 0L, 0, 1, 0x40, 0L);
        n = (USHORT)groesse(h);
        DosClose(h);
        soll("DosCopy anhaengen, voll", DosCopy("C:\\DURG.TMP", "A:\\ZIEL.TMP", 2, 0L), 112);
        DosOpen("A:\\ZIEL.TMP", &h, &a, 0L, 0, 1, 0x40, 0L);
        soll("  Ziel wie vorher", groesse(h), n);
        DosClose(h);
        DosDelete("A:\\ZIEL.TMP", 0L);
        DosDelete("C:\\DURG.TMP", 0L);
    }
    if (cd)
        for (i = 4; i < 9; i++)
            if (!DosQFSInfo(i, 1, (PBYTE)&fa, sizeof(fa)) && !fa.cUnitAvail) {
                soll("DosQFSInfo CD in KB", fa.cUnit * fa.cSectorUnit / 2, atol(cd));
                break;
            }
}

/* ---- Programme --------------------------------------------------------- */
static volatile USHORT w_rc, w_err, w_da;
static PID kind1;

static void __far warter(void)
{
    RESULTCODES r;
    PID p;
    w_err = DosCwait(0, 0, &r, &p, kind1);
    w_rc = r.codeResult;
    w_da = p == kind1;
    DosExit(EXIT_THREAD, 0);
}

static void programme(void)
{
    static char f[80];
    static char a[60];
    RESULTCODES r, r2;
    HFILE hp;
    PID p;
    TID t;
    USHORT i;

    memcpy(a, "OS2DUR\0W 1500 11\0", 18);
    DosExecPgm(f, sizeof(f), EXEC_ASYNCRESULT, a, 0L, &r, selbst);
    kind1 = r.codeTerminate;
    memcpy(a, "OS2DUR\0W 700 22\0", 17);
    DosExecPgm(f, sizeof(f), EXEC_ASYNCRESULT, a, 0L, &r, selbst);
    DosCreateThread(warter, &t, st1 + sizeof(st1));
    DosSleep(100L);
    soll("DosCWait zweites Kind", DosCwait(0, 0, &r2, &p, r.codeTerminate), 0);
    soll("  Rueckgabe", r2.codeResult, 22);
    for (i = 0; i < 40 && !w_da; i++)
        DosSleep(100L);
    soll("DosCWait im Thread", w_err, 0);
    soll("  sein Kind", w_da, 1);
    soll("  Rueckgabe", w_rc, 11);

    DosMakeNmPipe("\\PIPE\\OS2DUR", &hp, 2, 0x8001, 512, 512, 0L);
    sprintf(a, "OS2DUR%cH %u%c", 0, hp, 0);
    DosExecPgm(f, sizeof(f), EXEC_SYNC, a, 0L, &r, selbst);
    soll("Pipe-Handle geerbt", r.codeResult, 1);
    DosClose(hp);
    DosMakeNmPipe("\\PIPE\\OS2DUR", &hp, 0x82, 0x8001, 512, 512, 0L);
    sprintf(a, "OS2DUR%cH %u%c", 0, hp, 0);
    DosExecPgm(f, sizeof(f), EXEC_SYNC, a, 0L, &r, selbst);
    soll("  mit NOINHERIT nicht", r.codeResult, 0);
    DosClose(hp);

    DosMkDir("C:\\MIT LEER", 0L);
    DosCopy(selbst, "C:\\MIT LEER\\KIND.EXE", 1, 0L);
    memcpy(a, "KIND\0W 10 33\0", 14);
    r.codeResult = 0;
    soll("DosExecPgm Name mit Leerzeichen", DosExecPgm(f, sizeof(f), EXEC_SYNC, a, 0L, &r,
         "C:\\MIT LEER\\KIND.EXE"), 0);
    soll("  Rueckgabe", r.codeResult, 33);
    DosDelete("C:\\MIT LEER\\KIND.EXE", 0L);
    DosRmDir("C:\\MIT LEER", 0L);
}

/* ---- Threads, Warteschlangen, Zeit ------------------------------------- */
static HQUEUE q1, q2;
static volatile USHORT q_req, q_err = 0xFFFF;
static volatile ULONG zaehl;
static volatile USHORT ende;
static PIDINFO tp;

static void __far leser(void)
{
    ULONG res;
    USHORT cb;
    PVOID d;
    BYTE pr;
    DosGetPID(&tp);
    q_err = DosReadQueue(q1, &res, &cb, (PVOID)&d, 0, DCWW_WAIT, &pr, 0L);
    q_req = (USHORT)(res >> 16);
    DosExit(EXIT_THREAD, 0);
}

static void __far laeufer(void)
{
    while (!ende)
        zaehl++;
    DosExit(EXIT_THREAD, 0);
}

static void threads(void)
{
    TID t;
    USHORT i, cb, el = 0;
    ULONG res, z;
    PVOID d;
    BYTE pr;
    PIDINFO pi;
    SEL g, l;
    ULONG far *ms;

    DosCreateQueue(&q1, 0, "\\QUEUES\\DUR1");
    DosCreateQueue(&q2, 0, "\\QUEUES\\DUR2");
    DosCreateThread(leser, &t, st1 + sizeof(st1));
    DosSleep(100L);
    DosGetPID(&pi);
    soll("PID im Thread", tp.pid, pi.pid);
    soll("  TID im Thread", tp.tid, t);
    soll("  TID hier", pi.tid, 1);
    DosWriteQueue(q2, 55, 3, (PBYTE)b, 0);
    soll("DosPeekQueue", DosPeekQueue(q2, &res, &cb, (PVOID)&d, &el, DCWW_NOWAIT, &pr, 0L), 0);
    DosWriteQueue(q1, 77, 3, (PBYTE)b, 0);
    for (i = 0; i < 20 && q_err == 0xFFFF; i++)
        DosSleep(50L);
    soll("DosReadQueue im Thread", q_err, 0);
    soll("  seine Schlange", q_req, 77);
    DosCloseQueue(q1);
    DosCloseQueue(q2);

    DosCreateThread(laeufer, &t, st2 + sizeof(st2));
    DosSleep(50L);
    DosSuspendThread(t);
    z = zaehl;
    DosEnterCritSec();
    DosSleep(50L);
    DosExitCritSec();
    DosSleep(100L);
    soll("DosExitCritSec weckt keinen,", zaehl == z, 1);
    printf("  der schon vorher stand\n");
    DosResumeThread(t);
    DosSleep(100L);
    soll("  DosResumeThread", zaehl != z, 1);
    DosEnterCritSec();
    z = zaehl;
    DosSleep(100L);
    soll("DosEnterCritSec haelt an", zaehl == z, 1);
    DosExitCritSec();
    DosSleep(100L);
    soll("  DosExitCritSec", zaehl != z, 1);
    ende = 1;

    DosGetInfoSeg(&g, &l);
    ms = MAKEP(g, 4);
    z = *ms;
    DosSleep(300L);
    DosGetInfoSeg(&g, &l);
    z = *ms - z;
    soll("Infosegment zaehlt Millisekunden", z >= 280 && z <= 900, 1);
}

static volatile USHORT falsch, lief;
static void __far kurz(void)
{
    PIDINFO p;
    DosGetPID(&p);
    if (p.tid == 1)
        falsch++;
    lief++;
    DosExit(EXIT_THREAD, 0);
}

/* Bis 31.12.2026: lief der neue Thread vor dem Eintrag seiner Nummer, hielt er
   sich fuer den ersten und beendete das ganze Programm. Das Fenster ist nur
   wenige Befehle breit und trifft auch hier selten */
static void wettlauf(void)
{
    static BYTE s[2048];
    USHORT i, n = 0, v;
    TID t;
    printf("Wettlauf ...\n");
    fflush(stdout);
    for (i = 0; i < 3000; i++) {
        v = lief;
        if (DosCreateThread(kurz, &t, s + sizeof(s)))
            continue;
        while (lief == v)
            DosSleep(0L);
        n++;
    }
    soll("Threads nacheinander", n >= 2000, 1);
    soll("  falsche Nummer", falsch, 0);
}

/* ---- Meldungen, Bildschirm --------------------------------------------- */
static void bild(void)
{
    static CHAR FAR *iv[1];
    static struct { USHORT cb, type, first, c[16]; } pal;
    VIOMODEINFO mi;
    USHORT n = 99, a, opt = 1;
    static BYTE zelle[2];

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
    mi.cb = sizeof(mi);
    VioGetMode(&mi, 0);
    n = mi.row;
    VioWrtNCell((PBYTE)"Z\x1F", 1, n - 1, 79, 0);
    soll("VioPopUp", VioPopUp(&opt, 0), 0);
    mi.row = 50;
    a = VioSetMode(&mi, 0);
    if (!a) {
        VioEndPopUp(0);
        mi.row = n;
        VioSetMode(&mi, 0);
        soll("VioEndPopUp nach Zeilenwechsel", 0, 0);
    } else {
        VioEndPopUp(0);
        printf("keine 50 Zeilen: ausgelassen\n");
    }
    a = 2;
    VioReadCellStr((PCH)zelle, &a, n - 1, 79, 0);
    VioScrollUp(0, 0, 0xFFFF, 0xFFFF, 0xFFFF, (PBYTE)" \x07", 0);
    VioSetCurPos(0, 0, 0);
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
    USHORT st;
    if (argc > 3 && argv[1][0] == 'W') {
        DosSleep(atol(argv[2]));
        return atoi(argv[3]);
    }
    if (argc > 2 && argv[1][0] == 'H')
        return DosQNmPHandState(atoi(argv[2]), &st) == 0;
    selbst = argv[0];
    for (e = argc > 1 ? argv[1] : "DVPQB"; *e; e++)
        switch (*e) {
        case 'D': dateien(); break;
        case 'V': voll(); break;
        case 'P': programme(); break;
        case 'Q': threads(); break;
        case 'B': bild(); break;
        case 'T': wettlauf(); break;
        case 'M': maus(); break;
        }
    printf("%d Werte, %d falsch\n", zahl, bad);
    return bad;
}
