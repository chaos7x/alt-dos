/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OS2NEU.EXE - Pruefprogramm der OS/2-1.x-Schicht, Stufe 5 (docs/OS2-1X.md):
 * Named Pipes, Zeitgeber, Meldungsdatei, Umgebung und Suche bei DosExecPgm,
 * DosSetVec, DosSub*, die *2-Aufrufe. Watcom, Laufzeit fuer OS/2 1.x.
 *
 *   OS2NEU        alles ohne Tastatur, Ende "n Fehler"
 *   OS2NEU PZMXVD einzelne Teile: Pipes, Zeitgeber, Meldungen, Starten,
 *                 Ausnahmen, Sonstiges
 *   OS2NEU S      Strg+C druecken: DosHoldSignal und Quittieren
 *   OS2NEU K      (Kind von selbst: gibt Umgebung NEU und Argumente aus)
 */
#define INCL_BASE
#include <os2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>

/* Named Pipes: Werte, die in den Kopfdateien von Watcom fehlen */
#define NP_ACCESS_INBOUND    0
#define NP_ACCESS_DUPLEX     2
#define NP_NOWAIT            0x8000
#define NP_WAIT              0
#define NP_END_SERVER        0x4000
#define NP_TYPE_MESSAGE      0x0400
#define NP_READMODE_MESSAGE  0x0100
#define NP_CONNECTED         3
typedef struct { USHORT cbpipe, cbmessage; } AVAILDATA;

static int bad;

static void soll(const char *w, unsigned ist, unsigned s)
{
    if (ist != s) {
        printf("%-28s FEHLER: %u statt %u\n", w, ist, s);
        bad++;
    } else
        printf("%-28s ok\n", w);
    fflush(stdout);                     /* falls danach etwas abstuerzt    */
}

static void text(const char *w, const char *ist, const char *s)
{
    if (strcmp(ist, s)) {
        printf("%-28s FEHLER: \"%s\" statt \"%s\"\n", w, ist, s);
        bad++;
    } else
        printf("%-28s ok\n", w);
    fflush(stdout);                     /* falls danach etwas abstuerzt    */
}

/* ---- Named Pipes ------------------------------------------------------- */
static HFILE hp;
static char st1[4096], st2[4096];
static USHORT drc[8];

static void __far diener(void)
{
    static char b[64];
    USHORT n, i;
    drc[0] = DosConnectNmPipe(hp);
    while ((drc[1] = DosRead(hp, b, sizeof(b), &n)) == 0 && n) {
        for (i = 0; i < n; i++)
            b[i] ^= 0x20;
        drc[2] = DosWrite(hp, b, n, &i);
    }
    drc[3] = DosDisConnectNmPipe(hp);
    drc[4] = DosConnectNmPipe(hp);
    drc[5] = DosRead(hp, b, sizeof(b), &n);
    drc[6] = DosWrite(hp, "lange antwort", 13, &i);
    DosRead(hp, b, sizeof(b), &n);
    DosClose(hp);
    drc[7] = 1;
    DosExit(EXIT_THREAD, 0);
}

