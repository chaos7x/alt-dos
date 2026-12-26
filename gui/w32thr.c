/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Threads eines 32-Bit-Programms (docs/WIN32S.md, "Threads"),
 * Warten und Objekte mit Namen. Die Verwaltung liegt in KERNEL32.DLL
 * (win32/k32thr.c), hier steht, was die Oberflaeche davon wissen muss.
 *
 * Ein Thread belegt wie ein Programm einen Platz (wt[], wt_main[]). Er hat
 * einen eigenen Umschlag im Fenster des Programms (Kopf, TEB, 16-Bit-Stapel)
 * und einen eigenen flachen Stapel; den Raum dafuer merkt KERNEL32.DLL vor.
 *
 * Umgeschaltet wird, wenn ein Thread wartet. Rechnet er, macht der Takt des
 * Kernels (SEG_W32TICK) in KERNEL32.DLL weiter, und die gibt ab - aber nur
 * aus dem Code des Programms und nur ohne offenen Rueckruf (w32env.cb0). Die
 * 16-Bit-Schicht wird also nie unterbrochen und braucht keine Sperren.
 *
 * Modell large mit -zc -zt0 (GXFLAGS): nichts in DGROUP.
 */
#include "w32.h"

DWORD API GetTickCount(void);
WORD API GlobalFree(WORD h);

#define NTHR_PROG 16                    /* Threads je Programm            */
#define THR_STK0  0x2000                /* zu Anfang belegter Stapel      */

static WORD __far th_next;              /* zuletzt vergebener Platz: ein
                                           freier wird nicht gleich wieder
                                           benutzt (Nachrichten unterwegs) */

/* ---- FPU ------------------------------------------------------------------- */
/* Alle Threads teilen sich die FPU von GUI.EXE. Wer freiwillig abgibt, hat
   ihren Stapel leer (Aufrufregeln), nur das Steuerwort gehoert ihm; beim
   Unterbrechen sichert KERNEL32.DLL alles */
static int fpu(void) { return (win_flags() & 0x0400) != 0; }    /* WF_80x87 */
static void fcw_get(WORD FAR *p);
#pragma aux fcw_get = "fnstcw es:[bx]" "fwait" __parm [__es __bx];
static void fcw_set(const WORD FAR *p);
#pragma aux fcw_set = "fldcw es:[bx]" __parm [__es __bx];

/* abgeben; danach gilt wieder das eigene Steuerwort */
static void yield(void)
{
    struct w32env FAR *e = ENV;
    int f = w32_nthr && fpu();
    if (f)
        fcw_get(&e->fcw);
    task_yield_to_main();
    if (f)
        fcw_set(&e->fcw);
}

/* ---- Threads ---------------------------------------------------------------- */
/* Platz zu einer Kennung, nur eigene Threads (und der Hauptthread) */
static int mine(DWORD id)
{
    WORD t = LOWORD(id) - 1;
    return t < NWT && wt[t].used && wt[t].state != WT_DEAD && PROG(t) == own_task() ? (int)t : -1;
}

/* erster Lauf eines Threads: DS = GUI, Stapel = sein Umschlag */
static void __far thr_main(void)
{
    struct w32env FAR *e = ENV;
    DWORD a = e->endv;                  /* von thr_new hier abgelegt      */
    e->endv = 0;
    if (fpu()) {
        e->fcw = 0x027F;                /* wie bei Windows: 53 Bit        */
        fcw_set(&e->fcw);
    }
    w32_call(e->quitv, 1, &a);          /* ThrStart, kehrt nicht zurueck  */
    task_exit(cur_task, 0);
}

static WORD seg32(struct w32env FAR *e, DWORD off, DWORD len)
{
    e->m.off = off;
    e->m.len = len;
    e->m.op = W32M_SEG;
    return fapi_sel(NK_SEGCTL, SELOF(e), SEG_W32MEM, e->dsel, OFFOF(&e->m));
}

