/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern Adaptec AIC-7xxx (PCI 7870/7880, Ultra2 789x, EISA
 * 7770), gemeinsam fuer 6.x und 7.x. Regeln und Zugriffsnamen: hw.h,
 * Auftraege: scsi.h.
 *
 * Der Chip hat einen eigenen kleinen Prozessor (Sequenzer), dessen
 * Programm sonst der Treiber laedt. Dieser Kern laesst ihn angehalten
 * (HCNTRL PAUSE) und fuehrt den Bus selbst: Auswahl mit ATN, IDENTIFY,
 * Befehl, Status und Meldungen Byte fuer Byte ueber SCSIDATL (automatisches
 * PIO, SPIOEN), die Daten per Busmaster-DMA des Chips direkt in den Puffer
 * (STCNT/HCNT/HADDR, DFCNTRL). Mehr Daten als erwartet nimmt BITBUCKET ab.
 *
 * Wide: die Karte meldet ihren 16-Bit-Anschluss nach dem Chip-Reset in
 * SBLKCTL (SELWIDE). Dann gelten die IDs 0-15, und mit jedem Geraet wird
 * beim ersten Befehl die Breite verhandelt (WDTR hinter IDENTIFY); sagt es
 * ja, gilt fuer seine Datenphasen SCSIRATE WIDEXFER.
 *
 * Ultra2 (AIC-789x): dieselben Register, aber die Ziel-/eigene ID liegt
 * bei 0Fh (05h ist dort nur der Offset, 0 = asynchron), und die Daten-DMA
 * nimmt HADDR/HCNT ueber eine Vorstufe an (SG_CACHE_PRE mit LAST_SEG,
 * dann PRELOADEN; STCNT laedt der Chip selbst). SBLKCTL Bit 3/2 melden
 * dort die Art der Treiber (LVD/SE), nicht Kanal B.
 *
 * EISA (AIC-7770, der Vorgaenger): dieselben Register ab zC00h (z =
 * Steckplatz). BCTL gibt Bus und Interrupt frei.
 *
 * Register und Ablauf: AIC-7870-Datenbuch bzw. die Nachbildung in 86Box
 * (nur gelesen). Hervorgegangen aus AIC7XXX.SYS.
 *
 * Weil der Prozessor den Bus Phase fuer Phase fuehrt, geht es hier nicht
 * ohne Warten. Das stellt die Huelle als Makros vor dem Einbinden:
 *   AIC_TICKS()      Uhr, 100 Hz, uint16_t
 *   AIC_LOCK(), AIC_UNLOCK()   Interrupt der Karte aussperren, zulassen
 *   AIC_SLEEP(a, n)  mit AIC_LOCK gerufen: schlafen, bis AIC_WAKE kommt,
 *                    hoechstens n Takte; kehrt ohne Sperre zurueck
 *   AIC_WAKE(a)      alle Schlafenden dieser Karte wecken, auch aus dem
 *                    Interrupt gerufen
 * Mehrere Threads duerfen zugleich in aic_run stecken (je Ziel einer),
 * laufen darf aber immer nur einer: gewechselt wird nur in AIC_SLEEP.
 *
 * Ablauf der Huelle:
 *   io, host, wide (1 = erlaubt), u2, eisa setzen; hcb und sx1 mit
 *   aic_preset, bei EISA danach anpassen; aic_chip_reset (wide sagt jetzt,
 *   ob es geht); irq_on, wenn aic_irq am Interrupt haengt
 *   Geraete suchen, dann discon = 1 (Trennen erlauben, nur mit IRQ)
 *   Auftrag: aic_run(a, q, Frist) -> SCSI_OK ... Den Sense holt die Huelle.
 */
#ifndef AIC7XXX_H
#define AIC7XXX_H
#include "scsi.h"

#ifdef CHIP_CHECK                       /* build.sh: nur uebersetzen      */
uint16_t AIC_TICKS(void);
void AIC_LOCK(void);
void AIC_UNLOCK(void);
void AIC_SLEEP(void *a, uint8_t n);
void AIC_WAKE(void *a);
#endif

