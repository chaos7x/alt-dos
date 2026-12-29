/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32.SYS - Beschleuniger und Sprite der Tseng ET4000/W32, W32i und W32p
 * fuer die Oberflaeche - AT-DOS 6.6 (286-tauglicher Code fuer den
 * Rueckport nach 5.x; braucht dort DH_PHYSMAP)
 *
 * CONFIG.SYS:  DEVICE=W32.SYS
 *
 * Wie MGA.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein, die
 * Oberflaeche ruft den Treiber ueber DosDevIOCtl mit denselben
 * Auftraegen (MGA_* in include/fapi_abi.h) zum Fuellen von Rechtecken,
 * Kopieren auf dem Bildschirm und fuer den Mauszeiger.
 *
 * Seit 6.9 zweiteilig (docs/DDI.md "Zweiteilige Grafiktreiber"): zeichnen
 * kann statt seiner das Modul W32.GDR in Ring 3 (DDI_MAP); die Register bei
 * B8000h bleiben dann gezeigt, bis die Sitzung nach hinten geht. Beide zeichnen
 * ueber drivers/w322d.h und den Kartenkern chip/w32.h; Register und
 * Eigenheiten der Einheit stehen dort. Der Mauszeiger bleibt hier.
 *
 *   Sprite ueber die IMA-Ports 217Ah/217Bh: E0h/E1h x, E2h Versatz x,
 *   E4h/E5h y, E6h Versatz y, E8h-EAh Adresse / 4, EFh Bit 2 = 128er
 *   Feld, F7h Bit 7 = an; ECh Bit 4-7 = Ausgabe des Chips. Daten 2 Bit
 *   je Punkt (Punkt 0 in Bit 0-1): 00 schwarz, 01 weiss, 10 durch-
 *   sichtig, 11 umkehren - also UND << 1 | XOR wie bei Windows.
 *   Zeiger nur in 256 Farben und nicht auf der ersten W32 (Rev. 0:
 *   anderes Feld bei grossem Versatz).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "w322d.h"

#define IMA_I   0x217A
#define IMA_D   0x217B

static unsigned mr;                     /* Seite BF000h (ACL ab F00h)     */
static unsigned ma;                     /* Seite B8000h (MMU-Fenster 0)   */
static unsigned rev;                    /* IMA ECh >> 4                   */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned char ready;
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static char line[100];
static char dname[32] = "Tseng";     /* DRV_INFO: Name der Karte */
static unsigned char iob[sizeof(struct mga_cursor)];

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;

/* ---- MMU ein- und ausblenden ------------------------------------------ */
static unsigned char oci, ogi;

/* -> 0 = MMU da; 1 = Karte nicht im passenden Modus */
static int mmu_on(void)
{
    oci = inp(0x3D4);
    ogi = inp(0x3CE);
    if (w32_on(&g.k.t))
        return 0;
    outp(0x3D4, oci);
    outp(0x3CE, ogi);
    return 1;
}
static void mmu_off(void)
{
    w32_off(&g.k.t);
    outp(0x3D4, oci);
    outp(0x3CE, ogi);
}

static int g2_late(struct g2d *d, uint16_t n)   /* Frist 1 s wie MGA.SYS  */
{
    static unsigned t0;
    (void)d;
    if (!n)
        t0 = ticks();
    return (unsigned)(ticks() - t0) > 100;
}
/* Einheit frei? -> 0, 1 = haengt */
static int idle(void)
{
    if (!g2_idle(&g))
        return 0;
    ready = 0;
    return 1;
}
/* das Modul zeichnet nicht mehr: seinen letzten Auftrag zu Ende bringen, die
   Register wieder ausblenden (dort liegt der Textspeicher) */
static unsigned char m36, m6;           /* w32_on vor DDI_MAP             */
static void ring3_off(void)
{
    if (!ring3 || !front || mmu_on())
        return;
    g.k.win = 1;
    g2_idle(&g);
    g.k.t.s36 = m36;
    g.k.t.s6 = m6;
    mmu_off();
}

/* ---- Sprite ------------------------------------------------------------ */
static unsigned char ima_rd(unsigned i)
{
    outp(IMA_I, (unsigned char)i);
    return inp(IMA_D);
}
static void ima_wr(unsigned i, unsigned v)
{
    outp(IMA_I, (unsigned char)i);
    outp(IMA_D, (unsigned char)v);
}

static void cur_off(void)
{
    unsigned char o = inp(IMA_I);
    ima_wr(0xF7, ima_rd(0xF7) & 0x7F);
    outp(IMA_I, o);
}

