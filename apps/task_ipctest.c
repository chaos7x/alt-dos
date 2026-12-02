/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * IPCTEST.EXE - Test fuer 6.5 Stufe 7 (docs/FAPI-IPC.md):
 *
 *   IPCTEST          Zeitgeber, Warteschlangen (auch aus einem Thread und
 *                    einem zweiten Programm), Prioritaeten
 *   IPCTEST W        (vom Selbsttest gestartet) \QUEUES\IPCTEST oeffnen
 *                    und zwei Eintraege schreiben
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

#define STK 512
static unsigned stk[3][STK];
static char args[FAPI_ARGLEN];
static struct fapi_sem sm;
static struct fapi_timer tm;
static struct fapi_queue q, w;
static struct fapi_prty pr;
static volatile unsigned long ca, cb;
static volatile unsigned char stop;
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

/* Thread: nach 200 ms in die Schlange schreiben */
static void writer(void)
{
    static struct fapi_queue x;
    DosSleep(200);
    x.hq = q.hq;
    x.request = 77;
    x.len = 5;
    x.data = (unsigned long)(void __far *)"Hallo";
    x.prty = 0;
    DosQueue(QUEUE_WRITE, &x, 0);
    DosExitThread(0);
}

static void spin_a(void) { while (!stop) ca++; DosExitThread(0); }
static void spin_b(void) { while (!stop) cb++; DosExitThread(0); }

static void timers(void)
{
    unsigned t0, dt, i;
    res("Semaphore anlegen", DosCreateSem(&sm, "\\SEM\\IPCTEST"), 0);
    sm.ms = 3000;
    DosSemSet(&sm);
    tm.ms = 300;
    tm.sem = sm.sem;
    t0 = DosQTicks();
    res("Zeitgeber einmal (300 ms)", DosTimer(TIMER_ASYNC, &tm), 0);
    res("Semaphore frei", DosSemWait(&sm), 0);
    dt = DosQTicks() - t0;
    res("nach 280-400 ms", dt >= 28 && dt <= 40, 1);
    tm.ms = 100;
    t0 = DosQTicks();
    res("Zeitgeber alle 100 ms", DosTimer(TIMER_START, &tm), 0);
    for (i = 0; i < 5; i++) {
        DosSemSet(&sm);
        if (DosSemWait(&sm))
            break;
    }
    dt = DosQTicks() - t0;
    res("fuenfmal", i, 5);
    res("in 450-650 ms", dt >= 45 && dt <= 65, 1);
    res("anhalten", DosTimer(TIMER_STOP, &tm), 0);
    res("nochmal anhalten", DosTimer(TIMER_STOP, &tm), FAPI_ERROR);
    DosSemSet(&sm);
    sm.ms = 300;
    res("danach still", DosSemWait(&sm), FAPI_ERR_TIMEOUT);
    tm.sem = 0x12345678UL;
    res("RAM-Semaphore abgelehnt", DosTimer(TIMER_ASYNC, &tm), FAPI_ERROR);
}

