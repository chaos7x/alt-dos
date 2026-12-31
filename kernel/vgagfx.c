/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - VGA-Grafik der Sitzungen (13h, 12h, Mode X) und der
 * Mauszeiger in der Grafik. Aus vio.c herausgeloest; liegt im zweiten
 * Codesegment (KCODE2, siehe k2.h), Daten und Sitzungen teilt es mit vio.c
 * ueber vioint.h.
 */
#include "kern.h"
#include "mem.h"
#include "vioint.h"
#include "../include/fapi_abi.h"
#include "ifs.h"
#include "task.h"
#include "svm.h"
#include "k2.h"                         /* zuletzt: lenkt Kernelhilfen um */

static void crtc(unsigned i, unsigned v) { outb(0x3D4, i); outb(0x3D5, v); }
static void seqr(unsigned i, unsigned v) { outb(0x3C4, i); outb(0x3C5, v); }
static void gcr(unsigned i, unsigned v) { outb(0x3CE, i); outb(0x3CF, v); }
static unsigned crtc_in(unsigned i) { outb(0x3D4, i); return inb(0x3D5); }
unsigned char gp_drawn;

/* ---- Grafik (VGA, Modus 13h) --------------------------------------------
   Wie VioGetPhysBuf bei OS/2 1.x bekommt das Programm einen Selektor auf
   den Bildspeicher - aber bequemer: Beim Sitzungswechsel sichert der Kernel
   Bild (64 KB) und Palette in den Puffer der Sitzung und biegt den
   Selektor dorthin um; das Programm zeichnet im Hintergrund einfach
   weiter. Zurueck im Vordergrund: Karte umstellen, Bild und Palette
   zurueck, Selektor wieder auf A0000h. Kein BIOS im Protected Mode: die
   Register kommen aus den Standardtabellen der IBM-VGA. */
/* Puffer: 13h 64 KB Bild, 12h vier Ebenen zu 38400 Byte; Palette dahinter */
unsigned char hw_gfx;            /* Karte steht auf: 0 Text, 13h  */
static unsigned char text_dac[64 * 3], text_dac_ok;
/* Misc, Sequenzer 0-4, CRTC 0-24, Grafik 0-8, Attribut 0-20 */
static const unsigned char vga_mode13[61] = { 0x63,
    0x03, 0x01, 0x0F, 0x00, 0x0E,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x9C, 0x0E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00 };
static const unsigned char vga_mode03[61] = { 0x67,
    0x03, 0x00, 0x03, 0x00, 0x02,
    0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x4F, 0x0D, 0x0E,
    0x00, 0x00, 0x00, 0x00, 0x9C, 0x0E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A, 0x3B,
    0x3C, 0x3D, 0x3E, 0x3F, 0x0C, 0x00, 0x0F, 0x08, 0x00 };
/* 12h: Attributregister direkt durchgeschaltet (Farbe n = DAC-Eintrag n) */
static const unsigned char vga_mode12[61] = { 0xE3,
    0x03, 0x01, 0x0F, 0x00, 0x06,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xEA, 0x0C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F, 0x01, 0x00, 0x0F, 0x00, 0x00 };
/* Mode X (Michael Abrash): 13h ohne Chain-4 (SEQ 4 = 06h), CRTC im
   Bytebetrieb (14h = 0, 17h = E3h), 480 Rasterzeilen mit Doppelung =
   240 Zeilen; Punkt (x,y) in Ebene x & 3, Byte y * 80 + x / 4 */
static const unsigned char vga_modex[61] = { 0xE3,
    0x03, 0x01, 0x0F, 0x00, 0x06,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0D, 0x3E, 0x00, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xEA, 0xAC, 0xDF, 0x28, 0x00, 0xE7, 0x06, 0xE3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00 };

/* 640x480x256 (SVGA8): Zeiten wie 12h, Chain-4 und 256-Farben-Lesen wie
   13h, Zeile 640 Byte (CRTC 13h = 50h); dazu die Erweiterung des Chips
   (sv_ext). Werte der Register nachgelesen in 86Box (vid_svga.c,
   vid_et4000.c, vid_cl54xx.c), keine BIOS-Tabelle. */
static const unsigned char vga_svga[61] = { 0xE3,
    0x03, 0x01, 0x0F, 0x00, 0x0E,
    0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xEA, 0x0C, 0xDF, 0x50, 0x40, 0xE7, 0x04, 0xA3, 0xFF,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF,
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F, 0x01, 0x00, 0x0F, 0x00, 0x00 };
int __far vbe_probe(void);
int __far vbe_mode(int on);
void __far vbe_bank(unsigned b);
int __far vbe_lfb(void);
extern unsigned char cpu_386;
unsigned long sv_lfb;
unsigned char sv_chip;
static unsigned char sv_bank = 0xFF;
static unsigned char sv_on;             /* Chip-Erweiterung fuer SVGA8 an */

/* Modi fuer VIO_SVGA8 (FAPI_VESA, Merkliste 66, 17.12.2026): Eintrag 0
   ist 640x480 (eigene Register bzw. VBE 101h), dazu 800x600, 1024x768 ...
   in 256 Farben, die das BIOS setzt (VBE 4F02h bzw. Tseng-Modus 30h/38h
   ueber AH = 0) - je ein Ausflug in den Real Mode beim Wechsel, gezeichnet
   wird ueber das 64-KB-Fenster mit Bankumschaltung wie bei 640x480 */
unsigned __far vbe_call(unsigned ax, unsigned bx, unsigned cx);
int __far vbe_list(unsigned *out, int max, unsigned *kb);
int __far vbe_info(unsigned m, unsigned *wh, int bank);
struct svm svm[NSVM] = { { 0x101, 640, 480, 640, 0 } };
unsigned char nsvm = 1, sv_listed;
unsigned sv_memkb = 512;
static unsigned char sv_mi[NTASK];      /* Modus je Sitzung              */
static unsigned char sv_want;           /* fuer das naechste vio_setgfx  */
static unsigned char sv_cur;            /* Modus der Karte (sv_on)       */
unsigned char sv_nb[NSVM] = { 5 };   /* 64-KB-Baenke je Modus     */

/* Kennung im Video-BIOS (C000:0000-7FFF) */
static int rom_has(const char *t)
{
    unsigned char __far *p = MK_FP(SCRATCH, 0);
    unsigned i, k;
    for (i = 0; i < 0x7FF0; i++) {
        for (k = 0; t[k] && p[i + k] == (unsigned char)t[k]; k++)
            ;
        if (!t[k])
            return 1;
    }
    return 0;
}

/* Chip erkennen wie main (erst Kennung im BIOS, dann ein Register, das
   einen geschriebenen Wert behalten muss; alter Wert zurueck) */
