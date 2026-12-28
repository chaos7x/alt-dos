/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * IDE.SYS - Treiber fuer IDE-Platten (ATA) an bis zu acht Kanaelen
 *
 * Primaerer Kanal 1F0h/3F6h, sekundaerer 170h/376h, seit 6.7 dazu
 * Controller am PCI im nativen Modus (Ports und IRQ aus den BARs: CMD
 * 646/648/649, Promise Ultra) und der dritte und vierte Kanal am ISA-Bus
 * (1E8h/3EEh, 168h/36Eh), je Master und Slave: bis zu acht Geraete,
 * Einheiten in dieser Reihenfolge. ATAPI-CD-ROMs
 * sind Einheiten mit 2048-Byte-Bloecken (PACKET + READ(10), nur lesend);
 * ein Dateisystem bekommen sie ueber IFS=ISO9660.IFS.
 *
 * PIO-Modus mit Interrupt: IRQ 14 (primaer) und 15 (sekundaer) per DevHlp
 * SetIRQ. Waehrend die Platte arbeitet, schlaeft der Task (ProcBlock), und
 * andere laufen weiter; die Interruptroutine weckt ihn (ProcRun). Der
 * Status wird danach trotzdem geprueft - der Interrupt beschleunigt nur.
 * Bleibt er aus, obwohl das Geraet fertig ist (Frist 2 Takte), zaehlt das
 * als Fehltreffer; nach dreien fragt der Kanal wieder nur ab wie frueher.
 * /NOIRQ in der CONFIG.SYS schaltet die Interrupts ab. LBA28, wenn die Platte es kann, sonst CHS mit der
 * aktuellen Geometrie der Platte (die das BIOS beim Start eingestellt hat) -
 * Platten aus der 286-Zeit kennen oft kein LBA.
 *
 * Erkennung liest zuerst: Ein unbelegter Kanal liefert FFh (oder 7Fh) im
 * Status, erst danach wird ein Laufwerk ausgewaehlt und IDENTIFY gesendet.
 *
 * Aeltere Controller mit denselben Registern: Der WD1003 (MFM/RLL) kennt
 * kein IDENTIFY und bricht es ab (ERR, Fehlerregister ABRT). Die Geometrie
 * steht dann nur in der Tabelle des BIOS (INT 41h/46h, vom Kernel beim
 * Start gesichert, DH_BIOSDISK) - nur am primaeren Kanal, nur fuer die
 * Platten, die das BIOS kennt. Sie wird mit zwei Lesezugriffen geprueft
 * (erster und letzter Sektor der ersten Spur). Der WD1007 (ESDI) liefert
 * IDENTIFY, aber mit der Rohgeometrie; das BIOS stellt oft eine kleinere
 * ein (eine Spur oder einen Sektor weniger). Bei CHS ohne gueltige
 * "aktuelle Geometrie" (Wort 53) gilt deshalb die des BIOS, wenn sie in die
 * Platte passt. Die gewaehlte Geometrie wird mit INITIALIZE DRIVE
 * PARAMETERS (91h) eingestellt, damit Treiber und Controller sie teilen.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "cdaudio.h"

#define R_DATA      0
#define R_ERROR     1
#define R_COUNT     2
#define R_SECTOR    3
#define R_CYL_LO    4
#define R_CYL_HI    5
#define R_DRIVE     6
#define R_STATUS    7
#define R_CMD       7

#define ST_BSY      0x80
#define ST_DRDY     0x40
#define ST_DRQ      0x08
#define ST_ERR      0x01
#define ST_DF       0x20                /* Geraetefehler                  */

#define TMO_RW      3000                /* Lesen/Schreiben: 30 s wie Linux -
                                           Platten korrigieren lange selbst */
#define TMO_NEW     500                 /* DMA, die noch nie klappte      */
#define TMO_SICK    300                 /* Kanal antwortete zuletzt nicht */

#define NUNIT       8                   /* = DRV_MAXUNITS                  */
#define NCHAN       8                   /* Sperrgruppen 0-7                */

struct unit {
    unsigned       base, ctl;           /* Befehlsregister, Steuerregister */
    unsigned char  ch;                  /* Kanal, Index in chan[]          */
    unsigned char  sel;                 /* 00h Master, 10h Slave           */
    unsigned char  chs;
    unsigned char  atapi;               /* CD-ROM: Paketbefehle            */
    unsigned char  old;                 /* WD1003: kein IDENTIFY, kein FLUSH */
    unsigned char  fls;                 /* kennt FLUSH CACHE (IDENTIFY)    */
    unsigned char  lba48;               /* Platte ueber 128 GB (EXT-Befehle) */
    unsigned char  udma;                /* UDMA-Modi 0-2 der Platte (Bitmaske) */
    unsigned char  mode;                /* eingestellt: 0 keiner, 1-3 MWDMA 0-2,
                                           10h+n UDMA n                   */
    unsigned char  dma;                 /* 1 DMA-Modus eingestellt, 2 nur
                                           moeglich (mit /DMA einstellen),
                                           3 Busmaster benutzen         */
    unsigned char  dmaok;               /* DMA hat schon geklappt        */
    unsigned       cyls, heads, spt;
};

static struct unit unit[NUNIT];
static int nunit;
static unsigned short id[256];
static char line[128];                  /* Zeile fuers Startprotokoll   */

/* Kanaele: 0 und 1 sind fest der primaere und der sekundaere, dahinter die
   gefundenen: erst PCI (nativer Modus), dann der dritte und vierte am ISA */
#define IRQ_WAIT    2                   /* Takte bis zum Blick auf den Status */
#define CK_PRI      0
#define CK_SEC      1
#define CK_TER      2
#define CK_QUA      3
#define CK_PCI0     4                   /* erster Kanal eines PCI-Geraets  */
#define CK_PCI1     5
static struct chan {
    unsigned       base, ctl;           /* Befehlsregister, Steuerregister */
    unsigned       bm;                  /* Busmaster-Register, 0 = keine   */
    unsigned       loc;                 /* PCI-Ort (CK_PCI*)               */
    unsigned char  kind;                /* CK_*                            */
    unsigned char  irq;                 /* 0 = keiner                      */
    unsigned char  grp;                 /* Sperrgruppe (CMD 640: beide
                                           Kanaele zusammen)               */
    unsigned char  cmd;                 /* CMD 646-649: Interruptbits in
                                           MRDMODE (Busmaster + 1)         */
    unsigned char  tx2;                 /* Promise ab Ultra100 TX2: stellt
                                           sich nach SET FEATURES selbst ein */
    unsigned char  on;                  /* Interrupt benutzen              */
    unsigned char  miss;                /* Fehltreffer in Folge            */
    unsigned char  units;               /* Einheiten an diesem Kanal       */
    unsigned char  sick;                /* Reset half nicht: kurze Fristen */
    volatile unsigned char done;        /* Interrupt kam                   */
} chan[NCHAN];
static int nchan;

/* (x / d) in einem Schritt, x >> 16 muss kleiner als d sein;
   -> Rest << 16 | Quotient (DIV ohne Watcom-Hilfsroutinen) */
unsigned long divstep(unsigned long x, unsigned d);
#pragma aux divstep = "div bx" parm [dx ax] [bx] value [dx ax];

/* 32 Bit durch 16 Bit; -> Quotient, *rem = Rest (rem muss static sein) */
static unsigned long div32(unsigned long x, unsigned d, unsigned *rem)
{
    unsigned hi = (unsigned)(x >> 16);
    unsigned long t = divstep(((unsigned long)(hi % d) << 16) | (unsigned)x, d);
    *rem = (unsigned)(t >> 16);
    return ((unsigned long)(hi / d) << 16) | (unsigned)t;
}

/* n Takte schlafen */
static void nap(unsigned n)
{
    cli();
    proc_block(0x7E, n);
}

/* ca. 400 ns nach einem Laufwerkswechsel: Steuerregister viermal lesen */
static void settle(unsigned ctl)
{
    inp(ctl); inp(ctl); inp(ctl); inp(ctl);
}

/* warten, bis BSY weg ist und (mask & status) == want; 0 = ok, -1 = das
   Geraet meldet einen Fehler (err: welche Statusbits das sind), -2 = Frist
   um. Nach einer Zehntelsekunde wird dazwischen je einen Takt geschlafen,
   damit andere Tasks auch im Abfragebetrieb weiterlaufen */
static int wait_st(unsigned base, unsigned char mask, unsigned char want,
                   unsigned t, unsigned char err)
{
    unsigned start = ticks(), w;
    unsigned char s;
    for (;;) {
        s = inp(base + R_STATUS);
        if (!(s & ST_BSY)) {
            if (s & err)
                return -1;
            if ((s & mask) == want)
                return 0;
        }
        w = ticks() - start;
        if (w > t)
            return -2;
        if (w > 10)
            nap(1);
    }
}

static int wait_status(unsigned base, unsigned char mask, unsigned char want,
                       unsigned t)
{
    return wait_st(base, mask, want, t, ST_ERR);
}

/* Statusbits, die einen Fehler melden: bei Platten auch DF (Geraetefehler,
   beim WD1003 Schreibfehler); bei ATAPI hat Bit 5 noch andere Aufgaben */
#define ERRBITS(u)  ((unsigned char)((u)->atapi ? ST_ERR : ST_ERR | ST_DF))

/* warten, bis BSY weg ist - vor einem neuen Befehl. Ein gesetztes ERR
   stammt vom vorigen Befehl (z. B. FLUSH CACHE, den alte Platten
   abbrechen) und bleibt stehen, bis der naechste kommt: hier egal. */
