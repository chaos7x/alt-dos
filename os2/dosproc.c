/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DOSCALLS.DLL, Stufe 4 der OS/2-1.x-Schicht (docs/OS2-1X.md): Threads,
 * Signale, Abmeldeliste, Semaphoren, Module, gemeinsame Segmente, Pipes.
 * Eigener Code nach der veroeffentlichten Schnittstelle von OS/2 1.x; die
 * FAPI hat alles schon (NK_THREAD, NK_SETSIGHANDLER, NK_SEM,
 * NK_MODULE, NK_SHRSEG, NK_PIPE), hier wird nur uebersetzt.
 *
 * Rueckrufe ins Programm (Signal-Handler, Abmeldeliste) laufen mit
 * DS = SS des Programms: OS/2-1.x-Programme im kleinen, mittleren und
 * grossen Modell haben den Stapel in DGROUP. Die Daten dieser DLL gibt es
 * je Prozess einmal (MULTIPLEDATA); Threads teilen sie.
 */
#include "os2dll.h"

#define ERROR_INVALID_PROCID         303
#define ERROR_TOO_MANY_SEMAPHORES    100
#define ERROR_EXCL_SEM_ALREADY_OWNED 101
#define ERROR_SEM_IS_SET             102
#define ERROR_SEM_OWNER_DIED         105
#define ERROR_INVALID_NAME           123
#define ERROR_MOD_NOT_FOUND          126
#define ERROR_PROC_NOT_FOUND         127
#define ERROR_ALREADY_EXISTS         183
#define ERROR_SEM_NOT_FOUND          187
#define ERROR_INVALID_SIGNAL_NUMBER  209
#define ERROR_BAD_LENGTH             24
#define ERROR_NO_PROC_SLOTS          89
#define ERROR_NOT_OWNER              288

/* Ruft fn (far pascal, zwei Worte) mit DS = ds; rettet DS und BP */
static void call2(void __far *fn, unsigned a1, unsigned a2, unsigned ds);
#pragma aux call2 = \
    0x1E                /* push ds                 */ \
    0x55                /* push bp                 */ \
    0x51                /* push cx    (Segment)    */ \
    0x53                /* push bx    (Offset)     */ \
    0x89 0xE5           /* mov bp, sp              */ \
    0x50                /* push ax    (a1)         */ \
    0x52                /* push dx    (a2)         */ \
    0x8E 0xDE           /* mov ds, si              */ \
    0xFF 0x5E 0x00      /* call far [bp]           */ \
    0x83 0xC4 0x04      /* add sp, 4               */ \
    0x5D                /* pop bp                  */ \
    0x1F                /* pop ds                  */ \
    __parm [__cx __bx] [__ax] [__dx] [__si] \
    __modify [__ax __bx __cx __dx __si __di __es];

/* dasselbe mit einem Wort */
static void call1(void __far *fn, unsigned a1, unsigned ds);
#pragma aux call1 = \
    0x1E 0x55 0x51 0x53 0x89 0xE5 \
    0x50                /* push ax    (a1)         */ \
    0x8E 0xDE 0xFF 0x5E 0x00 0x83 0xC4 0x04 0x5D 0x1F \
    __parm [__cx __bx] [__ax] [__si] \
    __modify [__ax __bx __cx __dx __si __di __es];

/* ---- Threads ---------------------------------------------------------- */

#define NTID 32
static unsigned char tid_tab[NTID];     /* TID - 1 -> FAPI-Nummer + 1      */

/* Threads anlegen, zaehlen und anhalten immer nur einer: wer die Tabelle
   haelt, darf nicht selbst angehalten werden. Die Frist ist fuer eine
   Signalroutine, die ihren eigenen Thread mittendrin unterbricht */
static UCHAR tlock;
UCHAR tl_swap(UCHAR v);
#pragma aux tl_swap = "xchg al, tlock" __parm [__al] __value [__al] __modify []

static void tid_wait(unsigned n)
{
    if (n < 20)
        F(NK_YIELD, 0, 0, 0);
    else
        F(NK_SLEEP, 10, 0, 0);
}

static void tid_lock(void)
{
    unsigned n;
    for (n = 0; tl_swap(1) && n < 200; n++)
        tid_wait(n);
}

#define tid_unlock() tl_swap(0)

