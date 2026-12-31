/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PS/2-Maus am 8042, mit Rad (IntelliMouse)
 *
 * Eingerichtet wird sie erst, wenn ein Programm die Anzeige oeffnet oder eine
 * Konsole sie will (NKC_MOUSE). Der Controller teilt sich die Ports mit der
 * Tastatur; deren Interrupt sortiert die Bytes (kbd.c). */
#include "proc.h"
#include "fs.h"
#include "dev.h"
#include "hal_io.h"
#include "mouse.h"

static struct waitobj got = { .type = WO_AUTO, .waiters = { &got.waiters, &got.waiters } };
static volatile uint8_t state;          /* 0 noch nie, 1 fragt, 2 laeuft */
static volatile uint8_t pkt[4], n, len;          /* waehrend der Fragen: Antworten */
static uint64_t last;

static void byte(uint8_t b)             /* [I] */
{
    uint64_t t = hal_clock();
    if (state == 1) {
        if (n < sizeof pkt)
            pkt[n++] = b;
        event_set(&got);
        return;
    }
    /* Pakete tragen keine Nummer: Bit 3 im ersten Byte steht immer, und
     * innerhalb eines Pakets gibt es keine Pausen */
    if (n && t - last > hal_ms(50))
        n = 0;
    last = t;
    if (!n && !(b & 8))
        return;
    pkt[n++] = b;
    if (n < len)
        return;
    n = 0;
    if (pkt[0] & 0xC0)                  /* uebergelaufen */
        pkt[1] = pkt[2] = 0;
    mouse_event(pkt[0] & 7, pkt[1] - (pkt[0] << 4 & 0x100),
                -(pkt[2] - (pkt[0] << 3 & 0x100)),
                len == 4 ? -(int8_t)(pkt[3] << 4) >> 4 : 0, 0);
}

static int empty(void)                  /* bis er das Byte genommen hat */
{
    uint64_t t = hal_clock() + hal_ms(20);
    while (inb(0x64) & 2)
        if (hal_clock() > t)
            return 0;
    return 1;
}

/* Befehlsbyte des Controllers; Interrupts aus. -1 = keine Antwort */
static int command_byte(uint8_t first)
{
    uint64_t t;
    while (inb(0x64) & 1)               /* was noch da ist, gehoert der */
        kbd_irq(0);                     /* Tastatur */
    if (!empty())
        return -1;
    outb(0x64, first);
    if (!empty())
        return -1;
    outb(0x64, 0x20);
    for (t = hal_clock() + hal_ms(20); !(inb(0x64) & 1);)
        if (hal_clock() > t)
            return -1;
    return inb(0x60);
}

/* Hat er einen zweiten Anschluss? Der Sperrbefehl muss im Befehlsbyte zu sehen
 * sein; Controller vor dem PS/2 kennen ihn nicht */
static int port_on(void)
{
    uint32_t f = hal_irq_save();
    int a = command_byte(0xA7), b = a < 0 ? -1 : command_byte(0xA8), ok;
    ok = a >= 0 && b >= 0 && a & 0x20 && !(b & 0x20) && empty();
    if (ok) {
        outb(0x64, 0x60);
        ok = empty();
        outb(0x60, (uint8_t)((b | 2) & ~0x20));
        empty();
    }
    hal_irq_restore(f);
    return ok;
}

/* Keine Maus: Anschluss wieder sperren. Bleibt er offen, haelt mancher
 * Controller danach auch die Tasten zurueck (86Box, P3B-F) */
static void port_off(void)
{
    uint32_t f = hal_irq_save();
    int b = command_byte(0xA7);
    if (b >= 0 && empty()) {
        outb(0x64, 0x60);
        empty();
        outb(0x60, (uint8_t)((b & ~2) | 0x20));
        empty();
    }
    hal_irq_restore(f);
}

static int send(uint8_t b)              /* Antwort oder -1 */
{
    uint32_t f = hal_irq_save();
    int ok = empty();
    event_reset(&got);
    n = 0;
    if (ok) {
        outb(0x64, 0xD4);
        ok = empty();
        outb(0x60, b);
    }
    hal_irq_restore(f);
    return ok && wait_one(&got, 100) == 0 ? pkt[0] : -1;
}

void mouse_start(void)
{
    static const uint8_t wheel[] = { 0xF3, 200, 0xF3, 100, 0xF3, 80 };
    static struct irqh h = { .fn = kbd_irq };
    unsigned i;

    if (state || inb(0x64) == 0xFF || !port_on())
        return;
    kbd_aux = byte;
    state = 1;
    hal_irq_attach(12, &h);
    len = 3;
    if (send(0xF6) == 0xFA) {           /* Vorgaben; ohne Maus schweigt er */
        for (i = 0; i < sizeof wheel && send(wheel[i]) == 0xFA; i++)
            ;
        if (send(0xF2) == 0xFA && (n > 1 || wait_one(&got, 100) == 0) &&
            pkt[1] == 3)
            len = 4;
        send(0xF3);
        send(100);                      /* 100 Meldungen je Sekunde reichen */
        send(0xF4);
        mouse_there = 1;
        dev_isa(NKDC_MOUSE, "MOUSE", "", 0x60, 1, 12, 0xFF);
    } else
        port_off();
    n = 0;
    state = 2;
}
