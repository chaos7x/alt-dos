/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: was die Module der 6.x (EMS, Maus) vom Kernel erwarten
 * (include/vdd.h; dort kernel/vdd.c und v86.c). Sie sind Teil dieses Programms. */
#include "box.h"
#define VDD_FLAT
#include "../../include/vdd.h"
#include "../../include/fapi_abi.h"

#define NMOD    5

typedef unsigned (*fn_t)(struct vdd_call *);
static struct vdd_reg mod[NMOD];
static unsigned nmod;

unsigned long box_ticks(void) { return M32(BDA, 0x6C); }

/* Takt der Module, die einen wollen (VS_TICK) */
void vdd_tick(void)
{
    struct vdd_call c;
    unsigned i;
    if (snd_tick == 2)
        snd_tick = 1;
    memset(&c, 0, sizeof c);
    c.flags = 1;                        /* wie vorn */
    for (i = 0; i < nmod; i++)
        if (mod[i].tick_off)
            ((fn_t)mod[i].tick_off)(&c);
}

void vdd_event(unsigned ev, unsigned val)
{
    struct vdd_call c;
    unsigned i;
    memset(&c, 0, sizeof c);
    c.fn = (u16)ev;
    c.val = (u16)val;
    for (i = 0; i < nmod; i++)
        if (mod[i].ev_off)
            ((fn_t)mod[i].ev_off)(&c);
}

static void regs(struct vdd_call *c)
{
    memset(c, 0, sizeof *c);
    c->ax = AX; c->bx = BX; c->cx = CX; c->dx = DX;
    c->si = SI; c->di = DI; c->ds = DS; c->es = ES;
    c->cs = (u16)cpu->cs; c->ip = (u16)cpu->eip;
    c->ss = (u16)cpu->ss; c->sp = (u16)cpu->esp;
    c->flags = (u16)(cpu->eflags & ~FL_CF);
}

/* INT n an sein Modul; 0 = niemand da. *cf: Uebertrag, wenn es einen setzt */
int vdd_int(unsigned n, int *cf)
{
    struct vdd_call c;
    unsigned i, k;
    for (i = 0; i < nmod; i++)
        for (k = 0; k < VDD_NINT; k++) {
            if (mod[i].ints[k] != n)
                continue;
            regs(&c);
            c.fn = VDD_INT;
            c.port = (u16)n;
            if (((fn_t)mod[i].int_off)(&c) == VDD_NOTMINE)
                continue;
            AX = c.ax; BX = c.bx; CX = c.cx; DX = c.dx;
            SI = c.si; DI = c.di;
            cpu->ds = c.ds;
            cpu->es = c.es;
            cpu->cs = c.cs;
            cpu->eip = c.ip;
            cpu->ss = c.ss;
            SP = c.sp;
            if (cf)
                *cf = c.flags & 1;
            return 1;
        }
    return 0;
}

/* Port p an ein Modul, das alle uebrigen sehen will; -1 = keins */
int vdd_io(unsigned p, int v)
{
    struct vdd_call c;
    unsigned i;
    memset(&c, 0, sizeof c);
    c.fn = v < 0 ? VDD_IN : VDD_OUT;
    c.port = (u16)p;
    c.val = (u16)v;
    c.flags = 1;
    for (i = 0; i < nmod; i++)
        if (mod[i].flags & VDDF_ANYPORT && ((fn_t)mod[i].io_off)(&c) != VDD_NOTMINE)
            return c.val & 0xFF;
    return -1;
}

/* Die Module schreiben Drucker und Leitung Byte fuer Byte. Gesammelt gehen sie
 * hinaus, spaetestens mit dem naechsten Takt */
static u8 wb[512];
static unsigned wn, wh;
void vdd_flush(void)
{
    unsigned n = wn;
    wn = 0;
    if (n)
        DosWrite(wh, wb, n);
}

static unsigned fapi(const struct vdd_svc *k)
{
    unsigned a[3] = { k->a1, k->a2, k->a3 }, r;
    if (k->pa >= 1 && k->pa <= 3)
        a[k->pa - 1] = (unsigned)k->buf;
    if (k->ffn == FAPI_WRITE && a[2] == 1) {
        if (wn && (wh != a[0] || wn == sizeof wb))
            vdd_flush();
        wh = a[0];
        wb[wn++] = *(u8 *)a[1];
        return 1;
    }
    vdd_flush();
    r = kf_box_fapi(k->ffn, 0, a[0], a[1], a[2]);
    return r;
}

