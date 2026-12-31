/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): strukturierte Ausnahmebehandlung. Kette ab FS:0
 * wie bei Windows NT auf dem 386 (Aufbau veroeffentlicht u. a. in M. Pietrek,
 * "A Crash Course on the Depths of Win32 Structured Exception Handling",
 * MSJ 1/1997). Der Kernel meldet eine Ausnahme an WIN32S.DLL (w32_xcpt), die
 * legt EXCEPTION_RECORD und CONTEXT auf den Stapel des Programms und macht
 * bei KiDispatch weiter.
 */
#include "k32.h"

typedef struct reg { struct reg *next; void *handler; } REG;
#define END         ((REG *)0xFFFFFFFFUL)
#define EH_NONCONT  0x01
#define EH_UNWIND   0x02
#define EH_EXIT     0x04
#define EH_STACKINV 0x08
#define EH_NESTED   0x10
#define EH_TARGET   0x20

/* Antwort eines Handlers */
#define GO_ON       0                   /* Ausnahme behoben, weiter       */
#define SEARCH      1
#define NESTED      2
#define COLLIDED    3

static LPTOP_LEVEL_EXCEPTION_FILTER top_filter;
static CONTEXT run_ctx;

static REG *chain(void) { return (REG *)fs_get(0); }

/* Rahmen gueltig: auf dem Stapel, ausgerichtet */
static BOOL on_stack(const REG *r)
{
    return !((u32)r & 3) && (u32)r >= fs_get(8) && (u32)r + sizeof(*r) <= fs_get(4);
}

/* Handler der Schutzrahmen aus call_handler (k32asm.asm): Rahmen, dessen
   Handler gerade lief, steht hinter dem Handler */
static u32 __cdecl guard_call(EXCEPTION_RECORD *r, REG *f, CONTEXT *c, void **disp)
{
    (void)c;
    if (r->ExceptionFlags & (EH_UNWIND | EH_EXIT))
        return SEARCH;
    *disp = ((void **)f)[2];
    return NESTED;
}
static u32 __cdecl guard_unwind(EXCEPTION_RECORD *r, REG *f, CONTEXT *c, void **disp)
{
    (void)c;
    if (!(r->ExceptionFlags & (EH_UNWIND | EH_EXIT)))
        return SEARCH;
    *disp = ((void **)f)[2];
    return COLLIDED;
}

static void go(const CONTEXT *c)
{
    run_ctx = *c;
    ctx_run(&run_ctx);
}

static void raise2(u32 code, EXCEPTION_RECORD *old)
{
    EXCEPTION_RECORD r;
    mset(&r, 0, sizeof(r));
    r.ExceptionCode = code;
    r.ExceptionFlags = EH_NONCONT;
    r.ExceptionRecord = old;
    r.ExceptionAddress = old ? old->ExceptionAddress : 0;
    {
        CONTEXT c;
        RtlCaptureContext(&c);
        KiDispatch(&r, &c);
    }
}

void WINAPI KiDispatch(EXCEPTION_RECORD *r, CONTEXT *c)
{
    REG *f, *nest = 0;
    void *disp = 0;
    u32 a;
    for (f = chain(); f != END; f = f->next) {
        if (!on_stack(f)) {
            r->ExceptionFlags |= EH_STACKINV;
            break;
        }
        a = call_handler(r, f, c, &disp, f->handler, guard_call);
        if (f == nest) {                /* aeussere Ausnahme zu Ende      */
            r->ExceptionFlags &= ~EH_NESTED;
            nest = 0;
        }
        if (a == GO_ON) {
            if (r->ExceptionFlags & EH_NONCONT)
                raise2(EXCEPTION_NONCONTINUABLE_EXCEPTION, r);
            go(c);
        } else if (a == NESTED) {
            r->ExceptionFlags |= EH_NESTED;
            if ((REG *)disp > nest)
                nest = disp;
        } else if (a != SEARCH)
            raise2(EXCEPTION_INVALID_DISPOSITION, r);
    }
    {   /* niemand: Filter des Programms, sonst Meldung und Ende */
        EXCEPTION_POINTERS p;
        p.ExceptionRecord = r;
        p.ContextRecord = c;
        if (UnhandledExceptionFilter(&p) == EXCEPTION_CONTINUE_EXECUTION)
            go(c);
        ExitProcess(r->ExceptionCode);
    }
}

/* Aufrufe von __except/__finally und longjmp: die Handler bis zum Rahmen
   `target` (0 = alle, Programmende) mit EH_UNWIND rufen und aushaengen.
   Kehrt wie bei NT zum Aufrufer zurueck, target_ip zaehlt auf dem 386 nicht */
