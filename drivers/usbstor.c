/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USBSTOR.SYS - USB-Massenspeicher (Sticks, Kartenleser, Platten)
 * - AT-DOS 6.7, braucht einen 386, Klassentreiber der USB-DDI 1.0
 *
 * CONFIG.SYS:  DEVICE=USBD.SYS, ein Host-Treiber (UHCI.SYS ...), dann
 *              DEVICE=USBSTOR.SYS
 *
 * Bis 6.6 Teil von UHCI.SYS. Vier Wechselplatten-Einheiten
 * (DRV_BS_REMOVABLE | DRV_BS_HOTPLUG): eine Einheit bekommt erst einen
 * Laufwerksbuchstaben, wenn ein Geraet daran haengt. USBD.SYS teilt
 * Schnittstellen der Klasse 08h (SCSI-Befehlssatz 06h, auch 05h/02h,
 * Bulk-Only 50h) zu; FAT12/16/32 haengt der Kernel ein wie beim ZIP,
 * exFAT mit EXFAT.IFS. Ein- und Ausstecken bemerkt USBD; DRV_MEDIA
 * laesst es vorher nachsehen (UD_SCAN).
 *
 * SCSI ueber "USB Mass Storage Class - Bulk-Only Transport" 1.0 (eigener
 * Code): CBW, Daten, CSW; STALL -> CLEAR_FEATURE(HALT), sonst Reset
 * Recovery (21h/FFh). TEST UNIT READY (3Ah = kein Medium, 0204h
 * abwarten), READ CAPACITY (nur 512-Byte-Sektoren), MODE SENSE(6) fuer
 * Schreibschutz, READ(10)/WRITE(10) bis 16 Sektoren, SYNCHRONIZE CACHE,
 * START STOP (LoEj) bei EJECT.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"

#define NUNIT       4
#define MAXN        16                  /* Sektoren je Auftrag            */
#define O_CBW       0x000
#define O_CSW       0x040
#define O_DATA      0x100               /* 512 Byte: SCSI-Antworten        */

struct unit {
    unsigned short dev;                 /* Kennung von USBD, 0 = leer     */
    unsigned char  ein, eout, iface, lun, wp, chg, fresh;
    unsigned char  badres;              /* meldet auch ohne Grund einen Rest */
    unsigned char  slow;                /* antwortete nicht: kurze Frist  */
    unsigned long  blocks;
};
static struct unit un[NUNIT];

static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_clreg cr;
static struct usb_req q;
static unsigned msel;
static unsigned long mphys;
static unsigned long tag = 1;
static unsigned char cdb[12];
static unsigned tmo = 500;              /* Frist der Datenstufe in Takten */
static unsigned char booting;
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

static unsigned ud(unsigned fn, unsigned arg, void __far *p)
{
    uc.fn = fn;
    uc.arg = arg;
    uc.p = p;
    return IDC(&usbd, &uc);
}

static void q_init(struct unit *u, unsigned type, unsigned ep, unsigned long ph, unsigned len)
{
    unsigned char *z = (unsigned char *)&q;
    unsigned i;
    for (i = 0; i < sizeof(q); i++)
        z[i] = 0;
    q.version = USB_DDI_VER;
    q.size = sizeof(q);
    q.dev = u->dev;
    q.type = (unsigned char)type;
    q.ep = (unsigned char)ep;
    q.flags = UF_SHORTOK;
    q.len = len;
    q.buf = ph;
}

static int ctl(struct unit *u, unsigned rt, unsigned rq, unsigned val, unsigned idx)
{
    q_init(u, UT_CTRL, rt & 0x80, 0, 0);
    q.setup[0] = (unsigned char)rt;
    q.setup[1] = (unsigned char)rq;
    q.setup[2] = (unsigned char)val;
    q.setup[4] = (unsigned char)idx;
    return ud(UD_XFER, 0, &q) == US_OK ? 0 : -1;
}