static int wait_idle(unsigned base, unsigned t)
{
    unsigned start = ticks();
    while (inp(base + R_STATUS) & ST_BSY)
        if ((unsigned)(ticks() - start) > t)
            return -1;
    return 0;
}

/* Interruptroutine: Status lesen quittiert den Interrupt am Laufwerk. Am
   PCI teilen sich beide Kanaele (und andere Karten) eine Leitung: jeden
   Kanal bedienen, der sie benutzt. Ein Weckruf zu viel schadet nicht,
   wait_irq prueft immer den Status. Die CMD-Chips halten den Interrupt
   ausserdem in MRDMODE fest (mit 1 loeschen) */
static void ide_irq(unsigned n)
{
    int ch;
    struct chan *c = chan;
    for (ch = 0; ch < nchan; ch++, c++) {
        if (!c->on || c->irq != n)
            continue;
        inp(c->base + R_STATUS);
        if (c->kind >= CK_PCI0 && c->bm) {
            if (c->cmd)
                outp(c->bm + 1, (unsigned char)((inp(c->bm + 1) & 0xF3) | c->cmd));
            if (!(inp(c->bm) & 1))      /* waehrend der DMA wertet         */
                outp(c->bm + 2, (unsigned char)((inp(c->bm + 2) & 0x60) | 4));
        }                               /* dma_xfer den Status aus         */
        c->done = 1;
        proc_run(ch + 1);
    }
}

/* Kanal fragt ab jetzt ab: IRQ zurueckgeben, wenn ihn kein anderer Kanal
   mehr benutzt */
static void irq_off(struct chan *c)
{
    int i;
    for (i = 0; i < nchan; i++)
        if (chan[i].on && chan[i].irq == c->irq)
            return;
    unset_irq(c->irq);
}

/* wie wait_status, aber der Task schlaeft bis zum Interrupt des Kanals.
   Vorher (bei ausgegebenem Befehl bzw. vor dem Datentransfer) muss
   chan[].done geloescht sein. */
static int wait_irq(struct unit *u, unsigned char mask, unsigned char want,
                    unsigned t)
{
    struct chan *c = &chan[u->ch];
    unsigned start = ticks(), r;
    unsigned char s, err = ERRBITS(u);

    while (c->on) {
        s = inp(u->base + R_STATUS);
        if (!(s & ST_BSY) && ((s & err) || (s & mask) == want))
            break;
        if ((unsigned)(ticks() - start) > t)
            return -2;
        cli();
        if (c->done) {                  /* kam schon: nicht schlafen    */
            sti();
            r = 0;
        } else
            r = proc_block(u->ch + 1, IRQ_WAIT);
        if (r == 0)
            c->miss = 0;
        else {                          /* Frist um: fertig ohne Interrupt? */
            s = inp(u->base + R_STATUS);
            if (!c->done && !(s & ST_BSY) && ((s & err) || (s & mask) == want) &&
                ++c->miss >= 3) {
                c->on = 0;              /* kommt nicht: wieder abfragen */
                irq_off(c);
                scat(udec(scat(line, "IDE.SYS: IRQ "), c->irq),
                     " bleibt aus, Abfragebetrieb\n");
                dputs(line);
            }
        }
        c->done = 0;
    }
    return wait_st(u->base, mask, want, t, err);
}

/* ---- Busmaster-DMA (SFF-8038i: PIIX & Co.) ------------------------------
   Der IDE-Controller am PCI (Klasse 01/01, Prog-IF Bit 7) hat je Kanal drei
   Register ab BAR 4: Befehl (+0: Bit 0 Start, Bit 3 zum Speicher), Status
   (+2: Bit 0 aktiv, 1 Fehler, 2 Interrupt; 1/2 werden mit 1 geloescht)
   und die physische Adresse der PRD-Tabelle (+4). Ein PRD-Eintrag:
   Adresse (32 Bit), Laenge (16 Bit, 0 = 64 KB), Bit 15 des letzten Worts =
   letzter Eintrag; kein Eintrag darf eine 64-KB-Grenze ueberqueren. Nur im
   Kompatibilitaetsmodus (Ports 1F0h/170h, IRQ 14/15) - so stellen PIIX3/4
   und QEMU den Controller ein; Kanaele im nativen Modus traegt pci_dev ein. Die Platte bekommt READ/WRITE DMA (C8h/CAh),
   wenn ein DMA-Modus eingestellt ist (Wort 63/88 - das macht das BIOS). */
static int issue(struct unit *u, unsigned long l, unsigned n, unsigned char cmd);
void outl(unsigned port, unsigned lo, unsigned hi);
#ifdef CPU386                           /* 6.0: Treiber sind 386-Code  */
#pragma aux outl = "push ebx" "shl ebx,16" "mov bx,ax" "xchg eax,ebx" \
    "out dx,eax" "xchg eax,ebx" "pop ebx" \
    __parm [__dx] [__ax] [__bx] __modify __exact [];
#else                                   /* 5.x (286): ohne PCI gibt es keinen
                                           Busmaster - nie aufgerufen   */
#pragma aux outl = "out dx,ax" "inc dx" "inc dx" "mov ax,bx" "out dx,ax" \
    __parm [__dx] [__ax] [__bx] __modify [__ax __dx];
#endif

static unsigned bm_loc;                 /* PCI-Ort des Controllers der
                                           beiden ersten Kanaele         */
static unsigned bm_piix4;               /* Intel PIIX4 (8086:7111): UDMA 0-2
                                           selbst einstellbar             */
static unsigned char prdbuf[NCHAN * 16 + 16];        /* PRD-Tabellen je Kanal, je 16
                                           Byte auf 16 ausgerichtet (keine
                                           64-KB-Grenze)                 */
static unsigned long drv_lin;           /* physische Basis des Treibers  */
static unsigned long prd_phys;          /* Tabelle des Kanals 0          */
static unsigned prd_off;                /* dieselbe im eigenen DS        */

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void bm_find(void)
{
    struct drv_req __far *r = REQ;
    unsigned loc, n;
    unsigned long v;
    int ch;
    char *p;

    if (has_opt(r->args, "/NODMA"))
        return;
    for (n = 0; (loc = devhlp(DH_PCICLASS, n, 0x0101, 0)) != 0xFFFF; n++) {
        v = pci_rd(loc, 0x08);
        if (!(v & 0x8000UL) || (v & 0x0500UL))  /* kein Busmaster bzw.  */
            continue;                           /* nativer Modus         */
        v = pci_rd(loc, 0x20);                  /* BAR 4: I/O            */
        if (!(v & 1) || !(v & 0xFFFC))
            continue;
        chan[0].bm = (unsigned)v & 0xFFFC;
        chan[1].bm = chan[0].bm + 8;
        bm_loc = loc;
        bm_piix4 = pci_rd(loc, 0x00) == 0x71118086UL;
        v = pci_rd(loc, 0x04);
        if (!(v & 4))                           /* Busmaster an          */
            pci_wr(loc, 0x04, v | 5, 2);
        for (ch = 0; ch < 2; ch++)
            if (chan[ch].units) {
                claim(RES_IO, chan[ch].bm, 8);
                outp(chan[ch].bm + 2, (unsigned char)(inp(chan[ch].bm + 2) | 6));
            }
        p = scat(line, "  IDE-Busmaster an ");
        p = hex(p, chan[0].bm, 4);
        scat(p, "h\n");
        dputs(line);
        return;
    }
}
#pragma code_seg("_TEXT", "CODE")

/* n Sektoren ab l per DMA; 0 = ok, -1 = Fehler vom Geraet, -2 = Frist um,
   -3 = Fehler des Busmasters */
static int dma_xfer(struct drv_req __far *r, struct unit *u, unsigned long l,
                    unsigned n, int write)
{
    unsigned bm = chan[u->ch].bm, k = 0;
    unsigned long *pr = (unsigned long *)(prd_off + (u->ch << 4));
    unsigned long a = r->buf_phys, len = (unsigned long)n << 9, piece;
    unsigned char st, dir = (unsigned char)(write ? 0 : 8);
    int rc;

    while (len) {                               /* an 64 KB teilen       */
        piece = 0x10000UL - (a & 0xFFFFUL);
        if (piece > len)
            piece = len;
        pr[k++] = a;
        pr[k++] = piece & 0xFFFFUL;
        a += piece;
        len -= piece;
    }
    pr[k - 1] |= 0x80000000UL;                  /* letzter Eintrag       */
    outp(bm, 0);
    outp(bm + 2, (unsigned char)(inp(bm + 2) | 6));
    a = prd_phys + (u->ch << 4);
    outl(bm + 4, (unsigned)a, (unsigned)(a >> 16));
    outp(bm, dir);
    if ((rc = issue(u, l, n, write ? 0xCA : 0xC8)) != 0)
        return rc;
    outp(bm, (unsigned char)(dir | 1));         /* los                   */
    rc = wait_irq(u, ST_DRQ, 0, chan[u->ch].sick ? TMO_SICK : u->dmaok ? TMO_RW : TMO_NEW);
    if (rc) {                                   /* Platte nicht fertig   */
        outp(bm, dir);
        return rc;
    }
    for (k = 0; k < 1000 && (inp(bm + 2) & 1); k++)
        ;                                       /* letzte Bytes          */
    st = inp(bm + 2);                           /* vor dem Anhalten: das
                                                   loescht Bit 0. Laeuft er
                                                   noch, kam zu wenig     */
    outp(bm, dir);
    outp(bm + 2, (unsigned char)(st | 6));
    if (inp(u->base + R_STATUS) & (ST_ERR | ST_DF))
        return -1;
    if (st & 3)
        return -3;
    u->dmaok = 1;
    return 0;
}

