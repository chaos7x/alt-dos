/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VRMAGIC.SYS - Box-Modul der ReelMagic-Nachbildung (docs/REELMAGIC.md)
 *
 * FMPDRV.EXE in der DOS-Box reicht jeden Aufruf des Spiels als Block ueber
 * den Port RM_PORT herein. Das Modul fuehrt die Tabelle der offenen Filme,
 * beantwortet alle Fragen sofort daraus und startet beim ersten Oeffnen den
 * Spieler RMAGIC.EXE; der holt sich den Stand mit RMI_GET und meldet mit
 * RMI_SET, was er gefunden und gespielt hat. Eine Karte im Rechner: eine
 * Box zur Zeit.
 *
 * Verhalten der Aufrufe nachgelesen in RMDOS_API.md, reelmagic_driver.cpp
 * und reelmagic_player.cpp von github.com/jrdennisoss/dosboxrm
 * (GPL-2.0-or-later); Code neu geschrieben.
 */
#include "../drivers/drvlib.h"
#include "../drivers/netlib.h"          /* fent(): ferne Einspruenge      */
#include "../drivers/drvinfo.h"
#include "../include/vdd.h"
#include "../include/fapi_abi.h"
#include "rmagic.h"

#define NHANDLE     16
#define NONE        0xFFFF
#define ALIVE       1000                /* Spieler lebt: Frage vor < 10 s  */

static struct rm_state st;              /* .box = NONE: niemand            */
static unsigned char hnd[NHANDLE + 1];  /* Handle -> Platz + 1             */
static struct rm_play def;              /* Vorgaben (Handle 0)             */
static struct rm_blk blk;
static struct rm_answer ans;
static struct vdd_svc sv;
static struct vdd_reg reg;
static unsigned blkseg, seen, order, cbtype, cbon;
static unsigned char run;               /* Spieler: 1 startet, 2 laeuft    */
static unsigned char busy;              /* Block in Arbeit (Start schlaeft) */
static int opening = -1;                /* Platz, der gerade geoeffnet wird */

static unsigned svc(unsigned fn, unsigned long lin, void *buf, unsigned len)
{
    sv.fn = fn;
    sv.task = st.box;
    sv.lin = lin;
    sv.buf = (unsigned)buf;
    sv.len = len;
    return devhlp(DH_VDDSVC, 0, (unsigned)&sv, 0);
}

static void defaults(void)
{
    def.zorder = 2;                     /* sichtbar, vor dem VGA-Bild      */
    def.alpha = 0;
    def.key = 0x40044041UL;
    def.user = 0;
    def.dw = def.dh = def.dx = def.dy = 0;
}

static void close_all(void)
{
    unsigned i;
    for (i = 0; i < RM_NPLAY; i++)
        st.p[i].used = 0;
    for (i = 0; i <= NHANDLE; i++)
        hnd[i] = 0;
    opening = -1;
}

static void release(void)               /* Karte frei, der Spieler endet   */
{
    close_all();
    st.box = NONE;
    cbon = 0;
}

static struct rm_play *of(unsigned h)
{
    struct rm_play *p;
    if (!h || h > NHANDLE || !hnd[h])
        return 0;
    p = &st.p[hnd[h] - 1];
    return p->used == 2 ? p : 0;
}

/* freie Handles an den Platz s: Strom, Video, Ton (nur, was da ist) */
static unsigned give(unsigned s)
{
    struct rm_play *p = &st.p[s];
    unsigned i, k, n, first = 0;
    for (n = 0, i = 1; i <= NHANDLE; i++)
        n += !hnd[i];
    p->h[0] = p->h[1] = p->h[2] = 0;
    for (k = 0; k < 3; k++) {
        if (!(p->flags & (k == 0 ? RMF_SYSTEM : k == 1 ? RMF_VIDEO : RMF_AUDIO)))
            continue;
        for (i = 1; i <= NHANDLE && hnd[i]; i++)
            ;
        if (i > NHANDLE)
            return 0;
        hnd[i] = (unsigned char)(s + 1);
        p->h[k] = (unsigned char)i;
        if (!first)
            first = i;
    }
    return first;
}