static void tid_init(void)
{
    if (!tid_tab[0])
        tid_tab[0] = (UCHAR)(F(NK_THREAD, THREAD_SELF, 0, 0) + 1);
}

USHORT os2_tid(void)
{
    unsigned me = F(NK_THREAD, THREAD_SELF, 0, 0) + 1, i, n;
    for (n = 0; ; n++) {
        for (i = 0; i < NTID; i++)
            if (tid_tab[i] == me)
                return i + 1;
        if (!*(volatile UCHAR *)&tlock || n == 200)
            return 1;                   /* noch kein zweiter Thread        */
        tid_wait(n);                    /* gerade angelegt: die Nummer
                                           traegt der andere noch ein      */
    }
}

/* PID = Platz des ersten Threads + 1. Ohne Tabelle gibt es nur ihn */
USHORT os2_pid(void)
{
    tid_init();
    return tid_tab[0];
}

/* Ruecksprung aus der Thread-Funktion: Thread beenden (bei OS/2 1.x
   soll die Funktion DosExit rufen; Watcom und MS C tun es) */
static void __far __loadds thr_end(void)
{
    F(NK_THREAD, THREAD_EXIT, 0, 0);
}

/* Bei OS/2 1.x beginnt ein Thread mit den Registern dessen, der ihn anlegt
   (nur AX, CS:IP und SS:SP sind neu); _beginthread von Microsoft C 6.0
   uebergibt so die Adresse der Funktion. DOSCREATETHREAD (dosinit.asm) legt
   sie als `regs` auf den Stapel, thr_go holt sie im neuen Thread ab.      */
extern void __far __cdecl thr_go(void);
#define NREG 8                          /* DI SI BP DX CX BX ES DS         */

USHORT __far __pascal __loadds thr_create(PVOID fn, PUSHORT ptid, PBYTE stack, PUSHORT regs)
{
    USHORT __far *sp = (USHORT __far *)stack;
    struct fapi_thread th;
    unsigned r, i, k;
    void (__far *e)(void) = thr_end;
    void (__far *go)(void) = (void (__far *)(void))thr_go;
    tid_init();
    tid_lock();
    for (i = 1; i < NTID && tid_tab[i] &&
         F(NK_THREAD, THREAD_STATE, tid_tab[i] - 1, 0); i++)
        ;
    if (i == NTID) {
        tid_unlock();
        return ERROR_NO_PROC_SLOTS;
    }
    sp[-1] = FP_SEG(e);                 /* Ruecksprung -> thr_end          */
    sp[-2] = FP_OFF(e);
    sp[-3] = FP_SEG(fn);
    sp[-4] = FP_OFF(fn);
    for (k = 0; k < NREG; k++)
        sp[(int)k - 4 - NREG] = regs[k];
    th.ip = FP_OFF(go);
    th.cs = FP_SEG(go);
    th.sp = FP_OFF(stack) - 8 - 2 * NREG;
    th.ss = FP_SEG(stack);
    th.ds = regs[NREG - 1];
    r = FS(NK_THREAD, THREAD_CREATE, LOC(&th), 0);
    if (r >= NK_E_FIRST) {
        tid_unlock();
        return r == NK_E_FULL ? ERROR_NO_PROC_SLOTS : ERROR_INVALID_PARAMETER;
    }
    for (k = 1; k < NTID; k++)          /* Platz eines beendeten Threads   */
        if (tid_tab[k] == r + 1)
            tid_tab[k] = 0;
    *ptid = i + 1;
    tid_tab[i] = (UCHAR)(r + 1);
    tid_unlock();
    return NO_ERROR;
}

static unsigned tid2n(USHORT tid)
{
    if (!tid || tid > NTID || !tid_tab[tid - 1])
        return 0xFFFF;
    return tid_tab[tid - 1] - 1;
}

/* Ein Thread, der gerade im Kernel wartet, haelt an, sobald sein Aufruf
   fertig ist - so auch bei OS/2; DosSuspendThread selbst wartet nicht */
static USHORT suspend(unsigned n)
{
    return F(NK_THREAD, THREAD_SUSPREQ, n, 0) ? 309 : NO_ERROR;
}                                       /* ERROR_INVALID_THREADID          */

