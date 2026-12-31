/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - gemeinsame obere Schicht fuer SCSI-Treiber (AM53C974.SYS,
 * AIC6360.SYS, seit 6.8 BUSLOGIC.SYS, QLOGIC.SYS, AHA1740.SYS, WD33C93.SYS): Geraetesuche, READ/WRITE(10), Wechselplatten, CD-Audio,
 * Auswerfen. Ablauf und Meldungen wie NCR8XX.SYS/AHA154X.SYS.
 *
 * Der Treiber liefert nur run(): einen Befehl (cdb[]) ausfuehren, Daten in
 * den Puffer b_phys (Busmaster) bzw. b_sel:b_off (Port-E/A); die Richtung
 * bestimmt das Ziel ueber die Busphase. Alle Einheiten liegen in einer
 * Sperrgruppe - der Kernel laesst immer nur einen Auftrag in den Treiber,
 * deshalb duerfen cdb[] und der Puffer global sein.
 *
 * Mit SL_HULL (scsihull.h, 6.10) ist id beliebig (Karte, Ziel, LUN): die
 * Huelle sucht selbst und liefert sl_where() (Name in der Meldung) und
 * sl_sense() (die Karte hat die Sense-Daten schon geholt, 0 = nicht).
 *
 * Nur 286-Befehle, mit -zu gebaut: keine Adressen lokaler Variablen.
 */
#ifndef SCSILIB_H
#define SCSILIB_H
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"

#define SCSI_OK     0                   /* wie chip/scsi.h                */
#define SCSI_NODEV  1                   /* Auswahl-Zeitueberschreitung    */
#define SCSI_CHECK  2                   /* Check Condition                */
#define SCSI_FAIL   3
#define SCSI_BUSY   4                   /* gleich noch einmal versuchen   */
#define SCSI_RC(s)  ((s) == 0 ? SCSI_OK : (s) == 2 ? SCSI_CHECK : \
                     (s) == 8 || (s) == 0x28 ? SCSI_BUSY : SCSI_FAIL)
#define SCSI_FULL(op) ((op) == 0x28 || (op) == 0x2A)    /* wie chip/scsi.h */

#define SL_BLOCKS   16                  /* Bloecke je READ/WRITE(10)      */

static unsigned char cdb[12];
static unsigned long b_phys;            /* Datenpuffer, physisch ...      */
static unsigned b_sel, b_off;           /* ... und als Ring-0-Zeiger      */
static unsigned long lin;               /* lineare = physische Basis (DS) */
static unsigned host = 7;               /* eigene SCSI-ID                 */
static unsigned sl_ids = 8;             /* so viele IDs fragen: 16 = Wide,
                                           32 = zwei Kanaele (id >> 4)    */
static char line[128];

/* Treiber: Befehl an Ziel id, len Bytes Daten, Frist in Takten -> SCSI_* */
static int run(unsigned id, unsigned cdblen, unsigned len, unsigned tmo);
#ifdef SL_HULL
static char *sl_where(char *p, unsigned id);
static unsigned sl_sense(void);
#endif

static unsigned target[DRV_MAXUNITS];   /* id fuer run()                  */
static unsigned bsz[DRV_MAXUNITS];
static unsigned char rem[DRV_MAXUNITS]; /* Wechselplatte (INQUIRY RMB)    */
static unsigned char chg[DRV_MAXUNITS]; /* Unit Attention gesehen         */
static unsigned nunits;
static unsigned char sense[18];

static void sl_buf(struct drv_req __far *r)     /* Puffer der Anforderung */
{
    b_phys = r->buf_phys;
    b_sel = r->buf_sel;
    b_off = r->buf_off;
}

