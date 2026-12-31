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
 * Register nach der 86Box-Nachbildung (vid_et4000w32.c, nur gelesen) und
 * den Beschreibungen in VGADOC; eigene Umsetzung:
 *   Mit CRTC 36h Bit 3 und GDC 6 = 64 KB bei A0000h blendet die Karte
 *   ihre MMU bei B8000h ein: drei Fenster zu 8 KB (Basis in den
 *   Registern 00h-0Bh), die Register des Beschleunigers (ACL) in den
 *   letzten 256 Byte (BFF00h). ACL: 80h Musteradresse, 84h Quelladresse,
 *   88h/8Ah/8Ch Zeilenabstand - 1 von Muster/Quelle/Ziel, 8Fh Richtung
 *   (Bit 0 x rueckwaerts, Bit 1 y rueckwaerts), 90h/92h Umlauf von
 *   Muster/Quelle (77h = keiner, 02h = 4 Byte, eine Zeile), 98h/9Ah
 *   Byte - 1 und Zeilen - 1, 9Ch Weg der CPU-Daten (0 = keine),
 *   9Eh/9Fh ROP, A0h Zieladresse; 31h = 09h startet, 36h Bit 1/2 =
 *   beschaeftigt. Fuellen: ROP F0h (Muster) mit einem 4-Byte-Muster der
 *   Farbe im unsichtbaren Bildspeicher; Kopieren: ROP CCh (Quelle).
 *   Jede Operation stellt CRTC 36h und GDC 6 ein und danach zurueck,
 *   schreibt alle Register neu und wartet, bis die Einheit fertig ist -
 *   die Oberflaeche schreibt danach wieder selbst ueber A0000h.
 *   Sprite ueber die IMA-Ports 217Ah/217Bh: E0h/E1h x, E2h Versatz x,
 *   E4h/E5h y, E6h Versatz y, E8h-EAh Adresse / 4, EFh Bit 2 = 128er
 *   Feld, F7h Bit 7 = an; ECh Bit 4-7 = Ausgabe des Chips. Daten 2 Bit
 *   je Punkt (Punkt 0 in Bit 0-1): 00 schwarz, 01 weiss, 10 durch-
 *   sichtig, 11 umkehren - also UND << 1 | XOR wie bei Windows.
 *   DDI_LIST (6.7): Text als Auswahl (9Ch = 2: je Byte des Bildspeichers
 *   ein Bit von der CPU, 9Fh/9Eh ROP fuer 1/0), Farben aus zwei 4-Byte-
 *   Mustern, farbige Bitmaps als Quelle (9Ch = 1). Die Daten gehen in
 *   Fenster 0, solange 13h Bit 0 steht; W32 und W32i startet das erste
 *   Byte, W32p Register 31h, dort dazu A4h/A8h Bitlage und Zeilenabstand.
 *   Zeiger nur in 256 Farben und nicht auf der ersten W32 (Rev. 0:
 *   anderes Feld bei grossem Versatz).
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "../include/fapi_abi.h"
#include "gfxddi.h"
#include "drvinfo.h"

unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] \
    __modify __exact [__ax __dx];

#define IMA_I   0x217A
#define IMA_D   0x217B

static unsigned mr;                     /* Seite BF000h (ACL ab F00h)     */
static unsigned ma;                     /* Seite B8000h (MMU-Fenster 0)   */
static unsigned rev;                    /* IMA ECh >> 4                   */
static unsigned scr_w, scr_h, pitch, bpb;       /* Byte je Punkt          */
static unsigned long vtop;              /* Ende des Bildspeichers (Byte)  */
static unsigned char ready;
static char line[100];
static unsigned char iob[sizeof(struct mga_cursor)];

static unsigned char c_and[128], c_xor[128];
static short c_hx, c_hy, c_x = -32768, c_y;
static unsigned char c_have, c_ok, owner, front;

#define ACL(o)  (*(volatile unsigned char __far *)MK_FP(mr, 0xF00 + (o)))
#define ACLW(o) (*(volatile unsigned short __far *)MK_FP(mr, 0xF00 + (o)))
#define ACLL(o, v) do { unsigned long v_ = (v); ACLW(o) = (unsigned)v_; \
    ACLW((o) + 2) = (unsigned)(v_ >> 16); } while (0)

/* gemeinsame Seite fuer Muster und Zeiger: die letzten 4 KB */
#define PG_OFF   0x1000UL               /* vtop - PG_OFF = Basis Fenster 0 */
#define CUR_OFF  0x0C00                 /* Zeiger: letztes KB             */
#define PAT_OFF  0x0BF0                 /* Fuellmuster davor              */

