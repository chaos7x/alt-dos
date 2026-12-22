/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - Module fuer die DOS-Box: Anmeldung und Vermittlung
 * (KTEXT4, Entwurf docs/VDD.md, Schnittstelle include/vdd.h)
 *
 * Ein Modul ist ein Treiber, der sich in INIT mit DH_VDDREG meldet. Der
 * Monitor (v86.c) ruft vdd_io/vdd_int/vdd_event, wenn er einen Port oder
 * Interrupt nicht selbst behandelt bzw. bei Ereignissen der Box. Hier
 * steht nur die Tabelle und der Fernaufruf; die Nachbildung der Geraete
 * liegt im Modul (DS = Moduldaten, ES:BX = struct vdd_call).
 */
#include "kern.h"
#include "../include/drv.h"
#include "../include/vdd.h"
#include "../include/fapi_abi.h"
#include "v86int.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */

unsigned __far kf_box_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3);
unsigned __far kf_box_aud(unsigned usel, unsigned fn, unsigned a, unsigned b);
int  __far kf_box_ctl(unsigned op, unsigned a);

/* Fernaufruf cs:ip mit DS = ds, ES:BX = es:bx -> AX (wie net.c) */
unsigned vd_call(unsigned cs, unsigned ip, unsigned ds, unsigned es, unsigned bx);
#pragma aux vd_call = \
    "push ds" "push bp" "push ax" "push dx" "mov bp,sp" "mov ds,si" \
    "call dword ptr ss:[bp]" "add sp,4" "pop bp" "pop ds" \
    __parm [__ax] [__dx] [__si] [__es] [__bx] __value [__ax] \
    __modify [__bx __cx __dx __si __di __es];

typedef char vdd_chk[VDD_NTASK == NBOX ? 1 : -1];
static struct vdd_reg vt[NVDD];         /* Kopie der Anmeldung           */
static unsigned vtw[NBOX];              /* VS_TICK je Modul, 2 Bit       */
static unsigned char vt_drv[NVDD];      /* Treiber + 1, 0 = frei         */
static unsigned char vd_any;            /* ein Modul will "alle Ports"   */
unsigned char vd_word;                  /* eins will Worte (VDDF_WORDIO)  */
unsigned char vid_class;                /* Grafikmodul da: 1 CGA, 2 EGA  */
static unsigned char vid_drv;           /* dessen Treiber + 1            */
unsigned char vid_regs[64];             /* VS_VREGS (vgagfx.c raw_out)   */
static unsigned char cb_mod[NBOX];     /* Modul + 1 mit Rueckruf (VS_CBARM) */
#define CS(i)   DRVC_SEL(vt_drv[i] - 1)
#define DS(i)   DRVD_SEL(vt_drv[i] - 1)

static void fcopy(void __far *d, const void __far *s, unsigned n)
{
    unsigned char __far *a = d;
    const unsigned char __far *b = s;
    while (n--)
        *a++ = *b++;
}

static void vdd_flags(void)
{
    unsigned i;
    for (vd_any = vd_word = 0, i = 0; i < NVDD; i++)
        if (vt_drv[i] && (vt[i].flags & VDDF_ANYPORT) && vt[i].io_off) {
            vd_any = 1;
            if (vt[i].flags & VDDF_WORDIO)
                vd_word = 1;
        }
}

