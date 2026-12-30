/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NCR5380.SYS - SCSI-Karten mit NCR 5380 / 53C400 (ISA, ohne Busmaster)
 *
 * Diese Fassung kennt den Trantor T130B (53C400, I/O-Ports 350h, 340h,
 * 250h oder 240h; die 5380-Register liegen ab Basis+8). Befehl, Status
 * und Meldungen laufen per PIO (jedes Byte mit dem REQ/ACK-Handshake des
 * 5380), Daten in Vielfachen von 128 Byte im Blockbetrieb des 53C400: Der
 * Chip macht den Handshake selbst, der Treiber holt bzw. fuellt nur seinen
 * 128-Byte-Puffer (Basis+4) am Stueck. Steuerregister Basis+0 (Bit 6 =
 * Richtung lesen; Status Bit 2 = Puffer nicht bereit, Bit 7 = 5380
 * erreichbar), Blockzaehler Basis+1. Scheitert der Blockbetrieb, schaltet
 * der Treiber auf PIO zurueck (Meldung); /PIO erzwingt PIO. Laesst ein
 * Geraet auf sich warten (Platte sucht, CD laeuft an), schlaeft der Task
 * kurz (ProcBlock mit Frist), andere laufen weiter.
 *
 * Seit 6.8 auch Karten mit Registern im 16-KB-Fenster des Karten-BIOS
 * (C800h-DC00h), eingeblendet wird per DH_PHYSMAP nur die eine Seite mit
 * den Registern:
 *   53C400 (Longshine LCS-6821N, Rancho RT1000B, Corel LS2000, Trantor
 *   T130): 5380 bei 3880h, Puffer 3900h (128 Byte), Steuerung 3980h,
 *   Blockzaehler 3981h
 *   Trantor T128 (5380 mit eigener Logik): Steuerung 1C00h, Status 1C20h
 *   (Bit 2 = 512 Byte bereit, Bit 1 = Zeit abgelaufen), 5380 bei 1D00h,
 *   jedes Register 32 Byte breit, Daten 1E00h-1FFFh
 * Anordnung nachgelesen in Linux (g_NCR5380.c, t128.c) und 86Box, Code
 * eigen.
 *
 * Erkennung, erst lesen: Ein freier Port liefert FFh. Beim 5380 sind im
 * Moduswert Bit 6 (Zielmodus) und im Zielbefehlsregister die Bits 4-6
 * gelesen 0. Erst dann dient das Zielbefehlsregister als Probe: Es wirkt
 * nur im Zielmodus auf den Bus, als Initiator ist Schreiben harmlos.
 * Im Speicher koennte dort RAM einer anderen Karte liegen: geschrieben wird
 * erst, wenn alle Register zu einem ruhenden 5380 passen, und "Phase
 * passt" muss dem Zielbefehlsregister folgen.
 * DEVICE=NCR5380.SYS /P:340 prueft nur diesen Port, /M:D800 nur dieses
 * Fenster.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"
#include "scsierr.h"

/* 5380-Register (ab Basis+8 beim T130B) */
#define R_CSD   0                       /* lesen: Daten auf dem Bus     */
#define R_ODR   0                       /* schreiben: Ausgabedaten      */
#define R_ICR   1                       /* Initiator-Befehl             */
#define R_MR    2                       /* Modus                        */
#define R_TCR   3                       /* Zielbefehl (Phase)           */
#define R_CSBS  4                       /* lesen: Busleitungen          */
#define R_BSR   5                       /* lesen: Bus und Status        */
#define R_RPI   7                       /* lesen: Paritaet/IRQ loeschen */

#define ICR_RST   0x80
#define ICR_AIP   0x40                  /* Arbitrierung laeuft          */
#define ICR_LA    0x20                  /* Arbitrierung verloren        */
#define ICR_ACK   0x10
#define ICR_BSY   0x08
#define ICR_SEL   0x04
#define ICR_ATN   0x02
#define ICR_DBUS  0x01                  /* Daten auf den Bus legen      */
#define MR_ARB    0x01
#define MR_PAR    0x20                  /* Paritaet pruefen             */
#define MR_DMA    0x02
#define MR_MBSY   0x04                  /* BSY ueberwachen              */
#define R_SDS     5                     /* schreiben: DMA senden starten */
#define R_SDIR    7                     /* schreiben: DMA empfangen starten */

