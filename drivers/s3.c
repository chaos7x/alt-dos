/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * S3.SYS - 2D-Einheit, linearer Bildspeicher und Mauszeiger der S3-Karten vor
 * und neben der ViRGE: 86C801/805, 928, Vision864/868/964/968, Trio32/64,
 * Trio64V+ und Trio64V2 - AT-DOS 6.9, braucht einen 386
 *
 * CONFIG.SYS:  DEVICE=S3.SYS
 *
 * Wie S3VIRGE.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein, die
 * Oberflaeche ruft den Treiber ueber die Grafik-DDI (docs/DDI.md). Gezeichnet
 * wird ueber drivers/s32d.h und den Kartenkern chip/s3t.h, den auch die 7.x
 * benutzt. Karten, die ihre Register im Speicher zeigen (Vision868/968,
 * Trio64V+, Trio64V2 am PCI-Bus), bedient das Modul S3.GDR in Ring 3
 * (DDI_MAP); alle anderen haben nur Ports, da zeichnet dieser Treiber.
 *
 * Die BIOS dieser Karten sind VBE 1.2 und kennen nur das Fenster bei A0000h.
 * Am PCI-Bus schaltet der Treiber deshalb nach jedem Moduswechsel den linearen
 * Bildspeicher ein (DH_GFXLIN, CR58h Bit 4) und vor dem naechsten wieder aus:
 * mit ihm liegt bei A0000h nichts mehr, das BIOS braucht es aber.
 *
 * Mauszeiger im Chip (CR45h-CR4Fh, CR55h) bis auf 964/968 - dort sitzt er im
 * RAMDAC der Karte - und 801/805/928 mit mehr als 256 Farben; ohne ihn zeichnet
 * die Oberflaeche den Zeiger. Bild wie bei der ViRGE im letzten KB.
 *
 * Nachgelesen im X.Org-Treiber xf86-video-s3 (MIT; s3_accel.c, s3_driver.c,
 * s3_cursor.c) und in der Nachbildung von 86Box (vid_s3.c, nur gelesen);
 * eigene Umsetzung.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung in gfx2d.h     */
#include "gfxddi.h"
#include "drvinfo.h"
#include "s32d.h"

unsigned iflags(void);                  /* Flags merken, Interrupts aus   */
#pragma aux iflags = "pushf" "pop ax" "cli" __value [__ax];
void ifset(unsigned f);
#pragma aux ifset = "push ax" "popf" __parm [__ax];

static unsigned mm;                     /* Selektor der Register, 0 = Ports */
static unsigned im;                     /* ... der Bilddaten              */
static struct g2d g;                    /* Karte und 2D-Einheit           */
static unsigned rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher, 0 = kein PCI     */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char ring3;             /* das Modul zeichnet (DDI_MAP)   */
static unsigned char lin, o58;          /* linear geschaltet; CR58 davor  */
static char line[100];
static char dname[32] = "S3";           /* DRV_INFO: Name der Karte      */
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

/* 2D-Einheit wach: Ports frei (CR40 Bit 0), erweiterte Betriebsart, einmal
   zuruecksetzen. Nur bei einem neuen Modus */
static void wake(void)
{
    cr_enter();
    cr_wr(0x40, cr_rd(0x40) | 0x01);
    cr_leave();
    s3t_wr(T_ADVFUNC, g.k.w == 1024 ? 0x0007 : 0x0003);
    s3a_reset();
    g.pend = 0;
}

/* Grafikmodus des BIOS mit erweiterter Speicheraufteilung? Breite und
   Farbtiefe der Einheit (CR50) gehoeren zum Modus, Register im Speicher zeigt
   CR53 Bit 3. -> 0 = bereit */
static int enter(void)
{
    unsigned char v, r;
    cr_enter();
    v = cr_rd(0x3A) & 0x10;             /* 256 Farben und mehr            */
    if (v) {
        r = cr_rd(0x40);
        if (!(r & 0x01))
            cr_wr(0x40, r | 0x01);
        r = cr_rd(0x50);
        if ((r & 0xF1) != g.k.a.cr50)
            cr_wr(0x50, (r & 0x0E) | g.k.a.cr50);
        r = cr_rd(0x53);
        if (mm && (r & 0x18) != 0x08)
            cr_wr(0x53, (r & ~0x10) | 0x08);
    }
    cr_leave();
    if (!v || s3a_stat(&g.k.a) == 0xFFFF)
        return 1;
    return g.pend ? 0 : idle();
}

/* linearer Bildspeicher an (4 MB) bzw. aus. Braucht cr_enter */
static void lin_set(void)
{
    cr_wr(0x59, (unsigned)(fb_ph >> 24));
    cr_wr(0x5A, (unsigned)(fb_ph >> 16) & 0xFF);
    cr_wr(0x58, (cr_rd(0x58) & ~0x07) | 0x13);
}
static void lin_on(void)
{
    cr_enter();
    if (!lin)
        o58 = cr_rd(0x58);
    lin_set();
    cr_leave();
    lin = 1;
}
/* gleich kommt das BIOS: alles, was es nicht erwartet, zurueck */
static void lin_off(void)
{
    if (!lin)
        return;
    lin = 0;
    cr_enter();
    cr_wr(0x58, o58);
    cr_leave();
}