/* ---- AIC-7xxx-Register (I/O, BAR 0) ------------------------------------ */
#define AX_SCSISEQ      0x00
#define AX_ENSELO       0x40
#define AX_ENRSELI      0x10
#define AX_ENAUTOATNO   0x08
#define AX_SCSIRSTO     0x01
#define AX_SXFRCTL0     0x01
#define AX_SPIOEN       0x08
#define AX_CLRSTCNT     0x10
#define AX_CLRCHN       0x02
#define AX_DFON         0x80            /* Ultra2: digitales Eingangsfilter */
#define AX_SXFRCTL1     0x02
#define AX_BITBUCKET    0x80
#define AX_ENSPCHK      0x20            /* Paritaet pruefen                */
#define AX_ENSTIMER     0x04
#define AX_ACTNEGEN     0x02
#define AX_STPWEN       0x01
#define AX_SCSISIG      0x03            /* lesen: Bus, schreiben: Phase   */
#define AX_REQI         0x02
#define AX_BSYI         0x04
#define AX_PHASE_MASK   0xE0
#define AX_P_DATAOUT    0x00
#define AX_P_DATAIN     0x40
#define AX_P_COMMAND    0x80
#define AX_P_MESGOUT    0xA0
#define AX_P_STATUS     0xC0
#define AX_P_MESGIN     0xE0
#define AX_SCSIRATE     0x04
#define AX_WIDEXFER     0x80
#define AX_SCSIID       0x05            /* Ultra2: SCSIOFFSET              */
#define AX_SCSIID_U2    0x0F
#define AX_SCSIDATL     0x06
#define AX_STCNT        0x08            /* 3 Byte                          */
#define AX_SSTAT0       0x0B            /* schreiben: CLRSINT0             */
#define AX_SELDO        0x40
#define AX_SELDI        0x20
#define AX_DMADONE      0x01
#define AX_SSTAT1       0x0C            /* schreiben: CLRSINT1             */
#define AX_SELTO        0x80
#define AX_CLRATNO      0x40
#define AX_BUSFREE      0x08
#define AX_PHASEMIS     0x10
#define AX_SCSIRSTI     0x20
#define AX_SCSIPERR     0x04            /* Paritaetsfehler                 */
#define AX_SIMODE0      0x10
#define AX_SIMODE1      0x11
#define AX_SELID        0x19            /* Bits 4-7: wer uns auswaehlt     */
#define AX_SBLKCTL      0x1F
#define AX_SELWIDE      0x02
#define AX_SELBUSB      0x08
#define AX_SCSICONF     0x5A            /* EISA: Bit 7 Abschluss, 0-2/3 ID */
#define AX_INTDEF       0x5C            /* EISA: Bit 0-3 IRQ               */
#define AX_HOSTCONF     0x5D            /* EISA: FIFO-Schwelle, Busfreigabe */
#define AX_BCTL         0x84            /* EISA: Bit 0 = Karte an          */
#define AX_BUSTIME      0x85
#define AX_BUSSPD       0x86
#define AX_DSCOMMAND1   0x85            /* Ultra2: HADDLDSEL (Bit 0/1)     */
#define AX_HCNTRL       0x87
#define AX_INTEN        0x02
#define AX_PAUSE        0x04
#define AX_IRQMS        0x08            /* EISA: IRQ pegelgesteuert        */
#define AX_CHIPRST      0x01
#define AX_HADDR        0x88            /* 4 Byte                          */
#define AX_HCNT         0x8C            /* 3 Byte                          */
#define AX_INTSTAT      0x91
#define AX_CLRINT       0x92
#define AX_DFCNTRL      0x93
#define AX_PRELOADEN    0x80            /* Ultra2: HADDR/HCNT uebernehmen  */
#define AX_SCSIEN       0x20
#define AX_SDMAEN       0x10
#define AX_HDMAEN       0x08
#define AX_DIRECTION    0x04            /* Speicher -> SCSI                */
#define AX_FIFOFLUSH    0x02
#define AX_FIFORESET    0x01
#define AX_DFSTATUS     0x94
#define AX_FIFOEMP      0x01
#define AX_SG_CACHE_PRE 0xFC            /* Ultra2                          */
#define AX_LAST_SEG     0x02

