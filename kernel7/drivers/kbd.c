/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Tastatur am 8042, deutsche Belegung (tools/mkkbl.py)
 *
 * Jede Taste geht an die Sitzung vorn (cons.c), Alt+Esc wechselt sie.
 * Tasten sind 16-Bit-Werte: unter 100h ein Zeichen in CP437 (Strg+A = 1),
 * darueber NKK_*. Das BIOS hat den Controller eingestellt (Satz 1,
 * Interrupt an); geaendert werden nur die Leuchten. */
#include "proc.h"
#include "fs.h"
#include "dev.h"
#include "hal_io.h"
#include "kbd_gr.h"
#include "mouse.h"

enum { LSHIFT = 1, RSHIFT = 2, CTRL = 4, RCTRL = 8, ALT = 16, ALTGR = 32,
       CAPS = 64, NUM = 128 };

static uint8_t mods = NUM, e0, skip, leds, alt_only;
static uint8_t out[8], nout;            /* an die Tastatur, je ein ACK */
static uint8_t waiting, tries;
static void again(struct timer *t);
static struct timer lost = { .fn = again };
void (*kbd_ledhook)(void);              /* USB: dort auch */

static void send(void)                  /* naechstes Byte, ohne zu warten */
{
    if (waiting || !nout)
        return;
    timer_set(&lost, hal_clock() + hal_ms(300));
    if (inb(0x64) & 2)
        return;
    waiting = 1;
    outb(0x60, out[0]);
}

static void set_leds(void)
{
    leds = (uint8_t)((mods & NUM ? 2 : 0) | (mods & CAPS ? 4 : 0));
    if (kbd_ledhook)
        kbd_ledhook();
    if (nout > sizeof out - 2)
        return;
    out[nout++] = 0xED;
    out[nout++] = leds;
    send();
}

uint8_t kbd_rate = 0x20;                /* 30 je Sekunde nach 500 ms */
static void set_rate(void)
{
    if (nout > sizeof out - 2)
        return;
    out[nout++] = 0xF3;
    out[nout++] = kbd_rate;
    send();
}
void kbd_set_rate(uint8_t r)            /* gilt fuer USB gleich mit (usbkbd.c) */
{
    uint32_t f = hal_irq_save();
    kbd_rate = r;
    set_rate();
    hal_irq_restore(f);
}

/* Keine Antwort: solange das BIOS eine USB-Tastatur oder -Maus am 8042
 * vorspielt, faengt es sie ab (P3B-F). Die Tastatur wartet dann auf das zweite
 * Byte und meldet keine Taste mehr - also von vorn, bis usb.c uebernommen hat */
static void again(struct timer *t)
{
    (void)t;
    waiting = 0;
    nout = 0;
    if (++tries < 20) {
        set_leds();
        set_rate();
    }
}

static void modifier(uint8_t bit, int up)
{
    mods = (uint8_t)(up ? mods & ~bit : mods | bit);
}

uint32_t kbd_mods(void)
{
    return (mods & (LSHIFT | RSHIFT) ? NKM_SHIFT : 0) |
           (mods & (CTRL | RCTRL) ? NKM_CTRL : 0) |
           (mods & ALT ? NKM_ALT : 0) | (mods & ALTGR ? NKM_ALTGR : 0) |
           (mods & NUM ? NKM_NUM : 0) | (mods & CAPS ? NKM_CAPS : 0);
}

/* Was die Taste ergibt: an die Sitzung vorn; steht dort das Bild des
 * Anzeigedienstes, kommt es mit in dessen Meldung */
static uint16_t *result;
static void emit(uint16_t k)
{
    if (result)
        *result = k;
    else if (k == NKK_BREAK)
        cons_break();
    else
        cons_key(k);
}