USHORT API DOSSUSPENDTHREAD(USHORT tid)
{
    unsigned n = tid2n(tid);
    if (n == 0xFFFF || tid == os2_tid())
        return 309;
    tid_lock();
    n = suspend(n);
    tid_unlock();
    return n;
}

USHORT API DOSRESUMETHREAD(USHORT tid)
{
    unsigned n = tid2n(tid);
    if (n == 0xFFFF || F(NK_THREAD, THREAD_RESUME, n, 0))
        return 309;
    return NO_ERROR;
}

/* kritischer Abschnitt: alle anderen Threads anhalten; wer schon steht
   (DosSuspendThread), bleibt danach stehen */
static unsigned crit;
static UCHAR crit_n[NTID];

USHORT API DOSENTERCRITSEC(void)
{
    unsigned i, st, me = os2_tid();
    tid_lock();
    if (!crit++)
        for (i = 0; i < NTID; i++) {
            crit_n[i] = 0;
            if (tid_tab[i] && i + 1 != me &&
                (st = F(NK_THREAD, THREAD_STATE, tid_tab[i] - 1, 0)) != 0 && st != 4) {
                crit_n[i] = tid_tab[i];
                suspend(tid_tab[i] - 1);
            }
        }
    tid_unlock();
    return NO_ERROR;
}

USHORT API DOSEXITCRITSEC(void)
{
    unsigned i;
    if (!crit)
        return 186;                     /* ERROR_CRITSEC_UNDERFLOW         */
    tid_lock();
    if (!--crit)
        for (i = 0; i < NTID; i++)
            if (crit_n[i])
                F(NK_THREAD, THREAD_RESUME, crit_n[i] - 1, 0);
    tid_unlock();
    return NO_ERROR;
}

/* ---- Abmeldeliste und Ende -------------------------------------------- */

#define NEXIT 16
static void __far *exl[NEXIT];
static unsigned nexl, exiting, exit_code, exit_tc;

/* Abmeldeliste abarbeiten (neueste zuerst) und Prozess beenden. Eine
   Routine endet mit DosExitList(EXLST_EXIT), das landet wieder hier. */
static void run_exit(void)
{
    void __far *f;
    unsigned ds = my_ss();
    while (nexl) {
        f = exl[--nexl];
        call1(f, exit_tc, ds);
    }
    F(NK_EXIT, exit_code, 0, 0);
}

static void do_exit(unsigned code, unsigned tc)
{
    if (!exiting) {
        exiting = 1;
        exit_code = code;
        exit_tc = tc;
    }
    run_exit();
}

USHORT API DOSEXIT(USHORT action, USHORT code)
{
    if (action == 0 && os2_tid() != 1) {        /* EXIT_THREAD             */
        F(NK_THREAD, THREAD_EXIT, code, 0);
        return 0;
    }
    if (action == 0) {
        /* Bei OS/2 1.x laeuft der Prozess ohne seinen ersten Thread weiter,
           bis der letzte endet. Fuer den Kernel ist der erste der Prozess:
           er wartet hier (Beispiele ARGUMENT und DOSEXIT im Toolkit 1.0) */
        unsigned i;
        for (i = 1; i < NTID; i++)
            while (tid_tab[i] && F(NK_THREAD, THREAD_STATE, tid_tab[i] - 1, 0))
                F(NK_SLEEP, 50, 0, 0);
    }
    do_exit(code, 0);                           /* TC_EXIT                 */
    return 0;
}

static void sig_update(void);

USHORT API DOSEXITLIST(USHORT fn, PVOID p)
{
    unsigned i;
    switch (fn & 0xFF) {
    case 1:                                     /* EXLST_ADD               */
        if (nexl == NEXIT)
            return ERROR_NOT_ENOUGH_MEMORY;
        exl[nexl++] = p;
        sig_update();
        return NO_ERROR;
    case 2:                                     /* EXLST_REMOVE            */
        for (i = 0; i < nexl && exl[i] != p; i++)
            ;
        if (i == nexl)
            return ERROR_INVALID_FUNCTION;
        for (nexl--; i < nexl; i++)
            exl[i] = exl[i + 1];
        sig_update();
        return NO_ERROR;
    case 3:                                     /* EXLST_EXIT              */
        if (!exiting)
            return ERROR_INVALID_FUNCTION;
        run_exit();
    }
    return ERROR_INVALID_FUNCTION;
}

