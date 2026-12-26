/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Interruptsteuerung (8259A) und Uhr (8254)
 *
 * Der 8254 laeuft so langsam, wie er kann: 18,2 Interrupts je Sekunde.
 * Ein Zeitgeber nur auf den naechsten Termin (docs/KERNEL-7X.md, "RAM und
 * Prozessorlast") kommt mit dem Scheduler. */
#include "kern.h"
#include "hal_x86.h"

#define PIT_HZ  1193182UL

static volatile uint32_t seconds, irqs;
static uint32_t pit_acc;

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
    if (irq == 0) {
        pit_acc += 65536UL;
        if (pit_acc >= PIT_HZ) {
            pit_acc -= PIT_HZ;
            seconds++;
        }
    }
    if (irq >= 8)
        outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

/* kurze Pause fuer alte 8259A: Port 80h (Diagnose) stoert niemanden */
static __init void pic_out(uint16_t port, uint8_t v)
{
    outb(port, v);
    outb(0x80, 0);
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

    outb(0x43, 0x34);                   /* Kanal 0, Betriebsart 2 */
    outb(0x40, 0);                      /* 0 = 65536 */
    outb(0x40, 0);
    __asm__ volatile("sti");
}

uint32_t hal_seconds(void) { return seconds; }
uint32_t hal_irq_count(void) { return irqs; }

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
