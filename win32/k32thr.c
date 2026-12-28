/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Threads, Warten, Ereignisse, Mutexe, Semaphoren und
 * kritische Abschnitte. docs/WIN32S.md, "Threads".
 *
 * Umgeschaltet wird nur in SysThr (gui/w32thr.c) - wer hier rechnet, hat
 * KERNEL32.DLL fuer sich. Gewartet wird ueberall gleich: nachsehen, sonst
 * vermerken, worauf (struct thr), und schlafen; wer etwas setzt, weckt, wer
 * darauf wartet, und der sieht wieder nach.
 */
#include "k32.h"

struct obj {                            /* hinter Griffen H_EVENT..H_SEM  */
    u8   type, sig, man, lost;          /* lost: Besitzer endete          */
    u32  refs, cnt, max;                /* Mutex: wie oft genommen        */
    struct thr *own;
    u32  named;                         /* Nr + 1 in WIN32S.DLL (SysObj)  */
    u32  inh;                           /* Kennung fuer Kinder (obj_list) */
};
#define STK_RESERVE 0x40000UL           /* je Thread vorgemerkt           */
#define STK_MAX     0x100000UL

struct thr *thrs;
static struct thr main_thr;
static u32 nthr;                        /* laufende ausser dem ersten     */
static u32 has_fpu;
static u32 tick_off;                    /* SET W32TICK=0: nie unterbrechen */
static CRITICAL_SECTION ldr_cs;

/* ---- Wecken ------------------------------------------------------------------ */
static void wake(struct thr *t) { SysThr(W32T_WAKE, t->id, 0); }
/* wer auf p (Objekt oder Thread) wartet */
static BOOL waits(const struct thr *t, const void *p, u32 *n)
{
    for (*n = 0; *n < t->wn; ++*n)
        if (t->wo[*n].p == p)
            return TRUE;
    return FALSE;
}
static void signal(const void *p)
{
    struct thr *t;
    u32 i;
    if (nthr)
        for (t = thrs; t; t = t->next)
            if (t->wn && waits(t, p, &i))
                wake(t);
}
/* Mutexe eines Threads, der endet */
static struct obj *held[32];            /* eigene, die gerade jemand hat  */
static void held_set(struct obj *o, BOOL on)
{
    u32 i;
    for (i = 0; i < 32; i++)
        if (held[i] == (on ? 0 : o)) {
            held[i] = on ? o : 0;
            return;
        }
}
static void held_drop(struct thr *t)
{
    u32 i;
    struct obj *o;
    for (i = 0; i < 32; i++)
        if ((o = held[i]) != 0 && o->own == t) {
            held[i] = 0;
            o->own = 0;
            o->cnt = 0;
            o->lost = 1;
            signal(o);
        }
}

/* ---- Objekte ------------------------------------------------------------------- */
void obj_ref(void *p)
{
    struct obj *o = p;
    o->refs++;
}
void obj_unref(void *p)
{
    struct obj *o = p;
    if (--o->refs)
        return;
    if (o->named)
        SysObj(W32O_CLOSE, o->named - 1, 0);
    if (o->own)
        held_set(o, FALSE);
    HeapFree(heap0, 0, o);
}
/* name 0: ohne; make FALSE: Open... -> Griff, 0 = Fehler gesetzt. Gab es den
   Namen schon, meldet GetLastError ERROR_ALREADY_EXISTS */
