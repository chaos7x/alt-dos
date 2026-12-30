/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * awe.h - EMU8000 (Sound Blaster AWE32/AWE64): Erkennung, Grundzustand,
 * Stimmen. Wird von sb16.c eingebunden (ein Treibersegment).
 *
 * Register: drei Datenports und ein Zeiger, je 16 Bit, nur als Wort
 * ansprechen (der Chip vertraegt keine Bytezugriffe):
 *   DATA0 = Basis, DATA1 = Basis + 400h, DATA2 = Basis + 402h,
 *   DATA3 = Basis + 800h, PTR = Basis + 802h (Register << 5 | Stimme).
 * 32-Bit-Register: erst das niedrige, dann das hohe Wort (Port + 2).
 *
 * Herkunft: Ablauf der Initialisierung und die Tabellen init1-init4
 * (urspruenglich aus Creatives AWE32 Developer Information Pack, ADIP)
 * aus Linux sound/isa/sb/emu8000.c (Copyright Jaroslav Kysela, Takashi
 * Iwai, Steve Ratcliffe; GPL-2.0-or-later), auf 16 Bit umgeschrieben;
 * die Tabellen und alles, was auch die AWE64D kann, stehen in awesyn.h.
 * Verhalten der Register zusaetzlich in 86Box src/sound/snd_emu8k.c
 * nachgelesen. Der Rest ist eigener Code.
 */

#define AW_TUNE     0
#define AW_FLAGS    0
#define NAWEV   30              /* Stimmen fuer Musik (30, 31: DRAM-Refresh) */

static unsigned ebase;          /* 620h, 640h, 660h, 680h; 0 = keiner */
static unsigned edram_kb;       /* RAM fuer eigene Samples            */

void aw_outw(unsigned port, unsigned v);
#pragma aux aw_outw = "out dx,ax" __parm [__dx] [__ax];
unsigned aw_inw(unsigned port);
#pragma aux aw_inw = "in ax,dx" __parm [__dx] __value [__ax];

#define E_D0    (ebase)
#define E_D1    (ebase + 0x400)
#define E_D2    (ebase + 0x402)
#define E_D3    (ebase + 0x800)
#define E_PTR   (ebase + 0x802)
#define ECMD(r, c) (((r) << 5) | (c))

static void ew(unsigned port, unsigned reg, unsigned v)
{
    aw_outw(E_PTR, reg);
    aw_outw(port, v);
}

static void ewd(unsigned port, unsigned reg, unsigned long v)
{
    aw_outw(E_PTR, reg);
    aw_outw(port, (unsigned)v);
    aw_outw(port + 2, (unsigned)(v >> 16));
}

static unsigned er(unsigned port, unsigned reg)
{
    aw_outw(E_PTR, reg);
    return aw_inw(port);
}

static unsigned long erd(unsigned port, unsigned reg)
{
    unsigned lo;
    aw_outw(E_PTR, reg);
    lo = aw_inw(port);
    return lo | ((unsigned long)aw_inw(port + 2) << 16);
}

#include "awesyn.h"

/* Steuerregister (DATA1, Register 1) */
#define HWCF1           ECMD(1, 29)
#define HWCF2           ECMD(1, 30)
#define HWCF3           ECMD(1, 31)
#define SMALR           ECMD(1, 20)
#define SMARR           ECMD(1, 21)
#define SMALW           ECMD(1, 22)
#define SMARW           ECMD(1, 23)
#define SMLD            ECMD(1, 26)

#define DRAM_OFS        0x200000UL      /* Wortadresse des Karten-RAM */

/* Wanduhr (PTR Bit 12, 44,1 kHz / 1024) abwarten, mit Frist */
static void aw_clock(void)
{
    unsigned t = ticks();
    while (!(aw_inw(E_PTR) & 0x1000) && (unsigned)(ticks() - t) < 3)
        ;
    while ((aw_inw(E_PTR) & 0x1000) && (unsigned)(ticks() - t) < 3)
        ;
}

/* Stimmen 30/31: DRAM-Refresh (und FM-Hall); ohne sie verliert das RAM
   der Karte seinen Inhalt */
