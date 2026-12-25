/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL fuer Win32s - Universal Thunk (UTRegister, UTUnRegister):
 * ein Win32-Programm ruft seine eigene 16-Bit-DLL. Bei Win32s zeigen die
 * Selektoren der 16-Bit-Seite auf denselben Speicher; hier bekommt sie eine
 * Kopie, und was sich geaendert hat, geht zurueck (gui/w32ut.c). Diese Seite
 * stellt fest, welche Stuecke gebraucht werden: den Puffer und alles, worauf
 * die Zeiger der Umsetzliste zeigen, je hoechstens 64 KB.
 */
#include "k32.h"

#define NUT 8                           /* DLLs je Programm               */
typedef DWORD (WINAPI *UT32PROC)(LPVOID buf, DWORD user, LPVOID *list);

static struct ut { HMODULE mod; u32 lib, fn, cb; } ut[NUT];

/* so viel gehoert ab p zusammen: Rest des Blocks der Halde, sonst der
   belegten Seiten */
static u32 extent(u32 p)
{
    MEMORY_BASIC_INFORMATION m;
    u32 n = heap_len((void *)p);
    if (!n) {
        if (!VirtualQuery((LPCVOID)p, &m, sizeof(m)) || m.State != MEM_COMMIT)
            return 0x1000 - (p & 0xFFF);
        n = (u32)m.BaseAddress + m.RegionSize - p;
    }
    return n > W32UT_MAX ? W32UT_MAX : n;
}
static void add(struct w32ut *u, u32 p)
{
    u32 i;
    for (i = 0; i < u->nreg; i++)
        if (p >= u->r[i].off && p - u->r[i].off < u->r[i].len)
            return;
    if (p < 0x10000UL || u->nreg == W32UT_NREG)
        return;
    u->r[i].off = p;
    u->r[i].len = extent(p);
    u->nreg++;
}
static DWORD call(u32 k, LPVOID buf, DWORD user, LPVOID *list)
{
    struct w32ut u;
    if (!ut[k].fn)
        return 0;
    mset(&u, 0, sizeof(u));
    u.fn = ut[k].fn;
    u.buf = (u32)buf;
    u.user = user;
    add(&u, (u32)buf);
    for (; list && *list && u.nvar < W32UT_NVAR; list++) {
        u.var[u.nvar++] = (u32)*list;
        add(&u, (u32)*list);
        add(&u, *(u32 *)*list);
    }
    return SysUtCall(&u);
}
#define T(k) static DWORD WINAPI t##k(LPVOID b, DWORD u, LPVOID *l) { return call(k, b, u, l); }
T(0) T(1) T(2) T(3) T(4) T(5) T(6) T(7)
static const UT32PROC thk[NUT] = { t0, t1, t2, t3, t4, t5, t6, t7 };

K32 BOOL WINAPI UTRegister(HMODULE mod, LPCSTR dll, LPCSTR init, LPCSTR proc, UT32PROC *out,
                           FARPROC cb, LPVOID buf)
{
    struct w32ut u;
    char p[MAX_PATH];
    u32 i, k, o;
    for (i = 0; i < NUT; i++)           /* je Modul nur eine              */
        if (ut[i].fn && ut[i].mod == mod)
            return fail(ERROR_SERVICE_EXISTS);
    for (i = 0; i < NUT && ut[i].fn; i++)
        ;
    if (i == NUT || !dll || !proc || !out)
        return fail(ERROR_NOT_ENOUGH_MEMORY);
    /* neben dem Modul, sonst sucht LoadLibrary der 16-Bit-Seite          */
    k = GetModuleFileNameA(mod, p, sizeof(p));
    for (o = k; o && p[o - 1] != '\\'; o--)
        ;
    scpy(p + o, dll, sizeof(p) - o);
    if (GetFileAttributesA(p) == 0xFFFFFFFFUL)
        scpy(p, dll, sizeof(p));
    mset(&u, 0, sizeof(u));
    u.dll = (u32)p;
    u.init = (u32)init;
    u.proc = (u32)proc;
    u.cb = (u32)cb;
    u.buf = (u32)buf;
    add(&u, (u32)buf);
    if (!SysUtReg(&u))
        return fail(ERROR_DLL_INIT_FAILED);
    ut[i].mod = mod;
    ut[i].lib = u.lib;
    ut[i].fn = u.fn;
    *out = thk[i];
    return TRUE;
}
K32 VOID WINAPI UTUnRegister(HMODULE mod)
{
    u32 i;
    for (i = 0; i < NUT; i++)
        if (ut[i].fn && ut[i].mod == mod) {
            SysUtFree(ut[i].lib);
            ut[i].fn = 0;
        }
}