static void sv_probe(void)
{
    unsigned short w[8];
    unsigned char a, b;
    win_save(w);
    scratch_map(0xC0000UL, 0x7FFF);
    sv_chip = SV_NONE;
    if (rom_has("Tseng")) {
        outb(0x3BF, 0x03);                  /* Tseng-Schluessel          */
        outb(0x3D8, 0xA0);
        a = inb(0x3CD);
        outb(0x3CD, 0x55);
        b = inb(0x3CD);
        outb(0x3CD, a);
        if (b == 0x55)
            sv_chip = SV_ET4;
    } else if (rom_has("Cirrus") || rom_has("CIRRUS") || rom_has("cirrus")) {
        a = inb(0x3C4);
        outb(0x3C4, 0x06);                  /* SR6 = 12h: Erweiterungen  */
        outb(0x3C5, 0x12);
        b = inb(0x3C5);
        outb(0x3C4, a);
        if (b == 0x12)
            sv_chip = SV_CL;
    }
    win_restore(w);
    if (sv_chip == SV_NONE && vbe_probe()) { /* sonst VESA 1.2: BIOS fuer */
        sv_chip = SV_VBE;                   /* den Modus, Fensterfunktion */
        svm[0].how = 1;
    }
    if (sv_chip == SV_NONE && cpu_386)      /* sonst VESA 2.0 linear     */
        vbe_lfb();
}

/* Bild vorn: Fenster bei A000h; SV_LFB: die gewaehlten 64 KB des linearen
   Bildspeichers. Den Selektor des Programms biegt dann gfx_alias um -
   nach jedem VioSetPlane laedt es ihn ohnehin neu */
static unsigned long sv_base(void)
{
    return sv_chip == SV_LFB && hw_gfx == SVGA8
        ? sv_lfb + ((unsigned long)sv_bank << 16) : 0xA0000UL;
}
static void gfx_alias(int s);

/* 64-KB-Abschnitt b fuer Lesen und Schreiben */
static void sv_setbank(unsigned b)
{
    if (b == sv_bank)
        return;
    sv_bank = (unsigned char)b;
    if (sv_chip == SV_ET4)
        outb(0x3CD, (b & 15) | ((b & 15) << 4));
    else if (sv_chip == SV_CL)
        gcr(0x09, b << 4);                  /* Schritte zu 4 KB          */
    else if (sv_chip == SV_VBE)
        vbe_bank(b);
    else if (sv_chip == SV_LFB && hw_gfx == SVGA8)
        gfx_alias(fg);
}

/* Modus k ueber das BIOS setzen, Bankregister des Chips frei -> 0 ok */
static int sv_bios(int k)
{
    int r = 0;
    if (svm[k].how == 1)
        r = vbe_call(0x4F02, svm[k].mode, 0) != 0x004F;
    else
        vbe_call(svm[k].mode & 0xFF, 0, 0);
    sv_bank = 0xFF;
    if (sv_chip == SV_ET4) {
        outb(0x3BF, 0x03);                  /* Tseng-Schluessel          */
        outb(0x3D8, 0xA0);
    } else if (sv_chip == SV_CL) {
        seqr(0x06, 0x12);
        gcr(0x0B, 0);                       /* ein Fenster, 4-KB-Schritte */
    }
    return r;
}

/* Erweiterungen fuer 8 Bit gepackt bzw. zurueck auf Standard-VGA */
static void sv_ext(int on)
{
    if (on)
        sv_cur = fg >= 0 ? sv_mi[fg] : 0;
    sv_on = (unsigned char)on;
    if (svm[sv_cur].how) {                  /* BIOS: Modus bzw. Modus 3  */
        if (on)
            sv_bios(sv_cur);
        else
            vbe_call(0x0003, 0, 0);
        sv_bank = 0xFF;
        return;
    }
    if (sv_chip == SV_ET4) {
        outb(0x3BF, 0x03);
        outb(0x3D8, 0xA0);
        outb(0x3CD, 0);
        crtc(0x33, 0);                      /* Startadresse Bits 16-17   */
        crtc(0x35, 0);                      /* kein Zeilensprung, 10 Bit */
    } else if (sv_chip == SV_CL) {
        seqr(0x06, 0x12);
        outb(0x3C4, 0x07);
        outb(0x3C5, (inb(0x3C5) & 0xF0) | (on ? 0x01 : 0));
        gcr(0x0B, 0);                       /* ein Fenster, 4-KB-Schritte */
        gcr(0x09, 0);
        crtc(0x1A, 0);
        crtc(0x1B, crtc_in(0x1B) & 0xE2);   /* Startadresse/Zeile hoch 0 */
        if (on) {                           /* Bit 1: ueber 256 KB anzeigen */
            crtc(0x1B, crtc_in(0x1B) | 0x02);   /* (sonst ab Zeile 409 der Anfang) */
            crtc(0x14, 0x00);               /* gepackt: Bytebetrieb      */
            crtc(0x17, 0xE3);
        }
    }
    sv_bank = 0;
}

/* ---- Grafik ------------------------------------------------------------- */
static void vga_regs(const unsigned char *t)
{
    unsigned i;
    if (sv_on && t != vga_svga) {           /* erst den Chip zurueck     */
        gfx_note(-1, 0, 0, 0);              /* Grafiktreiber: Zeiger aus */
        sv_ext(0);
    }
    seqr(0x00, 0x01);                       /* Sequenzer anhalten       */
    outb(0x3C2, t[0]);
    for (i = 1; i < 5; i++)
        seqr(i, t[1 + i]);
    seqr(0x00, 0x03);
    crtc(0x11, crtc_in(0x11) & 0x7F);       /* CRTC 0-7 freigeben       */
    for (i = 0; i < 25; i++)
        crtc(i, t[6 + i]);
    for (i = 0; i < 9; i++)
        gcr(i, t[31 + i]);
    inb(0x3DA);                             /* Attribut: Index zuerst   */
    for (i = 0; i < 21; i++) {
        outb(0x3C0, i);
        outb(0x3C0, t[40 + i]);
    }
    outb(0x3C0, 0x20);                      /* Bild an                  */
}

/* Mode X: Bildanfang (CRTC 0Ch/0Dh, Bytes je Ebene) */
static void set_start(unsigned a)
{
    crtc(0x0C, a >> 8);
    crtc(0x0D, a & 0xFF);
}

static void dac_io(int write, unsigned first, unsigned n, unsigned char __far *p)
{
    unsigned i;
    outb(write ? 0x3C8 : 0x3C7, first);
    for (i = 0; i < n * 3; i++)
        if (write)
            outb(0x3C9, p[i]);
        else
            p[i] = (unsigned char)inb(0x3C9);
}

