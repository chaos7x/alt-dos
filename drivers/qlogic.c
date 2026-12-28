/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QLOGIC.SYS - PCI-SCSI mit QLogic ISP1020/1040 (QLA1040, PTI, Sun),
 * ISP1080, ISP1240, ISP1280 (Ultra2), ISP10160/12160 (Ultra160) -
 * AT-DOS 6.8
 *
 * CONFIG.SYS:  DEVICE=QLOGIC.SYS [/ID:7] [/NOIRQ]
 *
 * Auf der Karte laeuft ein eigener Prozessor (RISC) mit Firmware im RAM.
 * Der Treiber bringt keine mit (sie ist nicht frei lizenziert), sondern
 * startet die, die das BIOS der Karte beim Einschalten hineingeladen hat -
 * ohne aktives Karten-BIOS geht es also nicht. Deshalb wird auch nur der
 * RISC zurueckgesetzt, nie der ganze Chip: das koennte das RAM kosten.
 * Aus demselben Grund gibt es keine Wiederaufnahme nach dem APM-Schlaf.
 *
 * Auftraege stehen als 64-Byte-Eintraege in einem Ring im Speicher, die
 * Antworten in einem zweiten; Einstellungen gehen ueber acht Mailbox-
 * Register. Bei Check Condition holt die Firmware die Sense-Daten gleich
 * mit, req_sense() bekommt sie aus der Antwort. Zwei Kanaele (1240, 1280,
 * 12160): ID + 16 = Kanal B. Ein Auftrag zur Zeit.
 *
 * Nachgelesen: Linux drivers/scsi/qla1280.c, qla1280.h (Register, Aufbau
 * der Eintraege, Reihenfolge). Nur 286-Befehle.
 */
#define SL_CDBOUT
#include "scsilib.h"

unsigned inpw(unsigned port);
#pragma aux inpw = "in ax,dx" __parm [__dx] __value [__ax] __modify __exact [__ax];
void outpw(unsigned port, unsigned v);
#pragma aux outpw = "out dx,ax" __parm [__dx] [__ax] __modify __exact [];

/* ---- Register (16 Bit) ------------------------------------------------- */
#define ICTRL   0x08
#define ISTAT   0x0A
#define SEMA    0x0C                    /* Bit 0: Mailboxen gehoeren uns  */
#define MBOX(n) (0x70 + ((n) << 1))
#define HCCR    0xC0                    /* Befehle an den RISC            */

#define IC_EN     0x0006                /* PCI + RISC                     */
#define IS_RISC   0x0004
#define HC_RESET  0x1000
#define HC_GO     0x3000
#define HC_SETINT 0x5000                /* Mailbox-Befehl liegt bereit    */
#define HC_CLRINT 0x7000
#define HC_NOBIOS 0x9000                /* RISC laeuft aus dem RAM        */

/* ---- Mailbox-Befehle ---------------------------------------------------- */
#define M_EXEC    0x02
#define M_RDWORD  0x05
#define M_ABOUT   0x08
#define M_REQQ    0x10
#define M_RSPQ    0x11
#define M_BUSRST  0x18
#define M_HOSTID  0x30
#define M_SELTO   0x31
#define M_CLOCK   0x34
#define M_TARGET  0x38
#define MS_OK     0x4000
#define FW_ADDR   0x1000

/* Ziel-Einstellungen: Neuaushandeln nach Fehlern, Sense selbst holen,
   synchron, Wide, Paritaet, Trennen */
#define TP_FLAGS  0xF500
#define TP_SYNC   0x0819                /* Offset 8, 100 ns               */

/* ---- Ring-Eintraege ----------------------------------------------------- */
#define NRING 16                        /* Zweierpotenz                   */
struct entry {
    unsigned char type, count, seq, flags;
    unsigned long handle;
    union {
        struct {                        /* Typ 1                          */
            unsigned char lun, target;
            unsigned cdblen, ctl, rsv, time, nseg;
            unsigned char cdb[12];
            struct { unsigned long addr, len; } seg[4];
        } q;
        struct {                        /* Typ 4                          */
            unsigned char lun, target, mod;
        } m;
        struct {                        /* Typ 3                          */
            unsigned scsi, comp, state, status, time, senselen;
            unsigned long left;
            unsigned rsv[4];
            unsigned char sense[32];
        } r;
    } u;
};
#define E_CMD     1
#define E_STATUS  3
#define E_MARKER  4
#define F_IN      0x0020
#define F_OUT     0x0040
#define CS_OK     0x0000
#define CS_UNDER  0x0015
#define CS_INCOMPL 0x0001               /* u. a. Auswahl ohne Antwort     */
#define CS_TIMEOUT 0x0006
#define SF_TARGET 0x0200                /* Ziel hat geantwortet           */

