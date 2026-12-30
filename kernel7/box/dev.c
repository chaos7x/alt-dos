/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Zeitgeber, Interruptcontroller, Tastaturport, Uhr */
#include "box.h"

#define PIT_HZ  1193182UL

/* --- Interruptcontroller ------------------------------------------------ */

static u16 irr, isr;                    /* Bit 0-15 = IRQ */
static u16 imr = 0;
static u8 vbase[2] = { 8, 0x70 }, icw[2], rdisr[2];

static void irq(unsigned n) { irr |= (u16)(1u << n); }

/* naechster faelliger, -1 = keiner */
static int next(void)
{
    static const u8 prio[] = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 3, 4, 5, 6, 7 };
    unsigned i;
    if (!(irr & ~imr))
        return -1;
    for (i = 0; i < sizeof prio; i++) {
        unsigned n = prio[i];
        if (isr >> n & 1)
            return -1;                  /* Gleiches oder Wichtigeres laeuft */
        if (irr & ~imr & 1u << n && (n < 8 || !(imr & 4)))
            return (int)n;
    }
    return -1;
}
void dev_irq(unsigned n) { irq(n); }
int dev_due(void) { return next() >= 0; }

void dev_eoi(unsigned n) { isr &= (u16)~(1u << n); }

static void pic_w(unsigned p, u8 v)
{
    unsigned c = p >> 7, sh = c * 8;    /* 20h, 21h, A0h, A1h */
    if (p & 1) {
        if (icw[c] == 1)
            vbase[c] = v & 0xF8;
        if (icw[c]) {
            icw[c] = (u8)(icw[c] == 3 ? 0 : icw[c] + 1);
            return;
        }
        imr = (u16)((imr & ~(0xFF << sh)) | v << sh);
    } else if (v & 0x10) {
        icw[c] = 1;
        imr &= (u16)~(0xFF << sh);
        isr &= (u16)~(0xFF << sh);
    } else if (v & 8)
        rdisr[c] = (v & 3) == 3 ? 1 : (v & 3) == 2 ? 0 : rdisr[c];
    else if ((v & 0xE0) == 0x60)
        dev_eoi((v & 7) + sh);
    else if (v & 0x20) {
        u16 m = (u16)(isr >> sh & 0xFF);
        isr &= (u16)~((m & -m) << sh);
    }
}

/* --- Zeitgeber ---------------------------------------------------------- */

static struct { u32 n; u8 mode, rw, lo, latched, ff; u16 latch, wr; u32 t0; } ch[3];
static u32 last;                        /* bis hier ist gerechnet, us */
static u32 frac, pend;                  /* Rest in PIT-Takten, offene IRQ 0 */
static u32 bfrac;
static u8 p61;

static u32 pit_now(void)
{
    return (u32)(box_us64() * 1193182 / 1000000);
}

static int nobody(void)                 /* hoert dem Zeitgeber zu */
{
    return vec_def(8) && vec_def(0x1C) && !dpmi_hooked(8) && !dpmi_hooked(0x1C);
}

void dev_time(void)
{
    u32 now = box_us(), us = now - last, t;
    last = now;
    if (us > 60000000)                  /* die Maschine schlief */
        us = 0;
    t = (u32)((uint64_t)us * PIT_HZ / 1000000);
    if (nobody() && !(imr & 1) && !pend) {
        /* niemand hoert zu: nur die Uhr des BIOS weiterstellen */
        bfrac += t;
        if (bfrac >= ch[0].n) {
            bda_ticks(bfrac / ch[0].n);
            bfrac %= ch[0].n;
        }
        return;
    }
    frac += t;
    if (frac >= ch[0].n) {
        pend += frac / ch[0].n;
        frac %= ch[0].n;
        if (pend * ch[0].n > PIT_HZ)    /* hoechstens eine Sekunde nachholen */
            pend = PIT_HZ / ch[0].n + 1;
    }
    if (pend && !dpmi_tbusy())
        irq(0);
}

int dev_next(int idle)
{
    u32 ms;
    if (nobody())
        return idle ? -1 : 55;
    ms = ch[0].n / 1193;
    return ms < 2 ? 1 : (int)ms;
}

static u16 count(unsigned c)
{
    u32 t = pit_now() - ch[c].t0;
    if (ch[c].mode == 3)
        t *= 2;
    return (u16)(ch[c].n - t % ch[c].n);
}

/* Kanal 2 am Lautsprecher */
static void speaker(void)
{
    snd_spk((p61 & 3) == 3 && (ch[2].mode & 3) == 3 && ch[2].n ? PIT_HZ / ch[2].n : 0);
}