/* ---- Befehle je Ziel, Trennen und Wiederauswahl ------------------------
   Jedes Ziel hat hoechstens einen Befehl (der Kernel sperrt je Einheit,
   jede Einheit hat ihre eigene Sperrgruppe), sein Stand steht ganz in
   cm[id]. Mit Trennerlaubnis (IDENTIFY C0h) gibt ein Geraet den Bus frei,
   waehrend es sucht (SAVE DATA POINTER, DISCONNECT), und waehlt uns
   spaeter wieder aus (SELDI, SELID). Den Bus fuehrt immer nur einer
   (own); wer gerade im Treiber laeuft und den Bus frei findet, bedient
   eine anstehende Wiederauswahl - auch fuer einen anderen Task, der
   schlaeft: alles Noetige steht in cm[], die Daten gehen per DMA an die
   physische Adresse. Der Treiber laeuft nie gleichzeitig (der Kernel
   unterbricht ihn nicht), Wartepunkte sind nur AIC_SLEEP. */
#define AXC_WANT 1                      /* will auf den Bus                */
#define AXC_ON   2                      /* auf dem Bus                     */
#define AXC_DISC 3                      /* getrennt, wartet auf das Geraet */
#define AXC_DONE 4

struct aic_cmd {
    uint8_t cdb[12], cdblen, st, rc;
    uint8_t stat, msg, ok, dmsg, perr;
    uint8_t mo[5], mon, moi, mi[8], mii;
    uint16_t ci, t0, tmo, spins;
    uint32_t len, done, sdp;
#if SCSI_SEGS > 1
    uint32_t sgo;                       /* Anfang des Stuecks sg, in dem   */
    uint8_t  sg;                        /* done liegt                      */
#endif
    struct { uint32_t phys, len; } seg[SCSI_SEGS];
};

struct aic {
    /* von der Huelle */
    hwreg_t  io;
    uint8_t  host;                      /* eigene ID                       */
    uint8_t  wide;                      /* 16-Bit-Bus erlaubt bzw. da      */
    uint8_t  u2;                        /* AIC-789x                        */
    uint8_t  eisa;                      /* AIC-7770                        */
    uint8_t  hcb;                       /* HCNTRL angehalten [+ IRQMS]     */
    uint8_t  sx1;                       /* SXFRCTL1: Abschluss ...         */
    uint8_t  discon;                    /* Trennen erlauben                */
    volatile uint8_t irq_on;
    /* Ergebnis: Breite je Ziel, 0 offen, 1 Wide, 2 schmal */
    uint8_t  wd[16];
    /* intern */
    uint8_t  probed, own_sm0, own_sm1;  /* worauf der Besitzer wartet      */
    volatile uint8_t woke;
    uint16_t own;                       /* Ziel + 1, das den Bus hat       */
    uint16_t ndisc;                     /* getrennte Befehle               */
    struct aic_cmd cm[16];
};

static uint8_t ax_rd(struct aic *a, uint8_t r) { return hw_rd8(a->io, r); }
static void ax_wr(struct aic *a, uint8_t r, uint8_t v) { hw_wr8(a->io, r, v); }

static void aic_preset(struct aic *a)
{
    a->hcb = AX_PAUSE;
    a->sx1 = AX_ENSPCHK | AX_ENSTIMER | AX_ACTNEGEN | AX_STPWEN;
                                        /* Huelle nimmt AX_ENSPCHK weg, wenn
                                           ein Geraet keine Paritaet kann  */
}

static void aic_sx0(struct aic *a, uint8_t v)       /* SXFRCTL0            */
{
    ax_wr(a, AX_SXFRCTL0, a->u2 ? v | AX_DFON : v);
}

static void aic_set_id(struct aic *a, uint8_t v)    /* Ziel << 4 | eigene */
{
    if (a->u2)
        ax_wr(a, AX_SCSIID, 0);         /* Offset 0: asynchron             */
    ax_wr(a, a->u2 ? AX_SCSIID_U2 : AX_SCSIID, v);
}

/* 0 = nicht unserer (geteilter IRQ) */
static uint8_t aic_irq(struct aic *a)
{
    if (!(ax_rd(a, AX_HCNTRL) & AX_INTEN) || !(ax_rd(a, AX_INTSTAT) & 0x0F))
        return 0;
    ax_wr(a, AX_HCNTRL, a->hcb);        /* Leitung frei, Sequenzer steht   */
    a->woke = 1;
    AIC_WAKE(a);
    return 1;
}

static void aic_rearm(struct aic *a)    /* mit CLI                         */
{
    uint8_t m0 = a->own ? a->own_sm0 : 0, m1 = a->own ? a->own_sm1 : 0;
    if (!a->own && a->ndisc)
        m0 |= AX_SELDI;                 /* ENSELDI = dasselbe Bit          */
    ax_wr(a, AX_CLRINT, 0x04);          /* altes SCSIINT weg, die Masken   */
    ax_wr(a, AX_SIMODE0, m0);           /* melden, was jetzt schon gilt    */
    ax_wr(a, AX_SIMODE1, m1);
    ax_wr(a, AX_HCNTRL, (m0 | m1) && a->irq_on ? a->hcb | AX_INTEN : a->hcb);
}