/* Fenster SCRATCH auf den Puffer: part 0-3 = Bild (13h: nur 0, 64 KB;
   12h: Ebene part), part 4 = Palette */
static unsigned long save_part(int s, int part)
{
    unsigned long b = (unsigned long)ses[s].gfx_save << 8;
    if (part == 4)
        return b + GFX_IMG(ses[s].gfx);
    if (PLANAR(ses[s].gfx))
        while (part-- > 0)              /* ohne 32-Bit-Multiplikation   */
            b += PLANE12;
    return b;
}

static void map_save(int s, int part)
{
    scratch_map(save_part(s, part), part == 4 ? 767 :
                PLANAR(ses[s].gfx) ? PLANE12 - 1 : 0xFFFF);
}

/* Bild zwischen Bildspeicher und Puffer kopieren; out = 1: sichern */
static void gfx_copy(int s, int out)
{
    unsigned p;
    scratch2_map(0xA0000UL, 0xFFFF);
    if (ses[s].gfx == 0x13) {
        map_save(s, 0);
        if (out) {
            far_copy(SCRATCH, 0, SCRATCH2, 0, 0x8000);
            far_copy(SCRATCH, 0x8000, SCRATCH2, 0x8000, 0x8000);
        } else {
            far_copy(SCRATCH2, 0, SCRATCH, 0, 0x8000);
            far_copy(SCRATCH2, 0x8000, SCRATCH, 0x8000, 0x8000);
        }
        return;
    }
    for (p = 0; p < 4; p++) {               /* 12h/X: Ebene fuer Ebene  */
        map_save(s, (int)p);
        if (out) {
            gcr(0x04, p);                   /* Ebene p lesen            */
            far_copy(SCRATCH, 0, SCRATCH2, 0, PLANE12);
        } else {
            seqr(0x02, 1 << p);             /* nur Ebene p schreiben    */
            far_copy(SCRATCH2, 0, SCRATCH, 0, PLANE12);
        }
    }
}

/* Alias der Sitzung umbiegen (VioGetPhysBuf-Selektor); D_ALIAS (rsv)
   bleibt stehen. Bis Block 8 in kernel.c ueber put_desc, das rsv = 0
   setzte (main 640 setzt den Merker danach wieder): beim ersten
   Wegschalten bog gfx_alias den Selektor der GUI noch auf den Puffer,
   danach nie mehr zurueck - die GUI zeichnete nach der Rueckkehr
   unsichtbar in den Puffer (stand scheinbar still, oben Reste des
   Textmodus; vom Nutzer auf dem SCAT gemeldet), und der Eintrag galt
   als eigener Speicher der GUI. */
static void ldt_set(int t, unsigned sel, unsigned long base, unsigned limit)
{
    unsigned idx = sel >> 3;
    struct desc __far *d;
    if (t < 0 || t >= NTASK || idx < LDT_FIRST_FREE || idx >= LDTN(t) ||
        !((d = LDT(t, idx))->rsv & D_ALIAS))
        return;
    d->limit   = limit;
    d->base_lo = (unsigned short)base;
    d->base_hi = (unsigned char)(base >> 16);
    d->rsv     = (d->rsv & 0xFF) | ((unsigned)(base >> 16) & 0xFF00);
    d->access  = 0xF2;                      /* ACC_UDATA (kernel.c)      */
}

/* Selektor des Programms: vorn Bildspeicher, sonst Puffer (12h: Ebene) */
static void gfx_alias(int s)
{
    if (!ses[s].gfx_sel)
        return;
    if (s == fg && hw_gfx == ses[s].gfx)
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, sv_base(),
                PLANAR(ses[s].gfx) && !ses[s].gfx_dir ? PLANE12 - 1 : 0xFFFF);
    else
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, save_part(s, ses[s].gfx_plane),
                PLANAR(ses[s].gfx) ? PLANE12 - 1 : 0xFFFF);
}

/* Karte auf Text zurueck: Register, Palette, Zeichensatz (hw_lines = 0
   zwingt set_hw_lines zum Neuprogrammieren - 13h belegt auch Ebene 2) */
static void hw_text(void)
{
    gp_drawn = 0;
    vga_regs(vga_mode03);
    if (text_dac_ok)
        dac_io(1, 0, 64, (unsigned char __far *)text_dac);
    hw_lines = 0;
    hw_gfx = 0;
}

/* nach der Kompatibilitaetsbox (5.1): das BIOS hat die Karte eingestellt */
/* Direktzeichnen (VIOPL_DIRECT, aus main 6.6, auf dem 286): vorn hat die
   GUI IOPL 3 (gdir_t1 = Task + 1; start.asm r3_fix bzw. der Rueckweg der
   FAPI setzen es bei jedem Uebergang nach Ring 3 je Task) und den ganzen
   Bildspeicher; hinten loest der erste Portzugriff #GP(0) aus, gp_r3
   laesst ihn warten (vio_gdir_bg). Gesichert wird beim Wechsel wie
   bisher nur das Bild. Ohne I/O-Bitmap gilt IOPL 3 fuer alle Ports. */
unsigned char gdir_t1;

/* Merker des Programms (struct fapi_gdir) ueber SCRATCH2, 0 = nicht
   erreichbar (Datensegment ausgelagert: P = 0) */
static struct fapi_gdir __far *gdir_lk(int s)
{
    struct desc __far *d;
    int t = ses[s].gfx_task;
    if (!ses[s].gfx_dir || t < 0 || !ses[s].gfx_lsel)
        return 0;
    d = LDT(t, ses[s].gfx_lsel >> 3);
    if (!(d->access & 0x80) || d->limit < ses[s].gfx_loff + 3u)
        return 0;
    scratch2_map((d->base_lo | ((unsigned long)d->base_hi << 16)) + ses[s].gfx_loff, 3);
    return MK_FP(SCRATCH2, 0);
}

/* gp_r3: Task t zeichnet direkt und seine Sitzung ist hinten? -> Sitzung
   (Bild gilt dann nicht mehr), sonst -1 */
int __far vio_gdir_bg(int t)
{
    int s;
    for (s = 0; s < NTASK; s++)
        if (ses[s].used && ses[s].gfx_dir && ses[s].gfx_task == t) {
            if (s == fg && hw_gfx == ses[s].gfx)
                return -1;
            ses[s].gfx_lost = 1;
            return s;
        }
    return -1;
}

/* DH_GFXFG: Sitzung s vorn, Karte haelt ihr Grafikbild? Treiber mit
   Zeichenwerk (W32.SYS) zeichnen nur dann */