/* ---- Signale ---------------------------------------------------------- */
/* OS/2: 1 SIG_CTRLC, 2 SIG_BROKENPIPE, 3 SIG_KILLPROCESS, 4 SIG_CTRLBREAK,
   5-7 Prozessmerker A-C. Die FAPI kennt SIG_BREAK (Strg+C) und
   SIG_SHUTDOWN; Strg+C geht an SIG_CTRLC, sonst SIG_CTRLBREAK, SHUTDOWN
   an SIG_KILLPROCESS. */
#define SIGA_KILL    0
#define SIGA_IGNORE  1
#define SIGA_ACCEPT  2
#define SIGA_ERROR   3
#define SIGA_ACK     4

static void __far *sh_fn[8];
static unsigned char sh_act[8];
/* Der Handler hat das Signal noch nicht quittiert (SIGA_ACKNOWLEDGE), seit-
   dem kam es wieder; DosHoldSignal: Zaehler und zurueckgehaltene FAPI-
   Signale */
static unsigned char sh_busy[8], sh_pend[8];
static unsigned hold, held;

static void sig_tramp(unsigned sig);

static unsigned accepted(unsigned s)
{
    return sh_act[s] == SIGA_ACCEPT && sh_fn[s];
}

/* Anmeldung bei der FAPI nach dem Stand der Tabelle */
static void sig_update(void)
{
    unsigned m = 0;
    if (accepted(1) || accepted(4) || nexl ||
        (sh_act[1] == SIGA_IGNORE && (accepted(3) || nexl)))
        m |= SIG_BREAK;
    if (accepted(3) || nexl)
        m |= SIG_SHUTDOWN;
    if (hold)
        m = SIG_BREAK | SIG_SHUTDOWN;   /* auch die Vorgabe muss warten    */
    if (m)
        F(NK_SETSIGHANDLER, (unsigned)sig_tramp, m, 0);
    else if (sh_act[1] == SIGA_IGNORE || sh_act[1] == SIGA_ERROR)
        F(NK_SETSIGHANDLER, 0, SIG_IGNORE, 0);
    else
        F(NK_SETSIGHANDLER, 0, 0, 0);
}

/* Weiche: der Kernel springt mit AX = Signal hierher (DS = diese DLL,
   Stapel des Programms) und erwartet am Ende NK_SIGRETURN */
static void sig_run(unsigned sig)
{
    unsigned s = 0;
    if (!exiting) {
        if (sig == SIG_BREAK) {
            s = accepted(1) ? 1 : accepted(4) ? 4 : 0;
            if (!s && sh_act[1] != SIGA_IGNORE && sh_act[1] != SIGA_ERROR)
                do_exit(255, 3);        /* TC_KILLPROCESS, wie Strg+C  */
        } else if (sig == SIG_SHUTDOWN) {
            s = accepted(3) ? 3 : 0;
            if (!s)
                do_exit(255, 3);
        }
        if (s && sh_busy[s])
            sh_pend[s] = 1;             /* erst nach dem Quittieren        */
        else if (s) {
            sh_busy[s] = 1;
            call2(sh_fn[s], 0, s, my_ss());
        }
    }
}

unsigned os2_nsig;                      /* zugestellte Signale (DosRead)   */

static void sig_tramp(unsigned sig)
{
    os2_nsig++;
    if (hold)
        held |= sig;
    else
        sig_run(sig);
    F(NK_SIGRETURN, 0, 0, 0);
}

/* 1 = Signale zurueckhalten, 0 = wieder zustellen (zaehlt) */
USHORT API DOSHOLDSIGNAL(USHORT f)
{
    unsigned s;
    if (f > 1)
        return ERROR_INVALID_PARAMETER;
    if (f) {
        if (!hold++)
            sig_update();
        return NO_ERROR;
    }
    if (!hold)
        return ERROR_INVALID_PARAMETER;
    if (!--hold) {
        s = held;
        held = 0;
        sig_update();
        if (s & SIG_SHUTDOWN)
            sig_run(SIG_SHUTDOWN);
        if (s & SIG_BREAK) {
            if (sh_act[1] == 0 && !accepted(1) && !accepted(4))
                do_exit(255, 3);
            sig_run(SIG_BREAK);
        }
    }
    return NO_ERROR;
}