static void aw_initfm(void)
{
    DCYSUSV(30, 0x80);
    PSST(30, 0xFFFFFFE0UL);
    CSL(30, 0x00FFFFE8UL);
    PTRX(30, 0);
    CPF(30, 0);
    CCCA(30, 0x00FFFFE3UL);
    DCYSUSV(31, 0x80);
    PSST(31, 0x00FFFFF0UL);
    CSL(31, 0x00FFFFF8UL);
    PTRX(31, 0);
    CPF(31, 0x8000);
    CCCA(31, 0x00FFFFF3UL);
    ew(E_D0, ECMD(1, 30), 0);
    aw_clock();
    ew(E_D0, ECMD(1, 30), 0x4828);
    outp(E_PTR, 0x3C);                  /* so im ADIP                   */
    outp(E_D1, 0);
    VTFT(30, 0x8000FFFFUL);
    VTFT(31, 0x8000FFFFUL);
}

/* Karten-RAM: Stimme 0 schreibt, 1 liest (DMA-Betrieb der Stimmen) */
static void aw_dma(unsigned c, int wr)
{
    DCYSUSV(c, 0x80);
    VTFT(c, 0);
    CVCF(c, 0);
    PTRX(c, 0x40000000UL);
    CPF(c, 0x40000000UL);
    PSST(c, 0);
    CSL(c, 0);
    CCCA(c, wr ? 0x06000000UL : 0x04000000UL);
}

static void aw_dmaclose(unsigned c)
{
    CCCA(c, 0);
    DCYSUSV(c, 0x807F);
}

static void aw_wwait(void)
{
    unsigned t = ticks();
    while ((erd(E_D1, SMALW) & 0x80000000UL) && (unsigned)(ticks() - t) < 10)
        ;
}

/* Groesse des Karten-RAM in Schritten zu 512 KB (bis 28 MB) */
static unsigned aw_dramsize(void)
{
    unsigned kb = 0;
    aw_dma(0, 1);
    aw_dma(1, 0);
    ewd(E_D1, SMALW, DRAM_OFS);
    ew(E_D1, SMLD, 0xA5B9);
    aw_initfm();
    aw_wwait();
    ewd(E_D1, SMALR, DRAM_OFS);
    er(E_D1, SMLD);                     /* veraltetes Wort verwerfen    */
    if (er(E_D1, SMLD) == 0xA5B9)
        for (kb = 512; kb < 28u * 1024; kb += 512) {
            unsigned long a = DRAM_OFS + ((unsigned long)kb << 9);  /* Worte */
            ewd(E_D1, SMALW, a);
            ew(E_D1, SMLD, 0x9D53);
            aw_wwait();
            ewd(E_D1, SMALR, a);
            er(E_D1, SMLD);
            if (er(E_D1, SMLD) != 0x9D53)
                break;
            ewd(E_D1, SMALR, DRAM_OFS);
            er(E_D1, SMLD);
            if (er(E_D1, SMLD) != 0xA5B9)
                break;                  /* Adresse lief um               */
        }
    aw_wwait();
    aw_dmaclose(0);
    aw_dmaclose(1);
    return kb;
}

/* EMU8000 suchen: erst lesen (nichts da = FFFFh an Zeiger und DATA1),
   dann die Konfigurationsregister schreiben und zurueckpruefen */
static int aw_detect(unsigned b)
{
    ebase = b;
    if (aw_inw(E_PTR) == 0xFFFF && aw_inw(E_D1) == 0xFFFF) {
        ebase = 0;
        return 0;
    }
    ew(E_D1, HWCF1, 0x0059);
    ew(E_D1, HWCF2, 0x0020);
    ew(E_D1, HWCF3, 0x0000);
    if ((er(E_D1, HWCF1) & 0x7E) != 0x58 || (er(E_D1, HWCF2) & 3) != 3) {
        ebase = 0;
        return 0;
    }
    return 1;
}