int __far gfx_isfg(int s)
{
    return s >= 0 && s == fg && ses[s].gfx && hw_gfx == ses[s].gfx;
}

void __far gfx_hwreset(void)
{
    hw_text();
}

/* Grafiksitzung kommt nach vorn: Karte umstellen, Bild und Palette aus
   dem Puffer, Selektor auf den Bildspeicher. -> 1 = Grafik vorn */
int __far gfx_in(void)
{
    unsigned short w[8];
    if (fg < 0 || !ses[fg].gfx) {
        if (hw_gfx)
            hw_text();                      /* Textsitzung vorn         */
        return 0;
    }
    win_save(w);
    if (!text_dac_ok) {                     /* Textpalette einmal merken */
        dac_io(0, 0, 64, (unsigned char __far *)text_dac);
        text_dac_ok = 1;
    }
    if (ses[fg].gfx == SVGA8) {             /* kein Bild im Puffer: das  */
        int k = sv_mi[fg];
        if (!svm[k].how)                    /* Programm zeichnet neu     */
            vga_regs(vga_svga);
        sv_ext(1);
        sv_setbank(ses[fg].gfx_plane);
        ses[fg].gfx_page = 1;
        hw_gfx = SVGA8;
        gfx_note(fg, svm[k].w, svm[k].h, svm[k].pitch); /* Zeiger an     */
        gp_drawn = 0;
        map_save(fg, 4);
        dac_io(1, 0, 256, MK_FP(SCRATCH, 0));
        win_restore(w);
        gfx_alias(fg);
        return 1;
    }
    vga_regs(ses[fg].gfx == 0x12 ? vga_mode12 : ses[fg].gfx == MODEX ? vga_modex
                                                                     : vga_mode13);
    hw_gfx = ses[fg].gfx;
    gp_drawn = 0;                           /* Bild kommt aus dem Puffer */
    gfx_copy(fg, 0);
    if (PLANAR(hw_gfx)) {                   /* Ebene des Programms      */
        seqr(0x02, 1 << ses[fg].gfx_plane);
        gcr(0x04, ses[fg].gfx_plane);
    }
    if (hw_gfx == MODEX)
        set_start(ses[fg].gfx_page ? PAGEX : 0);
    map_save(fg, 4);
    dac_io(1, 0, 256, MK_FP(SCRATCH, 0));
    if (ses[fg].gfx_dir) {                  /* Direktzeichnen: IOPL 3,   */
        struct fapi_gdir __far *g;          /* Zurueckholen zaehlen      */
        gdir_t1 = (unsigned char)(ses[fg].gfx_task + 1);
        if ((g = gdir_lk(fg)) != 0) {
            g->gen++;
            if (ses[fg].gfx_lost)
                g->lost = 1;
            ses[fg].gfx_lost = 0;
        }
    }
    win_restore(w);
    gfx_alias(fg);
    return 1;
}

/* Grafiksitzung geht nach hinten: Bild in den Puffer, Selektor dorthin */
void __far gfx_out(void)
{
    unsigned short w[8];
    if (fg < 0 || !ses[fg].gfx || hw_gfx != ses[fg].gfx)
        return;
    gptr_remove();                          /* Zeiger nicht mitsichern  */
    win_save(w);
    if (ses[fg].gfx_dir) {                  /* Direktzeichnen: mitten in */
        struct fapi_gdir __far *g = gdir_lk(fg);    /* einer Operation?  */
        if (!g || g->busy)
            ses[fg].gfx_lost = 1;
        gdir_t1 = 0;                        /* IOPL weg (start.asm r3_fix) */
        gcr(0x05, 0);                       /* Lesemodus 0 fuers Sichern */
        gcr(0x03, 0);
        gcr(0x08, 0xFF);
    }
    if (hw_gfx != SVGA8)                    /* SVGA8: Puffer nur Attrappe */
        gfx_copy(fg, 1);
    else
        gfx_note(-1, 0, 0, 0);              /* Grafiktreiber: Zeiger aus */
    win_restore(w);
    hw_gfx = 0xFF;                          /* Karte haelt nichts mehr  */
    gfx_alias(fg);
}

/* Vorgabepalette (Werte 0-63): 16 EGA-Farben, 6x6x6-Wuerfel, Graustufen */
static void def_palette(unsigned char __far *p)
{
    static const unsigned char ega[16][3] = {
        {0,0,0},{0,0,42},{0,42,0},{0,42,42},{42,0,0},{42,0,42},{42,21,0},{42,42,42},
        {21,21,21},{21,21,63},{21,63,21},{21,63,63},{63,21,21},{63,21,63},{63,63,21},{63,63,63} };
    unsigned i, r, g, b, k = 0;
    for (i = 0; i < 16; i++) {
        p[k++] = ega[i][0]; p[k++] = ega[i][1]; p[k++] = ega[i][2];
    }
    for (r = 0; r < 6; r++)
        for (g = 0; g < 6; g++)
            for (b = 0; b < 6; b++) {
                p[k++] = (unsigned char)(r * 63 / 5);
                p[k++] = (unsigned char)(g * 63 / 5);
                p[k++] = (unsigned char)(b * 63 / 5);
            }
    for (i = 0; i < 24; i++) {
        g = i * 63 / 23;
        p[k++] = (unsigned char)g;
        p[k++] = (unsigned char)g;
        p[k++] = (unsigned char)g;
    }
}