/* Bulk: in = 1 vom Geraet. 0 = ok (auch kurz, q.actual), 1 = STALL,
   2 = Fehler */
static int bulk(struct unit *u, int in, unsigned long ph, unsigned len)
{
    unsigned st;
    q_init(u, UT_BULK, in ? (u->ein | 0x80) : u->eout, ph, len);
    q.timeout = tmo;
    st = ud(UD_XFER, 0, &q);
    return st == US_OK ? 0 : st == US_STALL ? 1 : 2;
}

static void clear_halt(struct unit *u, int in)
{
    ctl(u, 0x02, 1, 0, in ? (u->ein | 0x80) : u->eout);
}

static void reset_rec(struct unit *u)
{
    ctl(u, 0x21, 0xFF, 0, u->iface);    /* Bulk-Only Mass Storage Reset   */
    clear_halt(u, 1);
    clear_halt(u, 0);
}

/* SCSI-Befehl cdb[0..n-1] ueber Bulk-Only. 0 = ok, 1 = CHECK CONDITION,
   2 = Transportfehler. Beim Lesen und Schreiben von Bloecken muessen alle
   Bytes geflossen sein: beim Lesen zaehlt, was wirklich ankam, beim
   Schreiben dazu der Rest, den das Geraet nennt. Den fuellen manche
   Sticks mit Unsinn (Linux fuehrt 48 davon); wer es schon bei INQUIRY oder
   READ CAPACITY tut, obwohl alles da ist, dem wird er nicht geglaubt */
static int scsi(struct unit *u, unsigned n, int in, unsigned long ph, unsigned len)
{
    unsigned char __far *w = M(O_CBW);
    unsigned char __far *s = M(O_CSW);
    unsigned i, got = 0;
    int rc;

    if (!u->dev)
        return 2;
    wl(w, 0x43425355UL);                /* "USBC"                         */
    tag++;
    wl(w + 4, tag);
    wl(w + 8, (unsigned long)len);
    w[12] = len && in ? 0x80 : 0;
    w[13] = u->lun;
    w[14] = (unsigned char)n;
    for (i = 0; i < 16; i++)
        w[15 + i] = (unsigned char)(i < n ? cdb[i] : 0);
    if (bulk(u, 0, mphys + O_CBW, 31)) {
        reset_rec(u);
        return 2;
    }
    if (len) {
        rc = bulk(u, in, ph, len);
        got = q.actual;
        if (rc == 1)
            clear_halt(u, in);
        else if (rc) {
            reset_rec(u);
            return 2;
        }
    }
    s[0] = 0;
    rc = bulk(u, 1, mphys + O_CSW, 13);
    if (rc == 1) {
        clear_halt(u, 1);
        rc = bulk(u, 1, mphys + O_CSW, 13);
    }
    if (rc || rd32(s) != 0x53425355UL || rd32(s + 4) != tag || s[12] > 1) {
        reset_rec(u);
        return 2;
    }
    if (s[12] == 0 && len) {
        i = s[8] | s[9] | s[10] | s[11];
        if (cdb[0] == 0x28 || cdb[0] == 0x2A) {
            if (got != len || (!in && i && !u->badres))
                return 2;
        } else if (i && got == len && (cdb[0] == 0x12 || cdb[0] == 0x25))
            u->badres = 1;
    }
    return s[12];
}

