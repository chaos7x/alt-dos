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
 * Schreibschutz, READ(10)/WRITE(10) bis 64 Sektoren (seit 6.10, vorher 16),
 * SYNCHRONIZE CACHE, START STOP (LoEj) bei EJECT.
 *
 * 32 KB je Auftrag vertraegt jedes Geraet, fuer das Linux eine Grenze kennt
 * (nachgelesen in unusual_devs.h: meist genau 64 Sektoren), bis auf eines
 * (u->max = 8). Wer trotzdem an grossen Auftraegen scheitert, bekommt ab dann
 * nur noch 16 Sektoren, bis er neu gesteckt wird.
 *
 * Ein Geraet, das nicht antwortet, haelt das System nicht auf (6.10): beim
 * ersten Mal wird der Anschluss zurueckgesetzt, beim zweiten gilt es als stumm
 * (u->dead) und wird bis zum Abziehen nicht mehr gefragt. Gefragt wird wie
 * bei Windows und Linux: INQUIRY zuerst, MODE SENSE mit 192 Byte (manche
 * Platten bleiben bei jeder anderen Laenge haengen) und nur einmal je Medium.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "usblib.h"
#include "chip/bot.h"

#define NUNIT       4
#define MAXN        DRV_BIGCNT          /* Sektoren je Auftrag            */
#define SAFEN       16                  /* ... an einem heiklen Geraet    */
#define O_CBW       0x000
#define O_CSW       0x040
#define O_DATA      0x100               /* 512 Byte: SCSI-Antworten        */

struct unit {
    unsigned short dev;                 /* Kennung von USBD, 0 = leer     */
    unsigned char  ein, eout, iface, wp, chg, fresh;
    struct bot     b;
    unsigned char  slow;                /* antwortete nicht: kurze Frist  */
    unsigned char  max;                 /* Sektoren je Auftrag            */
    unsigned char  big;                 /* grosse gescheitert, in Folge   */
    unsigned char  inq;                 /* INQUIRY ist durch, name gilt    */
    unsigned char  mute;                /* so oft ohne Antwort            */
    unsigned char  dead;                /* stumm oder unbrauchbar: nicht
                                           mehr fragen, bis es neu kommt  */
    unsigned char  nowp;                /* vertraegt MODE SENSE nicht     */
    unsigned char  pre;                 /* Vorarbeit erledigt (prepare)   */
    char           name[26];
    unsigned long  blocks;
};
static struct unit un[NUNIT];

static struct idc_ent usbd;
static struct usb_call uc;
static struct usb_clreg cr;
static struct usb_req q;
static unsigned msel;
static unsigned long mphys;
static unsigned char cdb[12];
static unsigned tmo = 500;              /* Frist der Datenstufe in Takten */
static unsigned char booting;
static unsigned char stage;             /* letzter Fehler: 1 Befehl, 2 Daten,
                                           3 Antwort                      */
static char line[120];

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

/* 0 = ok, sonst US_* */
static unsigned ctl(struct unit *u, unsigned rt, unsigned rq, unsigned val, unsigned idx)
{
    q_init(u, UT_CTRL, rt & 0x80, 0, 0);
    q.setup[0] = (unsigned char)rt;
    q.setup[1] = (unsigned char)rq;
    q.setup[2] = (unsigned char)val;
    q.setup[4] = (unsigned char)idx;
    return ud(UD_XFER, 0, &q);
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
    unsigned st = ctl(u, 0x21, 0xFF, 0, u->iface);  /* Bulk-Only Mass
                                           Storage Reset                  */
    if (st != US_OK && st != US_STALL)
        return;                         /* ganz stumm: nicht weiter warten */
    clear_halt(u, 1);
    clear_halt(u, 0);
}

/* SCSI-Befehl cdb[0..n-1] ueber Bulk-Only (chip/bot.h). 0 = ok, 1 = CHECK
   CONDITION, 2 = Transportfehler oder fehlende Sektoren */
