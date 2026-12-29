/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S3VIRGE.SYS - 2D-Einheit und Mauszeiger der S3 Trio3D/2X und der
 * ViRGE-Karten fuer die Oberflaeche - AT-DOS 6.7, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=S3VIRGE.SYS
 *
 * Wie MGA.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein, die
 * Oberflaeche ruft den Treiber ueber die Grafik-DDI (docs/DDI.md) zum
 * Fuellen von Rechtecken, zum Kopieren auf dem Bildschirm (Rollen,
 * Fenster verschieben) und fuer den Mauszeiger. Jede Operation stellt die
 * Einheit vollstaendig ein. Gewartet wird am Ende nur, solange der
 * Aufrufer nicht DDI_SYNC benutzt (ab Grafik-DDI 1.2): dann laeuft die
 * Einheit neben der CPU her.
 *
 * Seit 6.9 zweiteilig (docs/DDI.md "Zweiteilige Grafiktreiber"): zeichnen
 * kann statt seiner das Modul S3V.GDR in Ring 3 (DDI_MAP). Beide zeichnen
 * ueber drivers/s3v2d.h und den Kartenkern chip/s3v.h, den auch die 7.x
 * benutzt; Register und Eigenheiten der Einheit stehen dort. Der Mauszeiger
 * bleibt hier, seine CRT-Register stellt auch der Kernel um.
 *
 * Nachgelesen im X.Org-Treiber xf86-video-s3virge (MIT; s3v_accel.c vor dem
 * Wegfall von XAA, s3v_hwcurs.c, s3v_driver.c) und in der Nachbildung von
 * 86Box (vid_s3_virge.c, nur gelesen); eigene Umsetzung. PCI-BAR 0 = Bild-
 * speicher, Register 16 MB dahinter ("neues MMIO", CR53 Bit 3).
 *
 * Zeiger 64 x 64 ueber die CRT-Register (CR45-4F, CR55), Bild im letzten
 * KB des Bildspeichers: je 2 Byte UND, 2 Byte XOR, Art "Windows" (UND 1
 * und XOR 1 kehrt um).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "s3v2d.h"

unsigned iflags(void);                  /* Flags merken, Interrupts aus   */
#pragma aux iflags = "pushf" "pop ax" "cli" __value [__ax];
void ifset(unsigned f);
#pragma aux ifset = "push ax" "popf" __parm [__ax];

static unsigned mm;                     /* Selektor der Register          */
static unsigned im;                     /* ... der Bilddaten              */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned dev, rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher                   */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static char line[100];
static char dname[32] = "S3";        /* DRV_INFO: Name der Karte */
static unsigned char iob[sizeof(struct ddi_cursor)];   /* Programm (Kopie) */

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;
static unsigned cvr;                    /* Seite mit dem Zeigerbild       */
static unsigned long cvr_ph;            /* deren Adresse                  */
static unsigned c_kb;                   /* Stelle des Bildes in KB        */

/* ---- CRT-Register ------------------------------------------------------- */
static unsigned crt;                    /* 3D4h oder 3B4h                 */
static unsigned char oix, o38, o39;
static unsigned ofl;

static unsigned char cr_rd(unsigned i)
{
    outp(crt, (unsigned char)i);
    return inp(crt + 1);
}
static void cr_wr(unsigned i, unsigned v)
{
    outp(crt, (unsigned char)i);
    outp(crt + 1, (unsigned char)v);
}
/* Erweiterungen frei; Interrupts aus bis cr_leave (der Kernel stellt CRT-
   Register auch aus Interrupts) */
static void cr_enter(void)
{
    ofl = iflags();
    crt = (inp(0x3CC) & 1) ? 0x3D4 : 0x3B4;
    oix = inp(crt);
    o38 = cr_rd(0x38);
    o39 = cr_rd(0x39);
    cr_wr(0x38, 0x48);
    cr_wr(0x39, 0xA5);
}
static void cr_leave(void)
{
    cr_wr(0x39, o39);
    cr_wr(0x38, o38);
    outp(crt, oix);
    ifset(ofl);
}