static void pipes(void)
{
    static char b[80];
    static struct { USHORT o, i; UCHAR max, cur, len; char name[40]; } pi;
    AVAILDATA av;
    HFILE h2, h3;
    HFILE f;
    USHORT n, st, act;
    TID t;

    soll("DosMakeNmPipe", DosMakeNmPipe("\\PIPE\\OS2NEU", &hp, NP_ACCESS_DUPLEX,
         NP_WAIT | NP_TYPE_MESSAGE | NP_READMODE_MESSAGE | 2, 512, 512, 200L), 0);
    soll("DosMakeNmPipe 2", DosMakeNmPipe("\\PIPE\\OS2NEU", &h2, NP_ACCESS_DUPLEX,
         NP_NOWAIT | NP_TYPE_MESSAGE | 2, 512, 512, 200L), 0);
    soll("DosMakeNmPipe zu viele", DosMakeNmPipe("\\PIPE\\OS2NEU", &h3, NP_ACCESS_DUPLEX,
         2, 512, 512, 200L), ERROR_PIPE_BUSY);
    soll("DosMakeNmPipe Instanz 0", DosMakeNmPipe("\\PIPE\\X", &h3, 2, 0, 512, 512, 200L),
         ERROR_INVALID_PARAMETER);
    soll("QNmPHandState", DosQNmPHandState(hp, &st), 0);
    soll("  Wert", st, NP_END_SERVER | NP_TYPE_MESSAGE | NP_READMODE_MESSAGE | 2);
    soll("QNmPHandState 2", DosQNmPHandState(h2, &st), 0);
    soll("  Wert", st, NP_NOWAIT | NP_END_SERVER | NP_TYPE_MESSAGE | 2);
    soll("QNmPipeInfo", DosQNmPipeInfo(hp, 1, (PBYTE)&pi, sizeof(pi)), 0);
    soll("  Instanzen", pi.max * 256 + pi.cur, 2 * 256 + 2);
    text("  Name", pi.name, "\\PIPE\\OS2NEU");
    soll("Kunde vor CONNECT", DosOpen("\\PIPE\\OS2NEU", &f, &act, 0L, 0, 1, 0x42, 0L),
         ERROR_PIPE_BUSY);
    soll("Kunde falscher Name", DosOpen("\\PIPE\\GIBTSNICHT", &f, &act, 0L, 0, 1, 0x42, 0L),
         ERROR_FILE_NOT_FOUND);
    soll("DosWaitNmPipe Vorgabe", DosWaitNmPipe("\\PIPE\\OS2NEU", 0L), ERROR_SEM_TIMEOUT);
    soll("DosWaitNmPipe fehlt", DosWaitNmPipe("\\PIPE\\GIBTSNICHT", 10L), ERROR_FILE_NOT_FOUND);
    soll("Read getrennt", DosRead(h2, b, 5, &n), ERROR_PIPE_NOT_CONNECTED);
    soll("Connect NOWAIT", DosConnectNmPipe(h2), ERROR_PIPE_NOT_CONNECTED);

    soll("Kunde an NOWAIT", DosOpen("\\pipe\\os2neu", &f, &act, 0L, 0, 1, 0x42, 0L), 0);
    soll("Connect NOWAIT 2", DosConnectNmPipe(h2), 0);
    soll("Read NOWAIT leer", DosRead(h2, b, 5, &n), ERROR_NO_DATA);
    DosWrite(f, "eins", 4, &n);
    DosWrite(f, "zwei", 4, &n);
    soll("Peek", DosPeekNmPipe(h2, b, 2, &n, (PUSHORT)&av, &st), 0);
    soll("  da", av.cbpipe, 8);
    soll("  Nachricht", av.cbmessage, 4);
    soll("  gelesen", n, 2);
    soll("  Zustand", st, NP_CONNECTED);
    soll("Read als Bytes", DosRead(h2, b, 80, &n), 0);
    soll("  beide Nachrichten", n, 8);
    soll("SetNmPHandState", DosSetNmPHandState(h2, NP_READMODE_MESSAGE), 0);
    DosWrite(f, "nachricht", 9, &n);
    soll("Read zu kurz", DosRead(h2, b, 4, &n), ERROR_MORE_DATA);
    soll("Read Rest", DosRead(h2, b, 40, &n), 0);
    soll("  Laenge", n, 5);
    DosClose(f);
    soll("Read nach Close", DosRead(h2, b, 4, &n), 0);
    soll("  Ende", n, 0);
    soll("Write nach Close", DosWrite(h2, b, 4, &n), ERROR_BROKEN_PIPE);
    soll("DosDisConnectNmPipe", DosDisConnectNmPipe(h2), 0);
    DosClose(h2);

    DosCreateThread(diener, &t, st1 + sizeof(st1));
    soll("DosWaitNmPipe", DosWaitNmPipe("\\PIPE\\OS2NEU", 2000L), 0);
    soll("Kunde", DosOpen("\\PIPE\\OS2NEU", &f, &act, 0L, 0, 1, 0x42, 0L), 0);
    soll("Transact als Bytes", DosTransactNmPipe(f, "abc", 3, b, 40, &n), ERROR_BAD_PIPE);
    soll("SetNmPHandState Kunde", DosSetNmPHandState(f, NP_READMODE_MESSAGE), 0);
    soll("DosTransactNmPipe", DosTransactNmPipe(f, "abc", 3, b, 40, &n), 0);
    b[n < 79 ? n : 0] = 0;
    text("  Antwort", b, "ABC");
    DosClose(f);
    soll("DosCallNmPipe zu kurz", DosCallNmPipe("\\PIPE\\OS2NEU", "x", 1, b, 5, &n, 2000L),
         ERROR_MORE_DATA);
    soll("  Laenge", n, 5);
    for (n = 0; n < 50 && !drc[7]; n++)
        DosSleep(20L);
    soll("Diener fertig", drc[7], 1);
    soll("  Connect", drc[0] + drc[4], 0);
    soll("  Read/Write", drc[1] + drc[2] + drc[5] + drc[6], 0);
    soll("  DisConnect", drc[3], 0);

    soll("nur zum Diener", DosMakeNmPipe("\\PIPE\\EINWEG", &hp, NP_ACCESS_INBOUND,
         NP_NOWAIT | 1, 512, 512, 0L), 0);
    DosConnectNmPipe(hp);
    soll("  Kunde liest", DosOpen("\\PIPE\\EINWEG", &f, &act, 0L, 0, 1, 0x40, 0L),
         ERROR_ACCESS_DENIED);
    DosDisConnectNmPipe(hp);
    DosConnectNmPipe(hp);
    soll("  Kunde schreibt", DosOpen("\\PIPE\\EINWEG", &f, &act, 0L, 0, 1, 0x41, 0L), 0);
    soll("  Diener schreibt", DosWrite(hp, "x", 1, &n), ERROR_ACCESS_DENIED);
    DosClose(f);
    DosClose(hp);
}

