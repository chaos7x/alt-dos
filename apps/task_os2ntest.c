/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OS2NTEST.EXE - Test der OS/2-Namen fuer FAPI-Programme (apps/fapios2.h,
 * 6.6): Fernpuffer, DosChgFilePtr, Datei-Info ueber das Handle
 * (FAPI_FHINFO), DosMakePipe, DosDupHandle, DosScanEnv, EXEC_PID und
 * DosCWait (FAPI_CWAIT), Fehlertabelle FAPI_OS2ERR.
 *
 *   OS2NTEST         Selbsttest
 *   OS2NTEST K n     (vom Selbsttest gestartet) nach n * 100 ms mit n enden
 */
#include <i86.h>
#include "fapi.h"
#include "fapios2.h"
#include "util.h"

static char args[FAPI_ARGLEN];
static unsigned bad;

static void res(const char *what, unsigned got, unsigned want)
{
    puts(what);
    puts(got == want ? ": OK\n" : ": FEHLER, Ergebnis ");
    if (got != want) {
        put_num(got, 0, 0);
        puts(" statt ");
        put_num(want, 0, 0);
        puts("\n");
        bad++;
    }
}

#define BIG     40000U
#define TDATE   ((20 << 9) | (1 << 5) | 1)      /* 1.1.2000             */
#define TTIME   (12 << 11)                      /* 12:00                 */

static void files(void)
{
    static const char nm[] = "OS2NTEST.TMP";
    unsigned a = DosAllocSeg(BIG), b = DosAllocSeg(BIG), h, n, i, ok;
    unsigned char __far *pa = MK_FP(a, 0), __far *pb = MK_FP(b, 0);
    unsigned long pos;
    struct os2_filestatus fs;
    if (FAPI_FAILED(a) || FAPI_FAILED(b)) {
        res("Speicher", 1, 0);
        return;
    }
    for (i = 0; i < BIG; i++)
        pa[i] = (unsigned char)(i * 7 + (i >> 8));
    h = DosCreate(nm);
    res("anlegen", FAPI_FAILED(h), 0);
    res("DosWriteFar 40000", DosWriteFar(h, pa, BIG, &n), 0);
    res("  geschrieben", n, BIG);
    res("DosChgFilePtr Ende", DosChgFilePtr(h, 0, 2, &pos), 0);
    res("  Lage", (unsigned)pos, BIG);
    res("DosChgFilePtr Anfang", DosChgFilePtr(h, 0, 0, &pos), 0);
    res("DosReadFar 40000", DosReadFar(h, pb, BIG, &n), 0);
    for (ok = 1, i = 0; i < BIG; i++)
        if (pa[i] != pb[i])
            ok = 0;
    res("  gelesen gleich", n == BIG && ok, 1);
    fs.fdateLastWrite = TDATE;
    fs.ftimeLastWrite = TTIME;
    res("DosSetFileInfo", DosSetFileInfo(h, 1, &fs, sizeof(fs)), 0);
    res("DosQFileInfo", DosQFileInfo(h, 1, &fs, sizeof(fs)), 0);
    res("  Datum vorgemerkt", fs.fdateLastWrite == TDATE && fs.ftimeLastWrite == TTIME, 1);
    res("  Groesse", (unsigned)fs.cbFile, BIG);
    DosClose(h);
    h = DosOpen(nm);
    res("wieder oeffnen", FAPI_FAILED(h), 0);
    fs.fdateLastWrite = 0;
    res("DosQFileInfo", DosQFileInfo(h, 1, &fs, sizeof(fs)), 0);
    res("  Datum nach dem Schliessen", fs.fdateLastWrite == TDATE && fs.ftimeLastWrite == TTIME, 1);
    DosClose(h);
    DosDelete(nm);
    res("FAPI_OS2ERR(EXIST)", FAPI_OS2ERR(FAPI_ERR_EXIST, 0), 80);
    DosFreeSeg(a);
    DosFreeSeg(b);
}

static void handles(void)
{
    unsigned r, w, d = 0xFFFF, n;
    char *v;
    struct os2_filestatus fs;
    res("DosMakePipe", DosMakePipe(&r, &w, 512), 0);
    res("Datei-Info einer Pipe", DosQFileInfo(r, 1, &fs, sizeof(fs)), 6);
    res("DosDupHandle neu", DosDupHandle(w, &d), 0);
    res("  ueber das Doppel schreiben", DosWrite(d, "abc", 3), 3);
    res("  lesen", DosRead(r, args, 3), 3);
    DosClose(d);
    DosClose(w);
    DosClose(r);
    res("DosScanEnv PATH", DosScanEnv("PATH", &v), 0);
    for (n = 0; v[n]; n++)
        ;
    res("  Wert nicht leer", n > 0, 1);
    res("DosScanEnv unbekannt", DosScanEnv("GIBTSNIX", &v), 203);
}

static void kids(void)
{
    unsigned r, pid, got = 0;
    unsigned short rc[2];
    r = DosExecPgm("OS2NTEST.EXE K 7", EXEC_BG | EXEC_PID);
    res("EXEC_PID", (r & 0xFF00) == EXEC_PIDRET, 1);
    pid = r & ~EXEC_PIDRET;
    res("DosCWait warten", DosCWait(0, DCWW_WAIT, rc, &got, 0), 0);
    res("  PID", got, pid);
    res("  Rueckgabewert", rc[1], 7);
    res("  normal beendet", rc[0], 0);
    res("DosCWait ohne Kind", DosCWait(0, DCWW_NOWAIT, rc, &got, 0), 128);
    r = DosExecPgm("OS2NTEST.EXE K 3", EXEC_BG | EXEC_PID);
    pid = r & ~EXEC_PIDRET;
    res("DosCWait laeuft noch", DosCWait(0, DCWW_NOWAIT, rc, &got, pid), 129);
    res("DosCWait auf PID", DosCWait(0, DCWW_WAIT, rc, &got, pid), 0);
    res("  Rueckgabewert", rc[1], 3);
    res("DosCWait falsche PID", DosCWait(0, DCWW_WAIT, rc, &got, pid), 303);
    r = DosExecPgm("OS2NTEST.EXE K 2", EXEC_BG);
    res("ohne EXEC_PID wie bisher", r, 0);
    DosSleep(400);
}

void main(void)
{
    unsigned i, n;
    DosGetArgs(args);
    for (i = 0; args[i] == ' '; i++)
        ;
    if ((args[i] | 0x20) == 'k') {
        for (n = 0, i++; args[i] == ' '; i++)
            ;
        while (args[i] >= '0' && args[i] <= '9')
            n = n * 10 + args[i++] - '0';
        DosSleep(n * 100);
        DosExit(n);
    }
    files();
    handles();
    kids();
    puts(bad ? "OS2NTEST: Fehler gefunden\n" : "OS2NTEST: alles OK\n");
    DosExit(bad ? 1 : 0);
}