/* ---- MMU ein- und ausblenden ------------------------------------------ */
static unsigned char o36, o6, oci, ogi;

static void key(void)
{
    outp(0x3BF, 0x03);                  /* Tseng-Schluessel: erweiterte   */
    outp(0x3D8, 0xA0);                  /* Register frei                  */
}

static unsigned char crtc_rd(unsigned i)
{
    outp(0x3D4, (unsigned char)i);
    return inp(0x3D5);
}

/* -> 0 = MMU da; 1 = Karte nicht im passenden Modus (dann nichts
   veraendert) */
static int mmu_on(void)
{
    key();
    oci = inp(0x3D4);
    ogi = inp(0x3CE);
    o36 = crtc_rd(0x36);
    outp(0x3CE, 6);
    o6 = inp(0x3CF);
    if ((o36 & 0x10) || !(o6 & 1)) {    /* linear oder kein Grafikmodus   */
        outp(0x3D4, oci);
        outp(0x3CE, ogi);
        return 1;
    }
    if ((o6 & 0x0C) != 0x04)
        outp(0x3CF, (unsigned char)((o6 & ~0x0C) | 0x04));     /* 64 KB A0000h */
    if (!(o36 & 0x08))
        outp(0x3D5, (unsigned char)(o36 | 0x08));
    return 0;
}

static void mmu_off(void)
{
    outp(0x3D4, 0x36);
    outp(0x3D5, o36);
    outp(0x3CE, 6);
    outp(0x3CF, o6);
    outp(0x3D4, oci);
    outp(0x3CE, ogi);
}

/* Einheit frei? -> 0, 1 = haengt */
static int idle(void)
{
    unsigned n, t0;
    for (n = 0; n < 4000; n++)
        if (!(ACL(0x36) & 6))
            return 0;
    t0 = ticks();
    while (ACL(0x36) & 6)
        if ((unsigned)(ticks() - t0) > 20) {
            ready = 0;
            return 1;
        }
    return 0;
}

/* Fenster 0 auf die letzten 4 KB des Bildspeichers, ohne ACL */
static void win0(void)
{
    ACL(0x13) = 0;
    ACLL(0x00, vtop - PG_OFF);
}

/* gemeinsamer Teil jeder Operation. a_rt: Daten von der CPU (1 = Farben,
   2 = Auswahl Vorder-/Hintergrund), a_sw: Umlauf der Quelle, a_bg: ROP
   fuer den Hintergrund */
static unsigned char a_rt, a_sw = 0x77, a_bg, isp;
static void acl_set(unsigned char dir, unsigned char pw, unsigned char rop,
                    unsigned long pat, unsigned long src, unsigned long dst,
                    unsigned bytes, unsigned rows)
{
    ACL(0x30) = 0;
    ACLL(0x80, pat);
    ACLL(0x84, src);
    ACLW(0x88) = pitch - 1;
    ACLW(0x8A) = pitch - 1;
    ACLW(0x8C) = pitch - 1;
    ACL(0x8E) = 0;                      /* Zaehler in Byte                */
    ACL(0x8F) = dir;
    ACL(0x90) = pw;
    ACL(0x92) = a_sw;
    ACLW(0x98) = bytes - 1;
    ACLW(0x9A) = rows - 1;
    ACL(0x9C) = a_rt;
    ACL(0x9D) = 0;
    ACL(0x9E) = a_rt == 2 ? a_bg : rop;
    ACL(0x9F) = rop;
    if (a_rt && isp) {                  /* Bitlage am Zeilenanfang immer 0 */
        ACLL(0xA4, 0UL);
        ACLW(0xA8) = 0x0FFF;
    }
    ACLL(0xA0, dst);
    if (!a_rt || isp)
        ACL(0x31) = 0x09;               /* los                            */
    if (a_rt) {                         /* Fenster 0 nimmt jetzt Daten;   */
        ACLL(0x00, dst);                /* W32 und W32i starten damit     */
        ACL(0x13) = 1;
    }
}

/* ---- DDI_LIST ----------------------------------------------------------- */
/* n Byte in das Datenfenster */
void dout(const void __far *s, void __far *d, unsigned n);
#pragma aux dout = "push ds" "mov ds,dx" "shr cx,1" "rep movsw" "adc cx,cx" \
    "rep movsb" "pop ds" __parm [__dx __si] [__es __di] [__cx] \
    __modify __exact [__si __di __cx];

static unsigned long col(unsigned long c)       /* Punkt -> 4 Byte        */
{
    if (bpb == 1) {
        c &= 0xFF;
        c |= c << 8;
        return c | (c << 16);
    }
    return bpb == 2 ? (c & 0xFFFFUL) | (c << 16) : c;
}

