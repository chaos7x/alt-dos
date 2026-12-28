/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBPRINT.SYS - USB-Drucker (Druckerklasse 7/1, Protokoll 1 und 2) -
 * AT-DOS 6.9, braucht einen 386, Klassentreiber der USB-DDI 1.0, erster
 * Treiber der Drucker-DDI (include/lptddi.h)
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS, ein Host-Treiber (UHCI.SYS ...), dann
 *              DEVICE=USBPRINT.SYS [/LPT1 | /LPT2 | /LPT3]
 *
 * Jeder Drucker (bis 2) wird beim Stecken der erste LPT-Name ohne
 * Parallelanschluss und verschwindet beim Abziehen wieder. /LPTn gibt dem
 * ersten Drucker genau diesen Namen, auch wenn dort ein Parallelanschluss
 * sitzt (Programme, die nur LPT1 kennen).
 *
 * Der Treiber reicht Daten unveraendert weiter: der Drucker muss PCL,
 * PostScript, ESC/P oder Text selbst verstehen. Was er kann, sagt seine
 * Kennung (IEEE 1284 Device ID, GET_DEVICE_ID, Feld CMD); reine
 * Windows-Drucker (GDI) bekommen einen Hinweis im Protokoll.
 *
 * Ausgabe: je Drucker ein Puffer von 4 KB. LM_WRITE fuellt ihn und schickt
 * ihn ab; nimmt der Drucker nicht alles (Puffer voll, kein Papier), bleibt
 * der Rest stehen und geht beim naechsten Mal zuerst hinaus. Einzelne
 * Zeichen (DOS-Box, INT 17h) werden gesammelt, sonst kostete jedes einen
 * Rahmen (1 ms); LM_CLOSE oder der Nachlauf nach 0,2 s schicken sie ab.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "../include/lptddi.h"

#define NUNIT       2
#define BUFSZ       4096
#define O_TX(u)     ((u) * BUFSZ)
#define O_CTL       (NUNIT * BUFSZ)     /* Status, Kennung (Aufgabe)       */
#define IDSZ        512
#define MEMSZ       (NUNIT * BUFSZ + IDSZ)
#define SMALL       64                  /* bis hierher sammeln             */
#define T_XFER      50                  /* Takte je Auftrag: so lange ist
                                           der Controller hoechstens fuer
                                           andere Geraete belegt           */
#define T_POLL      2                   /* im Nachlauf (wartet ohne Schlaf): */
#define T_POLLN     8                   /* Nachfrage bzw. er nahm zuletzt  */

struct unit {
    unsigned short dev;                 /* Kennung von USBD, 0 = leer      */
    unsigned char  eout, iface;
    unsigned short port;                /* von DH_LPTREG                   */
    unsigned       pos, end;            /* offene Daten im Puffer          */
    unsigned       last;                /* letzter Auftrag (Nachlauf)      */
    unsigned       mps, chunk;          /* Paketgroesse von eout, Bytes je
                                           Auftrag (flush)                 */
    unsigned char  warned;              /* Stoerung schon gemeldet         */
    unsigned char  slow;                /* nahm zuletzt nichts (flush)     */
};
static struct unit un[NUNIT];

static struct idc_ent usbd;
static struct usb_call uc, uca;         /* Aufgabe, Nachlauf               */
static struct usb_req q, qa;
static struct usb_clreg cr;
static struct lpt_reg reg;
static unsigned lpt_ent;
static unsigned msel;
static unsigned long mphys;
static unsigned char busy, booting;     /* busy: eine Aufgabe schlaeft in
                                           einem Auftrag                   */
static unsigned char want;              /* /LPTn                           */
static char line[100];

#define M(o)    ((unsigned char __far *)MK_FP(msel, (o)))

static void say(void)
{
    unsigned n;
    if (booting) {
        dputs(line);
        return;
    }
    for (n = 0; line[n]; n++)
        ;
    devhlp(DH_KLOG, 0, (unsigned)line, n);
}

static unsigned ud(struct usb_call *c, unsigned fn, void __far *p)
{
    c->fn = fn;
    c->arg = 0;
    c->p = p;
    return IDC(&usbd, c);
}

static void clr(void *p, unsigned n)
{
    unsigned char *z = p;
    while (n--)
        *z++ = 0;
}