/* Warten: mit IRQ, bis der Chip eines der Ereignisse meldet - die des
   Busbesitzers (own_sm0/1) oder, bei freiem Bus und getrennten Befehlen,
   eine Wiederauswahl (SELDI) -, sonst je Takt; geschlafen wird hoechstens
   2 Takte (verlorener oder geteilter IRQ haelt nichts auf). aic_irq nimmt
   INTEN weg und weckt alle Wartenden; jeder legt vor dem naechsten Schlaf
   neu an. 0 = Frist (t0, tmo in Takten) um */
static uint8_t aic_wait_ev(struct aic *a, uint16_t t0, uint16_t tmo)
{
    if ((uint16_t)(AIC_TICKS() - t0) > tmo)
        return 0;
    AIC_LOCK();
    if (a->irq_on) {
        a->woke = 0;
        aic_rearm(a);
        if (a->woke)
            AIC_UNLOCK();
        else
            AIC_SLEEP(a, 2);
    } else
        AIC_SLEEP(a, 1);
    return 1;
}

/* Besitzer wartet auf ein Bus-Ereignis: erst kurz pausenlos (der Chip
   antwortet meist in Mikrosekunden), dann schlafen */
static int aic_later2(struct aic *a, struct aic_cmd *c, uint8_t sm0, uint8_t sm1)
{
    if (++c->spins < 2000)
        return 1;
    a->own_sm0 = sm0;
    a->own_sm1 = sm1;
    return aic_wait_ev(a, c->t0, c->tmo);
}

#define aic_later(a, c) aic_later2(a, c, 0, AX_BUSFREE | AX_SCSIRSTI | 0x01)  /* REQINIT */

/* Bus freigeben: Wiederauswahl annehmen, solange jemand getrennt ist,
   und die Wartenden wecken (sie brauchen den Bus) */
static void aic_bus_release(struct aic *a)
{
    a->own = 0;
    a->own_sm0 = a->own_sm1 = 0;
    aic_sx0(a, 0);
    ax_wr(a, AX_SSTAT0, 0xFF & ~AX_SELDI);
    ax_wr(a, AX_SSTAT1, 0xFF);
    ax_wr(a, AX_SCSISEQ, a->ndisc ? AX_ENRSELI : 0);
    AIC_LOCK();
    aic_rearm(a);
    AIC_UNLOCK();
    AIC_WAKE(a);
}

static void aic_chip_reset(struct aic *a)
{
    uint16_t k;
    ax_wr(a, AX_HCNTRL, AX_CHIPRST | a->hcb);
    for (k = 0; k < 100; k++)
        (void)hw_rd8(0, 0x80);
    ax_wr(a, AX_HCNTRL, a->hcb);        /* Sequenzer bleibt angehalten     */
    for (k = 0; k < 1000 && !(ax_rd(a, AX_HCNTRL) & AX_PAUSE); k++)
        ;
    if (a->eisa) {
        k = ax_rd(a, AX_HOSTCONF);
        ax_wr(a, AX_BUSSPD, (uint8_t)(k & 0xC0 ? k & 0xC0 : 0x80));
        ax_wr(a, AX_BUSTIME, (uint8_t)((k << 2) & 0xF0));     /* Freigabe   */
        ax_wr(a, AX_BCTL, 1);
    }
    if (!a->probed) {                      /* Anschluss der Karte: 02h = Wide */
        a->probed = 1;
        if ((ax_rd(a, AX_SBLKCTL) & (a->u2 ? AX_SELWIDE : AX_SELWIDE | AX_SELBUSB)) != AX_SELWIDE)
            a->wide = 0;
    }
    if (a->u2) {
        ax_wr(a, AX_SBLKCTL, (ax_rd(a, AX_SBLKCTL) & 0x0C) | (a->wide ? AX_SELWIDE : 0));
        ax_wr(a, AX_DSCOMMAND1, 0);     /* HADDR = untere 32 Bit        */
    } else
        ax_wr(a, AX_SBLKCTL, a->wide ? AX_SELWIDE : 0);  /* Kanal A */
    for (k = 0; k < 16; k++)            /* nach einem Reset neu verhandeln */
        if (a->cm[k].st != AXC_DISC)    /* (nicht, wer gleich zurueckkommt)*/
            a->wd[k] = 0;
    ax_wr(a, AX_SCSISEQ, 0);
    aic_sx0(a, AX_CLRSTCNT | AX_CLRCHN);
    ax_wr(a, AX_SXFRCTL1, a->sx1);      /* Auswahlfrist ~256 ms            */
    ax_wr(a, AX_SCSIRATE, 0);           /* asynchron                       */
    aic_set_id(a, (uint8_t)a->host);
    ax_wr(a, AX_SIMODE0, 0);
    ax_wr(a, AX_SIMODE1, 0);
    ax_wr(a, AX_DFCNTRL, AX_FIFORESET);
    ax_wr(a, AX_SSTAT0, 0xFF);          /* CLRSINT0/1: alles loeschen      */
    ax_wr(a, AX_SSTAT1, 0xFF);
    ax_wr(a, AX_CLRINT, 0x1F);
    ax_wr(a, AX_SCSISEQ, a->ndisc ? AX_ENRSELI : 0);
}