/* DH_VDDREG: d = Treiber des Aufrufers */
unsigned __far vdd_reg(int d, unsigned dsel, unsigned bx)
{
    const struct vdd_reg __far *r = MK_FP(dsel, bx);
    unsigned i, k;
    if (d < 0 || r->version != VDD_VERSION || r->size < sizeof(struct vdd_reg))
        return 1;
    for (i = 0; i < NVDD && vt_drv[i]; i++)
        if (vt_drv[i] == d + 1)
            return 1;                   /* schon angemeldet              */
    for (i = 0; i < NVDD && vt_drv[i]; i++)
        ;
    if (i == NVDD)
        return 1;
    if (r->flags & (VDDF_VCGA | VDDF_VEGA)) {  /* Grafikmodul: passt es? */
        k = r->flags & VDDF_VEGA ? 2 : 1;
        if (vid_class || vid_hwclass() != k)
            return 1;
        vid_class = (unsigned char)k;
        vid_drv = (unsigned char)(d + 1);
    }
    fcopy(&vt[i], r, sizeof(struct vdd_reg));
    vt_drv[i] = (unsigned char)(d + 1);
    vdd_flags();
    return 0;
}

/* Treiber d ist weg (entladen oder INIT gescheitert) */
void __far vdd_drop(int d)
{
    unsigned i;
    for (i = 0; i < NVDD; i++)
        if (vt_drv[i] == d + 1)
            vt_drv[i] = 0;
    if (vid_drv == d + 1)
        vid_class = vid_drv = 0;
    for (i = 0; i < NBOX; i++)         /* Rueckrufe: v86.c fragt, findet   */
        if (cb_mod[i] && !vt_drv[cb_mod[i] - 1])    /* niemanden          */
            cb_mod[i] = 0;
    vdd_flags();
}

/* Port, den der Monitor nicht kennt: IN -> Wert, OUT -> 0; VDD_NOTMINE,
   wenn kein Modul ihn nimmt */
unsigned __far vdd_io(int t, unsigned fn, unsigned port, unsigned val, int fgb)
{
    struct vdd_call c;                  /* Kernelstapel (SS = KDATA): das
                                           Modul darf ueber VS_FAPI schlafen */
    unsigned i, r;
    if (!vd_any)
        return VDD_NOTMINE;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].io_off || !(vt[i].flags & VDDF_ANYPORT))
            continue;
        c.fn = fn;
        c.task = (unsigned)t;
        c.port = port;
        c.val = val;
        c.flags = (unsigned)fgb;
        r = vd_call(CS(i), vt[i].io_off, DS(i), KDATA, (unsigned)&c);
        if (r != VDD_NOTMINE)
            return fn == VDD_IN || fn == VDD_INW ? c.val : 0;
    }
    return VDD_NOTMINE;
}

/* 6.7: Wort an einem Port unter 400h (v86.c nur bei vd_word) bzw. Block
   (VDD_INSB..VDD_OUTSW, c.val Anzahl, Puffer c.ds:c.si) an die Module mit
   VDDF_WORDIO -> 1 erledigt (*v: gelesenes Wort), 0 keins */
static unsigned vdd_wcall(int t, struct vdd_call *c, int fgb)
{
    unsigned i;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].io_off || (vt[i].flags & (VDDF_ANYPORT | VDDF_WORDIO))
                                           != (VDDF_ANYPORT | VDDF_WORDIO))
            continue;
        c->task = (unsigned)t;
        c->flags = (unsigned)fgb;
        if (vd_call(CS(i), vt[i].io_off, DS(i), KDATA, (unsigned)c) != VDD_NOTMINE)
            return 1;
    }
    return 0;
}

int __far vdd_word(int t, unsigned fn, unsigned port, unsigned *v, int fgb)
{
    struct vdd_call c;
    c.fn = fn;
    c.port = port;
    c.val = *v;
    if (!vdd_wcall(t, &c, fgb))
        return 0;
    *v = c.val;
    return 1;
}

/* REP INS/OUTS der Box im V86-Modus (op 6Ch-6Fh, pfx Segmentvorsatz,
   w 1/2/4 Byte). Bis 6.6 uebersprang der Monitor sie (nur CX = 0); jetzt
   gehen sie an die Module - in Bloecken an eins mit VDDF_WORDIO, sonst
   einzeln. Ports, die kein Modul nimmt, lesen FFh. */