USHORT API DOSSETSIGHANDLER(PVOID fn, PVOID __far *prev, PUSHORT pact,
                            USHORT act, USHORT sig)
{
    if (!sig || sig > 7)
        return ERROR_INVALID_SIGNAL_NUMBER;
    if (act == SIGA_ACK) {              /* das naechste darf kommen        */
        sh_busy[sig] = 0;
        if (sh_pend[sig]) {
            sh_pend[sig] = 0;
            sig_run(sig == 3 ? SIG_SHUTDOWN : SIG_BREAK);
        }
        return NO_ERROR;
    }
    if (act > SIGA_ACK || (act == SIGA_ACCEPT && !fn))
        return ERROR_INVALID_PARAMETER;
    if (prev)
        *prev = sh_fn[sig];
    if (pact)
        *pact = sh_act[sig];
    sh_fn[sig] = act == SIGA_ACCEPT ? fn : 0;
    sh_act[sig] = (UCHAR)act;
    sh_busy[sig] = sh_pend[sig] = 0;
    sig_update();
    return NO_ERROR;
}

USHORT API DOSKILLPROCESS(USHORT action, USHORT pid)
{
    (void)action;
    if (!pid || F(FAPI_PROC, PROC_KILL, pid - 1, 0))
        return ERROR_INVALID_PROCID;
    return NO_ERROR;
}

/* ---- Semaphoren ------------------------------------------------------- */
/* Kennung: RAM-Semaphore = Fernzeiger auf das Doppelwort (wie OS/2),
   Systemsemaphore = Wert aus FAPI SEM_CREATE/OPEN (Selektor 0) */

static struct fapi_sem sm;
static char sname[FAPI_PATHLEN];

static USHORT semerr(unsigned r)
{
    switch (r) {
    case 0:                 return NO_ERROR;
    case 1:                 return ERROR_SEM_OWNER_DIED;
    case NK_E_TIMEOUT:  return ERROR_SEM_TIMEOUT;
    case NK_E_INTR:     return ERROR_INTERRUPT;
    case NK_E_DENIED:   return ERROR_EXCL_SEM_ALREADY_OWNED;
    case NK_E_EXIST:    return ERROR_ALREADY_EXISTS;
    case NK_E_FULL:     return ERROR_TOO_MANY_SEMAPHORES;
    case NK_E_INUSE:    return ERROR_SEM_IS_SET;
    }
    return ERROR_INVALID_HANDLE;
}

static int getname(PSZ s)
{
    unsigned i;
    for (i = 0; i < sizeof(sname); i++)
        if ((sname[i] = s[i]) == 0)
            return 0;
    return 1;
}

/* ---- Zeitgeber: geben eine Systemsemaphore frei ------------------------ */

static USHORT timer(unsigned op, ULONG ms, PVOID sem, PUSHORT ht)
{
    struct fapi_timer tmr;
    unsigned r;
    tmr.ms = ms;
    tmr.sem = (ULONG)sem;
    r = FS(NK_TIMER, op, LOC(&tmr), 0);
    if (r)
        return r == NK_E_FULL ? 324 :   /* ERROR_TS_NOTIMER                */
               323;                     /* ERROR_TS_SEMHANDLE              */
    *ht = tmr.ht;
    return NO_ERROR;
}

USHORT API DOSTIMERASYNC(ULONG ms, PVOID sem, PUSHORT ht)
{
    return timer(TIMER_ASYNC, ms, sem, ht);
}

USHORT API DOSTIMERSTART(ULONG ms, PVOID sem, PUSHORT ht)
{
    return timer(TIMER_START, ms, sem, ht);
}

USHORT API DOSTIMERSTOP(USHORT ht)
{
    struct fapi_timer tmr;
    tmr.ht = ht;
    return FS(NK_TIMER, TIMER_STOP, LOC(&tmr), 0) ? 326 : NO_ERROR;
}                                       /* ERROR_TS_HANDLE                 */

static USHORT semop(unsigned op, PVOID h, LONG ms)
{
    struct fapi_sem s;
    s.sem = (ULONG)h;
    s.ms = (ULONG)ms;
    return semerr(FS(NK_SEM, op, LOC(&s), 0));
}

