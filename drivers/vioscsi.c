/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VIOSCSI.SYS - Platten, Wechselplatten und CD-ROMs ueber virtio-scsi
 * (QEMU, Proxmox/KVM: "VirtIO SCSI" und "VirtIO SCSI single" - dort die
 * Vorgabe fuer neue VMs) - AT-DOS 6.6, braucht einen 386
 *
 * CONFIG.SYS:  BASEDEV=VIOSCSI.SYS [/NOIRQ]
 *
 * Legacy-Schnittstelle (drivers/virtio.h, Geraet 1AF4:1004) nach der
 * VirtIO-Spezifikation 1.0, Abschnitt 5.6 (nur gelesen, eigene
 * Umsetzung). Je Controller die erste Anfrage-Schlange (Nummer 2; 0 ist
 * die Steuer-, 1 die Ereignisschlange - beide unbenutzt), ein Auftrag
 * zur Zeit, eine Sperrgruppe je Controller ("single": ein Controller je
 * Platte -> Platten arbeiten gleichzeitig). Ein Auftrag ist eine Kette
 * aus Kopf (LUN, CDB), Daten und Antwort (Status, Sense) - das Sense
 * kommt gleich mit, REQUEST SENSE entfaellt.
 *
 * Gesucht wird ueber Ziele 0-15 und je Ziel REPORT LUNS (Proxmox haengt
 * die Platten als LUNs an Ziel 0, QEMU von Hand als Ziele mit LUN 0).
 * SCSI-Teil wie NCR8XX.SYS: READ/WRITE(10) bis 64 Sektoren, CD 2048 Byte
 * nur lesend, Wechselplatten mit DRV_MEDIA (Unit Attention = Wechsel),
 * EJECT, SYNCHRONIZE CACHE bei FLUSH.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"
#define VIO_RESTART
#include "virtio.h"

#define NCTL        DRV_MAXUNITS
#define MAXT        16                  /* Ziele, die wir absuchen       */
#define MAXL        32                  /* LUNs je Ziel aus REPORT LUNS  */
#define REQQ        2                   /* erste Anfrage-Schlange        */
#define CDBSZ       32
#define SENSESZ     96
#define HDR         0                   /* Kopf im Zusatzbereich         */
#define RSP         64                  /* Antwort dahinter              */
#define EV(c)       (0x10 + (c))

#define C_SENSE     20                  /* Konfiguration: sense_size     */
#define C_CDB       24                  /*                cdb_size       */
#define C_MAXT      30                  /*                max_target 16  */
#define C_MAXL      32                  /*                max_lun 32     */

#define R_OK        0
#define R_CHECK     1                   /* CHECK CONDITION, Sense da     */
#define R_FAIL      2                   /* kein Ziel / Fehler            */
#define R_BUSY      5                   /* gleich noch einmal            */
#define R_TIME      3

static struct vq q[NCTL];
static unsigned io[NCTL], iq[NCTL], nctl;
static unsigned char cu[DRV_MAXUNITS], tg[DRV_MAXUNITS], ln[DRV_MAXUNITS];
static unsigned bsz[DRV_MAXUNITS];
static unsigned char rem[DRV_MAXUNITS], chg[DRV_MAXUNITS];
static unsigned nunits;
static volatile unsigned char irq_on;
static unsigned char cdb[12];
static unsigned sk;                     /* Sense Key << 8 | ASC          */
static char line[128];

static void v_irq(unsigned n)
{
    unsigned c;
    for (c = 0; c < nctl; c++)
        if (iq[c] == n && (vio_isr(io[c]) & 1))  /* Lesen quittiert */
            proc_run(EV(c));
}

/* Geraet einstellen und freigeben (Start, nach vio_restart) */
static void conf(unsigned c)
{
    vio_w32(io[c], C_SENSE, SENSESZ);
    vio_w32(io[c], C_CDB, CDBSZ);
    vio_status(io[c], VS_ACK | VS_DRIVER | VS_DOK);
}

/* Auftrag an Controller c, Ziel t, LUN l mit cdb (len Byte): Daten an
   buf/len, out = zum Geraet. -> R_* (sk bei R_CHECK) */
