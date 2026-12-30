/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Druckeranschluesse LPT1 bis LPT3
 *
 * Nur schreiben, wie die 6.x (lpt_write in kernel/kernel.c) ohne Interrupt: der
 * Drucker nimmt in seinen Speicher, so schnell wir schicken, und wenn er voll ist,
 * dauert es laenger als jeder Interrupt. Gesucht wird erst beim Oeffnen.
 *
 * Hier steht auch, wer hinter welchem Namen steckt (include/lpt.h). */
#include "lpt.h"
#include "hal_io.h"

enum { DATA, STATUS, CTRL };
enum { S_ERROR = 8, S_PAPER = 32, S_READY = 128 };      /* S_ERROR: 1 = in Ordnung */
enum { C_STROBE = 1, C_INIT = 4, C_SELECT = 8 };        /* C_INIT: 0 = zuruecksetzen */

static struct port {
    struct lpt l;                       /* muss vorn stehen */
    uint16_t base;
} port[NLPT];
static struct lpt *slot[2][NLPT];       /* 1: ein Programm hat den Namen */
static struct mutex looking = MUTEX_INIT(looking);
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

/* --- wer hinter den Namen steckt ---------------------------------------- */

static int32_t port_write(struct lpt *l, uint32_t buf, uint32_t len, int nowait);
static const struct lpt_ops port_ops = { .write = port_write };

/* [T] Parallelanschluesse bekommen die ersten Namen, vor allem anderen */
static void look(void)
{
    static const uint16_t base[] = { 0x3BC, 0x378, 0x278 };     /* wie das BIOS */
    unsigned i, k = 0;
    mutex_lock(&looking);
    for (i = 0; !looked && i < NLPT; i++)
        if (is_lpt(base[i])) {
            struct port *p = &port[k];
            p->l.k.kind = KO_PARALLEL;
            p->l.ops = &port_ops;
            mutex_init(&p->l.lock);
            p->base = base[i];
            slot[0][k++] = &p->l;
        }
    looked = 1;
    mutex_unlock(&looking);
}

int lpt_add(struct lpt *l, int n, int served)
{
    uint32_t f;
    int i;
    look();
    l->k.kind = KO_PARALLEL;
    mutex_init(&l->lock);
    f = hal_irq_save();
    for (i = n < 0 ? 0 : n; i < NLPT && slot[served][i]; i++)
        if (n >= 0)
            i = NLPT;
    if (i < NLPT)
        slot[served][i] = l;
    hal_irq_restore(f);
    return i < NLPT ? i : -1;
}

void lpt_drop(struct lpt *l)
{
    uint32_t f = hal_irq_save();
    unsigned i, open = l->open;
    for (i = 0; i < 2 * NLPT; i++)
        if (slot[i / NLPT][i % NLPT] == l)
            slot[i / NLPT][i % NLPT] = 0;
    l->gone = 1;
    hal_irq_restore(f);
    if (!open)
        l->ops->free(l);
}

struct lpt *lpt_served(unsigned n) { return n < NLPT ? slot[1][n] : 0; }

struct kobj *lpt_open(uint32_t n, int32_t *err)
{
    struct lpt *l = 0;
    uint32_t f;

    look();
    *err = NK_E_NOTFOUND;
    f = hal_irq_save();
    if (n < NLPT && (l = slot[1][n] ? slot[1][n] : slot[0][n]) != 0) {
        *err = l->open ? NK_E_BUSY : 0;
        if (!l->open) {
            l->open = 1;
            l->k.refs = 1;
        }
    }
    hal_irq_restore(f);
    if (*err)
        return 0;
    if (l->ops == &port_ops)
        outb(((struct port *)l)->base + CTRL, C_INIT | C_SELECT);
    return &l->k;
}

void lpt_close(struct kobj *k)
{
    struct lpt *l = (struct lpt *)k;
    uint32_t f;
    unsigned gone;
    if (l->ops->close)
        l->ops->close(l);
    f = hal_irq_save();
    l->open = 0;
    gone = l->gone;
    hal_irq_restore(f);
    if (gone)
        l->ops->free(l);
}

int32_t lpt_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct lpt *l = (struct lpt *)k;
    return l->ops->write(l, buf, len, nowait);
}

/* --- Parallelanschluss --------------------------------------------------- */

/* nowait: so viel, wie der Drucker ohne Pause nimmt; auch 0, wenn er aus ist, kein
 * Papier hat oder belegt ist. Sonst wartet es, bis alles draussen ist */
static int32_t port_write(struct lpt *l, uint32_t buf, uint32_t len, int nowait)
{
    uint16_t io = ((struct port *)l)->base;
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
            while (((s = inb(io + STATUS)) & (S_READY | S_PAPER | S_ERROR)) !=
                       (S_READY | S_ERROR) && spin)
                spin--;
            if ((s & (S_READY | S_PAPER | S_ERROR)) != (S_READY | S_ERROR))
                break;
            outb(io + DATA, b[i]);
            outb(io + CTRL, C_INIT | C_SELECT | C_STROBE);
            outb(io + CTRL, C_INIT | C_SELECT);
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