static void cur_pos(void)
{
    short x, y;
    unsigned xo = 0, yo = 0;
    unsigned char o;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx;
    y = c_y - c_hy;
    if (x < 0) {
        xo = x < -63 ? 63 : -x;
        x = 0;
    }
    if (y < 0) {
        yo = y < -63 ? 63 : -y;
        y = 0;
    }
    o = inp(IMA_I);
    ima_wr(0xE2, xo);
    ima_wr(0xE6, yo);
    ima_wr(0xE0, x & 0xFF);
    ima_wr(0xE1, (unsigned)x >> 8);
    ima_wr(0xE4, y & 0xFF);
    ima_wr(0xE5, (unsigned)y >> 8);
    ima_wr(0xF7, ima_rd(0xF7) | 0x80);
    outp(IMA_I, o);
}

/* Form in den Bildspeicher (letztes KB) und die Adresse in die IMA-
   Register; braucht die MMU (mmu_on) */
static void cur_load(void)
{
    unsigned char __far *v = MK_FP(ma, W32_CUR);
    unsigned r, b, i;
    unsigned long a = (g.k.t.top + W32_CUR) >> 2;
    unsigned char o;
    w32_win(&g.k.t);
    for (r = 0; r < 64; r++)
        for (b = 0; b < 16; b++) {      /* 4 Punkte je Byte               */
            unsigned char d = 0xAA;     /* durchsichtig                   */
            if (r < 32 && b < 8) {
                unsigned char an = c_and[r * 4 + (b >> 1)];
                unsigned char xo = c_xor[r * 4 + (b >> 1)];
                unsigned sh = (b & 1) ? 3 : 7;  /* Bit des ersten Punkts  */
                d = 0;
                for (i = 0; i < 4; i++, sh--)
                    d |= (unsigned char)((((an >> sh) & 1) << 1 | ((xo >> sh) & 1))
                                         << (i * 2));
            }
            v[r * 16 + b] = d;
        }
    o = inp(IMA_I);
    ima_wr(0xE8, (unsigned)a & 0xFF);
    ima_wr(0xE9, (unsigned)a >> 8);
    ima_wr(0xEA, (unsigned)(a >> 16) & 7);
    ima_wr(0xEF, ima_rd(0xEF) & ~4);    /* 64 x 64                        */
    outp(IMA_I, o);
}

static void cur_show(void)
{
    if (!c_ok || !front || !c_have || mmu_on())
        return;
    if (!idle())
        cur_load();
    mmu_off();
    cur_pos();
}

