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
 * Register nach dem X.Org-Treiber xf86-video-s3virge (MIT; s3v_accel.c
 * vor dem Wegfall von XAA, s3v_hwcurs.c, s3v_driver.c) und der
 * Nachbildung in 86Box (vid_s3_virge.c, nur gelesen); eigene Umsetzung:
 *   PCI-BAR 0 = Bildspeicher, Register 16 MB dahinter ("neues MMIO",
 *   CR53 Bit 3):
 *     8504h Zustand: Bit 13 = Einheit frei, Bit 8-12 freie Plaetze der
 *           Warteschlange (GX2, Trio3D/2X: 850Ch Bit 6-10, 16 = leer)
 *     A4D4h/A4D8h Quell-/Zielbasis (durch 8 teilbar), A4E4h Zeilenabstand
 *           Ziel << 16 | Quelle (hoechstens 4088), A4E8h/A4ECh Muster
 *           8 x 8 einfarbig, A4F0h/A4F4h Hinter-/Vordergrundfarbe,
 *     A500h Auftrag, A504h Breite - 1 << 16 | Hoehe, A508h Quelle x << 16
 *           | y, A50Ch Ziel (mit AUTOEXEC: startet den Auftrag)
 *     A4DCh/A4E0h Beschnitt links << 16 | rechts, oben << 16 | unten,
 *     A4F8h/A4FCh Farben fuer Bits 0/1; Bilddaten von der CPU (DDI_LIST:
 *           Text, Bitmaps) an 0000h-7FFFh, jede Zeile ganze Doppelworte
 * Die Einheit kennt nur 8, 16 und 24 Bit je Punkt. 32 Bit laufen als
 * doppelt so viele 16-Bit-Punkte; gefuellt wird dann mit einem Muster aus
 * senkrechten Streifen (gerade Spalte = unteres, ungerade = oberes Wort),
 * Text in zwei Durchgaengen, je Spaltenart einer.
 * Passt der Zeilenabstand (1024 x 32 Bit = 4096 Byte) oder die Breite
 * nicht in die Register, bekommt jede Zeile einen eigenen Auftrag mit
 * neuer Basis.
 *
 * Zeiger 64 x 64 ueber die CRT-Register (CR45-4F, CR55), Bild im letzten
 * KB des Bildspeichers: je 2 Byte UND, 2 Byte XOR, Art "Windows" (UND 1
 * und XOR 1 kehrt um).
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
unsigned iflags(void);                  /* Flags merken, Interrupts aus   */
#pragma aux iflags = "pushf" "pop ax" "cli" __value [__ax];
void ifset(unsigned f);
#pragma aux ifset = "push ax" "popf" __parm [__ax];

/* eingeblendet sind 12 KB ab MMIO + 8000h */
#define MM_OFF      0x8000U
#define SUBSYS      (0x8504U - MM_OFF)
#define ADVFUNC     (0x850CU - MM_OFF)
#define SRC_BASE    (0xA4D4U - MM_OFF)
#define DEST_BASE   (0xA4D8U - MM_OFF)
#define STRIDES     (0xA4E4U - MM_OFF)
#define MONO0       (0xA4E8U - MM_OFF)
#define MONO1       (0xA4ECU - MM_OFF)
#define PAT_BG      (0xA4F0U - MM_OFF)
#define PAT_FG      (0xA4F4U - MM_OFF)
#define CLIP_LR     (0xA4DCU - MM_OFF)
#define CLIP_TB     (0xA4E0U - MM_OFF)
#define SRC_BG      (0xA4F8U - MM_OFF)
#define SRC_FG      (0xA4FCU - MM_OFF)
#define CMD_SET     (0xA500U - MM_OFF)
#define RWH         (0xA504U - MM_OFF)
#define RSRC        (0xA508U - MM_OFF)
#define RDEST       (0xA50CU - MM_OFF)

/* CMD_SET */
#define C_AUTO      0x00000001UL        /* Start mit RDEST                */
#define C_CLIP      0x00000002UL
#define C_16        0x00000004UL
#define C_DRAW      0x00000020UL
#define C_MONO      0x00000040UL        /* Quelle: 1 Bit je Punkt         */
#define C_CPU       0x00000080UL        /* Quelle: Daten von der CPU      */
#define C_TRANS     0x00000200UL        /* Bits 0 bleiben stehen          */
#define C_DW        0x00000800UL        /* Zeilen zu ganzen Doppelworten  */
#define C_MONOPAT   0x00000100UL
#define C_COPY      (0xCCUL << 17)      /* ROP: Quelle                    */
#define C_PAT       (0xF0UL << 17)      /* ROP: Muster                    */
#define C_XOR       (0x5AUL << 17)      /* ROP: Muster ^ Ziel             */
#define C_XP        0x02000000UL        /* nach rechts                    */
#define C_YP        0x04000000UL        /* nach unten                     */
#define C_RECT      0x10000000UL        /* Rechteck fuellen, sonst BitBLT */

