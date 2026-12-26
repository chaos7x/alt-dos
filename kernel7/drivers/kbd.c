/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Tastatur am 8042, deutsche Belegung (tools/mkkbl.py)
 *
 * Tasten sind 16-Bit-Werte: unter 100h ein Zeichen in CP437 (Strg+A = 1),
 * darueber NKK_*. Das BIOS hat den Controller eingestellt (Satz 1,
 * Interrupt an); geaendert werden nur die Leuchten. */
#include "proc.h"
#include "fs.h"
#include "hal_io.h"
#include "kbd_gr.h"

#define RING 64

static uint16_t ring[RING];
static uint8_t head, tail;
static uint8_t mods, e0, skip, leds;
static uint8_t out[4], nout;            /* an die Tastatur, je ein ACK */
static uint8_t waiting;

enum { LSHIFT = 1, RSHIFT = 2, CTRL = 4, RCTRL = 8, ALT = 16, ALTGR = 32,
       CAPS = 64, NUM = 128 };

struct waitobj kbd_ready;
static struct ksync brk;
struct kobj *const kbd_break = &brk.k;

static void put(uint16_t k)
{
    uint8_t n = (uint8_t)((head + 1) % RING);
    if (n == tail)
        return;                         /* voll: Taste verfaellt */
    ring[head] = k;
    head = n;
    event_set(&kbd_ready);
}

uint32_t kbd_read(uint16_t *d, uint32_t n)
{
    uint32_t f = hal_irq_save(), i;
    for (i = 0; i < n && tail != head; i++) {
        d[i] = ring[tail];
        tail = (uint8_t)((tail + 1) % RING);
    }
    if (tail == head)
        event_reset(&kbd_ready);
    hal_irq_restore(f);
    return i;
}

static void send(void)                  /* naechstes Byte, ohne zu warten */
{
    if (waiting || !nout || (inb(0x64) & 2))
        return;
    waiting = 1;
    outb(0x60, out[0]);
}

static void set_leds(void)
{
    leds = (uint8_t)((mods & NUM ? 2 : 0) | (mods & CAPS ? 4 : 0));
    if (nout > 2)
        return;
    out[nout++] = 0xED;
    out[nout++] = leds;
    send();
}

static void modifier(uint8_t bit, int up)
{
    mods = (uint8_t)(up ? mods & ~bit : mods | bit);
}

static void key(uint8_t sc, int up)
{
    static const char block[] = "789-456+1230,";       /* 47h-53h */
    const uint8_t *t;
    uint8_t c;
    int shift;

    switch (sc) {
    case 0x2A: if (!e0) modifier(LSHIFT, up); return;   /* E0 2A: Beiwerk */
    case 0x36: if (!e0) modifier(RSHIFT, up); return;
    case 0x1D: modifier(e0 ? RCTRL : CTRL, up); return;
    case 0x38: modifier(e0 ? ALTGR : ALT, up); return;
    }
    if (up)
        return;
    if (sc == 0x3A || sc == 0x45) {
        mods ^= sc == 0x3A ? CAPS : NUM;
        set_leds();
        return;
    }
    if (sc == 0x53 && mods & (CTRL | RCTRL) && mods & (ALT | ALTGR))
        hal_reboot();                   /* Strg+Alt+Entf; nichts zu retten:
                                         * geschrieben wird noch nicht */
    if (sc >= 0x47 && sc <= 0x53) {
        if (!e0 && (mods & NUM || sc == 0x4A || sc == 0x4E))
            put((uint8_t)block[sc - 0x47]);
        else
            put((uint16_t)(0x100 | sc));
        return;
    }
    if ((sc >= 0x3B && sc <= 0x44) || sc == 0x57 || sc == 0x58) {
        put((uint16_t)(0x100 | sc));    /* F1-F12 */
        return;
    }
    if (e0 && sc == 0x35) {
        put('/');
        return;
    }
    if (sc >= 90 || (e0 && sc != 0x1C))
        return;
    t = kbl_gr + 8;
    shift = (mods & (LSHIFT | RSHIFT)) != 0;
    c = t[sc];
    if (mods & CAPS && ((c >= 'a' && c <= 'z') || c == 0x84 || c == 0x94 ||
                        c == 0x81))
        shift = !shift;
    if (mods & ALTGR || (mods & CTRL && mods & ALT))
        c = t[180 + sc];
    else if (mods & (CTRL | RCTRL)) {
        if (c == 'c') {
            event_set(&brk.m.o);
            return;
        }
        c = c >= 'a' && c <= 'z' ? (uint8_t)(c - 'a' + 1) : 0;
    } else if (shift)
        c = t[90 + sc];
    if (c)
        put(c);
}

static void irq(void *arg)
{
    uint8_t st = inb(0x64), sc;
    (void)arg;
    if (!(st & 1))
        return;
    sc = inb(0x60);
    if (st & 0x20)                      /* Maus: noch kein Treiber */
        return;
    if (waiting && (sc == 0xFA || sc == 0xFE)) {
        waiting = 0;                    /* FEh "nochmal": dann eben nicht */
        nout--;
        memmove(out, out + 1, nout);
        send();
        return;
    }
    if (skip) {                         /* Rest von Pause (E1 1D 45) */
        skip--;
        return;
    }
    if (sc == 0xE1)
        skip = 2;
    else if (sc == 0xE0)
        e0 = 1;
    else {
        key(sc & 0x7F, sc & 0x80);
        e0 = 0;
    }
}

void kbd_init(void)
{
    static struct irqh h = { .fn = irq };
    unsigned i;

    event_init(&kbd_ready, WO_MANUAL, 0);
    brk.k.refs = 1;
    brk.k.kind = KO_SYNC;
    brk.k.wo = &brk.m.o;
    event_init(&brk.m.o, WO_AUTO, 0);
    if (inb(0x64) == 0xFF)
        return;                         /* kein Controller */
    for (i = 0; i < 16 && (inb(0x64) & 1); i++)
        inb(0x60);                      /* Reste vom BIOS */
    mods = NUM;
    hal_irq_attach(1, &h);
    i = hal_irq_save();
    set_leds();
    hal_irq_restore(i);
}