/* Rechner ohne Anschluss: 0 im BIOS-Bereich, wie es ein BIOS macht */
static void ports(void)
{
    static const u16 at[2][4] = { { 0x3F8, 0x2F8, 0x3E8, 0x2E8 }, { 0x378, 0x278, 0x3BC, 0 } };
    unsigned i, n[2] = { 0, 0 };
    int32_t h;
    for (i = 0; i < 7; i++) {
        h = nk2(NK_CREATE, i < 4 ? NKO_SERIAL : NKO_PARALLEL, i & 3);
        if (h == NK_E_NOTFOUND)
            continue;
        if (h >= 0)
            nk1(NK_CLOSE, h);
        M16(BDA, i * 2) = at[i >> 2][i & 3];
        n[i >> 2]++;
    }
    M16(BDA, 0x10) = (u16)(M16(BDA, 0x10) | n[0] << 9 | n[1] << 14);
}

/* --- Rueckruf in die Box (Maus) ----------------------------------------- */

static u16 cb_seg, cb_off;
static u8 cb_on, cb_ps2, cb_ask;        /* ask: seit der letzten Frage geschah etwas */

static void push(unsigned v)
{
    SP = (u16)(SP - 2);
    M16(cpu->ss, SP) = (u16)v;
}
static u16 pop(void)
{
    u16 v = M16(cpu->ss, SP);
    SP = (u16)(SP + 2);
    return v;
}

int vdd_cb_due(void) { return cb_ask && !cb_on && (cb_seg || cb_off); }

/* Kein Interrupt steht an: will ein Modul das Programm rufen? */
void vdd_cb(void)
{
    struct vdd_call c;
    unsigned i;
    if (!vdd_cb_due())
        return;
    if (!(cpu->eflags & FL_IF)) {
        box_wantirq();
        return;
    }
    memset(&c, 0, sizeof c);
    c.fn = VDD_CBQ;
    c.val = 1;
    for (i = 0; i < nmod; i++)
        if (mod[i].int_off && ((fn_t)mod[i].int_off)(&c) == 0)
            break;
    if (i == nmod) {
        cb_ask = 0;
        return;
    }
    if (cpu->pm) {
        u16 r[6] = { c.ax, c.bx, c.cx, c.dx, c.si, c.di };
        cb_on = (u8)dpmi_cb((u32)cb_seg << 16 | cb_off, r, cb_ps2);
        return;
    }
    cb_on = 1;
    push(cpu->eflags); push(cpu->cs); push(cpu->eip);
    push(AX); push(BX); push(CX); push(DX); push(SI); push(DI); push(BP);
    push(DS); push(ES);
    if (cb_ps2) {                       /* wie das BIOS: Status, X, Y, Z */
        push(c.ax); push(c.bx); push(c.cx); push(c.dx);
    }
    push(VBIOS); push(CB_RET);
    AX = c.ax; BX = c.bx; CX = c.cx; DX = c.dx; SI = c.si; DI = c.di;
    cpu->eflags &= ~(FL_IF | 0x100);
    cpu->cs = cb_seg;
    cpu->eip = cb_off;
}

void vdd_cb_done(void) { cb_on = 0; }

void vdd_cb_ret(void)
{
    if (!cb_on)
        return;
    if (cb_ps2)
        SP = (u16)(SP + 8);
    cpu->es = pop(); cpu->ds = pop();
    BP = pop(); DI = pop(); SI = pop(); DX = pop(); CX = pop(); BX = pop(); AX = pop();
    cpu->eip = pop(); cpu->cs = pop();
    cpu->eflags = (cpu->eflags & 0xFFFF0000UL) | pop();
    cb_on = 0;
}

/* --- Maus --------------------------------------------------------------- */

static int mdx, mdy;
static struct { u8 btn; signed char wheel; } mq[16];
static u8 mh, mt, mbtn, mopen;
int mou_cell = -1;                      /* Zeiger im Textbild, -1 = keiner */
static u8 mshow, mrow, mcol;
static s16 mgx, mgy;                    /* in der Grafik */