/* ---- Auftraege der Oberflaeche ---------------------------------------- */
static unsigned setup(void)
{
    struct mga_setup *s = (struct mga_setup *)iob;
    int bad;
    ring3_off();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.bad = 0;
    if (!w32_adopt(&g.k.t, s->w, s->h, s->pitch, (uint8_t)s->bpp, s->mem_kb))
        return DRV_ERR_CMD;
    if (mmu_on())
        return DRV_ERR_NOTREADY;
    bad = !w32_alive(&g.k.t);
    mmu_off();
    if (bad)
        return DRV_ERR_IO;
    g.k.w = s->w;
    g.k.h = s->h;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    c_ok = s->bpp == 8 && rev != 0;
    ready = 1;
    cur_show();
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet W32.GDR in Ring 3. Ist die Sitzung hinten, stimmt
   die Antwort bis auf regs = 0; DRV_ERR_CMD: hier geht es nie */
static unsigned map(void)
{
#ifdef CPU386
    struct ddi_map *m = (struct ddi_map *)iob;
    unsigned i, r = DRV_ERR_NOTREADY;
    if (!ready || !owner)
        return DRV_ERR_CMD;
    for (i = 0; i < sizeof(struct ddi_map); i++)
        iob[i] = 0;
    m->size = sizeof(struct ddi_map);
    m->dev = 0x3200;
    m->rev = rev;
    m->regs_max = 0xFFF;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 7; i++)
        m->module[i] = "W32.GDR"[i];
    if (devhlp(DH_GFXFG, 0, 0, 0) == owner) {
        ring3_off();
        ring3 = 0;
        if (!mmu_on()) {
            i = idle();
            if (!i) {
                m->regs = devhlp(DH_GFXMAP, 0, mr, 0);
                m->curs = devhlp(DH_GFXMAP, 0, ma, 1);
            }
            if (i || !m->regs || !m->curs) {
                mmu_off();
                if (!i)
                    return DRV_ERR_CMD;
            } else {                    /* Register bleiben gezeigt       */
                m36 = g.k.t.s36;
                m6 = g.k.t.s6;
                outp(0x3D4, oci);
                outp(0x3CE, ogi);
                front = 1;
                r = DRV_OK;
            }
        }
    }
    ring3 = 1;
    return r;
#else
    return DRV_ERR_CMD;
#endif
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;
    static const unsigned char err[3] = { DRV_OK, DRV_ERR_CMD, DRV_ERR_IO };

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger nur 256 Farben, ab W32i */
        ddi_info_put(q, 0x3200, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_LIST | DDIC_LINE | DDIC_ROP |
#ifdef CPU386
                     DDIC_MAP |
#endif
                     ((ready ? c_ok : rev != 0) ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0, "W32.SYS");
        return;
    case MGA_SETUP:
        q->status = n < sizeof(struct mga_setup) ? DRV_ERR_CMD : setup();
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
    case MGA_CURSOR: {
        struct mga_cursor *c = (struct mga_cursor *)iob;
        if (n < sizeof(struct mga_cursor) || !ready || !c_ok) {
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
    case MGA_CURPOS: {
        struct mga_curpos *c = (struct mga_curpos *)iob;
        if (n < sizeof(struct mga_curpos) || !c_ok) {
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
        if (q->fn < DDI_ROWS && n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (ring3 || !ready || !devhlp(DH_GFXFG, 0, 0, 0) || mmu_on()) {
            q->status = DRV_ERR_NOTREADY;   /* nicht zwei Zeichner; Sitzung */
            return;                     /* hinten, Textmodus              */
        }
        g.slots = 0;
        i = q->fn == DDI_ROWS ? g2_rows(&g, (struct ddi_rows __far *)u, q->len) :
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.t.bsh) :
            q->fn == DDI_FILL ? g2_fill(&g, (struct ddi_fill __far *)iob) :
                                g2_copy(&g, (struct ddi_copy __far *)iob);
        mmu_off();
        if (i == G2_IO)
            ready = 0;
        q->status = err[i];
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int rom_tseng(unsigned sel)
{
    const unsigned char __far *r = MK_FP(sel, 0);
    unsigned i;
    for (i = 0; i < 0x0FF0; i++)
        if (r[i] == 'T' && r[i + 1] == 's' && r[i + 2] == 'e' &&
            r[i + 3] == 'n' && r[i + 4] == 'g')
            return 1;
    return 0;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned rs;
    unsigned char o, v;
    const char *nm;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    /* erst lesen: Name im Video-BIOS (alle W32-BIOS haben "Tseng" in
       den ersten Bytes, 86Box-ROMs bei 76h) */
    rs = devhlp(DH_PHYSMAP, 0x000C, 0x1000, 0x0000);
    if (!rs || !rom_tseng(rs)) {
        dputs("  W32.SYS: keine Tseng-Karte gefunden\n");
        return;
    }
    /* IMA-Port: nur die W32-Reihe hat ihn; Index muss sich lesen lassen */
    outp(0x3BF, 0x03);                  /* Tseng-Schluessel               */
    outp(0x3D8, 0xA0);
    o = inp(IMA_I);
    outp(IMA_I, 0xEC);
    v = inp(IMA_I);
    if (v != 0xEC) {
        outp(IMA_I, o);
        dputs("  W32.SYS: ET4000 ohne W32 (kein Beschleuniger)\n");
        return;
    }
    rev = inp(IMA_D) >> 4;
    w32_id(&g.k.t, (uint8_t)rev);
    outp(IMA_I, o);
    mr = devhlp(DH_PHYSMAP, 0x000B, 0x1000, 0xF000);
    ma = devhlp(DH_PHYSMAP, 0x000B, 0x1000, 0x8000);
    if (!mr || !ma) {
        dputs("  W32.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    g.k.t.acl = MK_FP(mr, W32_ACL);
    g.k.t.win = MK_FP(ma, 0);
    nm = rev == 0 ? "ET4000/W32" :
         rev == 1 || rev == 3 || rev == 11 ? "ET4000/W32i" :
         rev == 2 || (rev >= 5 && rev <= 7) ? "ET4000/W32p" : "ET4000/W32-Reihe";
    scat(scat(dname, "Tseng "), nm);
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (Rev. ");
    p = hex(p, rev, 1);
    p = scat(p, "), Beschleuniger f\x81r die Oberfl\x84" "che\n");
    dputs(line);
    devhlp(DH_GFXREG, 0, 1, 0);         /* DRV_GFX bei jedem Wechsel      */
    r->units = 0;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISPLAY, DRVB_OTHER, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     dname, 0x3C0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
        ring3_off();                    /* selbst ein                     */
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        if (ring3 && front && !mmu_on()) {      /* Register wieder zeigen */
            outp(0x3D4, oci);
            outp(0x3CE, ogi);
        }
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        ring3_off();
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
        ring3_off();
        devhlp(DH_GFXMAP, 0, 0, 0);
        if (front && c_ok)
            cur_off();
        devhlp(DH_GFXREG, 0, 0, 0);
        ready = 0;
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