static void cell(unsigned o, unsigned long c)   /* Farbe in den Speicher  */
{
    unsigned short __far *p = MK_FP(ma, PAT_OFF + o);
    p[0] = (unsigned)c;
    p[1] = (unsigned)(c >> 16);
}

/* Bits einer Bitmap (links = Bit 7) als Auswahl je Byte des Bildspeichers
   (erstes Byte = Bit 0): umdrehen und je Punkt 1, 2 oder 4 Bit */
static unsigned char rv[256];
static const unsigned char x2[16] = {
    0x00, 0x03, 0x0C, 0x0F, 0x30, 0x33, 0x3C, 0x3F,
    0xC0, 0xC3, 0xCC, 0xCF, 0xF0, 0xF3, 0xFC, 0xFF
};
static const unsigned char x4[4] = { 0x00, 0x0F, 0xF0, 0xFF };

/* eine Zeile: s = st Byte, ab Bit o, m Byte an das Fenster */
static void mrow(const unsigned char __far *s, unsigned st, unsigned o, unsigned m)
{
    unsigned char __far *d = MK_FP(ma, 0);
    unsigned char sh = (unsigned char)(o & 7), v;
    unsigned i = o >> 3;
    while (m) {
        v = s[i++];
        if (sh) {
            v <<= sh;
            if (i < st)
                v |= s[i] >> (8 - sh);
        }
        v = rv[v];
        if (bpb == 1) {
            *d++ = v;
            m--;
        } else if (bpb == 2) {
            *d++ = x2[v & 15];
            if (!--m)
                break;
            *d++ = x2[v >> 4];
            m--;
        } else {
            unsigned char k;
            for (k = 0; k < 4 && m; k++, m--, v >>= 2)
                *d++ = x4[v & 3];
        }
    }
}

/* Flaechen, einfarbige und farbige Bitmaps am Stueck; die Karte beschneidet
   nicht, das geschieht hier. Kehrt erst zurueck, wenn alles steht. */