/* ---- Einheit ------------------------------------------------------------ */
static int g2_late(struct g2d *d, uint16_t n)   /* Frist 1 s wie MGA.SYS  */
{
    static unsigned t0;
    (void)d;
    if (!n)
        t0 = ticks();
    return (unsigned)(ticks() - t0) > 100;
}
/* frei? -> 0, 1 = haengt (dann aus) */
static int idle(void)
{
    if (!g2_idle(&g))
        return 0;
    ready = 0;
    return 1;
}

/* Grafikmodus des BIOS mit erweiterter Speicheraufteilung? Schaltet dabei
   Register (CR53 Bit 3) und Einheit (CR66 Bit 0) ein, falls das BIOS es
   nicht getan hat. -> 0 = bereit */
static int enter(void)
{
    unsigned char v, r;
    cr_enter();
    v = cr_rd(0x3A) & 0x10;             /* 256 Farben und mehr            */
    if (v) {
        r = cr_rd(0x53);
        if (!(r & 0x08))
            cr_wr(0x53, r | 0x08);
        r = cr_rd(0x66);
        if (!(r & 0x01) && dev != 0x883D)
            cr_wr(0x66, r | 0x01);
    }
    cr_leave();
    if (!v || hm_rd32(g.k.v.regs, S3_SUBSYS) == 0xFFFFFFFFUL)
        return 1;
    return g.pend ? 0 : idle();
}

/* ---- Zeiger ------------------------------------------------------------- */
static void cur_off(void)
{
    if (!mm)
        return;
    cr_enter();
    cr_wr(0x45, cr_rd(0x45) & ~1);
    cr_leave();
}

static void cur_pos(void)
{
    short x, y;
    unsigned xo = 0, yo = 0;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx;
    y = c_y - c_hy;
    if (x < 0) {                        /* Rand: erste Spalten weglassen, */
        xo = x < -62 ? 62 : -x & 0x3E;  /* nur gerade Werte (wie X.Org)   */
        x = 0;
    }
    if (y < 0) {
        yo = y < -62 ? 62 : -y & 0x3E;
        y = 0;
    }
    cr_enter();
    cr_wr(0x46, (unsigned)x >> 8);
    cr_wr(0x47, x & 0xFF);
    cr_wr(0x49, y & 0xFF);
    cr_wr(0x4E, xo);
    cr_wr(0x4F, yo);
    cr_wr(0x48, (unsigned)y >> 8);      /* uebernimmt die Stelle          */
    cr_wr(0x45, cr_rd(0x45) | 1);
    cr_leave();
}

/* Bild (oben links 32 x 32, der Rest durchsichtig), Farben, Stelle */
static void cur_load(void)
{
    unsigned char __far *v = MK_FP(cvr, ((c_kb & 3) << 10));
    unsigned r, b, i;
    unsigned char o58;
    cr_enter();
    /* aeltere BIOS (ViRGE, DX, VX) stellen den Modus mit dem Fenster bei
       A0000h ein, der lineare Bildspeicher ist dann aus: fuer das Bild
       kurz einschalten (4 MB), Interrupts sind aus */
    o58 = cr_rd(0x58);
    if (!(o58 & 0x10))
        cr_wr(0x58, (o58 & ~0x07) | 0x13);
    for (r = 0; r < 64; r++)
        for (b = 0; b < 8; b++) {
            i = r * 4 + b;
            v[r * 16 + (b & 6) * 2 + (b & 1)] = r < 32 && b < 4 ? c_and[i] : 0xFF;
            v[r * 16 + (b & 6) * 2 + (b & 1) + 2] = r < 32 && b < 4 ? c_xor[i] : 0;
        }
    if (!(o58 & 0x10))
        cr_wr(0x58, o58);
    cr_wr(0x4C, c_kb >> 8);
    cr_wr(0x4D, c_kb & 0xFF);
    cr_wr(0x55, cr_rd(0x55) & ~0x10);   /* Art "Windows", nicht X11       */
    cr_rd(0x45);                        /* Farbzeiger auf Anfang          */
    for (i = 0; i < 4; i++)
        cr_wr(0x4A, 0xFF);              /* weiss                          */
    cr_rd(0x45);
    for (i = 0; i < 4; i++)
        cr_wr(0x4B, 0x00);              /* schwarz                        */
    cr_leave();
}