/* Bus-Reset (Geraet meldet sich zurueck, ohne dass ein Befehl auf es
   wartet): alle getrennten Befehle sind verloren */
static void aic_bus_reset(struct aic *a)
{
    uint16_t k;
    ax_wr(a, AX_SCSISEQ, AX_SCSIRSTO);
    for (k = 0; k < 200; k++)
        (void)hw_rd8(0, 0x80);
    ax_wr(a, AX_SCSISEQ, 0);
    for (k = 0; k < 16; k++)
        if (a->cm[k].st == AXC_DISC) {
            a->cm[k].st = AXC_DONE;
            a->cm[k].rc = SCSI_FAIL;
        }
    a->ndisc = 0;
    aic_chip_reset(a);
    for (k = 0; k < 16; k++)
        a->wd[k] = 0;
}

static void aic_put24(struct aic *a, uint16_t r, uint32_t v)
{
    ax_wr(a, r, (uint8_t)v);
    ax_wr(a, r + 1, (uint8_t)(v >> 8));
    ax_wr(a, r + 2, (uint8_t)(v >> 16));
}

/* Datenphase per DMA: weiter bei c->done, hoechstens bis zum Ende des
   Speicherstuecks; out = zum Geraet. -> uebertragene Bytes */
static uint32_t aic_dma(struct aic *a, struct aic_cmd *c, uint8_t out)
{
    uint8_t st;
    uint32_t left, buf, n;
    uint16_t k;

#if SCSI_SEGS > 1
    if (c->done < c->sgo) {             /* RESTORE POINTERS                */
        c->sg = 0;
        c->sgo = 0;
    }
    while (c->done - c->sgo >= c->seg[c->sg].len)
        c->sgo += c->seg[c->sg++].len;
    buf = c->seg[c->sg].phys + (c->done - c->sgo);
    n = c->seg[c->sg].len - (c->done - c->sgo);
#else
    buf = c->seg[0].phys + c->done;
    n = c->len - c->done;
#endif
    aic_sx0(a, 0);
    ax_wr(a, AX_DFCNTRL, AX_FIFORESET);
    if (!a->u2)
        aic_put24(a, AX_STCNT, n);
    aic_put24(a, AX_HCNT, n);
    ax_wr(a, AX_HADDR, (uint8_t)buf);
    ax_wr(a, AX_HADDR + 1, (uint8_t)(buf >> 8));
    ax_wr(a, AX_HADDR + 2, (uint8_t)(buf >> 16));
    ax_wr(a, AX_HADDR + 3, (uint8_t)(buf >> 24));
    ax_wr(a, AX_SSTAT1, AX_PHASEMIS | 0x01);  /* PHASEMIS/REQINIT loeschen */
    if (a->u2) {                           /* ein einziges, letztes Stueck    */
        ax_wr(a, AX_SG_CACHE_PRE, AX_LAST_SEG);
        ax_wr(a, AX_DFCNTRL, AX_PRELOADEN | AX_SCSIEN | AX_HDMAEN | (out ? AX_DIRECTION : 0));
    } else
        ax_wr(a, AX_DFCNTRL, AX_SCSIEN | AX_SDMAEN | AX_HDMAEN | (out ? AX_DIRECTION : 0));
    for (;;) {
        st = ax_rd(a, AX_SSTAT0);
        if (st & AX_DMADONE)
            break;
        if (ax_rd(a, AX_SSTAT1) & (AX_PHASEMIS | AX_BUSFREE | AX_SCSIRSTI))
            break;
        if (!(ax_rd(a, AX_SCSISIG) & AX_BSYI) || !aic_later2(a, c, AX_DMADONE, AX_PHASEMIS | AX_BUSFREE | AX_SCSIRSTI))
            break;
    }
    if (!out) {                         /* Rest im FIFO in den Speicher    */
        ax_wr(a, AX_DFCNTRL, AX_HDMAEN | AX_FIFOFLUSH);
        for (k = 0; !(ax_rd(a, AX_DFSTATUS) & AX_FIFOEMP) && k < 20000; k++)
            ;
    }
    ax_wr(a, AX_DFCNTRL, 0);
    for (k = 0; (ax_rd(a, AX_DFCNTRL) & (AX_SCSIEN | AX_SDMAEN | AX_HDMAEN)) && k < 20000; k++)
        ;
    left = ax_rd(a, AX_STCNT) | ((uint16_t)ax_rd(a, AX_STCNT + 1) << 8) |
           ((uint32_t)ax_rd(a, AX_STCNT + 2) << 16);
    return n - left;
}