static int run(unsigned c, unsigned t, unsigned l, unsigned cl,
               unsigned long buf, unsigned long len, int out, unsigned to)
{
    struct vq *v = &q[c];
    unsigned char __far *h = MK_FP(v->sel, v->bytes + HDR);
    unsigned char __far *rs = MK_FP(v->sel, v->bytes + RSP);
    unsigned long hp = v->phys + v->bytes;
    static unsigned long dl;            /* (SS ist der Kernelstapel)     */
    unsigned i, t0;
    unsigned char op = cdb[0];          /* cdb[] gilt nur bis zum Schlafen:
                                           anderer Controller            */

    for (i = 0; i < RSP + 12 + 18; i++)
        h[i] = 0;
    h[0] = 1;                           /* LUN-Format: 1, Ziel, 4000h|LUN */
    h[1] = (unsigned char)t;
    h[2] = (unsigned char)(0x40 | (l >> 8));
    h[3] = (unsigned char)l;
    for (i = 0; i < cl; i++)
        h[19 + i] = cdb[i];
    rs[11] = 0xFF;
    vq_desc(v, 0, hp + HDR, 19 + CDBSZ, VD_NEXT, 1);
    if (!len)
        vq_desc(v, 1, hp + RSP, 12 + SENSESZ, VD_WRITE, 0);
    else if (out) {                     /* lesbare Teile vor schreibbaren */
        vq_desc(v, 1, buf, len, VD_NEXT, 2);
        vq_desc(v, 2, hp + RSP, 12 + SENSESZ, VD_WRITE, 0);
    } else {
        vq_desc(v, 1, hp + RSP, 12 + SENSESZ, VD_NEXT | VD_WRITE, 2);
        vq_desc(v, 2, buf, len, VD_WRITE, 0);
    }
    vq_put(v, 0);
    vq_kick(v);
    t0 = ticks();
    for (;;) {
        cli();
        if (VQ_US(v)[1] != v->last) {
            sti();
            break;
        }
        if (irq_on)
            proc_block(EV(c), 2);       /* kehrt mit STI zurueck         */
        else
            sti();
        if ((unsigned)(ticks() - t0) > to) {
            vio_restart(v, 0);
            conf(c);
            return R_TIME;
        }
    }
    vq_get(v, &dl);
    if (rs[11] != 0)                    /* VIRTIO_SCSI_S_OK              */
        return R_FAIL;
    if (rs[10] == 0)                    /* 4-7: so viel fehlt            */
        return (op == 0x28 || op == 0x2A) &&
               (rs[4] | rs[5] | rs[6] | rs[7]) ? R_FAIL : R_OK;
    if (rs[10] == 8 || rs[10] == 0x28)  /* BUSY, TASK SET FULL           */
        return R_BUSY;
    if (rs[10] == 2) {                  /* CHECK CONDITION               */
        sk = ((rs[12 + 2] & 0x0F) << 8) | rs[12 + 12];
        return R_CHECK;
    }
    return R_FAIL;
}

static void cdb6(unsigned char o, unsigned char alloc)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = o;
    cdb[4] = alloc;
}

static unsigned long be32(const unsigned char __far *b)
{
    return ((unsigned long)b[0] << 24) | ((unsigned long)b[1] << 16) |
           ((unsigned)b[2] << 8) | b[3];
}

/* READ CAPACITY -> Sektoren (0 = keine Antwort / nicht 512 Byte) */
static unsigned long capacity(unsigned u, unsigned long phys,
                              unsigned char __far *buf)
{
    unsigned long n;
    unsigned k;
    for (k = 0; k < 12; k++)
        cdb[k] = 0;
    cdb[0] = 0x25;
    if (run(cu[u], tg[u], ln[u], 10, phys, 8, 0, 300) != R_OK ||
        buf[6] != 2 || buf[7] != 0)
        return 0;
    n = be32(buf);
    return n == 0xFFFFFFFFUL ? n : n + 1;   /* ueber 2 TB: die ersten 2 TB */
}

