/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Disketten (NEC 765, Intel 82077), A: und B:
 *
 * Verfahren und Zahlen wie kernel/floppy.c der 6.x, neu geschrieben. Welche
 * Laufwerke es gibt, sagt das CMOS; der Controller wird erst angefasst, wenn
 * jemand eine Diskette benutzt. Gelesen wird immer eine ganze Spur in den
 * DMA-Puffer (Sektor fuer Sektor kostete je eine Umdrehung), geschrieben
 * sofort: solange die Lampe brennt, ist noch etwas zu tun. Welches Format
 * eingelegt ist, zeigt die Datenrate: READ ID gelingt nur mit der, mit der
 * die Diskette beschrieben ist. Einen Wechsel meldet das Laufwerk (3F7h
 * Bit 7); die mit 360 KB koennen das nicht. */
#include "fs.h"
#include "nkapi.h"
#include "dev.h"
#include "hal_io.h"

#define DOR     0x3F2                   /* Motoren, Auswahl, Reset */
#define MSR     0x3F4
#define FIFO    0x3F5
#define DIR     0x3F7                   /* lesen: Bit 7 = gewechselt */
#define CCR     0x3F7                   /* schreiben: Datenrate */

struct fmt {
    uint16_t sectors;
    uint8_t spt, rate, gap;
    uint8_t dstep;                      /* 40 Spuren im 80-Spur-Laufwerk */
    uint8_t perp;                       /* 2,88 MB */
};
static const struct fmt fmts[] = {
    {  720,  9, 2, 0x2A, 0, 0 },        /* 360 KB, 250 kbit/s */
    {  720,  9, 1, 0x23, 1, 0 },        /* 360 KB im 1,2-MB-Laufwerk, 300 */
    { 2400, 15, 0, 0x1B, 0, 0 },        /* 1,2 MB, 500 */
    { 1440,  9, 2, 0x2A, 0, 0 },        /* 720 KB, 250 */
    { 2880, 18, 0, 0x1B, 0, 0 },        /* 1,44 MB, 500 */
    { 5760, 36, 3, 0x1B, 0, 1 },        /* 2,88 MB, 1000 */
};
/* Formate je Laufwerkstyp (CMOS 10h), 9 = Ende */
static const uint8_t can[6][4] = {
    { 9 }, { 0, 9 }, { 2, 1, 9 }, { 3, 9 }, { 4, 3, 9 }, { 5, 4, 3, 9 }
};
static const char *const names[6] = {
    "", "360 KB", "1,2 MB", "720 KB", "1,44 MB", "2,88 MB"
};

struct drive {
    struct blkdev b;                    /* muss vorn stehen */
    uint8_t type, nr;
    uint8_t cyl;                        /* dort steht der Kopf, FFh = ? */
    uint8_t known;                      /* f gilt */
    const struct fmt *f;
    uint64_t seen;                      /* zuletzt nachgesehen */
};
static struct drive drv[2];
static struct mutex lock;               /* Controller und Puffer */
static struct waitobj ev;
static struct irqh irqh;
static struct timer off;
static uint8_t motors, ready, rate, perp, busy, sel;
static uint8_t *buf;                    /* eine Seite einer Spur */
static struct drive *buf_d;             /* wessen; 0 = nichts darin */
static uint32_t buf_trk, buf_lo, buf_hi;        /* gueltige Sektoren [lo, hi) */

static void irq(void *arg)
{
    (void)arg;
    event_set(&ev);
}

static void dor(void)
{
    outb(DOR, (uint8_t)(0x0C | sel | motors << 4));
}

static void motor_off(struct timer *t)
{
    if (busy)                           /* gleich noch einmal nachsehen */
        timer_set(t, hal_clock() + hal_ms(1000));
    else {
        motors = 0;
        dor();
    }
}

/* Sprechen mit dem Controller; ohne Antwort haengt er, dann hilft reset() */
static int put(uint8_t v)
{
    uint64_t end = hal_clock() + hal_ms(10);
    while ((inb(MSR) & 0xC0) != 0x80)
        if (hal_clock() > end)
            return -1;
    outb(FIFO, v);
    return 0;
}

