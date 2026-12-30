/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Drucker an USB (Druckerklasse 7/1, Protokoll 1 und 2)
 *
 * Er bekommt beim Stecken den ersten freien Namen von LPT1 bis LPT3
 * (include/lpt.h) und verliert ihn beim Abziehen. Daten gehen unveraendert
 * hinaus: der Drucker muss PCL, PostScript, ESC/P oder Text verstehen.
 *
 * Ein Drucker nimmt gern lange nichts (Papier, rechnet), der Controller macht
 * aber einen Auftrag nach dem anderen, und an ihm haengen vielleicht auch
 * Platten. Darum gibt es Fristen; danach zaehlt usbep.sent, was angekommen ist.
 * Nahm er zuletzt nichts, fragt ein einzelnes Paket nach: ein Emulator, der den
 * Drucker durchreicht, schickt mehrere im Voraus, und die kaemen doppelt. */
#include "usb.h"
#include "dev.h"
#include "lpt.h"

#define T_XFER  2000                    /* ms je Auftrag; kommt nur einmal vor ... */
#define T_ASK   30                      /* ... danach wird nur nachgefragt */
#define T_LONG  125                     /* laenger als das: kuerzere Auftraege */

struct prn {
    struct lpt l;                       /* muss vorn stehen */
    struct usbdev *d;                   /* 0 = abgezogen; unter l.lock */
    struct usbep *out;
    uint32_t page;
    uint32_t chunk;                     /* Bytes je Auftrag, bis eine Seite */
    uint8_t slow;
};

static int32_t prn_write(struct lpt *l, uint32_t buf, uint32_t len, int nowait)
{
    struct prn *p = (struct prn *)l;
    struct dmaseg s = { p->page, 0 };
    uint32_t done = 0, n, got;
    uint64_t t;
    int32_t r = 0;
    int e;

    while (done < len && !r && !current->proc->dying) {
        mutex_lock(&l->lock);
        n = len - done < p->chunk ? len - done : p->chunk;
        got = 0;
        if (!p->d || p->d->gone)
            r = NK_E_NOTFOUND;
        else
            r = copy_in(hal_p2v(p->page), buf + done, n);
        if (!r) {
            s.len = n;
            t = hal_clock();
            e = usb_bulk(p->d, p->out, &s, 1, p->slow ? T_ASK : T_XFER);
            t = (hal_clock() - t) / (HAL_CLOCK_HZ / 1000);
            got = e >= 0 ? (uint32_t)e : p->out->sent;
            if (e == UE_STALL)
                usb_clear_halt(p->d, p->out);
            p->slow = got < n;
            if (p->slow)
                p->chunk = p->out->mps;
            else if (t > T_LONG) {
                if (p->chunk > p->out->mps)
                    p->chunk /= 2;
            } else if (p->chunk < PAGE_SIZE)
                p->chunk *= 2;
        }
        mutex_unlock(&l->lock);
        done += got;
        if (!r && got < n) {
            if (nowait)
                break;
            thread_sleep(100);
        }
    }
    return r && !done ? r : (int32_t)done;
}

static void prn_free(struct lpt *l)
{
    page_free(((struct prn *)l)->page);
    kfree(l);
}

static const struct lpt_ops ops = { .write = prn_write, .free = prn_free };

/* kommt s (Grossbuchstaben) in den n Bytes b vor? */
static int has(const uint8_t *b, unsigned n, const char *s)
{
    unsigned i, k;
    for (i = 0; i < n; i++) {
        for (k = 0; s[k] && i + k < n; k++)
            if ((b[i + k] >= 'a' && b[i + k] <= 'z' ? b[i + k] - 32 : b[i + k]) != s[k])
                break;
        if (!s[k])
            return 1;
    }
    return 0;
}

static int prn_attach(struct usbdev *d, struct usbif *f)
{
    struct prn *p;
    uint8_t *b;
    unsigned i = 0;
    int r, n;

    if (f->proto != 1 && f->proto != 2) /* 1284.4, IPP ueber USB */
        return 1;
    p = kmalloc(sizeof *p);
    if (!p)
        return -1;
    memset(p, 0, sizeof *p);
    p->page = page_alloc();
    if (p->page == NOPAGE) {
        kfree(p);
        return -1;
    }
    p->l.ops = &ops;
    p->out = &d->ep[f->ep];
    p->chunk = p->out->mps;
    p->d = d;
    n = lpt_add(&p->l, -1, 0);
    if (n < 0) {
        kprintf("USB-Drucker: LPT1 bis LPT3 sind belegt\n");
        prn_free(&p->l);
        return -1;
    }
    f->data = p;
    if (d->dev)
        ksnprintf(d->dev->unit, sizeof d->dev->unit, "LPT%u", n + 1);
    if (!quiet)
        kprintf("USB-Drucker an LPT%u\n", n + 1);
    /* Kennung nach IEEE 1284: "MFG:..;MDL:..;CMD:PCL,..;", davor zwei Byte Laenge.
     * wIndex: Schnittstelle oben, Alternative unten */
    b = kmalloc(512);
    r = b ? usb_ctl(d, 0xA1, 0, 0, (uint16_t)(f->num << 8), b, 512) : 0;
    if (r > 2) {
        i = (has(b, (unsigned)r, "CMD:") || has(b, (unsigned)r, "COMMAND SET:")) &&
            !has(b, (unsigned)r, "PCL") && !has(b, (unsigned)r, "SCRIPT") &&
            !has(b, (unsigned)r, "ESCP");
        if (i)
            kprintf("Drucker an LPT%u nennt weder PCL noch PostScript (nur für Windows?)\n",
                    n + 1);
    }
    kfree(b);
    return 0;
}

static void prn_detach(struct usbdev *d, struct usbif *f)
{
    struct prn *p = f->data;
    (void)d;
    mutex_lock(&p->l.lock);             /* einen laufenden Auftrag abwarten */
    p->d = 0;
    mutex_unlock(&p->l.lock);
    lpt_drop(&p->l);
}

const struct usbclass usb_prn = {
    7, 1, 0xFF, UT_BULK, 1, NKDC_PARALLEL, 0, "USBPRINT", prn_attach, prn_detach, 1
};
