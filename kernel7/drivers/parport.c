/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Druckeranschluesse LPT1 bis LPT3
 *
 * Nur schreiben, wie die 6.x (lpt_write in kernel/kernel.c) ohne Interrupt: der
 * Drucker nimmt in seinen Speicher, so schnell wir schicken, und wenn er voll ist,
 * dauert es laenger als jeder Interrupt. Gesucht wird erst beim Oeffnen.
 *
 * Andere Anschluesse (USB, Netz) werden eigene Objekte neben diesem; fuer Programme
 * ist ein Drucker ein Name, den DosCreate kennt. */
#include "proc.h"
#include "hal_io.h"

#define NPORT   3
enum { DATA, STATUS, CTRL };
enum { S_ERROR = 8, S_PAPER = 32, S_READY = 128 };      /* S_ERROR: 1 = in Ordnung */
enum { C_STROBE = 1, C_INIT = 4, C_SELECT = 8 };        /* C_INIT: 0 = zuruecksetzen */

static struct lpt {
    struct kobj k;                      /* muss vorn stehen */
    struct mutex lock;
    uint16_t base;
    uint8_t open;
} lpt[NPORT];
static struct mutex opening = MUTEX_INIT(opening);
static uint8_t looked;

/* Erst lesen: fehlt der Anschluss, kommt FFh. Dann muss das Datenregister behalten,
 * was man hineinschreibt; ohne Strobe merkt der Drucker davon nichts */
static __attribute__((noinline)) int is_lpt(uint16_t b)
{
    uint8_t was, ok;
    if (inb(b + STATUS) == 0xFF && inb(b + CTRL) == 0xFF)
        return 0;
    if (inb(b + CTRL) & C_STROBE)       /* so steht kein Anschluss in Ruhe */
        return 0;
    was = inb(b + DATA);
    outb(b + DATA, 0x55);
    ok = inb(b + DATA) == 0x55;
    outb(b + DATA, 0xAA);
    ok &= inb(b + DATA) == 0xAA;
    outb(b + DATA, was);
    return ok;
}

int parport_there(uint16_t b) { return is_lpt(b); }

struct kobj *parport_open(uint32_t n, int32_t *err)
{
    static const uint16_t base[] = { 0x3BC, 0x378, 0x278 };     /* wie das BIOS */
    struct lpt *l = &lpt[n];
    unsigned i, k = 0;

    *err = NK_E_NOTFOUND;
    if (n >= NPORT)
        return 0;
    mutex_lock(&opening);
    for (i = 0; !looked && i < NPORT; i++)
        if (is_lpt(base[i])) {
            lpt[k].k.kind = KO_PARALLEL;
            mutex_init(&lpt[k].lock);
            lpt[k++].base = base[i];
        }
    looked = 1;
    if (l->base) {
        *err = l->open ? NK_E_BUSY : 0;
        if (!l->open) {
            l->open = 1;
            l->k.refs = 1;
            outb(l->base + CTRL, C_INIT | C_SELECT);
        }
    }
    mutex_unlock(&opening);
    return *err ? 0 : &l->k;
}

void parport_close(struct kobj *k) { ((struct lpt *)k)->open = 0; }

/* nowait: so viel, wie der Drucker ohne Pause nimmt; auch 0, wenn er aus ist, kein
 * Papier hat oder belegt ist. Sonst wartet es, bis alles draussen ist */
int32_t parport_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct lpt *l = (struct lpt *)k;
    uint8_t b[128];
    uint32_t done = 0, i, n, spin = 20;
    int32_t r = 0;

    while (done < len && !r && !current->proc->dying) {
        n = len - done < sizeof b ? len - done : sizeof b;
        r = copy_in(b, buf + done, n);
        if (r)
            break;
        mutex_lock(&l->lock);
        for (i = 0; i < n; i++, spin = 500) {
            uint8_t s;
            while (((s = inb(l->base + STATUS)) & (S_READY | S_PAPER | S_ERROR)) !=
                       (S_READY | S_ERROR) && spin)
                spin--;
            if ((s & (S_READY | S_PAPER | S_ERROR)) != (S_READY | S_ERROR))
                break;
            outb(l->base + DATA, b[i]);
            outb(l->base + CTRL, C_INIT | C_SELECT | C_STROBE);
            outb(l->base + CTRL, C_INIT | C_SELECT);
        }
        mutex_unlock(&l->lock);
        done += i;
        if (i < n) {
            if (nowait)
                break;
            thread_sleep(10);
            spin = 20;
        }
    }
    return r && !done ? r : (int32_t)done;
}