/* ---- Zeitgeber --------------------------------------------------------- */
static void zeit(void)
{
    HSYSSEM s;
    HTIMER t;
    ULONG ram = 0;
    int i;

    DosCreateSem(1, &s, "\\SEM\\OS2NEU");
    DosSemSet(s);
    soll("DosTimerAsync", DosTimerAsync(100L, (HSEM)s, &t), 0);
    soll("  zu frueh", DosSemWait(s, 20L), ERROR_SEM_TIMEOUT);
    soll("  abgelaufen", DosSemWait(s, 1000L), 0);
    soll("DosTimerStop vorbei", DosTimerStop(t), 326);
    soll("DosTimerStart", DosTimerStart(50L, (HSEM)s, &t), 0);
    for (i = 0; i < 3; i++) {
        DosSemSet(s);
        soll("  Takt", DosSemWait(s, 1000L), 0);
    }
    soll("DosTimerStop", DosTimerStop(t), 0);
    DosSemSet(s);
    soll("  steht", DosSemWait(s, 150L), ERROR_SEM_TIMEOUT);
    soll("RAM-Semaphore", DosTimerAsync(100L, (HSEM)&ram, &t), 323);
    DosCloseSem(s);
}

/* ---- Meldungen --------------------------------------------------------- */
static void meldung(void)
{
    static char b[200];
    static CHAR FAR *iv[2];
    USHORT n;

    soll("DosGetMessage", DosGetMessage(iv, 0, b, sizeof(b), 2, "OSO001.MSG", &n), 0);
    b[n] = 0;
    printf("  %s", b);
    soll("  Kennung", memcmp(b, "SYS0002: ", 9), 0);
    iv[0] = "PROG.EXE";
    soll("DosGetMessage %1", DosGetMessage(iv, 1, b, sizeof(b), 193, "OSO001.MSG", &n), 0);
    b[n] = 0;
    printf("  %s", b);
    soll("  eingesetzt", memcmp(b, "SYS0193: PROG.EXE ", 18), 0);
    soll("zu kurz", DosGetMessage(iv, 0, b, 12, 2, "OSO001.MSG", &n), ERROR_MR_MSG_TOO_LONG);
    soll("Luecke", DosGetMessage(iv, 0, b, sizeof(b), 7, "OSO001.MSG", &n), ERROR_MR_MID_NOT_FOUND);
    soll("Nummer fehlt", DosGetMessage(iv, 0, b, sizeof(b), 9999, "OSO001.MSG", &n), ERROR_MR_MID_NOT_FOUND);
    soll("Datei fehlt", DosGetMessage(iv, 0, b, sizeof(b), 1, "NIX.MSG", &n), ERROR_MR_UN_ACC_MSGF);
    soll("keine Meldungsdatei", DosGetMessage(iv, 0, b, sizeof(b), 1, "C:\\CONFIG.SYS", &n),
         ERROR_MR_INV_MSGF_FORMAT);
    fflush(stdout);
    DosPutMessage(1, n, b);
}