static DWORD thr_new(DWORD pn)
{
    struct w32thrnew n;
    struct w32env FAR *p = ENV, FAR *e;
    DWORD FAR *teb;
    WORD FAR *st;
    WORD env, i;
    int t, k = 0, me = own_task();
    GET(pn, &n, sizeof(n));
    for (t = 0; t < NWT; t++)
        k += wt[t].used && wt_main[t] == me + 1;
    for (i = 0, t = th_next; i < NWT; i++) {
        t = (t + 1) % NWT;
        if (!wt[t].used)
            break;
    }
    if (k >= NTHR_PROG || i == NWT)
        return 0;
    if (!w32_mem(p, W32M_COMMIT, n.top - THR_STK0, THR_STK0))
        return 0;
    env = seg32(p, n.env, 0x10000UL);
    if (NK_FAILED(env))
        return 0;
    th_next = t;
    e = MKFP(env, 0);
    fmemset(e, 0, 0x800);               /* Kopf und TEB                   */
    e->fsel = seg32(p, n.env + W32E_TEB, 0x400);
    if (NK_FAILED(e->fsel)) {
        seg_del(env);
        return 0;
    }
    e->dsel = p->dsel;
    e->csel = p->csel;
    e->gds = p->gds;
    e->eret = p->eret;
    e->lin = p->lin;
    e->show = p->show;
    e->cs16 = PENV->cs16;
    e->cs16x = PENV->cs16x;
    e->flat = n.env;
    e->xfb = n.xfer;
    e->stklow = n.low;
    e->stk = n.top - THR_STK0;
    e->esp = e->cb0 = n.top - 16;
    e->cb = 0xFFFFFFFFUL;
    e->quitv = n.entry;
    e->endv = n.param;
    teb = MKFP(env, W32E_TEB);
    teb[0] = 0xFFFFFFFFUL;              /* Ausnahmekette                  */
    teb[1] = n.top;
    teb[2] = e->stk;
    teb[6] = n.env + W32E_TEB;
    teb[8] = me + 1;                    /* Programm, Thread               */
    teb[9] = t + 1;
    teb[W32T_ENV / 4] = env;
    st = MKFP(env, 0xFFE0);             /* erster Einsprung ueber tsw     */
    st[0] = gui_ds;
    st[1] = st[2] = st[3] = 0;
    st[4] = OFFOF((void FAR *)thr_main);
    st[5] = SELOF((void FAR *)thr_main);
    e->sp = 0xFFE0;
    fmemset((void FAR *)&wt[t], 0, sizeof(wt[t]));
    wt[t].used = 1;
    wt[t].poll = GetTickCount();
    wt[t].hinst = wt[me].hinst;
    wt[t].hmod = wt[me].hmod;
    wt[t].dta_s = wt[me].dta_s;
    wt[t].dta_o = wt[me].dta_o;
    wt[t].ss = env;
    wt[t].sp = 0xFFE0;
    fstrncpy(wt[t].name, wt[me].name, 9);
    w32_tenv[t] = env;
    wt_slp[t] = wt_stop[t] = wt_bg[t] = 0;
    wt_main[t] = me + 1;
    wt[t].state = WT_RUN;
    if (!w32_nthr++) {                  /* der erste: Takt an             */
        DWORD a = START->tick;
        fapi_call(NK_SEGCTL, SEG_W32TICK, HIWORD(a), LOWORD(a));
    }
    return t + 1;
}

/* Thread t aufraeumen (krnl.c task_reap), nicht auf seinem Stapel */
void w32_thr_end(int t)
{
    struct w32env FAR *e = MKFP(w32_tenv[t], 0);
    WORD fsel = e->fsel;
    w32_obj_end(t);
    if (e->skb)
        GlobalFree(e->skb);
    if (e->bh)
        GlobalFree(e->bh);
    seg_del(fsel);
    seg_del(SELOF(e));
    w32_tenv[t] = 0;
    if (!--w32_nthr)
        fapi_call(NK_SEGCTL, SEG_W32TICK, 0, 0);
}

/* warten: bis geweckt, bis zur Frist, mit msg auch bis eine Nachricht da ist.
   Der Rufer sieht danach selbst nach, worauf er wartet */