/* Modellname (Bytes vertauscht) an p anhaengen */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *model(char *p)
{
    char *q = p;
    int i;
    for (i = 27; i < 47; i++) {
        *p++ = (char)(id[i] >> 8);
        *p++ = (char)id[i];
    }
    while (p > q && (p[-1] == ' ' || p[-1] == 0))
        p--;
    *p = 0;
    if (p == q)                             /* ESDI: oft ohne Namen     */
        p = scat(p, "Platte ohne Namen");
    return p;
}
#pragma code_seg("_TEXT", "CODE")

/* Name des Kanals nach line[], gibt das Ende zurueck */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *cname(int ch)
{
    struct chan *c = &chan[ch];
    char *p;
    if (c->kind < CK_PCI0)
        return scat(line, c->kind == CK_PRI ? "  IDE prim\x84r" :
                          c->kind == CK_SEC ? "  IDE sekund\x84r" :
                          c->kind == CK_TER ? "  IDE terti\x84r" : "  IDE quart\x84r");
    p = scat(line, "  IDE PCI ");
    p = hex(p, c->loc >> 8, 2);
    p = scat(p, ":");
    p = hex(p, (c->loc >> 3) & 31, 2);
    return scat(p, c->kind == CK_PCI0 ? " Kanal 1" : " Kanal 2");
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static char *where(int ch, int dev)
{
    return scat(cname(ch), dev ? " Slave: " : " Master: ");
}
#pragma code_seg("_TEXT", "CODE")

/* Sektoren von cyls x heads x spt (ohne __U4M) */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static unsigned long chs_size(unsigned cyls, unsigned heads, unsigned spt)
{
    unsigned long n = 0, t = 0;
    unsigned i;
    for (i = 0; i < spt; i++)
        t += heads;
    for (i = 0; i < cyls; i++)
        n += t;
    return n;
}
#pragma code_seg("_TEXT", "CODE")

/* Befehl fuer n Sektoren ab l ausgeben (Register setzen, Befehl schreiben);
   0 = ok, -2 = Laufwerk belegt, -1 = Adresse ausserhalb */
static int issue(struct unit *u, unsigned long l, unsigned n, unsigned char cmd)
{
    static unsigned secs[NCHAN], heads[NCHAN];      /* static: SS ist nicht DS (-zu);
                                               je Kanal (beide gleichzeitig) */
#define sec secs[u->ch]
#define head heads[u->ch]
    unsigned long track;
    unsigned cyl = 0, b = u->base;

    if (u->chs) {
        track = div32(l, u->spt, &sec);
        cyl = (unsigned)div32(track, u->heads, &head);
        if (cyl >= u->cyls)
            return -1;
    }
    outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel));
    settle(u->ctl);
    if (wait_idle(b, 300))
        return -2;
    if (u->chs) {
        outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel | head));
        outp(b + R_COUNT, (unsigned char)n);
        outp(b + R_SECTOR, (unsigned char)(sec + 1));   /* ab 1      */
        outp(b + R_CYL_LO, (unsigned char)cyl);
        outp(b + R_CYL_HI, (unsigned char)(cyl >> 8));
    } else if (u->lba48 && l + n > 0x0FFFFFFFUL) {
        /* LBA48 nur hinter der 28-Bit-Grenze (128 GB): jedes Register
           zweimal, erst die hohen Bytes (Zaehler 15-8, LBA 31-24, 39-32,
           47-40 - die beiden oberen sind bei 32-Bit-Sektornummern 0),
           dann die niedrigen; Befehl als EXT-Fassung */
        outp(b + R_DRIVE, (unsigned char)(0xE0 | u->sel));
        outp(b + R_COUNT, 0);
        outp(b + R_SECTOR, (unsigned char)(l >> 24));
        outp(b + R_CYL_LO, 0);
        outp(b + R_CYL_HI, 0);
        outp(b + R_COUNT, (unsigned char)n);
        outp(b + R_SECTOR, (unsigned char)l);
        outp(b + R_CYL_LO, (unsigned char)(l >> 8));
        outp(b + R_CYL_HI, (unsigned char)(l >> 16));
        cmd = cmd == 0x20 ? 0x24 : cmd == 0x30 ? 0x34 : cmd == 0xC8 ? 0x25 :
              cmd == 0xCA ? 0x35 : cmd;
    } else {
        outp(b + R_DRIVE, (unsigned char)(0xE0 | u->sel |
                                           ((unsigned)(l >> 24) & 0x0F)));
        outp(b + R_COUNT, (unsigned char)n);
        outp(b + R_SECTOR, (unsigned char)l);
        outp(b + R_CYL_LO, (unsigned char)(l >> 8));
        outp(b + R_CYL_HI, (unsigned char)(l >> 16));
    }
    settle(u->ctl);
    chan[u->ch].done = 0;
    outp(b + R_CMD, cmd);
    settle(u->ctl);
    return 0;
}
#undef sec
#undef head

/* einen Sektor nach id[] lesen (Pruefung der Geometrie); 0 = ok */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int test_read(struct unit *u, unsigned long l)
{
    if (issue(u, l, 1, 0x20) || wait_status(u->base, ST_DRQ, ST_DRQ, 300))
        return -1;
    insw_far(u->base + R_DATA, (void __far *)id, 256);
    return 0;
}
#pragma code_seg("_TEXT", "CODE")

/* INITIALIZE DRIVE PARAMETERS: Koepfe und Sektoren je Spur einstellen
   (auch nach dem Aufwachen, DRV_RESUME) */
static int set_geometry(struct unit *u)
{
    unsigned b = u->base;
    outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel));
    settle(u->ctl);
    if (wait_idle(b, 300))
        return -1;
    outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel | ((u->heads - 1) & 0x0F)));
    outp(b + R_COUNT, (unsigned char)u->spt);
    settle(u->ctl);
    outp(b + R_CMD, 0x91);
    settle(u->ctl);
    return wait_status(b, 0, 0, 300);
}

/* Geometrie aus der BIOS-Tabelle (INT 41h/46h) der Platte dev am
   primaeren Kanal; 0 = gueltig. Uebersetzende BIOS (Signatur A0h im
   Byte 3) legen dort die echte Geometrie ab. */
static unsigned char fdpt[16];

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int bios_geometry(int ch, int dev, unsigned *cyls, unsigned *heads,
                         unsigned *spt)
{
    if (ch != 0 || devhlp(DH_BIOSDISK, 0, (unsigned)dev, (unsigned)fdpt))
        return -1;
    if (fdpt[3] == 0xA0) {
        *cyls = fdpt[9] | (fdpt[10] << 8);
        *heads = fdpt[11];
        *spt = fdpt[4];
    } else {
        *cyls = fdpt[0] | (fdpt[1] << 8);
        *heads = fdpt[2];
        *spt = fdpt[14];
    }
    if (*cyls == 0 || *cyls > 4096 || *heads == 0 || *heads > 16 ||
        *spt == 0 || *spt > 63)
        return -1;
    return 0;
}
#pragma code_seg("_TEXT", "CODE")

/* Platte ohne IDENTIFY (WD1003, MFM/RLL) */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void old_disk(int ch, int dev)
{
    struct drv_req __far *r = REQ;
    struct unit *u;
    unsigned long n;
    char *p;

    if (nunit == NUNIT)
        return;
    u = &unit[nunit];
    p = where(ch, dev);
    if (bios_geometry(ch, dev, &u->cyls, &u->heads, &u->spt)) {
        scat(p, "kein IDENTIFY, Geometrie unbekannt\n");
        dputs(line);
        return;
    }
    u->base = chan[ch].base;
    u->ctl = chan[ch].ctl;
    u->ch = (unsigned char)ch;
    u->sel = (unsigned char)(dev << 4);
    u->chs = 1;
    u->atapi = 0;
    u->old = 1;
    /* Geometrie pruefen: Sektor 1 und letzter Sektor der ersten Spur
       (falsche Kopf- oder Sektorzahl -> Fehler) - nur lesen */
    if (set_geometry(u) || test_read(u, 0) ||
        test_read(u, (unsigned long)(u->heads * u->spt - 1))) {
        scat(p, "kein IDENTIFY, BIOS-Geometrie passt nicht\n");
        dputs(line);
        return;
    }
    n = chs_size(u->cyls, u->heads, u->spt);
    r->blocks[nunit] = n;
    r->bsize[nunit] = (unsigned short)DRV_BS_GROUP(chan[ch].grp);
    nunit++;
    chan[ch].units++;
    /* echte WD1003-Platten: 17 Sektoren je Spur (MFM) oder 26 (RLL);
       mehr gibt es nur im Emulator */
    p = scat(p, u->spt <= 17 ? "MFM-Platte" : u->spt <= 26 ? "RLL-Platte" : "MFM/RLL-Platte");
    p = scat(p, " (WD1003), ");
    p = udec(p, (unsigned)(n >> 11));
    p = scat(p, " MB, CHS ");
    p = udec(p, u->cyls);
    p = scat(p, "/");
    p = udec(p, u->heads);
    p = scat(p, "/");
    p = udec(p, u->spt);
    scat(p, "\n");
    dputs(line);
}
#pragma code_seg("_TEXT", "CODE")