/* 53C400 (T130B: ab Basis+0) */
#define C4_CTL    0                     /* Steuerung / Status           */
#define C4_BLK    1                     /* Blockzaehler (je 128 Byte)   */
#define C4_BUF    4                     /* Puffer                       */
#define C4_DIR    0x40                  /* Richtung: zum Rechner        */
#define C4_NRDY   0x04                  /* Puffer nicht bereit          */
#define C4_5380   0x80                  /* 5380-Register erreichbar     */
/* Trantor T128 (ab Fenster + 1C00h) */
#define T1_STAT   0x20                  /* Status                       */
#define T1_RDY    0x04                  /* 512 Byte bereit              */
#define T1_TIM    0x02                  /* Zeit abgelaufen              */
#define T1_CLR    0x02                  /* Steuerung: das loeschen      */
#define CS_RST    0x80
#define CS_BSY    0x40
#define CS_REQ    0x20
#define CS_SEL    0x02
#define BSR_PERR  0x20                  /* Paritaetsfehler, bis R_RPI   */
#define BSR_PHSM  0x08                  /* Phase passt                  */

/* Phasen (MSG C/D I/O, wie TCR Bit 2..0) */
#define PH_DATAOUT  0
#define PH_DATAIN   1
#define PH_CMD      2
#define PH_STATUS   3
#define PH_MSGOUT   6
#define PH_MSGIN    7

#define HOST_ID     7

static const unsigned t130b_ports[] = { 0x350, 0x340, 0x250, 0x240 };

static unsigned base, r5;               /* Kartenbasis, 5380-Register   */
static unsigned msel;                   /* Speicherfenster, 0 = Ports   */
static unsigned rbuf;                   /* Puffer (Port bzw. Stelle)    */
static unsigned char rsh;               /* Registerabstand (T128: 5)    */
static unsigned bsize;                  /* Block: 128, T128 512 Byte    */
static unsigned mseg;                   /* Fenster (Segment)            */
static unsigned char mr = MR_PAR;       /* Grundwert, /NOPAR: 0         */
static unsigned char perr;              /* Paritaetsfehler im Befehl    */
static unsigned char blockmode;         /* 53C400-Puffer benutzen       */
static unsigned char target[DRV_MAXUNITS];
static unsigned bsz[DRV_MAXUNITS];
static unsigned char rem[DRV_MAXUNITS]; /* Wechselplatte (INQUIRY RMB)  */
static unsigned char chg[DRV_MAXUNITS]; /* Unit Attention gesehen       */
static unsigned nunits;
static char line[128];
static unsigned char cdb[12];


#define MREG(o)     (*(volatile unsigned char __far *)MK_FP(msel, o))
#define T128        (rsh != 0)

/* Register der Karte: Port oder Stelle im Speicherfenster */
static unsigned char rd(unsigned o)
{
    return msel ? MREG(o) : (unsigned char)inp(o);
}
static void wr(unsigned o, unsigned char v)
{
    if (msel)
        MREG(o) = v;
    else
        outp(o, v);
}
#define IN(r)       rd(r5 + ((r) << rsh))
#define OUT(r, v)   wr(r5 + ((r) << rsh), (unsigned char)(v))

static void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__di __si __cx];

/* kurz warten, dann schlafen: bis (CSBS & m) == v; t Takte; 0 = ok */
static int wait_bus(unsigned char m, unsigned char v, unsigned t)
{
    unsigned start = ticks(), spin;
    for (;;) {
        for (spin = 0; spin < 2000; spin++)
            if ((IN(R_CSBS) & m) == v)
                return 0;
        if ((unsigned)(ticks() - start) > t)
            return -1;
        cli();
        proc_block(0xFFFF, 1);          /* niemand weckt: 1 Takt schlafen */
    }
}

/* Lesen: sieht base wie ein T130B aus? */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int looks_like_t130b(unsigned b)
{
    unsigned r = b + 8;
    unsigned char mr = inp(r + R_MR), tcr = inp(r + R_TCR);
    unsigned char cs = inp(r + R_CSBS), bs = inp(r + R_BSR);

    if (mr == 0xFF || tcr == 0xFF || cs == 0xFF || bs == 0xFF)
        return 0;
    if ((mr & 0x40) || (tcr & 0x70))
        return 0;
    outp(r + R_TCR, 0x05);              /* Probe: nur im Zielmodus wirksam */
    if ((inp(r + R_TCR) & 0x0F) != 0x05)
        return 0;
    outp(r + R_TCR, 0x0A);
    if ((inp(r + R_TCR) & 0x0F) != 0x0A)
        return 0;
    outp(r + R_TCR, 0x00);
    return 1;
}

/* Sitzt hinter dem Fenster msel ein 5380 (r5, rsh stehen)? Erst nur lesen.
   Der Bus muss nicht frei sein: das BIOS der Longshine laesst das letzte
   Geraet in der Meldungsphase haengen */
