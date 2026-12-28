/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - serielle Anschluesse COM1 bis COM4 (8250 bis 16550)
 *
 * Gesucht wird ein Anschluss erst, wenn ihn ein Programm oeffnet; vorher kostet
 * er nichts. Danach laeuft beides ueber den Interrupt: der Empfang in einen
 * Ring von einer Seite, das Senden aus einem kleinen. Vorbild ist der Treiber
 * der 6.x (kernel/comirq.c), der beim Senden noch fragt.
 *
 * COM1 und COM3 teilen sich IRQ 4, COM2 und COM4 IRQ 3. Die Leitungen sind
 * flankengesteuert: gegangen wird erst, wenn beide nichts mehr melden. */
#include "proc.h"
#include "hal_io.h"

#define NPORT   4
#define TXN     1024u                   /* Zweierpotenz */

enum { DATA, IER, IIR, LCR, MCR, LSR, MSR };
enum { L_DTR = 1, L_RTS = 2, L_LOOP = 16, L_OUT2 = 8 };     /* MCR */

struct uart {
    struct kobj k;                      /* muss vorn stehen */
    struct waitobj can_r, can_w;
    struct mutex lock;                  /* Leser und Schreiber */
    uint16_t base;
    uint8_t open, fifo, mcr, ier, flow, lost, lcr;
    uint8_t held;                       /* RTS ist zurueckgenommen */
    uint8_t xoff;                       /* die Gegenstelle haelt uns an */
    uint32_t baud;
    char *rx;                           /* nur, solange offen */
    uint32_t rat, rn, tat, tn;          /* Anfang, Fuellung */
    char tx[TXN];
};
static const uint16_t base_of[NPORT] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
static struct uart *uarts[NPORT];       /* bleibt nach dem ersten Oeffnen */
static struct mutex opening = {
    .o = { .type = WO_MUTEX, .waiters = { &opening.o.waiters, &opening.o.waiters } }
};

static uint8_t rd(const struct uart *u, unsigned r)
{
    return inb((uint16_t)(u->base + r));
}
static void wr(const struct uart *u, unsigned r, uint8_t v)
{
    outb((uint16_t)(u->base + r), v);
}

/* Erst lesen, ob es einer sein kann, dann im Kreis senden lassen: der
 * Baustein zeigt dabei seine Ausgaenge als Eingaenge */
static __attribute__((noinline)) int is_uart(uint16_t b)
{
    uint8_t mcr, ok;
    if (inb(b + LSR) == 0xFF || inb(b + IIR) & 0x30 || inb(b + IER) & 0xF0 ||
        (mcr = inb(b + MCR)) & 0xE0)
        return 0;
    outb(b + MCR, L_LOOP | L_OUT2 | L_RTS);
    ok = (inb(b + MSR) & 0xF0) == 0x90;
    outb(b + MCR, mcr);
    return ok;
}

/* Interrupts aus bei allen folgenden bis serial_irq */

static void set_ier(struct uart *u, uint8_t v)
{
    if (u->ier != v)
        wr(u, IER, u->ier = v);
}

static void state(struct uart *u)
{
    if (u->rn)
        event_set(&u->can_r);
    else
        event_reset(&u->can_r);
    if (u->tn < TXN)
        event_set(&u->can_w);
    else
        event_reset(&u->can_w);
}

/* Der Sender ist leer: nachlegen, so viel er nimmt. Kann er nicht, bleibt sein
 * Interrupt aus; der von CTS stoesst wieder an */
static void feed(struct uart *u)
{
    unsigned n;
    if (!(rd(u, LSR) & 0x20)) {         /* er sendet noch: melden, wenn er fertig ist */
        if (u->tn)
            set_ier(u, u->ier | 2);
        return;
    }
    if (!u->xoff && (!(u->flow & NKL_CTS) || rd(u, MSR) & 0x10)) {
        for (n = u->fifo ? 16 : 1; n && u->tn; n--) {
            wr(u, DATA, (uint8_t)u->tx[u->tat]);
            u->tat = (u->tat + 1) % TXN;
            u->tn--;
        }
        if (n && !u->tn)                /* alles draussen */
            set_ier(u, u->ier & ~2);
        else
            set_ier(u, u->ier | 2);
    } else
        set_ier(u, u->ier & ~2);
}

static void drain(struct uart *u)
{
    unsigned i;
    uint8_t s, c;
    for (i = 0; i < 64 && (s = rd(u, LSR)) & 1 && s != 0xFF; i++) {
        u->lost |= s & 0x1E;
        c = rd(u, DATA);
        if (u->flow & NKL_XON && (c == 0x11 || c == 0x13))
            u->xoff = c == 0x13;
        if (!u->rx)
            continue;
        if (u->rn == PAGE_SIZE)
            u->lost |= 2;
        else
            u->rx[(u->rat + u->rn++) % PAGE_SIZE] = (char)c;
    }
    /* Gegenstelle anhalten, bevor der Ring voll ist */
    if (u->flow & NKL_CTS && !u->held && u->mcr & L_RTS && u->rn > PAGE_SIZE / 4 * 3) {
        u->held = 1;
        wr(u, MCR, u->mcr & ~L_RTS);
    }
}