/* ein Geraet pruefen; meldet Platten als Einheit, ATAPI nur im Protokoll */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void probe(int ch, int dev)
{
    struct drv_req __far *r = REQ;
    unsigned base = chan[ch].base, ctl = chan[ch].ctl;
    struct unit *u;
    unsigned long n;
    unsigned char s, sig1, sig2;
    static unsigned c, h, sp;               /* static: SS ist nicht DS (-zu) */
    char *p;
    int bios, i;

    outp(base + R_DRIVE, (unsigned char)(0xA0 | (dev << 4)));
    settle(ctl);
    s = inp(base + R_STATUS);
    if (s == 0x00) {
        /* ATAPI-Geraete loeschen DRDY nach dem Reset (ATA-4): Status 00h,
           aber Signatur 14h/EBh im Zylinderregister (86Box ide_isa). Hat
           das BIOS inzwischen mit der Platte am selben Kanal gearbeitet,
           ist auch die Signatur ueberschrieben (CD als Slave, MR BIOS auf
           dem 286, 26.12.2026) - daher immer IDENTIFY PACKET DEVICE:
           fehlt das Geraet, bleibt der Status 00h */
        goto atapi;
    }
    if (s == 0xFF || s == 0x7F)
        return;                             /* kein Geraet              */
    if (wait_status(base, 0, 0, 100) && !(inp(base + R_STATUS) & ST_ERR))
        return;

    outp(base + R_CMD, 0xEC);               /* IDENTIFY DEVICE          */
    settle(ctl);
    if (inp(base + R_STATUS) == 0)
        return;
    if (wait_status(base, ST_DRQ, ST_DRQ, 300)) {
        /* abgelehnt: ATAPI meldet sich mit der Signatur 14h/EBh */
        sig1 = inp(base + R_CYL_LO);
        sig2 = inp(base + R_CYL_HI);
        if (sig1 != 0x14 || sig2 != 0xEB) {
            /* WD1003: IDENTIFY sauber abgebrochen -> Geometrie vom BIOS */
            if ((inp(base + R_STATUS) & (ST_BSY | ST_ERR)) == ST_ERR &&
                (inp(base + R_ERROR) & 0x04) && ch < 2)
                old_disk(ch, dev);
            return;
        }
atapi:
        outp(base + R_CMD, 0xA1);           /* IDENTIFY PACKET DEVICE   */
        settle(ctl);
        if (inp(base + R_STATUS) == 0)
            return;                         /* kein Geraet              */
        if (wait_status(base, ST_DRQ, ST_DRQ, 300))
            return;
        insw_far(base + R_DATA, (void __far *)id, 256);
        p = where(ch, dev);
        if (((id[0] >> 8) & 0x1F) != 5 || nunit == NUNIT) {
            p = scat(p, "ATAPI-Ger\x84t ");
            p = model(p);
            scat(p, " (nicht unterst\x81tzt)\n");
            dputs(line);
            return;
        }
        u = &unit[nunit];
        u->base = base;
        u->ctl = ctl;
        u->ch = (unsigned char)ch;
        u->sel = (unsigned char)(dev << 4);
        u->chs = 0;
        u->atapi = 1;
        r->blocks[nunit] = 0xFFFFFFFFUL;    /* Groesse haengt an der CD */
        r->bsize[nunit] = (unsigned short)(2048 | DRV_BS_GROUP(chan[ch].grp));
        nunit++;
        chan[ch].units++;
        p = scat(p, "CD-ROM ");
        p = model(p);
        scat(p, "\n");
        dputs(line);
        return;
    }
    insw_far(base + R_DATA, (void __far *)id, 256);
    if (nunit == NUNIT || id[0] & 0x8000)   /* Bit 15: kein ATA-Geraet  */
        return;

    u = &unit[nunit];
    u->base = base;
    u->ctl = ctl;
    u->ch = (unsigned char)ch;
    u->sel = (unsigned char)(dev << 4);
    u->chs = 0;
    u->atapi = 0;
    u->old = 0;
    u->dma = 0;
    u->lba48 = 0;
    u->udma = (unsigned char)((id[53] & 4) ? id[88] & 0x07 : 0);
    u->mode = 0;
    if (id[49] & 0x0100) {                  /* DMA moeglich             */
        if ((id[53] & 4) && (id[88] & 0x7F00)) {
            u->dma = 1;                     /* UDMA eingestellt (BIOS)  */
            for (i = 0; i < 7 && !(id[88] & (0x100 << i)); i++)
                ;
            u->mode = (unsigned char)(0x10 + i);
        } else if (id[63] & 0x0700) {
            u->dma = 1;                     /* MWDMA eingestellt        */
            u->mode = (unsigned char)(id[63] & 0x0400 ? 3 : id[63] & 0x0200 ? 2 : 1);
        } else if ((id[63] & 0x0004) || u->udma)
            u->dma = 2;                     /* ginge, mit /DMA einstellen */
    }
    bios = 0;
    u->fls = (id[83] & 0xD000) == 0x5000;
    n = id[60] | ((unsigned long)id[61] << 16);     /* LBA-Sektoren */
    if ((id[83] & 0x4400) == 0x4400 && (id[49] & 0x0200)) {   /* LBA48 */
        unsigned long n48 = id[100] | ((unsigned long)id[101] << 16);
        if (id[102] || id[103])
            n48 = 0xFFFFFFFFUL;         /* ueber 2 TB: Kernel rechnet 32 Bit */
        if (n48 > 0x0FFFFFFFUL) {
            n = n48;
            u->lba48 = 1;
        }
    }
    if (!(id[49] & 0x0200) || n == 0) {
        /* kein LBA: aktuelle Geometrie (Wort 54-56); sonst die des BIOS,
           wenn sie in die Platte passt (ESDI: BIOS stellt weniger ein),
           sonst die Grundgeometrie - dann selbst einstellen */
        u->chs = 1;
        if ((id[53] & 1) && id[54] && id[55] && id[56]) {
            u->cyls = id[54]; u->heads = id[55]; u->spt = id[56];
        } else {
            u->cyls = id[1]; u->heads = id[3]; u->spt = id[6];
            if (bios_geometry(ch, dev, &c, &h, &sp) == 0 && h <= 16 &&
                chs_size(c, h, sp) <= chs_size(u->cyls, u->heads, u->spt)) {
                u->cyls = c; u->heads = h; u->spt = sp;
                bios = 1;
            }
            if (u->cyls == 0 || u->heads == 0 || u->heads > 16 ||
                u->spt == 0 || u->spt > 255 || set_geometry(u))
                return;
        }
        if (u->cyls == 0 || u->heads == 0 || u->heads > 16 ||
            u->spt == 0 || u->spt > 255)
            return;
        n = chs_size(u->cyls, u->heads, u->spt);
    }
    r->blocks[nunit] = n;
    r->bsize[nunit] = (unsigned short)DRV_BS_GROUP(chan[ch].grp);
    nunit++;
    chan[ch].units++;

    p = where(ch, dev);
    p = model(p);
    p = scat(p, ", ");
    if ((n >> 11) > 65535UL) {          /* ab 64 GB in GB              */
        p = udec(p, (unsigned)(n >> 21));
        scat(p, u->lba48 ? " GB (LBA48)\n" : " GB\n");
    } else {
        p = udec(p, (unsigned)(n >> 11));
        scat(p, !u->chs ? " MB\n" : bios ? " MB (CHS, BIOS)\n" : " MB (CHS)\n");
    }
    dputs(line);
}
#pragma code_seg("_TEXT", "CODE")

/* SET FEATURES 03h (Transfermodus): 22h Multiword-DMA 2, 40h+n UDMA n
   (nur mit /DMA, wenn das BIOS keinen Modus eingestellt hat - z. B.
   SeaBIOS in QEMU; nach dem Aufwachen erneut); 0 = ok */
static int set_xfer(struct unit *u, unsigned char m)
{
    unsigned b = u->base;
    outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel));
    settle(u->ctl);
    if (wait_idle(b, 300))
        return -1;
    outp(b + R_ERROR, 0x03);
    outp(b + R_COUNT, m);
    outp(b + R_CMD, 0xEF);
    settle(u->ctl);
    return wait_status(b, 0, 0, 300);
}

/* PIIX4: UDMA m (0-2) fuer u beim Laufwerk und im Chipsatz einstellen
   (48h UDMACTL, 4Ah UDMATIM); 0 = ok */
static int piix4_udma(struct unit *u, unsigned m)
{
    unsigned dv = u->sel ? 1 : 0, b = u->ch * 2 + dv, k = 16 + u->ch * 8 + dv * 4;
    unsigned long v;
    if (set_xfer(u, (unsigned char)(0x40 | m)))
        return -1;
    v = pci_rd(bm_loc, 0x48);
    v |= 1UL << b;
    v &= ~(3UL << k);
    v |= (unsigned long)m << k;
    pci_wr(bm_loc, 0x48, v, 4);
    u->mode = (unsigned char)(0x10 + m);
    return 0;
}

/* Nach Pruefsummenfehlern (ICRC: Kabel, Stecker) eine UDMA-Stufe tiefer.
   Nur, wo sich auch die Schreibseite des Controllers umstellen laesst: am
   PIIX4 und an den Promise TX2, die SET FEATURES selbst mitlesen; sonst
   schickte der Controller weiter im alten Takt. 0 = ok */
