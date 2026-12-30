/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MACH64.SYS - 2D-Einheit und Mauszeiger der ATI-Mach64-Familie fuer die
 * Oberflaeche - AT-DOS 6.7, braucht einen 386 und PCI oder AGP
 *
 * CONFIG.SYS:  DEVICE=MACH64.SYS
 *
 * Mach64 GX/CX, CT/ET, VT/VT-B/VT3/VT4, 3D Rage, Rage II/II+/IIC, Rage
 * LT/LT Pro, Rage Pro, Rage XL/XC, Rage Mobility. Die ISA- und VLB-Karten
 * des GX nicht: dort liegt kein PCI-Fenster fuer die Register.
 *
 * Wie S3VIRGE.SYS: den Bildmodus stellt das VESA-BIOS der Karte ein, die
 * Oberflaeche ruft den Treiber ueber die Grafik-DDI (docs/DDI.md). Jeder
 * Aufruf stellt die Einheit vollstaendig ein; mit DDI_SYNC laeuft sie
 * neben der CPU her.
 *
 * Register nach dem X.Org-Treiber xf86-video-mach64 (MIT, Copyright Marc
 * Aurele La France; atiregs.h, atimach64.c, atimach64accel.c,
 * atimach64cursor.c, atimach64io.c, atichip.c) und der Nachbildung in
 * 86Box (vid_ati_mach64.c, vid_ati_mach64_accel.c, nur gelesen); eigene
 * Umsetzung:
 *   PCI-BAR 0 = Bildspeicher, Register in den letzten 1 KB der ersten
 *   8 MB (GX/CX mit 4-MB-Fenster: der ersten 4 MB). Die Einheit kennt 8,
 *   15, 16 und 32 Bit je Punkt direkt und beschneidet selbst.
 *   Jeder Registerwert ab 100h braucht einen Platz in der Warteschlange
 *   (16), auch die Bilddaten an 200h-23Fh.
 *
 * Zeiger 64 x 64 zu 2 Bit je Punkt (0 = Farbe 0, 1 = Farbe 1, 2 =
 * durchsichtig, 3 = umgekehrt), Bild kurz vor dem Ende des Bildspeichers.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#define DDI_ROWS_OWN                    /* eigene Fassung, s. rows()     */
#include "gfxddi.h"
#include "drvinfo.h"

unsigned long mrd(void __far *p);
#pragma aux mrd = "push ecx" "mov ecx,es:[bx]" "mov ax,cx" "shr ecx,16" \
    "mov dx,cx" "pop ecx" \
    __parm [__es __bx] __value [__dx __ax] __modify __exact [__ax __dx];
void mwr(void __far *p, unsigned lo, unsigned hi);
#pragma aux mwr = "push ecx" "mov cx,dx" "shl ecx,16" "mov cx,ax" \
    "mov es:[bx],ecx" "pop ecx" \
    __parm [__es __bx] [__ax] [__dx] __modify __exact [];
unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] \
    __modify __exact [__ax __dx];

/* eingeblendet ist die 4-KB-Seite mit den Registern in ihrem letzten KB */
#define R(n)            (0xC00U + (n))
#define CRTC_GEN        R(0x01C)
#define MEM_BUF         R(0x02C)        /* ab VT-B: Lesepuffer            */
#define CUR_CLR0        R(0x060)
#define CUR_CLR1        R(0x064)
#define CUR_OFFSET      R(0x068)
#define CUR_POSN        R(0x06C)
#define CUR_OFF         R(0x070)
#define GEN_TEST        R(0x0D0)
#define CHIP_ID         R(0x0E0)
#define DST_OFF_PITCH   R(0x100)
#define DST_Y_X         R(0x10C)
#define DST_HW          R(0x118)        /* Breite << 16 | Hoehe, startet  */
#define DST_CNTL        R(0x130)
#define SRC_OFF_PITCH   R(0x180)
#define SRC_Y_X         R(0x18C)
#define SRC_HW1         R(0x198)
#define SRC_CNTL        R(0x1B4)
#define SCALE_3D        R(0x1FC)        /* nur 3D Rage                    */
#define HOST_DATA       R(0x200)
#define HOST_CNTL       R(0x240)
#define PAT_CNTL        R(0x288)
#define SC_LR           R(0x2A8)        /* rechts << 16 | links, je einschl. */
#define SC_TB           R(0x2B4)
#define DP_BKGD         R(0x2C0)
#define DP_FRGD         R(0x2C4)
#define DP_WMASK        R(0x2C8)
#define DP_WIDTH        R(0x2D0)
#define DP_MIX          R(0x2D4)
#define DP_SRC          R(0x2D8)
#define CLR_CMP         R(0x308)
#define FIFO_STAT       R(0x310)        /* 1 Bit je belegtem Platz        */
#define GUI_STAT        R(0x338)        /* Bit 0 arbeitet, ab VT-B Bit
                                           16-25 freie Plaetze            */