#define MAXSTR      4088                /* groesster Zeilenabstand (Byte) */
#define MAXRUN      2040                /* Punkte je Auftrag und Zeile (x
                                           hat 11 Bit, bis 7 fuer den Rest
                                           der Basis)                     */

static unsigned mm;                     /* Selektor der Register          */
static unsigned im;                     /* ... der Bilddaten              */
static unsigned dev, rev;
static unsigned g_loc = 0xFFFF;         /* PCI-Ort (DRV_INFO)              */
static unsigned long fb_ph;             /* Bildspeicher                   */
static unsigned scr_w, scr_h, pitch;    /* Bild; Byte je Zeile            */
static unsigned char ush;               /* Byte je Einheitenpunkt: 1 << ush */
static unsigned char xsh;               /* 1 = zwei Punkte je Bildpunkt   */
static unsigned char lines;             /* 1 = Auftrag je Zeile           */
static unsigned char gx2;               /* GX2, Trio3D/2X                 */
static unsigned long cbase;             /* CMD_SET: Farbtiefe, Zeichnen   */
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
#define XY(x, y) (((unsigned long)(unsigned)(x) << 16) | (unsigned)(y))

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
/* frei? -> 0, 1 = haengt (dann aus) */
static int idle(void)
{
    unsigned n, t0;
    pend = 0;
    for (n = 0; n < 4000; n++)
        if (((unsigned)mrd(MK_FP(mm, SUBSYS)) & 0x3F00) >= 0x3000)
            return 0;
    t0 = ticks();
    while (((unsigned)mrd(MK_FP(mm, SUBSYS)) & 0x3F00) < 0x3000)
        if ((unsigned)(ticks() - t0) > 20) {
            ready = 0;
            return 1;
        }
    return 0;
}

/* Platz fuer einen Auftrag (hoechstens 5 Register) in der Warteschlange?
   Liest den Zustand erst neu, wenn der zuletzt gesehene Platz verbraucht
   ist - Lesen ueber den Bus ist teuer (Auftraege je Zeile). Davor kann
   noch ein grosser Auftrag laufen; haengt die Einheit (0,2 s), ist sie
   aus */
static unsigned slots;                  /* sicher freie Plaetze           */
static int full(void)
{
    if (gx2)
        slots = (((unsigned)mrd(MK_FP(mm, ADVFUNC)) >> 6) & 0x1F) == 16 ? 16 : 0;
    else
        slots = ((unsigned)mrd(MK_FP(mm, SUBSYS)) >> 8) & 0x1F;
    return slots < 5;
}
static void room(void)
{
    unsigned t, t0;
    if (slots >= 10) {
        slots -= 5;
        return;
    }
    for (t = 0; t < 4000; t++)
        if (!full())
            return;
    if (!ready)
        return;
    t0 = ticks();
    while (full())
        if ((unsigned)(ticks() - t0) > 20) {
            ready = 0;
            return;
        }
}
/* Ende eines Auftrags */
static unsigned done(void)
{
    if (nowait && ready) {
        pend = 1;
        return DRV_OK;
    }
    return idle() ? DRV_ERR_IO : DRV_OK;
}

/* Grafikmodus des BIOS mit erweiterter Speicheraufteilung? Schaltet dabei
   Register (CR53 Bit 3) und Einheit (CR66 Bit 0) ein, falls das BIOS es
   nicht getan hat. -> 0 = bereit */
static int enter(void)
{
    unsigned char v, r;
    cr_enter();
    slots = 0;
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
    if (!v || mrd(MK_FP(mm, SUBSYS)) == 0xFFFFFFFFUL)
        return 1;
    return pend ? 0 : idle();
}

/* Zustand fuer den Modus der Oberflaeche */
static void state(unsigned long cmd)
{
    room();
    W(SRC_BASE, 0);
    W(DEST_BASE, 0);
    W(STRIDES, lines ? 0UL : XY(pitch, pitch));
    W(CMD_SET, cbase | C_AUTO | C_DRAW | cmd);
}

/* n Punkte einer Zeile von Byteadresse s nach d (Fuellen: s = d); back =
   von rechts nach links */
