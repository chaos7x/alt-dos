/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16.EXE: laedt ein FX-Programm der 6.x (include/fx.h) und fuehrt
 * es aus. DosExecPgm (fapi/exec.c) ruft: FAPI16 "C:\\PFAD\\PROG.EXE" Argumente. Der
 * Kernel sieht einen gewoehnlichen Prozess, der ein paar eigene Selektoren hat. */
#include "f16.h"

struct seg seg[NSEG];
struct thr thr0, *thrs = &thr0, *cur = &thr0;
unsigned nthr = 1, f16_flags;
char f16_args[FAPI_ARGLEN];
char f16_name[FAPI_ARGLEN];

void f16_die(const char *t)
{
    DosWrite(STDERR, f16_name, lib_len(f16_name));
    DosWrite(STDERR, ": ", 2);
    DosWrite(STDERR, t, lib_len(t));
    DosWrite(STDERR, "\r\n", 2);
    DosExit(255);
}

/* --- Segmente --- */

int seg_set(unsigned i, u32 base, u32 size, unsigned kind, int code)
{
    u32 d[2], lim = size - 1, big = 0;
    if (lim > 0xFFFFF) {
        lim >>= 12;
        big = 0x800000;
    }
    d[0] = (lim & 0xFFFF) | base << 16;
    d[1] = (base >> 16 & 0xFF) | 0x8000 | (code & 1 ? 0x7A00 : 0x7200) | (code & 2 ? 0x400000 : 0) | big |
           (lim & 0xF0000) | (base & 0xFF000000);
    if (nk4(NK_VCPU, NKVC_LDT, i, 1, d))
        return 0;
    seg[i].base = base;
    seg[i].size = size;
    seg[i].kind = (u8)kind;
    return 1;
}

u16 seg_new(u32 base, u32 size, unsigned kind)
{
    static unsigned next = 2;
    unsigned i, n;
    for (n = 0, i = next; n < NSEG; n++, i++) {
        if (i >= SEG_GATE)
            i = 2;
        if (!seg[i].size) {
            if (!seg_set(i, base, size, kind, 0))
                return 0;
            next = i + 1;
            return SEL(i);
        }
    }
    return 0;
}

u16 seg_alloc(u32 size)
{
    unsigned a = DosAllocMem(size);
    u16 s;
    if (FAPI_FAILED(a))
        return 0;
    s = seg_new(a, size, SK_OWN);
    if (!s)
        DosFreeMem(a);
    return s;
}

int seg_ok(u32 s) { return (s & 7) == 7 && (s & 0xFFFF) >> 3 < NSEG && seg[(s & 0xFFFF) >> 3].size; }

int seg_free(u16 s)
{
    static const u32 leer[2];
    unsigned i = s >> 3;
    if (!seg_ok(s) || i < 2 || i == SEG_GATE)
        return 0;
    nk4(NK_VCPU, NKVC_LDT, i, 1, leer);
    if (seg[i].kind == SK_WIN)
        seg[i - 1].size = seg[i + 1].size = 0;
    if (seg[i].kind == SK_OWN || seg[i].kind == SK_WIN)
        DosFreeMem(seg[i].base);
    else if (seg[i].kind == SK_SHARE)
        shr_free(seg[i].base);
    seg[i].size = 0;
    return 1;
}

void *far_ptr(u32 p, u32 n)
{
    struct seg *s = &seg[p >> 19];
    if (!seg_ok(p >> 16) || (p & 0xFFFF) + n > s->size)
        return 0;
    return (void *)(s->base + (p & 0xFFFF));
}

/* Fenster fuer 32-Bit-Code (SEG_W32WIN): PLAY und die Dekoder in *.COD. Belegt wird
 * hier wie ueberall erst beim Zugriff */
unsigned seg_ctl(unsigned op, unsigned c, struct fapi_w32mem *m)
{
    unsigned i, a, n = c << 16;
    if (op == SEG_W32WIN) {
        if (c < 4 || c > 1024)
            return FAPI_ERROR;
        for (i = 2; i < SEG_GATE - 3 && (seg[i].size || seg[i + 1].size || seg[i + 2].size); i++)
            ;
        a = i < SEG_GATE - 3 ? DosAllocMem(n) : FAPI_ERROR;
        if (FAPI_FAILED(a))
            return FAPI_ERROR;
        seg_set(i, a, n, SK_ALIAS, 3);
        seg_set(i + 1, a, n, SK_WIN, 2);
        seg_set(i + 2, a + n - 0x10000, 0x10000, SK_ALIAS, 0);
        return SEL(i);
    }
    if (op != SEG_W32MEM || !m || !seg_ok(c) || seg[c >> 3].kind != SK_WIN || !m->len ||
        m->off < 0x10000 || m->off >= seg[c >> 3].size || m->len > seg[c >> 3].size - m->off)
        return FAPI_ERROR;
    if (m->op != W32M_SEG)
        return m->op > W32M_SEG ? FAPI_ERROR : 0;
    a = m->len > 0x10000 ? 0 : seg_new(seg[c >> 3].base + m->off, m->len, SK_ALIAS);
    return a ? a : FAPI_ERROR;
}