static int udma_down(struct unit *u)
{
    unsigned m = u->mode & 0x0F;
    if (!(u->mode & 0x10) || m == 0)
        return -1;
    m--;
    if (chan[u->ch].tx2) {
        if (set_xfer(u, (unsigned char)(0x40 | m)))
            return -1;
        u->mode = (unsigned char)(0x10 + m);
    } else if (!bm_piix4 || u->ch > 1 || m > 2 || piix4_udma(u, m))
        return -1;
    scat(udec(scat(udec(scat(line, "IDE.SYS: Pr\x81" "fsummenfehler, Einheit "),
         (unsigned)(u - unit)), " weiter mit UDMA "), m), "\n");
    dputs(line);
    return 0;
}

/* Einstellungen, die ein Reset (oder der Schlaf) loescht: Geometrie (CHS)
   und Transfermodus */
static void reinit_unit(struct unit *u)
{
    if (u->atapi)
        return;
    if (u->chs || u->old)
        set_geometry(u);
    if (u->mode)
        set_xfer(u, (unsigned char)(u->mode & 0x10 ? 0x40 + (u->mode & 0x0F)
                                                   : 0x20 + u->mode - 1));
}

/* Software-Reset des Kanals (SRST im Steuerregister), wenn ein Geraet
   haengt: ohne ihn bliebe es bis zum Neustart belegt. Danach alles neu
   einstellen, auch das zweite Geraet am Kabel; 0 = beide wieder bereit.
   Bis zu 31 s darf ein Laufwerk dafuer brauchen (ATA) */
static int reset_chan(struct chan *c)
{
    int i, rc = 0;
    unsigned ch = (unsigned)(c - chan);

    scat(udec(scat(line, "IDE.SYS: Kanal "), ch), " antwortet nicht, wird zur\x81" "ckgesetzt\n");
    dputs(line);
    if (c->bm) {
        outp(c->bm, 0);
        outp(c->bm + 2, (unsigned char)(inp(c->bm + 2) | 6));
    }
    outp(c->ctl, 0x0E);                 /* SRST, nIEN                     */
    for (i = 0; i < 16; i++)
        settle(c->ctl);                 /* mindestens 5 us                */
    outp(c->ctl, 0x0A);
    nap(16);                            /* 150 ms wie ATA/Linux           */
    for (i = 0; i < nunit; i++)
        if (unit[i].ch == ch) {
            outp(c->base + R_DRIVE, (unsigned char)(0xA0 | unit[i].sel));
            settle(c->ctl);
            if (wait_st(c->base, 0, 0, c->sick ? TMO_SICK : 3100, 0))
                rc = -1;
            else
                reinit_unit(&unit[i]);
        }
    if (c->bm)
        outp(c->bm + 2, (unsigned char)(inp(c->bm + 2) | 6));
    inp(c->base + R_STATUS);
    c->done = 0;
    c->miss = 0;
    if (c->on)
        outp(c->ctl, 0x08);
    c->sick = (unsigned char)(rc ? 1 : 0);
    if (rc)
        dputs("IDE.SYS: Reset ohne Erfolg\n");
    return rc;
}

/* Kanal eintragen, der erste mit denselben Ports gewinnt */
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static struct chan *add_chan(unsigned char kind, unsigned base, unsigned ctl,
                             unsigned irq)
{
    struct chan *c = &chan[nchan];
    int i;
    if (nchan == NCHAN)
        return 0;
    for (i = 0; i < nchan; i++)
        if (chan[i].base == base)
            return 0;
    c->kind = kind;
    c->base = base;
    c->ctl = ctl;
    c->irq = (unsigned char)irq;
    c->grp = (unsigned char)nchan;
    nchan++;
    return c;
}

/* CMD 640 (PCI): beide Kanaele teilen sich einen Puffer, der beim
   Wechsel Daten verliert, wenn vorausgelesen wird. Vorauslesen fuer alle
   vier Laufwerke aus (51h Bit 6/7, 57h Bit 2/3; der Chip vertraegt keine
   32-Bit-Schreibzugriffe) und beide Kanaele in eine Sperrgruppe */
static unsigned cmd640 = 0xFFFF;        /* PCI-Ort                       */
static unsigned cmd640_vl;              /* VL-Bus: Port 78h/178h, Register-
                                           nummer dort, Wert 4 dahinter  */
#pragma code_seg("_TEXT", "CODE")
static void cmd640_safe(void)
{
    if (cmd640_vl) {                    /* dazu der zweite Kanal (Bit 3) */
        outp(cmd640_vl, 0x51);
        outp(cmd640_vl + 4, inp(cmd640_vl + 4) | 0xC8);
        outp(cmd640_vl, 0x57);
        outp(cmd640_vl + 4, inp(cmd640_vl + 4) | 0x0C);
        return;
    }
    pci_wr(cmd640, 0x51, ((pci_rd(cmd640, 0x50) >> 8) & 0xFF) | 0xC0, 1);
    pci_wr(cmd640, 0x57, ((pci_rd(cmd640, 0x54) >> 24) & 0xFF) | 0x0C, 1);
}

/* Bekannte Fehler in Chips, beim Start und nach dem Aufwachen:
   PC-Tech RZ1000/RZ1001 liest voraus und verfaelscht dabei Daten, wenn
   zwischendurch die Diskette arbeitet - Vorauslesen aus (40h Bit 13);
   VIA 82C686A/B und 8231 verlieren Daten bei viel PCI-Verkehr, wenn die
   Nordbruecke KT133/PLE133/KT133A die CPU zu lange warten laesst - Bus
   nach jedem Busmaster vergeben (76h Bit 5 aus, Bit 4 an) */
static unsigned rz1000 = 0xFFFF, via_nb = 0xFFFF;
static void chip_fix(void)
{
    if (rz1000 != 0xFFFF)
        pci_wr(rz1000, 0x40, (unsigned)pci_rd(rz1000, 0x40) & 0xDFFF, 2);
    if (via_nb != 0xFFFF)
        pci_wr(via_nb, 0x76, ((unsigned)(pci_rd(via_nb, 0x74) >> 16) & 0xDF) | 0x10, 1);
}
#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void chip_find(void)
{
    unsigned loc, rev;
    if ((rz1000 = pci_find(0x1042, 0x1000, 0)) == 0xFFFF)
        rz1000 = pci_find(0x1042, 0x1001, 0);
    if (rz1000 != 0xFFFF)
        dputs("  RZ1000: Vorauslesen abgeschaltet\n");
    if ((loc = pci_find(0x1106, 0x0686, 0)) != 0xFFFF)
        rev = ((unsigned)pci_rd(loc, 0x08) & 0xFF) - 0x40;
    else if ((loc = pci_find(0x1106, 0x8231, 0)) != 0xFFFF)
        rev = ((unsigned)pci_rd(loc, 0x08) & 0xFF) - 0x10;
    if (loc != 0xFFFF && rev < 3 &&
        (via_nb = pci_find(0x1106, 0x0305, 0)) == 0xFFFF &&
        (via_nb = pci_find(0x1106, 0x8391, 0)) == 0xFFFF)
        via_nb = pci_find(0x1106, 0x3112, 0);
    if (via_nb != 0xFFFF)
        dputs("  VIA 686/8231: Busvergabe der Nordbr\x81" "cke berichtigt\n");
    chip_fix();
}

/* CMD 640 am VL-Bus, nur mit /CMD640 (die Suche schreibt auf Port 78h bzw.
   178h): Register 50h, Bit 5 = welcher der beiden Ports, Bit 0-1 Ausgabe */
static void cmd640_vlb(void)
{
    unsigned p;
    unsigned char s;
    for (p = 0x178; ; p = 0x78) {
        outp(p, 0x50);
        s = inp(p + 4);
        if (s != 0xFF && s && !(s & 0x20) == (p == 0x178))
            break;
        if (p == 0x78) {
            dputs("  /CMD640: kein CMD 640 am VL-Bus gefunden\n");
            return;
        }
    }
    cmd640_vl = p;
    cmd640_safe();
    chan[1].grp = 0;
    dputs("  CMD 640 am VL-Bus, zweiter Kanal eingeschaltet\n");
}

/* Kanaele eines PCI-Geraets im nativen Modus: Befehlsregister in BAR 0/2,
   Steuerregister in BAR 1/3 + 2, Busmaster in BAR 4, ein PCI-Interrupt.
   nat = Bit 0/1: Kanal 1/2; fl: 1 CMD 646-649, 2 Promise TX2, 4 keine DMA,
   8 HighPoint 1103:0004 */
static void pci_dev(unsigned loc, unsigned nat, unsigned fl)
{
    struct chan *c;
    unsigned long b, t;
    unsigned k, irq = (unsigned)pci_rd(loc, 0x3C) & 0xFF;

    if (!(pci_rd(loc, 0x04) & 1))       /* I/O vom BIOS nicht freigegeben */
        return;
    for (k = 0; k < 2; k++) {
        if (!(nat & (1 << k)))
            continue;
        b = pci_rd(loc, 0x10 + k * 8);
        t = pci_rd(loc, 0x14 + k * 8);
        if ((b & 0xFFF80000UL) || (unsigned)b < 0x100 || (unsigned)t < 0x100 ||
            !((unsigned)b & (unsigned)t & 1))
            continue;                   /* keine Ports zugeteilt         */
        c = add_chan((unsigned char)(CK_PCI0 + k), (unsigned)b & 0xFFF8,
                     ((unsigned)t & 0xFFFC) + 2, irq);
        if (!c)
            continue;
        c->loc = loc;
        t = pci_rd(loc, 0x20);
        if ((t & 1) && ((unsigned)t & 0xFFF0) && !(fl & 4) &&
            !has_opt(REQ->args, "/NODMA")) {
            c->bm = ((unsigned)t & 0xFFF0) + k * 8;
            b = pci_rd(loc, 0x04);
            if (!(b & 4))               /* Busmaster an                  */
                pci_wr(loc, 0x04, (unsigned)b | 5, 2);
        }
        if (fl & 1)
            c->cmd = (unsigned char)(4 << k);
        c->tx2 = (unsigned char)(fl & 2);
    }
}