static struct usb_req *req(struct unit *u, unsigned type, int at)
{
    struct usb_req *r = at ? &qa : &q;
    clr(r, sizeof(*r));
    r->version = USB_DDI_VER;
    r->size = sizeof(*r);
    r->dev = u->dev;
    r->type = (unsigned char)type;
    r->flags = at ? UF_NOSLEEP : 0;
    return r;
}

/* Steuerauftrag an die Schnittstelle, Antwort nach M(O_CTL) -> US_* */
static unsigned ctl(struct unit *u, unsigned rt, unsigned rq, unsigned idx, unsigned len, int at)
{
    struct usb_req *r = req(u, UT_CTRL, at);
    r->ep = (unsigned char)(rt & 0x80);
    r->flags |= UF_SHORTOK;
    r->setup[0] = (unsigned char)rt;
    r->setup[1] = (unsigned char)rq;
    r->setup[4] = (unsigned char)idx;
    r->setup[5] = (unsigned char)(idx >> 8);
    r->setup[6] = (unsigned char)len;
    r->setup[7] = (unsigned char)(len >> 8);
    r->len = len;
    r->buf = mphys + O_CTL;
    r->timeout = 50;
    return ud(at ? &uca : &uc, UD_XFER, r);
}

/* GET_PORT_STATUS -> Bits wie am Parallelanschluss (ohne Bit 7), FFFFh =
   der Drucker antwortet nicht. Manche koennen es nicht (STALL): bereit */
static unsigned status(struct unit *u, int at)
{
    unsigned st = ctl(u, 0xA1, 1, u->iface, 1, at);
    if (st == US_STALL)
        return 0x18;
    if (st != US_OK)
        return 0xFFFF;
    return *M(O_CTL) & 0x38;
}

/* Offenes aus dem Puffer an den Drucker -> US_*; US_TIMEOUT = er nimmt
   gerade nicht mehr, der Rest bleibt stehen.
   Die Auftraege wachsen, solange der Drucker schnell genug abnimmt (chunk).
   Hat er zuletzt nichts genommen (slow), wird erst mit einem einzigen Paket
   nachgefragt: ein Emulator, der das Geraet durchreicht, schickt mehrere
   Pakete im Voraus, und was davon nach der Frist noch ankommt, kaeme sonst
   doppelt. Im Nachlauf nur 512 Byte je Aufruf - er darf nicht schlafen. */
static unsigned flush(unsigned i, int at)
{
    struct unit *u = &un[i];
    struct usb_req *r;
    unsigned st, n;

    while (u->pos < u->end) {
        n = u->end - u->pos;
        if (n > u->chunk)
            n = u->chunk;
        if (at && n > 512)
            n = 512;
        r = req(u, UT_BULK, at);
        r->ep = u->eout;
        r->len = n;
        r->buf = mphys + O_TX(i) + u->pos;
        r->timeout = !at ? T_XFER : u->slow ? T_POLL : T_POLLN;
        u->last = ticks();
        st = ud(at ? &uca : &uc, UD_XFER, r);
        if (!u->dev)
            return US_GONE;
        if (st == US_BUSY)
            return st;
        u->pos += r->actual;
        if (st != US_OK) {
            u->slow = 1;
            u->chunk = u->mps;
            if (st == US_STALL)         /* CLEAR_FEATURE(ENDPOINT_HALT)    */
                ctl(u, 0x02, 1, u->eout, 0, at);
            if (u->pos < u->end)
                return st;
            break;
        }
        u->slow = 0;
        u->warned = 0;
        if ((unsigned)(ticks() - u->last) > T_XFER / 2) {
            if (u->chunk > u->mps)      /* langsam: kuerzere Auftraege     */
                u->chunk >>= 1;
        } else if (u->chunk < BUFSZ)
            u->chunk <<= 1;
        if (at && u->pos < u->end)
            return US_OK;               /* gleich weiter, siehe poll()     */
    }
    u->pos = u->end = 0;
    return US_OK;
}

static char *lptn(char *p, unsigned port)
{
    p = scat(p, "LPT");
    *p++ = (char)('1' + port);
    *p = 0;
    return p;
}

static void meld(unsigned port, const char *s)
{
    scat(lptn(scat(line, "  USB-Drucker "), port), s);
    say();
}