void __far vdd_sio(struct v86_frame *f, int t, unsigned op, unsigned rep,
                   unsigned pfx, unsigned w, int fgb)
{
    unsigned char b[128];               /* Kernelstapel (SS = KDATA)     */
    struct vdd_call c;
    unsigned short wsv[8];
    unsigned n = rep ? (unsigned)f->ecx : 1, k, j, seg, idx, port = (unsigned)f->edx;
    int in = op < 0x6E, df = (f->r.eflags & 0x400) != 0;

    seg = (unsigned)(in ? f->r.es : pfx == 0x26 ? f->r.es : pfx == 0x2E ? f->r.cs :
                     pfx == 0x36 ? f->r.ss : pfx == 0x64 ? f->r.fs :
                     pfx == 0x65 ? f->r.gs : f->r.ds);
    idx = (unsigned)(in ? f->edi : f->esi);
    win_save(wsv);
    while (n) {
        k = df ? 1 : sizeof(b) / w;     /* rueckwaerts: einzeln          */
        if (k > n)
            k = n;
        if (!df && idx && k > (0U - idx) / w)   /* nicht ueber 64 KB     */
            k = (0U - idx) / w ? (0U - idx) / w : 1;
        if (!in)
            v86_xfer(t, ((unsigned long)seg << 4) + idx, KDATA, (unsigned)b, k * w, 1);
        c.fn = in ? (w == 1 ? VDD_INSB : VDD_INSW) : (w == 1 ? VDD_OUTSB : VDD_OUTSW);
        c.port = port;
        c.val = w == 4 ? k * 2 : k;
        c.ds = KDATA;
        c.si = (unsigned)b;
        if (!vd_word || !vdd_wcall(t, &c, fgb))
            for (j = 0; j < k * w; j += w > 1 ? 2 : 1) {
                unsigned v = in ? 0xFFFF : b[j] | (w > 1 ? b[j + 1] << 8 : 0), r;
                if (w > 1 && vd_word && vdd_word(t, in ? VDD_INW : VDD_OUTW, port, &v, fgb))
                    ;
                else if (in) {
                    r = vdd_io(t, VDD_IN, port, 0, fgb);
                    v = r == VDD_NOTMINE ? 0xFF : r & 0xFF;
                    if (w > 1) {
                        r = vdd_io(t, VDD_IN, port + 1, 0, fgb);
                        v |= (r == VDD_NOTMINE ? 0xFF : r & 0xFF) << 8;
                    }
                } else {
                    vdd_io(t, VDD_OUT, port, v & 0xFF, fgb);
                    if (w > 1)
                        vdd_io(t, VDD_OUT, port + 1, v >> 8, fgb);
                }
                if (in) {
                    b[j] = (unsigned char)v;
                    if (w > 1)
                        b[j + 1] = (unsigned char)(v >> 8);
                }
            }
        if (in)
            v86_xfer(t, ((unsigned long)seg << 4) + idx, KDATA, (unsigned)b, k * w, 0);
        idx += df ? 0U - k * w : k * w;
        n -= k;
    }
    win_restore(wsv);
    if (in)
        *(unsigned short *)&f->edi = idx;
    else
        *(unsigned short *)&f->esi = idx;
    if (rep)
        *(unsigned short *)&f->ecx = 0;
}

/* Interrupt n der Box, den ein Modul angemeldet hat: Register in c (der
   Monitor fuellt und uebernimmt sie) -> 0 erledigt, VDD_NOTMINE */
unsigned __far vdd_int(int t, unsigned n, struct vdd_call *c)
{
    unsigned i, k;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].int_off)
            continue;
        for (k = 0; k < VDD_NINT; k++)
            if (vt[i].ints[k] == n && n)
                break;
        if (k == VDD_NINT)
            continue;
        c->fn = VDD_INT;
        c->task = (unsigned)t;
        c->port = n;
        if (vd_call(CS(i), vt[i].int_off, DS(i), KDATA, (unsigned)c) != VDD_NOTMINE)
            return 0;
    }
    return VDD_NOTMINE;
}