static void drop(unsigned s)
{
    unsigned i;
    st.p[s].used = 0;
    for (i = 1; i <= NHANDLE; i++)
        if (hnd[i] == s + 1)
            hnd[i] = 0;
}

static int dead(void)                   /* Spieler fehlt oder ist weg      */
{
    return !run || (unsigned)ticks() - seen > ALIVE;
}

static unsigned state_of(struct rm_play *p)
{
    unsigned v;
    if (dead())                         /* sonst wartet das Spiel ewig     */
        p->play = 0;
    v = p->play ? 4 : 1;
    if (cbtype == 0x2000 && p->play)
        v |= 0x10;                      /* Return to Zork wartet darauf    */
    return v;
}

static void call(unsigned cmd, unsigned h, unsigned p1)
{
    struct rm_cb *c;
    if (!h || !cbon || blk.ncb == RM_NCB)
        return;
    c = &blk.cb[blk.ncb++];
    c->cmd = cmd;
    c->handle = h;
    c->p1 = p1;
    c->p2 = 0;
}

static void open_film(void)
{
    struct rm_play *p;
    unsigned s, i, g;
    if (opening >= 0) {
        drop(opening);
        opening = -1;
    }
    for (s = 0; s < RM_NPLAY && st.p[s].used; s++)
        ;
    if (s == RM_NPLAY || !blk.path[0])
        return;
    p = &st.p[s];
    g = p->gen;
    for (i = 0; i < sizeof(*p); i++)
        ((unsigned char *)p)[i] = ((unsigned char *)&def)[i];
    for (i = 0; i < sizeof(p->path); i++)
        p->path[i] = blk.path[i];
    p->path[sizeof(p->path) - 1] = 0;
    p->gen = (unsigned char)(g + 1);
    p->used = 1;
    for (i = 0; i < sizeof(st.exe); i++)
        st.exe[i] = blk.exe[i];
    if (dead()) {
        sv.ffn = FAPI_EXECPGM;          /* Spieler starten                 */
        sv.a1 = 0;
        sv.a2 = EXEC_ASYNC;
        sv.a3 = 0;
        sv.pa = 1;
        i = svc(VS_FAPI, 0, blk.exe, sizeof(blk.exe));
        if (i) {
            dputs("VRMAGIC.SYS: RMAGIC.EXE startet nicht\n");
            drop(s);
            return;
        }
        run = 1;
        seen = ticks();
    }
    opening = s;
    blk.st = 1;
}

static void set_param(void)
{
    struct rm_play *p = blk.handle ? of(blk.handle) : &def;
    unsigned long v = blk.p1 | ((unsigned long)blk.p2 << 16), r = 0;
    if (!p)
        return;
    switch (blk.sub) {
    case 0x0208:
        r = p->user;
        p->user = v;
        break;
    case 0x0210:
        r = p->key;
        p->key = v;
        break;
    case 0x040D:
        r = p->alpha;
        p->alpha = (unsigned char)blk.p1;
        break;
    case 0x040E:
        r = p->zorder;
        p->zorder = blk.p1 & 1 ? 1 : blk.p1 & 4 ? 4 : 2;
        break;
    case 0x0409:                        /* Zork und Lord of the Rings: 0x0 */
        break;                          /* bzw. 320x200, ohne Wirkung      */
    case 0x1409:
        p->dw = blk.p1;
        p->dh = blk.p2;
        break;
    case 0x2408:
        p->dx = blk.p1;
        p->dy = blk.p2;
        break;
    }
    blk.rlo = (unsigned)r;
    blk.rhi = (unsigned)(r >> 16);
}

static void get_param(void)
{
    struct rm_play *p = blk.handle ? of(blk.handle) : &def;
    unsigned long r = 0;
    if (!p)
        return;
    switch (blk.sub) {
    case 0x0108:                        /* Speicher der Karte: FMPTEST will
                                           mindestens 32h                  */
        r = 0x32;
        break;
    case 0x0202:
        r = blk.handle ? p->flags & (RMF_AUDIO | RMF_VIDEO) : 0;
        break;
    case 0x0204:
        r = blk.handle ? state_of(p) : 0;
        break;
    case 0x0206:                        /* die Karte zaehlt in 4 KB        */
        r = (p->bytes + 4095) & ~4095UL;
        break;
    case 0x0210:
        r = p->key;
        break;
    case 0x0403:
        r = p->w | ((unsigned long)p->h_ << 16);
        break;
    case 0x040D:
        r = p->alpha;
        break;
    case 0x040E:
        r = p->zorder;
        break;
    }
    blk.rlo = (unsigned)r;
    blk.rhi = (unsigned)(r >> 16);
}

