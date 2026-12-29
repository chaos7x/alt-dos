/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Interruptsteuerung (8259A) und Uhr (8254)
 *
 * Kein fester Takt: Kanal 0 laeuft in Betriebsart 0 (ein Interrupt nach
 * n Schritten) und wird nur auf den naechsten Termin gestellt. Nach dem
 * Interrupt zaehlt er unter 0 weiter, daher laesst sich die Zeit auch dann
 * noch genau ablesen, wenn der Interrupt warten musste. Der Zaehler hat 16
 * Bit (54,9 ms): spaetestens nach TMR_MAX Schritten kommt ein Interrupt,
 * auch im Leerlauf, der Rest bis 65536 ist Reserve fuer gesperrte
 * Interrupts. Laenger schlafen kann erst ein anderer Zeitgeber (APIC).
 *
 * Zwischen Ablesen und Neustart des Zaehlers vergehen ein paar Schritte.
 * hal_irq_init misst sie einmal gegen Kanal 2; danach bleibt der hier
 * unangetastet (Lautsprecher). */
#include "kern.h"
#include "hal_x86.h"
#include "sched.h"

#define TMR_MIN  60                     /* 50 us */
#define TMR_MAX  60000                  /* 50,3 ms */

static uint32_t irqs;
static struct irqh *handler[16];
static uint64_t base;                   /* Zeit beim Start des Zaehlers */
static uint32_t period;                 /* geladener Wert */
static uint32_t loss;                   /* 1/16 Schritt je Neustart */
static uint32_t loss_acc;
static uint64_t armed;                  /* Zeitpunkt des Interrupts */

static uint32_t pit_elapsed(void)       /* Interrupts aus */
{
    uint32_t c;
    outb(0x43, 0x00);                   /* Kanal 0 festhalten */
    c = inb(0x40);
    c |= (uint32_t)inb(0x40) << 8;
    return (period - c) & 0xFFFF;
}

static void pit_start(uint32_t n)
{
    base += pit_elapsed() + (loss_acc >> 4);
    loss_acc = (loss_acc & 15) + loss;
    outb(0x43, 0x30);                   /* Kanal 0, Betriebsart 0 */
    outb(0x40, (uint8_t)n);
    outb(0x40, (uint8_t)(n >> 8));
    period = n;
    armed = base + n;
    /* geladen wird erst mit dem naechsten Takt: ein Ablesen davor saehe
     * noch den alten Stand */
    outb(0x80, 0);
}

uint64_t hal_clock(void)
{
    uint32_t f = hal_irq_save();
    uint64_t t = base + pit_elapsed();
    hal_irq_restore(f);
    return t;
}

/* Der Taktzaehler ab dem Pentium kostet fast nichts, den 8254 abzulesen
 * drei Zugriffe auf den ISA-Bus (rund 3 us) */
static uint64_t tsc0, clock0;           /* beide zur selben Zeit gelesen */

static uint64_t tsc(void)
{
    uint64_t t;
    __asm__ volatile("rdtsc" : "=A"(t));
    return t;
}

uint64_t hal_cycles(void)
{
    return cpu_features & CPU_TSC ? tsc() : base + pit_elapsed();
}

/* Wie schnell er laeuft, sagt der ganze Zeitraum seit dem Start */
uint64_t hal_cycles_us(uint64_t c)
{
    if (cpu_features & CPU_TSC) {
        uint32_t f = hal_irq_save();
        uint64_t t = tsc() - tsc0, k = base + pit_elapsed() - clock0, rate;
        hal_irq_restore(f);
        for (; t >> 55; t >>= 1)
            k >>= 1;
        rate = k ? (t << 8) / k : 0;    /* je Schritt, mal 256 */
        if (!rate)
            return 0;
        c = c / rate * 256 + c % rate * 256 / rate;
    }
    return c / HAL_CLOCK_HZ * 1000000 + c % HAL_CLOCK_HZ * 1000000 / HAL_CLOCK_HZ;
}