/* Controller, die sich nicht als IDE (Klasse 01/01) melden: Promise
   und HighPoint (01/80), CMD 648/649 mit RAID-BIOS (01/04). Aeltere
   Promise-Karten und HighPoint nur mit PIO: ihre DMA braucht eigene
   Zeitregister */
static const struct { unsigned ven, id, fl; } natives[] = {
    { 0x1095, 0x0648, 1 }, { 0x1095, 0x0649, 1 },
    { 0x105A, 0x4D69, 2 }, { 0x105A, 0x4D68, 2 },   /* Ultra133/100 TX2 */
    { 0x105A, 0x4D38, 4 }, { 0x105A, 0x4D30, 4 },   /* Ultra66, Ultra100 */
    { 0x105A, 0x4D33, 4 },                          /* Ultra33          */
    { 0x1103, 0x0004, 4 | 8 }, { 0x1103, 0x0005, 4 },   /* HighPoint 366- */
    { 0x1103, 0x0007, 4 }, { 0x1103, 0x0008, 4 }    /* 372, 371, 374    */
};

static void pci_chans(void)
{
    unsigned loc, n, k, i, nat, fl;
    unsigned long v, id;

    for (n = 0; n < 8 && (loc = devhlp(DH_PCICLASS, n, 0x0101, 0)) != 0xFFFF; n++) {
        id = pci_rd(loc, 0x00);
        v = pci_rd(loc, 0x08);          /* Prog-IF: Bit 8/10 nativ       */
        nat = (v & 0x0100UL ? 1 : 0) | (v & 0x0400UL ? 2 : 0);
        if (id == 0x06401095UL && cmd640 == 0xFFFF) {
            cmd640 = loc;
            cmd640_safe();
            if (!nat)
                chan[1].grp = 0;
            k = nchan;
            pci_dev(loc, nat, 4);
            if (nchan > k + 1)
                chan[k + 1].grp = chan[k].grp;
            continue;
        }
        fl = 0;
        if ((id & 0xFFFF) == 0x1095) {  /* CMD: DMA-Zeiten nur dort, wo  */
            k = (unsigned)(id >> 16);   /* ein BIOS auf der Karte sie    */
            fl = k == 0x0648 || k == 0x0649 ? 1 : 1 | 4;    /* einstellt */
            if (!(pci_rd(loc, 0x50) & 0x0800UL))
                nat &= ~2;              /* 51h Bit 3: zweiter Kanal an   */
            if (!(fl & 4) && !(pci_rd(loc, 0x50) & 0x0400UL))
                nat &= ~1;              /* 648/649: Bit 2 erster         */
        }
        pci_dev(loc, nat, fl);
    }
    for (k = 0; k < sizeof(natives) / sizeof(natives[0]); k++)
        for (n = 0; n < 4 && (loc = pci_find(natives[k].ven, natives[k].id, n)) != 0xFFFF; n++) {
            v = pci_rd(loc, 0x08);
            if ((v >> 16) == 0x0101)    /* oben schon                    */
                continue;
            nat = 3;
            if (natives[k].fl & 1) {
                v = pci_rd(loc, 0x50);
                nat = (v & 0x0400UL ? 1 : 0) | (v & 0x0800UL ? 2 : 0);
            }
            i = (natives[k].fl & 8) && (v & 0xFF) < 3 ? nchan : NCHAN;
            if (i < NCHAN)
                nat = 1;                /* HPT366: je Kanal eine Funktion */
            pci_dev(loc, nat, natives[k].fl);
            if (i < nchan && (loc & 7))
                chan[i].kind = CK_PCI1;
        }
}

/* Dritter/vierter Kanal am ISA-Bus (Zusatzkarten, Tonkarten mit IDE). Dort
   kann auch ein anderes Geraet sitzen: erst nur lesen - Status und zweiter
   Status muessen gleich sein und zu einem ruhenden Laufwerk passen */
static void isa_chan(unsigned char kind, unsigned base, unsigned ctl, unsigned irq)
{
    unsigned char s = inp(base + R_STATUS);
    int ch = nchan;
    if (s != inp(ctl) || s != inp(base + R_STATUS))
        return;
    if (s == 0 ? inp(base + R_CYL_LO) != 0x14 || inp(base + R_CYL_HI) != 0xEB
               : (s & (ST_BSY | ST_DRDY | ST_DRQ)) != ST_DRDY)
        return;
    if (claim(RES_IO, base, 8) != 1 && add_chan(kind, base, ctl, irq)) {
        probe(ch, 0);
        probe(ch, 1);
    }
}

/* /I3:n, /I4:n - IRQ des dritten/vierten Kanals */
static unsigned opt_irq(const char __far *a, char n, unsigned def)
{
    unsigned v = 0;
    for (; *a; a++)
        if (a[0] == '/' && (a[1] == 'I' || a[1] == 'i') && a[2] == n && a[3] == ':') {
            for (a += 4; *a >= '0' && *a <= '9'; a++)
                v = v * 10 + *a - '0';
            return v;
        }
    return def;
}
#pragma code_seg("_TEXT", "CODE")

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned char s;
    int ch, i;
    char *p;

    nunit = 0;
    drv_lin = r->base;
    prd_phys = (drv_lin + (unsigned)prdbuf + 15) & ~15UL;
    prd_off = (unsigned)(prd_phys - drv_lin);
    add_chan(CK_PRI, 0x1F0, 0x3F6, 14);
    add_chan(CK_SEC, 0x170, 0x376, 15);
    chip_find();
    if (!has_opt(r->args, "/NOEXT"))
        pci_chans();
    if (has_opt(r->args, "/CMD640") && cmd640 == 0xFFFF)
        cmd640_vlb();
    for (ch = 0; ch < nchan; ch++) {
        s = inp(chan[ch].base + R_STATUS);
        if (s == 0xFF || s == 0x7F)         /* Kanal nicht vorhanden    */
            continue;
        if (claim(RES_IO, chan[ch].base, 8) == 1)
            continue;       /* IDE.SYS doppelt geladen: die Platten kaemen
                               sonst zweimal, jede mit eigenem Cache       */
        probe(ch, 0);
        probe(ch, 1);
    }
    if (!has_opt(r->args, "/NOEXT")) {
        isa_chan(CK_TER, 0x1E8, 0x3EE, opt_irq(r->args, '3', 11));
        isa_chan(CK_QUA, 0x168, 0x36E, opt_irq(r->args, '4', 10));
    }
    for (ch = 0; ch < nchan; ch++)      /* Belegungsliste                */
        if (chan[ch].units) {
            claim(RES_IO, chan[ch].base, 8);
            claim(RES_IO, chan[ch].ctl, 1);
            if (chan[ch].bm)
                claim(RES_IO, chan[ch].bm, 8);
        }
    /* Interrupts fuer Kanaele mit Geraeten. Steuerregister: nIEN = 0
       (Interrupt an), Bit 3 gesetzt wie beim AT-BIOS (WD1003: mehr als
       8 Koepfe) */
    for (ch = 0; ch < nchan; ch++) {
        struct chan *c = &chan[ch];
        if (!c->units || has_opt(r->args, "/NOIRQ"))
            continue;
        p = scat(cname(ch), ": IRQ ");
        p = udec(p, c->irq);
        for (i = 0; i < ch && !(chan[i].on && chan[i].irq == c->irq); i++)
            ;                               /* hat ihn schon ein Kanal?  */
        if (c->irq < 3 || c->irq > 15 ||
            (i == ch && set_irq(c->irq | (c->kind >= CK_PCI0 ? IRQ_SHARE : 0), ide_irq)))
            scat(p, " belegt, Abfragebetrieb\n");
        else {
            c->done = 0;
            c->on = 1;
            outp(c->ctl, 0x08);
            scat(p, "\n");
        }
        dputs(line);
    }
    if (nunit)
        bm_find();
    else if (devhlp(DH_PCICLASS, 0, 0x0101, 0) != 0xFFFF)   /* Chipsatz    */
        dputs("  IDE-Controller vorhanden, aber kein Laufwerk angeschlossen\n");
    for (i = 0; i < nunit; i++) {           /* Busmaster je Platte       */
        struct unit *u = &unit[i];
        if (!chan[u->ch].bm || u->atapi || !u->dma) {
            u->dma = 0;
            continue;
        }
        if (u->dma == 2) {                  /* /DMA: Modus selbst einstellen */
            if (!has_opt(r->args, "/DMA") ||
                (chan[u->ch].kind >= CK_PCI0 && !chan[u->ch].tx2)) {
                u->dma = 0;
                continue;
            }
            if (chan[u->ch].tx2 && u->udma) {   /* bis UDMA 2: geht mit
                                                   jedem Kabel            */
                unsigned m = u->udma & 4 ? 2 : u->udma & 2 ? 1 : 0;
                if (set_xfer(u, (unsigned char)(0x40 | m)) == 0)
                    u->mode = (unsigned char)(0x10 + m);
            }
            if (bm_piix4 && u->ch < 2 && u->udma)   /* bis UDMA 2 (33 MB/s)  */
                piix4_udma(u, u->udma & 4 ? 2 : u->udma & 2 ? 1 : 0);
            if (!u->mode) {
                if (set_xfer(u, 0x22)) {    /* sonst Multiword-DMA 2     */
                    u->dma = 0;
                    continue;
                }
                u->mode = 3;
            }
        }
        u->dma = 3;
        p = scat(line, "  Einheit ");
        p = udec(p, (unsigned)i);
        p = scat(p, ": Busmaster-DMA");
        if (u->mode) {
            p = scat(p, u->mode & 0x10 ? ", UDMA " : ", Multiword-DMA ");
            p = udec(p, u->mode & 0x10 ? u->mode & 0x0F : u->mode - 1);
        }
        scat(p, "\n");
        dputs(line);
    }
    r->units = (unsigned char)nunit;
    r->count = 0x90 | DRV_CNT_WMULTI;       /* 16 je Befehl (auch WRITE),
                                               80h: auch CD-Bloecke     */
    r->status = nunit ? DRV_OK : DRV_ERR_NODEV;
}
#pragma code_seg("_TEXT", "CODE")