#define EXT_DISP        0x01000000UL    /* CRTC_GEN: Bild ohne VGA-Teil   */
#define GUI_EN          0x0100          /* GEN_TEST: Einheit an           */
#define CUR_EN          0x80
#define RB_FLUSH        0x00800000UL

/* DP_SRC: Mono-Quelle << 16 | Vordergrund << 8 | Hintergrund */
#define S_FILL          0x00000100UL
#define S_BLIT          0x00000300UL
#define S_HOST          0x00000200UL
#define S_MONO          0x00020100UL
/* DP_MIX: Vordergrund << 16 | Hintergrund (3 Ziel, 5 XOR, 7 Quelle) */
#define M_COPY          0x00070003UL
#define M_XOR           0x00050003UL
#define M_BOTH          0x00070007UL
/* DST_CNTL */
#define D_XP            1
#define D_YP            2

static unsigned mm;                     /* Selektor der Register          */
static unsigned dev, rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher                   */
static unsigned scr_w, scr_h;
static unsigned char bsh;               /* Byte je Punkt: 1 << bsh        */
static unsigned char pw;                /* Farbtiefe in den Registern     */
static unsigned long offp;              /* Zeilenabstand fuer *_OFF_PITCH */
static unsigned char vtb;               /* VT-B, Rage II und neuer        */
static unsigned char gt;                /* 3D Rage: Skalierer aus         */
static unsigned char ready;             /* DDI_SETUP angenommen           */
static unsigned char nowait;            /* Aufrufer wartet mit DDI_SYNC   */
static unsigned char pend;              /* Auftraege laufen vielleicht noch */
static char line[100];
static unsigned char iob[sizeof(struct ddi_cursor)];   /* Programm (Kopie) */

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;
static unsigned cvr;                    /* Seite mit dem Zeigerbild       */
static unsigned long cvr_ph;            /* deren Adresse                  */
static unsigned c_kb;                   /* Stelle des Bildes in KB        */

#define W(r, v) do { unsigned long v_ = (v); \
    mwr(MK_FP(mm, (r)), (unsigned)v_, (unsigned)(v_ >> 16)); } while (0)
#define RD(r)   mrd(MK_FP(mm, (r)))
#define XY(x, y) (((unsigned long)(unsigned)(x) << 16) | (unsigned)(y))

/* ---- Einheit ------------------------------------------------------------ */
static unsigned slots;                  /* sicher freie Plaetze           */

/* freie Plaetze neu lesen (hoechstens 16 zaehlen) */
static void poll(void)
{
    unsigned v, n;
    if (vtb) {
        v = (unsigned)(RD(GUI_STAT) >> 16) & 0x3FF;
        slots = v > 16 ? 16 : v;
        return;
    }
    v = (unsigned)RD(FIFO_STAT);
    for (n = 16; v; v &= v - 1)
        n--;
    slots = n;
}
/* n Plaetze abwarten (n <= 16); der Zustand wird nur gelesen, wenn die
   zuletzt gesehenen verbraucht sind. Haengt die Einheit (0,2 s), ist sie
   aus */
