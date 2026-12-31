/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Speicher - VirtualAlloc ueber eine Tabelle der 16384
 * Seiten des Fensters, Halden mit Randmarken, Global.../Local... auf der
 * Halde des Prozesses. docs/WIN32S.md.
 */
#include "k32.h"

/* ---- Seiten --------------------------------------------------------------- */
#define NPG     (W32_WIN >> 12)
#define NSLOT   (W32_WIN >> 16)
#define HI_LIM  (W32_STKTOP - 0x100000UL)       /* darueber der Stapel    */
/* 0 frei, 1 vorgemerkt, sonst belegt mit PAGE_... = 1 << (Wert - 2) */
static u8  pg[NPG];
static u16 slot[NSLOT];                 /* erster Platz des Blocks + 1    */

static u8 enc(u32 prot)
{
    u8 n = 2;
    for (prot &= 0xFF; prot > 1; prot >>= 1)
        n++;
    return n;
}
static u32 mop(u8 c)                    /* Zugriff fuer SysMem            */
{
    u32 p = 1UL << (c - 2);
    return p & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY) ?
           M_RW : p == PAGE_NOACCESS ? M_NONE : M_RO;
}
void mem_map(u32 base, u32 size, u8 prot)
{
    u32 i;
    for (i = base >> 16; i <= (base + size - 1) >> 16; i++)
        slot[i] = (u16)(base >> 16) + 1;
    for (i = base >> 12; i <= (base + size - 1) >> 12; i++)
        pg[i] = prot;
}
void mem_init(void)
{
    mem_map(0, 0x10000, 1);
    mem_map(START->stk_low, W32_STKTOP - START->stk_low, enc(PAGE_READWRITE));
    mem_map(W32_K32BASE, 0x100000, enc(PAGE_READWRITE));
    pg[(START->stk_low >> 12)] = 1;
}