void hal_timer_set(uint64_t when)
{
    uint32_t f = hal_irq_save();
    if (when < armed) {                 /* sonst kommt er frueh genug */
        uint64_t now = base + pit_elapsed();
        uint32_t n = TMR_MAX;
        if (when <= now + TMR_MIN)
            n = TMR_MIN;
        else if (when - now < TMR_MAX)
            n = (uint32_t)(when - now);
        pit_start(n);
    }
    hal_irq_restore(f);
}

void irq_dispatch(unsigned irq)
{
    /* 7 und 15 koennen Geister sein: dann steht nichts im ISR-Register */
    if (irq == 7 || irq == 15) {
        uint16_t p = irq == 7 ? 0x20 : 0xA0;
        outb(p, 0x0B);
        if (!(inb(p) & 0x80)) {
            if (irq == 15)
                outb(0x20, 0x20);       /* der Master hat ihn gesehen */
            return;
        }
    }
    irqs++;
    if (irq) {                          /* erst das Geraet, dann EOI: sonst */
        struct irqh *h;                 /* kaeme ein pegelgesteuerter IRQ */
        rnd_mix((uint32_t)hal_cycles() ^ irq << 28);
        for (h = handler[irq]; h; h = h->next)          /* gleich wieder */
            h->fn(h->arg);
    }
    if (irq >= 8)
        outb(0xA0, 0x20);
    outb(0x20, 0x20);                   /* Interrupts bleiben aus */
    if (irq == 0) {
        armed = ~0ULL;                  /* abgelaufen, neu stellen */
        timer_irq();
        if (armed == ~0ULL)
            pit_start(TMR_MAX);
    }
}

void hal_irq_attach(unsigned irq, struct irqh *h)
{
    uint32_t f = hal_irq_save();
    h->next = handler[irq];
    handler[irq] = h;
    if (irq >= 8) {
        outb(0xA1, (uint8_t)(inb(0xA1) & ~(1U << (irq - 8))));
        irq = 2;                        /* Kaskade am Master */
    }
    outb(0x21, (uint8_t)(inb(0x21) & ~(1U << irq)));
    hal_irq_restore(f);
}

int hal_irq_mask(unsigned irq, int on)
{
    uint32_t f = hal_irq_save();
    uint16_t port = irq < 8 ? 0x21 : 0xA1;
    uint8_t m = inb(port), bit = (uint8_t)(1U << (irq & 7));
    outb(port, on ? m | bit : (uint8_t)(m & ~bit));
    hal_irq_restore(f);
    return (m & bit) != 0;
}

/* Neustart ueber den Tastaturcontroller, sonst ueber einen Dreifachfehler */
void hal_reboot(void)
{
    static const uint8_t leer[6];
    uint32_t i;
    hal_irq_save();
    for (i = 0; i < 0x10000 && (inb(0x64) & 2); i++)
        ;
    outb(0x64, 0xFE);
    for (i = 0; i < 0x100000; i++)
        outb(0x80, 0);
    __asm__ volatile("lidt %0; int3" : : "m"(leer));
    hal_halt();
}

/* kurze Pause fuer alte 8259A: Port 80h (Diagnose) stoert niemanden */
static __init void pic_out(uint16_t port, uint8_t v)
{
    outb(port, v);
    outb(0x80, 0);
}

void hal_beep(unsigned hz)
{
    uint32_t f = hal_irq_save(), d = hz ? 1193182 / hz : 0;
    if (hz) {
        d = d > 0xFFFF ? 0xFFFF : d;
        outb(0x43, 0xB6);               /* Kanal 2, Rechteck */
        outb(0x42, (uint8_t)d);
        outb(0x42, (uint8_t)(d >> 8));
    }
    outb(0x61, (uint8_t)((inb(0x61) & ~3) | (hz ? 3 : 0)));
    hal_irq_restore(f);
}