/* TEST UNIT READY bis bereit (Unit Attention abholen) -> R_* */
static int tur(unsigned c, unsigned t, unsigned l)
{
    unsigned k;
    int rc = R_FAIL;
    for (k = 0; k < 4; k++) {
        cdb6(0x00, 0);
        if ((rc = run(c, t, l, 6, 0, 0, 0, 300)) != R_CHECK)
            break;
    }
    return rc;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
/* Einheit c/t/l pruefen und eintragen; buf/bp = Puffer des Kernels */
static void probe(struct drv_req __far *r, unsigned c, unsigned t, unsigned l,
                  unsigned char __far *buf)
{
    unsigned k, n = nunits, typ;
    unsigned long cap;
    char *p;

    cdb6(0x12, 36);                     /* INQUIRY                       */
    if (run(c, t, l, 6, r->buf_phys, 36, 0, 100) != R_OK || (buf[0] >> 5) != 0)
        return;
    typ = buf[0] & 0x1F;
    p = scat(line, "    ");
    if (nctl > 1) {
        p = scat(p, "Controller ");
        p = udec(p, c);
        p = scat(p, ", ");
    }
    p = scat(p, "Ziel ");
    p = udec(p, t);
    p = scat(p, " LUN ");
    p = udec(p, l);
    p = scat(p, typ == 0 ? ((buf[1] & 0x80) ? ": Wechselplatte " : ": Festplatte ") :
                typ == 7 ? ": MO-Laufwerk " : typ == 5 ? ": CD-ROM " : ": Ger\x84t ");
    for (k = 8; k < 32; k++)
        *p++ = buf[k] >= 32 ? (char)buf[k] : ' ';
    while (p[-1] == ' ')
        p--;
    *p = 0;
    if (n >= DRV_MAXUNITS) {
        p = scat(p, " (mehr als 8 Einheiten)");
    } else if (typ == 0 || typ == 7) {
        unsigned char rmb = buf[1] & 0x80;
        cu[n] = (unsigned char)c;
        tg[n] = (unsigned char)t;
        ln[n] = (unsigned char)l;
        tur(c, t, l);
        cap = capacity(n, r->buf_phys, buf);
        if (cap || rmb) {
            r->blocks[n] = cap;
            r->bsize[n] = (rmb ? 512 | DRV_BS_REMOVABLE : 0) | DRV_BS_GROUP(c);
            bsz[n] = 512;
            rem[n] = rmb ? 1 : 0;
            chg[n] = 0;
            nunits++;
            if (!cap)
                p = scat(p, " (kein Medium)");
            else if (cap >> 21) {
                p = scat(p, ", ");
                p = udec(p, (unsigned)(cap >> 21));
                p = scat(p, " GB");
            } else {
                p = scat(p, ", ");
                p = udec(p, (unsigned)(cap >> 11));
                p = scat(p, " MB");
            }
        } else
            p = scat(p, " (nicht bereit)");
    } else if (typ == 5) {
        cu[n] = (unsigned char)c;
        tg[n] = (unsigned char)t;
        ln[n] = (unsigned char)l;
        tur(c, t, l);
        r->blocks[n] = 0xFFFFFFFFUL;
        r->bsize[n] = 2048 | DRV_BS_GROUP(c);
        bsz[n] = 2048;
        rem[n] = 0;
        chg[n] = 0;
        nunits++;
    }
    scat(p, "\n");
    dputs(line);
}

static void scan(struct drv_req __far *r, unsigned c, unsigned maxt, unsigned long maxl)
{
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned t, k, nl, l;
    unsigned long len;
    static unsigned char lun[MAXL];

    for (t = 0; t <= maxt && t < MAXT; t++) {
        for (k = 0; k < 12; k++)        /* REPORT LUNS                   */
            cdb[k] = 0;
        cdb[0] = 0xA0;
        cdb[8] = (8 + 8 * MAXL) >> 8;
        cdb[9] = (unsigned char)(8 + 8 * MAXL);
        k = run(c, t, 0, 12, r->buf_phys, 8 + 8 * MAXL, 0, 100);
        if (k == R_FAIL || k == R_TIME)
            continue;                   /* kein Ziel                     */
        nl = 0;
        if (k == R_OK) {
            len = be32(buf) >> 3;
            for (k = 0; k < len && k < MAXL; k++) {
                l = ((buf[8 + 8 * k] & 0x3F) << 8) | buf[9 + 8 * k];
                if (l <= maxl && l < 256)
                    lun[nl++] = (unsigned char)l;
            }
        } else
            lun[nl++] = 0;              /* kennt REPORT LUNS nicht       */
        for (k = 0; k < nl; k++)
            probe(r, c, t, lun[k], buf);
    }
}

static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, i, k, e, firq = 0, used = 0, maxt;
    unsigned long maxl;
    char *p;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    for (i = 0; nctl < NCTL && (loc = vio_find(0x1004, 0x1048, i)) != 0xFFFF; i++) {
        unsigned c = nctl;
        if (!(io[c] = vio_bar(loc)))
            continue;
        vio_begin(io[c], 0);            /* keine Merkmale noetig         */
        e = vq_setup(io[c], REQQ, &q[c], 256);
        p = scat(line, "  VirtIO-SCSI (PCI ");
        p = hex(p, loc >> 8, 2);
        p = scat(p, ":");
        p = hex(p, (loc >> 3) & 31, 2);
        p = vio_where(p, io[c]);
        if (e) {
            scat(p, e == 1 ? ": Warteschlange zu gro\xE1\n" : ": kein Speicher\n");
            dputs(line);
            vio_status(io[c], VS_FAILED);
            continue;
        }
        maxt = vio_c16(io[c], C_MAXT);
        maxl = vio_c32(io[c], C_MAXL);
        iq[c] = (unsigned)pci_rd(loc, 0x3C) & 0xFF;
        conf(c);
        p = scat(p, ", IRQ ");
        p = udec(p, iq[c]);
        scat(p, "\n");
        dputs(line);
        nctl++;
        scan(r, c, maxt, maxl);
    }
    if (!nctl) {
        dputs("  VIOSCSI.SYS: kein VirtIO-SCSI-Controller gefunden\n");
        return;
    }
    if (!nunits) {
        dputs("  VIOSCSI.SYS: keine Platte und kein CD-ROM am Controller\n");
        for (k = 0; k < nctl; k++)
            vio_status(io[k], 0);
        return;
    }
    /* Interrupts: jeder IRQ einmal (die Routine prueft alle Controller) */
    if (!has_opt(r->args, "/NOIRQ")) {
        for (k = 0; k < nctl; k++) {
            if (!iq[k] || iq[k] >= 16) {
                firq = 1;
                break;
            }
            for (i = 0; i < k && iq[i] != iq[k]; i++)
                ;
            if (i == k && set_irq(iq[k] | IRQ_SHARE, v_irq)) {
                firq = 1;
                break;
            }
            used = k + 1;
        }
        if (firq) {                     /* gemischt geht nicht: alle ab   */
            for (k = 0; k < used; k++) {
                for (i = 0; i < k && iq[i] != iq[k]; i++)
                    ;
                if (i == k)
                    unset_irq(iq[k]);
            }
            dputs("  VIOSCSI.SYS: IRQ belegt, Abfragebetrieb\n");
        } else {
            irq_on = 1;
            for (k = 0; k < nctl; k++)
                vq_irq(&q[k]);
        }
    }
    r->units = (unsigned char)nunits;
    r->count = 16 | DRV_CNT_WMULTI;     /* Bloecke je Auftrag            */
    r->lba = DRV_BIGCNT;
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

static void xfer(int write)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit;
    unsigned long l = r->lba, buf = r->buf_phys;
    unsigned n = r->count == 0 ? 1 : r->count;
    int tries, rc = 0, spin = 0, busy = 0;

    if (u >= nunits) {
        r->status = DRV_ERR_IO;
        return;
    }
    if (write && bsz[u] != 512) {
        r->status = DRV_ERR_WP;
        return;
    }
    if (bsz[u] != 512)
        n = 1;
    if (n > DRV_BIGCNT) {
        r->status = DRV_ERR_IO;
        return;
    }
    for (tries = 0; tries < 3; tries++) {
        unsigned i;
        for (i = 0; i < 12; i++)
            cdb[i] = 0;
        cdb[0] = write ? 0x2A : 0x28;   /* WRITE(10) / READ(10)          */
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[8] = (unsigned char)n;
        rc = run(cu[u], tg[u], ln[u], 10, buf,
                 (unsigned long)n << (bsz[u] == 512 ? 9 : 11), write, SE_TMO(u));
        if (rc == R_BUSY && se_busy(busy++)) {
            tries--;
            continue;
        }
        if (rc == R_CHECK && (sk >> 8) == 1) {
            se_recov(u, sk, l);
            rc = R_OK;
        }
        if (rc == R_OK) {
            se_slow[u] = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc == R_CHECK) {
            if ((sk >> 8) == 7) {       /* DATA PROTECT                  */
                r->status = DRV_ERR_WP;
                return;
            }
            if (rem[u] && (sk >> 8) == 6) {
                chg[u] = 1;             /* gewechselt: neu einhaengen    */
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if (sk == 0x23A && (rem[u] || bsz[u] != 512)) {
                chg[u] = 1;
                r->status = DRV_ERR_NOTREADY;
                return;
            }
            if (sk == 0x204 && spin < 20) {     /* wird gerade bereit    */
                spin++;
                tries--;
                cli();
                proc_block(0xFFFF, 50);
            }
        }
    }
    if (rc != R_CHECK)
        se_slow[u] = 1;
    r->status = DRV_ERR_IO;
}

/* Wechselplatte: Medium da? gewechselt? */
static void media(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, k, spin = 0;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned long cap;
    int rc;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (u >= nunits || !rem[u])
        return;
    for (k = 0; k < 6; k++) {
        cdb6(0x00, 0);
        if ((rc = run(cu[u], tg[u], ln[u], 6, 0, 0, 0, 300)) == R_OK)
            break;
        if (rc != R_CHECK)
            continue;
        if ((sk >> 8) == 6)
            chg[u] = 1;
        else if (sk == 0x23A) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;
            return;
        } else if (sk == 0x204 && spin < 20) {
            spin++;
            k--;
            cli();
            proc_block(0xFFFF, 50);
        }
    }
    if (k == 6)
        return;
    if (chg[u]) {
        if ((cap = capacity(u, r->buf_phys, buf)) == 0)
            return;
        r->lba = cap;
        r->count = 1;
        chg[u] = 0;
    }
    r->status = DRV_OK;
}