static int looks_like_mem(void)
{
    unsigned char tcr = IN(R_TCR), cs = IN(R_CSBS), bs = IN(R_BSR);
    unsigned char ph = (cs >> 2) & 7, m0, m2;

    if (IN(R_ICR) || IN(R_MR) || (tcr & 0x70) || (cs & (CS_RST | CS_SEL)))
        return 0;
    if (!(bs & BSR_PHSM) != (ph != (tcr & 7)))
        return 0;                       /* Nullen fallen hier durch     */
    OUT(R_TCR, ph ^ 2);
    if ((IN(R_TCR) & 0x0F) != (ph ^ 2))
        return 0;                       /* ROM                          */
    m2 = IN(R_BSR);
    OUT(R_TCR, (IN(R_CSBS) >> 2) & 7);
    m0 = IN(R_BSR);
    if ((IN(R_TCR) & 8) == 0 && (m0 & BSR_PHSM) && !(m2 & BSR_PHSM))
        return 1;
    OUT(R_TCR, tcr);                    /* war RAM: zuruecklegen        */
    return 0;
}

/* Speicherfenster suchen; only = nur dieses Segment. 1 = gefunden */
static int find_mem(unsigned only)
{
    unsigned s, k, seg;
    for (s = 0xC800; s <= 0xDC00; s += 0x400) {
        if (only && only != s)
            continue;
        for (k = 0; k < 2; k++) {       /* 53C400, T128                 */
            seg = s + (k ? 0x100 : 0x300);
            msel = devhlp(DH_PHYSMAP, seg >> 12, 0x1000, seg << 4);
            if (!msel)
                return 0;               /* kein Platz, 5.x              */
            rsh = k ? 5 : 0;
            r5 = k ? 0xD00 : 0x880;
            if (looks_like_mem() && claim(RES_MEM, s, 0x400) != 1) {
                base = k ? 0xC00 : 0x980;
                rbuf = k ? 0xE00 : 0x900;
                bsize = k ? 512 : 128;
                mseg = s;
                return 1;
            }
            devhlp(DH_PHYSFREE, 0, msel, 0);
            msel = 0;
        }
    }
    rsh = 0;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")

/* Status des 53C400 bzw. T128: kurz warten, dann schlafen, bis
   (Status & m) == v */
static int c4_wait(unsigned char m, unsigned char v, unsigned t)
{
    unsigned start = ticks(), spin;
    for (;;) {
        for (spin = 0; spin < 2000; spin++)
            if ((rd(T128 ? base + T1_STAT : base + C4_CTL) & m) == v)
                return 0;
        if ((unsigned)(ticks() - start) > t)
            return -1;
        cli();
        proc_block(0xFFFF, 1);
    }
}

/* Puffer <-> Speicher, n Bytes */
static void bufcpy(int out, unsigned sel, unsigned off, unsigned n)
{
    if (msel) {
        if (out)
            far_cpy(MK_FP(msel, rbuf), MK_FP(sel, off), n);
        else
            far_cpy(MK_FP(sel, off), MK_FP(msel, rbuf), n);
    } else if (out)
        outsb_far(rbuf, sel, off, n);
    else
        insb_far(rbuf, MK_FP(sel, off), n);
}

/* T128: n Bloecke zu 512 Byte; der 5380 ist im DMA-Betrieb. 0 = ok */
static int t128_blocks(int out, unsigned sel, unsigned off, unsigned n)
{
    unsigned t;
    for (; n; n--, off += 512) {
        if (c4_wait(T1_RDY, T1_RDY, 300))
            return -1;
        bufcpy(out, sel, off, 512);
    }
    if (rd(base + T1_STAT) & T1_TIM)
        return -1;
    /* Senden: erst wenn das Ziel die Phase verlaesst, sind alle Bytes weg */
    if (out)
        for (t = ticks(); IN(R_BSR) & BSR_PHSM; )
            if ((unsigned)(ticks() - t) > 300)
                return -1;
    return 0;
}

/* len Bytes (Vielfaches von bsize) im Blockbetrieb; Phase steht im TCR.
   0 = ok, sonst ist der Bus zurueckgesetzt (Aufrufer wiederholt per PIO) */
static int block_xfer(int out, unsigned sel, unsigned off, unsigned len)
{
    unsigned n = len / bsize, i;

    /* Reihenfolge wie im Datenblatt (und bei Linux): erst den 5380 in den
       DMA-Betrieb und starten, dann Richtung und Blockzaehler - der 53C400
       beginnt beim Laden des Zaehlers. Busueberwachung: faellt BSY weg,
       endet der Blockbetrieb von selbst (sonst bleibt der Chip haengen) */
    OUT(R_MR, mr | MR_DMA | MR_MBSY);
    if (out) {
        OUT(R_ICR, ICR_DBUS);
        OUT(R_SDS, 0);
    } else {
        OUT(R_ICR, 0);
        OUT(R_SDIR, 0);
    }
    if (T128) {
        if (t128_blocks(out, sel, off, n))
            goto fail;
        goto done;
    }
    wr(base + C4_CTL, out ? 0 : C4_DIR);
    wr(base + C4_BLK, (unsigned char)n);
    for (i = 0; i < n; i++) {
        if (c4_wait(C4_NRDY, 0, 300))
            goto fail;
        bufcpy(out, sel, off + (i << 7), 128);
    }
    if (out && c4_wait(C4_NRDY, 0, 300))    /* letzter Block gesendet  */
        goto fail;
    if (c4_wait(C4_5380, C4_5380, 300))
        goto fail;
done:
    if (IN(R_BSR) & BSR_PERR)
        perr = 1;
    OUT(R_MR, mr);
    OUT(R_ICR, 0);
    IN(R_RPI);
    return 0;
fail:
    OUT(R_MR, mr);
    wr(base + C4_CTL, T128 ? T1_CLR : 0);
    if (T128)
        wr(base + C4_CTL, 0);
    OUT(R_ICR, ICR_RST);                /* Bus zuruecksetzen            */
    delay(1);
    OUT(R_ICR, 0);
    IN(R_RPI);
    return -1;
}

/* ---- Busphasen --------------------------------------------------------- */
/* ein Byte als Initiator senden (Phase steht im TCR); 0 = ok */
static int put_byte(unsigned char c)
{
    if (wait_bus(CS_REQ, CS_REQ, 300) || !(IN(R_BSR) & BSR_PHSM))
        return -1;
    OUT(R_ODR, c);
    OUT(R_ICR, ICR_DBUS);
    OUT(R_ICR, ICR_DBUS | ICR_ACK);
    if (wait_bus(CS_REQ, 0, 300))
        return -1;
    OUT(R_ICR, 0);
    return 0;
}

static int get_byte(void)
{
    unsigned char c;
    if (wait_bus(CS_REQ, CS_REQ, 300) || !(IN(R_BSR) & BSR_PHSM))
        return -1;
    c = IN(R_CSD);
    OUT(R_ICR, ICR_ACK);
    if (wait_bus(CS_REQ, 0, 300))
        return -1;
    OUT(R_ICR, 0);
    return c;
}

/* Arbitrierung und Auswahl; 0 = Ziel hat geantwortet, 1 = kein Geraet */
static int select(unsigned id)
{
    unsigned i;

    if (wait_bus(CS_BSY | CS_SEL, 0, 100))
        return -1;                      /* Bus bleibt belegt            */
    OUT(R_TCR, 0);
    OUT(R_ODR, 1 << HOST_ID);
    OUT(R_MR, mr | MR_ARB);
    for (i = 0; i < 10000 && !(IN(R_ICR) & ICR_AIP); i++)
        ;
    if (!(IN(R_ICR) & ICR_AIP) || (IN(R_ICR) & ICR_LA)) {
        OUT(R_MR, mr);
        return -1;
    }
    OUT(R_ICR, ICR_SEL);                /* gewonnen                     */
    OUT(R_ODR, (1 << HOST_ID) | (1 << id));
    OUT(R_ICR, ICR_SEL | ICR_BSY | ICR_DBUS);
    OUT(R_MR, mr);
    OUT(R_ICR, ICR_SEL | ICR_DBUS);     /* BSY los: Ziel waehlen        */
    if (wait_bus(CS_BSY, CS_BSY, 25)) { /* 250 ms                       */
        OUT(R_ICR, 0);
        return 1;
    }
    OUT(R_ICR, 0);                      /* SEL los, ohne ATN: Befehl folgt */
    return 0;
}

#define SCSI_OK     0
#define SCSI_NODEV  1
#define SCSI_CHECK  2
#define SCSI_FAIL   3
#define SCSI_BUSY   4                   /* gleich noch einmal versuchen   */
#define SCSI_RC(s)  ((s) == 0 ? SCSI_OK : (s) == 2 ? SCSI_CHECK : \
                     (s) == 8 || (s) == 0x28 ? SCSI_BUSY : SCSI_FAIL)