static HANDLE obj_new(int type, LPCSTR name, BOOL make, u32 sig, u32 cnt, u32 max)
{
    struct obj *o;
    struct w32obj w;
    HANDLE h;
    u32 r = 0, e = NO_ERROR;
    if (name) {
        if (slen(name) >= sizeof(w.name)) {
            err(ERROR_FILENAME_EXCED_RANGE);
            return 0;
        }
        w.type = type;
        w.sig = sig;
        w.cnt = cnt;
        w.max = max;
        scpy(w.name, name, sizeof(w.name));
        if (!(r = SysObj(W32O_OPEN, (u32)&w, make)) || r == 0xFFFF) {
            err(r ? ERROR_INVALID_HANDLE : make ? ERROR_NOT_ENOUGH_MEMORY : ERROR_FILE_NOT_FOUND);
            return 0;
        }
        if (make && r & 0x100)
            e = ERROR_ALREADY_EXISTS;
        r &= 0xFF;
    }
    o = zalloc(sizeof(*o));
    h = o ? h_new(type, 0) : 0;
    if (!h) {
        if (r)
            SysObj(W32O_CLOSE, r - 1, 0);
        HeapFree(heap0, 0, o);
        return 0;
    }
    h_get(h, 0)->p = o;
    o->type = (u8)type;
    o->refs = 1;
    o->sig = (u8)sig;
    o->cnt = cnt;
    o->max = max;
    o->man = (u8)max;
    o->named = r;
    err(e);
    return h;
}
static struct obj *obj_of(HANDLE h, int type)
{
    struct hnd *p = h_get(h, type);
    return p ? p->p : 0;
}
/* Unicode-Name -> b, 0 = ohne */
static LPCSTR name8(LPCWSTR n, char *b)
{
    if (!n)
        return 0;
    b[0] = 0;
    WideCharToMultiByte(CP_ACP, 0, n, -1, b, 260, 0, 0);
    b[259] = 0;
    return b;
}

/* vererbbar: im Kind gilt derselbe Griff. Ohne Namen bekommt das Objekt dazu
   einen in WIN32S.DLL, sobald ein Kind startet */
static void inh_name(char *b, u32 id)
{
    u32 i;
    b[0] = 1;
    for (i = 8; i; i--, id >>= 4)
        b[i] = 'A' + (id & 15);
    b[9] = 0;
}
static u32 inh_nr;
u32 obj_list(u16 *l, u32 max)
{
    u32 n = 0, h, id, r;
    struct hnd *p;
    struct obj *o;
    struct w32obj w;
    for (h = 16; h < 16 + 4 * 256 && n < max; h += 4) {
        if (!(p = h_get((HANDLE)h, 0)) || p->type < H_EVENT || p->type > H_SEM || !(p->fl & FL_INH))
            continue;
        o = p->p;
        if (o->type == H_MUTEX && o->own)
            continue;                   /* wem er gehoert, geht nicht mit */
        id = o->inh;
        if (!id) {
            if (o->named)
                continue;               /* das Kind oeffnet ihn beim Namen */
            id = GetCurrentProcessId() << 16 | (++inh_nr & 0xFFFF);
            w.type = o->type;
            w.sig = o->sig;
            w.cnt = o->cnt;
            w.max = o->type == H_EVENT ? o->man : o->max;
            inh_name(w.name, id);
            r = SysObj(W32O_OPEN, (u32)&w, TRUE);
            if (!r || r == 0xFFFF)
                continue;
            o->named = r & 0xFF;
            o->inh = id;
        }
        l[0] = (u16)h;
        l[1] = o->type;
        l[2] = LOWORD(id);
        l[3] = HIWORD(id);
        l += 4;
        n++;
    }
    return n;
}
void obj_take(const u16 *l)
{
    struct w32obj w;
    struct obj *o;
    u32 r;
    HANDLE h;
    mset(&w, 0, sizeof(w));
    w.type = l[1];
    inh_name(w.name, l[2] | (u32)l[3] << 16);
    r = SysObj(W32O_OPEN, (u32)&w, FALSE);
    if (!r || r == 0xFFFF || !(o = zalloc(sizeof(*o))))
        return;
    if (!(h = h_put((HANDLE)(u32)l[0], l[1]))) {
        HeapFree(heap0, 0, o);
        return;
    }
    h_get(h, 0)->p = o;
    o->type = (u8)l[1];
    o->refs = 1;
    o->named = r & 0xFF;
}
static HANDLE inh_set(HANDLE h, const SECURITY_ATTRIBUTES *sa)
{
    if (h && sa && sa->bInheritHandle)
        h_get(h, 0)->fl |= FL_INH;
    return h;
}