static void queues(void)
{
    static const unsigned char ord[3][3] = { { 1, 2, 3 }, { 3, 2, 1 }, { 2, 3, 1 } };
    static const char *nm[3] = { "\\QUEUES\\FIFO", "\\QUEUES\\LIFO", "\\queues\\prio" };
    unsigned k, i, ok, e1;
    for (k = 0; k < 3; k++) {
        q.order = (unsigned char)k;
        res(k == 0 ? "FIFO anlegen" : k == 1 ? "LIFO anlegen" : "PRIORITY anlegen",
            DosQueue(QUEUE_CREATE, &q, nm[k]), 0);
        for (i = 1; i <= 3; i++) {
            q.request = i;
            q.prty = (unsigned char)(i == 2 ? 9 : i == 3 ? 5 : 0);
            q.data = i;
            DosQueue(QUEUE_WRITE, &q, 0);
        }
        res("  drei Eintraege", DosQueue(QUEUE_QUERY, &q, 0), 3);
        q.elem = 0;
        DosQueue(QUEUE_PEEK, &q, 0);
        e1 = q.elem;
        DosQueue(QUEUE_PEEK, &q, 0);
        res("  zweiter beim Blick", q.request, ord[k][1]);
        q.elem = e1;
        q.ms = 0;
        for (i = 0, ok = 0; i < 3; i++) {
            if (DosQueue(QUEUE_READ, &q, 0) == 0 && q.request == ord[k][i])
                ok++;
            q.elem = 0;
        }
        res("  Reihenfolge", ok, 3);
        res("  leer, ohne Warten", DosQueue(QUEUE_READ, &q, 0), FAPI_ERR_AGAIN);
        res("  schliessen", DosQueue(QUEUE_CLOSE, &q, 0), 0);
    }
    q.order = QUE_FIFO;
    res("\\QUEUES\\IPCTEST anlegen", DosQueue(QUEUE_CREATE, &q, "\\QUEUES\\IPCTEST"), 0);
    res("doppelt", DosQueue(QUEUE_CREATE, &w, "\\QUEUES\\IPCTEST"), FAPI_ERR_EXIST);
    q.ms = 300;
    q.elem = 0;
    res("leer, 300 ms warten", DosQueue(QUEUE_READ, &q, 0), FAPI_ERR_TIMEOUT);
    if (start(writer, 0) >= 0xFF00u)    /* 5.x: keine Threads           */
        puts("Thread schreibt: uebersprungen (keine Threads)\n");
    else {
        q.ms = 0xFFFFFFFFUL;
        res("Thread schreibt, Lesen wartet", DosQueue(QUEUE_READ, &q, 0), 0);
        res("  Kennwort", q.request, 77);
        res("  Daten", q.len == 5 && *(char __far *)q.data == 'H', 1);
    }
    DosExecPgm("IPCTEST.EXE W", EXEC_BG);
    for (i = 0; i < 2; i++) {
        q.ms = 5000;
        q.elem = 0;
        if (DosQueue(QUEUE_READ, &q, 0) || q.request != 100 + i)
            break;
    }
    res("zweites Programm schreibt", i, 2);
    res("Schreiber ist ein anderer Prozess", q.pid != DosThreadSelf(), 1);
}

static void prios(void)
{
    unsigned a, b, v;
    pr.id = 0xFFFF;
    res("eigene Prioritaet normal/0", DosGetPrty(&pr), PRTYC_REGULAR << 8);
    stop = 0;
    a = start(spin_a, 1);
    if (a >= 0xFF00u) {                 /* 5.x: keine Threads           */
        puts("Prioritaeten der Threads: uebersprungen (keine Threads)\n");
        goto out;
    }
    b = start(spin_b, 2);
    pr.scope = PRTYS_THREAD;
    pr.cls = PRTYC_IDLE;
    pr.delta = 0;
    pr.id = a;
    res("Thread A Leerlauf", DosSetPrty(&pr), 0);
    DosSleep(1000);
    stop = 1;
    DosSleep(100);
    res("A kaum gerechnet (B normal)", ca < (cb >> 4), 1);
    stop = 0;
    ca = cb = 0;
    a = start(spin_a, 1);
    b = start(spin_b, 2);
    pr.id = a;
    pr.cls = PRTYC_REGULAR;
    pr.delta = 10;
    DosSetPrty(&pr);
    v = DosGetPrty(&pr);
    res("A normal, Stufe 10", v, PRTYC_REGULAR << 8 | 10);
    DosSleep(1000);
    stop = 1;
    DosSleep(100);
    res("A rechnet, B wartet", cb < (ca >> 4), 1);
out:
    pr.id = 0xFFFF;
    pr.scope = PRTYS_PROCESS;
    pr.cls = 0;
    pr.delta = -40;
    res("Stufe ausserhalb", DosSetPrty(&pr), FAPI_ERROR);
    (void)b;
}

void main(void)
{
    char *p;
    DosGetArgs(args);
    p = skip(args);
    if ((*p | 0x20) == 'w') {           /* zweites Programm: schreiben   */
        unsigned i;
        if (DosQueue(QUEUE_OPEN, &w, "\\QUEUES\\IPCTEST"))
            DosExit(1);
        for (i = 0; i < 2; i++) {
            w.request = 100 + i;
            w.len = 0;
            w.data = 0;
            w.prty = 0;
            DosQueue(QUEUE_WRITE, &w, 0);
        }
        DosExit(0);
    }
    timers();
    queues();
    prios();
    puts(bad ? "\nIPCTEST: Fehler\n" : "\nIPCTEST: alles OK\n");
    DosExit(bad ? 1 : 0);
}