static unsigned list(struct drv_ioc __far *q)
{
    const unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len, o = 0, y, st;
    unsigned long p0 = vtop - PG_OFF + PAT_OFF, l;
    if (mmu_on())
        return DRV_ERR_NOTREADY;
    while (o < n && !idle()) {
        if (u[o] == DDIL_FILL && n - o >= sizeof(struct ddi_lfill)) {
            const struct ddi_lfill __far *f = (const struct ddi_lfill __far *)(u + o);
            if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
                f->w > scr_w - f->x || f->h > scr_h - f->y)
                break;
            win0();
            cell(0, col(f->c));
            acl_set(0, 0x02, f->fl ? 0x5A : 0xF0, p0, 0,
                    mul16(f->y, pitch) + f->x * bpb, f->w * bpb, f->h);
            o += sizeof(struct ddi_lfill);
        } else if (u[o] == DDIL_MONO && n - o >= sizeof(struct ddi_lmono)) {
            const struct ddi_lmono __far *m = (const struct ddi_lmono __far *)(u + o);
            unsigned w;
            o += sizeof(struct ddi_lmono);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y ||
                m->cx0 >= m->cx1 || m->cy0 >= m->cy1 || m->cx0 < m->x || m->cy0 < m->y ||
                m->cx1 > m->x + m->w || m->cy1 > m->y + m->h)
                break;
            st = ((m->w + 31) >> 5) << 2;
            l = mul16(st, m->h);
            if (l > n - o)
                break;
            w = (m->cx1 - m->cx0) * bpb;
            win0();
            cell(0, col(m->fg));
            cell(4, col(m->bg));
            a_rt = 2;
            a_sw = 0x02;
            a_bg = (m->fl & 1) ? 0xAA : 0xCC;
            acl_set(0, 0x02, 0xF0, p0, p0 + 4,
                    mul16(m->cy0, pitch) + m->cx0 * bpb, w, m->cy1 - m->cy0);
            for (y = m->cy0 - m->y; y < m->cy1 - m->y; y++)
                mrow(u + o + y * st, st, m->cx0 - m->x, (w + 7) >> 3);
            a_rt = 0;
            a_sw = 0x77;
            o += (unsigned)l;
        } else if (u[o] == DDIL_COLOR && n - o >= sizeof(struct ddi_lcolor)) {
            const struct ddi_lcolor __far *m = (const struct ddi_lcolor __far *)(u + o);
            o += sizeof(struct ddi_lcolor);
            if (!m->w || !m->h || m->x >= scr_w || m->y >= scr_h ||
                m->w > scr_w - m->x || m->h > scr_h - m->y)
                break;
            st = (m->w * bpb + 3) & ~3u;
            l = mul16(st, m->h);
            if (l > n - o)
                break;
            a_rt = 1;
            acl_set(0, 0x77, 0xCC, p0, p0, mul16(m->y, pitch) + m->x * bpb,
                    m->w * bpb, m->h);
            for (y = 0; y < m->h; y++)
                dout(u + o + y * st, MK_FP(ma, 0), m->w * bpb);
            a_rt = 0;
            o += (unsigned)l;
        } else
            break;
    }
    if (idle())
        o = 0;
    ACL(0x13) = 0;
    mmu_off();
    return o >= n ? DRV_OK : DRV_ERR_CMD;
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
    unsigned char __far *v = MK_FP(ma, CUR_OFF);
    unsigned r, b, i;
    unsigned long a = (vtop - 1024) >> 2;
    unsigned char o;
    win0();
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
    unsigned b = s->bpp == 8 ? 1 : s->bpp == 32 ? 4 : 2;
    unsigned long need;
    unsigned char t;
    int bad;
    ready = 0;
    c_ok = 0;
    if ((s->bpp != 8 && s->bpp != 15 && s->bpp != 16 && s->bpp != 32) ||
        !s->w || !s->h || s->pitch % b || s->pitch > 4096 ||
        s->w > s->pitch / b || s->mem_kb < 256 || s->mem_kb > 4096)
        return DRV_ERR_CMD;
    need = mul16(s->pitch, s->h);
    vtop = (unsigned long)s->mem_kb << 10;
    if (need + PG_OFF > vtop)
        return DRV_ERR_CMD;             /* kein Platz fuer Muster/Zeiger  */
    if (mmu_on())
        return DRV_ERR_NOTREADY;
    t = ACL(0x00);                      /* MMU antwortet? Basis 0 lesen,  */
    ACL(0x00) = (unsigned char)(t ^ 0x50);      /* aendern, vergleichen   */
    bad = ACL(0x00) != (unsigned char)(t ^ 0x50);
    ACL(0x00) = t;
    if (!bad && !idle()) {
        /* Grundstellung, die Einheit steht. 32h Bit 0: sie haelt die CPU an,
           wenn Bilddaten schneller kommen, als sie zeichnet - ohne das gehen
           auf der echten Karte welche verloren. 34h Bit 2: Ausweg aus einer
           Verklemmung (X.Org tseng, MIT) */
        ACL(0x35) = 0x0E;
        ACL(0x34) = 0x04;
        ACL(0x35) = 0;
        ACL(0x9D) = 0;
        ACL(0x32) = 0x01;
    }
    mmu_off();
    if (bad)
        return DRV_ERR_IO;
    scr_w = s->w;
    scr_h = s->h;
    pitch = s->pitch;
    bpb = b;
    owner = (unsigned char)devhlp(DH_GFXFG, 0, 1, 0);
    front = devhlp(DH_GFXFG, 0, 0, 0) == owner && owner;
    c_ok = s->bpp == 8 && rev != 0;
    ready = 1;
    cur_show();
    return DRV_OK;
}

static unsigned fill(void)
{
    struct mga_fill *f = (struct mga_fill *)iob;
    unsigned long c = f->c;
    unsigned char __far *p = MK_FP(ma, PAT_OFF);
    unsigned rc;
    if (!f->w || !f->h || f->x >= scr_w || f->y >= scr_h ||
        f->w > scr_w - f->x || f->h > scr_h - f->y)
        return DRV_ERR_CMD;
    if (bpb == 1) {
        c &= 0xFF;
        c |= c << 8;
        c |= c << 16;
    } else if (bpb == 2)
        c = (c & 0xFFFFUL) | (c << 16);
#ifdef W32_TEST
    c = ~c;                             /* Pruefbau: Flaechen der Einheit sichtbar */
#endif
    if (mmu_on())
        return DRV_ERR_NOTREADY;
    if (idle()) {
        mmu_off();
        return DRV_ERR_IO;
    }
    win0();
    p[0] = (unsigned char)c;
    p[1] = (unsigned char)(c >> 8);
    p[2] = (unsigned char)(c >> 16);
    p[3] = (unsigned char)(c >> 24);
    acl_set(0, 0x02, 0xF0, vtop - PG_OFF + PAT_OFF, 0,
            mul16(f->y, pitch) + f->x * bpb, f->w * bpb, f->h);
    rc = idle() ? DRV_ERR_IO : DRV_OK;
    mmu_off();
    return rc;
}