static void serial_irq(void *arg)
{
    unsigned i = (unsigned)(uintptr_t)arg, n, k, more = 1;

    for (k = 0; more && k < 64; k++)
        for (more = 0, n = i; n < NPORT; n += 2) {
            struct uart *u = uarts[n];
            if (!u || !u->ier || rd(u, IIR) & 1)
                continue;
            more = 1;
            drain(u);
            (void)rd(u, MSR);
            feed(u);
            state(u);
            if (!u->open && !u->tn)     /* der Rest ist gesendet */
                set_ier(u, 0);
        }
}

/* Teiler und Format; der Interrupt laese sonst den Teiler als Zeichen */
static void line(struct uart *u, uint32_t baud, uint8_t lcr)
{
    uint32_t d = (115200 + baud / 2) / baud, f = hal_irq_save();
    if (d > 0xFFFF)
        d = 0xFFFF;
    wr(u, LCR, 0x80);
    wr(u, DATA, (uint8_t)d);
    wr(u, IER, (uint8_t)(d >> 8));
    wr(u, LCR, lcr);
    u->lcr = lcr;
    u->baud = 115200 / d;
    hal_irq_restore(f);
}

static struct uart *find(unsigned n)
{
    static struct irqh irq[2] = {
        { .fn = serial_irq, .arg = (void *)0 },
        { .fn = serial_irq, .arg = (void *)1 },
    };
    static uint8_t on[2];
    struct uart *u = uarts[n];
    uint8_t lo;

    if (u || !is_uart(base_of[n]))
        return u;
    u = kmalloc(sizeof *u);
    if (!u)
        return 0;
    memset(u, 0, sizeof *u);
    u->k.kind = KO_SERIAL;
    u->k.wo = &u->can_r;
    u->base = base_of[n];
    event_init(&u->can_r, WO_MANUAL, 0);
    event_init(&u->can_w, WO_MANUAL, 1);
    mutex_init(&u->lock);
    wr(u, IER, 0);
    /* wie das BIOS ihn eingestellt hat; ohne Einstellung 9600 8N1 */
    u->lcr = rd(u, LCR) & 0x7F;
    wr(u, LCR, 0x80);
    lo = rd(u, DATA);
    u->baud = rd(u, IER) * 256u + lo;
    wr(u, LCR, u->lcr);
    if (u->baud)
        u->baud = 115200 / u->baud;
    if (!u->baud || !(u->lcr & 3))
        line(u, 9600, 3);
    uarts[n] = u;
    if (!on[n & 1]) {
        on[n & 1] = 1;
        hal_irq_attach(n & 1 ? 3 : 4, &irq[n & 1]);
    }
    return u;
}

struct kobj *serial_open(uint32_t n, int32_t *err)
{
    struct uart *u;
    uint32_t phys = NOPAGE, f;

    *err = NK_E_NOTFOUND;
    if (n >= NPORT)
        return 0;
    mutex_lock(&opening);
    u = find(n);
    if (u) {
        *err = u->open ? NK_E_BUSY : 0;
        if (!*err && (phys = page_alloc()) == NOPAGE)
            *err = NK_E_NOMEM;
        if (!*err) {
            f = hal_irq_save();
            u->k.refs = 1;
            u->open = 1;
            u->rx = hal_p2v(phys);
            u->rat = u->rn = 0;
            u->lost = u->held = 0;
            if (u->xoff || (u->flow & NKL_CTS && !(rd(u, MSR) & 0x10)))
                u->tn = 0;              /* blieb beim letzten Mal stecken */
            u->xoff = 0;
            /* Warteschlange an, Interrupt ab 8 Zeichen. Laeuft sie noch, wird
             * nichts geloescht: der letzte sendet vielleicht noch */
            wr(u, IIR, (rd(u, IIR) & 0xC0) == 0xC0 ? 0x81 : 0x87);
            u->fifo = (rd(u, IIR) & 0xC0) == 0xC0;
            if (!u->fifo)
                wr(u, IIR, 0);
            wr(u, MCR, u->mcr = L_DTR | L_RTS | L_OUT2);
            set_ier(u, 9);              /* Empfang und Leitungen */
            drain(u);
            u->rn = 0;                  /* was vorher ankam, gilt nicht */
            u->lost = 0;
            feed(u);
            state(u);
            hal_irq_restore(f);
        }
    }
    mutex_unlock(&opening);
    return *err ? 0 : &u->k;
}