/* ATAPI: Paketbefehl in pkt[] schicken und len Bytes nach sel:off lesen
   (READ(10): 2048, REQUEST SENSE: 18); 0 = ok */
static unsigned char pkts[NCHAN][12];       /* je Kanal: beide Kanaele koennen
                                           gleichzeitig arbeiten         */
#define pkt pkts[u->ch]

static int atapi_pkt(struct unit *u, unsigned len, unsigned sel, unsigned off)
{
    void __far *pp = (void __far *)pkt;
    unsigned b = u->base, got = 0, cnt, start;

    outp(b + R_DRIVE, (unsigned char)(0xA0 | u->sel));
    settle(u->ctl);
    start = ticks();
    while (inp(b + R_STATUS) & ST_BSY)
        if ((unsigned)(ticks() - start) > 300)
            return -1;
    outp(b + R_ERROR, 0);                   /* Features: PIO            */
    outp(b + R_CYL_LO, (unsigned char)len);     /* hoechstens len Bytes */
    outp(b + R_CYL_HI, (unsigned char)(len >> 8));  /* je DRQ-Block     */
    outp(b + R_CMD, 0xA0);                  /* PACKET                   */
    settle(u->ctl);
    if (wait_status(b, ST_DRQ, ST_DRQ, 300))
        return -1;
    chan[u->ch].done = 0;
    outsw_far(b + R_DATA, FP_SEG(pp), FP_OFF(pp), 6);
    while (got < len) {
        settle(u->ctl);
        if (wait_irq(u, ST_DRQ, ST_DRQ, 1000))      /* CD laeuft evtl. an */
            return -1;
        cnt = inp(b + R_CYL_LO) | ((unsigned)inp(b + R_CYL_HI) << 8);
        if (cnt == 0 || (cnt & 1) || got + cnt > len)
            return -1;
        chan[u->ch].done = 0;
        insw_far(b + R_DATA, MK_FP(sel, off + got), cnt >> 1);
        got += cnt;
    }
    settle(u->ctl);
    return wait_irq(u, 0, 0, 300);
}

static void pkt_clear(struct unit *u, unsigned char op)
{
    int i;
    for (i = 0; i < 12; i++)
        pkt[i] = 0;
    pkt[0] = op;
}

/* n (1-16) 2048-Byte-Bloecke mit READ(10) lesen; 0 = ok */
static int atapi_read(struct unit *u, unsigned long l, unsigned n, unsigned sel, unsigned off)
{
    pkt_clear(u, 0x28);                     /* READ(10)                 */
    pkt[2] = (unsigned char)(l >> 24);
    pkt[3] = (unsigned char)(l >> 16);
    pkt[4] = (unsigned char)(l >> 8);
    pkt[5] = (unsigned char)l;
    pkt[8] = (unsigned char)n;
    return atapi_pkt(u, n << 11, sel, off);
}

/* REQUEST SENSE nach einem Fehler: Sense Key << 8 | ASC, -1 = keine Antwort */
static unsigned char senses[NCHAN][18];
#define sense senses[u->ch]

static int atapi_sense(struct unit *u)
{
    void __far *sp = (void __far *)sense;
    pkt_clear(u, 0x03);
    pkt[4] = sizeof(sense);
    if (atapi_pkt(u, sizeof(sense), FP_SEG(sp), FP_OFF(sp)))
        return -1;
    return ((sense[2] & 0x0F) << 8) | sense[12];
}
#undef sense
#undef pkt

/* gescheiterten Versuch ins Startprotokoll (Sitzung 1) melden: Schritt
   (1 Befehl, 2 Daten, 3 Ende), Status- und Fehlerregister. Kommt nur bei
   Fehlern vor - hilft, Zeitprobleme auf echter Hardware zu finden. */
static void report(struct unit *u, int write, unsigned long l, int step, int t)
{
    unsigned char st = inp(u->ctl), er = inp(u->base + R_ERROR);
    char *p = scat(line, write ? "IDE.SYS: Schreibfehler, Einheit " : "IDE.SYS: Lesefehler, Einheit ");
    p = udec(p, (unsigned)(u - unit));
    p = scat(p, ", Sektor ");
    p = hex(p, l, 8);
    p = scat(p, "h, Schritt ");
    p = udec(p, (unsigned)step);
    p = scat(p, ", Status ");
    p = hex(p, st, 2);
    p = scat(p, "h, Fehler ");
    p = hex(p, er, 2);
    p = scat(p, "h, Versuch ");
    p = udec(p, (unsigned)t + 1);
    scat(p, chan[u->ch].on ? ", IRQ\n" : ", Abfrage\n");
    dputs(line);
}

/* count Sektoren (1-16) lesen oder schreiben (DRV_CNT_WMULTI). r kommt aus strategy:
   beide Kanaele koennen gleichzeitig im Treiber sein (der Kernel sperrt je
   Kanal, DRV_BS_GROUP) - REQ gilt nur bis zum ersten Schlafen. */
static void xfer(struct drv_req __far *r, int write)
{
    struct unit *u = &unit[r->unit];
    unsigned long l = r->lba;
    struct chan *c = &chan[u->ch];
    unsigned b = u->base, n, i, tmo, late = 0;
    int tries, rc, bad = 0;

    n = r->count == 0 ? 1 : r->count;
    if (n > 16)
        n = 16;

    if (u->atapi) {
        if (write) {
            r->status = DRV_ERR_WP;
            return;
        }
        /* Nach einem Fehler fragt REQUEST SENSE nach dem Grund: Unit
           Attention (6, Medium gewechselt) - gleich nochmal; nicht bereit
           (2) mit ASC 3Ah - keine CD drin, nach einem zweiten Versuch
           melden (manche Laufwerke, auch QEMU, melden das nach einem
           Wechsel einmal, damit das System ihn bemerkt); ASC 04h - CD
           laeuft an, je halbe Sekunde nochmal (bis 10 s) */
        for (tries = 0; tries < 24; tries++) {
            int sk;
            if (atapi_read(u, l, n, r->buf_sel, r->buf_off) == 0) {
                r->status = DRV_OK;
                return;
            }
            sk = atapi_sense(u);
            if (sk < 0 && (inp(u->ctl) & (ST_BSY | ST_DRQ)) && reset_chan(&chan[u->ch]))
                break;
            if (sk == 0x23A && tries > 0) {
                r->status = DRV_ERR_NOTREADY;
                return;
            }
            if (sk == 0x204 && tries < 22) {
                cli();
                proc_block(0x7F, 50);   /* wird gerade bereit       */
                continue;
            }
            if ((sk & 0xFF00) != 0x600 && sk != 0x23A && tries >= 2)
                break;
        }
        r->status = DRV_ERR_IO;
        return;
    }

    /* DMA: zwei Versuche, dann der Rest mit PIO. Meldet die Platte selbst
       den Fehler (Sektor nicht lesbar), liegt es nicht an der DMA. Bleibt
       das Ende aus oder meldet der Busmaster einen Fehler, wird die DMA
       abgeschaltet, sobald derselbe Auftrag mit PIO gelingt */
    if (u->dma == 3) {
        for (tries = 0; tries < 2; ) {
            rc = dma_xfer(r, u, l, n, write);
            if (rc == 0) {
                c->sick = 0;
                r->status = DRV_OK;
                return;
            }
            i = inp(b + R_ERROR);
            report(u, write, l, 4, tries);
            if (rc == -1 && (i & 0x80) && (u->mode & 0x10)) {   /* ICRC   */
                if (++tries == 2) {
                    if (udma_down(u) == 0)
                        tries = 0;          /* endet bei UDMA 0           */
                    else
                        bad = 2;
                }
                continue;
            }
            if (rc != -1)
                bad++;
            else if ((i & 0x7F) == 0x04)    /* Befehl abgelehnt           */
                bad = 2;
            tries++;
            if ((inp(u->ctl) & (ST_BSY | ST_DRQ)) || rc == -2)
                if (reset_chan(c)) {
                    r->status = DRV_ERR_IO;
                    return;
                }
        }
    }
    tmo = c->sick ? TMO_SICK : TMO_RW;
    for (tries = 0; tries < 3; tries++) {
        i = 0;
        if ((rc = issue(u, l, n, write ? 0x30 : 0x20)) != 0)    /* SECTORS */
            report(u, write, l, 1, tries);
        else if (!write) {
            for (i = 0; i < n; i++) {           /* je Sektor auf DRQ warten */
                if ((rc = wait_irq(u, ST_DRQ, ST_DRQ, tmo)) != 0)
                    break;
                c->done = 0;                    /* naechster kommt nach dem Lesen */
                insw_far(b + R_DATA, MK_FP(r->buf_sel, r->buf_off + (i << 9)), 256);
            }
            if (rc)
                report(u, write, l + i, 2, tries);
        } else {
            for (i = 0; i < n; i++) {           /* erster DRQ ohne Interrupt, */
                rc = i ? wait_irq(u, ST_DRQ, ST_DRQ, tmo)       /* weitere je */
                       : wait_st(b, ST_DRQ, ST_DRQ, tmo, ERRBITS(u));  /* Sektor */
                if (rc)
                    break;
                c->done = 0;
                outsw_far(b + R_DATA, r->buf_sel, r->buf_off + (i << 9), 256);
                settle(u->ctl);
            }
            if (rc)
                report(u, write, l + i, 2, tries);
            else if ((rc = wait_irq(u, 0, 0, tmo)) != 0)    /* geschrieben? */
                report(u, write, l, 3, tries);
        }
        if (rc == 0) {
            c->sick = 0;
            r->status = DRV_OK;
            if (bad >= 2 && u->dma == 3) {
                u->dma = 0;                     /* mit PIO geht es        */
                dputs("IDE.SYS: Busmaster-DMA aus, weiter mit PIO\n");
            }
            return;
        }
        /* haengt das Geraet (Frist um) oder steht es noch mitten in der
           Uebertragung: Kanal zuruecksetzen; nach zwei Fristen aufgeben */
        if (rc == -2 || (inp(u->ctl) & (ST_BSY | ST_DRQ)))
            if (reset_chan(c))
                break;
        if (rc == -2 && ++late == 2)
            break;
    }
    if (late)
        c->sick = 1;
    r->status = DRV_ERR_IO;
}