/* --- Laden --- */

/* Texte der Sprache aus LANG= in das Abbild einsetzen (kernel/nls.c der 6.x) */
static void lang(unsigned h, u32 at, u8 *img, u32 size)
{
    struct fx_res r;
    struct fx_res_ent e;
    char l[4];
    u16 t[2];
    u32 p;
    unsigned i;

    if (FAPI_FAILED(DosGetEnv("LANG", l, sizeof l)) || !l[0] || !l[1])
        return;
    p = at;
    DosSeek(h, (unsigned long *)&p);
    if (DosRead(h, &r, sizeof r) != sizeof r || r.sig != FX_RES_SIG)
        return;
    for (i = 0; ; i++) {
        if (i == r.count || DosRead(h, &e, sizeof e) != sizeof e)
            return;
        if (e.type == FXR_LANG && e.id == ((l[0] & 0xDF) | (l[1] & 0xDF) << 8))
            break;
    }
    p = at + e.off;
    DosSeek(h, (unsigned long *)&p);
    for (;;) {
        if (DosRead(h, t, 4) != 4 || t[0] >= size || t[1] > size - t[0] ||
            DosRead(h, img + t[0], t[1]) != t[1])
            return;
    }
}

static void load(const char *n)
{
    struct fx_header x;
    unsigned h = DosOpen(n), a;
    u32 at, data;
    u16 mz[32];

    if (FAPI_FAILED(h))
        f16_die("nicht gefunden");
    if (DosRead(h, mz, 64) != 64 || mz[0] != 0x5A4D)
        f16_die("kein Programm");
    at = mz[30] | (u32)mz[31] << 16;
    DosSeek(h, (unsigned long *)&at);
    if (DosRead(h, &x, sizeof x) < sizeof x - 4 || x.sig[0] != FX_SIG0 || x.sig[1] != FX_SIG1 ||
        x.version != FX_VERSION2 || x.flags & FX_FLAG_DRIVER || !x.code_size ||
        x.code_size > x.image_size || x.code_size & 15 || x.entry >= x.code_size)
        f16_die("kein FAPI-Programm f\x81r diese Version");
    data = (u32)(x.image_size - x.code_size) + x.bss_size + x.stack_size;
    if (data > 0x10000)
        f16_die("Datensegment zu gro\xE1");
    data = (data + 1) & ~1u;
    a = DosAllocMem(x.code_size + data);
    if (FAPI_FAILED(a))
        f16_die("Zu wenig Speicher");
    at = x.image_off;
    DosSeek(h, (unsigned long *)&at);
    if (DosRead(h, (void *)a, x.image_size) != x.image_size)
        f16_die("Lesefehler");
    if (x.flags & FX_FLAG_RES)
        lang(h, x.res_off, (u8 *)a, x.image_size);
    DosClose(h);
    f16_flags = x.flags;
    /* Gate-Zeiger bei DS:2 (apps/crt0.asm) */
    ((u16 *)(a + x.code_size))[1] = 0;
    ((u16 *)(a + x.code_size))[2] = SEL(SEG_GATE);
    if (!seg_set(0, a, x.code_size, SK_ALIAS, 1) ||
        !seg_set(1, a + x.code_size, data, SK_ALIAS, 0) ||
        !seg_set(SEG_GATE, (u32)f16_gate, 512, SK_ALIAS, 3))
        f16_die("Zu wenig Speicher");
    thr0.hss = 0x23;
    thr0.ss = SEL_DATA;
    thr0.top = data;
    f16_run(&thr0, SEL_CODE, x.entry, SEL_DATA, data & 0xFFFF, SEL_DATA, 0);
}

void main(void)
{
    static char a[FAPI_ARGLEN];
    const char *p = a, *b;
    unsigned n = 0;

    DosGetArgs(a);
    if (*p == '"')
        for (p++; *p && *p != '"'; p++)
            f16_name[n++] = *p;
    if (!n) {
        puts("FAPI16 startet Programme der AT-DOS-Versionen 5 und 6. Der Befehls-\r\n"
             "interpreter ruft es von selbst auf.\r\n");
        DosExit(1);
    }
    if (*p)
        p++;
    while (*p == ' ')
        p++;
    memcpy(f16_args, p, lib_len(p) + 1);
    for (p = b = f16_name; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    for (n = 0; b[n] && b[n] != '.' && n < sizeof a - 1; n++)
        a[n] = b[n];
    a[n] = 0;
    lib_title(a);
    load(f16_name);
}