/* Phasen des Befehls auf dem Bus (nach Auswahl oder Wiederauswahl), bis
   das Geraet den Bus freigibt; danach ist er fertig, getrennt oder
   gescheitert. Gibt den Bus frei. */
static void aic_serve(struct aic *a, struct aic_cmd *c, uint16_t id)
{
    uint8_t ph, s1;

    c->st = AXC_ON;
    c->spins = 0;
    c->dmsg = 0;
    for (;;) {                          /* Phasen, wie das Geraet sie will */
        s1 = ax_rd(a, AX_SSTAT1);
        if (!(ax_rd(a, AX_SCSISIG) & AX_BSYI) || (s1 & AX_SCSIRSTI))
            break;                      /* Bus frei                        */
        if (!(ax_rd(a, AX_SCSISIG) & AX_REQI)) {
            if (!aic_later(a, c))
                break;
            continue;
        }
        ph = ax_rd(a, AX_SCSISIG) & AX_PHASE_MASK;
        ax_wr(a, AX_SCSISIG, ph);       /* Phase uebernehmen               */
        ax_wr(a, AX_SXFRCTL1, a->sx1);
        switch (ph) {
        case AX_P_MESGOUT:              /* IDENTIFY [+ WDTR], dann NOP     */
            if (c->moi + 1 >= c->mon)
                ax_wr(a, AX_SSTAT1, AX_CLRATNO);  /* letztes Byte: ATN weg */
            aic_sx0(a, AX_SPIOEN);
            ax_wr(a, AX_SCSIDATL, c->moi < c->mon ? c->mo[c->moi] : 0x08);
            c->moi++;
            break;
        case AX_P_COMMAND:
            aic_sx0(a, AX_SPIOEN);
            ax_wr(a, AX_SCSIDATL, c->ci < c->cdblen ? c->cdb[c->ci] : 0);
            c->ci++;
            break;
        case AX_P_DATAIN:
        case AX_P_DATAOUT:
            if (c->done < c->len)
                c->done += aic_dma(a, c, ph == AX_P_DATAOUT);
            else {                      /* mehr als erwartet: verwerfen    */
                aic_sx0(a, 0);
                ax_wr(a, AX_SXFRCTL1, AX_BITBUCKET | a->sx1);
                while ((ax_rd(a, AX_SCSISIG) & (AX_BSYI | AX_PHASE_MASK)) == (AX_BSYI | ph) && aic_later(a, c))
                    ;
                ax_wr(a, AX_SXFRCTL1, a->sx1);
            }
            break;
        case AX_P_STATUS:
            aic_sx0(a, AX_SPIOEN);
            c->stat = ax_rd(a, AX_SCSIDATL);
            break;
        case AX_P_MESGIN:
            aic_sx0(a, AX_SPIOEN);
            ph = ax_rd(a, AX_SCSIDATL);
            if (c->mii) {               /* erweiterte Meldung: Rest        */
                if (c->mii < sizeof(c->mi))
                    c->mi[c->mii] = ph;
                if (++c->mii >= 2 && c->mii >= 2u + c->mi[1]) {
                    if (c->mi[1] == 2 && c->mi[2] == 0x03 && c->mon > 1) {  /* WDTR */
                        a->wd[id] = c->mi[3] ? 1 : 2;
                        ax_wr(a, AX_SCSIRATE, c->mi[3] ? AX_WIDEXFER : 0);
                    }
                    c->mii = 0;
                }
            } else if (ph == 0x01)      /* EXTENDED MESSAGE                */
                c->mii = 1;
            else if (ph & 0x80)
                ;                       /* IDENTIFY der Wiederauswahl      */
            else if (ph == 0x02)        /* SAVE DATA POINTER               */
                c->sdp = c->done;
            else if (ph == 0x03)        /* RESTORE POINTERS                */
                c->done = c->sdp;
            else if (ph == 0x04)        /* DISCONNECT                      */
                c->dmsg = 1;
            else {
                c->msg = ph;
                if (ph == 0)
                    c->ok = 1;          /* COMMAND COMPLETE                */
                else if (ph == 0x07 && c->mon > 1 && !a->wd[id])
                    a->wd[id] = 2;      /* MESSAGE REJECT auf WDTR         */
            }
            break;
        default:
            aic_sx0(a, AX_SPIOEN);      /* unbekannt: Byte abnehmen        */
            (void)ax_rd(a, AX_SCSIDATL);
        }
        c->spins = 0;
    }
    if ((a->sx1 & AX_ENSPCHK) && (ax_rd(a, AX_SSTAT1) & AX_SCSIPERR))
        c->perr = 1;                    /* der Chip merkt ihn sich: Befehl
                                           zu Ende fuehren, dann wiederholen */
    aic_sx0(a, 0);
    if (c->ok && c->mon > 1 && !a->wd[id])
        a->wd[id] = 2;                  /* WDTR ohne Antwort: schmal       */
    if (c->ok) {
        c->rc = SCSI_RC(c->stat);
        if (c->perr || (!c->stat && !a->u2 && c->done < c->len && SCSI_FULL(c->cdb[0])))
            c->rc = SCSI_FAIL;          /* Paritaet bzw. Daten fehlen      */
        c->st = AXC_DONE;
    } else if (c->dmsg && !(ax_rd(a, AX_SCSISIG) & AX_BSYI)) {
        c->st = AXC_DISC;               /* kommt per Wiederauswahl zurueck */
        c->t0 = AIC_TICKS();
        a->ndisc++;
    } else {
        c->rc = SCSI_FAIL;
        c->st = AXC_DONE;
        aic_chip_reset(a);
    }
    aic_bus_release(a);
}