static int scsi(struct unit *u, unsigned n, int in, unsigned long ph, unsigned len)
{
    unsigned char __far *s = M(O_CSW);
    unsigned got = 0;
    int rc;

    if (!u->dev)
        return 2;
    bot_cbw(&u->b, M(O_CBW), cdb, (unsigned char)n, (unsigned char)in, len);
    stage = 1;
    if (bulk(u, 0, mphys + O_CBW, BOT_CBW)) {
        reset_rec(u);
        return 2;
    }
    if (len) {
        stage = 2;
        rc = bulk(u, in, ph, len);
        got = q.actual;
        if (rc == 1)
            clear_halt(u, in);
        else if (rc) {
            reset_rec(u);
            return 2;
        }
    }
    stage = 3;
    s[0] = 0;
    rc = bulk(u, 1, mphys + O_CSW, BOT_CSW);
    if (rc == 1) {
        clear_halt(u, 1);
        rc = bulk(u, 1, mphys + O_CSW, BOT_CSW);
    }
    rc = rc || q.actual != BOT_CSW ? BOT_LOST : bot_csw(&u->b, s, (unsigned char)in, len, got);
    if (rc == BOT_LOST)
        reset_rec(u);
    return rc == BOT_SHORT ? 2 : rc;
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

/* Anfang einer Meldung: "  USB-Speicher n: Name" */
static char *who(struct unit *u)
{
    char *p = scat(line, "  USB-Speicher ");
    p = udec(p, (unsigned)(u - un) + 1);
    p = scat(p, ": ");
    return scat(p, u->name[0] ? u->name : "ohne Namen");
}

/* Keine Antwort auf cdb[0]. 0 = Anschluss zurueckgesetzt, noch einmal
   versuchen; 1 = aufgegeben oder abgezogen */
static int silent(struct unit *u)
{
    unsigned char op = cdb[0], sg = stage, n = u->mute + 1;
    char *p;

    ud(UD_SCAN, 0, 0);                  /* abgezogen?                     */
    if (!u->dev)
        return 1;
    if (n <= 2) {                       /* beim zweiten Mal anders        */
        ud(UD_RESET, u->dev, n == 1 ? 0 : URF_ALT);
        if (!u->dev)
            return 1;
        u->mute = n;                    /* auch wenn es neu angemeldet ist */
        u->pre = 1;
        delay(n == 1 ? 30 : 100);       /* manche brauchen zwei Resets und Zeit */
        return 0;
    }
    u->dead = 1;
    u->blocks = 0;
    u->chg = 1;
    p = scat(who(u), " antwortet nicht (Befehl ");
    p = hex(p, op, 2);
    p = scat(p, "h, Schritt ");
    p = udec(p, sg);
    scat(p, "), ausgelassen\n");
    say();
    return 1;
}

/* Vor dem ersten Befehl: Ein Laufwerk, das auch UAS kann (weitere Fassung der
   Schnittstelle), erst zuruecksetzen und warten. In einer VM kommt es vom
   Wirt, der es schon ueber UAS bedient hat, und nimmt sonst nichts an */
static void prepare(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    unsigned i, n;

    u->pre = 1;
    q_init(u, UT_CTRL, 0x80, mphys + O_DATA, 255);
    q.setup[0] = 0x80;
    q.setup[1] = 6;                     /* Konfiguration                  */
    q.setup[3] = 2;
    q.setup[6] = 255;
    if (ud(UD_XFER, 0, &q))
        return;
    n = q.actual;
    for (i = 0; i + 4 <= n && d[i] >= 2; i += d[i])
        if (d[i + 1] == 4 && d[i + 2] == u->iface && d[i + 3]) {
            ud(UD_RESET, u->dev, URF_QUIET);
            u->pre = 1;
            delay(30);
            return;
        }
}

/* INQUIRY: Name (Hersteller + Produkt) nach u->name. 2 = keine Antwort */
static int inquiry(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    unsigned i, sp = 0;
    char *p = u->name;
    int rc;

    cdb_clr(0x12);
    cdb[4] = 36;
    if (u->mute < 2)
        tmo = 200;                      /* beim letzten Mal laenger       */
    rc = scsi(u, 6, 1, mphys + O_DATA, 36);
    tmo = 500;
    if (rc == 2)
        return 2;
    if (rc)
        sense(u);
    for (i = 8; !rc && i < 32; i++) {
        if (d[i] <= ' ' || d[i] >= 0x7F) {
            sp = 1;
            continue;
        }
        if (sp && p != u->name)
            *p++ = ' ';
        sp = 0;
        *p++ = (char)d[i];
    }
    *p = 0;
    u->inq = 1;
    return 0;
}

/* Schreibschutz: MODE SENSE(6), alle Seiten, 192 Byte */
static void protect(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    int rc;

    u->wp = 0;
    if (u->nowp)
        return;
    cdb_clr(0x1A);
    cdb[2] = 0x3F;
    cdb[4] = 192;
    d[2] = 0;
    rc = scsi(u, 6, 1, mphys + O_DATA, 192);
    if (rc == 0)
        u->wp = (d[2] & 0x80) != 0;
    else if (rc == 1)
        sense(u);
    else if (u->dev) {                  /* haengt daran: nie wieder fragen */
        ud(UD_RESET, u->dev, 0);
        u->nowp = 1;
        delay(10);
        cdb_clr(0x00);                  /* meldet jetzt den Reset         */
        if (scsi(u, 6, 0, 0, 0) == 1)
            sense(u);
    }
}

/* Bereit? 0 = ja (blocks, wp gesetzt), 1 = kein Medium, 2 = Fehler */
static int ready(struct unit *u)
{
    unsigned char __far *d = M(O_DATA);
    unsigned k, sk, spin = 0;
    unsigned long n;
    int rc;

    if (u->dead)
        return 2;
    if (!u->pre)
        prepare(u);
    if (!u->dev)
        return 2;
    for (k = 0; k < 6; k++) {
        if (!u->inq && inquiry(u)) {
            if (silent(u))
                return 2;
            continue;
        }
        cdb_clr(0x00);                  /* TEST UNIT READY                */
        rc = scsi(u, 6, 0, 0, 0);
        if (rc == 0)
            break;
        if (!u->dev)
            return 2;
        if (rc == 2) {
            if (silent(u))
                return 2;
            continue;
        }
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
    rc = scsi(u, 10, 1, mphys + O_DATA, 8);
    if (rc) {
        if (rc == 2)
            silent(u);                  /* beim naechsten Mal weiter      */
        else
            sense(u);
        return 2;
    }
    u->mute = 0;
    n = be32(d + 4);
    if (n != 512) {                     /* nur 512-Byte-Sektoren          */
        u->dead = 1;
        scat(udec(scat(who(u), ": Sektoren zu "), (unsigned)n), " Byte gehen nicht\n");
        say();
        return 2;
    }
    n = be32(d) + 1;
    if (u->blocks != n)
        u->chg = 1;
    u->blocks = n;
    if (u->chg)
        protect(u);
    return u->dev ? 0 : 2;
}

/* erstes Mal bereit: ins Protokoll "USB-Speicher n: Name, Groesse" */
static void log_unit(struct unit *u)
{
    char *p = who(u);
    if (u->blocks) {
        p = scat(p, ", ");
        if (u->blocks >> 11 > 9999)
            p = scat(udec(p, (unsigned)(u->blocks >> 21)), " GB");
        else
            p = scat(udec(p, (unsigned)(u->blocks >> 11)), " MB");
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
    un[i].b.lun = 0;
    un[i].wp = un[i].b.badres = un[i].slow = 0;
    un[i].big = un[i].inq = un[i].mute = un[i].dead = un[i].nowp = un[i].pre = 0;
    un[i].name[0] = 0;
    un[i].max = d->vid == 0x04B3 && d->pid == 0x4001 ? 8 : MAXN;   /* IBM RSA2 */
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
            log_unit(&un[u]);
            un[u].fresh = 0;
        }
        r->bsize[u] = DRV_BS_REMOVABLE | DRV_BS_HOTPLUG;    /* Buchstabe
                                           nur, wenn ein Geraet steckt     */
        un[u].chg = 0;
    }
    booting = 0;
    dputs("  USB-Massenspeicher (USBSTOR.SYS), 4 Einheiten\n");
    r->units = NUNIT;
    r->count = SAFEN | DRV_CNT_WMULTI;  /* auch WRITE                      */
    r->lba = DRV_BIGCNT;                /* 32 KB je Auftrag                */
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
    if (rc == 1 || u->dead) {
        r->status = DRV_ERR_NOTREADY;
        return;
    }
    if (rc)
        return;
    if (u->fresh) {
        u->fresh = 0;
        log_unit(u);
    }
    if (u->chg) {
        r->lba = u->blocks;
        r->count = 1;
        u->chg = 0;
    }
    r->status = DRV_OK;
}

/* cnt Sektoren (hoechstens u->max) in einem Befehl -> DRV_*, SPLIT = das
   Geraet vertraegt so viele nicht: mit dem kleineren u->max noch einmal */
#define SPLIT       0xFFFF
static unsigned char rst;               /* Anschluss fuer diesen Auftrag schon
                                           zurueckgesetzt                 */
static unsigned piece(struct unit *u, int write, unsigned long l, unsigned long ph, unsigned cnt)
{
    unsigned k, sk;
    int rc = 0, bad = 0;

    if (!u->dev || u->fresh) {          /* abgezogen bzw. neu: wie der
                                           alte UHCI.SYS "gewechselt",
                                           damit der Kernel sofort abmeldet */
        return u->dev || u->chg ? DRV_ERR_CHANGED : DRV_ERR_NOTREADY;
    }
    if (u->dead)
        return DRV_ERR_NOTREADY;
    if (write && u->wp) {
        return DRV_ERR_WP;
    }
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
            if (cnt > SAFEN)
                u->big = 0;
            return DRV_OK;
        }
        if (rc == 2)
            ud(UD_SCAN, 0, 0);          /* abgezogen? USBD sieht nach      */
        if (!u->dev) {                  /* abgezogen                      */
            u->chg = 1;
            return DRV_ERR_CHANGED;
        }
        if (rc == 1) {
            sk = sense(u);
            if ((sk >> 8) == 1) {       /* selbst berichtigt: Daten gut   */
                return DRV_OK;
            }
            if (rst && sk == 0x629)     /* unser eigener Reset            */
                continue;
            if ((sk >> 8) == 6) {
                u->chg = 1;
                return DRV_ERR_CHANGED;
            }
            if ((sk >> 8) == 7) {
                return DRV_ERR_WP;
            }
            if ((sk >> 8) == 5 && cnt > SAFEN) {    /* Befehl abgelehnt    */
                u->max = SAFEN;
                return SPLIT;
            }
            if (sk == 0x23A) {
                return DRV_ERR_NOTREADY;
            }
        } else if (++bad == 2 && !rst) {    /* der Reset des Protokolls half
                                           nicht: Anschluss zuruecksetzen */
            rst = 1;
            if (ud(UD_RESET, u->dev, 0) == 0)
                delay(10);
            if (!u->dev || u->fresh) {
                u->chg = 1;
                return DRV_ERR_CHANGED;
            }
        }
        if (rc == 2 && cnt > SAFEN && ++u->big == 2) {
            u->max = SAFEN;
            return SPLIT;
        }
    }
    if (rc == 2)
        u->slow = 1;
    return DRV_ERR_IO;
}