static void run(unsigned long s, unsigned long d, unsigned n, int back)
{
    unsigned o, m, e;
    for (o = 0; o < n; o += m) {
        unsigned long a, b;
        m = n - o > MAXRUN ? MAXRUN : n - o;
        e = back ? n - o - m : o;       /* Teilstueck ab Punkt e          */
        a = s + ((unsigned long)e << ush);
        b = d + ((unsigned long)e << ush);
        e = back ? m - 1 : 0;
        room();
        W(SRC_BASE, a & ~7UL);
        W(DEST_BASE, b & ~7UL);
        W(RWH, XY(m - 1, 1));
        W(RSRC, XY((((unsigned)a & 7) >> ush) + e, 0));
        W(RDEST, XY((((unsigned)b & 7) >> ush) + e, 0));
    }
}

/* Rechteck fuellen (rop C_PAT) oder umkehren (C_XOR) */
static void rect(unsigned x, unsigned y, unsigned w, unsigned h,
                 unsigned long c, unsigned long rop)
{
    unsigned long a;
#ifdef S3V_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    if (!ush)                           /* 8 Bit: Byte doppelt            */
        c = (c & 0xFF) | ((c & 0xFF) << 8);
    x <<= xsh;
    w <<= xsh;
    state(rop | C_XP | C_YP | C_MONOPAT | (xsh ? 0UL : C_RECT));
    room();
    W(MONO0, xsh ? 0xAAAAAAAAUL : 0xFFFFFFFFUL);    /* Bit 7 = Spalte 0  */
    W(MONO1, xsh ? 0xAAAAAAAAUL : 0xFFFFFFFFUL);
    W(PAT_FG, c & 0xFFFFUL);
    W(PAT_BG, xsh ? c >> 16 : c & 0xFFFFUL);
    if (lines) {
        a = mul16(y, pitch) + ((unsigned long)x << ush);
        for (; h; h--, a += pitch)
            run(a, a, w, 0);
    } else {
        room();
        W(RWH, XY(w - 1, h));
        W(RSRC, XY(x, y));
        W(RDEST, XY(x, y));
    }
}

static unsigned fill(void)
{
    struct ddi_fill *f = (struct ddi_fill *)iob;
    if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
        f->w > scr_w - f->x || f->h > scr_h - f->y)
        return DRV_ERR_CMD;
    rect(f->x, f->y, f->w, f->h, f->c, C_PAT);
    return done();
}

/* ---- DDI_LIST ----------------------------------------------------------- */
void dout(const void __far *s, void __far *d, unsigned n);
#pragma aux dout = "push ds" "mov ds,dx" 0xF3 0x66 0xA5 "pop ds" \
    __parm [__dx __si] [__es __di] [__cx] __modify __exact [__si __di __cx];

static const unsigned char x2[16] = {   /* jedes Bit doppelt              */
    0x00, 0x03, 0x0C, 0x0F, 0x30, 0x33, 0x3C, 0x3F,
    0xC0, 0xC3, 0xCC, 0xCF, 0xF0, 0xF3, 0xFC, 0xFF
};
static unsigned char rb[264];
static unsigned dw;                     /* Doppelworte je Zeile           */
static unsigned dw2;                    /* ... mit verdoppelten Bits      */
/* eine Zeile an die Karte; m: 0 = wie sie ist, sonst Bits verdoppeln und
   mit m auswaehlen (32 Bit je Punkt) */
static void put(const unsigned char __far *s, unsigned char m)
{
    unsigned i;
    if (!m) {
        dout(s, MK_FP(im, 0), dw);
        return;
    }
    for (i = 0; i < dw << 2; i++) {
        rb[i * 2] = x2[s[i] >> 4] & m;
        rb[i * 2 + 1] = x2[s[i] & 15] & m;
    }
    dout((const void __far *)rb, MK_FP(im, 0), dw2);
}
/* h Zeilen zu dw Doppelworten ab x, y (w Punkte), Beschnitt l..r-1 (alles
   in Punkten der Einheit); der Auftrag steht schon in CMD_SET */