/* Ein Geraet waehlt uns wieder aus (Bus frei, SELDI): seinen Befehl
   fortsetzen - wem er auch gehoert */
static void aic_resel(struct aic *a)
{
    uint16_t id = ax_rd(a, AX_SELID) >> 4;
    struct aic_cmd *c = &a->cm[id];
    ax_wr(a, AX_SSTAT0, AX_SELDI);
    if (c->st != AXC_DISC) {            /* niemand erwartet es             */
        aic_bus_reset(a);
        aic_bus_release(a);
        return;
    }
    a->ndisc--;
    a->own = id + 1;
    c->done = c->sdp;                   /* Zeiger wie zuletzt gesichert    */
    ax_wr(a, AX_SCSIRATE, a->wd[id] == 1 ? AX_WIDEXFER : 0);
    ax_wr(a, AX_SXFRCTL1, a->sx1);
    aic_serve(a, c, id);
}

/* Auswahl des Ziels; der Bus ist frei. Kommt dabei eine Wiederauswahl
   dazwischen, wird abgebrochen (der Befehl bleibt AXC_WANT). */
static void aic_select(struct aic *a, struct aic_cmd *c, uint16_t id)
{
    a->own = id + 1;
    c->spins = 0;
    ax_wr(a, AX_SSTAT0, 0xFF & ~AX_SELDI);
    ax_wr(a, AX_SSTAT1, 0xFF);
    ax_wr(a, AX_SXFRCTL1, a->sx1);
    ax_wr(a, AX_SCSIRATE, a->wd[id] == 1 ? AX_WIDEXFER : 0);
    aic_set_id(a, (uint8_t)((id << 4) | a->host));
    ax_wr(a, AX_SCSISEQ, AX_ENSELO | AX_ENAUTOATNO | (a->ndisc ? AX_ENRSELI : 0));  /* mit ATN */
    for (;;) {
        if (ax_rd(a, AX_SSTAT0) & AX_SELDO)
            break;
        if (ax_rd(a, AX_SSTAT0) & AX_SELDI) {  /* ein getrenntes Geraet war schneller */
            ax_wr(a, AX_SCSISEQ, AX_ENRSELI);
            a->own = 0;
            aic_resel(a);
            return;
        }
        if (ax_rd(a, AX_SSTAT1) & AX_SELTO) {
            ax_wr(a, AX_SCSISEQ, 0);
            ax_wr(a, AX_SSTAT1, AX_SELTO);
            c->rc = SCSI_NODEV;
            c->st = AXC_DONE;
            aic_bus_release(a);
            return;
        }
        if (!aic_later2(a, c, AX_SELDO | AX_SELDI, AX_SELTO | AX_SCSIRSTI)) {
            c->rc = SCSI_NODEV;
            c->st = AXC_DONE;
            aic_chip_reset(a);
            aic_bus_release(a);
            return;
        }
    }
    ax_wr(a, AX_SCSISEQ, 0);
    ax_wr(a, AX_SSTAT0, AX_SELDO);
    aic_serve(a, c, id);
}

