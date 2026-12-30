/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AWE64D.SYS - Creative Sound Blaster AWE64D (PCI, EMU8008) (FAPI_AUDIO)
 *
 * CONFIG.SYS:  DEVICE=AWE64D.SYS [/LINE] [/NOFM] [/NOMPU] [/NOAWE] [/MPU]
 *
 * Gespielt und aufgenommen wird mit 48000 Hz, 16 Bit stereo, alles andere
 * rechnet audlib.h um. Dazu FM (OPL3 an 388h) und MIDI (MPU-401). Aufnahme
 * vom Mikrofon, mit /LINE vom Line-Eingang.
 * Mit einer Klangbank (AWELOAD) spielen die Stimmen 3 bis 31 MIDI; ihre
 * Klaenge liegen seitenweise im Hauptspeicher. /MPU schickt MIDI trotzdem
 * an den Anschluss, /NOAWE laesst den Wavetable aus.
 * Kartenkern: chip/emu8008.h (6.x und 7.x), Rest: audlib.h.
 */
#define AUD_NAME "AWE64D.SYS"
#define AUD_MAIN
#define AUD_PCI
#define AUD_RECCONV
#define AUD_SYNTH
static void split(unsigned k);
static void syn_midi(unsigned char b);
static void syn_reset(void);
static int syn_on(void);
#define syn_cmd(q) awe_cmd(q)
struct aud_req;
static int awe_cmd(struct aud_req __far *q);
static void syn_bye(void);
#define AUD_SEGFULL(k)  split(k)
#include "audlib.h"
#include "chip/emu8008.h"

#define TABSZ   32768U                  /* Seitentabelle, dahinter links, */
#define RSZ     (EW_RING * 2)           /* rechts                         */

static struct emu8008 c;
static unsigned char lin;
static unsigned tsel;
static unsigned long tphys;

/* ---- Wavetable (awesyn.h) --------------------------------------------- */
#define NAWEV       (32 - EW_NV)        /* 0-2 spielen Digitalton         */
#define AW_TUNE     (-501)              /* der Chip laeuft mit 48 kHz     */
#define AW_FLAGS    AWEF_NOROM
#define E_D0        EW_VOICE
#define E_D1        EW_D4
#define E_D2        EW_D5
#define E_D3        EW_D6
#define ECMD(r, c)  (((r) << 5) | (c))
/* Register 0-31 je Stimme nur ueber ew/ewd/er: dort kommt EW_NV dazu, bei
   den Steuerregistern (E_D1/E_D2, Register 1-3) nicht */
static unsigned vreg(unsigned port, unsigned reg)
{
    return (port == E_D1 || port == E_D2) && reg >= 0x20 && reg < 0x80 ? reg : reg + EW_NV;
}
static void ew(unsigned port, unsigned reg, unsigned v)
{
    ew_w16(&c, (unsigned char)port, (unsigned char)vreg(port, reg), v);
}
static void ewd(unsigned port, unsigned reg, unsigned long v)
{
    ew_w32(&c, (unsigned char)port, (unsigned char)vreg(port, reg), v);
}
static unsigned er(unsigned port, unsigned reg)
{
    unsigned v, fl = getf_cli();
    hw_wr8(c.io, EW_PTR, (unsigned char)vreg(port, reg));
    v = hw_rd16(c.io, port);
    setf(fl);
    return v;
}
#include "awesyn.h"

#define RAMPG       1024U               /* Seiten ab Wortadresse 200000h  */
#define MAXPG       7168U
static unsigned char noawe;
static unsigned npg;                    /* belegte Seiten                 */
static struct { unsigned long pg; unsigned off, len; void __far *p; } pq;
static unsigned long mi[3];

static int aw_ready(void)
{
    if (noawe)
        return 0;
    if (!zsel)                          /* erst, wenn sie gebraucht wird  */
        zsel = zseg[0] = devhlp(DH_KSEG, 0, AW_BYTES, 0);
    return zsel != 0;
}

/* Platz in Worten: hoechstens 28 MB, dem System bleiben 2 MB bzw. ein
   Sechzehntel */
static unsigned long aw_ram(void)
{
    unsigned long kb, r;
    devhlp(DH_PAGES, (unsigned)mi, 2, 0);
    r = mi[0] >> 4;
    if (r < 2048)
        r = 2048;
    kb = mi[2] + ((unsigned long)npg << 2);
    kb = kb > r ? kb - r : 0;
    if (kb > (unsigned long)MAXPG << 2)
        kb = (unsigned long)MAXPG << 2;
    return kb << 9;
}

static unsigned long pg_of(unsigned i)  /* Seite i der Bank, 0 = keine    */
{
    unsigned long e = c.tab[RAMPG + i] >> 13;
    return e == c.lphys >> 12 ? 0 : e;
}