/* VioSetGfx: mode 13h = Grafik, 0 = zurueck auf Text. 0 = ok, -1 Fehler */
int __far vio_setgfx(int s, int t, unsigned mode)
{
    unsigned short w[8];
    if (s < 0 || !ses[s].used)
        return -1;
    if (mode == 0) {
        if (!ses[s].gfx)
            return 0;
        if (ses[s].gfx_sel)
            ldt_drop(ses[s].gfx_task, ses[s].gfx_sel);
        ses[s].gfx_sel = 0;
        if (ses[s].gfx_dir && gdir_t1 == (unsigned char)(ses[s].gfx_task + 1))
            gdir_t1 = 0;
        ses[s].gfx_dir = 0;
        mem_free(ses[s].gfx_save, GFX_UNITS(ses[s].gfx));
        ses[s].gfx = 0;
        ses[s].gfx_save = 0;
        if (s == fg)
            redraw();                       /* Karte auf Text, Bild neu */
        return 0;
    }
    if (mode == SVGA8 && vga_ok && sv_chip == SV_UNK) {
        sv_probe();
        if (sv_chip >= SV_VBE || sv_chip == SV_NONE) {
            hw_text();                      /* VBE-Probe: BIOS-Modus 3,  */
            redraw();                       /* AT-DOS stellt alles neu   */
        }
    }
    if ((mode != 0x13 && !PLANAR(mode) && (mode != SVGA8 || sv_chip < SV_ET4)) || !vga_ok)
        return -1;
    if (ses[s].gfx && (ses[s].gfx != mode ||  /* anderer Modus: neu     */
                       (mode == SVGA8 && sv_mi[s] != sv_want)))
        vio_setgfx(s, t, 0);
    if (!ses[s].gfx) {
        ses[s].gfx_save = mem_alloc(GFX_UNITS(mode));
        if (!ses[s].gfx_save)
            return -1;
    }
    ses[s].gfx = (unsigned char)mode;
    sv_mi[s] = mode == SVGA8 ? sv_want : 0; /* FAPI_VESA: Modus k        */
    sv_want = 0;
    ses[s].gfx_plane = 0;
    ses[s].gfx_page = 0;
    win_save(w);                            /* Puffer: schwarz, Palette */
    if (!PLANAR(mode)) {
        map_save(s, 0);
        zero_seg(SCRATCH, 0x8000);
    } else {
        unsigned p;
        for (p = 0; p < 4; p++) {
            map_save(s, (int)p);
            zero_seg(SCRATCH, PLANE12 / 2);
        }
    }
    map_save(s, 4);
    def_palette(MK_FP(SCRATCH, 0));
    win_restore(w);
    ses[s].gfx_task = (signed char)t;
    if (s == fg) {
        hw_gfx = 0xFF;                      /* neu einstellen           */
        redraw();
    }
    return 0;
}

/* VioGetPhysBuf: Basis des Bildes (vorn A0000h, sonst Puffer); merkt den
   Selektor, damit der Kernel ihn beim Wechsel umbiegen kann */
unsigned long __far vio_gfx_base(int s)
{
    if (s == fg && hw_gfx == ses[s].gfx)
        return sv_base() & 0xFFFFFFUL;      /* Rest: vio_gfx_reg         */
    return save_part(s, ses[s].gfx_plane);
}

unsigned __far vio_gfx_limit(int s)
{
    return PLANAR(ses[s].gfx) ? PLANE12 - 1 : 0xFFFF;
}

/* VioSetPlane (12h): Ebene p (0-3) zum Schreiben und Lesen */
int __far vio_setplane(int s, unsigned p, int t, unsigned sel, unsigned off)
{
    if (p == VIOPL_DIRECT) {                /* Direktzeichnen (12h)      */
        if (s < 0 || !ses[s].used || ses[s].gfx != 0x12 || !ses[s].gfx_sel ||
            ses[s].gfx_task != t)
            return -1;
        ses[s].gfx_lsel = sel;
        ses[s].gfx_loff = off;
        ses[s].gfx_lost = 0;
        ses[s].gfx_dir = 1;
        gfx_alias(s);
        if (s == fg && hw_gfx == ses[s].gfx)
            gdir_t1 = (unsigned char)(t + 1);
        return 0;
    }
    if (s >= 0 && ses[s].used && ses[s].gfx == SVGA8) {
        if (p >= sv_nb[sv_mi[s]])
            return -1;
        ses[s].gfx_plane = (unsigned char)p;
        if (s != fg || hw_gfx != SVGA8)
            return -1;                      /* hinten: nicht zeichnen    */
        sv_setbank(p);
        if (ses[s].gfx_page) {
            ses[s].gfx_page = 0;
            return 1;                       /* alles neu zeichnen        */
        }
        return 0;
    }
    if (s < 0 || !ses[s].used || !PLANAR(ses[s].gfx) || p > 3)
        return -1;
    ses[s].gfx_plane = (unsigned char)p;
    if (s == fg && hw_gfx == ses[s].gfx) {
        seqr(0x02, 1 << p);
        gcr(0x04, p);
    } else
        gfx_alias(s);                       /* Hintergrund: Puffer-Ebene */
    return 0;
}

int __far vio_gfx_reg(int s, int t, unsigned sel)
{
    if (s < 0 || !ses[s].used || !ses[s].gfx)
        return -1;
    if (ses[s].gfx_sel)                     /* nur einer je Sitzung     */
        ldt_drop(ses[s].gfx_task, ses[s].gfx_sel);
    ses[s].gfx_task = (signed char)t;
    ses[s].gfx_sel = sel;
    if (sv_chip == SV_LFB)                  /* Basis ueber 16 MB         */
        gfx_alias(s);
    return 0;
}

int __far vio_is_gfx(int s)
{
    return s >= 0 && ses[s].used && ses[s].gfx;
}

static unsigned char gp_cw = 15, gp_cb; /* Farben fuer Sitzung gp_cs     */
static signed char gp_cs = -1;

/* VioSetPalette: n Eintraege ab first (je 3 Byte, 0-63) aus sel:off */
void __far vio_setpal(int s, unsigned first, unsigned n, unsigned sel, unsigned off)
{
    unsigned short w[8];
    if (!ses[s].gfx || first > 255 || n == 0 || n > 256 - first)
        return;
    win_save(w);
    map_save(s, 4);
    far_copy(SCRATCH, first * 3, sel, off, n * 3);
    if (s == gp_cs)
        gp_cs = -1;                         /* Zeigerfarben neu bestimmen */
    if (s == fg && hw_gfx == ses[s].gfx)
        dac_io(1, first, n, MK_FP(sel, off));
    win_restore(w);
}

/* ---- Mauszeiger in der Grafik ---------------------------------------------
   Pfeil 10x16, weiss mit schwarzem Rand (Bit 15 = linke Spalte). Das
   Programm schreibt jederzeit selbst in den Bildspeicher: beim Entfernen
   kommt nur zurueck, was noch genau so aussieht, wie der Kernel es
   gezeichnet hat - darueber Gemaltes bleibt (wie beim Textzeiger).
   Gegen Flackern (auf dem 286 sichtbar): Entfernen und neu Zeichnen in
   einem Durchgang ueber beide Flaechen - jeder Punkt wird hoechstens
   einmal geschrieben, der Zeiger ist nie weg. Zwei Zustaende (alt/neu)
   im Wechsel; Mode X malt beim Seitenwechsel erst auf die neue Seite. */
static const unsigned short gptr_w[16] = {
    0x0000, 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00,
    0x7F00, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000 };
static const unsigned short gptr_b[16] = {
    0x8000, 0xC000, 0xA000, 0x9000, 0x8800, 0x8400, 0x8200, 0x8100,
    0x8080, 0x83C0, 0x9200, 0xA900, 0xC900, 0x8480, 0x0480, 0x0300 };