static BOOL prot_ok(u32 p)
{
    p &= ~(u32)(PAGE_GUARD | PAGE_NOCACHE);
    return p && p < 0x100 && !(p & (p - 1));
}
/* Seiten a..b (ohne b) belegen */
static BOOL commit(u32 a, u32 b, u32 prot)
{
    u32 i, k;
    u8 c = enc(prot), o;
    for (i = a; i < b; i = k) {         /* Laeufe gleicher Art            */
        o = pg[i];
        for (k = i; k < b && pg[k] == o; k++)
            ;
        if (o == c)
            continue;
        if (o == 1) {
            if (SysMem(M_COMMIT, i << 12, (k - i) << 12)) {
                /* zurueck, was dieser Aufruf belegt hat, bleibt vorgemerkt */
                return fail(ERROR_NOT_ENOUGH_MEMORY);
            }
            if (mop(c) != M_RW)
                SysMem(mop(c), i << 12, (k - i) << 12);
        } else if (mop(o) != mop(c))
            SysMem(mop(c), i << 12, (k - i) << 12);
        mset(pg + i, c, k - i);
    }
    return TRUE;
}
K32 LPVOID WINAPI VirtualAlloc(LPVOID addr, SIZE_T n, DWORD type, DWORD prot)
{
    u32 a = (u32)addr, s, k, i, f;
    if (!n || !prot_ok(prot) || !(type & (MEM_COMMIT | MEM_RESERVE)) || n > W32_WIN) {
        err(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (a && !(type & MEM_RESERVE)) {   /* in Vorgemerktem belegen        */
        s = a >> 12;
        k = (a + n + 0xFFF) >> 12;
        for (i = s; i < k; i++)
            if (i >= NPG || !pg[i] || slot[i >> 4] != slot[s >> 4]) {
                err(ERROR_INVALID_ADDRESS);
                return 0;
            }
        return commit(s, k, prot) ? (LPVOID)(s << 12) : 0;
    }
    if (a) {
        k = ((a & 0xFFFF) + n + 0xFFFF) >> 16;
        s = a >> 16;
        for (i = s; i < s + k; i++)
            if (i >= HI_LIM >> 16 || slot[i]) {
                err(ERROR_INVALID_ADDRESS);
                return 0;
            }
        i = ((a & 0xFFFF) + n + 0xFFF) >> 12;
    } else {
        k = (n + 0xFFFF) >> 16;
        i = (n + 0xFFF) >> 12;
        /* unten anfangen, aber die uebliche Wunschadresse der EXE (400000h)
           und darunter fuer DLLs mit niedriger Adresse erst spaeter nehmen */
        s = 0;
        for (f = type & MEM_TOP_DOWN ? 1 : 0x800000UL >> 16; ; f = 1) {
            u32 r = 0, x;
            for (x = f; x < HI_LIM >> 16; x++) {
                r = slot[x] ? 0 : r + 1;
                if (r >= k) {
                    s = x + 1 - k;
                    if (!(type & MEM_TOP_DOWN))
                        break;
                }
            }
            if (s || f == 1)
                break;
        }
        if (!s) {
            err(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
    }
    {
        u32 x;
        for (x = s; x < s + k; x++)
            slot[x] = (u16)s + 1;
    }
    mset(pg + (s << 4), 1, i);
    if ((type & MEM_COMMIT) && !commit(a ? a >> 12 : s << 4, (s << 4) + i, prot)) {
        VirtualFree((LPVOID)(s << 16), 0, MEM_RELEASE);
        err(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    return (LPVOID)(type & MEM_COMMIT && a ? a & ~0xFFFUL : s << 16);
}
/* Ende des Blocks, der im Platz s beginnt (Platznummer) */
static u32 blk_end(u32 s)
{
    u32 e = s;
    while (e < NSLOT && slot[e] == s + 1)
        e++;
    return e;
}
K32 BOOL WINAPI VirtualFree(LPVOID addr, SIZE_T n, DWORD type)
{
    u32 a = (u32)addr >> 12, b, i, k, s;
    if (a >= HI_LIM >> 12 || !slot[a >> 4] || slot[a >> 4] == 1)
        return fail(ERROR_INVALID_ADDRESS);
    s = slot[a >> 4] - 1;
    if (type == MEM_RELEASE) {
        if (n || ((u32)addr & 0xFFFF) || s != a >> 4)
            return fail(n ? ERROR_INVALID_PARAMETER : ERROR_INVALID_ADDRESS);
        b = blk_end(s) << 4;
    } else if (type == MEM_DECOMMIT) {
        b = n ? ((u32)addr + n + 0xFFF) >> 12 : blk_end(s) << 4;
        if (b > blk_end(s) << 4)
            return fail(ERROR_INVALID_PARAMETER);
    } else
        return fail(ERROR_INVALID_PARAMETER);
    for (i = a; i < b; i = k) {
        for (k = i; k < b && (pg[k] > 1) == (pg[i] > 1); k++)
            ;
        if (pg[i] > 1)
            SysMem(M_FREE, i << 12, (k - i) << 12);
    }
    if (type == MEM_RELEASE) {
        mset(pg + a, 0, b - a);
        for (i = s; i < b >> 4; i++)
            slot[i] = 0;
    } else
        for (i = a; i < b; i++)
            if (pg[i])
                pg[i] = 1;
    return TRUE;
}
K32 BOOL WINAPI VirtualProtect(LPVOID addr, SIZE_T n, DWORD prot, PDWORD old)
{
    u32 a = (u32)addr >> 12, b = ((u32)addr + n + 0xFFF) >> 12, i;
    if (!n || !prot_ok(prot) || !old)
        return fail(ERROR_INVALID_PARAMETER);
    for (i = a; i < b; i++)
        if (i >= NPG || pg[i] < 2)
            return fail(ERROR_INVALID_ADDRESS);
    *old = 1UL << (pg[a] - 2);
    return commit(a, b, prot);
}
K32 SIZE_T WINAPI VirtualQuery(LPCVOID addr, PMEMORY_BASIC_INFORMATION m, SIZE_T n)
{
    u32 a = (u32)addr >> 12, e, s;
    if (n < sizeof(*m) || a >= NPG)
        return 0;
    mset(m, 0, sizeof(*m));
    m->BaseAddress = (PVOID)(a << 12);
    s = slot[a >> 4];
    if (!s) {
        for (e = a; e < NPG && !slot[e >> 4]; e++)
            ;
        m->State = MEM_FREE;
        m->Protect = PAGE_NOACCESS;
    } else {
        for (e = a; e < NPG && slot[e >> 4] == s && pg[e] == pg[a]; e++)
            ;
        m->AllocationBase = (PVOID)((s - 1) << 16);
        m->AllocationProtect = PAGE_READWRITE;
        m->State = pg[a] > 1 ? MEM_COMMIT : pg[a] ? MEM_RESERVE : MEM_FREE;
        if (pg[a] > 1)
            m->Protect = 1UL << (pg[a] - 2);
        m->Type = mod_at(addr ? (u32)addr : 1) ? MEM_IMAGE : MEM_PRIVATE;
    }
    m->RegionSize = (e - a) << 12;
    return sizeof(*m);
}

/* ohne Zugriff pruefen: Tabelle statt Ausnahme */
static BOOL bad(u32 a, u32 n, BOOL wr)
{
    u32 e;
    if (!n)
        return FALSE;
    if (a + n < a || a + n > W32_WIN)
        return TRUE;
    for (e = (a + n - 1) >> 12, a >>= 12; a <= e; a++)
        if (pg[a] < 2 || mop(pg[a]) == M_NONE || (wr && mop(pg[a]) != M_RW))
            return TRUE;
    return FALSE;
}
K32 BOOL WINAPI IsBadReadPtr(const VOID *p, UINT_PTR n) { return bad((u32)p, n, FALSE); }
K32 BOOL WINAPI IsBadWritePtr(LPVOID p, UINT_PTR n) { return bad((u32)p, n, TRUE); }
K32 BOOL WINAPI IsBadHugeReadPtr(const VOID *p, UINT_PTR n) { return bad((u32)p, n, FALSE); }
K32 BOOL WINAPI IsBadHugeWritePtr(LPVOID p, UINT_PTR n) { return bad((u32)p, n, TRUE); }
K32 BOOL WINAPI IsBadCodePtr(FARPROC p) { return bad((u32)p, 1, FALSE); }
K32 BOOL WINAPI IsBadStringPtrA(LPCSTR s, UINT_PTR n)
{
    u32 a = (u32)s;
    for (; n; n--, a++) {
        if ((a == (u32)s || !(a & 0xFFF)) && bad(a, 1, FALSE))
            return TRUE;
        if (!*(const char *)a)
            break;
    }
    return FALSE;
}

/* ---- Halden --------------------------------------------------------------- */
/* Block: Kopf 8 Byte, Nutzdaten auf 8 Byte ausgerichtet. size = ganze Laenge,
   Bit 0 belegt, Bit 1: 8 Byte mehr als verlangt; prev = Laenge des vorigen
   Blocks, Bits 0-2: Byte mehr als verlangt. Bereiche wachsen am Ende */
struct blk { u32 size, prev; struct blk *fn, *fp; };
#define USED   1
#define EXTRA8 2
#define BS(b)  ((b)->size & ~7UL)
#define BP(b)  ((b)->prev & ~7UL)
#define NEXT(b) ((struct blk *)((u8 *)(b) + BS(b)))
#define PREV(b) ((struct blk *)((u8 *)(b) - BP(b)))
#define DATA_(b) ((void *)((u8 *)(b) + 8))
#define BLK(p) ((struct blk *)((u8 *)(p) - 8))
struct region { struct region *next; u32 end, lim, x; };  /* end: Schluss-
                                           marke, lim: vorgemerkt bis     */
struct heap { u32 magic; struct region *reg; struct blk *free; u32 max; };
#define HMAGIC 0x50414548UL
#define STEP   0x4000UL
HANDLE heap0;

static void f_add(struct heap *h, struct blk *b)
{
    b->fp = 0;
    b->fn = h->free;
    if (b->fn)
        b->fn->fp = b;
    h->free = b;
}
static void f_del(struct heap *h, struct blk *b)
{
    if (b->fp)
        b->fp->fn = b->fn;
    else
        h->free = b->fn;
    if (b->fn)
        b->fn->fp = b->fp;
}
/* b (nicht in der Liste) freigeben und mit den Nachbarn vereinen */
static struct blk *f_join(struct heap *h, struct blk *b)
{
    struct blk *n;
    b->size &= ~7UL;
    n = NEXT(b);
    if (!(n->size & USED)) {
        f_del(h, n);
        b->size += BS(n);
    }
    if (BP(b) && !(PREV(b)->size & USED)) {
        n = PREV(b);
        f_del(h, n);
        n->size += BS(b);
        b = n;
    }
    n = NEXT(b);
    n->prev = BS(b) | (n->prev & 7);
    f_add(h, b);
    return b;
}
/* Bereich r um mindestens n Byte verlaengern -> freier Block */
static struct blk *r_grow(struct heap *h, struct region *r, u32 n)
{
    struct blk *b = (struct blk *)r->end;
    u32 top = r->end + 8, nt;           /* belegt bis top (Seitengrenze)  */
    n = (n + 8 + STEP - 1) & ~(STEP - 1);
    if (n > r->lim - top) {
        n = r->lim - top;
        if (!n)
            return 0;
    }
    if (!VirtualAlloc((void *)top, n, MEM_COMMIT, PAGE_READWRITE))
        return 0;
    nt = top + n - 8;
    b->size = nt - r->end;
    ((struct blk *)nt)->size = USED;
    ((struct blk *)nt)->prev = b->size;
    r->end = nt;
    return f_join(h, b);
}
static struct region *r_new(u32 n, u32 head)
{
    struct region *r;
    struct blk *e;
    u32 res = (n + 0x10000UL + 0xFFFF) & ~0xFFFFUL, com;
    if (res < 0x100000UL)
        res = 0x100000UL;
    if (!(r = VirtualAlloc(0, res, MEM_RESERVE, PAGE_READWRITE)) &&
        !(r = VirtualAlloc(0, res = (n + 0x1FFFF) & ~0xFFFFUL, MEM_RESERVE, PAGE_READWRITE)))
        return 0;
    com = 0x1000;
    if (!VirtualAlloc(r, com, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(r, 0, MEM_RELEASE);
        return 0;
    }
    r->next = 0;
    r->lim = (u32)r + res;
    r->end = (u32)r + com - 8;
    e = (struct blk *)((u8 *)r + head);         /* erster Block: frei     */
    e->size = r->end - (u32)e;
    e->prev = 0;
    ((struct blk *)r->end)->size = USED;
    ((struct blk *)r->end)->prev = e->size;
    return r;
}
#define RHEAD ((sizeof(struct region) + sizeof(struct heap) + 7) & ~7UL)

K32 HANDLE WINAPI HeapCreate(DWORD fl, SIZE_T init, SIZE_T max)
{
    struct region *r = r_new(max ? max : init, RHEAD);
    struct heap *h;
    (void)fl;
    if (!r)
        return 0;
    h = (struct heap *)(r + 1);
    h->magic = HMAGIC;
    h->reg = r;
    h->free = 0;
    h->max = max;
    f_add(h, (struct blk *)((u8 *)r + RHEAD));
    return h;
}
static struct heap *hp(HANDLE h)
{
    struct heap *p = (struct heap *)h;
    if (p && p->magic == HMAGIC)
        return p;
    err(ERROR_INVALID_HANDLE);
    return 0;
}
K32 BOOL WINAPI HeapDestroy(HANDLE hh)
{
    struct heap *h = hp(hh);
    struct region *r, *n, *first;
    if (!h || hh == heap0)
        return FALSE;
    h->magic = 0;
    first = (struct region *)h - 1;
    for (r = h->reg; r; r = n) {
        n = r->next;
        if (r != first)
            VirtualFree(r, 0, MEM_RELEASE);
    }
    VirtualFree(first, 0, MEM_RELEASE);
    return TRUE;
}
K32 HANDLE WINAPI GetProcessHeap(void) { return heap0; }

static u32 need(u32 n)                  /* Blocklaenge fuer n Byte        */
{
    n = ((n + 7) & ~7UL) + 8;
    return n < 16 ? 16 : n;
}
/* freien Block b (nicht in der Liste) mit s Byte belegen, Rest frei */
static void *take(struct heap *h, struct blk *b, u32 s, u32 n)
{
    struct blk *r;
    u32 have = BS(b), sl;
    if (have - s >= 16) {
        r = (struct blk *)((u8 *)b + s);
        r->size = have - s;
        r->prev = s;
        NEXT(r)->prev = r->size | (NEXT(r)->prev & 7);
        b->size = s | USED;             /* sonst vereint f_join beide      */
        NEXT(b)->prev = s | (NEXT(b)->prev & 7);
        f_join(h, r);
        have = s;
    }
    sl = have - 8 - n;
    b->size = have | USED | (sl & 8 ? EXTRA8 : 0);
    b->prev = BP(b) | (sl & 7);
    return DATA_(b);
}
K32 LPVOID WINAPI HeapAlloc(HANDLE hh, DWORD fl, SIZE_T n)
{
    struct heap *h = hp(hh);
    struct blk *b;
    struct region *r;
    u32 s = need(n);
    void *p;
    if (!h || n > W32_WIN)
        goto no;
    for (b = h->free; b && BS(b) < s; b = b->fn)
        ;
    if (!b) {
        for (r = h->reg; r; r = r->next)
            if (r->lim - r->end - 8 >= s && (b = r_grow(h, r, s)) != 0) {
                if (BS(b) >= s)
                    break;
                b = 0;
            }
        if (!b) {
            if (!(r = r_new(s + 64, (sizeof(struct region) + 7) & ~7UL)))
                goto no;
            r->next = h->reg;
            h->reg = r;
            b = (struct blk *)((u8 *)r + ((sizeof(struct region) + 7) & ~7UL));
            f_add(h, b);
            if (BS(b) < s && (!(b = r_grow(h, r, s)) || BS(b) < s))
                goto no;
        }
    }
    f_del(h, b);
    p = take(h, b, s, n);
    if (fl & HEAP_ZERO_MEMORY)
        mset(p, 0, n);
    return p;
no:
    err(ERROR_NOT_ENOUGH_MEMORY);
    if (fl & HEAP_GENERATE_EXCEPTIONS)
        RaiseException(STATUS_NO_MEMORY, 0, 0, 0);
    return 0;
}
/* gehoert p zu einem belegten Block der Halde? */
static struct blk *owned(struct heap *h, const void *p)
{
    struct region *r;
    struct blk *b = BLK(p);
    if (!h || ((u32)p & 7))
        return 0;
    for (r = h->reg; r; r = r->next)
        if ((u32)p > (u32)r && (u32)p < r->end)
            return (b->size & USED) && BS(b) >= 16 && (u32)NEXT(b) <= r->end &&
                   BP(NEXT(b)) == BS(b) ? b : 0;
    return 0;
}
static u32 bytes(const struct blk *b)
{
    return BS(b) - 8 - (b->prev & 7) - (b->size & EXTRA8 ? 8 : 0);
}
K32 BOOL WINAPI HeapFree(HANDLE hh, DWORD fl, LPVOID p)
{
    struct heap *h = hp(hh);
    struct region *r, **q;
    struct blk *b;
    (void)fl;
    if (!p)
        return TRUE;
    if (!(b = owned(h, p)))
        return fail(ERROR_INVALID_PARAMETER);
    b = f_join(h, b);
    if (((u32)NEXT(b) & 0xFFF) != 0xFF8)        /* nicht vor einer Schlussmarke   */
        return TRUE;
    /* grosses Ende eines Bereichs zurueck an das System */
    for (q = &h->reg; (r = *q) != 0; q = &r->next)
        if ((u32)NEXT(b) == r->end) {
            u32 a = ((u32)b + 24 + 0xFFF) & ~0xFFFUL;
            if (r != (struct region *)h - 1 && !BP(b)) {
                f_del(h, b);
                *q = r->next;
                VirtualFree(r, 0, MEM_RELEASE);
            } else if (r->end + 8 > a + 0x20000UL) {
                a += 0x8000;            /* etwas Vorrat bleibt            */
                VirtualFree((void *)a, r->end + 8 - a, MEM_DECOMMIT);
                r->end = a - 8;
                b->size = r->end - (u32)b;
                NEXT(b)->size = USED;
                NEXT(b)->prev = b->size;
            }
            break;
        }
    return TRUE;
}
K32 SIZE_T WINAPI HeapSize(HANDLE hh, DWORD fl, LPCVOID p)
{
    struct blk *b = owned(hp(hh), p);
    (void)fl;
    if (!b) {
        err(ERROR_INVALID_PARAMETER);
        return 0xFFFFFFFFUL;
    }
    return bytes(b);
}
u32 heap_len(const void *p)
{
    struct blk *b = owned((struct heap *)heap0, p);
    return b ? bytes(b) : 0;
}
K32 LPVOID WINAPI HeapReAlloc(HANDLE hh, DWORD fl, LPVOID p, SIZE_T n)
{
    struct heap *h = hp(hh);
    struct blk *b = owned(h, p), *x;
    u32 s = need(n), old;
    void *q;
    if (!b || n > W32_WIN) {
        err(b ? ERROR_NOT_ENOUGH_MEMORY : ERROR_INVALID_PARAMETER);
        return 0;
    }
    old = bytes(b);
    x = NEXT(b);
    if (BS(b) >= s || (!(x->size & USED) && BS(b) + BS(x) >= s)) {
        if (BS(b) < s) {
            f_del(h, x);
            b->size += BS(x);
            NEXT(b)->prev = BS(b) | (NEXT(b)->prev & 7);
        }
        q = take(h, b, s, n);
    } else {
        if (fl & HEAP_REALLOC_IN_PLACE_ONLY || !(q = HeapAlloc(hh, fl & ~HEAP_ZERO_MEMORY, n))) {
            err(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
        mcpy(q, p, old);
        HeapFree(hh, 0, p);
    }
    if ((fl & HEAP_ZERO_MEMORY) && n > old)
        mset((u8 *)q + old, 0, n - old);
    return q;
}
K32 BOOL WINAPI HeapValidate(HANDLE hh, DWORD fl, LPCVOID p)
{
    struct heap *h = hp(hh);
    struct region *r;
    struct blk *b;
    u32 last;
    (void)fl;
    if (!h)
        return FALSE;
    if (p)
        return owned(h, p) != 0;
    for (r = h->reg; r; r = r->next) {
        b = (struct blk *)((u8 *)r + (r == (struct region *)h - 1 ? RHEAD : (sizeof(*r) + 7) & ~7UL));
        for (last = 0; (u32)b < r->end; b = NEXT(b)) {
            if (BP(b) != last || BS(b) < 16)
                return FALSE;
            last = BS(b);
        }
        if ((u32)b != r->end || BP(b) != last)
            return FALSE;
    }
    return TRUE;
}
K32 SIZE_T WINAPI HeapCompact(HANDLE hh, DWORD fl)
{
    struct heap *h = hp(hh);
    struct blk *b;
    u32 m = 0;
    (void)fl;
    if (h)
        for (b = h->free; b; b = b->fn)
            if (BS(b) - 8 > m)
                m = BS(b) - 8;
    return m;
}
K32 BOOL WINAPI HeapLock(HANDLE h) { return hp(h) != 0; }
K32 BOOL WINAPI HeapUnlock(HANDLE h) { return hp(h) != 0; }
K32 BOOL WINAPI HeapWalk(HANDLE hh, LPPROCESS_HEAP_ENTRY e)
{
    struct heap *h = hp(hh);
    struct region *r;
    struct blk *b;
    if (!h)
        return FALSE;
    if (!e->lpData) {
        r = h->reg;
        b = 0;
    } else {
        b = BLK(e->lpData);
        for (r = h->reg; r && !((u32)b > (u32)r && (u32)b < r->end); r = r->next)
            ;
        if (!r)
            return fail(ERROR_INVALID_PARAMETER);
        b = NEXT(b);
    }
    for (; r; r = r->next, b = 0) {
        if (!b)
            b = (struct blk *)((u8 *)r + (r == (struct region *)h - 1 ? RHEAD : (sizeof(*r) + 7) & ~7UL));
        if ((u32)b < r->end) {
            mset(e, 0, sizeof(*e));
            e->lpData = DATA_(b);
            e->cbData = b->size & USED ? bytes(b) : BS(b) - 8;
            e->cbOverhead = (BYTE)(BS(b) - e->cbData);
            e->wFlags = b->size & USED ? PROCESS_HEAP_ENTRY_BUSY : 0;
            return TRUE;
        }
    }
    return fail(ERROR_NO_MORE_ITEMS);
}
void *zalloc(u32 n) { return HeapAlloc(heap0, HEAP_ZERO_MEMORY, n); }

/* ---- Global..., Local... -------------------------------------------------- */
/* GMEM_FIXED: Zeiger auf der Halde. Sonst ein Eintrag von 8 Byte; der Griff
   zeigt 4 Byte hinter seinen Anfang, daran ist er zu erkennen. Dort steht wie
   bei Microsoft die Adresse des Blocks: Programme lesen *h statt LocalLock
   (SPY aus dem Win32-SDK) */
struct gh { u16 magic; u8 lock, fl; void *p; };
#define GMAG 0x4847
static struct gh *gh(HGLOBAL h)
{
    struct gh *g;
    if (((u32)h & 7) != 4)
        return 0;
    g = (struct gh *)((u32)h - 4);
    return owned((struct heap *)heap0, g) && g->magic == GMAG ? g : 0;
}
K32 HGLOBAL WINAPI GlobalAlloc(UINT fl, SIZE_T n)
{
    struct gh *g;
    u32 z = fl & GMEM_ZEROINIT ? HEAP_ZERO_MEMORY : 0;
    if (!(fl & GMEM_MOVEABLE))
        return HeapAlloc(heap0, z, n);
    if (!(g = zalloc(sizeof(*g))))
        return 0;
    g->magic = GMAG;
    g->fl = (u8)(fl >> 8);
    if (n && !(g->p = HeapAlloc(heap0, z, n))) {
        HeapFree(heap0, 0, g);
        return 0;
    }
    return (HGLOBAL)((u32)g + 4);
}
K32 LPVOID WINAPI GlobalLock(HGLOBAL h)
{
    struct gh *g = gh(h);
    if (g) {
        if (!g->p)
            err(ERROR_DISCARDED);
        else if (g->lock < 255)
            g->lock++;
        return g->p;
    }
    if (h && owned((struct heap *)heap0, h))
        return h;
    err(ERROR_INVALID_HANDLE);
    return 0;
}
K32 BOOL WINAPI GlobalUnlock(HGLOBAL h)
{
    struct gh *g = gh(h);
    if (!g)
        return TRUE;
    if (!g->lock)
        return fail(ERROR_NOT_LOCKED);
    if (--g->lock)
        return TRUE;
    return fail(NO_ERROR);
}
K32 HGLOBAL WINAPI GlobalHandle(LPCVOID p)
{
    struct region *r;
    struct blk *b;
    struct heap *h = (struct heap *)heap0;
    if (!owned(h, p)) {
        err(ERROR_INVALID_HANDLE);
        return 0;
    }
    /* Eintrag suchen, der auf p zeigt */
    for (r = h->reg; r; r = r->next)
        for (b = (struct blk *)((u8 *)r + (r == (struct region *)h - 1 ? RHEAD : (sizeof(*r) + 7) & ~7UL));
             (u32)b < r->end; b = NEXT(b))
            if ((b->size & USED) && bytes(b) == sizeof(struct gh)) {
                struct gh *g = DATA_(b);
                if (g->magic == GMAG && g->p == p)
                    return (HGLOBAL)((u32)g + 4);
            }
    return (HGLOBAL)p;
}
K32 SIZE_T WINAPI GlobalSize(HGLOBAL h)
{
    struct gh *g = gh(h);
    struct blk *b;
    if (g && !g->p)
        return 0;
    b = owned((struct heap *)heap0, g ? g->p : h);
    if (!b) {
        err(ERROR_INVALID_HANDLE);
        return 0;
    }
    return bytes(b);
}
K32 UINT WINAPI GlobalFlags(HGLOBAL h)
{
    struct gh *g = gh(h);
    if (g)
        return g->lock | (g->fl & 1 ? GMEM_DISCARDABLE : 0) | (g->p ? 0 : GMEM_DISCARDED);
    if (owned((struct heap *)heap0, h))
        return 0;
    err(ERROR_INVALID_HANDLE);
    return GMEM_INVALID_HANDLE;
}
K32 HGLOBAL WINAPI GlobalFree(HGLOBAL h)
{
    struct gh *g = gh(h);
    if (!h)
        return 0;
    if (!g)
        return HeapFree(heap0, 0, h) ? 0 : (err(ERROR_INVALID_HANDLE), h);
    if (g->p)
        HeapFree(heap0, 0, g->p);
    g->magic = 0;
    HeapFree(heap0, 0, g);
    return 0;
}
K32 HGLOBAL WINAPI GlobalReAlloc(HGLOBAL h, SIZE_T n, UINT fl)
{
    struct gh *g = gh(h);
    u32 z = fl & GMEM_ZEROINIT ? HEAP_ZERO_MEMORY : 0;
    void *p;
    if (!g) {
        if (fl & GMEM_MODIFY) {
            if (!(fl & GMEM_MOVEABLE))
                return h;
            if (!(g = zalloc(sizeof(*g))))
                return 0;
            g->magic = GMAG;
            g->p = h;
            return (HGLOBAL)((u32)g + 4);
        }
        return HeapReAlloc(heap0, z | (fl & GMEM_MOVEABLE ? 0 : HEAP_REALLOC_IN_PLACE_ONLY), h, n);
    }
    if (fl & GMEM_MODIFY) {
        g->fl = (u8)(fl >> 8);
        return h;
    }
    if (!n) {                           /* verwerfen                      */
        if (g->lock || !g->p)
            return g->lock ? 0 : h;
        HeapFree(heap0, 0, g->p);
        g->p = 0;
        return h;
    }
    if (!(p = g->p ? HeapReAlloc(heap0, z, g->p, n) : HeapAlloc(heap0, z, n)))
        return 0;
    g->p = p;
    return h;
}
K32 HLOCAL WINAPI LocalAlloc(UINT fl, SIZE_T n) { return GlobalAlloc(fl, n); }
K32 HLOCAL WINAPI LocalReAlloc(HLOCAL h, SIZE_T n, UINT fl) { return GlobalReAlloc(h, n, fl); }
K32 HLOCAL WINAPI LocalFree(HLOCAL h) { return GlobalFree(h); }
K32 LPVOID WINAPI LocalLock(HLOCAL h) { return GlobalLock(h); }
K32 BOOL WINAPI LocalUnlock(HLOCAL h) { return GlobalUnlock(h); }
K32 SIZE_T WINAPI LocalSize(HLOCAL h) { return GlobalSize(h); }
K32 HLOCAL WINAPI LocalHandle(LPCVOID p) { return GlobalHandle(p); }
K32 UINT WINAPI LocalFlags(HLOCAL h) { return GlobalFlags(h); }

K32 SIZE_T WINAPI GlobalCompact(DWORD n)
{
    MEMORYSTATUS m;                     /* nichts zu schieben: was frei ist */
    (void)n;
    GlobalMemoryStatus(&m);
    return m.dwAvailPhys < m.dwAvailVirtual ? m.dwAvailPhys : m.dwAvailVirtual;
}
K32 SIZE_T WINAPI LocalCompact(UINT n) { return GlobalCompact(n); }
static u32 kb2b(u32 k) { return k < 0x200000UL ? k << 10 : 0x7FFFFFFFUL; }     /* bis 2 GB */
K32 VOID WINAPI GlobalMemoryStatus(LPMEMORYSTATUS m)
{
    struct w32info *w = INFO;
    u32 i, fr = 0;
    SysInfo();
    for (i = 1; i < HI_LIM >> 16; i++)
        fr += !slot[i];
    m->dwLength = sizeof(*m);
    m->dwTotalPhys = kb2b(w->ram_kb);
    m->dwAvailPhys = kb2b(w->free_kb);
    m->dwTotalPageFile = kb2b(w->swap_kb + w->ram_kb);
    m->dwAvailPageFile = kb2b(w->swapfree_kb + w->free_kb);
    m->dwTotalVirtual = W32_WIN;
    m->dwAvailVirtual = fr << 16;
    m->dwMemoryLoad = w->ram_kb ? 100 - w->free_kb / ((w->ram_kb + 99) / 100) : 0;
    if (m->dwMemoryLoad > 100)
        m->dwMemoryLoad = 100;
}