static void img(unsigned x, unsigned y, unsigned w, unsigned h,
                unsigned l, unsigned r, const unsigned char __far *s, unsigned char m)
{
    unsigned long b;
    unsigned o;
    if (!lines) {
        room();
        W(CLIP_LR, XY(l, r - 1));
        W(CLIP_TB, XY(0, 2047));
        W(RWH, XY(w - 1, h));
        W(RSRC, 0);
        W(RDEST, XY(x, y));
        for (; h; h--, s += dw << 2)
            put(s, m);
        slots = 0;
        return;
    }
    room();
    W(CLIP_TB, XY(0, 2047));
    W(RSRC, 0);
    b = mul16(y, pitch) + ((unsigned long)x << ush);
    o = ((unsigned)b & 7) >> ush;
    for (; h; h--, s += dw << 2, b += pitch) {
        room();
        W(DEST_BASE, b & ~7UL);
        W(CLIP_LR, XY(o + l - x, o + r - x - 1));
        W(RWH, XY(w - 1, 1));
        W(RDEST, XY(o, 0));
        put(s, m);
        slots = 0;
    }
}

static void list(struct drv_ioc __far *q)
{
    const unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len, r, o = 0;
    unsigned long l;
    q->status = DRV_ERR_CMD;
    while (o < n && ready) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill __far *f = (const struct ddi_lfill __far *)(u + o);
            if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
                f->w > scr_w - f->x || f->h > scr_h - f->y)
                break;
            rect(f->x, f->y, f->w, f->h, f->c, f->fl ? C_XOR : C_PAT);
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono __far *m = (const struct ddi_lmono __far *)(u + o);
            const unsigned char __far *s;
            unsigned long c = m->fg;
            unsigned h;
            unsigned char ps, tr = m->fl & 1;
            o += sizeof(struct ddi_lmono);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx0 < m->x || m->cy0 < m->y ||
                m->cx1 > m->x + m->w || m->cy1 > m->y + m->h)
                break;
            dw = (m->w + 31) >> 5;
            dw2 = (m->w + 15) >> 4;
            l = mul16(dw << 2, m->h);
            if (l > n - o)
                break;
            s = u + o + ((m->cy0 - m->y) * dw << 2);
            h = m->cy1 - m->cy0;
            if (xsh && !tr) {
                rect(m->cx0, m->cy0, m->cx1 - m->cx0, h, m->bg, C_PAT);
                tr = 1;
            }
            /* 32 Bit: haben beide Worte dieselbe Farbe, reicht ein Gang */
            for (ps = xsh && (unsigned)c != (unsigned)(c >> 16) ? 2 : 1; ps; ps--) {
                state(C_COPY | C_XP | C_YP | C_CPU | C_MONO | C_DW | C_CLIP |
                      (tr ? C_TRANS : 0UL));
                room();
                W(SRC_FG, ps == 2 ? c >> 16 : c);
                W(SRC_BG, m->bg);
                img(m->x << xsh, m->cy0, m->w << xsh, h, m->cx0 << xsh, m->cx1 << xsh, s,
                    !xsh ? 0 : ps == 2 ? 0x55 : (unsigned)c != (unsigned)(c >> 16) ? 0xAA : 0xFF);
            }
            o += (unsigned)l;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor __far *m = (const struct ddi_lcolor __far *)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y)
                break;
            dw = ((m->w << (ush + xsh)) + 3) >> 2;
            l = mul16(dw << 2, m->h);
            if (l > n - o)
                break;
            state(C_COPY | C_XP | C_YP | C_CPU | C_DW | C_CLIP);
            img(m->x << xsh, m->y, m->w << xsh, m->h, m->x << xsh, (m->x + m->w) << xsh,
                u + o, 0);
            o += (unsigned)l;
        } else
            break;
    }
    r = done();                         /* auch nach einer falschen An-   */
    if (o >= n)                         /* gabe mitten in der Liste: was  */
        q->status = r;                  /* davor steht, laeuft noch       */
}

static unsigned copy(void)
{
    struct ddi_copy *k = (struct ddi_copy *)iob;
    unsigned w = k->w, h = k->h, sx = k->sx, dx = k->dx, sy = k->sy, dy = k->dy, n;
    int up, back;
    unsigned long s, d;
    if (!w || !h || sx >= scr_w || dx >= scr_w || sy >= scr_h || dy >= scr_h ||
        w > scr_w - sx || w > scr_w - dx || h > scr_h - sy || h > scr_h - dy)
        return DRV_ERR_CMD;
    up = sy < dy;                       /* nach unten: von unten          */
    back = sy == dy && sx < dx;         /* nach rechts in der Zeile       */
    w <<= xsh;
    sx <<= xsh;
    dx <<= xsh;
    state(C_COPY | (back ? 0UL : C_XP) | (up ? 0UL : C_YP));
    if (up) {
        sy += h - 1;
        dy += h - 1;
    }
    if (lines) {
        s = mul16(sy, pitch) + ((unsigned long)sx << ush);
        d = mul16(dy, pitch) + ((unsigned long)dx << ush);
        while (h--) {
            run(s, d, w, back);
            if (up) {
                s -= pitch;
                d -= pitch;
            } else {
                s += pitch;
                d += pitch;
            }
        }
    } else {
        w--;
        if (back) {
            sx += w;
            dx += w;
        }
        /* senkrecht versetzt: in Streifen so hoch wie der Versatz, dann
           ueberlappen sich Quelle und Ziel eines Auftrags nicht. Die Karte
           kostet das nur einen Auftrag je Streifen; 86Box kopiert solche
           Auftraege zeilenweise statt Punkt fuer Punkt */
        n = up ? dy - sy : sy - dy;
        if (n < 4)
            n = h;
        for (; h; h -= n) {
            if (n > h)
                n = h;
            room();
            W(RWH, XY(w, n));
            W(RSRC, XY(sx, sy));
            W(RDEST, XY(dx, dy));
            if (up) {
                sy -= n;
                dy -= n;
            } else {
                sy += n;
                dy += n;
            }
        }
    }
    return done();
}