static unsigned char ringmem[NRING * 64 * 2 + 64];
static struct entry *rq;                /* Auftraege                      */
static volatile struct entry *rs;       /* Antworten                      */
static unsigned rq_in, rs_out, seq;

static unsigned io, irq, ploc, buses = 1, dead;
static volatile unsigned char irq_on, mdone, seen;
static unsigned mb[8];                  /* Mailboxen hin und zurueck      */
static unsigned char keep[18];          /* Sense aus der letzten Antwort  */
static unsigned keep_id = 0xFFFF;
#define EV_DONE 1

/* Interrupt abholen -> 1 = es war einer. Mailbox-Ergebnis nach mb[];
   Antworten im Ring sieht run() selbst nach */
static int collect(void)
{
    unsigned i, v;
    if (!(inpw(io + ISTAT) & IS_RISC))
        return 0;
    if (inpw(io + SEMA) & 1) {
        v = inpw(io + MBOX(0));
        if (v >= 0x4000 && v < 0x8000) {        /* 8xxxh: Ereignis        */
            mb[0] = v;
            for (i = 1; i < 8; i++)
                mb[i] = inpw(io + MBOX(i));
            mdone = 1;
        } else if (v == 0x8002)
            dead = 1;                   /* Firmware abgestuerzt           */
        outpw(io + SEMA, 0);
    }
    outpw(io + HCCR, HC_CLRINT);
    seen = 1;                           /* Antworten stehen im Speicher   */
    return 1;
}

static void ql_irq(unsigned n)
{
    (void)n;
    if (collect())
        proc_run(EV_DONE);
}

/* Mailbox-Befehl mit n Parametern in mb[1..n]; 0 = ok, Antwort in mb[] */
static int mcmd(unsigned op, unsigned n)
{
    unsigned i, t = ticks();
    cli();
    while (collect())                   /* Reste                          */
        ;
    mdone = 0;
    outpw(io + MBOX(0), op);
    for (i = 1; i <= n; i++)
        outpw(io + MBOX(i), mb[i]);
    outpw(io + HCCR, HC_SETINT);
    sti();
    while (!mdone) {
        cli();
        collect();
        sti();
        if ((unsigned)(ticks() - t) > 300)
            return -1;
    }
    return mb[0] == MS_OK ? 0 : -1;
}

static struct entry *new_entry(unsigned char type)
{
    struct entry *e = rq + rq_in;
    unsigned i;
    for (i = 0; i < 64; i++)
        ((unsigned char *)e)[i] = 0;
    e->type = type;
    e->count = 1;
    return e;
}

static void submit(void)
{
    rq_in = (rq_in + 1) & (NRING - 1);
    outpw(io + MBOX(4), rq_in);
}

/* Nach jedem Bus-Reset: die Firmware nimmt je Kanal erst wieder
   Auftraege, wenn dieser Eintrag im Ring steht */
static void marker(void)
{
    unsigned b;
    struct entry *e;
    for (b = 0; b < buses; b++) {
        e = new_entry(E_MARKER);
        e->u.m.target = b ? 0x80 : 0;
        e->u.m.mod = 2;                 /* alle IDs                       */
        submit();
    }
}

/* Firmware starten und einrichten: 0 = ok, 1 keine Firmware, 2 Fehler */
static int fw_start(void)
{
    unsigned i;

    outpw(io + ICTRL, 0);               /* erst, wenn der IRQ belegt ist  */
    outpw(io + HCCR, HC_RESET);
    for (i = 0; i < 100; i++)
        inp(0x80);
    outpw(io + SEMA, 0);
    outpw(io + HCCR, HC_GO);
    outpw(io + HCCR, HC_NOBIOS);
    delay(2);
    outpw(io + HCCR, HC_CLRINT);
    dead = 0;

    /* Kopf der Firmware: ab Wort 5 steht " COPYRIGHT" */
    mb[1] = FW_ADDR + 6;
    if (mcmd(M_RDWORD, 1))
        return 2;
    if (mb[2] != 0x4F50)                /* 'OP'                           */
        return 1;
    mb[1] = FW_ADDR + 7;
    if (mcmd(M_RDWORD, 1) || mb[2] != 0x5952)   /* 'YR'                   */
        return 1;
    mb[1] = FW_ADDR;
    if (mcmd(M_EXEC, 1))
        return 2;
    if (mcmd(M_ABOUT, 0))
        return 2;
    return 0;
}

