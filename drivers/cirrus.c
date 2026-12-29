/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CIRRUS.SYS - BitBLT und Mauszeiger der Cirrus Logic GD5426 bis GD5480
 * fuer die Oberflaeche - AT-DOS 6.6 (286-tauglicher Code fuer den
 * Rueckport nach 5.x; nur Ports und das Fenster bei A0000h)
 *
 * CONFIG.SYS:  DEVICE=CIRRUS.SYS
 *
 * Wie MGA.SYS und W32.SYS: den Bildmodus stellt das VESA-BIOS der Karte
 * ein, die Oberflaeche ruft den Treiber ueber DosDevIOCtl mit denselben
 * Auftraegen (MGA_* in include/fapi_abi.h) zum Fuellen von Rechtecken,
 * Kopieren auf dem Bildschirm und fuer den Mauszeiger.
 *
 * Seit 6.9 zweiteilig (docs/DDI.md "Zweiteilige Grafiktreiber"): ab dem
 * GD5429 zeichnet das Modul CL.GDR in Ring 3 (DDI_MAP) ueber die Register im
 * Speicher bei B8000h, die SR17h Bit 2 zeigt. Beide zeichnen ueber
 * drivers/cl2d.h und den Kartenkern chip/cl.h, den auch die 7.x benutzt; der
 * Mauszeiger bleibt hier.
 *
 * Register nach der 86Box-Nachbildung (vid_cl54xx.c, nur gelesen) und
 * VGADOC; eigene Umsetzung, alles ueber die Grafikregister (3CEh):
 *   GR20h/21h Breite - 1 (Byte), GR22h/23h Zeilen - 1, GR24h/25h und
 *   GR26h/27h Zeilenabstand von Ziel und Quelle, GR28h-2Ah Ziel-,
 *   GR2Ch-2Eh Quelladresse, GR2Fh Maske (0), GR30h Art (Bit 0
 *   rueckwaerts, Bit 4/5 Byte je Punkt, Bit 6 Muster, Bit 7 Farbe
 *   aufweiten), GR32h ROP (0Dh = Quelle), GR33h erweitert (ab GD5436),
 *   GR31h Bit 1 startet, Bit 0 = beschaeftigt, Bit 2 setzt zurueck.
 *   Vordergrundfarbe in GR01h/GR11h/GR13h/GR15h (Byte 0-3).
 *   Fuellen: Muster mit aufgeweiteter Farbe aus 8 Byte FFh im
 *   unsichtbaren Bildspeicher; Kopieren: normaler BLT, rueckwaerts
 *   (letztes Byte der letzten Zeile), wenn das Ziel hinter der Quelle
 *   liegt.
 *   DDI_LIST (6.7): einfarbige Bitmaps mit GR30h Bit 7 + Bit 2 (Bits
 *   kommen von der CPU ueber das Fenster, je Zeile ganze Byte, links =
 *   Bit 7, am Ende auf 4 Byte aufgefuellt; Bit 3 = nur gesetzte), farbige
 *   mit Bit 2 allein (je Zeile auf 4 Byte aufgefuellt). Hintergrund in
 *   GR00h/GR10h/GR12h/GR14h; XOR = ROP 59h.
 *   Zeiger 32 x 32 ueber die Sequencer-Register: SR10h/SR11h x/y (die
 *   unteren 3 Bit im Index, Bit 5-7), SR12h Bit 0 an, Bit 1 erweiterte
 *   Palette (Farbe 0 und 15 des Zeigers ueber 3C8h/3C9h), SR13h Platz
 *   in den letzten 16 KB (je 256 Byte: Ebene 0 = XOR, ab 80h Ebene 1 =
 *   NICHT UND, Bit 7 = linker Punkt): 00 durchsichtig, 01 Farbe 0
 *   (schwarz), 10 umkehren, 11 Farbe 15 (weiss). Keine Versatzregister:
 *   am linken/oberen Rand wird die Form verschoben neu geladen.
 *   Erweiterungen frei mit SR06h = 12h; Kennung CR27h Bit 2-7.
 *   Bildspeicher schreibt der Treiber ueber das Fenster bei A0000h
 *   (GR09h, Schritte zu 16 KB mit GR0Bh Bit 5) und stellt danach alles
 *   zurueck - mit linearem Bildspeicher (SR07h Bit 4-7) lehnt er ab.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "cl2d.h"