static void nap(DWORD ms, BYTE fl)
{
    int t = cur_task;
    w32_mmsync();
    if (ms) {
        wt_due[t] = GetTickCount() + ms;
        wt_slp[t] = TS_ON | fl | (ms == 0xFFFFFFFFUL ? TS_INF : 0);
    }
    yield();
    wt_slp[t] = 0;
    mm_task(t);                         /* Rueckrufe von waveOut & Co.    */
    w32_mmsync();
}
DWORD __far __cdecl k_Sleep(DWORD ms)
{
    DWORD t = GetTickCount(), d = 0;
    do {
        nap(ms == 0xFFFFFFFFUL ? ms : ms - d, 0);
        d = GetTickCount() - t;
    } while (d < ms);
    return 0;
}

DWORD __far __cdecl w32_Thr(DWORD op, DWORD a, DWORD b)
{
    int t, k;
    struct w32env FAR *e = ENV;
    switch (LOWORD(op)) {
    case W32T_NEW:
        return thr_new(a);
    case W32T_EXIT:
        t = cur_task;
        if (wt_main[t])
            wt[t].state = WT_DEAD;
        else
            task_exit(t, 0);
        task_leave(t);
    case W32T_WAIT:
        nap(a, b ? TS_MSG : 0);
        break;
    case W32T_WAKE:
        if ((t = mine(a)) >= 0)
            wt_slp[t] = 0;
        break;
    case W32T_STOP:
        if (!a) {
            for (k = 0; k < NWT; k++)
                if (k != cur_task && wt[k].used && PROG(k) == own_task())
                    wt_stop[k] = (BYTE)b;
            break;
        }
        if ((t = mine(a)) < 0)
            break;
        wt_stop[t] = (BYTE)b;
        while (t == cur_task && wt_stop[t])
            yield();
        break;
    case W32T_KILL:
        if ((t = mine(a)) >= 0 && wt_main[t] && t != cur_task)
            wt[t].state = WT_DEAD;
        break;
    case W32T_REAP:
        for (k = 0; k < NWT; k++)
            if (k != cur_task && wt[k].used && wt[k].state == WT_DEAD && wt_main[k] == own_task() + 1)
                task_reap(k);
        break;
    case W32T_TICK:
        return e->cb == e->cb0;
    case W32T_YIELD:
        wt_bg[cur_task] = 1;
        yield();
        wt_bg[cur_task] = 0;
        break;
    case W32T_FPU:
        return fpu();
    }
    return 0;
}

/* ---- Objekte mit Namen -------------------------------------------------------- */
/* Ereignis, Mutex, Semaphore ueber alle Programme. Zustandsaenderungen wecken
   alle Wartenden, jeder sieht selbst nach */
#define NOBJ 32
static struct nobj {
    BYTE  type;                         /* 0 = frei                       */
    BYTE  sig, man, lost;               /* lost: Besitzer endete          */
    DWORD cnt, max;
    WORD  own;                          /* Mutex: Platz + 1               */
    char  name[128];
    BYTE  refs[NWT];                    /* Griffe je Programm             */
} __far ob[NOBJ];