static unsigned copy(void)
{
    struct mga_copy *k = (struct mga_copy *)iob;
    unsigned w = k->w, h = k->h, sy = k->sy, dy = k->dy, n, rc;
    unsigned char dir = 0;
    unsigned long s, d;
    if (!w || !h || k->sx >= scr_w || k->dx >= scr_w || sy >= scr_h || dy >= scr_h ||
        w > scr_w - k->sx || w > scr_w - k->dx || h > scr_h - sy || h > scr_h - dy)
        return DRV_ERR_CMD;
    n = w * bpb;
    if (sy < dy) {                      /* nach unten: von unten          */
        dir |= 2;
        sy += h - 1;
        dy += h - 1;
    } else if (sy == dy && k->sx < k->dx)
        dir |= 1;                       /* nach rechts in der Zeile       */
    s = mul16(sy, pitch) + k->sx * bpb;
    d = mul16(dy, pitch) + k->dx * bpb;
    if (dir & 1) {
        s += n - 1;
        d += n - 1;
    }
    if (mmu_on())
        return DRV_ERR_NOTREADY;
    if (idle()) {
        mmu_off();
        return DRV_ERR_IO;
    }
    acl_set(dir, 0x77, 0xCC, s, s, d, n, h);
    rc = idle() ? DRV_ERR_IO : DRV_OK;
    mmu_off();
    return rc;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned n = q->len > sizeof(iob) ? sizeof(iob) : q->len, i;

    if (q->fn == DDI_LIST) {
        q->status = !ready || !devhlp(DH_GFXFG, 0, 0, 0) ? DRV_ERR_NOTREADY : list(q);
        return;
    }
    for (i = 0; i < n; i++)
        iob[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Zeiger nur 256 Farben, ab W32i */
        ddi_info_put(q, 0x3200, rev, DDIC_FILL | DDIC_COPY | DDIC_ROWS | DDIC_LIST |
                     ((ready ? c_ok : rev != 0) ? DDIC_CURSOR : 0),
                     DDIB_8 | DDIB_15 | DDIB_16 | DDIB_32, 0, "W32.SYS");
        return;
    case MGA_SETUP:
        q->status = n < sizeof(struct mga_setup) ? DRV_ERR_CMD : setup();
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
    case MGA_FILL:
    case MGA_COPY:
    case DDI_ROWS:
        if (q->fn != DDI_ROWS && n < (q->fn == MGA_FILL ? sizeof(struct mga_fill) : sizeof(struct mga_copy))) {
            q->status = DRV_ERR_CMD;
            return;
        }
        if (!ready || !devhlp(DH_GFXFG, 0, 0, 0)) {
            q->status = DRV_ERR_NOTREADY;   /* Sitzung hinten, Textmodus */
            return;
        }
        if (q->fn == DDI_ROWS)
            ddi_rows_do(q, (struct ddi_copy *)iob, copy);
        else
            q->status = q->fn == MGA_FILL ? fill() : copy();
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
    key();
    o = inp(IMA_I);
    outp(IMA_I, 0xEC);
    v = inp(IMA_I);
    if (v != 0xEC) {
        outp(IMA_I, o);
        dputs("  W32.SYS: ET4000 ohne W32 (kein Beschleuniger)\n");
        return;
    }
    rev = inp(IMA_D) >> 4;
    isp = rev == 2 || (rev >= 5 && rev <= 7);
    {
        unsigned i, b;
        for (i = 0; i < 256; i++)
            for (b = 0; b < 8; b++)
                if (i & (1 << b))
                    rv[i] |= (unsigned char)(0x80 >> b);
    }
    outp(IMA_I, o);
    mr = devhlp(DH_PHYSMAP, 0x000B, 0x1000, 0xF000);
    ma = devhlp(DH_PHYSMAP, 0x000B, 0x1000, 0x8000);
    if (!mr || !ma) {
        dputs("  W32.SYS: kein Platz zum Einblenden der Register\n");
        return;
    }
    nm = rev == 0 ? "ET4000/W32" :
         rev == 1 || rev == 3 || rev == 11 ? "ET4000/W32i" :
         rev == 2 || (rev >= 5 && rev <= 7) ? "ET4000/W32p" : "ET4000/W32-Reihe";
    p = scat(line, "  Tseng ");
    p = scat(p, nm);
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
                     "Tseng ET4000/W32", 0x3C0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* Zustand stellt jede Operation  */
    case DRV_RESUME:                    /* selbst ein                    */
        r->status = DRV_OK;
        break;
    case DRV_GFX:                       /* Sitzungswechsel (Kernel)       */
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