#define SCSI_FULL(op) ((op) == 0x28 || (op) == 0x2A)    /* wie chip/scsi.h */

/* Hoechstdauer der Datenphase von READ CD ohne Blockbetrieb (Takte, 0 =
   keine): 86Box laesst bei allen Befehlen ausser READ/WRITE jedes Byte so
   lange dauern wie den ganzen Befehl - Minuten je Aufruf */
static unsigned dlimit;
static unsigned char dlate;             /* 1 = daran gescheitert          */

static unsigned scsi_tmo = 1000;        /* Frist je Phase               */

/* SCSI-Befehl cdb[0..cdblen) mit len Bytes Daten bei sel:off */
static int scsi(unsigned id, unsigned cdblen, unsigned sel, unsigned off,
                unsigned len)
{
    unsigned char __far *p = MK_FP(sel, off);
    unsigned ci = 0, di = 0, ph, t0 = 0;
    int c, status = -1, rc;

    perr = 0;
    IN(R_RPI);
    rc = select(id);
    if (rc)
        return rc > 0 ? SCSI_NODEV : SCSI_FAIL;
    for (;;) {
        /* auf REQ warten (lange: Platte sucht); Bus frei = Ende */
        if (wait_bus(CS_REQ | CS_BSY, CS_REQ | CS_BSY, scsi_tmo)) {
            if (!(IN(R_CSBS) & CS_BSY))
                break;
            OUT(R_ICR, ICR_RST);        /* haengt: Bus zuruecksetzen    */
            delay(1);
            OUT(R_ICR, 0);
            IN(R_RPI);
            return SCSI_FAIL;
        }
        ph = (IN(R_CSBS) >> 2) & 7;
        OUT(R_TCR, ph);
        switch (ph) {
        case PH_CMD:
            c = put_byte(ci < cdblen ? cdb[ci] : 0);
            ci++;
            break;
        case PH_DATAOUT:
        case PH_DATAIN:
            /* READ CD (dlimit): ganze Bloecke, den Rest per PIO */
            if (blockmode && di == 0 && len >= bsize && (dlimit || !(len & (bsize - 1)))) {
                if (block_xfer(ph == PH_DATAOUT, sel, off, len & ~(bsize - 1))) {
                    blockmode = 0;      /* zurueck auf PIO, Aufrufer wiederholt */
                    dputs("NCR5380.SYS: Blockbetrieb gescheitert, weiter mit PIO\n");
                    return SCSI_FAIL;
                }
                di = len & ~(bsize - 1);
                t0 = ticks();
                c = 0;
                break;
            }
            if (!di)
                t0 = ticks();
            else if (dlimit && !(di & 15) && (unsigned)(ticks() - t0) > dlimit) {
                OUT(R_ICR, ICR_RST);
                delay(1);
                OUT(R_ICR, 0);
                IN(R_RPI);
                dlate = 1;
                return SCSI_FAIL;
            }
            if (ph == PH_DATAOUT)
                c = put_byte(di < len ? p[di] : 0);
            else {
                c = get_byte();
                if (c >= 0 && di < len)
                    p[di] = (unsigned char)c;
            }
            di++;
            break;
        case PH_STATUS:
            c = get_byte();
            status = c;
            break;
        case PH_MSGIN:
            c = get_byte();             /* 0 = fertig; Rest uebergehen  */
            if (c == 0) {
                OUT(R_TCR, 0);
                wait_bus(CS_BSY, 0, 25);
                break;
            }
            break;
        case PH_MSGOUT:
            c = put_byte(0x08);         /* NOP (wir setzen kein ATN)    */
            break;
        default:
            c = -1;
        }
        if (c < 0 || (ph == PH_MSGIN && c == 0))
            break;
    }
    if (IN(R_BSR) & BSR_PERR)           /* Kabel, Abschluss: wiederholen */
        perr = 1;
    if (c < 0 && (IN(R_CSBS) & CS_BSY)) {
        OUT(R_ICR, ICR_RST);            /* mitten im Byte haengen geblieben:
                                           das Ziel gibt den Bus sonst nie
                                           frei                          */
        delay(1);
        OUT(R_ICR, 0);
        IN(R_RPI);
        return SCSI_FAIL;
    }
    OUT(R_TCR, 0);
    OUT(R_ICR, 0);
    if (perr || (status == 0 && di < len && SCSI_FULL(cdb[0])))
        return SCSI_FAIL;               /* oder es fehlen Daten         */
    return SCSI_RC(status);
}