static u32 __stdcall unwind(REG *target, EXCEPTION_RECORD *r, CONTEXT *c, u32 ret)
{
    EXCEPTION_RECORD own;
    REG *f;
    void *disp = 0;
    if (!r) {
        r = &own;
        mset(r, 0, sizeof(*r));
        r->ExceptionCode = 0xC0000027UL;                /* STATUS_UNWIND  */
        r->ExceptionAddress = (void *)c->Eip;
    }
    r->ExceptionFlags |= EH_UNWIND | (target ? 0 : EH_EXIT);
    c->Eax = ret;
    for (f = chain(); f != END && f != target; ) {
        if (!on_stack(f) || (target && f > target))
            raise2(0xC0000028UL, r);                    /* STATUS_BAD_STACK */
        if (call_handler(r, f, c, &disp, f->handler, guard_unwind) == COLLIDED)
            f = disp;                   /* dieser Handler lief schon      */
        f = f->next;
        fs_set(0, (u32)f);
    }
    return ret;
}
K32 VOID WINAPI RtlUnwind(PVOID target, PVOID ip, PEXCEPTION_RECORD r, PVOID ret)
{
    CONTEXT c;
    (void)ip;
    RtlCaptureContext(&c);
    unwind(target, r, &c, (u32)ret);
    /* EAX = ret fuer den Aufrufer */
    {
        extern void set_eax(u32);
#pragma aux set_eax = __parm [__eax] __modify __exact [];
        set_eax((u32)ret);
    }
}

void __cdecl raise_c(CONTEXT *c, u32 code, u32 flags, u32 n, const u32 *args)
{
    EXCEPTION_RECORD r;
    mset(&r, 0, sizeof(r));
    r.ExceptionCode = code & 0xEFFFFFFFUL;
    r.ExceptionFlags = flags & EH_NONCONT;
    r.ExceptionAddress = (void *)c->Eip;
    if (args) {
        if (n > EXCEPTION_MAXIMUM_PARAMETERS)
            n = EXCEPTION_MAXIMUM_PARAMETERS;
        r.NumberParameters = n;
        while (n--)
            r.ExceptionInformation[n] = args[n];
    }
    KiDispatch(&r, c);
}

K32 LPTOP_LEVEL_EXCEPTION_FILTER WINAPI SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER f)
{
    LPTOP_LEVEL_EXCEPTION_FILTER o = top_filter;
    top_filter = f;
    return o;
}
/* Wo es war, fuer GUI.LOG: Modul+Abstand, Register, Ruecksprungadressen */
static char *put_x(char *d, u32 v)
{
    int j;
    for (j = 28; j > 0 && !(v >> j); j -= 4)
        ;
    for (; j >= 0; j -= 4)
        *d++ = "0123456789ABCDEF"[(v >> j) & 15];
    *d++ = ' ';
    return d;
}
static char *put_at(char *d, u32 a)
{
    const struct mod *m = mod_at(a);
    if (m) {
        const char *s = m->name, *e = s + 15;
        while (*s && s < e)
            *d++ = *s++;
        *d++ = '+';
        a -= m->base;
    }
    return put_x(d, a);
}
static void where(const CONTEXT *c)
{
    char b[300], *d = b;
    const u32 *s = (const u32 *)c->Esp;
    u32 i, n;
    d = put_at(d, c->Eip);
    d = put_x(d, c->Eax);
    d = put_x(d, c->Ebx);
    d = put_x(d, c->Ecx);
    d = put_x(d, c->Edx);
    d = put_x(d, c->Esi);
    d = put_x(d, c->Edi);
    d = put_x(d, c->Ebp);
    for (i = n = 0; i < 100 && n < 6 && (u32)(s + i) < fs_get(4); i++)
        if (mod_at(s[i])) {
            d = put_at(d, s[i]);
            n++;
        }
    d[-1] = 0;
    SysLog(b);
}
K32 LONG WINAPI UnhandledExceptionFilter(PEXCEPTION_POINTERS p)
{
    const EXCEPTION_RECORD *r = p->ExceptionRecord;
    if (top_filter) {
        LONG a = top_filter(p);
        if (a != EXCEPTION_CONTINUE_SEARCH)
            return a;
    }
    where(p->ContextRecord);
    SysFault(r->ExceptionCode, p->ContextRecord->Eip,
             r->NumberParameters > 1 ? r->ExceptionInformation[1] : 0);
    return EXCEPTION_EXECUTE_HANDLER;
}