struct gpst {
    int x, y;
    unsigned page;                      /* Mode X: Anfang der Seite     */
    unsigned char mode;
    unsigned char cw, cb;               /* 256 Farben: Farbe Pfeil/Rand  */
    unsigned char save[16][12];         /* 13h/X: Punkte; 12h: 3 Byte x 4 Ebenen */
};
static struct gpst gst[2];
static unsigned char gci;               /* gst[gci] ist gezeichnet      */
static unsigned long gp_check;          /* letzte Pruefung (Takte)      */

/* 256 Farben: wie der Microsoft-Treiber Farbe 15 fuer den Pfeil und 0 fuer
   den Rand - setzt das Programm dort Farben ohne Abstand (GRAFIK X:
   Regenbogen, beide Cyan), nimmt der Zeiger die hellste und die dunkelste
   Farbe der Palette. Gerufen mit gesicherten Fenstern. */
static void gp_colors(void)
{
    unsigned char __far *p = MK_FP(SCRATCH, 0);
    unsigned i, l, hi = 0, lo = 0xFFFF;

    if (gp_cs == fg)
        return;
    gp_cs = (signed char)fg;
    gp_cw = 15;
    gp_cb = 0;
    if (fg < 0 || !ses[fg].gfx_save)
        return;
    map_save(fg, 4);
#define LUM(k) ((unsigned)p[(k) * 3] * 30 + (unsigned)p[(k) * 3 + 1] * 59 + \
                (unsigned)p[(k) * 3 + 2] * 11)
    if (LUM(15) >= LUM(0) + 3000)           /* 15 deutlich heller als 0 */
        return;
    for (i = 0; i < 256; i++) {
        l = LUM(i);
        if (l > hi || i == 0) {
            hi = l;
            gp_cw = (unsigned char)i;
        }
        if (l < lo) {
            lo = l;
            gp_cb = (unsigned char)i;
        }
    }
#undef LUM
}

/* Bytemaske des Pfeils fuer Byte i (0-2) einer Zeile, Verschiebung sh */
static unsigned char gmask(unsigned short m, unsigned i, unsigned sh)
{
    return (unsigned char)(i == 0 ? m >> (8 + sh) : i == 1 ? (m >> sh) & 0xFF
                                                          : (m << (8 - sh)) & 0xFF);
}

/* Farbe des Pfeils an (x,y): 15, 0 oder -1 (nicht Teil des Pfeils) */
static int gpix(const struct gpst *g, int x, int y)
{
    unsigned r, c;
    if (!g || x < g->x || y < g->y || x >= g->x + 10 || y >= g->y + 16)
        return -1;
    r = (unsigned)(y - g->y);
    c = (unsigned)(x - g->x);
    if (gptr_w[r] & (0x8000 >> c))
        return 15;
    if (gptr_b[r] & (0x8000 >> c))
        return 0;
    return -1;
}

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

/* 13h/Mode X: o entfernen und n zeichnen (je 0 = entfaellt), Punkt fuer
   Punkt ueber beide Flaechen */
static void gcomb_px(const struct gpst *o, struct gpst *n)
{
    unsigned char __far *v = MK_FP(SCRATCH2, 0);
    const struct gpst *g = n ? n : o;
    int x, y, oc, nc, x0, x1, y0, y1, w = 320, h = g->mode == MODEX ? 240 : 200;
    unsigned a;
    unsigned char cur, bg, val;

    x0 = o && n ? imin(o->x, n->x) : g->x;
    y0 = o && n ? imin(o->y, n->y) : g->y;
    x1 = imin((o && n ? imax(o->x, n->x) : g->x) + 10, w);
    y1 = imin((o && n ? imax(o->y, n->y) : g->y) + 16, h);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            oc = gpix(o, x, y);
            nc = gpix(n, x, y);
            if (oc < 0 && nc < 0)
                continue;
            if (g->mode == MODEX) {         /* Ebene x & 3              */
                a = (unsigned)y * 80 + ((unsigned)x >> 2) + g->page;
                seqr(0x02, 1 << (x & 3));
                gcr(0x04, x & 3);
            } else
                a = (unsigned)y * 320 + (unsigned)x;
            cur = v[a];
            bg = oc >= 0 && cur == (oc ? o->cw : o->cb) ? o->save[y - o->y][x - o->x] : cur;
            if (nc >= 0) {
                n->save[y - n->y][x - n->x] = bg;
                val = nc ? n->cw : n->cb;
            } else
                val = bg;
            if (val != cur)
                v[a] = val;
        }
}

/* Masken des Pfeils g fuer Byte bx in Zeile y (12h); -> 0 = nicht dabei */
static int gbyte(const struct gpst *g, int y, int bx, unsigned char *wm,
                 unsigned char *bm, unsigned *r, unsigned *i)
{
    int b0;
    *wm = *bm = 0;
    if (!g || y < g->y || y >= g->y + 16)
        return 0;
    b0 = g->x >> 3;
    if (bx < b0 || bx > b0 + 2)
        return 0;
    *r = (unsigned)(y - g->y);
    *i = (unsigned)(bx - b0);
    *wm = gmask(gptr_w[*r], *i, (unsigned)g->x & 7);
    *bm = gmask(gptr_b[*r], *i, (unsigned)g->x & 7);
    return (*wm | *bm) != 0;
}

/* 12h: dasselbe Byte fuer Byte, je Ebene ein Schreibzugriff */
static void gcomb_12(const struct gpst *o, struct gpst *n)
{
    unsigned char __far *v = MK_FP(SCRATCH2, 0);
    volatile unsigned char __far *vv = MK_FP(SCRATCH2, 0);
    const struct gpst *g = n ? n : o;
    int y, bx, y0, y1, b0, b1, ho, hn;
    unsigned a, pl, orow = 0, oi = 0, nrow = 0, ni = 0;
    unsigned char owm, obm, nwm, nbm, cur[4], an, orr, ko, bg, val;

    y0 = o && n ? imin(o->y, n->y) : g->y;
    y1 = imin((o && n ? imax(o->y, n->y) : g->y) + 16, 480);
    b0 = o && n ? imin(o->x, n->x) >> 3 : g->x >> 3;
    b1 = imin(((o && n ? imax(o->x, n->x) : g->x) >> 3) + 3, 80);
    gcr(0x08, 0xFF);
    for (y = y0; y < y1; y++)
        for (bx = b0; bx < b1; bx++) {
            ho = gbyte(o, y, bx, &owm, &obm, &orow, &oi);
            hn = gbyte(n, y, bx, &nwm, &nbm, &nrow, &ni);
            if (!ho && !hn)
                continue;
            a = (unsigned)y * 80 + (unsigned)bx;
            for (an = 0xFF, orr = 0, pl = 0; pl < 4; pl++) {
                gcr(0x04, pl);
                cur[pl] = vv[a];
                an &= cur[pl];
                orr |= cur[pl];
            }
            /* noch unveraenderte Punkte des alten Pfeils: weiss = alle
               Ebenen 1, schwarz = alle 0 */
            ko = (unsigned char)((owm & an) | (obm & ~orr));
            for (pl = 0; pl < 4; pl++) {
                bg = ko ? (unsigned char)((cur[pl] & ~ko) | (o->save[orow][oi * 4 + pl] & ko))
                        : cur[pl];
                if (hn) {
                    n->save[nrow][ni * 4 + pl] = bg;
                    val = (unsigned char)((bg & ~(nwm | nbm)) | nwm);
                } else
                    val = bg;
                if (val != cur[pl]) {
                    seqr(0x02, 1 << pl);
                    v[a] = val;
                }
            }
        }
}

