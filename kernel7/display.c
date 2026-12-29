/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Grafikkarte fuer den Anzeigedienst (docs/GRAFIK-7X.md)
 *
 * Der Teil in Ring 0, einer fuer alle Karten: er weiss, wo ihre Speicherbereiche
 * liegen, blendet sie dem Dienst ein, merkt sich den Textmodus und reicht
 * Tasten und Maus weiter. Was eine Karte kann, steht nur im Dienst. Wem der
 * Bildschirm gerade gehoert, entscheidet cons.c.
 *
 * Ohne Grafikkarte wird diese Datei nach dem Start frei (blk.c). */
#include "proc.h"
#include "fb.h"
#include "drivers/pci.h"
#include "drivers/mouse.h"

#define RING    100                     /* struct nk_input im Voraus */

struct disp {
    struct kobj k;                      /* muss vorn stehen */
    struct waitobj ev;
    struct console *con;                /* 0 nach NKDI_TEXT */
    uint8_t head, tail;
    struct timer tmo;                   /* Antwort auf NKIN_HIDE */
    struct nk_input ring[RING];
};
static struct disp *disp;               /* es gibt nur eine Anzeige */
static struct nk_display card;
uint8_t disp_there;
static uint16_t own;                    /* Ports der Karte, 0 = keine */

/* Textmodus; bleibt, solange die Karte in der Grafik steht */
static struct hal_vga *text;
static uint32_t text_font;              /* zwei Seiten */

/* Beim Start: Karte merken, Groesse der Bereiche erfragen. Dafuer sind sie
 * kurz abgeschaltet; Text schreibt solange niemand */
void disp_probe(uint32_t loc)
{
    uint32_t f, cmd, v, id = pci_read(loc, PCI_ID);
    unsigned i;

    cmd = pci_read(loc, PCI_CMD) & 0xFFFF;
    if (card.vendor || (cmd & 3) != 3)  /* die erste, die an ist */
        return;
    card.vendor = (uint16_t)id;
    card.device = (uint16_t)(id >> 16);
    card.rev = (uint8_t)pci_read(loc, PCI_CLASS);
    card.option = pci_read(loc, 0x40);
    f = hal_irq_save();
    pci_write(loc, PCI_CMD, cmd & ~3UL);
    for (i = 0; i < 6; i++) {
        uint32_t base = pci_read(loc, PCI_BAR(i)), hi = 0, n = i;
        pci_write(loc, PCI_BAR(i), 0xFFFFFFFFUL);
        v = pci_read(loc, PCI_BAR(i));
        pci_write(loc, PCI_BAR(i), base);
        if (base & 1) {
            if (!own && base < 0x10000 && base & 0xFFF0) {
                own = (uint16_t)(base & 0xFFF0);
                card.bar[n].base = own; /* size bleibt 0 */
            }
            continue;
        }
        if (!(base & ~15UL))
            continue;
        if ((base & 6) == 4 && i < 5)   /* 64 Bit: ueber 4 GB ohne uns */
            hi = pci_read(loc, PCI_BAR(++i));
        if (hi)
            continue;
        card.bar[n].base = base & ~15UL;
        card.bar[n].size = 0 - (v & ~15UL);
    }
    dev_use("DISPLAY");
    pci_write(loc, PCI_CMD, cmd);
    hal_irq_restore(f);
}

/* 1 = es gibt eine Karte oder ein Bild der Firmware */
int disp_init(void)
{
    if (fb_boot.bits) {
        struct nk_image *m = &card.image;
        m->bar = NKDI_IMAGE;
        m->width = fb_boot.width;
        m->height = fb_boot.height;
        m->pitch = fb_boot.pitch;
        m->bits = fb_boot.bits;
        m->red = fb_boot.red;
        m->green = fb_boot.green;
        m->blue = fb_boot.blue;
        card.flags = NKDF_GRAPHICS | NKDF_FIRMWARE;
    }
    return disp_there = card.vendor || card.flags;
}

/* --- Eingaben ----------------------------------------------------------- */