static void taste(uint8_t sc, int up)
{
    static const char block[] = "789-456+1230,";       /* 47h-53h */
    const uint8_t *t;
    uint8_t c;
    int shift = (mods & (LSHIFT | RSHIFT)) != 0;

    if (sc == 0x38 && !e0) {            /* Alt allein: Menue */
        if (up && alt_only)
            emit(NKK_ALT);
        alt_only = !up && (alt_only || !(mods & ALT));
    } else if (!up)
        alt_only = 0;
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
    if (sc == 0x53 && mods & (CTRL | RCTRL) && mods & (ALT | ALTGR)) {
        file_shutdown(NKD_REBOOT);                 /* Strg+Alt+Entf */
        return;
    }
    if (sc == 1 && mods & (CTRL | RCTRL)) {
        cons_sys_key(shift ? NKE_TASKS : NKE_LIST);     /* Strg+Esc */
        return;
    }
    if (sc == 1 && mods & ALT) {
        cons_next(shift ? -1 : 1);      /* Alt+Esc */
        return;
    }
    if (sc >= 0x47 && sc <= 0x53) {
        if (!e0 && !(mods & (CTRL | RCTRL | ALT | ALTGR)) &&
            (shift != ((mods & NUM) != 0) || sc == 0x4A || sc == 0x4E))
            emit((uint8_t)block[sc - 0x47]);
        else
            emit((uint16_t)(0x100 | sc));
        return;
    }
    if ((sc >= 0x3B && sc <= 0x44) || sc == 0x57 || sc == 0x58) {
        emit((uint16_t)(0x100 | sc));    /* F1-F12 */
        return;
    }
    if (e0 && sc == 0x35) {
        emit('/');
        return;
    }
    if (sc >= 90 || sc == 0x46 || (e0 && sc != 0x1C))
        return;
    t = kbl_gr + 8;
    c = t[sc];
    if (mods & CAPS && ((c >= 'a' && c <= 'z') || c == 0x84 || c == 0x94 ||
                        c == 0x81))
        shift = !shift;
    if (mods & ALTGR || (mods & CTRL && mods & ALT))
        c = t[180 + sc];
    else if (mods & (CTRL | RCTRL)) {
        if (c == 'c') {
            emit(NKK_BREAK);
            return;
        }
        c = c >= 'a' && c <= 'z' ? (uint8_t)(c - 'a' + 1) : 0;
    } else if (mods & ALT)
        c = 0;                          /* Alt+Taste: nur ihre Nummer */
    else if (shift)
        c = t[90 + sc];
    emit(c ? c : (uint16_t)(0x100 | sc));
}

static void key(uint8_t sc, int up)
{
    struct nk_input e;
    int raw = cons_raw();
    if (!cons_gfx_front() && !raw) {
        taste(sc, up);
        return;
    }
    memset(&e, 0, sizeof e);
    result = &e.k.key;
    taste(sc, up);
    result = 0;
    e.type = NKIN_KEY;
    e.mods = (uint8_t)kbd_mods();
    e.k.code = (uint8_t)(sc | (e0 ? 0x80 : 0));
    e.k.up = up != 0;
    if (cons_gfx_front())               /* Alt+Esc hat umgeschaltet */
        disp_input(&e);
    else if (raw && cons_raw())
        cons_rawkey(e.k.key, (uint16_t)(e.k.code | (up ? 0x100 : 0)));
}

uint8_t kbd_leds(void) { return leds; }

/* Taste einer anderen Tastatur: Satz 1, Bit 7 = mit E0h davor. [I] */
void kbd_event(uint8_t code, int up)
{
    uint32_t f = hal_irq_save();
    uint8_t old = e0;                   /* der 8042 kann mittendrin sein */
    e0 = code >> 7;
    key(code & 0x7F, up);
    e0 = old;
    hal_irq_restore(f);
}

void (*kbd_aux)(uint8_t b);
void kbd_irq(void *arg)                 /* auch IRQ 12 */
{
    uint8_t st = inb(0x64), sc;
    (void)arg;
    if (!(st & 1))
        return;
    sc = inb(0x60);
    if (st & 0x20) {
        if (kbd_aux)
            kbd_aux(sc);
        return;
    }
    if (waiting && (sc == 0xFA || sc == 0xFE)) {
        waiting = 0;                    /* FEh "nochmal": dann eben nicht */
        tries = 0;
        nout--;
        memmove(out, out + 1, nout);
        timer_cancel(&lost);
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

/* Zustand, den das BIOS hinterlassen hat (0040:0017) */
__init void kbd_locks(uint8_t bda)
{
    mods = (uint8_t)((bda & 0x20 ? NUM : 0) | (bda & 0x40 ? CAPS : 0));
}

void kbd_init(void)
{
    static struct irqh h = { .fn = kbd_irq };
    unsigned i;

    if (inb(0x64) == 0xFF)
        return;                         /* kein Controller */
    for (i = 0; i < 16 && (inb(0x64) & 1); i++)
        inb(0x60);                      /* Reste vom BIOS */
    hal_irq_attach(1, &h);
    dev_isa(NKDC_KEYBOARD, "KBD", "", 0x60, 1, 1, 0xFF);
    i = hal_irq_save();
    set_leds();
    set_rate();
    hal_irq_restore(i);
}