static int get(void)
{
    uint64_t end = hal_clock() + hal_ms(10);
    while ((inb(MSR) & 0xD0) != 0xD0)
        if (hal_clock() > end)
            return -1;
    return inb(FIFO);
}

/* n Byte schicken; das Ende meldet der Interrupt, 0 oder -1 */
static int cmd(const uint8_t *c, unsigned n, uint32_t ms)
{
    event_reset(&ev);
    while (n--)
        if (put(*c++))
            return -1;
    return ms && wait_one(&ev, ms) == WAIT_TIMEOUT ? -1 : 0;
}

static int sense(void)                  /* Zylinder nach Suchen oder Reset */
{
    put(8);
    return get() < 0 ? -1 : get();
}

static int reset(void)
{
    static const uint8_t specify[] = { 3, 0xDF, 0x02 };
    unsigned i;
    int r;

    drv[0].cyl = drv[1].cyl = 0xFF;
    rate = 0xFF;
    perp = ready = 0;
    event_reset(&ev);
    outb(DOR, 0);
    hal_clock();                        /* mindestens 500 ns */
    thread_yield();
    dor();
    if (wait_one(&ev, 1000) == WAIT_TIMEOUT)
        return -1;
    for (i = 0; i < 4; i++)             /* fuer jedes denkbare Laufwerk */
        sense();
    r = cmd(specify, 3, 0);             /* Schritt 3 ms, DMA */
    ready = !r;
    return r;
}

/* Laufwerk waehlen, Motor an. spin: warten, bis er laeuft */
static int choose(struct drive *d, int spin)
{
    uint8_t m = (uint8_t)(1 << d->nr);
    sel = d->nr;
    if (!(motors & m)) {
        motors |= m;
        dor();
        if (spin)
            thread_sleep(d->type < 3 ? 500 : 300);
        else
            motors &= (uint8_t)~m;      /* laeuft an, zaehlt noch nicht */
    } else
        dor();
    return ready ? 0 : reset();
}

static int recalibrate(struct drive *d)
{
    uint8_t c[] = { 7, d->nr };
    unsigned i;
    for (i = 0; i < 2; i++) {           /* 77 Schritte je Versuch */
        d->cyl = 0xFF;
        if (cmd(c, 2, 3000))
            return -1;
        if (!sense()) {
            d->cyl = 0;
            return 0;
        }
    }
    return -1;
}

static int seek(struct drive *d, uint32_t cyl, uint32_t head)
{
    uint8_t c[] = { 0x0F, (uint8_t)(head << 2 | d->nr), (uint8_t)cyl };
    if (d->cyl == cyl)
        return 0;
    d->cyl = 0xFF;
    if (cmd(c, 3, 3000) || sense() != (int)cyl)
        return -1;
    d->cyl = (uint8_t)cyl;
    thread_sleep(15);                   /* bis der Kopf ruhig steht */
    return 0;
}

static void dma(uint32_t off_, uint32_t n, int write)
{
    uint32_t a = pmem_dma + off_, f = hal_irq_save();
    n--;
    outb(0x0A, 6);                      /* Kanal 2 anhalten */
    outb(0x0C, 0);
    outb(0x0B, write ? 0x4A : 0x46);
    outb(0x04, (uint8_t)a);
    outb(0x04, (uint8_t)(a >> 8));
    outb(0x81, (uint8_t)(a >> 16));
    outb(0x0C, 0);
    outb(0x05, (uint8_t)n);
    outb(0x05, (uint8_t)(n >> 8));
    outb(0x0A, 2);
    hal_irq_restore(f);
}

/* Ergebnis eines Befehls: 0 = gut */
static int result(void)
{
    int r[7], i;
    for (i = 0; i < 7; i++)
        if ((r[i] = get()) < 0)
            return -1;
    return r[0] & 0xC0 ? -1 : 0;
}

/* Sektoren [a, e) der Spur trk (Zylinder * 2 + Kopf), einmal versucht */
static int once(struct drive *d, uint32_t trk, uint32_t a, uint32_t e, int write)
{
    const struct fmt *f = d->f;
    uint32_t cyl = trk >> 1, head = trk & 1;
    uint8_t c[] = { write ? 0x45 : 0x46, (uint8_t)(head << 2 | d->nr),
                    (uint8_t)cyl, (uint8_t)head, (uint8_t)(a + 1), 2,
                    (uint8_t)e, f->gap, 0xFF };
    if (seek(d, cyl << f->dstep, head))
        return -1;
    dma(a << 9, (e - a) << 9, write);
    if (cmd(c, sizeof c, 2000)) {
        ready = 0;                      /* er haengt */
        return -1;
    }
    return result();
}