static void put(struct disp *d, const struct nk_input *e)
{
    struct nk_input *l = &d->ring[(d->head + RING - 1) % RING];
    uint8_t n = (uint8_t)((d->head + 1) % RING);

    /* Mausschritte zusammenfassen, solange sie keiner geholt hat */
    if (d->head != d->tail && l->type == e->type && l->mods == e->mods &&
        (e->type == NKIN_MOVE || e->type == NKIN_AT) &&
        l->m.buttons == e->m.buttons) {
        if (e->type == NKIN_AT) {
            l->m.x = e->m.x;
            l->m.y = e->m.y;
        } else {
            l->m.x = (int16_t)(l->m.x + e->m.x);
            l->m.y = (int16_t)(l->m.y + e->m.y);
        }
        l->m.wheel = (int8_t)(l->m.wheel + e->m.wheel);
        return;
    }
    /* SHOW und HIDE muessen immer ankommen: fuer sie bleibt Platz */
    if (n == d->tail || (e->type > NKIN_HIDE &&
                         (d->tail + RING - n) % RING < 8))
        return;
    memcpy(&d->ring[d->head], e, sizeof *e);
    d->head = n;
    event_set(&d->ev);
}

void disp_input(const struct nk_input *e)       /* Interrupts aus */
{
    if (disp)
        put(disp, e);
}

static void late(struct timer *t)
{
    (void)t;
    cons_hidden();
}

void disp_show(int on)                  /* Interrupts aus */
{
    struct nk_input e;
    if (!disp)
        return;
    memset(&e, 0, sizeof e);
    e.type = on ? NKIN_SHOW : NKIN_HIDE;
    e.mods = (uint8_t)kbd_mods();
    put(disp, &e);
    if (on)
        timer_cancel(&disp->tmo);
    else
        timer_set(&disp->tmo, hal_clock() + hal_ms(1000));
}

int32_t disp_read(struct kobj *k, uint32_t buf, uint32_t len)
{
    struct disp *d = (struct disp *)k;
    uint32_t n = 0;
    while (n + sizeof(struct nk_input) <= len) {
        struct nk_input e;
        uint32_t f = hal_irq_save();
        int any = d->tail != d->head;
        if (any) {
            memcpy(&e, &d->ring[d->tail], sizeof e);
            d->tail = (uint8_t)((d->tail + 1) % RING);
        } else
            event_reset(&d->ev);
        hal_irq_restore(f);
        if (!any)
            break;
        if (copy_out(buf + n, &e, sizeof e))
            return NK_E_PTR;
        n += sizeof e;
    }
    return (int32_t)n;
}

/* --- Karte -------------------------------------------------------------- */

static void text_drop(void)
{
    page_free(text_font);
    page_free(text_font + PAGE_SIZE);
    kfree(text);
    text = 0;
}

/* Bild m im Bereich der Karte? Physische Adresse oder 0 */
static uint32_t where(const struct nk_image *m)
{
    uint32_t size;
    if (m->bar >= 6 || (m->bits != 16 && m->bits != 32) || !m->width ||
        m->width > 8192 || !m->height || m->height > 8192 ||
        m->pitch > 0x10000 || m->pitch < m->width * (m->bits / 8) ||
        m->pitch & 3 || m->off & 3)
        return 0;
    size = card.bar[m->bar].size;
    if (m->off > size || m->pitch * m->height > size - m->off)
        return 0;
    return card.bar[m->bar].base + m->off;
}

static int32_t set_mode(uint32_t user)
{
    struct nk_display *n;
    struct fbmode m;
    int32_t r;

    if (card.flags & NKDF_FIRMWARE)
        return NK_E_DENIED;
    n = kmalloc(sizeof *n);
    if (!n)
        return NK_E_NOMEM;
    r = copy_in(n, user, sizeof *n);
    m.phys = r ? 0 : where(&n->image);
    if (!r && !m.phys)
        r = NK_E_ARG;
    if (!r) {
        m.width = n->image.width;
        m.height = n->image.height;
        m.pitch = n->image.pitch;
        m.bits = n->image.bits;
        m.red = n->image.red & 31;
        m.green = n->image.green & 31;
        m.blue = n->image.blue & 31;
        cons_hold();
        if (card.flags & NKDF_GRAPHICS)
            fb_close();
        card.flags &= (uint8_t)~NKDF_GRAPHICS;
        if (fb_open(&m, hal_p2v(text_font), 32, text->font_h)) {
            memcpy(&card.image, &n->image, sizeof card.image);
            memcpy(card.keep, n->keep, sizeof card.keep);
            card.flags |= NKDF_GRAPHICS;
        } else
            r = NK_E_NOMEM;
        cons_release(card.flags & NKDF_GRAPHICS);
    }
    kfree(n);
    return r;
}