USHORT API DOSCREATESEM(USHORT noexcl, PULONG ph, PSZ name)
{
    unsigned r;
    if (getname(name))
        return ERROR_INVALID_NAME;
    sm.ms = noexcl ? 0 : SEM_EXCL;
    r = F(NK_SEM, SEM_CREATE, OWN(&sm), OWN(sname));
    if (r == NK_ERROR)
        return ERROR_INVALID_NAME;
    if (!r)
        *ph = sm.sem;
    return semerr(r);
}

USHORT API DOSOPENSEM(PULONG ph, PSZ name)
{
    unsigned r;
    if (getname(name))
        return ERROR_INVALID_NAME;
    r = F(NK_SEM, SEM_OPEN, OWN(&sm), OWN(sname));
    if (r == NK_ERROR)
        return ERROR_SEM_NOT_FOUND;
    if (!r)
        *ph = sm.sem;
    return semerr(r);
}

USHORT API DOSCLOSESEM(PVOID h)          { return semop(SEM_CLOSE, h, 0); }
USHORT API DOSSEMSET(PVOID h)            { return semop(SEM_SET, h, 0); }
USHORT API DOSSEMCLEAR(PVOID h)          { return semop(SEM_CLEAR, h, 0); }
USHORT API DOSSEMWAIT(PVOID h, LONG ms)  { return semop(SEM_WAIT, h, ms); }
USHORT API DOSSEMSETWAIT(PVOID h, LONG ms) { return semop(SEM_SETWAIT, h, ms); }
USHORT API DOSSEMREQUEST(PVOID h, LONG ms) { return semop(SEM_REQUEST, h, ms); }

/* MUXSEMLIST: Anzahl, dann je { Wort 0, Kennung } */
USHORT API DOSMUXSEMWAIT(PUSHORT idx, PVOID list, LONG ms)
{
    USHORT __far *l = (USHORT __far *)list;
    struct fapi_muxsem mx;
    unsigned i, r;
    if (!l[0] || l[0] > FAPI_MUXSEM_MAX)
        return ERROR_INVALID_PARAMETER;
    mx.n = l[0];
    mx.ms = (ULONG)ms;
    for (i = 0; i < mx.n; i++)
        mx.sem[i] = *(ULONG __far *)(l + 2 + i * 3);
    r = FS(NK_SEM, SEM_MUXWAIT, LOC(&mx), 0);
    if (!r)
        *idx = mx.index;
    return semerr(r);
}

/* Schnelle RAM-Semaphore: { cb, pid, tid, cUsage, client, sem } */
struct fsram {
    USHORT cb, pid, tid, use, client;
    ULONG  sem;
};

USHORT API DOSFSRAMSEMREQUEST(PVOID p, LONG ms)
{
    struct fsram __far *f = (struct fsram __far *)p;
    USHORT pid = os2_pid(), tid = os2_tid(), r;
    if (f->use && f->pid == pid && f->tid == tid) {
        f->use++;
        return NO_ERROR;
    }
    r = semop(SEM_REQUEST, &f->sem, ms);
    if (r)
        return r;
    if (!f->sem)                        /* die FAPI nimmt sie mit REQUEST  */
        f->sem = 1;
    f->pid = pid;
    f->tid = tid;
    f->use = 1;
    return NO_ERROR;
}

USHORT API DOSFSRAMSEMCLEAR(PVOID p)
{
    struct fsram __far *f = (struct fsram __far *)p;
    if (!f->use)
        return ERROR_NOT_OWNER;
    if (--f->use)
        return NO_ERROR;
    f->pid = f->tid = 0;
    return semop(SEM_CLEAR, &f->sem, 0);
}

/* ---- Module ----------------------------------------------------------- */

static struct fapi_procaddr pa;
static USHORT hmod;

USHORT API DOSLOADMODULE(PSZ fail, USHORT cbfail, PSZ name, PUSHORT ph)
{
    unsigned r, i;
    if (getname(name))
        return ERROR_INVALID_NAME;
    r = F(NK_MODULE, MODULE_LOAD, OWN(sname), OWN(&hmod));
    if (!r) {
        *ph = hmod;
        return NO_ERROR;
    }
    if (fail && cbfail) {               /* Name des fehlenden Moduls       */
        for (i = 0; i + 1 < cbfail && sname[i]; i++)
            fail[i] = sname[i];
        fail[i] = 0;
    }
    return r == NK_E_FULL ? ERROR_NOT_ENOUGH_MEMORY :
           r == NK_E_DENIED ? ERROR_INVALID_FUNCTION : ERROR_FILE_NOT_FOUND;
}