static int aw_put(unsigned long a, unsigned short __far *w, unsigned n)
{
    unsigned i, k;
    if (a + n > (unsigned long)MAXPG << 11)
        return -1;
    while (n) {
        i = (unsigned)(a >> 11);
        pq.off = ((unsigned)a & 2047) * 2;
        pq.pg = pg_of(i);
        if (!pq.pg) {
            if (devhlp(DH_PAGES, (unsigned)&pq.pg, 0, 0))
                return -1;
            ew_page(&c, RAMPG + i, pq.pg << 12);
            npg++;
        }
        k = 2048 - ((unsigned)a & 2047);
        if (k > n)
            k = n;
        pq.len = k * 2;
        pq.p = w;
        if (devhlp(DH_PAGES, (unsigned)&pq, 3, 0))
            return -1;                  /* AWE_RESET gibt alles zurueck   */
        a += k;
        w += k;
        n -= k;
    }
    return 0;
}

static void aw_free(void)
{
    unsigned i;
    for (i = EW_NV; i < 32; i++)
        ew_voff(&c, (unsigned char)i);
    for (i = 0; i < MAXPG && npg; i++) {
        pq.pg = pg_of(i);
        if (!pq.pg)
            continue;
        ew_page(&c, RAMPG + i, c.lphys);
        devhlp(DH_PAGES, (unsigned)&pq.pg, 1, 0);
        npg--;
    }
}

static void syn_midi(unsigned char b) { awe_midi(b); }
static int syn_on(void) { return !awe_on ? 0 : use_mpu ? 2 : 1; }
static void syn_reset(void)
{
    if (!awe_on)
        return;
    awe_reset_all();
    m_st = m_n = m_sysex = 0;
}

static void syn_bye(void)               /* DEVLOAD /U                     */
{
    awe_on = 0;
    aw_free();
}

/* einen Abschnitt in die Ringe fuer links und rechts legen */
static void split(unsigned k)
{
    int __far *s = MK_FP(bsel, k * (EW_SEG * 4));
    int __far *d = MK_FP(tsel, TABSZ + k * (EW_SEG * 2));
    unsigned n;
    for (n = 0; n < EW_SEG; n++) {
        d[n] = s[0];
        d[n + EW_RING] = s[1];
        s += 2;
    }
}

/* 48000 Hz: damit ist SEG immer EW_SEG Rahmen, auch bei AUD_SMALL */
static int hw_fmt(struct afmt *f, int rec)
{
    (void)rec;
    f->ch = 2;
    f->b16 = 1;
    f->rate = 48000U;
    return 0;
}

static void hw_start(void)
{
    unsigned fl = getf_cli();
    if (recording)
        ew_recstart(&c, bphys);
    else
        ew_start(&c);
    setf(fl);
}

static void hw_stop(void)
{
    unsigned fl = getf_cli();
    ew_stop(&c);
    setf(fl);
}

static int hw_ack(void) { return ew_irq(&c) & 1; }

static int hw_mixer(unsigned ch, unsigned v, unsigned *res)
{
    unsigned char x = ew_mixer(&c, (unsigned char)(ch > 5 ? 6 : ch),
                               (unsigned char)(v == 0xFFFF ? 0xFF : v > 100 ? 100 : v));
    if (x == 0xFF)
        return -1;
    *res = x;
    return 0;
}

static void hw_setup(void)
{
    pci_wr(ploc, 0x40, c.sb ? EW_LEGFM((c.sb - 0x220) >> 5) : EW_LEGOFF, 4);
    if (!tsel) {
        tsel = devhlp(DH_DMABUF, 0, TABSZ + 2 * RSZ, (unsigned)&tphys);
        if (!tsel) {
            hw_dead = 1;
            return;
        }
        c.tab = MK_FP(tsel, 0);
        c.tphys = tphys;
        c.lphys = tphys + TABSZ;
        c.rphys = c.lphys + RSZ;
        ew_tab(&c);
    }
    ew_init(&c);
    ew_source(&c, lin);
    if (noawe)
        return;
    aw_send(init1);                     /* Hall und Chorus wie awe.h      */
    aud_pause(3);
    aw_send(init2);
    aw_send(init3);
    ewd(E_D1, HWCF4, 0);
    ewd(E_D1, HWCF5, 0x83);
    ewd(E_D1, HWCF6, 0x8000);
    aw_send(init4);
    aw_fx();
    awe_reset_all();
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static int hw_probe(struct drv_req __far *r)
{
    static const unsigned ids[] = { 0x1102, 0x0003, 0 };
    unsigned i;

    if (aud_pci(ids, 32))
        return -1;
    c.io = base;
    mpu = base + EW_MPU;
    lin = (unsigned char)has_opt(r->args, "LINE");
    /* erst abschalten, dann lesen: antwortet dort eine andere Karte? */
    pci_wr(ploc, 0x40, EW_LEGOFF, 4);
    if (!has_opt(r->args, "NOFM") && inp(0x388) == 0xFF)
        for (i = 0x220; i <= 0x280; i += 0x20)
            if (inp(i + 4) == 0xFF && inp(i + 0x0A) == 0xFF && inp(i + 0x0E) == 0xFF &&
                inp(i) == 0xFF && !claim(RES_IO, i, 16)) {
                c.sb = i;
                break;
            }
    scat(name, "Creative AWE64D");
    noawe = (unsigned char)has_opt(r->args, "NOAWE");
    use_mpu = (unsigned char)has_opt(r->args, "MPU");
    caps = AUDCAP_PCM | AUDCAP_REC | (noawe ? 0 : AUDCAP_AWE);
    return 0;
}
#pragma code_seg("_TEXT", "CODE")