static int32_t set_text(struct disp *d)
{
    hal_ports(0, 0);
    if (card.flags & NKDF_FIRMWARE)
        return 0;
    cons_hold();
    hal_vga_restore(text, hal_p2v(text_font));
    if (card.flags & NKDF_GRAPHICS)
        fb_close();
    card.flags &= (uint8_t)~NKDF_GRAPHICS;
    text_drop();
    cons_release(0);
    if (d->con)
        cons_gfx(0);                    /* die Sitzung hat ihr Bild wieder */
    return 0;
}

int32_t disp_ctl(struct kobj *k, const uint32_t *a)
{
    struct disp *d = (struct disp *)k;
    uint32_t base, size, n;

    if (a[1] == NKDI_INFO)
        return copy_out(a[2], &card, sizeof card);
    if (a[1] == NKDI_HIDDEN) {
        uint32_t f = hal_irq_save();
        timer_cancel(&d->tmo);
        hal_irq_restore(f);
        cons_hidden();
        return 0;
    }
    if (a[1] == NKDI_MAP) {
        n = a[2] & 0xFF;
        if (a[2] & ~0x1FFUL || (n >= 6 && n != NKDI_IMAGE))
            return NK_E_ARG;
        if (n == NKDI_IMAGE) {
            if (!(card.flags & NKDF_FIRMWARE))
                return NK_E_ARG;
            base = fb_boot.phys;
            size = fb_boot.pitch * fb_boot.height;
        } else {
            base = card.bar[n].base;
            size = card.bar[n].size;
        }
        size = (size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        if ((base | a[3] | a[4]) & (PAGE_SIZE - 1) || !a[4] || a[3] > size ||
            a[4] > size - a[3])
            return NK_E_ARG;
        return vm_device(&current->proc->vm, base + a[3], a[4],
                         a[2] & NKDI_WC ? HP_WC : HP_DEV);
    }
    if (!d->con || (!text && !(card.flags & NKDF_FIRMWARE)))
        return NK_E_HANDLE;
    if (a[1] == NKDI_PORTS) {
        if (card.flags & NKDF_FIRMWARE)
            return NK_E_DENIED;
        return hal_ports(a[2] ? &current->proc->vm.as : 0, own) ? 0 : NK_E_NOMEM;
    }
    if (a[1] == NKDI_MODE)
        return set_mode(a[2]);
    if (a[1] == NKDI_TEXT)
        return set_text(d);
    return NK_E_ARG;
}

static int text_keep(void)
{
    if (text || card.flags & NKDF_FIRMWARE)
        return 1;
    text = kmalloc(sizeof *text);
    text_font = text ? page_alloc_run(2) : NOPAGE;
    if (text_font == NOPAGE) {
        kfree(text);
        text = 0;
        return 0;
    }
    cons_hold();
    hal_vga_save(text, hal_p2v(text_font));
    cons_release(0);
    return 1;
}

struct kobj *disp_open(int32_t *err)
{
    static uint8_t busy;
    struct process *p = current->proc;
    struct disp *d;

    *err = NK_E_NOTFOUND;
    if (!p->con)
        return 0;
    *err = NK_E_BUSY;
    if (__sync_lock_test_and_set(&busy, 1))
        return 0;
    if (disp)
        goto out;
    *err = NK_E_NOMEM;
    d = kmalloc(sizeof *d);
    if (!d || !text_keep()) {
        kfree(d);
        goto out;
    }
    memset(d, 0, sizeof *d);
    d->k.refs = 1;
    d->k.kind = KO_DISPLAY;
    d->k.wo = &d->ev;
    event_init(&d->ev, WO_MANUAL, 0);
    d->tmo.fn = late;
    d->con = p->con;
    kobj_get((struct kobj *)d->con);
    mouse_start();
    disp = d;
    *err = cons_gfx(d->con);
    if (!*err) {
        busy = 0;
        return &d->k;
    }
    disp_close(&d->k);
out:
    busy = 0;
    return 0;
}

void disp_close(struct kobj *k)
{
    struct disp *d = (struct disp *)k;
    uint32_t f;
    hal_ports(0, 0);
    cons_gfx(0);
    f = hal_irq_save();
    timer_cancel(&d->tmo);
    disp = 0;
    hal_irq_restore(f);
    /* Steht die Karte noch in der Grafik (Dienst abgestuerzt), schreibt fb.c
     * weiter dort; der naechste Dienst stellt sie zurueck */
    if (text && !(card.flags & NKDF_GRAPHICS))
        text_drop();
    kobj_put((struct kobj *)d->con);
    kfree(d);
}