static void room(unsigned n)
{
    unsigned t, t0;
    for (t = 0; slots < n && t < 4000; t++)
        poll();
    if (slots < n && ready) {
        t0 = ticks();
        while (slots < n) {
            poll();
            if ((unsigned)(ticks() - t0) > 20) {
                ready = 0;
                return;
            }
        }
    }
    slots -= slots < n ? slots : n;
}

/* fertig? */
static int busy(void)
{
    poll();
    return slots < 16 || ((unsigned)RD(GUI_STAT) & 1);
}
/* -> 0, 1 = haengt (dann aus). Ab VT-B liest die CPU sonst veraltete
   Punkte aus dem Lesepuffer (X.Org) */
static int idle(void)
{
    unsigned n, t0;
    pend = 0;
    for (n = 0; n < 4000 && busy(); n++)
        ;
    if (n == 4000) {
        t0 = ticks();
        while (busy())
            if ((unsigned)(ticks() - t0) > 20) {
                ready = 0;
                return 1;
            }
    }
    if (vtb)
        W(MEM_BUF, RD(MEM_BUF) | RB_FLUSH);
    return 0;
}
static unsigned done(void)
{
    if (nowait && ready) {
        pend = 1;
        return DRV_OK;
    }
    return idle() ? DRV_ERR_IO : DRV_OK;
}

/* Modus der Oberflaeche an? Dann den Zustand herstellen, der fuer alle
   Auftraege gleich ist. -> 0 = bereit */
static int enter(void)
{
    unsigned long v = RD(CRTC_GEN);
    slots = 0;
    if (v == 0xFFFFFFFFUL || !(v & EXT_DISP) || (((unsigned)v >> 8) & 7) != pw)
        return 1;
    v = RD(GEN_TEST);
    if (!((unsigned)v & GUI_EN))
        W(GEN_TEST, v | GUI_EN);
    if (!pend && idle())
        return 1;
    room(12);
    W(DST_OFF_PITCH, offp);
    W(SRC_OFF_PITCH, offp);
    W(SRC_CNTL, 0);
    W(HOST_CNTL, 0);
    W(PAT_CNTL, 0);
    W(SC_LR, XY(scr_w - 1, 0));
    W(SC_TB, XY(scr_h - 1, 0));
    W(DP_WMASK, 0xFFFFFFFFUL);
    W(CLR_CMP, 0);
    W(DST_CNTL, D_XP | D_YP);
    if (gt)
        W(SCALE_3D, 0);
    return 0;
}

/* Quelle, Verknuepfung, Breite der Bilddaten (0 = 1 Bit je Punkt) */
static void state(unsigned long src, unsigned long mix, unsigned host)
{
    room(3);
    W(DP_WIDTH, XY(host, pw << 8 | pw));
    W(DP_SRC, src);
    W(DP_MIX, mix);
}

static void rect(unsigned x, unsigned y, unsigned w, unsigned h,
                 unsigned long c, unsigned long mix)
{
#ifdef M64_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    state(S_FILL, mix, 0);
    room(3);
    W(DP_FRGD, c);
    W(DST_Y_X, XY(x, y));
    W(DST_HW, XY(w, h));
}

static unsigned fill(void)
{
    struct ddi_fill *f = (struct ddi_fill *)iob;
    if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
        f->w > scr_w - f->x || f->h > scr_h - f->y)
        return DRV_ERR_CMD;
    rect(f->x, f->y, f->w, f->h, f->c, M_COPY);
    return done();
}

/* ---- DDI_LIST ----------------------------------------------------------- */
void dout(const void __far *s, void __far *d, unsigned n);
#pragma aux dout = "push ds" "mov ds,dx" 0xF3 0x66 0xA5 "pop ds" \
    __parm [__dx __si] [__es __di] [__cx] __modify __exact [__si __di __cx];

/* h Zeilen zu dw Doppelworten ab x, y; w = Punkte, die eine Zeile der
   Bilddaten fuellt (der Rest faellt durch den Beschnitt l..r-1 weg) */