static void wake_all(void)
{
    int t;
    for (t = 0; t < NWT; t++)
        wt_slp[t] = 0;
}
static void ob_drop(WORD i)
{
    WORD t;
    for (t = 0; t < NWT; t++)
        if (ob[i].refs[t])
            return;
    ob[i].type = 0;
}
/* Programm t endet: seine Griffe; Thread oder Programm: seine Mutexe */
void w32_obj_end(int t)
{
    WORD i;
    for (i = 0; i < NOBJ; i++) {
        if (!ob[i].type)
            continue;
        if (ob[i].own == t + 1) {
            ob[i].own = 0;
            ob[i].cnt = 0;
            ob[i].lost = 1;
            wake_all();
        }
        if (!wt_main[t] && ob[i].refs[t]) {
            ob[i].refs[t] = 0;
            ob_drop(i);
        }
    }
}
static DWORD ob_open(DWORD a, DWORD b)
{
    struct w32obj o;
    WORD i, f = NOBJ;
    GET(a, &o, sizeof(o));
    o.name[sizeof(o.name) - 1] = 0;
    for (i = 0; i < NOBJ; i++)
        if (!ob[i].type) {
            if (f == NOBJ)
                f = i;
        } else if (!fstrcmp(ob[i].name, o.name)) {
            if (ob[i].type != LOWORD(o.type))
                return 0xFFFF;
            ob[i].refs[own_task()]++;
            return (i + 1) | 0x100;
        }
    if (!b || f == NOBJ)
        return 0;
    fmemset(&ob[f], 0, sizeof(ob[0]));
    ob[f].type = (BYTE)o.type;
    ob[f].sig = (BYTE)o.sig;
    ob[f].man = (BYTE)o.max;            /* Ereignis: bleibt gesetzt       */
    ob[f].cnt = o.cnt;
    ob[f].max = o.max;
    fmemcpy(ob[f].name, o.name, sizeof(o.name));
    ob[f].refs[own_task()] = 1;
    return f + 1;
}
/* Arten wie enum H_* in win32/k32.h */
#define OB_EVENT 4
#define OB_MUTEX 5
#define OB_SEM   6
DWORD __far __cdecl w32_Obj(DWORD op, DWORD a, DWORD b)
{
    struct nobj __far *o;
    WORD me = own_task();
    DWORD r;
    if (LOWORD(op) == W32O_OPEN)
        return ob_open(a, b);
    if (LOWORD(a) >= NOBJ || !(o = &ob[LOWORD(a)])->type)
        return 0xFFFFFFFFUL;
    switch (LOWORD(op)) {
    case W32O_CLOSE:
        if (o->refs[me] && !--o->refs[me])
            ob_drop(LOWORD(a));
        return 0;
    case W32O_DUP:
        o->refs[me]++;
        return 0;
    case W32O_TRY:
        if (o->type == OB_EVENT) {
            r = o->sig;
            if (b && !o->man)
                o->sig = 0;
        } else if (o->type == OB_SEM) {
            r = o->cnt != 0;
            if (r && b)
                o->cnt--;
        } else {
            r = !o->own || o->own == cur_task + 1;
            if (r && b) {
                r += o->lost;
                o->lost = 0;
                o->own = cur_task + 1;
                o->cnt++;
            }
        }
        return r;
    case W32O_SET:
        o->sig = b != 0;
        if (b)
            wake_all();
        if (b == 2) {                   /* PulseEvent: wer jetzt wartet   */
            yield();
            o->sig = 0;
        }
        return 0;
    case W32O_REL:
        r = o->cnt;
        if (o->type == OB_MUTEX) {
            if (o->own != cur_task + 1)
                return 0xFFFFFFFFUL;
            if (!--o->cnt)
                o->own = 0;
        } else {
            if (b > o->max - r)
                return 0xFFFFFFFFUL;
            o->cnt += b;
        }
        wake_all();
        return r;
    }
    return 0;
}

/* ---- wParam mit 32 Bit ---------------------------------------------------------- */
/* Die Schlangen der Oberflaeche haben 16 Bit fuer wParam. Eigene Nachrichten
   (ab WM_USER) tragen darin oft einen Zeiger, vor allem von Thread zu Thread:
   die oberen Haelften warten hier, bis die Nachricht abgeholt ist */
#define NWIDE 64
static struct { HWND h; WORD m, wp, hi, t; DWORD lp; } __far wide[NWIDE];
static WORD __far wide_n;               /* belegt, 0..                    */
static void wide_del(WORD i)
{
    fmemmove(&wide[i], &wide[i + 1], (--wide_n - i) * sizeof(wide[0]));
}
/* h = Fenster oder (m an einen Thread) dessen Kennung */
DWORD w32_wpost(HWND h, WORD m, DWORD w, DWORD l)
{
    if (!HIWORD(w) || m < 0x0400)
        return 0;
    if (wide_n == NWIDE)
        wide_del(0);
    wide[wide_n].h = h;
    wide[wide_n].m = m;
    wide[wide_n].wp = LOWORD(w);
    wide[wide_n].hi = HIWORD(w);
    wide[wide_n].t = own_task();
    wide[wide_n].lp = l;
    return ++wide_n;
}
DWORD w32_wtake(HWND h, WORD m, WORD w, DWORD l, int del)
{
    WORD i, hi;
    for (i = 0; i < wide_n; i++)
        if (wide[i].m == m && wide[i].h == h && wide[i].wp == w && wide[i].lp == l &&
            wide[i].t == own_task()) {
            hi = wide[i].hi;
            if (del)
                wide_del(i);
            return MAKELONG(w, hi);
        }
    return w;
}