K32 HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES sa, BOOL man, BOOL set, LPCSTR n)
{
    return inh_set(obj_new(H_EVENT, n, TRUE, set != 0, 0, man != 0), sa);
}
K32 HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES sa, BOOL man, BOOL set, LPCWSTR n)
{
    char b[260];
    return CreateEventA(sa, man, set, name8(n, b));
}
K32 HANDLE WINAPI OpenEventA(DWORD acc, BOOL inh, LPCSTR n)
{
    (void)acc; (void)inh;
    return obj_new(H_EVENT, n ? n : "", FALSE, 0, 0, 0);
}
static BOOL ev_set(HANDLE h, u32 to)
{
    struct obj *o = obj_of(h, H_EVENT);
    if (!o)
        return FALSE;
    if (o->named) {
        SysObj(W32O_SET, o->named - 1, to);
        return TRUE;
    }
    o->sig = (u8)to;
    if (to)
        signal(o);
    return TRUE;
}
K32 BOOL WINAPI SetEvent(HANDLE h) { return ev_set(h, 1); }
K32 BOOL WINAPI ResetEvent(HANDLE h) { return ev_set(h, 0); }
/* weckt, wer gerade wartet: alle oder (selbst zuruecksetzend) einen */
K32 BOOL WINAPI PulseEvent(HANDLE h)
{
    struct obj *o = obj_of(h, H_EVENT);
    struct thr *t;
    u32 i;
    if (!o)
        return FALSE;
    if (o->named) {
        SysObj(W32O_SET, o->named - 1, 2);
        return TRUE;
    }
    for (t = thrs; t; t = t->next)
        if (t->wn && t->pulse < 0 && !t->wall && waits(t, o, &i)) {
            t->pulse = i;
            wake(t);
            if (!o->man)
                break;
        }
    o->sig = 0;
    return TRUE;
}
K32 HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES sa, BOOL own, LPCSTR n)
{
    HANDLE h = obj_new(H_MUTEX, n, TRUE, 0, 0, 0);
    (void)sa;
    if (h && own && GetLastError() != ERROR_ALREADY_EXISTS) {
        WaitForSingleObject(h, 0);
        err(NO_ERROR);
    }
    return h;
}
K32 HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES sa, BOOL own, LPCWSTR n)
{
    char b[260];
    return CreateMutexA(sa, own, name8(n, b));
}
K32 HANDLE WINAPI OpenMutexA(DWORD acc, BOOL inh, LPCSTR n)
{
    (void)acc; (void)inh;
    return obj_new(H_MUTEX, n ? n : "", FALSE, 0, 0, 0);
}
K32 BOOL WINAPI ReleaseMutex(HANDLE h)
{
    struct obj *o = obj_of(h, H_MUTEX);
    if (!o)
        return FALSE;
    if (o->named)
        return SysObj(W32O_REL, o->named - 1, 0) != 0xFFFFFFFFUL ? TRUE : fail(ERROR_NOT_OWNER);
    if (o->own != THR)
        return fail(ERROR_NOT_OWNER);
    if (!--o->cnt) {
        o->own = 0;
        held_set(o, FALSE);
        signal(o);
    }
    return TRUE;
}
K32 HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES sa, LONG n, LONG max, LPCSTR nm)
{
    (void)sa;
    if (n < 0 || max <= 0 || n > max) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return obj_new(H_SEM, nm, TRUE, 0, n, max);
}
K32 HANDLE WINAPI CreateSemaphoreW(LPSECURITY_ATTRIBUTES sa, LONG n, LONG max, LPCWSTR nm)
{
    char b[260];
    return CreateSemaphoreA(sa, n, max, name8(nm, b));
}
K32 HANDLE WINAPI OpenSemaphoreA(DWORD acc, BOOL inh, LPCSTR n)
{
    (void)acc; (void)inh;
    return obj_new(H_SEM, n ? n : "", FALSE, 0, 0, 0);
}
K32 BOOL WINAPI ReleaseSemaphore(HANDLE h, LONG n, LPLONG old)
{
    struct obj *o = obj_of(h, H_SEM);
    u32 r;
    if (!o)
        return FALSE;
    if (n <= 0)
        return fail(ERROR_INVALID_PARAMETER);
    if (o->named) {
        if ((r = SysObj(W32O_REL, o->named - 1, n)) == 0xFFFFFFFFUL)
            return fail(ERROR_TOO_MANY_POSTS);
    } else {
        r = o->cnt;
        if ((u32)n > o->max - r)
            return fail(ERROR_TOO_MANY_POSTS);
        o->cnt += n;
        signal(o);
    }
    if (old)
        *old = r;
    return TRUE;
}