static unsigned mw;                     /* 16 KB bei A0000h               */
static unsigned mm;                     /* Register bei B8000h (ab GD5429) */
static unsigned id;                     /* CR27h & FCh                    */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static unsigned long vtop;              /* Ende des Bildspeichers (Byte)  */
static unsigned char ready;
static char line[100];
static char dname[32] = "Cirrus Logic"; /* DRV_INFO: Name der Karte */
static unsigned char iob[sizeof(struct mga_cursor)];

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned c_sx = 0xFFFF, c_sy;    /* geladene Verschiebung          */
static unsigned char c_have, c_ok, owner, front;

/* die letzten 16 KB: Muster vorn, Zeiger im letzten Platz (3Fh) */
#define RES      0x4000UL
#define PAT_OFF  0x0000
#define CUR_OFF  0x3F00

#define ID_5434 0xA8
#define ID_5436 0xAC

static unsigned char gr_rd(unsigned i)
{
    outp(0x3CE, (unsigned char)i);
    return inp(0x3CF);
}
static void gr_wr(unsigned i, unsigned v)
{
    outp(0x3CE, (unsigned char)i);
    outp(0x3CF, (unsigned char)v);
}
static unsigned char sr_rd(unsigned i)
{
    outp(0x3C4, (unsigned char)i);
    return inp(0x3C5);
}
static void sr_wr(unsigned i, unsigned v)
{
    outp(0x3C4, (unsigned char)i);
    outp(0x3C5, (unsigned char)v);
}
/* ---- Zustand sichern ---------------------------------------------------- */
static unsigned char ogi, osi, og0, og1;

/* -> 0 = Grafikmodus mit Fenster bei A0000h; Indizes gesichert */
static int enter(void)
{
    unsigned char g6;
    ogi = inp(0x3CE);
    osi = inp(0x3C4);
    if (sr_rd(0x06) != 0x12)
        sr_wr(0x06, 0x12);              /* Erweiterungen frei             */
    g6 = gr_rd(0x06);
    if (!(g6 & 1) || (g6 & 0x08) || (sr_rd(0x07) & 0xF0) || !(sr_rd(0x07) & 1)) {
        outp(0x3C4, osi);               /* Text, linear oder kein SVGA    */
        outp(0x3CE, ogi);
        return 1;
    }
    og0 = gr_rd(0x00);
    og1 = gr_rd(0x01);
    return 0;
}

static void leave(void)
{
    gr_wr(0x00, og0);                   /* Setzen/Ruecksetzen der VGA     */
    gr_wr(0x01, og1);
    outp(0x3C4, osi);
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
/* Einheit frei? -> 0, 1 = haengt (dann zurueckgesetzt) */
static int idle(void)
{
    if (!g2_idle(&g))
        return 0;
    ready = 0;
    return 1;
}
/* das Modul laeuft nicht mehr: was es angefangen hat, zu Ende bringen, die
   Register bei B8000h wieder ausblenden (dort liegt der Textspeicher) */
static void mm_off(void)
{
    unsigned char o, oi;
    if (!ring3)
        return;
    o = inp(0x3C4);
    oi = inp(0x3CE);
    if (sr_rd(0x06) != 0x12)
        sr_wr(0x06, 0x12);
    g2_idle(&g);                        /* wer weiss, was laeuft          */
    cl_mmio(&g.k.c, 0);
    gr_wr(0x00, 0);                     /* Farben des Moduls              */
    gr_wr(0x01, 0);
    outp(0x3CE, oi);
    outp(0x3C4, o);
}

/* letzte 16 KB in das Fenster bei A0000h, fn ausfuehren, zurueck; mit
   CLI, weil der Kernel GR09h auch aus Interrupts stellt (hwbank) */
static void with_win(void (*fn)(unsigned char __far *))
{
    unsigned char o9, ob;
    cli();
    ob = gr_rd(0x0B);
    o9 = gr_rd(0x09);
    gr_wr(0x0B, (ob & ~0x01) | 0x20);   /* ein Fenster, 16-KB-Schritte    */
    gr_wr(0x09, (unsigned)((vtop - RES) >> 14));
    fn(MK_FP(mw, 0));
    gr_wr(0x09, o9);
    gr_wr(0x0B, ob);
    sti();
}

static void put_pat(unsigned char __far *v)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        v[PAT_OFF + i] = 0xFF;
}