/* o entfernen, n zeichnen (0 = entfaellt); sich nicht ueberlappende
   Flaechen nacheinander (erst neu, dann alt) */
static void gcomb(const struct gpst *o, struct gpst *n)
{
    unsigned short w[8];
    unsigned char m = n ? n->mode : o->mode;

    if (o && n && (o->page != n->page || o->x >= n->x + 16 || n->x >= o->x + 16 ||
                   o->y >= n->y + 16 || n->y >= o->y + 16)) {
        gcomb(0, n);
        gcomb(o, 0);
        return;
    }
    win_save(w);
    scratch2_map(0xA0000UL, 0xFFFF);
    if (m == 0x12)
        gcomb_12(o, n);
    else
        gcomb_px(o, n);
    if (PLANAR(m) && fg >= 0) {             /* Ebene des Programms      */
        seqr(0x02, 1 << ses[fg].gfx_plane);
        gcr(0x04, ses[fg].gfx_plane);
    }
    win_restore(w);
}

void __far gptr_remove(void)
{
    if (gp_drawn) {
        if (hw_gfx == gst[gci].mode)
            gcomb(&gst[gci], 0);
        gp_drawn = 0;
    }
}

/* Zeiger nach (x,y) auf Seite page; alter wird im selben Zug entfernt
   (keep = 1: alter bleibt stehen - VioSetPage nimmt ihn erst nach dem
   Umschalten weg) */
static void gptr_to_k(int x, int y, unsigned page, int keep)
{
    struct gpst *n = &gst[gci ^ 1];
    n->x = x;
    n->y = y;
    n->page = page;
    n->mode = hw_gfx;
    if (hw_gfx != 0x12) {                   /* Farben bei gesicherten Fenstern */
        unsigned short w[8];
        win_save(w);
        gp_colors();
        win_restore(w);
    }
    n->cw = gp_cw;
    n->cb = gp_cb;
    gcomb(!keep && gp_drawn && gst[gci].mode == hw_gfx ? &gst[gci] : 0, n);
    gci ^= 1;
    gp_drawn = 1;
}

static void gptr_to(int x, int y, unsigned page)
{
    gptr_to_k(x, y, page, 0);
}

static unsigned gfx_pagestart(void)
{
    return hw_gfx == MODEX && ses[fg].gfx_page ? PAGEX : 0;
}

/* Zeiger nachfuehren. Gezeichnet wird moeglichst im Strahlruecklauf
   (3DAh Bit 3), sonst kreuzt der Strahl auf dem 286 den halb gezeichneten
   Zeiger und er flackert: idle = 1 (alle Tasks warten) wartet auf den
   Beginn des Ruecklaufs (hoechstens 2 Takte); sonst nur, wenn gerade
   Ruecklauf ist oder die Aenderung schon 30 ms wartet. */
static unsigned long gp_pend;           /* Aenderung wartet seit        */
static unsigned char gp_pending;

static int gptr_vsync(int idle)
{
    unsigned long t = get_ticks();
    if (!gp_pending) {
        gp_pending = 1;
        gp_pend = t;
    }
    if (idle) {
        while ((inb(0x3DA) & 0x08) && get_ticks() - t < 2)
            ;
        while (!(inb(0x3DA) & 0x08) && get_ticks() - t < 2)
            ;
        return 1;
    }
    return (inb(0x3DA) & 0x08) || t - gp_pend >= 3;
}

static void gptr_update_v(int idle)
{
    int show = fg >= 0 && ses[fg].gfx && hw_gfx == ses[fg].gfx && hw_gfx != SVGA8 && mou_nbtn &&
               ses[fg].mou_owner >= 0 && ses[fg].mou_show;
    int x, y;
    struct gpst *g = &gst[gci];

    if (!show) {
        gptr_remove();
        return;
    }
    x = hw_gfx == 0x13 || hw_gfx == MODEX ? mx >> 1 : mx;
    y = hw_gfx == 0x13 || hw_gfx == MODEX ? my >> 1 : my;
    if ((!gp_drawn || x != g->x || y != g->y || g->mode != hw_gfx ||
         g->page != gfx_pagestart() || get_ticks() - gp_check >= 5) &&
        gptr_vsync(idle)) {
        gp_pending = 0;
        /* auch ohne Bewegung alle 50 ms: hat das Programm ueber den
           Zeiger gemalt, wird das neuer Hintergrund und der Zeiger
           kommt zurueck (geschrieben wird nur, was fehlt) */
        gp_check = get_ticks();
        gptr_to(x, y, gfx_pagestart());
    }
}

void __far gptr_update(void)
{
    gptr_update_v(0);
}

/* Leerlauf des Schedulers (vor HLT): Zeiger im Strahlruecklauf zeichnen */
void __far vio_idle(void)
{
    if (fg >= 0 && ses[fg].gfx)
        gptr_update_v(1);
}

/* VioSetPage (Mode X): Seite p (0/1) zeigen. Der neue Anfang gilt ab dem
   naechsten Bildwechsel; vorn wartet der Aufruf auf den Beginn des
   Strahlruecklaufs (hoechstens 2 Takte), damit das Programm danach
   gefahrlos in die andere Seite zeichnet. */