static int fw_setup(void)
{
    unsigned b, i;
    unsigned long a;

    mb[1] = 40;                         /* MHz; nur bis zum 1240, die     */
    mcmd(M_CLOCK, 1);                   /* anderen lehnen es ab           */
    mb[1] = host;
    if (mcmd(M_HOSTID, 1))
        return 2;
    if (buses > 1) {
        mb[1] = host | 0x80;
        mcmd(M_HOSTID, 1);
    }
    mb[1] = mb[2] = 250;                /* ms, je Kanal                   */
    mcmd(M_SELTO, 2);
    for (b = 0; b < buses; b++)
        for (i = 0; i < 16; i++) {
            mb[1] = ((b << 7) | i) << 8;
            mb[2] = TP_FLAGS;
            mb[3] = TP_SYNC;
            mcmd(M_TARGET, 3);
        }

    rq_in = rs_out = 0;
    for (i = 0; i < NRING; i++)
        rs[i].type = 0;
    a = lin + (unsigned)rs;
    mb[1] = NRING;
    mb[2] = (unsigned)(a >> 16);
    mb[3] = (unsigned)a;
    mb[4] = mb[5] = 0;
    if (mcmd(M_RSPQ, 5))
        return 2;
    a = lin + (unsigned)rq;
    mb[1] = NRING;
    mb[2] = (unsigned)(a >> 16);
    mb[3] = (unsigned)a;
    mb[4] = 0;
    if (mcmd(M_REQQ, 4))
        return 2;
    return 0;
}

static void bus_reset(void)
{
    unsigned b;
    for (b = 0; b < buses; b++) {
        mb[1] = 2;                      /* Sekunden Ruhe                  */
        mb[2] = b;
        mcmd(M_BUSRST, 2);
    }
    delay(200);
    marker();
}