static void img(unsigned x, unsigned y, unsigned w, unsigned h,
                unsigned l, unsigned r, const unsigned char __far *s, unsigned dw)
{
    unsigned n, m, step = vtb ? 16 : 8;
    room(3);
    W(SC_LR, XY(r - 1, l));
    W(DST_Y_X, XY(x, y));
    W(DST_HW, XY(w, h));
    for (n = mul16(dw, h); n && ready; n -= m) {
        m = n > step ? step : n;
        room(m);
        dout(s, MK_FP(mm, HOST_DATA), m);
        s += m << 2;
    }
    room(1);
    W(SC_LR, XY(scr_w - 1, 0));
}

static void list(struct drv_ioc __far *q)
{
    const unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len, r, o = 0, dw;
    unsigned long l;
    q->status = DRV_ERR_CMD;
    while (o < n && ready) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill __far *f = (const struct ddi_lfill __far *)(u + o);
            if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
                f->w > scr_w - f->x || f->h > scr_h - f->y)
                break;
            rect(f->x, f->y, f->w, f->h, f->c, f->fl ? M_XOR : M_COPY);
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono __far *m = (const struct ddi_lmono __far *)(u + o);
            o += sizeof(struct ddi_lmono);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx0 < m->x || m->cy0 < m->y ||
                m->cx1 > m->x + m->w || m->cy1 > m->y + m->h)
                break;
            dw = (m->w + 31) >> 5;
            l = mul16(dw << 2, m->h);
            if (l > n - o)
                break;
            state(S_MONO, m->fl & 1 ? M_COPY : M_BOTH, 0);
            room(2);
            W(DP_FRGD, m->fg);
            W(DP_BKGD, m->bg);
            img(m->x, m->cy0, dw << 5, m->cy1 - m->cy0, m->cx0, m->cx1,
                u + o + ((m->cy0 - m->y) * dw << 2), dw);
            o += (unsigned)l;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor __far *m = (const struct ddi_lcolor __far *)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y)
                break;
            dw = ((m->w << bsh) + 3) >> 2;
            l = mul16(dw << 2, m->h);
            if (l > n - o)
                break;
            state(S_HOST, M_COPY, pw);
            img(m->x, m->y, (dw << 2) >> bsh, m->h, m->x, m->x + m->w, u + o, dw);
            o += (unsigned)l;
        } else
            break;
    }
    r = done();                         /* auch nach einer falschen An-   */
    if (o >= n)                         /* gabe mitten in der Liste: was  */
        q->status = r;                  /* davor steht, laeuft noch       */
}

/* ein Bereich, Ecke je nach Richtung schon eingerechnet. Ab VT-B beginnt
   die Einheit eine Kopie manchmal, bevor die vorige ganz im Speicher
   steht: danach warten (X.Org) */
static void blt(unsigned sx, unsigned sy, unsigned dx, unsigned dy, unsigned w, unsigned h)
{
    room(4);
    W(SRC_Y_X, XY(sx, sy));
    W(SRC_HW1, XY(w, h));
    W(DST_Y_X, XY(dx, dy));
    W(DST_HW, XY(w, h));
    if (vtb)
        idle();
}

static unsigned copy(void)
{
    struct ddi_copy *k = (struct ddi_copy *)iob;
    unsigned w = k->w, h = k->h, sx = k->sx, dx = k->dx, sy = k->sy, dy = k->dy;
    int up, back;
    if (!w || !h || sx >= scr_w || dx >= scr_w || sy >= scr_h || dy >= scr_h ||
        w > scr_w - sx || w > scr_w - dx || h > scr_h - sy || h > scr_h - dy)
        return DRV_ERR_CMD;
    up = sy < dy;                       /* nach unten: von unten          */
    back = sy == dy && sx < dx;         /* nach rechts in der Zeile       */
    state(S_BLIT, M_COPY, 0);
    room(1);
    W(DST_CNTL, (back ? 0 : D_XP) | (up ? 0 : D_YP));
    if (up) {
        sy += h - 1;
        dy += h - 1;
    }
    if (back) {
        sx += w - 1;
        dx += w - 1;
    }
    blt(sx, sy, dx, dy, w, h);
    return done();
}