/* DDI_ROWS: je Zeile ein Auftrag, ohne zwischendurch auf die Einheit zu
   warten (sie arbeitet der Reihe nach), wie in mga.c */
static void rows(struct drv_ioc __far *q)
{
    const struct ddi_rows __far *r = MK_FP(q->sel, q->off);
    unsigned x, y, w, h, i, n = q->len;
    unsigned long a;

    q->status = DRV_ERR_CMD;
    if (n < 9)
        return;
    x = r->x; y = r->y; w = r->w; h = r->h;
    if (!w || x >= scr_w || w > scr_w - x || y >= scr_h || h > scr_h - y || h > ((n - 8) << 3))
        return;
    x <<= xsh;
    w <<= xsh;
    state(C_COPY | C_XP | C_YP);
    a = mul16(y, pitch) + ((unsigned long)x << ush);
    for (i = 1; i < h; i++, a += pitch) {
        if (!(r->bits[i >> 3] & (1 << (i & 7))))
            continue;
        if (lines) {
            run(a, a + pitch, w, 0);
            continue;
        }
        room();
        W(RWH, XY(w - 1, 1));
        W(RSRC, XY(x, y + i - 1));
        W(RDEST, XY(x, y + i));
    }
    q->status = done();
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
    unsigned b = s->bpp == 8 ? 1 : s->bpp == 32 ? 4 : 2, kb;
    unsigned long need;
    ready = 0;
    c_ok = 0;
    nowait = 0;
    if ((s->bpp != 8 && s->bpp != 15 && s->bpp != 16 && s->bpp != 32) ||
        !s->w || !s->h || s->pitch % b || s->w > s->pitch / b ||
        s->w > 4096 || s->h > 2048)
        return DRV_ERR_CMD;
    scr_w = s->w;
    scr_h = s->h;
    pitch = s->pitch;
    ush = b > 1;
    xsh = b == 4;
    cbase = b > 1 ? C_16 : 0UL;
    lines = pitch > MAXSTR || (pitch & 7) || (scr_w << xsh) > 2048;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);  /* auch von hinten */
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    need = mul16(pitch, scr_h) + 1024;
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

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger: vor SETUP "vielleicht" */
        ddi_info_put(q, dev, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_SYNC |
                     (im && (!ready || scr_w << xsh <= 2048) ? DDIC_LIST : 0) |
                     (!ready || c_ok ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0x5333, "S3VIRGE.SYS");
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
    gx2 = dev == 0x8A13 || dev == 0x8A10;
    v = pci_rd(loc, 0x10);
    fb_ph = v & ~0x1FFFFFFUL;           /* 64 bzw. 32 MB ausgerichtet     */
    if ((v & 1) || !fb_ph) {
        dputs("  S3VIRGE.SYS: Register nicht erreichbar (BAR)\n");
        return;
    }
    ph = fb_ph + 0x1000000UL + MM_OFF;
    v = pci_rd(loc, 0x04);
    if (!(v & 2))
        pci_wr(loc, 0x04, (unsigned)v | 0x0002, 2);    /* Speicher an     */
    mm = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x3000, (unsigned)ph);
    if (!mm) {
        dputs("  S3VIRGE.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    im = devhlp(DH_PHYSMAP, (unsigned)(ph >> 16), 0x1000, 0);   /* Bilddaten */
    p = scat(line, "  S3 ");
    p = scat(p, names[i]);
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
                     "S3 Trio3D/2X, ViRGE", 0, 0, 0xFF, g_loc);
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