static void cdb_op(unsigned char o)
{
    unsigned i;
    for (i = 1; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = o;
}

#ifdef SL_CDBOUT                        /* vor dem Einbinden setzen       */
/* Datenrichtung fuer Karten, die sie vorher wissen wollen: 1 = zum Geraet
   (WRITE, MODE SELECT); alles andere, was hier vorkommt, liest */
static int cdb_out(void)
{
    return cdb[0] == 0x2A || cdb[0] == 0x15 || cdb[0] == 0x55;
}
#endif

static int cmd6(unsigned id, unsigned char o, unsigned char p4, unsigned len, unsigned tmo)
{
    cdb_op(o);
    cdb[4] = p4;
    return run(id, 6, len, tmo);
}

/* REQUEST SENSE: Sense Key << 8 | ASC, 0 = keine Antwort */
static unsigned req_sense(unsigned id)
{
    unsigned long p = b_phys;
    unsigned s = b_sel, o = b_off;
    void __far *f = (void __far *)sense;
    int rc;
#ifdef SL_HULL
    if ((rc = sl_sense()) != 0)
        return rc;
#endif
    sense[2] = sense[12] = 0;
    b_phys = lin + FP_OFF(f);
    b_sel = FP_SEG(f);
    b_off = FP_OFF(f);
    rc = cmd6(id, 0x03, sizeof(sense), sizeof(sense), 300);
    b_phys = p;
    b_sel = s;
    b_off = o;
    return rc == SCSI_OK ? ((sense[2] & 0x0F) << 8) | sense[12] : 0;
}

/* READ CAPACITY -> Sektoren (0 = keine Antwort / nicht 512 Byte). Ueber
   2 TB meldet das Geraet FFFFFFFFh: dann gehen die ersten 2 TB */
static unsigned long capacity(unsigned id)
{
    unsigned char __far *b = MK_FP(b_sel, b_off);
    unsigned long n;
    cdb_op(0x25);
    if (run(id, 10, 8, 300) != SCSI_OK || b[6] != 2 || b[7] != 0)
        return 0;
    n = ((unsigned long)b[0] << 24) | ((unsigned long)b[1] << 16) |
        ((unsigned)b[2] << 8) | b[3];
    return n >= 0xFFFFFFFEUL ? 0xFFFFFFFEUL : n + 1;
}

/* laeuft noch an (2/04h): eine halbe Sekunde schlafen */
static void spin_wait(void)
{
    cli();
    proc_block(0xFFFF, 50);
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
#if !defined(SL_CARDID) && !defined(SL_HULL)  /* die Karte kennt ihre ID selbst  */
/* /ID:n - eigene SCSI-ID */
static void sl_hostid(const char __far *a)
{
    if (!has_opt(a, "/ID:"))
        return;
    for (; *a && !(a[0] == ':' && (a[-1] & 0xDF) == 'D'); a++)
        ;
    if (*a == ':' && a[1] >= '0' && a[1] <= '7')
        host = a[1] - '0';
}
#endif

#if !defined(SL_NOIRQ) && !defined(SL_HULL)   /* reiner Abfragebetrieb           */
/* Ende der Startmeldung: IRQ (k: 0 ok, 1 belegt, 2 /NOIRQ, 3 ungueltig)
   und eigene ID, dann ausgeben */
static void sl_banner(char *p, unsigned irq, unsigned k)
{
    p = scat(p, "h, IRQ ");
    p = udec(p, irq);
    p = scat(p, k == 1 ? " belegt, Abfragebetrieb" : k == 2 ? " nicht benutzt (/NOIRQ)" :
                k == 3 ? " ung\x81ltig, Abfragebetrieb" : "");
    p = scat(p, ", SCSI-ID ");
    p = udec(p, host);
    scat(p, "\n");
    dputs(line);
}
#endif

/* Unit Attention abholen, anlaufen lassen */
static void sl_ready(unsigned id)
{
    unsigned k, spin = 0;
    for (k = 0; k < 4; k++) {
        if (cmd6(id, 0x00, 0, 0, 300) == SCSI_OK)
            return;
        if (req_sense(id) == 0x204 && spin < 20) {
            spin++;
            k--;
            delay(50);
        }
    }
}

/* Ein Geraet fragen und als naechste Einheit melden (r->blocks, bsize):
   0 = da antwortet niemand */
static int sl_probe(struct drv_req __far *r, unsigned id)
{
    unsigned char __far *b = MK_FP(r->buf_sel, r->buf_off);
    unsigned k, n = nunits;
    unsigned char type, rmb;
    unsigned long cap;
    char *p;

    for (k = 0; k < 36; k++)
        b[k] = 0;
    k = cmd6(id, 0x12, 36, 36, 100);        /* INQUIRY                    */
    if (k == SCSI_CHECK) {                  /* manche melden erst den     */
        req_sense(id);                      /* Bus-Reset                  */
        k = cmd6(id, 0x12, 36, 36, 100);
    }
    if (k != SCSI_OK)
        return 0;
    if (b[0] & 0xE0)                        /* 7Fh: diese LUN gibt es nicht */
        return 1;
    type = b[0] & 0x1F;
    rmb = b[1] & 0x80;
    p = scat(line, "  SCSI-ID ");
#ifdef SL_HULL
    p = sl_where(p, id);
#else
    p = udec(p, id & 15);
    if (id > 15)
        p = scat(p, " (Kanal B)");
#endif
    p = scat(p, type == 0 ? (rmb ? ": Wechselplatte " : ": Festplatte ") :
                type == 7 ? ": MO-Laufwerk " : type == 5 ? ": CD-ROM " : ": Ger\x84t ");
    for (k = 8; k < 32; k++)
        *p++ = b[k] >= 32 ? (char)b[k] : ' ';
    while (p[-1] == ' ')
        p--;
    *p = 0;
    if ((type == 0 || type == 7) && n < DRV_MAXUNITS) {
        sl_ready(id);
        cap = capacity(id);
        if (cap || rmb) {
            r->blocks[n] = cap;
            r->bsize[n] = rmb ? 512 | DRV_BS_REMOVABLE : 0;
            bsz[n] = 512;
            rem[n] = rmb ? 1 : 0;
            target[n++] = id;
            if (cap) {
                p = scat(p, ", ");
                if (cap >> 27) {            /* ab 64 GB                   */
                    p = udec(p, (unsigned)(cap >> 21));
                    p = scat(p, " GB");
                } else {
                    p = udec(p, (unsigned)(cap >> 11));
                    p = scat(p, " MB");
                }
            } else
                p = scat(p, " (kein Medium)");
        } else
            p = scat(p, " (nicht bereit)");
    } else if (type == 5 && n < DRV_MAXUNITS) {
        sl_ready(id);
        r->blocks[n] = 0xFFFFFFFFUL;
        r->bsize[n] = 2048;
        bsz[n] = 2048;
        target[n++] = id;
    }
    scat(p, "\n");
    dputs(line);
    nunits = n;
    return 1;
}

static void sl_found(struct drv_req __far *r)       /* Ende der Suche     */
{
    r->units = (unsigned char)nunits;
    r->count = SL_BLOCKS | DRV_CNT_WMULTI | DRV_CNT_CDRUN;
    r->status = nunits ? DRV_OK : DRV_ERR_NODEV;
}

#ifndef SL_HULL
/* Alle IDs fragen, Einheiten melden (r->units, blocks, bsize, status) */
static void sl_scan(struct drv_req __far *r)
{
    unsigned id;
    sl_buf(r);
    nunits = 0;
    for (id = 0; id < sl_ids; id++)
        if ((id & 15) != host)
            sl_probe(r, id);
    sl_found(r);
}
#endif
#pragma code_seg("_TEXT", "CODE")

static void sl_xfer(struct drv_req __far *r, int write)
{
    unsigned u = r->unit, n = r->count == 0 ? 1 : r->count, sk, spin = 0, busy = 0;
    unsigned long l = r->lba;
    int tries, rc;

    r->status = DRV_ERR_IO;
    if (u >= nunits)
        return;
    if (write && bsz[u] != 512) {
        r->status = DRV_ERR_WP;
        return;
    }
    for (tries = 0; tries < 3; tries++) {
        cdb_op(write ? 0x2A : 0x28);        /* WRITE(10) / READ(10)       */
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[8] = (unsigned char)n;
        rc = run(target[u], 10, n << (bsz[u] == 512 ? 9 : 11), SE_TMO(u));
        if (rc == SCSI_BUSY && se_busy(busy++)) {
            tries--;
            continue;
        }
        if (rc == SCSI_OK) {
            se_slow[u] = 0;
            r->status = DRV_OK;
            return;
        }
        if (rc != SCSI_CHECK)
            continue;
        sk = req_sense(target[u]);
        if ((sk >> 8) == 1) {
            se_recov(u, sk, l);
            r->status = DRV_OK;
            return;
        }
        if (rem[u] && (sk >> 8) == 6) {     /* gewechselt: neu einhaengen */
            chg[u] = 1;
            r->status = DRV_ERR_CHANGED;
            return;
        }
        if (sk == 0x23A && (rem[u] || (bsz[u] != 512 && tries > 0))) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;   /* keine CD/kein Medium       */
            return;
        }
        if (bsz[u] != 512 && (sk >> 8) == 5)
            return;                         /* Audiospur (5/64h)          */
        if (sk == 0x204 && spin < 20) {
            spin++;
            tries--;
            spin_wait();
        }
    }
    if (rc == SCSI_FAIL)
        se_slow[u] = 1;
}

/* Wechselplatte: Medium da? gewechselt? (TEST UNIT READY; ein
   Wechsel kommt als Unit Attention 6/28h, kein Medium als 2/3Ah) */
static void sl_media(struct drv_req __far *r)
{
    unsigned u = r->unit, k, sk, spin = 0;
    unsigned long cap;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (u >= nunits || !rem[u])
        return;
    for (k = 0; k < 6; k++) {
        if (cmd6(target[u], 0x00, 0, 0, 300) == SCSI_OK)
            break;
        sk = req_sense(target[u]);
        if ((sk >> 8) == 6)
            chg[u] = 1;
        else if (sk == 0x23A) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;
            return;
        } else if (sk == 0x204 && spin < 20) {
            spin++;
            k--;
            spin_wait();
        }
    }
    if (k == 6)
        return;
    if (chg[u]) {
        if ((cap = capacity(target[u])) == 0)
            return;
        r->lba = cap;
        r->count = 1;
        chg[u] = 0;
    }
    r->status = DRV_OK;
}