/* nichts ging: liegt es am Papier? -> LS_* */
static unsigned why(struct unit *u, unsigned st)
{
    unsigned s;
    if (st == US_BUSY)
        return LS_BUSY;
    if (st == US_GONE || !u->dev)
        return LS_GONE;
    s = status(u, 0);
    if (!u->dev)
        return LS_GONE;
    if (s != 0xFFFF && ((s & 0x20) || !(s & 0x08))) {
        if (!u->warned)
            meld(u->port, s & 0x20 ? ": kein Papier\n" : ": Drucker meldet einen Fehler\n");
        u->warned = 1;
        return LS_OFFLINE;
    }
    return LS_OK;                       /* rechnet noch: 0 Bytes           */
}

/* Drucker-DDI: Aufruf des Kernels (Aufgabe, darf schlafen) */
static unsigned lpt(void __far *p)
{
    struct lpt_io __far *c = p;
    struct unit *u;
    unsigned char __far *a, __far *b;
    unsigned n, k, st, r;

    if (c->unit >= NUNIT)
        return LS_GONE;
    u = &un[c->unit];
    if (!u->dev)
        return LS_GONE;
    if (c->cmd < LM_WRITE || c->cmd > LM_CLOSE)
        return LS_BAD;
    if (busy)
        return LS_BUSY;
    busy = 1;
    r = LS_OK;
    if (c->cmd == LM_STAT) {
        n = status(u, 0);
        if (n == 0xFFFF)
            r = u->dev ? LS_BUSY : LS_GONE;
        else
            c->stat = n | (u->pos < u->end && u->end - u->pos >= SMALL ? 0 : 0x80);
    } else if (c->cmd == LM_CLOSE)
        flush(c->unit, 0);
    else {
        a = MK_FP(c->sel, c->off);
        b = M(O_TX(c->unit));
        n = c->len;
        if (n > SMALL || u->pos || BUFSZ - u->end < n) {
            st = flush(c->unit, 0);     /* erst, was noch steht            */
            if (st != US_OK) {
                r = why(u, st);
                goto out;
            }
        }
        if (n > BUFSZ - u->end)
            n = BUFSZ - u->end;
        for (k = 0; k < n; k++)
            b[u->end + k] = a[k];
        u->end += n;
        c->count = n;
        u->last = ticks();
        if (c->len > SMALL)             /* Rest bleibt stehen, siehe oben  */
            flush(c->unit, 0);
    }
out:
    busy = 0;
    return r;
}

/* Nachlauf: Gesammeltes hinaus, wenn 0,2 s nichts mehr kam; ein voller
   Drucker wird zweimal je Sekunde gefragt */
static unsigned poll(void __far *p)
{
    unsigned i;
    (void)p;
    if (busy)
        return 0;
    for (i = 0; i < NUNIT; i++)
        if (un[i].dev && un[i].pos < un[i].end &&
            (unsigned)(ticks() - un[i].last) >= (un[i].slow ? 50U : un[i].pos ? 0U : 20U))
            flush(i, 1);
    return 0;
}

/* Feld key (gross, z. B. "MDL") der Kennung ab M(O_CTL + 2), n Bytes, an p
   anhaengen, hoechstens max Zeichen -> neues Ende */
static char *field(char *p, unsigned n, const char *k1, const char *k2, unsigned max)
{
    unsigned char __far *d = M(O_CTL + 2);
    unsigned i = 0, k, w;
    const char *k0;

    while (i < n) {
        while (i < n && (d[i] == ' ' || d[i] == '\r' || d[i] == '\n'))
            i++;
        for (w = 0; w < 2; w++) {
            k0 = w ? k2 : k1;
            for (k = 0; k0[k] && i + k < n && d[i + k] == (unsigned char)k0[k]; k++)
                ;
            if (!k0[k] && i + k < n && d[i + k] == ':') {
                for (i += k + 1; i < n && d[i] != ';' && max; i++, max--)
                    *p++ = d[i] >= ' ' && d[i] < 127 ? d[i] : '?';
                *p = 0;
                return p;
            }
        }
        while (i < n && d[i] != ';')
            i++;
        i++;
    }
    return p;
}

/* kommt s in t vor? */
static int has(const char *t, const char *s)
{
    unsigned k;
    for (; *t; t++) {
        for (k = 0; s[k] && (t[k] == s[k] || (t[k] >= 'a' && t[k] <= 'z' && t[k] - 32 == s[k])); k++)
            ;
        if (!s[k])
            return 1;
    }
    return 0;
}