/* Rueckruf der Box faellig? (v86.c, Box hat VS_CBARM) c->val 0 nachsehen,
   1 nehmen -> 0 mit Registern, VDD_NOTMINE */
unsigned __far vdd_cbq(int t, struct vdd_call *c)
{
    unsigned i = cb_mod[t];
    if (!i || !vt_drv[--i] || !vt[i].int_off)
        return VDD_NOTMINE;
    c->fn = VDD_CBQ;
    c->task = (unsigned)t;
    return vd_call(CS(i), vt[i].int_off, DS(i), KDATA, (unsigned)c);
}

/* Ereignis der Box an alle Module (val: VDD_EV_PMHOOK Vektor) */
void __far vdd_event(int t, unsigned ev, unsigned val)
{
    struct vdd_call c;
    unsigned i;
    if ((ev == VDD_EV_CREATE || ev == VDD_EV_DESTROY) && (unsigned)t < NBOX)
        vtw[t] = 0;                     /* v86.c setzt den Takt auch ab   */
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].ev_off)
            continue;
        c.fn = ev;
        c.task = (unsigned)t;
        c.port = 0;
        c.val = val;
        vd_call(CS(i), vt[i].ev_off, DS(i), KDATA, (unsigned)&c);
    }
}

/* Takt an die Module, die ihn wollen (v86.c ruft nur, wenn eins fuer diese
   Box VS_TICK gesetzt hat; IF an) */
void __far vdd_tick(int t, int fgb)
{
    struct vdd_call c;
    unsigned i;
    for (i = 0; i < NVDD; i++) {
        if (!vt_drv[i] || !vt[i].tick_off)
            continue;
        c.fn = VDD_TICK;
        c.task = (unsigned)t;
        c.port = c.val = 0;
        c.flags = (unsigned)fgb;        /* Bit 0: Box vorn               */
        vd_call(CS(i), vt[i].tick_off, DS(i), KDATA, (unsigned)&c);
    }
}

/* DH_VDDSVC: Dienste fuer ein Modul (Auftrag im DS des Moduls). Die
   Felder werden vorher kopiert: VS_FAPI kann schlafen, und das Modul
   kann den Auftrag fuer eine andere Box wiederverwenden. */