/* ---- Zeiger ------------------------------------------------------------- */
static void cur_off(void)
{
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
    if (g.k.a.cap & S3A_CURX2 && g.k.a.bsh == 2)
        x <<= 1;                        /* 864/868: x zaehlt halbe Punkte */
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
    unsigned char a = 0, c = 0;
    cr_enter();
    if (fb_ph) {                        /* steht der Modus mit dem Fenster, */
        a = cr_rd(0x58);                /* kurz linear; Interrupts sind aus */
        if (!(a & 0x10))
            lin_set();
    } else if (g.k.a.cap & S3A_BANK6A) {    /* sonst durch das Fenster    */
        a = cr_rd(0x6A);
        cr_wr(0x6A, c_kb >> 6);
    } else {
        a = cr_rd(0x35);
        c = cr_rd(0x51);
        cr_wr(0x35, (a & 0xF0) | (c_kb >> 6 & 15));
        cr_wr(0x51, (c & ~0x0C) | (c_kb >> 8 & 0x0C));
    }
    for (r = 0; r < 64; r++)
        for (b = 0; b < 8; b++) {
            i = r * 4 + b;
            v[r * 16 + (b & 6) * 2 + (b & 1)] = r < 32 && b < 4 ? c_and[i] : 0xFF;
            v[r * 16 + (b & 6) * 2 + (b & 1) + 2] = r < 32 && b < 4 ? c_xor[i] : 0;
        }
    if (fb_ph) {
        if (!(a & 0x10))
            cr_wr(0x58, a);
    } else if (g.k.a.cap & S3A_BANK6A)
        cr_wr(0x6A, a);
    else {
        cr_wr(0x35, a);
        cr_wr(0x51, c);
    }
    cr_wr(0x4C, c_kb >> 8);
    cr_wr(0x4D, c_kb & 0xFF);
    cr_wr(0x55, cr_rd(0x55) & ~0x10);   /* Art "Windows", nicht X11       */
    if (!g.k.a.bsh) {                   /* vor dem Trio: Farbnummern      */
        cr_wr(0x0E, 0xFF);
        cr_wr(0x0F, 0x00);
    }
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
    if (front && (g.pend || ring3))
        idle();
    ring3 = 0;
    ready = 0;
    c_ok = 0;
    g.nowait = 0;
    g.bad = 0;
    if (!s3a_adopt(&g.k.a, s->w, s->h, s->pitch, (uint8_t)s->bpp))
        return DRV_ERR_CMD;
    g.k.w = s->w;
    g.k.h = s->h;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    need = hw_mul16(s->pitch, s->h) + 1024;
    kb = s->mem_kb > 4096 ? 4096 : s->mem_kb;   /* CR4C/4D: 12 Bit        */
    if (g.k.a.cap & S3A_CUR && !(g.k.a.cap & S3A_CUR8 && g.k.a.bsh) &&
        kb >= 64 && need <= ((unsigned long)kb << 10)) {
        c_kb = kb - 1;
        need = fb_ph ? (fb_ph + ((unsigned long)c_kb << 10)) & ~0xFFFUL :
                       0xA0000UL + ((c_kb & 0x3C) << 10);
        if (!cvr) {                     /* einmal einblenden (Plaetze sind
                                           knapp)                         */
            cvr_ph = need;
            cvr = devhlp(DH_PHYSMAP, (unsigned)(cvr_ph >> 16), 0x1000,
                         (unsigned)cvr_ph);
        }
        c_ok = cvr && cvr_ph == need;
    }
    ready = 1;
    if (front) {
        wake();
        cur_show();
    }
    return DRV_OK;
}

/* DDI_MAP: ab jetzt zeichnet S3.GDR in Ring 3 ueber dieselben Register, die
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
    m->dev = g.k.a.dev;
    m->rev = rev;
    m->regs_max = S3A_WIN - 1;
    m->curs_ok = 2;                     /* Zeiger bleibt hier             */
    for (i = 0; i < 6; i++)
        m->module[i] = "S3.GDR"[i];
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
        ddi_info_put(q, g.k.a.dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_SYNC |
                     DDIC_LIST | DDIC_LINE | DDIC_ROP | (im ? DDIC_MAP : 0) |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x5333, "S3.SYS");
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
            q->fn == DDI_LIST ? g2_list(&g, u, q->len, g.k.a.bsh) :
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
static const unsigned ids[13] = {
    0x8811, 0x8810, 0x8812, 0x8814, 0x8901, 0x8880, 0x88C0, 0x88C1, 0x88D0,
    0x88D1, 0x88F0, 0x88F1, 0x88B0
};
static const struct { unsigned dev; const char *n; } names[10] = {
    { 0x8805, "86C801/805" }, { 0x88B0, "86C928" }, { 0x88C0, "Vision864" },
    { 0x88D0, "Vision964" }, { 0x8880, "Vision868" }, { 0x88F0, "Vision968" },
    { 0x8810, "Trio32" }, { 0x8811, "Trio64" }, { 0x8814, "Trio64V+" },
    { 0x8901, "Trio64V2" }
};