static void command(void)
{
    struct rm_play *p;
    unsigned s;
    blk.rlo = blk.rhi = 0;
    blk.st = blk.ncb = 0;
    switch (blk.cmd) {
    case 0x01:
        open_film();
        break;
    case RMC_POLL:
        if (opening < 0)
            break;
        p = &st.p[opening];
        if (p->used == 1) {
            if (p->flags != 0xFF) {
                blk.st = 1;
                break;
            }
            drop(opening);              /* keine Datei, kein MPEG          */
        } else {
            blk.rlo = give(opening);
            if (!blk.rlo)
                drop(opening);
        }
        opening = -1;
        break;
    case RMC_ABORT:
        if (opening >= 0)
            drop(opening);
        opening = -1;
        break;
    case 0x02:
        p = of(blk.handle);
        if (!p)
            break;
        s = state_of(p);
        call(7, p->h[1], s);
        call(7, p->h[2], s);
        if (p->play)
            call(7, p->h[0], s);
        if (cbtype == 0x2000)
            call(5, p->h[0] ? p->h[0] : p->h[1], 0);
        drop((unsigned)(p - st.p));
        break;
    case 0x03:
        p = of(blk.handle);
        if (!p || p->play)
            break;
        p->mode = (unsigned char)(blk.sub & 15);
        if (p->mode != RMM_STOP && p->mode != RMM_PAUSE && p->mode != RMM_LOOP)
            p->mode = RMM_PAUSE;
        p->play = 1;
        p->cgen++;
        p->order = ++order;
        break;
    case 0x04:
        p = of(blk.handle);
        if (!p || !p->play)
            break;
        s = state_of(p);
        call(7, p->h[2], s);
        call(7, p->h[1], s);
        call(7, p->h[0], s);
        p->play = 0;
        p->mode = RMM_PAUSE;
        break;
    case 0x06:
        p = of(blk.handle);
        if (p && blk.sub == 0x0201) {
            p->seek = blk.p1 | ((unsigned long)blk.p2 << 16);
            p->bytes = p->seek;
            p->sgen++;
        }
        break;
    case 0x09:
        set_param();
        break;
    case 0x0A:
        get_param();
        break;
    case 0x0B:
        cbon = blk.p1 || blk.p2;
        cbtype = blk.sub;
        break;
    case 0x0D:
        release();
        break;
    case 0x0E:
        cbon = cbtype = 0;
        defaults();
        /* fallthrough */
    case RMC_RESET:
        close_all();
        break;
    case RMC_VOL:
        st.vol[0] = (unsigned char)(blk.p1 > 100 ? 100 : blk.p1);
        st.vol[1] = (unsigned char)(blk.p2 > 100 ? 100 : blk.p2);
        break;
    }
}

/* Spiele warten in einer engen Schleife auf das Ende eines Films (0Ah,
   0204h). Ab der vierten Frage in einem Takt gibt die Box ihn ab - die
   Rechenzeit braucht der Spieler. */
static void idle(void)
{
    static unsigned last;
    static unsigned char n;
    unsigned t = (unsigned)ticks();
    if (t != last) {
        last = t;
        n = 0;
    }
    if (++n < 4)
        return;
    n = 0;
    sv.ffn = FAPI_SLEEP;
    sv.a1 = 10;                         /* ms                              */
    sv.a2 = sv.a3 = sv.pa = 0;
    svc(VS_FAPI, 0, 0, 0);
}