#pragma aux (__pascal) DOSFREEMODULE API_ES;
USHORT API DOSFREEMODULE(USHORT h)
{
    return F(NK_MODULE, MODULE_FREE, h, 0) ? ERROR_INVALID_HANDLE : NO_ERROR;
}

/* Name als Zeichenkette, "#123" oder Selektor 0 mit der Ordinalzahl */
USHORT API DOSGETPROCADDR(USHORT h, PSZ name, PVOID __far *pfn)
{
    unsigned i, o = 0;
    pa.mod = h;
    pa.name[0] = 0;
    if (!FP_SEG(name))
        o = FP_OFF(name);
    else if (name[0] == '#') {
        for (i = 1; name[i] >= '0' && name[i] <= '9'; i++)
            o = o * 10 + (name[i] - '0');
    } else {
        for (i = 0; i < sizeof(pa.name) - 1 && name[i]; i++)
            pa.name[i] = name[i];
        if (name[i])
            return ERROR_PROC_NOT_FOUND;
        pa.name[i] = 0;
    }
    pa.ord = o;
    if (F(NK_MODULE, MODULE_PROCADDR, OWN(&pa), 0))
        return ERROR_PROC_NOT_FOUND;
    *pfn = MK_FP(pa.sel, pa.off);
    return NO_ERROR;
}

USHORT API DOSGETMODNAME(USHORT h, USHORT cb, PSZ buf)
{
    unsigned i;
    if (F(NK_MODULE, MODULE_NAME, h, OWN(sname)))
        return ERROR_INVALID_HANDLE;
    for (i = 0; sname[i]; i++)
        ;
    if (i >= cb)
        return ERROR_BAD_LENGTH;
    for (i = 0; (buf[i] = sname[i]) != 0; i++)
        ;
    return NO_ERROR;
}

/* ---- Gemeinsame Segmente, Pipes ---------------------------------------- */

static USHORT shrerr(unsigned r, USHORT allg)
{
    return r == NK_E_EXIST ? ERROR_ALREADY_EXISTS :
           r == NK_E_FULL ? ERROR_NOT_ENOUGH_MEMORY : allg;
}

USHORT API DOSALLOCSHRSEG(USHORT size, PSZ name, PSEL sel)
{
    unsigned r;
    if (getname(name))
        return ERROR_INVALID_NAME;
    r = F(NK_SHRSEG, SHRSEG_ALLOC, size, OWN(sname));
    if (r >= NK_E_FIRST)
        return shrerr(r, ERROR_INVALID_NAME);
    *sel = r;
    return NO_ERROR;
}

USHORT API DOSGETSHRSEG(PSZ name, PSEL sel)
{
    unsigned r;
    if (getname(name))
        return ERROR_INVALID_NAME;
    r = F(NK_SHRSEG, SHRSEG_GET, 0, OWN(sname));
    if (r >= NK_E_FIRST)
        return shrerr(r, ERROR_FILE_NOT_FOUND);
    *sel = r;
    return NO_ERROR;
}

USHORT API DOSGIVESEG(USHORT sel, USHORT pid, PSEL rsel)
{
    unsigned r;
    if (!pid)
        return ERROR_INVALID_PROCID;
    r = F(NK_SHRSEG, SHRSEG_GIVE, sel, pid - 1);
    if (r >= NK_E_FIRST)
        return shrerr(r, ERROR_INVALID_PARAMETER);
    *rsel = r;
    return NO_ERROR;
}

/* DosGiveSeg hat den Selektor beim Empfaenger schon eingetragen */
USHORT API DOSGETSEG(USHORT sel)
{
    (void)sel;
    return NO_ERROR;
}

static unsigned pp[2];

USHORT API DOSMAKEPIPE(PUSHORT rd, PUSHORT wr, USHORT size)
{
    unsigned r;
    (void)size;
    r = F(NK_PIPE, OWN(pp), 0, 0);
    if (r)
        return os2_err(r, ERROR_TOO_MANY_OPEN_FILES);
    hnew(*rd = pp[0], 0);
    hnew(*wr = pp[1], 0);
    return NO_ERROR;
}