static void set_rate(const struct fmt *f)
{
    if (rate != f->rate)
        outb(CCR, rate = f->rate);
    if (perp != f->perp) {
        uint8_t c[] = { 0x12, (uint8_t)(f->perp ? 3 : 0) };
        cmd(c, 2, 0);
        perp = f->perp;
    }
}

static int track(struct drive *d, uint32_t trk, uint32_t a, uint32_t e, int write)
{
    unsigned i;
    for (i = 0; i < 4; i++) {
        if (!ready && reset())
            return -1;
        set_rate(d->f);
        if ((!i || !recalibrate(d)) && !once(d, trk, a, e, write))
            return 0;
        if (inb(DIR) & 0x80 && d->type > 1) {
            d->b.changed = 1;           /* herausgenommen */
            return -1;
        }
    }
    return -1;
}

static int io(struct drive *d, uint64_t at, uint32_t n, void *const *pg,
              uint32_t sec, int write)
{
    uint32_t lba = (uint32_t)at;
    int r = 0;

    if (at >= d->b.sectors || n > d->b.sectors - at)
        return NK_E_IO;
    mutex_lock(&lock);
    busy = 1;
    if (d->b.changed || choose(d, 1))
        r = NK_E_IO;
    /* erst sehen, ob es noch dieselbe ist: sonst traefe es die falsche */
    if (!r && d->type > 1 && inb(DIR) & 0x80) {
        d->b.changed = 1;
        r = NK_E_IO;
    }
    while (n && !r) {
        uint32_t spt = d->f->spt, trk = lba / spt, a = lba % spt, i;
        uint32_t k = n < spt - a ? n : spt - a, e = a + k;
        int da = buf_d == d && buf_trk == trk;

        if (!write && !(da && a >= buf_lo && e <= buf_hi)) {
            buf_d = 0;
            buf_lo = 0;
            buf_hi = spt;
            if (track(d, trk, 0, spt, 0)) {     /* dann nur, was noetig ist */
                buf_lo = a;
                buf_hi = e;
                if (d->b.changed || track(d, trk, a, e, 0))
                    r = NK_E_IO;
            }
            if (!r) {
                buf_d = d;
                buf_trk = trk;
            }
        }
        for (i = 0; i < k && !r; i++) {
            uint8_t *q = (uint8_t *)pg[(sec + i) >> 3] + ((sec + i) & 7) * 512;
            if (write)
                memcpy(buf + ((a + i) << 9), q, 512);
            else
                memcpy(q, buf + ((a + i) << 9), 512);
        }
        if (write && !r) {
            if (track(d, trk, a, e, 1)) {
                r = NK_E_IO;
                buf_d = 0;
            } else if (!da || a > buf_hi || e < buf_lo) {
                buf_d = d;
                buf_trk = trk;
                buf_lo = a;
                buf_hi = e;
            } else {
                buf_lo = a < buf_lo ? a : buf_lo;
                buf_hi = e > buf_hi ? e : buf_hi;
            }
        }
        if (r && !d->b.changed)
            kprintf("%c: Sektor %u bis %u nicht %s\n", 'A' + d->nr,
                    (unsigned)lba, (unsigned)(lba + k - 1),
                    write ? "beschreibbar" : "lesbar");
        lba += k;
        sec += k;
        n -= k;
    }
    d->seen = hal_clock();
    busy = 0;
    timer_set(&off, d->seen + hal_ms(3000));
    mutex_unlock(&lock);
    return r;
}

static int fd_read(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg,
                   uint32_t sec)
{
    return io((struct drive *)b, lba, n, pg, sec, 0);
}

static int fd_write(struct blkdev *b, uint64_t lba, uint32_t n, void *const *pg,
                    uint32_t sec)
{
    return b->ro ? NK_E_DENIED : io((struct drive *)b, lba, n, pg, sec, 1);
}