/* ---- Warten ---------------------------------------------------------------------- */
/* -> 0 nicht frei, 1 frei (mit take genommen), 2 ebenso, Mutex eines beendeten
   Threads */
static int ready(const struct hnd *p, BOOL take)
{
    struct obj *o = p->p;
    int r;
    switch (p->type) {
    case H_FREE:                        /* man selbst (GetCurrent...)     */
        return 0;
    case H_EVENT: case H_MUTEX: case H_SEM:
        if (o->named)
            return SysObj(W32O_TRY, o->named - 1, take);
        if (p->type == H_EVENT) {
            r = o->sig;
            if (take && !o->man)
                o->sig = 0;
            return r;
        }
        if (p->type == H_SEM) {
            r = o->cnt != 0;
            if (r && take)
                o->cnt--;
            return r;
        }
        if (o->own && o->own != THR)
            return 0;
        r = 1;
        if (take) {
            r += o->lost;
            o->lost = 0;
            if (!o->own) {
                o->own = THR;
                held_set(o, TRUE);
            }
            o->cnt++;
        }
        return r;
    case H_THREAD:
        if (p->p)
            return ((struct thr *)p->p)->ended;
    case H_PROC:
        return proc_rc(p->v) != STILL_ACTIVE;
    }
    return 1;
}
static void hold(const struct hnd *w, u32 n, BOOL on)
{
    for (; n; n--, w++)
        if (w->type >= H_EVENT && w->type <= H_SEM) {
            if (on)
                obj_ref(w->p);
            else
                obj_unref(w->p);
        } else if (w->type == H_THREAD && w->p) {
            if (on)
                ((struct thr *)w->p)->refs++;
            else
                thr_unref(w->p);
        }
}
static DWORD wait2(struct thr *me, const struct hnd *w, u32 n, BOOL all, u32 ms, u32 msg,
                   DWORD (WINAPI *qs)(UINT))
{
    u32 t0 = GetTickCount(), i, k, el, ab;
    int r;
    me->pulse = -1;
    for (;;) {
        for (i = k = 0; i < n; i++) {
            r = ready(&w[i], !all);
            if (r && !all)
                return (r == 2 ? WAIT_ABANDONED_0 : WAIT_OBJECT_0) + i;
            k += r != 0;
        }
        if (me->pulse >= 0)
            return WAIT_OBJECT_0 + me->pulse;
        if (all && n && k == n && (!msg || HIWORD(qs(msg)))) {
            for (i = ab = 0; i < n; i++)
                if (ready(&w[i], TRUE) == 2)
                    ab = 1;
            return ab ? WAIT_ABANDONED_0 : WAIT_OBJECT_0;
        }
        if (msg && (!all || !n) && HIWORD(qs(msg)))
            return WAIT_OBJECT_0 + n;
        el = GetTickCount() - t0;
        if (el >= ms) {
            if (nthr && !ms)            /* Abfrage in einer Schleife: die */
                SysThr(W32T_WAIT, 0, 0);        /* anderen dranlassen     */
            return WAIT_TIMEOUT;
        }
        me->wo = w;
        me->wn = n;
        me->wall = all != 0;
        k = ms == INFINITE ? ms : ms - el;
        for (i = 0; i < n; i++)         /* Textprogramme wecken niemanden */
            if (w[i].type == H_PROC && HIWORD(w[i].v) && k > PIPE_MS)
                k = PIPE_MS;
        SysThr(W32T_WAIT, k, msg != 0);
        me->wn = 0;
    }
}
/* msg: auch Nachrichten beenden das Warten (WAIT_OBJECT_0 + n). Gewartet wird
   auf die Objekte, nicht auf die Griffe: die darf ein anderer Thread
   inzwischen schliessen (WINTEE32 von Visual C++ 1.5) */