static void pit_w(unsigned p, u8 v)
{
    unsigned c = p & 3;
    if (c == 3) {
        c = v >> 6;
        if (c == 3)
            return;
        if (!(v & 0x30)) {
            ch[c].latch = count(c);
            ch[c].latched = 1;
        } else {
            ch[c].rw = v >> 4 & 3;
            ch[c].mode = v >> 1 & 3;
            ch[c].latched = 0;
        }
        ch[c].ff = 0;
        return;
    }
    if (ch[c].rw == 3 && !ch[c].ff) {
        ch[c].wr = v;
        ch[c].ff = 1;
        return;
    }
    ch[c].wr = ch[c].rw == 1 ? v : ch[c].rw == 2 ? (u16)(v << 8) : (u16)(ch[c].wr | v << 8);
    ch[c].ff = 0;
    dev_time();
    ch[c].n = ch[c].wr ? ch[c].wr : 0x10000;
    ch[c].t0 = pit_now();
    if (!c)
        frac = bfrac = pend = 0;
}

static u8 pit_r(unsigned c)
{
    u16 v;
    if (c == 3)
        return 0xFF;
    v = ch[c].latched ? ch[c].latch : count(c);
    if (ch[c].rw == 3) {
        ch[c].ff ^= 1;
        if (ch[c].ff)
            return (u8)v;
        ch[c].latched = 0;
        return (u8)(v >> 8);
    }
    ch[c].latched = 0;
    return (u8)(ch[c].rw == 2 ? v >> 8 : v);
}

/* --- Tastatur ----------------------------------------------------------- */

static u8 kq[64], kh, kt, obf, kcmd = 0x45, karg;
u8 kbd_last;

int kbd_room(void) { return (u8)(kt - kh - 1) % 64 >= 4 || kh == kt; }
void dev_key(u8 c)
{
    if ((kh + 1) % 64 != kt) {
        kq[kh] = c;
        kh = (kh + 1) % 64;
    }
}
static void kbd_load(void)
{
    if (obf || kh == kt || isr & 2)
        return;
    kbd_last = kq[kt];
    kt = (kt + 1) % 64;
    obf = 1;
    if (kcmd & 1)
        irq(1);
}
static void kbd_w(u8 v)
{
    if (karg == 0x60)
        kcmd = v;
    else if (karg == 0xD1)
        a20_set(v >> 1 & 1);
    else if (!karg || karg == 0xED || karg == 0xF3) {
        dev_key(0xFA);
        if (v == 0xFF && !karg)
            dev_key(0xAA);
        karg = !karg && (v == 0xED || v == 0xF3) ? v : 0;
        return;
    }
    karg = 0;
}
static void kbd_c(u8 v)
{
    karg = 0;
    switch (v) {
    case 0x20: dev_key(kcmd); break;
    case 0x60: case 0xD1: case 0xD4: karg = v; break;
    case 0xDD: a20_set(0); break;
    case 0xDF: a20_set(1); break;
    case 0xAA: dev_key(0x55); break;
    case 0xAB: dev_key(0); break;
    case 0xD0: dev_key((u8)(0xDD | a20_get() << 1)); break;
    case 0xFE: box_exit(0);             /* Neustart */
    }
}

void dev_irqs(void)
{
    static u32 since;
    int n, clk;
    kbd_load();
    /* der naechste nachzuholende Takt erst, wenn der vorige durch ist */
    if (pend && !(isr & 1) && !dpmi_tbusy())
        irq(0);
    if (cpu->eflags & FL_IF)
        since = 0;                      /* sonst zaehlte die naechste Sperre mit */
    n = next();
    if (n < 0) {
        vdd_cb();
        return;
    }
    if (!(cpu->eflags & FL_IF)) {       /* im Protected Mode stellt ein IRET die */
        u32 t = box_us();               /* Interrupts nicht wieder an: wer sie so */
        if (!cpu->pm || !since || t - since > 1000000) {    /* verliert, bekaeme nie */
            since = cpu->pm ? t | 1 : 0;                    /* wieder einen */
            box_wantirq();
            return;
        }
        if (t - since < (dpmi_inirq() ? 200000U : 20000U)) {
            box_wantirq();
            return;
        }
        since = 0;
        cpu->lost = 1;
        cpu->eflags |= FL_IF;
    }
    irr &= (u16)~(1u << n);
    isr |= (u16)(1u << n);
    if (!n && pend)
        pend--;
    clk = !n;
    n = n < 8 ? vbase[0] + n : vbase[1] + n - 8;
    if (!dpmi_irq((unsigned)n, clk))
        box_int((unsigned)n);
}

/* --- Uhr ---------------------------------------------------------------- */

u32 fat_now(void)
{
    unsigned short d[2];
    DosGetDateTime(d);
    return (u32)d[0] << 16 | d[1];
}