/* ---- Programme starten ------------------------------------------------- */
static void starten(const char *selbst)
{
    static char f[80], big[1200], lang[200], sp[128];
    static char tilde[] = "neu=ab c\0PATH=C:\\\0";
    RESULTCODES r;
    const char *p = strrchr(selbst, '\\');

    fflush(stdout);
    soll("Exec eigene Umgebung", DosExecPgm(f, sizeof(f), EXEC_SYNC, "OS2NEU\0K eins zwei\0",
         tilde, &r, (PSZ)selbst), 0);
    soll("  Rueckgabe", r.codeResult, 42);
    soll("Exec geerbt", DosExecPgm(f, sizeof(f), EXEC_SYNC, "OS2NEU\0K eins zwei\0", 0L, &r,
         (PSZ)selbst), 0);
    soll("  Rueckgabe", r.codeResult, 43);
    DosMkDir("C:\\NEUTMP", 0L);
    DosCopy((PSZ)selbst, "C:\\NEUTMP\\NEUKIND.EXE", 1, 0L);
    soll("Exec ohne Pfad fehlt", DosExecPgm(f, sizeof(f), EXEC_SYNC, "NEUKIND\0K eins zwei\0",
         0L, &r, "NEUKIND.EXE"), 2);
    text("  Fehlername", f, "NEUKIND.EXE");
    memset(big, 'X', sizeof(big));
    big[1] = '=';
    big[1198] = big[1199] = 0;
    soll("Umgebung zu gross", DosExecPgm(f, sizeof(f), EXEC_SYNC, 0L, big, &r, (PSZ)selbst), 10);
    memcpy(lang, "OS2NEU\0", 7);
    memset(lang + 7, 'y', 150);
    soll("Argumente zu lang", DosExecPgm(f, sizeof(f), EXEC_SYNC, lang, 0L, &r, (PSZ)selbst), 24);
    soll("DosSearchPath", DosSearchPath(1, "C:\\DOS;C:\\NEUTMP", "NEUKIND.EXE", (PBYTE)sp,
         sizeof(sp)), 0);
    text("  gefunden", sp, "C:\\NEUTMP\\NEUKIND.EXE");
    soll("DosSearchPath PATH", DosSearchPath(3, "PATH", "MEM.EXE", (PBYTE)sp, sizeof(sp)), 0);
    text("  gefunden", sp, "C:\\DOS\\COMMAND\\MEM.EXE");
    soll("Exec ueber PATH", DosExecPgm(f, sizeof(f), EXEC_SYNC, "MEM\0/?\0", 0L, &r, "MEM.EXE"), 0);
    DosDelete("C:\\NEUTMP\\NEUKIND.EXE", 0L);
    DosRmDir("C:\\NEUTMP", 0L);
    (void)p;
}

/* ---- Ausnahmen --------------------------------------------------------- */
static jmp_buf jb;
static void __far __loadds teilen(void)
{
    longjmp(jb, 1);
}

static volatile int null, ueber;
static void __interrupt __far __loadds into_h(void)
{
    ueber++;
}

static void overflow(void);
#pragma aux overflow = 0xB0 0x7F 0x04 0x7F 0xCE __modify [__ax];   /* add al, 7F; into */

static void ausnahme(void)
{
    PFN alt, x;
    int i;
    soll("DosSetVec", DosSetVec(0, (PFN)teilen, &alt), 0);
    for (i = 0; i < 2; i++)
        if (!setjmp(jb)) {
            null = 5 / null;
            soll("Division durch 0", 0, 1);
        } else
            soll("Division durch 0", 0, 0);
    soll("DosSetVec zurueck", DosSetVec(0, alt, &x), 0);
    soll("  voriger", x == (PFN)teilen, 1);
    DosSetVec(4, (PFN)into_h, &alt);
    overflow();
    soll("INTO", ueber, 1);
    DosSetVec(4, alt, &x);
    soll("DosSetVec 13", DosSetVec(13, (PFN)teilen, &alt), ERROR_INVALID_PARAMETER);
}