/* Befehl ausfuehren, t = Frist in Takten. -> SCSI_OK ..., q->rc bleibt.
   Kehrt erst zurueck, wenn er fertig ist; q braucht sie nur am Anfang */
static uint8_t aic_run(struct aic *a, struct scsi_req *q, uint16_t t)
{
    uint8_t id = q->id;
    struct aic_cmd *c = &a->cm[id];
    uint8_t k;

    for (k = 0; k < 12; k++)
        c->cdb[k] = q->cdb[k];
    c->cdblen = q->cdblen;
    c->len = 0;
#if SCSI_SEGS > 1
    for (k = 0; k < q->ns; k++) {
        c->seg[k].phys = q->seg[k].phys;
        c->seg[k].len = q->seg[k].len;
        c->len += q->seg[k].len;
    }
#else
    if (q->ns) {
        c->seg[0].phys = q->seg[0].phys;
        c->len = q->seg[0].len;
    }
#endif
    c->done = c->sdp = 0;
#if SCSI_SEGS > 1
    c->sg = 0;
    c->sgo = 0;
#endif
    c->stat = c->msg = 0xFF;
    c->ok = c->perr = 0;
    c->ci = 0;
    c->moi = c->mii = 0;
    c->mo[0] = a->discon ? 0xC0 : 0x80; /* IDENTIFY, LUN 0, Trennen erlaubt? */
    c->mon = 1;
    if (a->wide && !a->wd[id]) {        /* WDTR: 16 Bit anbieten           */
        c->mo[1] = 0x01;
        c->mo[2] = 0x02;
        c->mo[3] = 0x03;
        c->mo[4] = 0x01;
        c->mon = 5;
    }
    c->t0 = AIC_TICKS();
    c->tmo = t;
    c->st = AXC_WANT;
    for (;;) {
        if (c->st == AXC_DONE)
            break;
        if (!a->own) {                  /* Bus frei: wer zuerst?           */
            if (ax_rd(a, AX_SSTAT0) & AX_SELDI) {
                aic_resel(a);
                continue;
            }
            if (c->st == AXC_WANT) {
                aic_select(a, c, id);
                continue;
            }
        }
        if (c->st == AXC_ON) {          /* ein anderer fuehrt ihn gerade   */
            AIC_LOCK();                 /* (seine eigene Frist gilt)       */
            AIC_SLEEP(a, 2);
            continue;
        }
        if (!aic_wait_ev(a, c->t0, c->tmo)) {  /* Frist um */
            if (c->st == AXC_DISC) {    /* Geraet kam nicht zurueck        */
                a->ndisc--;
                if (!a->own) {
                    aic_bus_reset(a);
                    aic_bus_release(a);
                }
            }
            c->rc = c->st == AXC_WANT ? SCSI_NODEV : SCSI_FAIL;
            break;
        }
    }
    c->st = 0;
    return c->rc;
}

static void aic_stop(struct aic *a)     /* keine Interrupts, keine         */
{                                       /* Wiederauswahl mehr              */
    ax_wr(a, AX_SCSISEQ, 0);
    ax_wr(a, AX_HCNTRL, a->hcb);
}

#endif