static __init uint32_t ch2_read(void)
{
    uint32_t c;
    outb(0x43, 0x80);                   /* Kanal 2 festhalten */
    c = inb(0x42);
    return c | (uint32_t)inb(0x42) << 8;
}

/* 16 Neustarts von Kanal 0, verglichen mit dem durchlaufenden Kanal 2.
 * Die kleinste von 8 Messungen gilt: in einer VM kommt oft etwas dazwischen,
 * und das macht sie nur groesser. */
static __init void pit_calibrate(void)
{
    uint8_t p61 = inb(0x61);
    uint32_t best = ~0U, i, n;

    outb(0x61, (uint8_t)((p61 & ~2) | 1));      /* zaehlen, stumm */
    outb(0x43, 0xB0);                   /* Kanal 2, Betriebsart 0 */
    outb(0x42, 0xFF);
    outb(0x42, 0xFF);
    outb(0x80, 0);
    for (n = 0; n < 8; n++) {
        uint32_t from = ch2_read();
        uint64_t t = base + pit_elapsed();
        for (i = 0; i < 16; i++)
            pit_start(TMR_MAX);
        from = (from - ch2_read()) & 0xFFFF;    /* wirklich vergangen */
        t = base + pit_elapsed() - t;
        if (from < t)
            from = (uint32_t)t;
        if (from - (uint32_t)t < best)
            best = from - (uint32_t)t;
    }
    outb(0x61, p61);
    loss = best <= 30 * 16 ? best : 0;  /* sonst gestoert */
}

__init void hal_irq_init(void)
{
    pic_out(0x20, 0x11);                /* ICW1: Kaskade, ICW4 folgt */
    pic_out(0xA0, 0x11);
    pic_out(0x21, VEC_IRQ);
    pic_out(0xA1, VEC_IRQ + 8);
    pic_out(0x21, 4);                   /* Slave an IRQ 2 */
    pic_out(0xA1, 2);
    pic_out(0x21, 1);
    pic_out(0xA1, 1);
    pic_out(0x21, 0xFE);                /* nur IRQ 0 */
    pic_out(0xA1, 0xFF);

    /* erster Start: noch nichts abzulesen */
    outb(0x43, 0x30);
    outb(0x40, (uint8_t)TMR_MAX);
    outb(0x40, (uint8_t)(TMR_MAX >> 8));
    period = TMR_MAX;
    outb(0x80, 0);
    pit_calibrate();
    base = 0;
    pit_start(TMR_MAX);
    if (cpu_features & CPU_TSC) {
        clock0 = base + pit_elapsed();
        tsc0 = tsc();
    }
    __asm__ volatile("sti");
}

uint32_t hal_irq_count(void) { return irqs; }
uint32_t hal_timer_loss(void) { return loss; }

/* Sekunde der CMOS-Uhr. Waehrend sie weiterstellt (Bit 7 in Register 0Ah),
 * sind die Werte ungueltig. Bit 7 von Port 70h (NMI) bleibt 0. */
unsigned hal_rtc_second(void)
{
    unsigned v, b;
    uint32_t f;
    for (;;) {
        f = hal_irq_save();
        outb(0x70, 0x0A);
        if (!(inb(0x71) & 0x80))
            break;
        hal_irq_restore(f);
    }
    outb(0x70, 0x00);
    v = inb(0x71);
    outb(0x70, 0x0B);
    b = inb(0x71);
    hal_irq_restore(f);
    return b & 4 ? v : (v >> 4) * 10 + (v & 15);
}

static unsigned rtc(uint8_t reg)
{
    outb(0x70, reg);
    return inb(0x71);
}