/* CD-Audio: Befehl aus cdaudio.h, nach einem Fehler (Unit Attention nach
   Wechsel) einmal wiederholt */
static void sl_cdaudio(struct drv_req __far *r)
{
    unsigned u = r->unit, n, cl, k;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || bsz[u] != 2048 || !(cl = cda_cdb(cdb, r)) || (n = cda_n) > CDA_MAX)
        return;
    r->status = DRV_ERR_IO;
    for (k = 0; k < 2; k++) {
        if (run(target[u], cl, n, 1000) == SCSI_OK) {
            r->status = DRV_OK;
            return;
        }
        req_sense(target[u]);               /* loescht den Zustand        */
        cda_cdb(cdb, r);
    }
}

/* Auswerfen: erst Entnahme erlauben (PREVENT ALLOW 1Eh mit 0), dann
   START STOP UNIT (1Bh) mit LoEj = 1, Start = 0 */
static void sl_eject(struct drv_req __far *r)
{
    unsigned u = r->unit;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || (!rem[u] && bsz[u] == 512))
        return;
    cmd6(target[u], 0x1E, 0, 0, 300);
    r->status = cmd6(target[u], 0x1B, 0x02, 0, 1000) == SCSI_OK ? DRV_OK : DRV_ERR_IO;
    if (bsz[u] == 512)                      /* Iomega-ZIP wirft beim Stop */
        cmd6(target[u], 0x1B, 0x00, 0, 1000);
    chg[u] = 1;
}

#define SYNC_RUN(u)   run(target[u], 10, 0, SE_FLUSH)
#define SYNC_CHECK    SCSI_CHECK
#define SYNC_SENSE(u) req_sense(target[u])
#include "scsisync.h"

#define SL_CAPS (DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | \
                 DRVF_SUSPEND | DRVF_DEINIT)

/* Auftraege, die fuer alle gleich sind; der Rest: DRV_ERR_CMD */
static void sl_strategy(struct drv_req __far *r)
{
    sl_buf(r);
    switch (r->cmd) {
    case DRV_READ:
        sl_xfer(r, 0);
        break;
    case DRV_WRITE:
        sl_xfer(r, 1);
        break;
    case DRV_FLUSH:
        sync_units(r);
        break;
    case DRV_MEDIA:
        sl_media(r);
        break;
    case DRV_CDAUDIO:
        sl_cdaudio(r);
        break;
    case DRV_EJECT:
        sl_eject(r);
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
#endif