static void cdb6(unsigned char op, unsigned char alloc)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        cdb[i] = 0;
    cdb[0] = op;
    cdb[4] = alloc;
}

/* REQUEST SENSE nach Check Condition (der 5380 kennt kein Auto-Sense):
   Sense Key << 8 | ASC, 0 = keine Antwort */
static unsigned char sense[18];

static unsigned req_sense(unsigned id)
{
    void __far *sp = (void __far *)sense;
    cdb6(0x03, sizeof(sense));
    if (scsi(id, 6, FP_SEG(sp), FP_OFF(sp), sizeof(sense)) != SCSI_OK)
        return 0;
    return ((sense[2] & 0x0F) << 8) | sense[12];
}

/* READ CAPACITY -> Sektoren (0 = keine Antwort / nicht 512 Byte) */
static unsigned long capacity(unsigned id, unsigned sel, unsigned off)
{
    unsigned char __far *buf = MK_FP(sel, off);
    unsigned k;
    for (k = 0; k < 12; k++)
        cdb[k] = 0;
    cdb[0] = 0x25;
    if (scsi(id, 10, sel, off, 8) != SCSI_OK || buf[6] != 2 || buf[7] != 0)
        return 0;
    return (((unsigned long)buf[0] << 24) | ((unsigned long)buf[1] << 16) |
            ((unsigned)buf[2] << 8) | buf[3]) + 1;
}