static void xfer(struct drv_req __far *r, int write)
{
    unsigned cnt = r->count ? r->count : 1, n, st;
    unsigned long l = r->lba, ph = r->buf_phys;
    struct unit *u;

    r->status = DRV_ERR_IO;
    if (r->unit >= NUNIT || cnt > MAXN)
        return;
    u = &un[r->unit];
    rst = 0;
    while (cnt) {
        n = cnt < u->max ? cnt : u->max;
        st = piece(u, write, l, ph, n);
        if (st == SPLIT)
            continue;
        if (st != DRV_OK) {
            r->status = st;
            return;
        }
        cnt -= n;
        l += n;
        ph += (unsigned long)n << 9;
    }
    r->status = DRV_OK;
}

static unsigned flush_all(void)          /* -> Einheiten mit Fehler       */
{
    unsigned n, k, bad = 0;
    for (n = 0; n < NUNIT; n++)
        if (un[n].dev && !un[n].fresh && !un[n].dead) {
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
            if (!un[n].dead) {
                cdb_clr(0x35);
                scsi(&un[n], 10, 0, 0, 0);
                cdb_clr(0x1B);          /* START STOP UNIT, LoEj          */
                cdb[4] = 2;
                scsi(&un[n], 6, 0, 0, 0);
            }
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
