/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * THRTEST.EXE - Test fuer Threads (FAPI_THREAD, 6.5 Stufe 6):
 *
 *   THRTEST          Selbsttest: zwei Threads zaehlen unter einer RAM-
 *                    Semaphore, gemeinsame Handles, Verzeichnis und
 *                    Segmente, Anhalten/Fortsetzen, 287 je Thread
 *   THRTEST W        Thread wartet ewig auf eine Semaphore, der erste
 *                    endet -> der ganze Prozess endet (TASKMAN /L leer)
 *   THRTEST X        ein Thread ruft DosExit -> ganzer Prozess, ERRORLEVEL 7
 *   THRTEST E        Ausnahme (#GP) in einem Thread -> Prozess abgebrochen
 *   THRTEST Q        nur auf eine Taste warten (Gegenprobe ohne Threads)
 *   THRTEST K        Threads rechnen, der erste wartet auf eine Taste -
 *                    Strg+C oder TASKMAN beendet alles
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

#define STK 512                         /* Worte je Thread               */
static unsigned stk[3][STK];
static char args[FAPI_ARGLEN];
static unsigned long mtx, done;         /* RAM-Semaphoren                */
static struct fapi_sem sm, sd;
static volatile unsigned count, spin, ended;
static unsigned fh, seg, bad;
static volatile unsigned char fpu_bad;

/* 287-Befehle als Bytes (wie FPUTEST) */
void f_init(void);
#pragma aux f_init = 0x9B 0xDB 0xE3;            /* FINIT                 */
void f_one(void);
#pragma aux f_one = 0xD9 0xE8;                  /* FLD1                  */
void f_inc(void);
#pragma aux f_inc = 0xD9 0xE8 0xDE 0xC1;        /* FLD1, FADDP st1,st    */
void f_istp(unsigned *p);
#pragma aux f_istp = 0xDF 0x1F 0x9B parm [bx];  /* FISTP word [bx], FWAIT */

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

static unsigned start(void (*fn)(void), int k)
{
    struct fapi_thread t;
    t.ip = (unsigned)fn;
    t.cs = 0;
    t.sp = (unsigned)&stk[k][STK];
    t.ss = 0;
    t.ds = 0;
    return DosCreateThread(&t);
}

/* zwei Zaehler: je 500 Runden unter der Semaphore, dazwischen Yield */
static void counter(void)
{
    struct fapi_sem m;
    unsigned i, v;
    m.sem = (unsigned long)(void __far *)&mtx;
    m.ms = 0xFFFFFFFFUL;
    for (i = 0; i < 500; i++) {
        DosSemRequest(&m);
        v = count;
        if ((i & 7) == 0)
            DosYield();                 /* andere duerfen dazwischen     */
        count = v + 1;
        DosSemClear(&m);
    }
    m.sem = (unsigned long)(void __far *)&done;
    if (++ended == 2)
        DosSemClear(&m);
    DosExitThread(0);
}

/* gemeinsame Handles, Verzeichnis, Segmente */
static void sharer(void)
{
    static const char t[] = "vom Thread\r\n";
    struct fapi_sem m;
    DosWrite(fh, t, sizeof(t) - 1);
    DosChDir("\\");
    seg = DosAllocSeg(1024);
    if (seg != FAPI_ERROR)
        *(unsigned char __far *)MK_FP(seg, 10) = 0x5A;
    m.sem = (unsigned long)(void __far *)&done;
    DosSemClear(&m);
    DosExitThread(0);
}

static void spinner(void)
{
    for (;;)
        spin++;
}

/* 287: 1 + 1 + ... in jedem Thread mit eigenem Stand */
static void fpuer(void)
{
    unsigned n, i;
    f_init();
    f_one();
    for (i = 0; i < 3000; i++) {
        f_inc();
        if ((i & 63) == 0)
            DosYield();
    }
    f_istp(&n);
    if (n != 3001)
        fpu_bad = 1;
    ended++;
    DosExitThread(0);
}

static void waiter(void)
{
    struct fapi_sem m;
    m.sem = (unsigned long)(void __far *)&mtx;
    m.ms = 0xFFFFFFFFUL;
    DosSemWait(&m);                     /* kommt nie                     */
    DosExitThread(0);
}

static void exiter(void)
{
    DosSleep(300);
    DosExit(7);
}

static void faulter(void)
{
    DosSleep(300);
    *(unsigned char __far *)MK_FP(0x1234, 0) = 1;   /* #GP               */
    DosExitThread(0);
}

static void selftest(void)
{
    unsigned a, b, c, s0, s1;
    char cw[FAPI_CURDIRLEN];
    struct fapi_sem m;

    m.sem = (unsigned long)(void __far *)&done;
    m.ms = 60000UL;                     /* unter Last (zwei Rechner daneben) */
    DosSemSet(&m);
    a = start(counter, 0);
    b = start(counter, 1);
    res("zwei Threads anlegen", a < 256 && b < 256 && a != b, 1);
    res("Zustand laeuft", DosThreadState(a) != 0, 1);
    res("beide fertig", DosSemWait(&m), 0);
    res("Summe unter der Semaphore", count, 1000);
    DosSleep(100);
    res("Thread beendet", DosThreadState(a) | DosThreadState(b), 0);

    fh = DosCreate("\\THRTEST.TXT");
    DosChDir("\\DOS");
    DosSemSet(&m);
    a = start(sharer, 0);
    res("Thread fuer Handles", a < 256, 1);
    res("fertig", DosSemWait(&m), 0);
    DosClose(fh);
    DosQCurDir(cw);
    res("Verzeichnis gemeinsam (Stamm)", cw[2] == '\\' && cw[3] == 0, 1);
    res("Segment des Threads lesbar", seg != FAPI_ERROR &&
        *(unsigned char __far *)MK_FP(seg, 10) == 0x5A, 1);
    res("Segment freigeben", DosFreeSeg(seg), 0);
    fh = DosOpen("\\THRTEST.TXT");
    res("Datei des Threads", DosRead(fh, cw, 20), 12);
    DosClose(fh);
    DosDelete("\\THRTEST.TXT");

    c = start(spinner, 2);
    DosSleep(100);
    res("anhalten", DosSuspendThread(c), 0);
    res("Zustand angehalten", DosThreadState(c), 4);
    s0 = spin;
    DosSleep(200);
    s1 = spin;
    res("steht still", s1 == s0, 1);
    res("fortsetzen", DosResumeThread(c), 0);
    DosSleep(200);
    res("laeuft weiter", spin != s1, 1);
    res("eigenen Thread anhalten", DosSuspendThread(DosThreadSelf()), FAPI_ERROR);
    DosSuspendThread(c);

    ended = 0;
    a = start(fpuer, 0);
    b = start(fpuer, 1);
    while (ended < 2)
        DosSleep(50);
    res("287 je Thread", !fpu_bad, 1);
    puts(bad ? "\nTHRTEST: Fehler\n" : "\nTHRTEST: alles OK\n");
    DosExit(bad ? 1 : 0);               /* beendet auch den Spinner      */
}

void main(void)
{
    char *p;
    DosGetArgs(args);
    p = skip(args);
    sm.sem = (unsigned long)(void __far *)&mtx;
    switch (*p | 0x20) {
    case 'w':
        sm.ms = 0;
        DosSemSet(&sm);
        start(waiter, 0);
        start(spinner, 1);
        puts("THRTEST W: zwei Threads laufen, der erste endet\n");
        DosSleep(500);
        DosExit(0);
    case 'x':
        start(exiter, 0);
        for (;;)
            DosSleep(1000);
    case 'e':
        start(faulter, 0);
        for (;;)
            DosSleep(1000);
    case 'q':                           /* (Gegenprobe ohne Threads)    */
        KbdCharIn();
        DosExit(0);
    case 'k':
        start(spinner, 0);
        start(spinner, 1);
        puts("THRTEST K: zwei Threads rechnen - Strg+C beendet\n");
        KbdCharIn();
        DosExit(0);
    }
    (void)sd;
    selftest();
}