static DWORD wait(u32 n, const HANDLE *h, BOOL all, u32 ms, u32 msg)
{
    struct thr *me = THR;
    struct hnd w[MAXIMUM_WAIT_OBJECTS], *p;
    DWORD (WINAPI *qs)(UINT) = 0;
    u32 i;
    if (n > MAXIMUM_WAIT_OBJECTS - (msg != 0) ||
        (msg && !(qs = (DWORD (WINAPI *)(UINT))k32_user("GetQueueStatus")))) {
        err(ERROR_INVALID_PARAMETER);
        return WAIT_FAILED;
    }
    for (i = 0; i < n; i++) {
        w[i].type = H_FREE;
        w[i].p = 0;
        if (h[i] == GetCurrentProcess() || h[i] == GetCurrentThread())
            continue;
        if (!(p = h_get(h[i], 0)))
            return WAIT_FAILED;
        w[i] = *p;
    }
    hold(w, n, TRUE);
    i = wait2(me, w, n, all, ms, msg, qs);
    hold(w, n, FALSE);
    return i;
}
K32 DWORD WINAPI WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms)
{
    if (!n) {
        err(ERROR_INVALID_PARAMETER);
        return WAIT_FAILED;
    }
    return wait(n, h, all, ms, 0);
}
K32 DWORD WINAPI WaitForSingleObject(HANDLE h, DWORD ms) { return wait(1, &h, FALSE, ms, 0); }
K32 DWORD WINAPI MsgWaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD mask)
{
    return wait(n, h, all, ms, mask & 0xFFFF ? mask & 0xFFFF : 0x8000);
}

/* ---- kritische Abschnitte ----------------------------------------------------------- */
K32 VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION c)
{
    mset(c, 0, sizeof(*c));
    c->LockCount = -1;
}
K32 VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION c) { mset(c, 0, sizeof(*c)); }
K32 VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION c)
{
    HANDLE me = (HANDLE)fs_get(0x24);
    c->LockCount++;
    if (c->OwningThread != me)
        while (c->OwningThread) {       /* gehoert einem anderen Thread   */
            THR->wcs = c;
            SysThr(W32T_WAIT, INFINITE, 0);
            THR->wcs = 0;
        }
    c->OwningThread = me;
    c->RecursionCount++;
}
K32 BOOL WINAPI TryEnterCriticalSection(LPCRITICAL_SECTION c)
{
    if (c->OwningThread && c->OwningThread != (HANDLE)fs_get(0x24))
        return FALSE;
    EnterCriticalSection(c);
    return TRUE;
}
K32 VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION c)
{
    struct thr *t;
    c->LockCount--;
    if (--c->RecursionCount)
        return;
    c->OwningThread = 0;
    if (nthr && c->LockCount >= 0)
        for (t = thrs; t; t = t->next)
            if (t->wcs == c) {
                wake(t);
                break;
            }
}
void ldr_lock(BOOL on)
{
    if (on)
        EnterCriticalSection(&ldr_cs);
    else
        LeaveCriticalSection(&ldr_cs);
}
void ldr_free(void) { InitializeCriticalSection(&ldr_cs); }