static int fd_flush(struct blkdev *b)   /* geschrieben ist geschrieben */
{
    (void)b;
    return 0;
}

/* Format der eingelegten Diskette; 0, 1 = unbekannt, -1 = keine da */
static int detect(struct drive *d)
{
    const uint8_t *c;
    uint8_t id[] = { 0x4A, d->nr }, st[] = { 4, d->nr };
    int r;

    buf_d = 0;
    for (c = can[d->type]; *c != 9; c++) {
        d->f = &fmts[*c];
        if (!ready && reset())
            return -1;
        set_rate(d->f);
        if (recalibrate(d))
            return -1;
        if (cmd(id, 2, 600)) {          /* kein Index: leer */
            ready = 0;
            return -1;
        }
        r = result();
        /* Emulatoren pruefen die Rate nicht immer: den letzten Sektor der
         * Spur gibt es nur im richtigen Format */
        if (!r && !once(d, 0, d->f->spt - 1U, d->f->spt, 0)) {
            cmd(st, 2, 0);
            r = get();
            d->b.ro = r >= 0 && r & 0x40;
            return 0;
        }
    }
    /* nicht formatiert oder fremd: wie die groesste behandeln */
    d->f = &fmts[can[d->type][0]];
    return 1;
}

static int fd_media(struct blkdev *b)
{
    struct drive *d = (struct drive *)b;
    int r = 0;

    /* So schnell wechselt niemand eine Diskette. Steht changed, war ein Fehler
     * oder noch nie jemand hier. */
    if (d->known && !b->changed && hal_clock() - d->seen < hal_ms(1500))
        return 0;
    mutex_lock(&lock);
    busy = 1;
    if (choose(d, 0))
        r = NK_E_IO;
    else if (d->known && !b->changed && d->type > 1 && !(inb(DIR) & 0x80))
        ;
    else if (choose(d, 1))
        r = NK_E_IO;
    else {
        /* Ein Schritt loescht die Meldung, wenn eine Diskette da ist */
        uint8_t c[] = { 0x0F, d->nr, 1 };
        d->b.changed = 1;
        d->known = 0;
        if (d->type > 1 && inb(DIR) & 0x80) {
            recalibrate(d);
            cmd(c, 3, 3000);
            sense();
            d->cyl = 0xFF;
        }
        if ((d->type > 1 && inb(DIR) & 0x80) || detect(d) < 0)
            r = NK_E_NOMEDIA;
        else {
            d->known = 1;
            b->sectors = d->f->sectors;
            b->spt = d->f->spt;
            b->heads = 2;
        }
    }
    d->seen = hal_clock();
    busy = 0;
    timer_set(&off, d->seen + hal_ms(3000));
    mutex_unlock(&lock);
    return r;
}

void floppy_init(void)
{
    uint32_t f = hal_irq_save(), i;
    uint8_t t;

    outb(0x70, 0x10);
    t = inb(0x71);
    hal_irq_restore(f);
    /* erst lesen: ohne Controller kommt FFh */
    if (!t || t == 0xFF || inb(MSR) == 0xFF || !pmem_dma)
        return;
    buf = hal_p2v(pmem_dma);
    mutex_init(&lock);
    event_init(&ev, WO_AUTO, 0);
    off.fn = motor_off;
    irqh.fn = irq;
    hal_irq_attach(6, &irqh);
    current->dev = dev_isa(NKDC_FLOPPY, "FLOPPY", "", 0x3F0, 8, 6, 2);
    for (i = 0; i < 2; i++, t = (uint8_t)(t << 4)) {
        struct drive *d = &drv[i];
        d->type = t >> 4 == 6 ? 5 : t >> 4;
        d->nr = (uint8_t)i;
        if (!d->type || d->type > 5)
            continue;
        d->b.read = fd_read;
        d->b.write = fd_write;
        d->b.flush = fd_flush;
        d->b.media = fd_media;
        d->b.kind = BK_FLOPPY;
        d->b.changed = 1;
        ksnprintf(d->b.name, sizeof d->b.name, "%s", names[d->type]);
        d->b.dev = dev_disk(&d->b, "");
        if (d->b.dev)
            d->b.dev->device = d->type; /* wie im CMOS */
        blk_add(&d->b);
    }
}