/* letzter Verweis. Was noch im Ring steht, geht hinaus */
void serial_close(struct kobj *k)
{
    struct uart *u = (struct uart *)k;
    uint32_t f = hal_irq_save();
    char *rx = u->rx;

    u->rx = 0;
    u->rn = 0;
    set_ier(u, u->tn ? u->ier & ~1 : 0);
    wr(u, LCR, u->lcr);                 /* BREAK endet */
    wr(u, MCR, u->mcr = L_OUT2);        /* DTR weg: ein Modem legt auf */
    u->open = 0;
    hal_irq_restore(f);
    page_free(hal_v2p(rx));
}

/* wie pipe_read; nowait: 0, wenn nichts da ist */
int32_t serial_read(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct uart *u = (struct uart *)k;
    struct waitobj *o = &u->can_r;
    uint32_t done = 0, n, f;
    int32_t r = 0;

    while (!done && !r && len) {
        mutex_lock(&u->lock);
        while ((n = *(volatile uint32_t *)&u->rn) != 0 && done < len) {
            if (n > PAGE_SIZE - u->rat)
                n = PAGE_SIZE - u->rat;
            if (n > len - done)
                n = len - done;
            r = copy_out(buf + done, u->rx + u->rat, n);
            if (r)
                break;
            f = hal_irq_save();
            u->rat = (u->rat + n) % PAGE_SIZE;
            u->rn -= n;
            if (u->held && u->rn < PAGE_SIZE / 4) {
                u->held = 0;
                wr(u, MCR, u->mcr);
            }
            state(u);
            hal_irq_restore(f);
            done += n;
        }
        mutex_unlock(&u->lock);
        if (done || r || nowait)
            break;
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED)
            r = NK_E_INTR;
    }
    return done ? (int32_t)done : r;
}

/* nowait: was passt, sonst alles */
int32_t serial_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct uart *u = (struct uart *)k;
    struct waitobj *o = &u->can_w;
    uint32_t done = 0, at, n, f;
    int32_t r = 0;

    while (done < len) {
        mutex_lock(&u->lock);
        while (!r && done < len) {
            f = hal_irq_save();
            at = (u->tat + u->tn) % TXN;
            n = TXN - u->tn;
            hal_irq_restore(f);
            if (n > TXN - at)
                n = TXN - at;
            if (n > len - done)
                n = len - done;
            if (!n)
                break;
            r = copy_in(u->tx + at, buf + done, n);
            if (r)
                break;
            f = hal_irq_save();
            u->tn += n;
            feed(u);
            state(u);
            hal_irq_restore(f);
            done += n;
        }
        mutex_unlock(&u->lock);
        if (r || nowait || done == len)
            break;
        if (wait_user(&o, 1, 0, WAIT_FOREVER) == WAIT_KILLED)
            r = NK_E_INTR;
        if (r)
            break;
    }
    return done ? (int32_t)done : r;
}

int32_t serial_ctl(struct kobj *k, uint32_t p, uint32_t set)
{
    struct uart *u = (struct uart *)k;
    struct nk_serial s;
    uint32_t f;

    if (set > (NKL_LINE | NKL_WIRES))
        return NK_E_ARG;
    if (set && copy_in(&s, p, sizeof s))
        return NK_E_PTR;
    if (set & NKL_LINE && (!s.baud || s.baud > 115200 || s.lcr > 0x3F ||
                           s.flow > (NKL_CTS | NKL_XON)))
        return NK_E_ARG;
    mutex_lock(&u->lock);
    f = hal_irq_save();
    if (set & NKL_LINE) {
        drain(u);
        line(u, s.baud, s.lcr);
        wr(u, IER, u->ier);
        u->flow = s.flow;
        if (!(u->flow & NKL_CTS))
            u->held = 0;
        if (!(u->flow & NKL_XON))
            u->xoff = 0;
    }
    if (set & NKL_WIRES) {
        u->mcr = (uint8_t)(L_OUT2 | (s.wires & (NKL_DTR | NKL_RTS)));
        wr(u, LCR, u->lcr | (s.wires & NKL_BREAK ? 0x40 : 0));
    }
    if (set) {
        wr(u, MCR, u->held ? u->mcr & ~L_RTS : u->mcr);
        feed(u);
        state(u);
    }
    memset(&s, 0, sizeof s);
    s.baud = u->baud;
    s.lcr = u->lcr;
    s.flow = u->flow;
    s.wires = (uint8_t)((u->mcr & 3) | (rd(u, LCR) & 0x40 ? NKL_BREAK : 0));
    s.lsr = (uint8_t)((rd(u, LSR) & 0x60) | u->lost);
    u->lost = 0;
    s.msr = rd(u, MSR);
    s.fifo = u->fifo;
    s.base = u->base;
    s.in = u->rn;
    s.out = u->tn;
    hal_irq_restore(f);
    mutex_unlock(&u->lock);
    if (s.in)
        s.lsr |= 1;
    if (s.out)
        s.lsr &= ~0x60;
    return copy_out(p, &s, sizeof s);
}