/* ---- Segmente unterteilen, Namen --------------------------------------- */
static void diverses(void)
{
    SEL s;
    USHORT a, b, c, n;
    static char d[80];
    static FILEFINDBUF ff;
    HDIR hd = HDIR_CREATE;
    HFILE f;
    UCHAR k;
    PULONG pl;

    DosAllocSeg(1000, &s, 0);
    soll("DosSubSet", DosSubSet(s, 1, 1000), 0);
    soll("DosSubAlloc", DosSubAlloc(s, &a, 100), 0);
    soll("DosSubAlloc", DosSubAlloc(s, &b, 200), 0);
    soll("DosSubAlloc", DosSubAlloc(s, &c, 692), 0);
    soll("DosSubAlloc voll", DosSubAlloc(s, &n, 4), 311);
    soll("DosSubFree", DosSubFree(s, b, 200), 0);
    soll("DosSubFree doppelt", DosSubFree(s, b, 200), 312);
    soll("DosSubFree", DosSubFree(s, a, 100), 0);
    soll("DosSubAlloc am Stueck", DosSubAlloc(s, &a, 300), 0);
    DosReallocSeg(2000, s);
    soll("DosSubSet groesser", DosSubSet(s, 0, 2000), 0);
    soll("DosSubAlloc", DosSubAlloc(s, &b, 1000), 0);
    DosFreeSeg(s);

    DosEditName(1, "BRIEF.TXT", "*.BAK", (PBYTE)d, sizeof(d));
    text("DosEditName *.BAK", d, "BRIEF.BAK");
    DosEditName(1, "BRIEF.TXT", "??X*.?", (PBYTE)d, sizeof(d));
    text("DosEditName ??X*.?", d, "BRXEF.T");
    soll("DosCopy", DosCopy("C:\\CONFIG.SYS", "C:\\OS2NEU.TMP", 0, 0L), 0);
    soll("DosCopy vorhanden", DosCopy("C:\\CONFIG.SYS", "C:\\OS2NEU.TMP", 0, 0L), ERROR_FILE_EXISTS);
    n = 1;
    soll("DosFindFirst2", DosFindFirst2("C:\\OS2NEU.TMP", &hd, 0, &ff, sizeof(ff), &n, 1, 0L), 0);
    text("  Name", ff.achName, "OS2NEU.TMP");
    DosFindClose(hd);
    soll("DosOpen2", DosOpen2("C:\\OS2NEU.TMP", &f, &a, 0L, 0, 1, 0x20, 0L, 0L), 0);
    soll("DosQFHandState", DosQFHandState(f, &a), 0);
    soll("  Wert", a, 0x20);
    DosClose(f);
    DosDelete("C:\\OS2NEU.TMP", 0L);
    soll("DosDevConfig", DosDevConfig(&k, 3, 0), 0);
    printf("  Koprozessor %u\n", k);
    soll("DosAllocHuge", DosAllocHuge(0, 1000, &s, 0, 0), 0);
    soll("DosReallocHuge", DosReallocHuge(0, 60000U, s), 0);
    pl = MAKEP(s, 59990U);
    *pl = 1;
    soll("  nutzbar", (unsigned)*pl, 1);
    DosFreeSeg(s);
}

/* ---- Strg+C ------------------------------------------------------------ */
static volatile int sig, inh;
static void __far __pascal __loadds strgc(USHORT arg, USHORT s)
{
    (void)arg; (void)s;
    sig++;
    inh = 1;
}

static void signale(void)
{
    PFNSIGHANDLER alt;
    USHORT akt;
    int i;
    DosSetSigHandler((PFNSIGHANDLER)strgc, &alt, &akt, SIGA_ACCEPT, SIG_CTRLC);
    DosHoldSignal(HLDSIG_DISABLE);
    printf("Strg+C (gehalten) ...\n");
    fflush(stdout);
    for (i = 0; i < 30; i++)
        DosSleep(100L);
    soll("gehalten", sig, 0);
    DosHoldSignal(HLDSIG_ENABLE);
    soll("zugestellt", sig, 1);
    printf("Strg+C (nicht quittiert) ...\n");
    fflush(stdout);
    for (i = 0; i < 30; i++)
        DosSleep(100L);
    soll("wartet", sig, 1);
    DosSetSigHandler(0, 0L, 0L, SIGA_ACKNOWLEDGE, SIG_CTRLC);
    soll("nach dem Quittieren", sig, 2);
}

int main(int argc, char **argv)
{
    char *e;
    if (argc > 1 && argv[1][0] == 'K') {
        e = getenv("NEU");
        printf("  Kind: NEU=%s, %d Argumente, letztes %s\n", e ? e : "-", argc - 1,
               argv[argc - 1]);
        return e && !strcmp(e, "ab c") ? 42 : 43;
    }
    if (argc > 1 && argv[1][0] == 'S') {
        signale();
        printf("%d Fehler\n", bad);
        return bad;
    }
    e = argc > 1 ? argv[1] : "PZMXVD";      /* einzelne Teile         */
    for (; *e; e++)
        switch (*e) {
        case 'P': pipes(); break;
        case 'Z': zeit(); break;
        case 'M': meldung(); break;
        case 'X': starten(argv[0]); break;
        case 'V': ausnahme(); break;
        case 'D': diverses(); break;
        }
    printf("%d Fehler\n", bad);
    return bad;
}