static char *hex3(char *p, unsigned v)
{
    return hex(p, v, 3);
}

/* ---- Initialisierung --------------------------------------------------- */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned char __far *buf = MK_FP(r->buf_sel, r->buf_off);
    unsigned i, id, n = 0, only = 0, onlym = 0;
    int k;
    static const char hx[] = "C800CC00D000D400D800DC00";
    char *p;

    r->units = 0;
    if (has_opt(r->args, "/P:350")) only = 0x350;
    else if (has_opt(r->args, "/P:340")) only = 0x340;
    else if (has_opt(r->args, "/P:250")) only = 0x250;
    else if (has_opt(r->args, "/P:240")) only = 0x240;
    for (i = 0; i < 6; i++) {           /* /M:C800 ... /M:DC00          */
        static char mo[8] = "/M:";
        for (k = 0; k < 4; k++)
            mo[3 + k] = hx[i * 4 + k];
        if (has_opt(r->args, mo))
            onlym = 0xC800 + i * 0x400;
    }
    base = 0;
    bsize = 128;
    for (i = 0; i < sizeof(t130b_ports) / sizeof(t130b_ports[0]); i++)
        if (!onlym && (!only || only == t130b_ports[i]) && looks_like_t130b(t130b_ports[i]) &&
            claim(RES_IO, t130b_ports[i], 16) != 1) {   /* nicht doppelt geladen */
            base = t130b_ports[i];
            break;
        }
    if (base) {
        r5 = base + 8;
        rbuf = base + C4_BUF;
    } else if (only || !find_mem(onlym)) {
        r->status = DRV_ERR_NODEV;
        return;
    }
    OUT(R_MR, 0);
    OUT(R_ICR, 0);
    OUT(R_TCR, 0);
    IN(R_RPI);
    blockmode = !has_opt(r->args, "/PIO");
    if (has_opt(r->args, "/NOPAR"))
        mr = 0;
    wr(base + C4_CTL, 0);               /* 53C400: schreiben, kein IRQ  */
    if (IN(R_CSBS) & CS_BSY) {          /* BIOS liess ein Geraet haengen */
        OUT(R_ICR, ICR_RST);
        delay(1);
        OUT(R_ICR, 0);
        IN(R_RPI);
        delay(50);                      /* Geraete erholen sich         */
    }
    if (msel) {
        p = scat(line, T128 ? "  Trantor T128 im Speicher ab " : "  NCR 53C400 im Speicher ab ");
        p = hex(p, mseg, 4);
        p = scat(p, ":0000");
    } else {
        p = scat(line, "  NCR 53C400 (Trantor T130B) an Port ");
        p = hex3(p, base);
    }
    scat(p, blockmode ? "h, Blockbetrieb\n" : "h, PIO\n");
    dputs(line);

    for (id = 0; id < 7; id++) {        /* eigene ID 7                  */
        cdb6(0x12, 36);                 /* INQUIRY                      */
        if (scsi(id, 6, r->buf_sel, r->buf_off, 36) != SCSI_OK)
            continue;
        p = scat(line, "  SCSI-ID ");
        *p++ = (char)('0' + id);
        p = scat(p, (buf[0] & 0x1F) == 0 ? ((buf[1] & 0x80) ? ": Wechselplatte " : ": Festplatte ") :
                    (buf[0] & 0x1F) == 7 ? ": MO-Laufwerk " :
                    (buf[0] & 0x1F) == 5 ? ": CD-ROM " : ": Ger\x84t ");
        for (k = 8; k < 32; k++)
            *p++ = buf[k] >= 32 ? (char)buf[k] : ' ';
        while (p[-1] == ' ')
            p--;
        *p = 0;
        if (((buf[0] & 0x1F) == 0 || (buf[0] & 0x1F) == 7) && n < DRV_MAXUNITS) {
            unsigned char rmb = buf[1] & 0x80;  /* ZIP, JAZ, MO, SyQuest  */
            unsigned long cap;
            for (k = 0; k < 4; k++) {   /* Unit Attention abholen       */
                cdb6(0x00, 0);
                if (scsi(id, 6, r->buf_sel, r->buf_off, 0) == SCSI_OK)
                    break;
            }
            cap = capacity(id, r->buf_sel, r->buf_off);
            if (cap || rmb) {           /* Wechselplatte auch leer      */
                r->blocks[n] = cap;
                r->bsize[n] = rmb ? 512 | DRV_BS_REMOVABLE : 0;
                bsz[n] = 512;
                rem[n] = rmb ? 1 : 0;
                chg[n] = 0;
                target[n++] = (unsigned char)id;
                if (cap) {
                    p = scat(p, ", ");
                    p = udec(p, (unsigned)(cap >> 11));
                    p = scat(p, " MB");
                } else
                    p = scat(p, " (kein Medium)");
            } else
                p = scat(p, " (nicht bereit)");
        } else if ((buf[0] & 0x1F) == 5 && n < DRV_MAXUNITS) {
            for (k = 0; k < 4; k++) {
                cdb6(0x00, 0);
                if (scsi(id, 6, r->buf_sel, r->buf_off, 0) == SCSI_OK)
                    break;
            }
            r->blocks[n] = 0xFFFFFFFFUL;
            r->bsize[n] = 2048;
            bsz[n] = 2048;
            target[n++] = (unsigned char)id;
        }
        scat(p, "\n");
        dputs(line);
    }
    nunits = n;
    r->units = (unsigned char)n;
    r->count = 4;                       /* DMABUF: 4 Sektoren (16 Bloecke) */
    r->status = n ? DRV_OK : DRV_ERR_NODEV;
}
#pragma code_seg("_TEXT", "CODE")