/* CD-Audio (DRV_CDAUDIO, 6.6): Befehl aus cdaudio.h, nach einem Fehler
   (Unit Attention nach Wechsel) einmal wiederholt */
static void cd_audio(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, n, cl, k;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || bsz[u] != 2048 || !(cl = cda_cdb(cdb, r)) || (n = cda_n) > CDA_MAX)
        return;
    r->status = DRV_ERR_IO;
    for (k = 0; k < 2; k++) {
        if (run(cu[u], tg[u], ln[u], cl, r->buf_phys, n, 0, 1000) == R_OK) {
            r->status = DRV_OK;
            return;
        }
        cda_cdb(cdb, r);                /* cdb[] kann ein anderer haben  */
    }
}

static void eject(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || (!rem[u] && bsz[u] == 512))
        return;
    cdb6(0x1E, 0);                      /* Entnahme erlauben             */
    run(cu[u], tg[u], ln[u], 6, 0, 0, 0, 300);
    cdb6(0x1B, 0x02);                   /* START STOP: LoEj              */
    r->status = run(cu[u], tg[u], ln[u], 6, 0, 0, 0, 1000) == R_OK ? DRV_OK : DRV_ERR_IO;
    chg[u] = 1;
}

#define SYNC_RUN(u)   run(cu[u], tg[u], ln[u], 10, 0, 0, 0, SE_FLUSH)
#define SYNC_CHECK    R_CHECK
#define SYNC_SENSE(u) sk
#include "scsisync.h"

void strategy(void)
{
    struct drv_req __far *r = REQ;      /* REQ gilt nur bis zum Schlafen  */
    unsigned c;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_PCI, (irq_on ? DRVF_IRQ : 0) | DRVF_DMA |
                     DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | DRVF_DEINIT, "VirtIO-SCSI", io[0], irq_on ? iq[0] : 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_READ:
        xfer(0);
        break;
    case DRV_WRITE:
        xfer(1);
        break;
    case DRV_FLUSH:
        sync_units(r);
        break;
    case DRV_MEDIA:
        media();
        break;
    case DRV_CDAUDIO:
        cd_audio();
        break;
    case DRV_EJECT:
        eject();
        break;
    case DRV_DEINIT:                    /* DEVLOAD /U: Geraete zuruecksetzen */
        for (c = 0; c < nctl; c++)
            vio_status(io[c], 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