/* DDI_ROWS: je Zeile ein Auftrag, die Einheit arbeitet der Reihe nach */
static void rows(struct drv_ioc __far *q)
{
    const struct ddi_rows __far *r = MK_FP(q->sel, q->off);
    unsigned x, y, w, h, i, n = q->len;

    q->status = DRV_ERR_CMD;
    if (n < 9)
        return;
    x = r->x; y = r->y; w = r->w; h = r->h;
    if (!w || x >= scr_w || w > scr_w - x || y >= scr_h || h > scr_h - y || h > ((n - 8) << 3))
        return;
    state(S_BLIT, M_COPY, 0);
    for (i = 1; i < h; i++)
        if (r->bits[i >> 3] & (1 << (i & 7)))
            blt(x, y + i - 1, x, y + i, w, 1);
    q->status = done();
}

/* ---- Zeiger (Register ohne Warteschlange) ------------------------------- */
static void cur_en(unsigned char on)
{
    unsigned char __far *p = MK_FP(mm, GEN_TEST);
    unsigned char v = *p;
    if ((v & CUR_EN) != on)
        *p = v & ~CUR_EN | on;
}
static void cur_off(void)
{
    if (mm)
        cur_en(0);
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
    if (x < 0) {                        /* Rand: erste Spalten weglassen  */
        xo = x < -63 ? 63 : -x;
        x = 0;
    }
    if (y < 0) {
        yo = y < -63 ? 63 : -y;
        y = 0;
    }
    W(CUR_OFFSET, ((unsigned long)c_kb << 7) + (yo << 1));
    W(CUR_OFF, XY(yo, xo));
    W(CUR_POSN, XY(y, x));
    cur_en(CUR_EN);
}