static unsigned io_fn(void __far *a)
{
    struct vdd_call __far *c = a;
    unsigned long lin;
    unsigned t = st.box;
    if (c->port != RM_PORT && c->port != RM_PORT + 2)
        return VDD_NOTMINE;
    if (c->fn != VDD_OUTW) {
        if (c->fn == VDD_INW)
            c->val = RM_SIGN;
        else if (c->fn == VDD_IN)
            c->val = 0xFF;
        return 0;
    }
    if (c->port == RM_PORT + 2) {
        blkseg = c->val;
        return 0;
    }
    if (busy)                           /* eine andere Box oeffnet gerade  */
        return 0;
    lin = ((unsigned long)blkseg << 4) + c->val;
    st.box = c->task;
    svc(VS_RD, lin, &blk, sizeof(blk));
    if (t != NONE && t != c->task) {    /* eine andere Box hat die Karte   */
        blk.rlo = blk.rhi = 0;
        blk.st = blk.ncb = 0;
        svc(VS_WR, lin, &blk, sizeof(blk) - sizeof(blk.path) - sizeof(blk.exe));
        st.box = t;
        return 0;
    }
    if (t == NONE && blk.cmd != 0x01 && blk.cmd != 0x09)
        t = 0;                          /* Fragen belegen die Karte nicht  */
    else
        t = 1;
    busy = 1;
    command();
    busy = 0;
    svc(VS_WR, lin, &blk, sizeof(blk) - sizeof(blk.path) - sizeof(blk.exe));
    if (!t)
        st.box = NONE;
    else if (blk.cmd == 0x0A && blk.sub == 0x0204 && blk.rlo & 4)
        idle();
    return 0;
}

static unsigned event(void __far *a)
{
    struct vdd_call __far *c = a;
    unsigned i;
    if (c->task == st.box && (c->fn == VDD_EV_DESTROY || c->fn == VDD_EV_PARK))
        release();
    if (c->task == st.box && c->fn == VDD_EV_PROG && !busy) {
        for (i = 0; i < RM_NPLAY && !st.p[i].used; i++)
            ;
        if (i == RM_NPLAY)              /* neues Programm, kein Film offen: */
            st.box = NONE;              /* auch andere Boxen duerfen heran */
    }
    return 0;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *d = MK_FP(q->sel, q->off);
    struct rm_play *p;
    unsigned i;

    q->status = DRV_OK;
    if (q->fn == RMI_GET) {
        seen = ticks();
        run = st.box == NONE ? 0 : 2;   /* ohne Box endet er jetzt         */
        if (q->len > sizeof(st))
            q->len = sizeof(st);
        for (i = 0; i < q->len; i++)
            d[i] = ((unsigned char *)&st)[i];
        return;
    }
    if (q->fn != RMI_SET || q->len != sizeof(ans)) {
        q->status = DRV_ERR_CMD;
        return;
    }
    for (i = 0; i < sizeof(ans); i++)
        ((unsigned char *)&ans)[i] = d[i];
    if (ans.slot >= RM_NPLAY)
        return;
    p = &st.p[ans.slot];
    if (!p->used || p->gen != ans.gen)
        return;                         /* inzwischen geschlossen          */
    switch (ans.op) {
    case RMA_OPEN:
        if (p->used != 1)
            break;
        if (!ans.flags) {
            p->flags = 0xFF;            /* RMC_POLL meldet den Fehler      */
            break;
        }
        p->flags = ans.flags;
        p->w = ans.w;
        p->h_ = ans.h;
        p->used = 2;
        break;
    case RMA_END:
        if (p->play && p->cgen == ans.cgen)
            p->play = 0;
        /* fallthrough */
    case RMA_POS:
        p->bytes = ans.bytes;
        break;
    }
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    defaults();
    st.box = NONE;
    st.vol[0] = st.vol[1] = 100;
    reg.version = VDD_VERSION;
    reg.size = sizeof(reg);
    scat(reg.name, "VRMAGIC");
    reg.flags = VDDF_ANYPORT;
    reg.io_off = fent(0, io_fn);
    reg.ev_off = fent(1, event);
    if (devhlp(DH_VDDREG, 0, (unsigned)&reg, 0)) {
        dputs("VRMAGIC.SYS: Anmeldung beim Kernel gescheitert\n");
        r->status = DRV_ERR_NODEV;
        return;
    }
    dputs("  ReelMagic (MPEG-Karte) in den DOS-Boxen\n");
    r->units = 0;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;
    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_DEINIT,
                     "ReelMagic (MPEG-Karte) der DOS-Boxen", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_SUSPEND:                   /* APM: keine eigene Hardware      */
    case DRV_RESUME:
    case DRV_DEINIT:
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