static void cdb_clr(unsigned char op)
{
    unsigned i;
    for (i = 1; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = op;
}

/* REQUEST SENSE -> Schluessel << 8 | ASC */
static unsigned sense(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    cdb_clr(0x03);
    cdb[4] = 18;
    d[2] = d[12] = 0;
    if (scsi(u, 6, 1, mphys + O_DATA, 18))
        return 0;
    return ((d[2] & 15) << 8) | d[12];
}

static unsigned long be32(unsigned char __far *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

/* Bereit? 0 = ja (blocks, wp gesetzt), 1 = kein Medium, 2 = Fehler */
static int ready(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    unsigned k, sk, spin = 0;
    unsigned long n;

    for (k = 0; k < 6; k++) {
        cdb_clr(0x00);                  /* TEST UNIT READY                */
        if (scsi(u, 6, 0, 0, 0) == 0)
            break;
        if (!u->dev)
            return 2;
        sk = sense(u);
        if ((sk >> 8) == 6)
            u->chg = 1;
        else if ((sk >> 8) == 2 && (sk & 0xFF) == 0x3A)
            return 1;
        else if (sk == 0x204 && spin < 20) {
            spin++;
            k--;
            delay(10);
        }
    }
    if (k == 6)
        return 2;
    cdb_clr(0x25);                      /* READ CAPACITY(10)              */
    if (scsi(u, 10, 1, mphys + O_DATA, 8))
        return 2;
    if (be32(d + 4) != 512)             /* nur 512-Byte-Sektoren          */
        return 2;
    n = be32(d) + 1;
    if (u->blocks != n)
        u->chg = 1;
    u->blocks = n;
    cdb_clr(0x1A);                      /* MODE SENSE(6), alle Seiten      */
    cdb[2] = 0x3F;
    cdb[4] = 4;
    d[2] = 0;
    u->wp = scsi(u, 6, 1, mphys + O_DATA, 4) == 0 && (d[2] & 0x80);
    return 0;
}

/* Name aus INQUIRY (Hersteller + Produkt) an p haengen */
static char *inq_name(struct unit *u, char *p)
{
    unsigned char __far *d = M(O_DATA);
    unsigned i, sp = 0;
    cdb_clr(0x12);
    cdb[4] = 36;
    if (scsi(u, 6, 1, mphys + O_DATA, 36))
        return scat(p, "USB-Speicher");
    for (i = 8; i < 32; i++) {
        if (d[i] <= ' ' || d[i] >= 0x7F) {
            sp = 1;
            continue;
        }
        if (sp && *(p - 1) != ' ' && *(p - 1) != ':')
            *p++ = ' ';
        sp = 0;
        *p++ = (char)d[i];
    }
    *p = 0;
    return p;
}

/* erstes Mal bereit: ins Protokoll "USB-Stick n: Name, Groesse" */
static void log_unit(struct unit *u, unsigned n)
{
    char *p = scat(line, "  USB-Speicher ");
    p = udec(p, n + 1);
    p = scat(p, ": ");
    p = inq_name(u, p);
    if (u->blocks) {
        p = scat(p, ", ");
        p = udec(p, (unsigned)(u->blocks >> 11));
        p = scat(p, " MB");
    }
    if (u->wp)
        p = scat(p, ", schreibgesch\x81tzt");
    scat(p, "\n");
    say();
}

/* IDC: USBD teilt zu bzw. meldet ab. Darf nicht schlafen (kann aus dem
   Nachlauf kommen) - SCSI erst bei DRV_MEDIA */
static unsigned cl(void __far *p)
{
    struct usb_call __far *c = p;
    struct usb_dev __far *d;
    unsigned i, k, ei = 0, eo = 0;

    if (c->fn == CL_DETACH) {
        for (i = 0; i < NUNIT; i++)
            if (un[i].dev == c->arg) {
                un[i].dev = 0;
                un[i].chg = 1;
            }
        return 0;
    }
    if (c->fn != CL_ATTACH)
        return 1;
    d = c->p;
    if (d->proto != 0x50 || (d->sub != 6 && d->sub != 5 && d->sub != 2))
        return 1;
    for (k = 0; k < d->nep && k < USB_NEP; k++)
        if (d->ep[k].attr == UT_BULK) {
            if (d->ep[k].addr & 0x80)
                ei = d->ep[k].addr & 15;
            else
                eo = d->ep[k].addr & 15;
        }
    if (!ei || !eo)
        return 1;
    for (i = 0; i < NUNIT && un[i].dev; i++)
        ;
    if (i == NUNIT)
        return 1;
    un[i].ein = (unsigned char)ei;
    un[i].eout = (unsigned char)eo;
    un[i].iface = d->iface;
    un[i].lun = 0;
    un[i].wp = un[i].badres = un[i].slow = 0;
    un[i].blocks = 0;
    un[i].chg = 1;
    un[i].fresh = 1;
    un[i].dev = d->dev;
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned u;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (usbd_find(&usbd)) {
        dputs("  USBSTOR.SYS: USBD.SYS fehlt (DEVICE=USBD.SYS davor)\n");
        return;
    }
    msel = devhlp(DH_DMABUF, 0, 0x400, (unsigned)&mphys);
    if (!msel) {
        dputs("  USBSTOR.SYS: kein Speicher\n");
        return;
    }
    booting = 1;
    cr.version = USB_DDI_VER;
    cr.size = sizeof(cr);
    idc_self(&cr.ent, 0, cl);
    cr.cls = 8;
    cr.sub = cr.proto = 0xFF;
    cr.vid = cr.pid = 0xFFFF;
    ud(UD_CLREG, 0, &cr);               /* gesteckte kommen sofort (cl)   */
    for (u = 0; u < NUNIT; u++) {
        r->blocks[u] = 0;
        if (un[u].dev && ready(&un[u]) == 0) {
            r->blocks[u] = un[u].blocks;
            log_unit(&un[u], u);
            un[u].fresh = 0;
        }
        r->bsize[u] = DRV_BS_REMOVABLE | DRV_BS_HOTPLUG;    /* Buchstabe
                                           nur, wenn ein Geraet steckt     */
        un[u].chg = 0;
    }
    booting = 0;
    dputs("  USB-Massenspeicher (USBSTOR.SYS), 4 Einheiten\n");
    r->units = NUNIT;
    r->count = MAXN | DRV_CNT_WMULTI;   /* auch WRITE bis 16 Sektoren      */
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

static void media(struct drv_req __far *r)
{
    unsigned n = r->unit;
    struct unit *u;
    int rc;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (n >= NUNIT)
        return;
    ud(UD_SCAN, 0, 0);                  /* gesteckt/abgezogen?            */
    u = &un[n];
    if (!u->dev) {
        if (u->chg)
            r->count = 1;
        u->chg = 0;
        r->status = DRV_ERR_NOTREADY;
        return;
    }
    rc = ready(u);
    if (rc == 1) {
        r->status = DRV_ERR_NOTREADY;
        return;
    }
    if (rc)
        return;
    if (u->fresh) {
        u->fresh = 0;
        log_unit(u, n);
    }
    if (u->chg) {
        r->lba = u->blocks;
        r->count = 1;
        u->chg = 0;
    }
    r->status = DRV_OK;
}

static void xfer(struct drv_req __far *r, int write)
{
    unsigned n = r->unit, cnt = r->count ? r->count : 1, k, sk;
    unsigned long l = r->lba, ph = r->buf_phys;
    struct unit *u;
    int rc = 0, rst = 0, bad = 0;

    if (n >= NUNIT) {
        r->status = DRV_ERR_IO;
        return;
    }
    u = &un[n];
    if (!u->dev || u->fresh) {          /* abgezogen bzw. neu: wie der
                                           alte UHCI.SYS "gewechselt",
                                           damit der Kernel sofort abmeldet */
        r->status = u->dev || u->chg ? DRV_ERR_CHANGED : DRV_ERR_NOTREADY;
        return;
    }
    if (write && u->wp) {
        r->status = DRV_ERR_WP;
        return;
    }
    if (cnt > MAXN)
        cnt = MAXN;
    for (k = 0; k < 4; k++) {
        cdb_clr(write ? 0x2A : 0x28);
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[8] = (unsigned char)cnt;
        tmo = u->slow ? 500 : 3000;     /* 30 s: billige Sticks raeumen
                                           zwischendurch lange auf        */
        rc = scsi(u, 10, !write, ph, cnt << 9);
        tmo = 500;
        if (rc == 0) {
            u->slow = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc == 2)
            ud(UD_SCAN, 0, 0);          /* abgezogen? USBD sieht nach      */
        if (!u->dev) {                  /* abgezogen                      */
            u->chg = 1;
            r->status = DRV_ERR_CHANGED;
            return;
        }
        if (rc == 1) {
            sk = sense(u);
            if ((sk >> 8) == 1) {       /* selbst berichtigt: Daten gut   */
                r->status = DRV_OK;
                return;
            }
            if (rst && sk == 0x629)     /* unser eigener Reset            */
                continue;
            if ((sk >> 8) == 6) {
                u->chg = 1;
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if ((sk >> 8) == 7) {
                r->status = DRV_ERR_WP;
                return;
            }
            if (sk == 0x23A) {
                r->status = DRV_ERR_NOTREADY;
                return;
            }
        } else if (++bad == 2 && !rst) {    /* der Reset des Protokolls half
                                           nicht: Anschluss zuruecksetzen */
            rst = 1;
            if (ud(UD_RESET, u->dev, 0) == 0)
                delay(10);
            if (!u->dev || u->fresh) {
                u->chg = 1;
                r->status = DRV_ERR_CHANGED;
                return;
            }
        }
    }
    if (rc == 2)
        u->slow = 1;
    r->status = DRV_ERR_IO;
}

static unsigned flush_all(void)          /* -> Einheiten mit Fehler       */
{
    unsigned n, k, bad = 0;
    for (n = 0; n < NUNIT; n++)
        if (un[n].dev && !un[n].fresh) {
            cdb_clr(0x35);              /* SYNCHRONIZE CACHE (darf fehlen) */
            tmo = un[n].slow ? 500 : 3000;
            k = scsi(&un[n], 10, 0, 0, 0);
            tmo = 500;
            if (k == 1) {
                k = sense(&un[n]) >> 8; /* Medium, Geraet, Abbruch; ohne  */
                if (k == 3 || k == 4 || k == 0x0B)  /* Antwort: manche     */
                    bad |= 1U << n;     /* Sticks vertragen ihn nicht     */
            }
        }
    return bad;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned n;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_USB, DRVF_DMA | DRVF_FLUSH | DRVF_MEDIA |
                     DRVF_EJECT | DRVF_SUSPEND, "USB-Massenspeicher", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_READ:
        xfer(r, 0);
        break;
    case DRV_WRITE:
        xfer(r, 1);
        break;
    case DRV_MEDIA:
        media(r);
        break;
    case DRV_FLUSH:
        r->lba = flush_all();           /* welche Einheiten (drv.h)       */
        r->status = r->lba ? DRV_ERR_IO : DRV_OK;
        break;
    case DRV_EJECT:                     /* Stick darf raus                */
        n = r->unit;
        r->status = DRV_ERR_CMD;
        if (n < NUNIT && un[n].dev) {
            cdb_clr(0x35);
            scsi(&un[n], 10, 0, 0, 0);
            cdb_clr(0x1B);              /* START STOP UNIT, LoEj          */
            cdb[4] = 2;
            scsi(&un[n], 6, 0, 0, 0);
            /* wie "sicher entfernen": USBD schaltet den Anschluss ab, das
               Geraet bleibt weg, bis es abgezogen und neu gesteckt wird */
            if (un[n].dev)
                ud(UD_PORTOFF, un[n].dev, 0);
            un[n].dev = 0;
            un[n].chg = 1;
            r->status = DRV_OK;
        }
        break;
    case DRV_SUSPEND:
        flush_all();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* USBD meldet alles neu an        */
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