static u8 bcd(unsigned v) { return (u8)(v / 10 << 4 | v % 10); }
/* Disketten des Rechners; gefragt wird erst, wenn es ein Programm wissen will */
unsigned dev_flop(unsigned d)
{
    static u8 ty[2], n, known;
    struct nk_devinfo i;
    u32 id = 0;
    if (!known) {
        known = 1;
        while (n < 2 && !nk2(NK_DEV_NEXT, id, &i)) {
            id = i.id;
            if (i.cls == NKDC_DRIVE && i.type[0] == 1)
                ty[n++] = (u8)i.device;
        }
    }
    return d < 2 ? ty[d] : 0;
}

static u8 cmos, cm[64];
static u8 cmos_r(void)
{
    u32 t = fat_now();
    switch (cmos & 0x3F) {
    case 0x00: return bcd((t & 31) * 2);
    case 0x02: return bcd(t >> 5 & 63);
    case 0x04: return bcd(t >> 11 & 31);
    case 0x06: {
        unsigned y = 1980 + (t >> 25), m = t >> 21 & 15, d = t >> 16 & 31;
        if (m < 3) { m += 12; y--; }
        return (u8)((d + 2 * m + 3 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400 + 1) % 7 + 1);
    }
    case 0x07: return bcd(t >> 16 & 31);
    case 0x08: return bcd(t >> 21 & 15);
    case 0x09: return bcd((1980 + (t >> 25)) % 100);
    case 0x32: return bcd((1980 + (t >> 25)) / 100);
    case 0x0A: return 0x26;
    case 0x0B: return 2;
    case 0x0C: return 0;
    case 0x0D: return 0x80;
    case 0x10: return (u8)(dev_flop(0) << 4 | dev_flop(1));
    case 0x14: return 3;
    case 0x15: return 0x80;
    case 0x16: return 2;
    case 0x17: case 0x30: return (u8)(xms_total() + 64);
    case 0x18: case 0x31: return (u8)((xms_total() + 64) >> 8);
    }
    return cm[cmos & 0x3F];
}

/* --- Ports -------------------------------------------------------------- */

u8 port_in(unsigned p)
{
    p &= 0xFFFF;
    if (p >= 0x3B0 && p < 0x3E0)
        return p >= 0x3BC && p < 0x3C0 ? (u8)vdd_io(p, -1) : vga_r(p);
    switch (p) {
    case 0x20: case 0xA0:
        return (u8)((rdisr[p >> 7] ? isr : irr) >> (p >> 7) * 8);
    case 0x21: return (u8)imr;
    case 0xA1: return (u8)(imr >> 8);
    case 0x40: case 0x41: case 0x42: case 0x43: return pit_r(p & 3);
    case 0x60:
        kbd_load();
        obf = 0;
        irr &= (u16)~2u;
        return kbd_last;
    case 0x61: {
        u32 t = pit_now() - ch[2].t0;
        return (u8)((p61 & 0x0F) | (box_us() / 15 & 1) << 4 |
                    (ch[2].mode == 3 ? (t % ch[2].n) * 2 < ch[2].n : t >= ch[2].n) << 5);
    }
    case 0x64:
        if (!(kcmd & 1) || imr & 2)
            kbd_load();
        return (u8)(0x14 | obf);
    case 0x71: return cmos_r();
    case 0x92: return (u8)(a20_get() << 1);
    }
    return (u8)vdd_io(p, -1);           /* niemand: FFh */
}

void port_out(unsigned p, u8 v)
{
    p &= 0xFFFF;
    if (p >= 0x3B0 && p < 0x3E0) {
        p >= 0x3BC && p < 0x3C0 ? (void)vdd_io(p, v) : vga_w(p, v);
        return;
    }
    switch (p) {
    case 0x20: case 0x21: case 0xA0: case 0xA1: pic_w(p, v); break;
    case 0x40: case 0x41: case 0x42: case 0x43: pit_w(p, v); break;
    case 0x60: kbd_w(v); break;
    case 0x61:
        if (v & 1 && !(p61 & 1))
            ch[2].t0 = pit_now();
        p61 = v;
        speaker();
        break;
    case 0x64: kbd_c(v); break;
    case 0x70: cmos = v & 0x7F; break;
    case 0x71: cm[cmos & 0x3F] = v; break;
    case 0x92:
        if (v & 1)
            box_exit(0);
        a20_set(v >> 1 & 1);
        break;
    default: vdd_io(p, v);
    }
}

void dev_init(void)
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        ch[i].n = 0x10000;
        ch[i].mode = 3;
        ch[i].rw = 3;
        ch[i].t0 = pit_now();
    }
    vga_mode(3, 0);
    last = box_us();
}