/* CD auswerfen: PREVENT ALLOW (1Eh, 0) und START STOP UNIT (1Bh, LoEj) */
static void eject(struct drv_req __far *r)
{
    struct unit *u = &unit[r->unit];
    r->status = DRV_ERR_CMD;
    if (!u->atapi)
        return;
    pkt_clear(u, 0x1E);
    atapi_pkt(u, 0, 0, 0);
    pkt_clear(u, 0x1B);
    pkts[u->ch][4] = 0x02;
    r->status = atapi_pkt(u, 0, 0, 0) ? DRV_ERR_IO : DRV_OK;
}

/* CD-Audio (DRV_CDAUDIO, 6.6): Befehl aus cdaudio.h als Paket; ein
   Fehler (Unit Attention nach Wechsel) wird mit REQUEST SENSE quittiert
   und einmal wiederholt. Keine CD: NOTREADY (Sense Key 2) */
static unsigned char cdc[12];
static void cd_audio(struct drv_req __far *r)
{
    struct unit *u = &unit[r->unit];
    unsigned n, k, i;
    int s = 0;
    r->status = DRV_ERR_CMD;
    if (!u->atapi || !cda_cdb(cdc, r) || (n = cda_n) > CDA_MAX)
        return;
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 12; i++)
            pkts[u->ch][i] = cdc[i];
        if (!atapi_pkt(u, n, r->buf_sel, r->buf_off)) {
            r->status = DRV_OK;
            return;
        }
        s = atapi_sense(u);
    }
    r->status = s >= 0 && (s >> 8) == 2 ? DRV_ERR_NOTREADY : DRV_ERR_IO;
}

/* FLUSH CACHE an alle Platten; aeltere Platten kennen den Befehl nicht
   und brechen ihn ab - die haben dann auch keinen Schreib-Cache */
static void flush(void)
{
    struct drv_req __far *r = REQ;
    int i, rc;
    unsigned bad = 0;
    for (i = 0; i < nunit; i++) {
        if (unit[i].atapi || unit[i].old)
            continue;
        if (unit[i].fls)                /* bis das Gegenteil feststeht   */
            bad |= 1U << i;
        outp(unit[i].base + R_DRIVE, (unsigned char)(0xA0 | unit[i].sel));
        settle(unit[i].ctl);
        if (wait_idle(unit[i].base, 300)) {
            reset_chan(&chan[unit[i].ch]);
            continue;
        }
        chan[unit[i].ch].done = 0;
        outp(unit[i].base + R_CMD, 0xE7);
        settle(unit[i].ctl);
        rc = wait_irq(&unit[i], 0, 0, chan[unit[i].ch].sick ? TMO_SICK : 6000);
        if (rc == 0)                    /* bis 60 s: grosse Caches        */
            bad &= ~(1U << i);
        else if (rc == -2)
            reset_chan(&chan[unit[i].ch]);
    }
    r->lba = bad;                       /* welche Einheiten (drv.h)      */
    r->status = bad ? DRV_ERR_IO : DRV_OK;
}

/* Energieverwaltung (6.6, APM): vor dem Schlaf Kanaele still und die
   Zeitwerte des PIIX4 (40h-4Bh, nicht im PCI-Kopf, den der Kernel
   sichert) merken; nach dem Aufwachen warten, bis die Platten
   angelaufen sind (bis 15 s), dann Geometrie (CHS), selbst gesetzten
   DMA-Modus und Interrupt wie beim Start */
static unsigned long pm_tim[3];
static unsigned long pm_cmd[NCHAN][3];  /* CMD 646-649: 50h-5Bh          */
static void power(int wake)
{
    struct drv_req __far *r = REQ;
    int ch, i;
    if (!wake) {
        for (ch = 0; ch < nchan; ch++) {
            if (chan[ch].units) {
                outp(chan[ch].ctl, 0x0A);       /* nIEN                   */
                if (chan[ch].bm)
                    outp(chan[ch].bm, 0);
            }
            if (chan[ch].cmd)
                for (i = 0; i < 3; i++)
                    pm_cmd[ch][i] = pci_rd(chan[ch].loc, 0x50 + 4 * i);
        }
        if (chan[0].bm)
            for (i = 0; i < 3; i++)
                pm_tim[i] = pci_rd(bm_loc, 0x40 + 4 * i);
        r->status = DRV_OK;
        return;
    }
    if (chan[0].bm)
        for (i = 0; i < 3; i++)
            if (pci_rd(bm_loc, 0x40 + 4 * i) != pm_tim[i])
                pci_wr(bm_loc, 0x40 + 4 * i, pm_tim[i], 4);
    if (cmd640 != 0xFFFF || cmd640_vl)
        cmd640_safe();
    chip_fix();
    for (ch = 0; ch < nchan; ch++)
        if (chan[ch].cmd)
            for (i = 0; i < 3; i++)
                pci_wr(chan[ch].loc, 0x50 + 4 * i, pm_cmd[ch][i], 4);
    for (i = 0; i < nunit; i++) {
        struct unit *u = &unit[i];
        outp(u->base + R_DRIVE, (unsigned char)(0xA0 | u->sel));
        settle(u->ctl);
        if (wait_idle(u->base, 1500))
            continue;
        reinit_unit(u);
    }
    for (ch = 0; ch < nchan; ch++)
        if (chan[ch].units) {
            chan[ch].done = 0;
            chan[ch].miss = 0;
            outp(chan[ch].ctl, chan[ch].on ? 0x08 : 0x0A);
        }
    r->status = DRV_OK;
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO: {                    /* DDI, docs/DDI.md               */
        int ch, i, k = -1;              /* k = erster Kanal mit Geraeten  */
        unsigned f = 0, loc;
        for (i = 0; i < nchan; i++) {
            if (!chan[i].units)
                continue;
            if (k < 0)
                k = i;
            f |= (chan[i].on ? DRVF_IRQ : 0) | (chan[i].bm ? DRVF_DMA : 0);
        }
        ch = k < 0 ? 0 : k;
        loc = ch < 2 ? bm_loc : chan[ch].kind >= CK_PCI0 ? chan[ch].loc : 0;
        drv_info_put(r, DRVC_DISK, loc ? DRVB_PCI : DRVB_ISA, f | DRVF_FLUSH |
                     DRVF_EJECT | DRVF_CDAUDIO | DRVF_SUSPEND | DRVF_DEINIT,
                     "IDE/ATAPI", chan[ch].base, chan[ch].on ? chan[ch].irq : 0,
                     0xFF, loc ? loc : 0xFFFF);
        break;
    }
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:
    case DRV_RESUME:
        power(r->cmd == DRV_RESUME);
        break;
    case DRV_READ:
        if (r->unit >= nunit)
            r->status = DRV_ERR_IO;
        else
            xfer(r, 0);
        break;
    case DRV_WRITE:
        if (r->unit >= nunit)
            r->status = DRV_ERR_IO;
        else
            xfer(r, 1);
        break;
    case DRV_FLUSH:
        flush();
        break;
    case DRV_EJECT:
        if (r->unit >= nunit)
            r->status = DRV_ERR_IO;
        else
            eject(r);
        break;
    case DRV_CDAUDIO:
        if (r->unit >= nunit)
            r->status = DRV_ERR_IO;
        else
            cd_audio(r);
        break;
    case DRV_DEINIT: {                  /* DEVLOAD /U: Kanaele still      */
        int ch;
        for (ch = 0; ch < nchan; ch++)
            if (chan[ch].units) {
                outp(chan[ch].ctl, 0x02);       /* nIEN: kein INTRQ mehr  */
                if (chan[ch].bm)
                    outp(chan[ch].bm, 0);       /* Busmaster anhalten     */
            }
        r->status = DRV_OK;
        break;
    }
    default:
        r->status = DRV_ERR_CMD;
    }
}