/* ISA und VL-Bus: "S3 " im Video-BIOS, erst dann werden Register beschrieben */
static int init_rom(void)
{
    unsigned s = devhlp(DH_PHYSMAP, 0x000C, 0x8000, 0x0000), i;
    unsigned char __far *p = MK_FP(s, 0);
    int ok = 0;
    if (!s)
        return 0;
    if (p[0] == 0x55 && p[1] == 0xAA)
        for (i = 2; i < 0x7FF0 && !ok; i++)
            ok = p[i] == 'S' && p[i + 1] == '3' && p[i + 2] == ' ';
    devhlp(DH_PHYSFREE, s, 0, 0);
    return ok;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i;
    unsigned long v, ph;
    unsigned char a, b, c, e;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; i < 13; i++)
        if ((loc = pci_find(0x5333, ids[i], 0)) != 0xFFFF)
            break;
    g_loc = loc;
    if (loc == 0xFFFF && !init_rom()) {
        dputs("  S3.SYS: keine S3-Karte (801 bis Trio64V2) gefunden\n");
        return;
    }
    if (loc != 0xFFFF)
        rev = (unsigned)pci_rd(loc, 0x08) & 0xFF;
    cr_enter();
    a = cr_rd(0x30);
    b = cr_rd(0x2D);
    c = cr_rd(0x2E);
    e = cr_rd(0x2F);
    cr_leave();
    if (!s3a_id(&g.k.a, a, b, c, e | (unsigned char)rev)) {
        p = scat(line, "  S3.SYS: S3-Karte mit unbekanntem Chip (");
        p = hex(p, a, 2);
        scat(p, "h)\n");
        dputs(line);
        return;
    }
    if (loc != 0xFFFF) {
        v = pci_rd(loc, 0x10);
        if (!(v & 1))
            fb_ph = v & ~0x7FFFFFUL;    /* 8 MB ausgerichtet              */
    }
    if (fb_ph) {
        v = pci_rd(loc, 0x04);
        /* wie S3VIRGE.SYS: keine eigenen Buszugriffe der Karte           */
        if ((v & 6) != 2)
            pci_wr(loc, 0x04, ((unsigned)v & ~4u) | 2, 2);
        if (g.k.a.cap & S3A_MM) {
            ph = fb_ph + S3A_BASE + S3A_REGOFF;
            mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), S3A_WIN, (unsigned)ph);
            if (mm)                     /* sonst eben ueber die Ports     */
                im = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, 0);
            if (mm && !im) {
                devhlp(DH_PHYSFREE, mm, 0, 0);
                mm = 0;
            }
        }
        devhlp(DH_GFXLIN, (unsigned)(fb_ph >> 16), 4096, (unsigned)fb_ph);
    }
    if (mm) {
        g.k.a.mm = MK_FP(mm, S3A_REGOFF);
        g.k.im = MK_FP(im, 0);
    }
    g.k.ports = 1;
    p = scat(dname, "S3 ");
    for (i = 0; i < 10; i++)
        if (names[i].dev == g.k.a.dev)
            p = scat(p, names[i].n);
    p = scat(scat(line, "  "), dname);
    if (fb_ph) {
        p = scat(p, " (PCI ");
        p = hex(p, loc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (loc >> 3) & 31, 2);
        p = scat(p, "), Bildspeicher bei ");
        p = hex(p, fb_ph, 8);
        p = scat(p, "h");
    }
    scat(p, ", 2D-Einheit\n");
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
        drv_info_put(r, DRVC_DISPLAY, fb_ph ? DRVB_PCI : DRVB_OTHER,
                     DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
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
        if (front && (g.pend || ring3)) /* selbst ein                     */
            idle();
    case DRV_RESUME:
        if (lin)                        /* CR58h kann verloren sein       */
            lin_on();
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (front && (g.pend || ring3)) /* gleich kommt ein anderer Modus; */
            g2_idle(&g);                /* Ring 3: wer weiss, was laeuft  */
        if (r->unit) {
            if ((unsigned)r->lba & 0x4000 && fb_ph)
                lin_on();
        } else if (front && c_ok)
            cur_off();
        front = r->unit && r->count == owner && owner;
        if (front && ready) {
            wake();
            cur_show();
        }
        if (!r->unit && (unsigned)r->lba == 3)
            lin_off();
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        if (fb_ph && devhlp(DH_GFXLIN, 0, 0, 0)) {
            r->status = DRV_ERR_NOTREADY;   /* eine Sitzung zeichnet in   */
            break;                      /* den linearen Bildspeicher      */
        }
        if (front && (g.pend || ring3))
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