static void aw_init(void)
{
    unsigned c;
    ew(E_D1, HWCF1, 0x0059);
    ew(E_D1, HWCF2, 0x0020);
    ew(E_D1, HWCF3, 0);                 /* Ausgabe aus (weniger Knacken) */
    for (c = 0; c < 32; c++)
        DCYSUSV(c, 0x80);
    for (c = 0; c < 32; c++) {
        ENVVOL(c, 0); ENVVAL(c, 0); DCYSUS(c, 0); ATKHLDV(c, 0);
        LFO1VAL(c, 0); ATKHLD(c, 0); LFO2VAL(c, 0); IP(c, 0);
        IFATN(c, 0); PEFE(c, 0); FMMOD(c, 0); TREMFRQ(c, 0);
        FM2FRQ2(c, 0); PTRX(c, 0); VTFT(c, 0); PSST(c, 0);
        CSL(c, 0); CCCA(c, 0);
    }
    for (c = 0; c < 32; c++) {
        CPF(c, 0);
        CVCF(c, 0);
    }
    ewd(E_D1, SMALR, 0);
    ewd(E_D1, SMARR, 0);
    ewd(E_D1, SMALW, 0);
    ewd(E_D1, SMARW, 0);
    aw_send(init1);
    delay(3);                           /* 1024 Takte des Chips          */
    aw_send(init2);
    aw_send(init3);
    ewd(E_D1, HWCF4, 0);
    ewd(E_D1, HWCF5, 0x83);
    ewd(E_D1, HWCF6, 0x8000);
    aw_send(init4);
    aw_initfm();
    for (c = 0; c < NAWEV; c++)
        aw_off(c);
    edram_kb = aw_dramsize();
    ew(E_D1, HWCF3, 4);                 /* Ausgabe an                    */
    aw_fx();
}

/* Stimme c mit einem Sample starten (Wortadressen, Ende/Schleife wie im
   SoundFont); ip: Tonhoehe (E000h = 44,1 kHz ohne Verschiebung, 1000h je
   Oktave), att: Daempfung 0-255, pan 0 links - 255 rechts */
static void aw_start(unsigned c, unsigned long start, unsigned long lstart,
                     unsigned long lend, unsigned ip, unsigned char att,
                     unsigned char pan)
{
    DCYSUSV(c, 0x0080);                 /* still                         */
    VTFT(c, 0x0000FFFFUL);
    CVCF(c, 0x0000FFFFUL);
    PTRX(c, 0);
    CPF(c, 0);
    IP(c, ip);
    ENVVAL(c, 0x8000);                  /* Hullkurven: ohne Verzoegerung */
    ATKHLD(c, 0x7F7F);
    DCYSUS(c, 0x7F7F);
    ENVVOL(c, 0x8000);
    ATKHLDV(c, 0x7F7F);
    IFATN(c, 0xFF00 | att);             /* Filter offen                  */
    PEFE(c, 0);
    LFO1VAL(c, 0x8000);
    LFO2VAL(c, 0x8000);
    FMMOD(c, 0);
    TREMFRQ(c, 0x0010);
    FM2FRQ2(c, 0x0010);
    PSST(c, ((unsigned long)(unsigned char)(255 - pan) << 24) | (lstart - 1));
    CSL(c, lend - 1);
    CCCA(c, start - 1);
    R00A0(c, 0);
    R0080(c, 0);
    VTFT(c, 0xFFFF0000UL | 0xFFFF);
    CVCF(c, 0xFFFF0000UL | 0xFF00);
    PTRX(c, 0x40000000UL);
    CPF(c, 0x40000000UL);
    DCYSUSV(c, 0x7F7F);                 /* Hullkurve los                 */
}

static void aw_release(unsigned c)
{
    DCYSUS(c, 0x8000 | 0x40);
    DCYSUSV(c, 0x8000 | 0x40);
}

/* ---- Zubringer fuer awesyn.h ----------------------------------------- */
static int aw_ready(void) { return ebase && zsel; }
static unsigned long aw_ram(void) { return (unsigned long)edram_kb << 9; }
static void aw_free(void) { }

/* n Worte ins RAM der Karte */
static int aw_put(unsigned long a, unsigned short __far *w, unsigned n)
{
    unsigned i;
    if (a + n > aw_ram())
        return -1;
    aw_dma(0, 1);
    aw_wwait();
    ewd(E_D1, SMALW, DRAM_OFS + a);
    for (i = 0; i < n; i++)
        ew(E_D1, SMLD, w[i]);
    aw_wwait();
    aw_dmaclose(0);
    return 0;
}
