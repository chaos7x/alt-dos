/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Pruefprogramm Stufe 4 der OS/2-1.x-Schicht (docs/OS2-1X.md): Threads,
 * Semaphoren, Module, gemeinsame Segmente, Pipe, Abmeldeliste, Strg+C,
 * Maus. Uebersetzt mit Open Watcom fuer OS/2 1.x:
 *   wcl -bt=os2 -l=os2 -i=$WATCOM/h/os21x tests/os2/os2thr.c
 * Jede Zeile nennt den Aufruf und das Ergebnis.
 */
#define INCL_DOS
#define INCL_SUB
#include <os2.h>
#include <stdio.h>
#include <string.h>

static ULONG ramsem, done;
static ULONG cnt;
static DOSFSRSEM fs;
static BYTE stk1[1024], stk2[1024];
static volatile USHORT gotsig;
static MUXSEMLIST mx;

static void FAR thread1(void)
{
    USHORT i;
    for (i = 0; i < 100; i++) {
        DosFSRamSemRequest(&fs, -1L);
        cnt++;
        DosFSRamSemClear(&fs);
    }
    DosSemClear(&ramsem);
    DosExit(EXIT_THREAD, 0);
}

static void FAR thread2(void)           /* endet mit Ruecksprung           */
{
    USHORT i;
    for (i = 0; i < 100; i++) {
        DosFSRamSemRequest(&fs, -1L);
        cnt++;
        DosFSRamSemClear(&fs);
    }
    DosSemClear(&done);
}

static void PASCAL FAR onexit(USHORT tc)
{
    printf("Abmeldeliste tc %u\n", tc);
    fflush(stdout);
    DosExitList(EXLST_EXIT, 0);
}

static void PASCAL FAR onsig(USHORT arg, USHORT sig)
{
    (void)arg;
    gotsig = sig;
    DosSetSigHandler(0, 0, 0, SIGA_ACKNOWLEDGE, sig);
}

void main(int argc, char **argv)
{
    TID t1, t2;
    USHORT rc, idx, h, i;
    HSYSSEM sys;
    HMODULE mod;
    PFN fn, fn2;
    char name[128];
    SEL sel, sel2;
    HFILE rd, wr;
    char buf[16];
    PFNSIGHANDLER prev;
    USHORT pact;
    PIDINFO pi;

    DosGetPID(&pi);
    printf("PID %u TID %u\n", pi.pid, pi.tid);
    DosSemSet(&ramsem);
    DosSemSet(&done);
    rc = DosCreateThread(thread1, &t1, stk1 + sizeof(stk1));
    printf("CreateThread %u tid %u\n", rc, t1);
    rc = DosCreateThread(thread2, &t2, stk2 + sizeof(stk2));
    printf("CreateThread %u tid %u\n", rc, t2);
    rc = DosSemWait(&ramsem, 5000L);
    printf("SemWait %u\n", rc);
    mx.cmxs = 1;
    mx.amxs[0].zero = 0;
    mx.amxs[0].hsem = &done;
    rc = DosMuxSemWait(&idx, &mx, 5000L);
    printf("MuxSemWait %u idx %u\n", rc, idx);
    DosSleep(100);
    printf("Zaehler %lu (200)\n", cnt);
    rc = DosSemWait(&ramsem, 0L);
    printf("SemWait frei %u\n", rc);
    DosSemSet(&ramsem);
    rc = DosSemWait(&ramsem, 200L);
    printf("SemWait Frist %u (121)\n", rc);

    rc = DosCreateSem(1, &sys, "\\SEM\\OS2THR");
    printf("CreateSem %u\n", rc);
    rc = DosSemRequest(sys, 0L);
    printf("SemRequest %u\n", rc);
    rc = DosSemClear(sys);
    printf("SemClear %u\n", rc);
    rc = DosCloseSem(sys);
    printf("CloseSem %u\n", rc);

    rc = DosLoadModule(name, sizeof(name), "VIOCALLS", &mod);
    printf("LoadModule %u\n", rc);
    rc = DosGetProcAddr(mod, "VIOWRTTTY", &fn);
    printf("GetProcAddr Name %u\n", rc);
    rc = DosGetProcAddr(mod, "#19", &fn2);
    printf("GetProcAddr #19 %u gleich %u\n", rc, fn == fn2);
    if (!rc)
        ((USHORT (APIENTRY *)(PCH, USHORT, USHORT))fn)("VioWrtTTY ueber Zeiger\r\n", 24, 0);
    rc = DosGetModName(mod, sizeof(name), name);
    printf("GetModName %u %s\n", rc, rc ? "" : name);
    rc = DosLoadModule(name, sizeof(name), "GIBTSNIX", &mod);
    printf("LoadModule fehlt %u %s\n", rc, name);

    rc = DosAllocShrSeg(256, "\\SHAREMEM\\OS2THR", &sel);
    printf("AllocShrSeg %u\n", rc);
    if (!rc) {
        *(char FAR *)MAKEP(sel, 0) = 'X';
        rc = DosGetShrSeg("\\SHAREMEM\\OS2THR", &sel2);
        printf("GetShrSeg %u '%c'\n", rc, *(char FAR *)MAKEP(sel2, 0));
    }

    rc = DosMakePipe(&rd, &wr, 512);
    printf("MakePipe %u\n", rc);
    DosWrite(wr, "pipe", 5, &i);
    DosRead(rd, buf, 5, &i);
    printf("Pipe %u %s\n", i, buf);

    rc = DosExitList(EXLST_ADD, (PFNEXITLIST)onexit);
    printf("ExitList %u\n", rc);

    rc = DosSetSigHandler(onsig, &prev, &pact, SIGA_ACCEPT, SIG_CTRLC);
    printf("SetSigHandler %u - jetzt Strg+C druecken (5 s)\n", rc);
    fflush(stdout);
    for (i = 0; i < 50 && !gotsig; i++)
        DosSleep(100);
    printf("Signal %u\n", gotsig);

    rc = MouOpen(0, &h);
    printf("MouOpen %u\n", rc);
    if (!rc) {
        USHORT n;
        MouGetNumButtons(&n, h);
        printf("Tasten %u\n", n);
        MouClose(h);
    }
    printf("Ende\n");
    fflush(stdout);
    DosExit(EXIT_PROCESS, 3);
}