/* IDC: USBD teilt zu bzw. meldet ab (darf nicht schlafen) */
static unsigned cl(void __far *p)
{
    struct usb_call __far *c = p;
    struct usb_dev __far *d;
    struct unit *u;
    unsigned i, k, n;
    char *e;

    if (c->fn == CL_DETACH) {
        for (i = 0; i < NUNIT; i++)
            if (un[i].dev && un[i].dev == c->arg) {
                un[i].dev = 0;
                devhlp(DH_LPTREG, 0, 0, un[i].port);
                meld(un[i].port, " abgezogen\n");
            }
        return 0;
    }
    if (c->fn != CL_ATTACH)
        return 1;
    d = c->p;
    if (d->proto != 1 && d->proto != 2) /* 1284.4, IPP ueber USB           */
        return 1;
    for (i = 0; i < NUNIT && un[i].dev; i++)
        ;
    if (i == NUNIT)
        return 1;
    u = &un[i];
    clr(u, sizeof(*u));
    for (k = 0; k < d->nep && k < USB_NEP; k++)
        if (d->ep[k].attr == UT_BULK && !(d->ep[k].addr & 0x80) && !u->eout) {
            u->eout = d->ep[k].addr;
            u->mps = u->chunk = d->ep[k].mps;
        }
    if (!u->eout)
        return 1;
    u->iface = d->iface;
    u->dev = d->dev;

    reg.version = LPT_DDI_VER;
    reg.size = sizeof(reg);
    reg.io_off = lpt_ent;
    reg.unit = i;
    reg.want = want;
    u->port = want ? devhlp(DH_LPTREG, 0, (unsigned)&reg, 0) : 0xFFFF;
    if (u->port == 0xFFFF) {            /* belegt: der naechste freie      */
        reg.want = 0;
        u->port = devhlp(DH_LPTREG, 0, (unsigned)&reg, 0);
    }
    if (u->port == 0xFFFF) {
        u->dev = 0;
        scat(line, "  USB-Drucker: LPT1 bis LPT3 sind belegt\n");
        say();
        return 1;
    }

    /* Kennung: 2 Byte Laenge (hohes zuerst), dann "MFG:..;MDL:..;CMD:..;".
       wIndex: Schnittstelle im hohen, Alternative im niedrigen Byte. Ein
       Drucker hinter busy benutzt den Bereich gerade: dann ohne Namen */
    n = 0;
    if (!busy && ctl(u, 0xA1, 0, (unsigned)u->iface << 8, IDSZ, 1) == US_OK && qa.actual > 2) {
        n = ((unsigned)*M(O_CTL) << 8 | *M(O_CTL + 1)) - 2;
        if (n > qa.actual - 2)          /* manche zaehlen falsch           */
            n = qa.actual - 2;
    }
    e = lptn(scat(line, "  USB-Drucker "), u->port);
    if (n) {
        e = scat(e, ": ");
        k = (unsigned)(e - line);
        e = field(e, n, "MFG", "MANUFACTURER", 16);
        if ((unsigned)(e - line) != k)
            *e++ = ' ';
        e = field(e, n, "MDL", "MODEL", 40);
    }
    scat(e, "\n");
    say();
    if (n) {
        line[0] = 0;
        field(line, n, "CMD", "COMMAND SET", sizeof(line) - 1);
        if (line[0] && !has(line, "PCL") && !has(line, "SCRIPT") && !has(line, "ESCP")) {
            scat(line, "  Der Drucker nennt weder PCL noch PostScript (GDI-Drucker?)\n");
            say();
        }
    }
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  USBPRINT.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    want = has_opt(r->args, "/LPT1") ? 1 : has_opt(r->args, "/LPT2") ? 2 :
           has_opt(r->args, "/LPT3") ? 3 : 0;
    msel = devhlp(DH_DMABUF, 0, MEMSZ, (unsigned)&mphys);
    if (!msel) {
        dputs("  USBPRINT.SYS: kein Speicher\n");
        return;
    }
    lpt_ent = fent(1, lpt);
    cr.version = USB_DDI_VER;
    cr.size = sizeof(cr);
    idc_self(&cr.ent, 0, cl);
    cr.cls = 7;
    cr.sub = 1;
    cr.proto = 0xFF;
    cr.vid = cr.pid = 0xFFFF;
    dputs("  USB-Drucker (USBPRINT.SYS) als LPT1 bis LPT3\n");
    booting = 1;
    ud(&uca, UD_CLREG, &cr);
    booting = 0;
    devhlp(DH_POLL, 0, fent(2, poll), 10);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_PRINTER, DRVB_USB, 0, "USB-Drucker", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