/* Zeiger herstellen, wenn die Oberflaeche vorn steht */
static void cur_show(void)
{
    if (!c_ok || !front || !c_have || enter())
        return;
    cur_load();
    cur_pos();
}

/* ---- Auftraege ----------------------------------------------------------- */
static unsigned setup(void)
{
    struct ddi_setup *s = (struct ddi_setup *)iob;
    unsigned kb;
    unsigned long need;
    if (g.pend || ring3)
        idle();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.nowait = 0;
    g.bad = 0;
    if (!s3v_adopt(&g.k.v, s->w, s->h, s->pitch, (uint8_t)s->bpp))
        return DRV_ERR_CMD;
    g.k.w = s->w;
    g.k.h = s->h;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    need = hw_mul16(s->pitch, s->h) + 1024;
    kb = s->mem_kb > 4096 ? 4096 : s->mem_kb;   /* CR4C/4D: 12 Bit        */
    if (kb >= 64 && need <= ((unsigned long)kb << 10)) {
        c_kb = kb - 1;
        need = (fb_ph + ((unsigned long)c_kb << 10)) & ~0xFFFUL;
        if (!cvr) {                     /* einmal einblenden (Plaetze sind
                                           knapp)                         */
            cvr_ph = need;
            cvr = devhlp(DH_PHYSMAP, (unsigned)(cvr_ph >> 16), 0x1000,
                         (unsigned)cvr_ph);
        }
        c_ok = cvr && cvr_ph == need;
    }
    ready = 1;
    cur_show();
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet S3V.GDR in Ring 3 ueber dieselben Register, die
   Einheit ist dann frei. Ist die Sitzung hinten, stimmt die Antwort bis auf
   regs = 0; DRV_ERR_CMD: hier geht es nie */
static unsigned map(void)
{
    struct ddi_map *m = (struct ddi_map *)iob;
    unsigned i, r = DRV_ERR_NOTREADY;
    if (!ready || !owner || !im)
        return DRV_ERR_CMD;
    for (i = 0; i < sizeof(struct ddi_map); i++)
        iob[i] = 0;
    m->size = sizeof(struct ddi_map);
    m->dev = dev;
    m->rev = rev;
    m->regs_max = S3V_WIN - 1;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 7; i++)
        m->module[i] = "S3V.GDR"[i];
    if (devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter() && !idle()) {
        m->regs = devhlp(DH_GFXMAP, 0, mm, 0);
        m->curs = devhlp(DH_GFXMAP, 0, im, 1);
        if (!m->regs || !m->curs)
            return DRV_ERR_CMD;
        r = DRV_OK;
    }
    ring3 = 1;
    return r;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;
    static const unsigned char err[3] = { DRV_OK, DRV_ERR_CMD, DRV_ERR_IO };

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger: vor SETUP "vielleicht" */
        ddi_info_put(q, dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_SYNC |
                     (im && (!ready || g.k.w << (g.k.v.deep & 1) <= 2048) ? DDIC_LIST | DDIC_LINE | DDIC_ROP | DDIC_MAP : 0) |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x5333, "S3VIRGE.SYS");
        return;
    case DDI_SETUP:
        q->status = n < sizeof(struct ddi_setup) ? DRV_ERR_CMD : setup();
        return;
    case DDI_MAP:
        if (n < sizeof(struct ddi_map)) {
            q->status = DRV_ERR_CMD;
            return;
        }
        q->status = map();
        if (q->status != DRV_ERR_CMD)
            for (i = 0; i < sizeof(struct ddi_map); i++)
                u[i] = iob[i];
        return;
    case DDI_SYNC:
        g.nowait = 1;
        q->status = g.pend && idle() ? DRV_ERR_IO : DRV_OK;
        return;
    case DDI_CURSOR: {
        struct ddi_cursor *c = (struct ddi_cursor *)iob;
        if (n < sizeof(struct ddi_cursor) || !ready || !c_ok) {
            q->status = DRV_ERR_CMD;
            return;
        }
        c_hx = c->hx;
        c_hy = c->hy;
        for (i = 0; i < 128; i++) {
            c_and[i] = c->andm[i];
            c_xor[i] = c->xorm[i];
        }
        c_have = 1;
        if (devhlp(DH_GFXFG, 0, 0, 0) == owner && owner)
            cur_show();
        q->status = DRV_OK;
        return;
    }
    case DDI_CURPOS: {
        struct ddi_curpos *c = (struct ddi_curpos *)iob;
        if (n < sizeof(struct ddi_curpos) || !c_ok) {
            q->status = DRV_ERR_CMD;
            return;
        }
        c_x = c->x;
        c_y = c->y;
        if (front && owner && devhlp(DH_GFXFG, 0, 0, 0) == owner)
            cur_pos();
        q->status = DRV_OK;
        return;
    }
    case DDI_FILL:
    case DDI_COPY:
    case DDI_ROWS:
    case DDI_LIST:
        if (ring3) {                    /* nicht zwei Zeichner            */
            q->status = DRV_ERR_NOTREADY;
            return;
        }
        if (q->fn < DDI_ROWS && n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0) || enter()) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        g.st = 0;                       /* Zustand jedes Mal ganz         */
        g.slots = 0;
        i = q->fn == DDI_ROWS ? g2_rows(&g, (struct ddi_rows __far *)u, q->len) :
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.v.deep == 1 ? 2 : g.k.v.deep ? 0 : 1) :
            q->fn == DDI_FILL ? g2_fill(&g, (struct ddi_fill __far *)iob) :
                                g2_copy(&g, (struct ddi_copy __far *)iob);
        if (i == G2_IO)
            ready = 0;
        q->status = err[i];
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Trio3D (86C365/366, 8904h) fehlt mit Absicht: X.Org meldet dort Fehler
   beim Fuellen, und 86Box bildet sie nicht nach */