static void pointer(void)
{
    int c = mopen && mshow && mrow < 25 && mcol < 80 ? mrow * 80 + mcol : -1;
    if (c != mou_cell) {
        mou_cell = c;
        scr_soon = 1;
    }
    mou_x = (s16)(mopen && mshow && gfx_on() ? mgx / (M8(BDA, 0x4A) < 80 ? 2 : 1) : -1);
    mou_y = mgy;
}

/* INT 33h, AX = 9: Form des Zeigers in der Grafik; Vorgabe ist der Pfeil */
void mou_form(const u16 *p, int hx, int hy)
{
    static const u16 arrow[32] = {
        0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
        0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC3F,
        0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
        0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 };
    if (!p)
        p = arrow;
    memcpy(mou_and, p, 32);
    memcpy(mou_xor, p + 16, 32);
    mou_hx = (s16)hx;
    mou_hy = (s16)hy;
}

void mou_event(int dx, int dy, unsigned btn, int wheel)
{
    mdx += dx;
    mdy += dy;
    if ((btn != mbtn || wheel) && (u8)(mh + 1) % 16 != mt) {
        mq[mh].btn = mbtn = (u8)btn;
        mq[mh].wheel = (signed char)wheel;
        mh = (u8)((mh + 1) % 16);
    }
    cb_ask = 1;
}

static unsigned mouse(const struct vdd_svc *k)
{
    u16 *w = (u16 *)k->buf;
    struct nk_coninfo i;
    switch (k->a1) {
    case VM_OPEN:
        mou_form(0, 0, 0);
        mopen = 1;
        box_mouse = 1;
        box_full(1);
        mshow = 0;
        pointer();
        return !nk2(NK_CON_INFO, con, &i) && i.flags & NKC_MOUSE ? 3 : 0;
    case VM_CLOSE:
        if (mopen) {
            mopen = box_mouse = 0;
            box_full(1);
            pointer();
        }
        return 0;
    case VM_DELTA:
        w[0] = (u16)mdx;
        w[1] = (u16)mdy;
        mdx = mdy = 0;
        return 0;
    case VM_READ:
        if (mh == mt)
            return 0;
        w[0] = mq[mt].btn;
        w[1] = (u16)((u8)mq[mt].wheel << 8);
        mt = (u8)((mt + 1) % 16);
        return 1;
    case VM_SHOW: mshow = k->a2 != 0; pointer(); return 0;
    case VM_POS:  mrow = (u8)k->a2; mcol = (u8)k->a3; pointer(); return 0;
    case VM_GPOS: mgx = (s16)k->a2; mgy = (s16)k->a3; pointer(); return 0;
    case VM_INFO: return 4 << 8;
    }
    return 0xFFFF;
}

unsigned box_devhlp(unsigned fn, unsigned bx)
{
    const struct vdd_svc *k = (const struct vdd_svc *)bx;
    if (fn == DH_VDDREG) {
        if (nmod == NMOD)
            return 1;
        mod[nmod++] = *(const struct vdd_reg *)bx;
        return 0;
    }
    if (fn != DH_VDDSVC)
        return 0xFFFF;
    switch (k->fn) {
    case VS_MOUSE: return mouse(k);
    case VS_FAPI:  return fapi(k);
    case VS_AUD: case VS_TICK: case VS_IRQ: case VS_VECDEF:
    case VS_IOPERM: case VS_FGRES: case VS_HK:
        return snd_svc(k);
    case VS_CBARM:
        cb_seg = k->a1;
        cb_off = k->a2;
        cb_ps2 = k->a3 == 1;
        cb_ask = 1;
        if (!cb_seg && !cb_off)
            cb_on = 0;
        return 0;
    }
    return mem_svc(k);
}

/* Neues Programm: Rueckrufe weg, die Module stellen sich zurueck. Manche DOS
 * legen INT 33h auf ein blosses IRET; das Modul braucht den Vektor. */
void vdd_prog(void)
{
    if (M8(M16(0, 0xCE), M16(0, 0xCC)) == 0xCF)
        M32(0, 0xCC) = VBIOS << 16 | 0x33 * 4;
    cb_seg = cb_off = 0;
    cb_on = cb_ps2 = 0;
    dpmi_prog();
    vdd_event(VDD_EV_PROG, 0);
}

void vems_init(void);
void vmouse_init(void);
void vcom_init(void);
void vsb_init(void);
void vdd_init(void)
{
    vems_init();
    vmouse_init();
    vcom_init();
    vsb_init();
    ports();
    vdd_event(VDD_EV_CREATE, 0);
}