/* ---- Threads ------------------------------------------------------------------------- */
void thr_init(void)
{
    main_thr.id = fs_get(0x24);
    main_thr.main = 1;
    main_thr.refs = 1;
    main_thr.pulse = -1;
    thrs = &main_thr;
    fs_set(W32T_THR, (u32)&main_thr);
    fs_set(0x2C, (u32)main_thr.dir);
    ldr_free();
    has_fpu = SysThr(W32T_FPU, 0, 0);
}
/* beendete Threads: Stapel frei; was niemand mehr kennt, ganz weg */
static void sweep(void)
{
    struct thr *t, **q;
    SysThr(W32T_REAP, 0, 0);
    for (q = &thrs; (t = *q) != 0; ) {
        if (t->ended && t != THR && !t->main) {
            if (t->block)
                VirtualFree((void *)t->block, 0, MEM_RELEASE);
            t->block = 0;
            if (!t->refs) {
                *q = t->next;
                HeapFree(heap0, 0, t);
                continue;
            }
        }
        q = &t->next;
    }
}
void thr_unref(struct thr *t)
{
    if (t->refs)
        t->refs--;
    if (!t->refs && t->ended)
        sweep();
}
/* erste Funktion auf dem neuen Stapel (gui/w32thr.c thr_main) */
static void WINAPI thr_start(struct thr *t)
{
    fs_set(W32T_THR, (u32)t);
    fs_set(0x2C, (u32)t->dir);
    ldr_thread(t, DLL_THREAD_ATTACH);
    err(0);
    ExitThread(call4((void *)t->fn, t->arg, 0, 0));
}
K32 HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T stk, LPTHREAD_START_ROUTINE f, LPVOID p,
                               DWORD fl, LPDWORD id)
{
    struct thr *t;
    struct w32thrnew n;
    HANDLE h;
    u32 i;
    char b[4];
    (void)sa;
    if (!nthr) {
        i = GetLastError();
        tick_off = GetEnvironmentVariableA("W32TICK", b, sizeof(b)) == 1 && b[0] == '0';
        err(i);
    }
    sweep();
    stk = stk <= STK_RESERVE ? STK_RESERVE : stk > STK_MAX ? STK_MAX : (stk + 0xFFFF) & ~0xFFFFUL;
    if (!(t = zalloc(sizeof(*t))))
        return 0;
    t->pulse = -1;
    t->fn = (u32)f;
    t->arg = (u32)p;
    if (!ldr_tls(t) || !(h = h_new(H_THREAD, 0)))
        goto fail;
    n.low = (u32)VirtualAlloc(0, stk + 0x20000, MEM_RESERVE, PAGE_READWRITE);
    if (!n.low)
        goto fail_h;
    t->block = n.low;
    n.top = n.low + stk;
    n.xfer = n.top;
    n.env = n.top + 0x10000;
    n.entry = (u32)thr_start;
    n.param = (u32)t;
    /* wie der Stapel des Hauptthreads: gilt als belegt, waechst beim Zugriff */
    mem_map(n.low, stk + 0x20000, 4);
    /* alle Plaetze belegt: vielleicht endet gleich einer (Programme, die je
       Auftrag einen Thread starten) */
    for (i = 0; !(t->id = SysThr(W32T_NEW, (u32)&n, 0)) && i < 40; i++) {
        SysThr(W32T_WAIT, 10, 0);
        sweep();
    }
    if (!t->id) {
        VirtualFree((void *)n.low, 0, MEM_RELEASE);
        goto fail_h;
    }
    h_get(h, 0)->p = t;
    h_get(h, 0)->v = t->id;
    t->refs = 1;
    t->next = thrs->next;               /* der erste bleibt vorn          */
    thrs->next = t;
    nthr++;
    if (fl & CREATE_SUSPENDED) {
        t->susp = 1;
        SysThr(W32T_STOP, t->id, 1);
    }
    if (id)
        *id = t->id;
    return h;
fail_h:
    CloseHandle(h);
fail:
    for (i = 0; i < 64; i++)
        HeapFree(heap0, 0, t->dir[i]);
    HeapFree(heap0, 0, t);
    err(ERROR_NOT_ENOUGH_MEMORY);
    return 0;
}
static void ended(struct thr *t, u32 rc)
{
    t->ended = 1;
    t->rc = rc;
    t->wn = 0;                          /* TerminateThread mitten im Warten: */
    t->wcs = 0;                         /* wo lag auf seinem Stapel          */
    t->pulse = -1;
    nthr--;
    held_drop(t);
    nthr++;                             /* signal: auch der letzte weckt  */
    signal(t);
    nthr--;
    if (main_thr.ended)                 /* der Hauptthread wartet darauf  */
        wake(&main_thr);
}
K32 VOID WINAPI ExitThread(DWORD rc)
{
    struct thr *t = THR;
    if (t->main) {                      /* sein Platz traegt das Programm */
        while (nthr) {
            if (!t->ended) {
                ldr_thread(t, DLL_THREAD_DETACH);
                t->ended = 1;
                t->rc = rc;
                held_drop(t);
                signal(t);
            }
            SysThr(W32T_WAIT, INFINITE, 0);
        }
        ExitProcess(rc);
    }
    fs_set(0, 0xFFFFFFFFUL);
    ldr_thread(t, DLL_THREAD_DETACH);
    ended(t, rc);
    SysThr(W32T_EXIT, 0, 0);
}
K32 BOOL WINAPI TerminateThread(HANDLE h, DWORD rc)
{
    struct thr *t;
    struct hnd *p;
    if (h == GetCurrentThread())
        ExitThread(rc);
    if (!(p = h_get(h, H_THREAD)))
        return FALSE;
    if (!(t = p->p))
        return fail(ERROR_ACCESS_DENIED);
    if (t == THR)
        ExitThread(rc);
    if (t->main)
        return fail(ERROR_ACCESS_DENIED);
    if (t->ended)
        return TRUE;
    SysThr(W32T_KILL, t->id, 0);
    ended(t, rc);
    return TRUE;
}
static struct thr *thr_of(HANDLE h)
{
    struct hnd *p;
    if (h == GetCurrentThread())
        return THR;
    if (!(p = h_get(h, H_THREAD)))
        return 0;
    if (!p->p)
        err(ERROR_ACCESS_DENIED);
    return p->p;
}
K32 BOOL WINAPI GetExitCodeThread(HANDLE h, LPDWORD rc)
{
    struct thr *t = thr_of(h);
    if (!t) {                           /* CreateProcess                  */
        if (GetLastError() != ERROR_ACCESS_DENIED)
            return FALSE;
        *rc = proc_rc(h_get(h, 0)->v);
        return TRUE;
    }
    *rc = t->ended ? t->rc : STILL_ACTIVE;
    if (!t->ended && t != THR)          /* wird gern in Schleifen gefragt */
        SysThr(W32T_WAIT, 0, 0);
    return TRUE;
}
K32 BOOL WINAPI SetThreadPriority(HANDLE h, int p)
{
    struct thr *t = thr_of(h);
    if (t)
        t->prio = p;
    return t != 0;
}
K32 int WINAPI GetThreadPriority(HANDLE h)
{
    struct thr *t = thr_of(h);
    return t ? t->prio : THREAD_PRIORITY_ERROR_RETURN;
}
K32 DWORD WINAPI SuspendThread(HANDLE h)
{
    struct thr *t = thr_of(h);
    u32 o;
    if (!t)
        return 0xFFFFFFFFUL;
    o = t->susp;
    if (o < MAXIMUM_SUSPEND_COUNT)
        t->susp++;
    if (!o && !t->ended)
        SysThr(W32T_STOP, t->id, 1);    /* sich selbst: kommt erst nach
                                           ResumeThread zurueck           */
    return o;
}
K32 DWORD WINAPI ResumeThread(HANDLE h)
{
    struct thr *t = thr_of(h);
    u32 o;
    if (!t)
        return 0xFFFFFFFFUL;
    if ((o = t->susp) != 0 && !--t->susp && !t->ended)
        SysThr(W32T_STOP, t->id, 0);
    return o;
}

/* Takt (k32asm.asm thr_tick): der Befehl bei eip wurde unterbrochen. Abgeben
   nur aus dem Code des Programms -> 0 nein, 1 ja, 2 ja und FPU sichern */
u32 __cdecl thr_may(u32 eip)
{
    struct mod *m;
    if (!nthr || tick_off || eip >= W32_K32BASE || ((m = mod_at(eip)) != 0 && (m->flags & MF_OWN)) ||
        !SysThr(W32T_TICK, 0, 0))
        return 0;
    return 1 + has_fpu;
}
void __cdecl thr_yield(void) { SysThr(W32T_YIELD, 0, 0); }