static const unsigned ids[5] = { 0x8A13, 0x8A01, 0x8A10, 0x5631, 0x883D };
static const char *const names[5] = {
    "Trio3D/2X", "ViRGE/DX", "ViRGE/GX2", "ViRGE", "ViRGE/VX"
};

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i;
    unsigned long v, ph;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; i < 5; i++)
        if ((loc = pci_find(0x5333, ids[i], 0)) != 0xFFFF)
            break;
    g_loc = loc;
    if (loc == 0xFFFF) {
        dputs("  S3VIRGE.SYS: keine S3 Trio3D/2X oder ViRGE gefunden\n");
        return;
    }
    dev = ids[i];
    rev = (unsigned)pci_rd(loc, 0x08) & 0xFF;
    v = pci_rd(loc, 0x10);
    fb_ph = v & ~0x1FFFFFFUL;           /* 64 bzw. 32 MB ausgerichtet     */
    if ((v & 1) || !fb_ph) {
        dputs("  S3VIRGE.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    ph = fb_ph + S3V_BASE + S3V_REGOFF;
    v = pci_rd(loc, 0x04);
    /* Speicher an, eigene Buszugriffe aus: die Register sind mit DDI_MAP auch
       in Ring 3, darueber darf keiner an fremden Speicher kommen */
    if ((v & 6) != 2)
        pci_wr(loc, 0x04, ((unsigned)v & ~4u) | 2, 2);
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), S3V_WIN, (unsigned)ph);
    if (!mm) {
        dputs("  S3VIRGE.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    im = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, 0);   /* Bilddaten */
    s3v_id(&g.k.v, dev);
    g.k.v.regs = MK_FP(mm, S3V_REGOFF);
    g.k.im = MK_FP(im, 0);
    scat(scat(dname, "S3 "), names[i]);
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    p = scat(p, "), Register bei ");
    p = hex(p, fb_ph + 0x1000000UL, 8);
    scat(p, "h, 2D-Einheit\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    r->units = 0;                       /* kein Blockgeraet              */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISPLAY, DRVB_PCI, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     dname, 0, 0, 0xFF, g_loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
        if (g.pend || ring3)            /* selbst ein                     */
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (g.pend || ring3)            /* gleich kommt ein anderer Modus; */
            g2_idle(&g);                /* Ring 3: wer weiss, was laeuft  */
        if (r->unit && r->count == owner && owner) {
            front = 1;
            cur_show();
        } else {
            if (front && c_ok)
                cur_off();
            front = 0;
        }
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        if (g.pend || ring3)
            idle();
        if (front && c_ok)
            cur_off();
        devhlp(DH_GFXMAP, 0, 0, 0);
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