static void report(int write, unsigned u, unsigned long l, int rc, int t)
{
    char *p = scat(line, write ? "NCR5380.SYS: Schreibfehler, SCSI-ID " :
                                 "NCR5380.SYS: Lesefehler, SCSI-ID ");
    p = udec(p, target[u]);
    p = scat(p, ", Sektor ");
    p = hex(p, l, 8);
    p = scat(p, rc == SCSI_NODEV ? "h, Ger\x84t antwortet nicht" :
                rc == SCSI_CHECK ? "h, Check Condition" : "h, Busfehler");
    p = scat(p, ", Versuch ");
    p = udec(p, (unsigned)t + 1);
    scat(p, "\n");
    dputs(line);
}

static void xfer(int write)
{
    struct drv_req __far *r = REQ;
    unsigned long l = r->lba;
    unsigned n = write || r->count == 0 ? 1 : r->count;
    int tries, rc = 0, spin = 0, busy = 0;
    unsigned sk;

    if (r->unit >= nunits) {
        r->status = DRV_ERR_IO;
        return;
    }
    if (write && bsz[r->unit] != 512) {
        r->status = DRV_ERR_WP;
        return;
    }
    if (bsz[r->unit] != 512)
        n = 1;
    for (tries = 0; tries < 3; tries++) {
        cdb[0] = write ? 0x2A : 0x28;   /* WRITE(10) / READ(10)         */
        cdb[1] = 0;
        cdb[2] = (unsigned char)(l >> 24);
        cdb[3] = (unsigned char)(l >> 16);
        cdb[4] = (unsigned char)(l >> 8);
        cdb[5] = (unsigned char)l;
        cdb[6] = 0;
        cdb[7] = 0;
        cdb[8] = (unsigned char)n;
        cdb[9] = 0;
        scsi_tmo = SE_TMO(r->unit);
        rc = scsi(target[r->unit], 10, r->buf_sel, r->buf_off, n * bsz[r->unit]);
        scsi_tmo = 1000;
        if (rc == SCSI_BUSY && se_busy(busy++)) {
            tries--;
            continue;
        }
        if (rc == SCSI_OK) {
            se_slow[r->unit] = 0;
            r->status = DRV_OK;
            return;
        }
        /* CD: keine drin (2/3Ah, beim zweiten Mal - nach einem Wechsel
           meldet manches Laufwerk das einmal); laeuft an (2/04h): warten */
        sk = rc == SCSI_CHECK ? req_sense(target[r->unit]) : 0;
        if ((sk >> 8) == 1) {
            se_recov(r->unit, sk, l);
            r->status = DRV_OK;
            return;
        }
        if (rc == SCSI_CHECK && rem[r->unit]) {     /* Wechselplatte    */
            chg[r->unit] = 1;
            if ((sk >> 8) == 6) {                   /* gewechselt       */
                r->status = DRV_ERR_CHANGED;
                return;
            }
            if (sk == 0x23A) {                      /* kein Medium      */
                r->status = DRV_ERR_NOTREADY;
                return;
            }
        }
        if (rc == SCSI_CHECK && bsz[r->unit] != 512) {
            if ((sk >> 8) == 5)             /* Audiospur (5/64h): kein  */
                break;                      /* Fehler des Laufwerks     */
            if (sk == 0x23A && tries > 0) {
                r->status = DRV_ERR_NOTREADY;
                return;
            }
            if (sk == 0x204 && spin < 20) {
                spin++;
                tries--;
                cli();
                proc_block(0xFFFF, 50);
                continue;
            }
        }
        if (!(rc == SCSI_CHECK && bsz[r->unit] != 512 && (tries == 0 || sk == 0x23A)))
            report(write, r->unit, l, rc, tries);
    }
    if (rc == SCSI_FAIL)
        se_slow[r->unit] = 1;
    r->status = DRV_ERR_IO;
}