static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo)
{
    struct entry *e;
    volatile struct entry *a;
    unsigned i, t, sc, co, st;
    unsigned char __far *d;

    if (cdb[0] == 0x03 && keep_id == id) {      /* schon mitgeliefert     */
        d = MK_FP(b_sel, b_off);
        for (i = 0; i < len; i++)
            d[i] = i < sizeof(keep) ? keep[i] : 0;
        keep_id = 0xFFFF;
        return SCSI_OK;
    }
    keep_id = 0xFFFF;
    e = new_entry(E_CMD);
    e->handle = ++seq;
    e->u.q.target = (unsigned char)((id & 15) | (id > 15 ? 0x80 : 0));
    e->u.q.cdblen = cdblen;
    e->u.q.ctl = !len ? 0 : cdb_out() ? F_OUT : F_IN;
    e->u.q.time = tmo / 100 + 1;
    for (i = 0; i < cdblen; i++)
        e->u.q.cdb[i] = cdb[i];
    if (len) {
        e->u.q.nseg = 1;
        e->u.q.seg[0].addr = b_phys;
        e->u.q.seg[0].len = len;
    }
    t = ticks();
    seen = 0;
    submit();
    for (i = 0;; ) {
        a = rs + rs_out;
        cli();
        collect();
        if (seen && a->type) {
            sti();
            if (a->type == E_STATUS && (unsigned)a->handle == seq)
                break;
            a->type = 0;                /* Antwort auf einen alten Auftrag */
            rs_out = (rs_out + 1) & (NRING - 1);
            outpw(io + MBOX(5), rs_out);
            continue;
        }
        if (i < 200 || !irq_on) {
            i++;
            sti();
        } else
            proc_block(EV_DONE, 2);     /* kehrt mit STI zurueck          */
        if (dead || (unsigned)(ticks() - t) > tmo + 200)
            goto hang;
    }
    sc = a->u.r.scsi & 0xFF;
    co = a->u.r.comp;
    st = a->u.r.state;
    if (sc == 2 && a->u.r.senselen) {
        for (i = 0; i < sizeof(keep); i++)
            keep[i] = a->u.r.sense[i];
        keep_id = id;
    }
    a->type = 0;
    rs_out = (rs_out + 1) & (NRING - 1);
    outpw(io + MBOX(5), rs_out);
    if (sc == 2)
        return SCSI_CHECK;
    if (co == CS_OK || co == CS_UNDER)
        return sc ? SCSI_RC(sc) : co == CS_UNDER && SCSI_FULL(cdb[0]) ? SCSI_FAIL : SCSI_OK;
    if (co == CS_INCOMPL && !(st & SF_TARGET))
        return SCSI_NODEV;
    if (co == 0x0004)                   /* fremder Bus-Reset              */
        marker();
    else if (co == CS_TIMEOUT)
        bus_reset();
    return SCSI_FAIL;
hang:
    if (fw_start() == 0 && fw_setup() == 0) {
        if (irq_on)
            outpw(io + ICTRL, IC_EN);
        bus_reset();
    }
    return SCSI_FAIL;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static const struct { unsigned dev; unsigned char ch; const char *name; } chips[] = {
    { 0x1020, 1, "1020/1040" }, { 0x1080, 1, "1080" }, { 0x1240, 2, "1240" },
    { 0x1280, 2, "1280" }, { 0x1016, 1, "10160" }, { 0x1216, 2, "12160" }
};
static const char *chip;

/* erste Karte, deren Ports noch frei sind: 0 = ok, 1 keine, 2 belegt */
static int find_card(void)
{
    unsigned k, i, rc = 1;
    unsigned long v;
    for (k = 0; k < sizeof(chips) / sizeof(chips[0]); k++)
        for (i = 0; i < 4; i++) {
            if ((ploc = pci_find(0x1077, chips[k].dev, i)) == 0xFFFF)
                break;
            v = pci_rd(ploc, 0x10);     /* BAR 0: I/O                     */
            if (!(v & 1) || !(v & 0xFFFC))
                continue;
            io = (unsigned)v & 0xFFFC;
            if (claim(RES_IO, io, 0x100)) {
                rc = 2;
                continue;
            }
            chip = chips[k].name;
            buses = chips[k].ch;
            return 0;
        }
    return rc;
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned k;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    lin = r->base;
    sl_hostid(r->args);
    if ((k = find_card()) != 0) {
        dputs(k == 1 ? "  QLOGIC.SYS: kein QLogic ISP1xxx gefunden\n"
                     : "  QLOGIC.SYS: Ports geh\x94ren schon einem anderen Treiber\n");
        return;
    }
    irq = (unsigned)pci_rd(ploc, 0x3C) & 0xFF;
    pci_wr(ploc, 0x04, (unsigned)pci_rd(ploc, 0x04) | 0x0005, 2);
    /* Ringe auf 64 Byte ausrichten (physisch) */
    k = (unsigned)(lin + (unsigned)ringmem) & 63;
    rq = (struct entry *)(ringmem + (k ? 64 - k : 0));
    rs = rq + NRING;
    if ((k = fw_start()) != 0) {
        outpw(io + ICTRL, 0);
        dputs(k == 1 ? "  QLOGIC.SYS: keine Firmware auf der Karte - Karten-BIOS einschalten\n"
                     : "  QLOGIC.SYS: Karte antwortet nicht\n");
        return;
    }
    p = scat(line, "  QLogic ISP");
    p = scat(p, chip);
    p = scat(p, ", Firmware ");
    p = udec(p, mb[1]);
    *p++ = '.';
    if (mb[2] < 10)
        *p++ = '0';
    p = udec(p, mb[2]);
    p = scat(p, " (PCI ");
    p = hex(p, ploc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (ploc >> 3) & 31, 2);
    p = scat(p, ") an ");
    p = hex(p, io, 4);
    if (fw_setup()) {
        outpw(io + ICTRL, 0);
        dputs("  QLOGIC.SYS: Karte antwortet nicht\n");
        return;
    }
    k = irq && irq < 16 ? (has_opt(r->args, "/NOIRQ") ? 2 :
                           set_irq(irq | IRQ_SHARE, ql_irq) ? 1 : 0) : 3;
    irq_on = k == 0;
    if (irq_on)
        outpw(io + ICTRL, IC_EN);       /* ohne: ISTAT zeigt es trotzdem  */
    sl_banner(p, irq, k);
    bus_reset();
    sl_ids = buses * 16;
    sl_scan(r);
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI,
                     (irq_on ? DRVF_IRQ : 0) | DRVF_DMA | (SL_CAPS & ~DRVF_SUSPEND),
                     "QLogic ISP1xxx (SCSI)", io, irq_on ? irq : 0, 0xFF, ploc);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: RISC anhalten, das */
        outpw(io + ICTRL, 0);           /* RAM mit der Firmware bleibt    */
        outpw(io + HCCR, HC_RESET);
        r->status = DRV_OK;
        break;
    default:
        sl_strategy(r);
    }
}
