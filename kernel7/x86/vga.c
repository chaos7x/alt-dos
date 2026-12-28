/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Textmodus der VGA merken und wiederherstellen
 *
 * Grafiktreiber stellen nur ihre Karte zurueck. Was jede VGA gleich hat, macht
 * der Kernel: Register, Palette und den Zeichensatz in Ebene 2, denn der
 * Bildspeicher ist nach der Grafik ueberschrieben. */
#include "kern.h"
#include "hal_x86.h"

static uint8_t get(uint16_t p, uint8_t i)
{
    outb(p, i);
    return inb((uint16_t)(p + 1));
}
static void put(uint16_t p, uint8_t i, uint8_t v)
{
    outb(p, i);
    outb((uint16_t)(p + 1), v);
}

/* v < 0: nur lesen */
uint32_t hal_vga_reg(uint16_t p, uint8_t i, int v)
{
    uint8_t old = get(p, i);
    if (v >= 0)
        outb((uint16_t)(p + 1), (uint8_t)v);
    return old;
}

/* Ebene 2 bei A0000h statt der Zellen bei B8000h; danach wieder zurueck */
static void plane(int on, const struct hal_vga *v)
{
    put(0x3C4, 2, on ? 4 : v->seq[2]);
    put(0x3C4, 4, on ? 7 : v->seq[4]);
    put(0x3CE, 4, on ? 2 : v->gc[4]);
    put(0x3CE, 5, on ? 0 : v->gc[5]);
    put(0x3CE, 6, on ? 4 : v->gc[6]);
}

void hal_vga_save(struct hal_vga *v, uint8_t *font)
{
    unsigned i;
    uint32_t f = hal_irq_save();

    v->misc = inb(0x3CC);
    for (i = 0; i < 5; i++)
        v->seq[i] = get(0x3C4, (uint8_t)i);
    for (i = 0; i < 25; i++)
        v->crtc[i] = get(0x3D4, (uint8_t)i);
    for (i = 0; i < 9; i++)
        v->gc[i] = get(0x3CE, (uint8_t)i);
    for (i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(0x3C0, (uint8_t)i);
        v->attr[i] = inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x3C0, 0x20);                  /* Bild wieder an */
    outb(0x3C7, 0);
    for (i = 0; i < 768; i++)
        v->pal[i] = inb(0x3C9);
    v->font_h = (uint8_t)((v->crtc[9] & 0x1F) + 1);
    plane(1, v);
    memcpy(font, P2V(0xA0000), 8192);
    plane(0, v);
    hal_irq_restore(f);
}

void hal_vga_restore(const struct hal_vga *v, const uint8_t *font)
{
    unsigned i;
    uint32_t f = hal_irq_save();

    outb(0x3C2, v->misc);
    put(0x3C4, 0, 1);                   /* anhalten, solange sich der */
    for (i = 1; i < 5; i++)             /* Takt aendert */
        put(0x3C4, (uint8_t)i, i == 1 ? v->seq[1] | 0x20 : v->seq[i]);
    put(0x3C4, 0, 3);
    put(0x3D4, 0x11, v->crtc[0x11] & 0x7F);     /* Sperre auf */
    for (i = 0; i < 25; i++)
        put(0x3D4, (uint8_t)i, i == 0x11 ? v->crtc[i] & 0x7F : v->crtc[i]);
    put(0x3D4, 0x11, v->crtc[0x11]);
    for (i = 0; i < 9; i++)
        put(0x3CE, (uint8_t)i, v->gc[i]);
    inb(0x3DA);
    for (i = 0; i < 21; i++) {
        outb(0x3C0, (uint8_t)i);
        outb(0x3C0, v->attr[i]);
    }
    outb(0x3C0, 0x20);
    outb(0x3C6, 0xFF);
    outb(0x3C8, 0);
    for (i = 0; i < 768; i++)
        outb(0x3C9, v->pal[i]);
    plane(1, v);
    memcpy(P2V(0xA0000), font, 8192);
    plane(0, v);
    put(0x3C4, 1, v->seq[1]);
    hal_irq_restore(f);
}