int __far vio_setpage(int s, unsigned p)
{
    unsigned long t;
    if (s < 0 || !ses[s].used || ses[s].gfx != MODEX || p > 1)
        return -1;
    if (s == fg && hw_gfx == MODEX) {
        /* Zeiger erst auf die neue (noch verdeckte) Seite, dann
           umschalten, dann von der alten nehmen - nie ohne Zeiger */
        int was = gp_drawn;
        struct gpst *o = &gst[gci];
        /* gptr_to nahm den alten Zeiger sofort mit weg (andere Seite) -
           bis zum Umschalten (bis zu einem Bild) zeigte die Karte die
           alte Seite ohne Zeiger: in 86Box unterhalb der Strahlstelle
           verschwunden (vom Nutzer gemeldet) */
        if (was)
            gptr_to_k(o->x, o->y, p ? PAGEX : 0, 1);  /* gci zeigt nun auf neu */
        /* Fristen je 4 Takte: 2 Takte konnten wegen der Taktgrenze gut
           10 ms sein, ein Bild dauert 14-17 ms - dann zeigte die Karte
           noch die alte Seite, waehrend das Programm schon hineinzeichnete
           (Zeiger in 86Box unten weg, Bild zerrissen) */
        t = get_ticks();
        while ((inb(0x3DA) & 0x08) && get_ticks() - t < 4)
            ;                               /* laufenden Ruecklauf abwarten */
        set_start(p ? PAGEX : 0);
        ses[s].gfx_page = (unsigned char)p;
        t = get_ticks();
        while (!(inb(0x3DA) & 0x08) && get_ticks() - t < 4)
            ;                               /* neuer Anfang uebernommen */
        if (was)
            gcomb(o, 0);                    /* alte Seite aufraeumen    */
        cur_dirty = 1;
    } else
        ses[s].gfx_page = (unsigned char)p;
    return 0;
}

/* ---- 5.1: Kompatibilitaetsbox mit Grafik ---------------------------------
   Kommt die Box (Real Mode, schreibt direkt auf die Karte) per Alt+Esc
   zurueck und steht die Karte auf Grafik (GC 6 Bit 0, erkennt auch Mode X),
   sichert rbox.c alles wie raw_out in 6.0: Misc, Sequenzer, CRTC, Grafik,
   Attribut (61 Byte wie die Tabellen), DAC und die vier Ebenen zu 64 KB.
   Puffer: Ebenen ab buf, Register ab buf + 40000h (1 KB). */
static unsigned char rb_t[61];

static void rb_regs_in(void)
{
    unsigned i;
    rb_t[0] = (unsigned char)inb(0x3CC);
    for (i = 0; i < 5; i++) {
        outb(0x3C4, i);
        rb_t[1 + i] = (unsigned char)inb(0x3C5);
    }
    for (i = 0; i < 25; i++)
        rb_t[6 + i] = (unsigned char)crtc_in(i);
    for (i = 0; i < 9; i++) {
        outb(0x3CE, i);
        rb_t[31 + i] = (unsigned char)inb(0x3CF);
    }
    for (i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(0x3C0, i);
        rb_t[40 + i] = (unsigned char)inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x3C0, 0x20);
}

/* Ebenen einzeln: A0000 64 KB, ohne Ketten, Schreibmodus 0 */
static void rb_planes(unsigned long buf, int out)
{
    unsigned p;
    seqr(0x04, 0x06);
    gcr(0x01, 0x00);
    gcr(0x03, 0x00);
    gcr(0x05, 0x00);
    gcr(0x06, 0x05);
    gcr(0x08, 0xFF);
    scratch2_map(0xA0000UL, 0xFFFF);
    for (p = 0; p < 4; p++, buf += 0x10000UL) {
        scratch_map(buf, 0xFFFF);
        if (out) {
            gcr(0x04, p);
            far_copy(SCRATCH, 0, SCRATCH2, 0, 0x8000);
            far_copy(SCRATCH, 0x8000, SCRATCH2, 0x8000, 0x8000);
        } else {
            seqr(0x02, 1 << p);
            far_copy(SCRATCH2, 0, SCRATCH, 0, 0x8000);
            far_copy(SCRATCH2, 0x8000, SCRATCH, 0x8000, 0x8000);
        }
    }
}

/* -> 1 Grafik gesichert, 0 Textmodus (das sichert der Stummel selbst) */
int __far rb_gfx_save(unsigned long buf)
{
    unsigned i;
    unsigned char __far *q;
    outb(0x3CE, 0x06);
    if (!(inb(0x3CF) & 1))
        return 0;
    rb_regs_in();
    scratch_map(buf + 0x40000UL, 1023);
    q = MK_FP(SCRATCH, 0);
    for (i = 0; i < 61; i++)
        q[i] = rb_t[i];
    dac_io(0, 0, 256, q + 64);
    rb_planes(buf, 1);
    return 1;
}

void __far rb_gfx_load(unsigned long buf)
{
    unsigned i;
    unsigned char __far *q;
    rb_planes(buf, 0);
    scratch_map(buf + 0x40000UL, 1023);
    q = MK_FP(SCRATCH, 0);
    for (i = 0; i < 61; i++)
        rb_t[i] = q[i];
    dac_io(1, 0, 256, q + 64);
    vga_regs(rb_t);
    hw_gfx = 0;                             /* Karte gehoert der Box     */
}

/* Textpalette merken, solange AT-DOS sie zeigt (hw_text braucht sie nach
   Grafik in der Box) */
void __far gfx_textdac(void)
{
    if (!text_dac_ok && !hw_gfx) {
        dac_io(0, 0, 64, (unsigned char __far *)text_dac);
        text_dac_ok = 1;
    }
}

/* ---- FAPI_VESA (Liste und Wahl in vbe12.c, KTEXT2 ist voll) ---- */
int __far sv_fbios(int k) { return sv_bios(k); }
void __far sv_fbank(unsigned b)         /* Proben ueber SCRATCH          */
{
    sv_setbank(b);
    if (sv_chip == SV_LFB) {
        unsigned long l = sv_lfb + ((unsigned long)b << 16);
        scratch_map(l & 0xFFFFFFUL, 0xFFFF);
        gdt[SCRATCH >> 3].rsv = (unsigned)(l >> 16) & 0xFF00;
    }
}
int __far sv_fok(int s) { return ses[s].used && vga_ok; }
void __far sv_fprep(void)               /* Chip kennen, danach Text neu  */
{
    gfx_out();                          /* Grafik vorn (GUI zeichnet     */
                                        /* direkt): Bild sichern, redraw */
                                        /* in sv_ftext holt es zurueck   */
    if (sv_chip == SV_UNK)
        sv_probe();
}
void __far sv_ftext(void)
{
    sv_bank = 0xFF;
    hw_text();
    redraw();
}
int __far sv_fset(int s, int t, int k)
{
    sv_want = (unsigned char)k;
    return vio_setgfx(s, t, SVGA8);
}

/* Maus: groesster Punkt der Grafiksitzung s (y = 0 waagrecht) */
unsigned __far vio_svlim(int s, int y)
{
    int k = s >= 0 && ses[s].gfx == SVGA8 ? sv_mi[s] : 0;
    return (y ? svm[k].h : svm[k].w) - 1;
}