/* ---- Zeiger ------------------------------------------------------------ */
static void cur_off(void)
{
    unsigned char o = inp(0x3C4);
    sr_wr(0x12, sr_rd(0x12) & ~0x03);
    outp(0x3C4, o);
}

/* Form um (c_sx, c_sy) nach links/oben verschoben */
static void put_cur(unsigned char __far *v)
{
    unsigned r, b;
    v += CUR_OFF;
    for (r = 0; r < 32; r++)
        for (b = 0; b < 4; b++) {
            unsigned sr = r + c_sy, k = b * 8 + c_sx;   /* erster Punkt   */
            unsigned char x = 0, a = 0xFF;
            if (sr < 32 && k < 32) {
                unsigned i = sr * 4 + (k >> 3), s = k & 7;
                x = c_xor[i] << s;
                a = c_and[i] << s;
                if (s && (k >> 3) < 3) {
                    x |= c_xor[i + 1] >> (8 - s);
                    a |= c_and[i + 1] >> (8 - s);
                } else if (s)
                    a |= 0xFF >> (8 - s);       /* rechts durchsichtig    */
            }
            v[r * 4 + b] = x;
            v[0x80 + r * 4 + b] = (unsigned char)~a;
        }
}

/* Lage setzen; am Rand Form verschoben laden (braucht enter()) */
static void cur_pos(void)
{
    short x, y;
    unsigned sx = 0, sy = 0;
    unsigned char o;
    if (c_x == -32768 || !c_have) {
        cur_off();
        return;
    }
    x = c_x - c_hx;
    y = c_y - c_hy;
    if (x < 0) {
        sx = x < -31 ? 31 : -x;
        x = 0;
    }
    if (y < 0) {
        sy = y < -31 ? 31 : -y;
        y = 0;
    }
    if (sx != c_sx || sy != c_sy) {
        c_sx = sx;
        c_sy = sy;
        with_win(put_cur);
    }
    o = inp(0x3C4);
    outp(0x3C4, (unsigned char)(0x10 | ((x & 7) << 5)));
    outp(0x3C5, (unsigned char)((unsigned)x >> 3));
    outp(0x3C4, (unsigned char)(0x11 | ((y & 7) << 5)));
    outp(0x3C5, (unsigned char)((unsigned)y >> 3));
    sr_wr(0x13, 0x3F);
    sr_wr(0x12, (sr_rd(0x12) & ~0x06) | 0x01);  /* 32 x 32, an          */
    outp(0x3C4, o);
}

/* Farben 0/15 der erweiterten Palette: schwarz, weiss */
static void cur_pal(void)
{
    unsigned char s12 = sr_rd(0x12);
    unsigned i;
    cli();
    sr_wr(0x12, s12 | 0x02);
    outp(0x3C8, 0x00);
    for (i = 0; i < 3; i++)
        outp(0x3C9, 0x00);
    outp(0x3C8, 0x0F);
    for (i = 0; i < 3; i++)
        outp(0x3C9, 0x3F);
    sr_wr(0x12, s12 & ~0x02);
    sti();
}