/* Wechselplatte: Medium da? gewechselt? (TEST UNIT READY; Wechsel =
   Unit Attention 6/28h, kein Medium 2/3Ah) */
/* Auswerfen (PREVENT ALLOW 1Eh mit 0, dann START STOP UNIT mit LoEj) */
/* CD-Audio (DRV_CDAUDIO, 6.6): Befehl aus cdaudio.h, nach einem Fehler
   (Unit Attention nach Wechsel) einmal wiederholt. Geht READ CD weder im
   Blockbetrieb noch in 5 s per PIO, meldet der Treiber es ab jetzt als
   unbekannt, und der Blockbetrieb bleibt fuer READ an */
static unsigned char noraw;
static void cd_audio(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, n, cl, k, bm = blockmode;
    r->status = DRV_ERR_CMD;
    if (r->count == CDA_READ && noraw)
        return;
    if (u >= nunits || bsz[u] != 2048 || !(cl = cda_cdb(cdb, r)) || (n = cda_n) > CDA_MAX)
        return;
    r->status = DRV_ERR_IO;
    for (k = 0; k < 2; k++) {
        dlate = 0;
        dlimit = r->count == CDA_READ ? 500 : 0;
        if (scsi(target[u], cl, r->buf_sel, r->buf_off, n) == SCSI_OK)
            r->status = DRV_OK;
        dlimit = 0;
        if (r->status == DRV_OK)
            return;
        if (dlate) {
            noraw = 1;
            blockmode = bm;
            dputs("NCR5380.SYS: READ CD zu langsam, Audiospuren nicht lesbar\n");
            r->status = DRV_ERR_CMD;
            return;
        }
    }
}

static void eject(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit;
    r->status = DRV_ERR_CMD;
    if (u >= nunits || (!rem[u] && bsz[u] == 512))
        return;
    cdb6(0x1E, 0);
    scsi(target[u], 6, r->buf_sel, r->buf_off, 0);
    cdb6(0x1B, 0x02);
    r->status = scsi(target[u], 6, r->buf_sel, r->buf_off, 0) == SCSI_OK ? DRV_OK : DRV_ERR_IO;
    if (bsz[u] == 512) {                    /* Wechselplatte: dazu Stop  */
        cdb6(0x1B, 0x00);                   /* (Iomega-ZIP wirft so aus, */
        scsi(target[u], 6, r->buf_sel, r->buf_off, 0);  /* 86Box nur so) */
    }
    chg[u] = 1;
}

static void media(void)
{
    struct drv_req __far *r = REQ;
    unsigned u = r->unit, k, sk, spin = 0;
    unsigned long cap;
    int rc;

    r->count = 0;
    r->status = DRV_ERR_IO;
    if (u >= nunits || !rem[u])
        return;
    for (k = 0; k < 6; k++) {
        cdb6(0x00, 0);
        if ((rc = scsi(target[u], 6, r->buf_sel, r->buf_off, 0)) == SCSI_OK)
            break;
        if (rc != SCSI_CHECK)
            continue;
        sk = req_sense(target[u]);
        if ((sk >> 8) == 6)
            chg[u] = 1;
        else if (sk == 0x23A) {
            chg[u] = 1;
            r->status = DRV_ERR_NOTREADY;
            return;
        } else if (sk == 0x204 && spin < 20) {      /* laeuft an       */
            spin++;
            k--;
            cli();
            proc_block(0xFFFF, 50);
        }
    }
    if (k == 6)
        return;
    if (chg[u]) {
        if ((cap = capacity(target[u], r->buf_sel, r->buf_off)) == 0)
            return;
        r->lba = cap;
        r->count = 1;
        chg[u] = 0;
    }
    r->status = DRV_OK;
}

#define SYNC_RUN(u)   (scsi_tmo = SE_FLUSH, scsi(target[u], 10, r->buf_sel, r->buf_off, 0))
#define SYNC_CHECK    SCSI_CHECK
#define SYNC_SENSE(u) req_sense(target[u])
#include "scsisync.h"

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_DISK, DRVB_ISA, DRVF_FLUSH | DRVF_MEDIA | DRVF_EJECT | DRVF_CDAUDIO | DRVF_DEINIT,
                     !msel ? "NCR 53C400 (Trantor T130B)" : T128 ? "NCR 5380 (Trantor T128)" :
                     "NCR 53C400 (Speicherfenster)", msel ? 0 : base, 0, 0xFF, 0xFFFF);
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
        scsi_tmo = 1000;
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
    case DRV_DEINIT:                    /* DEVLOAD /U: ohne IRQ - nur den  */
        OUT(R_MR, 0);                   /* Bus loslassen                   */
        OUT(R_ICR, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}