unsigned __far vdd_svc(int d, unsigned dsel, unsigned bx)
{
    struct vdd_svc k;                   /* Kopie auf dem Kernelstapel    */
    unsigned short w[8];
    unsigned char vs_buf[VDD_FBUF];     /* Kernelstapel: die FAPI kann
                                           schlafen (Sperre im Treiber
                                           abgegeben), andere Boxen auch */
    unsigned a[3], r, n;
    if (d < 0)
        return 0xFFFF;
    fcopy(&k, MK_FP(dsel, bx), sizeof(k));
    if (k.fn == VS_INFO && k.a1 == VI_VIDEO)    /* auch ohne Box (INIT)  */
        return vid_hwclass();
    if (k.fn == VS_VREGS) {
        if (vid_drv != d + 1)
            return 0xFFFF;
        fcopy(vid_regs, MK_FP(dsel, k.buf), k.len > 64 ? 64 : k.len);
        return 0;
    }
    if (k.task >= NBOX)
        return 0xFFFF;
    if (!k3_on && (k.fn == VS_RD || k.fn == VS_WR || (k.fn >= VS_IRQ &&
        k.fn <= VS_INFO) || k.fn == VS_MOUSE || k.fn == VS_CBARM ||
        (k.fn >= VS_VRES && k.fn <= VS_VMAP)))
        return 0xFFFF;                  /* keine Box (Box-Code nicht da) */
    switch (k.fn) {
    case VS_RD:                         /* Box-Speicher -> Puffer        */
    case VS_WR:                         /* Puffer -> Box-Speicher        */
        if (k.lin >= 0x400000UL || k.len > 0x400000UL - k.lin)
            return 0xFFFF;              /* nur die Seitentabelle pt_box  */
        win_save(w);
        v86_xfer(k.task, k.lin, dsel, k.buf, k.len, k.fn == VS_RD);
        win_restore(w);
        return 0;
    case VS_NBQ:                        /* NetBIOS-Dienst (nbq.c)        */
        if (k.a1 == NBQ_POST)
            return nbq_post(k.task, k.lin, k.a2, k.a3);
        if (k.a1 == NBQ_WAIT)
            return nbq_wait(k.task, k.a2);
        if (k.a1 == NBQ_GONE)
            nbq_gone(k.task);
        if (k.a1 == NBQ_PROG)
            nbq_prog(k.task);
        return 0;
    case VS_AUD:                        /* Ton im Namen der Box          */
        if (k.ffn < 0xFE && (int)k.task != kf_box_ctl(BOX_TASK, 0))
            return 0xFFFF;              /* (der Kernel ordnet Ton dem
                                           laufenden Task zu)            */
        return kf_box_aud(dsel, k.ffn, k.a1, k.a2);
    case VS_FAPI:                       /* im Namen der Box (current)    */
        n = k.len > VDD_FBUF ? VDD_FBUF : k.len;
        a[0] = k.a1;
        a[1] = k.a2;
        a[2] = k.a3;
        if (k.pa >= 1 && k.pa <= 3) {
            fcopy(vs_buf, MK_FP(dsel, k.buf), n);
            a[k.pa - 1] = (unsigned)vs_buf;
        }
        kf_box_ctl(BOX_LOCK, 1);
        r = kf_box_fapi(k.ffn, KDATA, a[0], a[1], a[2]);
        kf_box_ctl(BOX_LOCK, 0);
        if (k.pa >= 1 && k.pa <= 3)
            fcopy(MK_FP(dsel, k.buf), vs_buf, n);
        return r;
    }
    if (k.fn == VS_CBARM) {             /* wer den Rueckruf gesetzt hat  */
        for (n = 0; n < NVDD && vt_drv[n] != d + 1; n++)
            ;
        if (n == NVDD)
            return 0xFFFF;
        cb_mod[k.task] = (unsigned char)(k.a1 || k.a2 ? n + 1 : 0);
    }
    if (k.fn == VS_TICK) {              /* Takt je Modul: setzt VSB.SYS  */
        for (n = 0; n < NVDD && vt_drv[n] != d + 1; n++)   /* ihn beim    */
            ;                           /* Ruecksetzen ab, laeuft der     */
        if (n == NVDD)                  /* von VNE2000.SYS weiter         */
            return 0xFFFF;
        n <<= 1;
        vtw[k.task] = (vtw[k.task] & ~(3U << n)) | ((k.a1 > 2 ? 2U : k.a1) << n);
        k.a1 = vtw[k.task] & 0xAAAAU ? 2 : vtw[k.task] ? 1 : 0;
    }
    if ((k.fn >= VS_PGALLOC && k.fn <= VS_COPY) || (k.fn >= VS_VRES && k.fn <= VS_VMAP) ||
        (k.fn == VS_INFO && k.a1 == VI_ROOM16)) {
        win_save(w);                    /* Speicher (vmem.c)             */
        r = vm_svc(k.task, &k, dsel);
        win_restore(w);
        if (k.fn == VS_PGALLOC)         /* Seitennummer zurueck          */
            fcopy(&((struct vdd_svc __far *)MK_FP(dsel, bx))->lin, &k.lin, 4);
        return r;
    }
    if ((k.fn >= VS_IRQ && k.fn <= VS_INFO) || k.fn == VS_MOUSE || k.fn == VS_CBARM) {
        win_save(w);
        r = v86_vsvc(k.task, &k, dsel);
        win_restore(w);
        return r;
    }
    return 0xFFFF;
}