uint32_t hal_rtc_time(void)
{
    static const uint8_t reg[6] = { 0, 2, 4, 7, 8, 9 };
    static const uint16_t tage[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243,
                                     273, 304, 334 };
    unsigned v[6], b, pm, i, y, d;
    do {                                /* zweimal gleich: kein Uebertrag */
        v[0] = hal_rtc_second();
        for (i = 1; i < 6; i++)
            v[i] = rtc(reg[i]);
        b = rtc(0x0B);
    } while (hal_rtc_second() != v[0]);
    pm = v[2] & 0x80;
    v[2] &= 0x7F;
    if (!(b & 4))
        for (i = 1; i < 6; i++)
            v[i] = (v[i] >> 4) * 10 + (v[i] & 15);
    if (!(b & 2))                       /* 12 Stunden */
        v[2] = v[2] % 12 + (pm ? 12 : 0);
    if (v[4] < 1 || v[4] > 12)
        return 0;
    y = v[5] + (v[5] < 80 ? 2000 : 1900);
    d = (y - 1970) * 365 + (y - 1969) / 4 + tage[v[4] - 1] + v[3] - 1 +
        (v[4] > 2 && !(y & 3));
    return d * 86400UL + v[2] * 3600UL + v[1] * 60UL + v[0];
}

static void rtc_set(uint8_t reg, unsigned v, unsigned b)
{
    outb(0x70, reg);
    outb(0x71, (uint8_t)(b & 4 ? v : v / 10 << 4 | v % 10));
}

void hal_rtc_set(uint32_t t)
{
    static const uint8_t tage[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31,
                                    30, 31 };
    uint32_t d = t / 86400, s = t % 86400, y = 1970, m = 0, n, f, b, h;
    unsigned wtag = (d + 4) % 7 + 1;    /* 1.1.1970: Donnerstag */

    while (d >= (n = y & 3 ? 365 : 366)) {      /* 2100 liegt dahinter */
        d -= n;
        y++;
    }
    for (; d >= (n = tage[m] + (m == 1 && !(y & 3))); m++)
        d -= n;
    f = hal_irq_save();
    b = rtc(0x0B);
    outb(0x70, 0x0B);
    outb(0x71, (uint8_t)(b | 0x80));    /* Uhr anhalten */
    h = s / 3600;
    if (!(b & 2))                       /* 12 Stunden */
        h = (h + 11) % 12 + 1;
    rtc_set(0, s % 60, b);
    rtc_set(2, s / 60 % 60, b);
    rtc_set(4, h, b);
    if (!(b & 2) && s >= 43200) {       /* nachmittags: Bit 7 */
        h = rtc(4);
        outb(0x70, 4);
        outb(0x71, (uint8_t)(h | 0x80));
    }
    rtc_set(6, wtag, b);
    rtc_set(7, d + 1, b);
    rtc_set(8, m + 1, b);
    rtc_set(9, y % 100, b);
    outb(0x70, 0x0B);
    outb(0x71, (uint8_t)(b & 0x7F));
    hal_irq_restore(f);
}

/* STI wirkt erst nach dem naechsten Befehl: kein Interrupt geht zwischen
 * der letzten Pruefung und HLT verloren, wenn der Rufer mit CLI prueft. */
void hal_idle(void)
{
    __asm__ volatile("sti; hlt" : : : "memory");
}

/* --- Textcursor und Port E9h -------------------------------------------- */

void hal_cursor(unsigned pos)
{
    outb(0x3D4, 0x0E); outb(0x3D5, (uint8_t)(pos >> 8));
    outb(0x3D4, 0x0F); outb(0x3D5, (uint8_t)pos);
}

/* QEMU und Bochs antworten auf Port E9h mit E9h, sonst liest man FFh.
 * Erst lesen, dann schreiben: dort koennte ein anderes Geraet sitzen. */
void hal_debug_write(const char *s, uint32_t n)
{
    static int8_t da = -1;
    if (da < 0)
        da = inb(0xE9) == 0xE9;
    if (da)
        while (n--)
            outb(0xE9, (uint8_t)*s++);
}