/* Bild (oben links 32 x 32, der Rest durchsichtig) und Farben */
static void cur_load(void)
{
    unsigned char __far *v = MK_FP(cvr, 0);
    unsigned r, b, i, k, a, x, w;
    for (r = 0; r < 64; r++)
        for (b = 0; b < 8; b++) {
            w = 0xAAAA;                 /* durchsichtig                   */
            if (r < 32 && b < 4) {
                i = r * 4 + b;
                a = c_and[i];
                x = c_xor[i];
                for (k = 0, w = 0; k < 8; k++, a <<= 1, x <<= 1)
                    w = w >> 2 | (a & 0x80 ? 0x8000U : 0) | (x & 0x80 ? 0x4000U : 0);
            }
            v[r * 16 + b * 2] = (unsigned char)w;
            v[r * 16 + b * 2 + 1] = (unsigned char)(w >> 8);
        }
    W(CUR_CLR0, 0);                     /* schwarz                        */
    W(CUR_CLR1, 0xFFFFFFFFUL);          /* weiss                          */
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
    unsigned b = s->bpp == 8 ? 0 : s->bpp == 32 ? 2 : 1, kb;
    unsigned long need;
    ready = 0;
    c_ok = 0;
    nowait = 0;
    /* Zeilenabstand in Schritten von 8 Punkten, 10 Bit; Beschnitt beim
       Rage II hoechstens 4095 */
    if ((s->bpp != 8 && s->bpp != 15 && s->bpp != 16 && s->bpp != 32) ||
        !s->w || !s->h || s->pitch & ((8 << b) - 1) || s->w > s->pitch >> b ||
        s->pitch >> b > 8184 || s->w > 4096 || s->h > 4096)
        return DRV_ERR_CMD;
    scr_w = s->w;
    scr_h = s->h;
    bsh = (unsigned char)b;
    pw = s->bpp == 8 ? 2 : s->bpp == 15 ? 3 : s->bpp == 16 ? 4 : 6;
    offp = (unsigned long)(s->pitch >> b >> 3) << 22;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    /* die letzten 4 KB nie: unter den Registern ist der Bildspeicher im
       Fenster verdeckt */
    kb = s->mem_kb > 8192 ? 8192 : s->mem_kb;
    need = mul16(s->pitch, scr_h) + 8192;
    if (kb >= 256 && need <= (unsigned long)kb << 10) {
        c_kb = (kb & ~3U) - 8;
        need = fb_ph + ((unsigned long)c_kb << 10);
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

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger: vor SETUP "vielleicht" */
        ddi_info_put(q, dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_SYNC |
                     DDIC_LIST |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x1002, "MACH64.SYS");
        return;
    case DDI_SETUP:
        q->status = n < sizeof(struct ddi_setup) ? DRV_ERR_CMD : setup();
        return;
    case DDI_SYNC:
        nowait = 1;
        q->status = pend && idle() ? DRV_ERR_IO : DRV_OK;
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
        if (q->fn < DDI_ROWS && n < (q->fn == DDI_FILL ? sizeof(struct ddi_fill) : sizeof(struct ddi_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0) || enter()) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        if (q->fn == DDI_ROWS)
            rows(q);
        else if (q->fn == DDI_LIST)
            list(q);
        else
            q->status = q->fn == DDI_FILL ? fill() : copy();
        return;
    }
    q->status = DRV_ERR_CMD;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* PCI-Kennungen = zwei Buchstaben, wie in CHIP_ID (X.Org atimach64probe.c) */
static const char ids[] = "GXCXCTETVTGTVUGULGVVGVGWGYGZGBGDGIGPGQ"
                          "LBLDLILPLQGLGMGNGOGRGSLMLNLRLS";

/* Register bei fb_ph + top? Nur lesen: die Kennung des Chips muss passen */
static int regs(unsigned long top)
{
    unsigned long ph = fb_ph + top - 0x1000;
    unsigned v;
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, (unsigned)ph);
    if (!mm)
        return 0;
    v = (unsigned)RD(CHIP_ID);
    rev = (unsigned)(RD(CHIP_ID) >> 24);
    return v == dev || (dev == 0x4758 && v == 0x00D7) ||
           (dev == 0x4358 && v == 0x0057) || (dev == 0x4754 && v == 0x5654);
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc = 0xFFFF, i;
    unsigned long v;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; ids[i]; i += 2) {
        dev = (unsigned)(unsigned char)ids[i] << 8 | (unsigned char)ids[i + 1];
        if ((loc = pci_find(0x1002, dev, 0)) != 0xFFFF)
            break;
    }
    g_loc = loc;
    if (loc == 0xFFFF) {
        dputs("  MACH64.SYS: keine ATI Mach64 oder Rage (PCI/AGP) gefunden\n");
        return;
    }
    v = pci_rd(loc, 0x10);
    fb_ph = v & ~0xFFFFFFUL;            /* 16 MB ausgerichtet             */
    if ((v & 1) || !fb_ph) {
        dputs("  MACH64.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    v = pci_rd(loc, 0x04);
    if (!(v & 2))
        pci_wr(loc, 0x04, (unsigned)v | 0x0002, 2);    /* Speicher an     */
    if (!regs(0x800000UL) &&
        ((dev != 0x4758 && dev != 0x4358) || !regs(0x400000UL))) {
        dputs("  MACH64.SYS: Register nicht gefunden\n");
        return;
    }
    /* VT und 3D Rage gibt es in zwei Fassungen, die zweite hat Version > 0 */
    gt = dev != 0x4758 && dev != 0x4358 && dev != 0x4354 && dev != 0x4554 &&
         (dev >> 8) != 'V';
    vtb = (gt || (dev >> 8) == 'V') &&
          ((dev != 0x5654 && dev != 0x4754) || (rev & 7));
    p = scat(line, "  ATI Mach64 ");
    *p++ = (char)(dev >> 8);
    *p++ = (char)dev;
    *p = 0;
    p = scat(p, " (PCI ");
    p = hex(p, loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (loc >> 3) & 31, 2);
    scat(p, "), 2D-Einheit fuer die Oberflaeche\n");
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
                     "ATI Mach64, Rage", 0, 0, 0xFF, g_loc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
        if (pend)                       /* selbst ein                     */
            idle();
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
        if (pend)                       /* gleich kommt ein anderer Modus */
            idle();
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
        if (pend)
            idle();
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
