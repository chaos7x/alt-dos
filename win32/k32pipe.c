/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Pipes ohne Namen und Textprogramme mit umgeleiteter
 * Ausgabe (gui/w32pipe.c). docs/WIN32S.md, "Pipes und Textprogramme".
 *
 * Gewartet wird durch Nachsehen alle PIPE_MS: am anderen Ende sitzt ein
 * Programm ausserhalb der Oberflaeche, das niemanden wecken kann.
 */
#include "k32.h"

#define FL_WR   1                       /* Schreibende                    */

static struct hnd *pend(HANDLE h, int wr)
{
    struct hnd *p = h_get(h, H_PIPE);
    if (p && (p->fl & FL_WR) != wr) {
        err(ERROR_ACCESS_DENIED);
        return 0;
    }
    return p;
}
K32 BOOL WINAPI CreatePipe(PHANDLE r, PHANDLE w, LPSECURITY_ATTRIBUTES sa, DWORD n)
{
    u32 v = SysPipe(W32P_MAKE, 0, 0);
    HANDLE a, b;
    (void)sa; (void)n;
    if (!v)
        return fail(ERROR_TOO_MANY_OPEN_FILES);
    a = h_new(H_PIPE, LOWORD(v));
    b = h_new(H_PIPE, HIWORD(v));
    if (!a || !b) {
        SysPipe(W32P_CLOSE, LOWORD(v), 0);
        SysPipe(W32P_CLOSE, HIWORD(v), 0);
        if (a)
            h_get(a, 0)->type = H_FREE;
        return fail(ERROR_TOO_MANY_OPEN_FILES);
    }
    h_get(b, 0)->fl = FL_WR;
    *r = a;
    *w = b;
    return TRUE;
}
HANDLE pipe_dup(const struct hnd *p)
{
    u32 v = SysPipe(W32P_DUP, p->v, 0);
    HANDLE n;
    if (!v) {
        err(ERROR_TOO_MANY_OPEN_FILES);
        return 0;
    }
    if (!(n = h_new(H_PIPE, v))) {
        SysPipe(W32P_CLOSE, v, 0);
        return 0;
    }
    h_get(n, 0)->fl = p->fl;
    return n;
}
void pipe_close(const struct hnd *p) { SysPipe(W32P_CLOSE, p->v, 0); }

/* wartet auf das erste Byte und nimmt, was da ist */
BOOL pipe_read(HANDLE h, void *b, u32 n, LPDWORD done)
{
    struct hnd *p;
    u32 r, k;
    for (;;) {
        if (!(p = pend(h, 0)))          /* jedes Mal: ein anderer Thread
                                           kann es geschlossen haben      */
            return FALSE;
        if (!n)
            return TRUE;
        r = SysPipe(W32P_PEEK, p->v, 0);
        if (r != 0xFFFFFFFFUL && (k = LOWORD(r)) != 0) {
            k = SysPipe(W32P_READ, p->v, k < n ? k : n);
            mcpy(b, IOBUF, k);
            if (done)
                *done = k;
            return TRUE;
        }
        if (r == 0xFFFFFFFFUL || !(r & 0x10000))
            return fail(ERROR_BROKEN_PIPE);
        SysThr(W32T_WAIT, PIPE_MS, 0);
    }
}
BOOL pipe_write(HANDLE h, const void *b, u32 n, LPDWORD done)
{
    struct hnd *p;
    u32 r, k, o = 0;
    while (o < n) {
        if (!(p = pend(h, FL_WR)))
            return FALSE;
        k = n - o < 0x800 ? n - o : 0x800;
        mcpy(IOBUF, (const u8 *)b + o, k);
        if ((r = SysPipe(W32P_WRITE, p->v, k)) == 0xFFFFFFFFUL)
            return fail(ERROR_BROKEN_PIPE);
        o += r;
        if (done)
            *done = o;
        if (r < k)                      /* voll                           */
            SysThr(W32T_WAIT, PIPE_MS, 0);
    }
    return pend(h, FL_WR) != 0;
}
/* b wird nur gefuellt, soweit etwas da ist; ohne es zu entnehmen kann das
   der Kernel, gebraucht hat es noch kein Programm */
K32 BOOL WINAPI PeekNamedPipe(HANDLE h, LPVOID b, DWORD n, LPDWORD k, LPDWORD all, LPDWORD left)
{
    struct hnd *p = pend(h, 0);
    u32 r;
    if (!p)
        return FALSE;
    if (b && n)
        return fail(ERROR_CALL_NOT_IMPLEMENTED);
    r = SysPipe(W32P_PEEK, p->v, 0);
    if (r == 0xFFFFFFFFUL || !r)
        return fail(ERROR_BROKEN_PIPE);
    if (k)
        *k = 0;
    if (all)
        *all = LOWORD(r);
    if (left)
        *left = 0;
    if (!LOWORD(r))                     /* wird in Schleifen gefragt      */
        SysThr(W32T_WAIT, PIPE_MS, 0);
    return TRUE;
}

/* geerbtes Standardhandle i als Griff, 0 = keines */
HANDLE pipe_inh(int i)
{
    u32 v = SysPipe(W32P_INH, i, 0);
    HANDLE h;
    if (!v || !(h = h_new(HIWORD(v) == W32PH_FILE ? H_FILE : H_PIPE, LOWORD(v))))
        return 0;
    h_get(h, 0)->fl = HIWORD(v) == W32PH_WR ? FL_WR : 0;
    return h;
}

/* ---- Textprogramme ------------------------------------------------------------- */
/* Handle des Kernels hinter Griff h, 0 = keines */
static u32 raw(HANDLE h)
{
    struct hnd *p;
    if (!h || h == INVALID_HANDLE_VALUE || !(p = h_get(h, 0)) ||
        (p->type != H_FILE && p->type != H_PIPE))
        return 0;
    return p->v;
}
/* Befehlszeile bei IOBUF; ev = Umgebung des Programms. -> wie W32P_RUN, 0
   auch, wenn nichts umgeleitet ist */
u32 pipe_run(const HANDLE *h, const char *ev, BOOL inh)
{
    u32 a = raw(h[0]), b = raw(h[1]), c = raw(h[2]), n, k = 0;
    char *o = IOBUF + 0x400;
    if (!(a | b | c))
        return 0;
    for (; *ev; ev += n) {
        n = slen(ev) + 1;
        if (k + n + 1 > 0x1000)
            break;
        mcpy(o + k, ev, n);
        k += n;
    }
    o[k++] = 0;
    mset(o + k, 0, 32 * 8);             /* dahinter die vererbten Griffe  */
    if (inh)
        obj_list((u16 *)(o + k), 31);
    return SysPipe(W32P_RUN, a | b << 16, c);
}
/* Rueckgabewert eines Prozesses (v aus dem Griff), STILL_ACTIVE */
u32 proc_rc(u32 v)
{
    u32 r;
    if (!HIWORD(v))                     /* Task der Oberflaeche           */
        return SysAlive(v) ? STILL_ACTIVE : SysPipe(W32P_OLD, v, 0);
    r = SysPipe(W32P_RC, LOWORD(v), 0);
    return r == 0xFFFFFFFFUL ? STILL_ACTIVE : r;
}