static void cur_show(void)
{
    if (!c_ok || !front || !c_have || enter())
        return;
    if (!idle()) {
        cur_pal();
        c_sx = 0xFFFF;                  /* Form neu (Box kann sie ueber-  */
        cur_pos();                      /* schrieben haben)               */
    }
    leave();
}

/* eingebauter Bildspeicher nach SR0Fh (wie Linux cirrusfb): Bit 3/4
   Busbreite 512 KB / 1 MB / 2 MB, Bit 7 (vor GD5436) zweite Bank. Der
   Zeiger liegt fest in den letzten 16 KB des echten Speichers - meldet
   die Oberflaeche weniger (5.x-Chipweg ohne VESA: 512 KB), gilt dieser
   Wert. Nach enter() rufen (SR06h) */
static unsigned long cl_mem(void)
{
    unsigned char f = sr_rd(0x0F);
    unsigned long m = (f & 0x18) == 0x08 ? 0x80000UL :
                      (f & 0x18) == 0x18 ? 0x200000UL : 0x100000UL;
    if (id < ID_5436 && (f & 0x80))
        m <<= 1;
    return m;
}

/* ---- Auftraege der Oberflaeche ---------------------------------------- */
static unsigned setup(void)
{
    struct mga_setup *s = (struct mga_setup *)iob;
    unsigned long need, need2;
    if (front)
        mm_off();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.bad = 0;
    if (!cl_adopt(&g.k.c, s->w, s->h, s->pitch, (uint8_t)s->bpp) || s->mem_kb < 512 ||
        s->mem_kb > (id >= ID_5434 ? 4096 : 2048) || (s->mem_kb & 15))
        return DRV_ERR_CMD;
    need = hw_mul16(s->pitch, s->h);
    vtop = (unsigned long)s->mem_kb << 10;
    if (enter())
        return DRV_ERR_NOTREADY;
    need2 = cl_mem();
    if (need2 > vtop && need2 <= (id >= ID_5434 ? 0x400000UL : 0x200000UL))
        vtop = need2;
    if (need + RES > vtop) {
        leave();
        return DRV_ERR_CMD;             /* kein Platz fuer Muster/Zeiger  */
    }
    if (idle()) {
        leave();
        return DRV_ERR_IO;
    }
    leave();
    g.k.w = s->w;
    g.k.h = s->h;
    g.k.pat = vtop - RES + PAT_OFF;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    c_ok = 1;
    c_sx = 0xFFFF;
    ready = 1;
    cur_show();
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet CL.GDR in Ring 3. Ist die Sitzung hinten, stimmt
   die Antwort bis auf regs = 0; DRV_ERR_CMD: hier geht es nie */
static unsigned map(void)
{
    struct ddi_map *m = (struct ddi_map *)iob;
    unsigned i, r = DRV_ERR_NOTREADY;
    if (!ready || !owner || !mm)
        return DRV_ERR_CMD;
    for (i = 0; i < sizeof(struct ddi_map); i++)
        iob[i] = 0;
    m->size = sizeof(struct ddi_map);
    m->dev = 0x5400;
    m->rev = id;
    m->regs_max = CL_MMWIN - 1;
    m->curs_at = g.k.pat;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 6; i++)
        m->module[i] = "CL.GDR"[i];
    if (devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter()) {
        i = idle();
        if (!i) {
            with_win(put_pat);
            cl_mmio(&g.k.c, 1);
        }
        leave();
        if (!i) {
            m->regs = devhlp(DH_GFXMAP, 0, mm, 0);
            m->curs = devhlp(DH_GFXMAP, 0, mw, 1);
            if (!m->regs || !m->curs) {
                ring3 = 1;
                mm_off();
                ring3 = 0;
                return DRV_ERR_CMD;
            }
            r = DRV_OK;
        }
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
    case DDI_INFO:                      /* 32 Bit erst ab GD5434         */
        ddi_info_put(q, 0x5400, id, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_CURSOR |
                     DDIC_LIST | DDIC_LINE | DDIC_ROP | (mm ? DDIC_MAP : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | (id >= ID_5434 ? DDIB_32 : 0),
                     0, "CIRRUS.SYS");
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
        if (front && owner && devhlp(DH_GFXFG, 0, 0, 0) == owner && !enter()) {
            cur_pos();
            leave();
        }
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
        if (ring3 || !ready || !devhlp(DH_GFXFG, 0, 0, 0) || enter()) {
            q->status = DRV_ERR_NOTREADY;   /* nicht zwei Zeichner; Sitzung */
            return;                     /* hinten, Textmodus              */
        }
        if (q->fn == DDI_FILL || q->fn == DDI_LIST)
            with_win(put_pat);
        g.slots = 0;
        i = q->fn == DDI_ROWS ? g2_rows(&g, (struct ddi_rows __far *)u, q->len) :
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.c.bsh) :
            q->fn == DDI_FILL ? g2_fill(&g, (struct ddi_fill __far *)iob) :
                                g2_copy(&g, (struct ddi_copy __far *)iob);
        leave();
        if (i == G2_IO)
            ready = 0;
        q->status = err[i];
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned crt = (inp(0x3CC) & 1) ? 0x3D4 : 0x3B4;
    unsigned char o, oc, s6, v;
    const char *nm;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    /* erst lesen: SR06h liest bei Cirrus 0Fh (gesperrt) oder 12h (frei),
       sonst steht dort nichts - nur dann 12h schreiben und zuruecklesen */
    o = inp(0x3C4);
    s6 = sr_rd(0x06);
    if (s6 == 0x0F) {
        outp(0x3C5, 0x12);
        v = inp(0x3C5);
    } else
        v = s6;
    if (v != 0x12) {
        outp(0x3C4, o);
        dputs("  CIRRUS.SYS: keine Cirrus-Karte gefunden\n");
        return;
    }
    oc = inp(crt);
    outp(crt, 0x27);
    id = inp(crt + 1) & 0xFC;
    outp(crt, oc);
    outp(0x3C4, o);
    if (!cl_crid(&g.k.c, (uint8_t)id)) {
        dputs("  CIRRUS.SYS: Cirrus-Karte ohne BitBLT\n");
        return;
    }
    mw = devhlp(DH_PHYSMAP, 0x000A, 0x4000, 0x0000);
    if (!mw) {
        dputs("  CIRRUS.SYS: kein Platz zum Einblenden des Fensters\n");
        return;
    }
    g.k.im = MK_FP(mw, 0);
#ifdef CPU386
    if (g.k.c.kind != CL_5426)
        mm = devhlp(DH_PHYSMAP, 0x000B, CL_MMWIN, 0x8000);
#endif
    nm = id == 0x90 ? "GD5426" : id == 0x98 ? "GD5428" :
         id == 0x9C ? "GD5429" : id == 0xA0 ? "GD5430/40" :
         id == 0xA4 || id == ID_5434 ? "GD5434" : id == ID_5436 ? "GD5436" :
         id == 0xB8 ? "GD5446" : id == 0xBC ? "GD5480" : "GD54xx";
    scat(scat(dname, "Cirrus Logic "), nm);
    p = scat(scat(line, "  "), dname);
    p = scat(p, " (ID ");
    p = hex(p, id, 2);
    p = scat(p, "), BitBLT f\x81r die Oberfl\x84" "che\n");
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
        if (ring3 && front)             /* selbst ein                     */
            idle();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:
        if (ring3 && front && !enter()) {
            with_win(put_pat);
            cl_mmio(&g.k.c, 1);
            leave();
        }
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (front)
            mm_off();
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
        if (front)
            mm_off();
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
