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
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "../include/vdd.h"
#include "k2.h"                         /* zuletzt: lenkt Kernelhilfen um */
#include "task.h"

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

/* ---- Grafik ------------------------------------------------------------- */
static void vga_regs(const unsigned char *t)
{
    unsigned i;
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
/* VESA: der Kernel stellt den Modus ueber das Video-BIOS ein (vesa.c,
   kurzer Real-Mode-Aufruf); den linearen Bildspeicher bildet paging.c
   pg_lfb in seine Fenster-Seitentabelle ab (vesa_lin = Basis fuer
   Deskriptoren). Das Programm sieht ihn ueber einen 64-KB-Selektor, den
   VioSetPlane(n) auf den n-ten Abschnitt ("Bank") legt - vorn auf den
   Bildspeicher, hinten auf den Puffer (Bild in vpg Seiten, Palette
   dahinter). Steht die Karte in einem VESA-Modus (vesa_hw), stellt der
   Kernel vor jedem anderen Modus mit dem BIOS erst Modus 3 ein - die
   SVGA-Register kennt er nicht. */
static unsigned long vesa_lin;          /* Bildspeicher fuer Deskriptoren */
static unsigned long vesa_phys;         /* ... physisch                  */
static unsigned char vesa_hw;           /* Karte steht auf VESA          */
/* Modus der Karte (aus dem Puffer der Sitzung, VP_INFO hinter der
   Palette): fuer den Mauszeiger; vp_xm/vp_ym begrenzen die Maus (vio.c) */
#define VP_INFO 768                     /* Breite, Hoehe, Pitch, Bit     */
#define VP_SAVE 784                     /* Zeiger-Hintergrund, 2 x 640   */
#define VP_GAMMA 2304                   /* DAC-Tabelle beim Loeschen     */
static unsigned vp_w, vp_h, vp_pitch, vp_bpp;
static unsigned vp_gmul;                /* 0 = linear, sonst Fenster (VBE 1.2) */
static unsigned char vp_split;          /* Fenster A schreiben, B lesen  */
static unsigned vesa_cb;                /* Fenster der Karte steht auf ...  */
void __far vesa_bank(unsigned n, int both);       /* vesa.c                        */

/* Fenster direkt in der Karte stellen statt per BIOS (4F05h, Ausflug in
   den Real Mode) - ein OUT je Wechsel (Wunsch des Nutzers, seine Karten
   in 86Box: ET4000/W32, Cirrus GD5434; die S3 hat linearen Speicher):
   - Tseng ET4000: 3CDh, Bits 0-3 Schreiben, 4-7 Lesen, je 64 KB (nur
     64-KB-Granularitaet und das erste MB, sonst BIOS); ET4000/W32 dazu
     3CBh Bit 0/4 = Bankbit 4 fuer Schreiben/Lesen (bis 2 MB; so bildet
     86Box sie nach, vid_et4000w32.c - nur gelesen);
   - Cirrus GD54xx: Grafikregister 9 (Offset 0) = Stelle in Granulari-
     taets-Schritten, wie es das BIOS bei 4F05h schreibt;
   - S3 (6.9, wo S3.SYS nicht linear schaltet: ISA, VL-Bus, ohne Treiber):
     CR6A ab Vision864/964, davor CR35 Bits 0-3 und CR51 Bits 2-3, je
     64 KB; Schluessel CR38/CR39.
   Erkennung erst lesend: Name im Video-BIOS (C000:0000-7FFF), dann der
   Schluessel der Karte und ein Register, das einen geschriebenen Wert
   behalten muss (alter Wert zurueck). */
#define CHIP_UNK    0
#define CHIP_NONE   1
#define CHIP_ET4000 2
#define CHIP_CIRRUS 3
#define CHIP_S3     4                   /* CR35/CR51                      */
#define CHIP_S3V    5                   /* CR6A                           */
static unsigned char svga_chip, et_w32;

/* S3: Schluessel, dann Register i; w = 1: v hineinschreiben. Was in CR38/39
   und im Index stand, kommt zurueck -> alter Wert */
static unsigned char s3_cr(unsigned i, int w, unsigned v)
{
    unsigned crt = (inb(0x3CC) & 1) ? 0x3D4 : 0x3B4;
    unsigned char ix = inb(crt), a, b, r;
    outb(crt, 0x38);
    a = inb(crt + 1);
    outb(crt + 1, 0x48);
    outb(crt, 0x39);
    b = inb(crt + 1);
    outb(crt + 1, 0xA5);
    outb(crt, i);
    r = inb(crt + 1);
    if (w)
        outb(crt + 1, v);
    outb(crt, 0x39);
    outb(crt + 1, b);
    outb(crt, 0x38);
    outb(crt + 1, a);
    outb(crt, ix);
    return r;
}

static int rom_has(const char *w)
{
    unsigned char __far *r = MK_FP(SCRATCH, 0);
    unsigned i, k;
    for (i = 0; i < 0x7FF0; i++) {
        for (k = 0; w[k] && r[i + k] == (unsigned char)w[k]; k++)
            ;
        if (!w[k])
            return 1;
    }
    return 0;
}

static unsigned char chip_probe(void)
{
    unsigned char a, b;

    scratch_map(0xC0000UL, 0x7FFF);
    if (rom_has("Tseng")) {
        outb(0x3BF, 0x03);                  /* Tseng-Schluessel          */
        outb(0x3D8, 0xA0);
        a = inb(0x3CD);
        outb(0x3CD, 0x55);
        b = inb(0x3CD);
        outb(0x3CD, a);
        if (b != 0x55)
            return CHIP_NONE;
        if (rom_has("W32")) {               /* W32: 3CBh muss behalten   */
            a = inb(0x3CB);
            outb(0x3CB, 0x11);
            b = inb(0x3CB);
            outb(0x3CB, a);
            et_w32 = (b & 0x11) == 0x11;
        }
        return CHIP_ET4000;
    }
    if (rom_has("Cirrus") || rom_has("CIRRUS")) {
        a = inb(0x3C4);                     /* Index des Programms lassen */
        outb(0x3C4, 0x06);                  /* SR6 = 12h: Erweiterungen  */
        outb(0x3C5, 0x12);                  /* frei, liest dann 12h      */
        b = inb(0x3C5);
        outb(0x3C4, a);
        return b == 0x12 ? CHIP_CIRRUS : CHIP_NONE;
    }
    if (rom_has("S3 ")) {                   /* CR30: Kennung, nur mit    */
        a = s3_cr(0x30, 0, 0);              /* Schluessel                */
        if ((a & 0xF0) == 0xC0 || (a & 0xF0) == 0xD0 || (a & 0xF0) == 0xE0) {
            b = s3_cr(0x6A, 1, 0x05);
            return s3_cr(0x6A, 1, b) == 0x05 ? CHIP_S3V : CHIP_NONE;
        }
        if ((a & 0xF0) == 0x90 || (a & 0xF0) == 0xA0 || (a & 0xF0) == 0xB0)
            return CHIP_S3;
    }
    return CHIP_NONE;
}

/* Fenster-Karten (VBE 1.2): Bildspeicher nur ueber A0000h, 64 KB. hwbank
   sichert SCRATCH/SCRATCH2 (rm_call und die Erkennung benutzen SCRATCH). */
static void hwbank(unsigned b)
{
    unsigned short w[8];
    unsigned n;
    unsigned char gi;

    if (!vp_gmul || b == vesa_cb)
        return;
    if (svga_chip == CHIP_UNK) {
        win_save(w);
        svga_chip = chip_probe();
        win_restore(w);
    }
    n = b * vp_gmul;                        /* Granularitaets-Schritte   */
    if (svga_chip == CHIP_ET4000 && vp_gmul == 1 && b < (et_w32 ? 32 : 16)) {
        outb(0x3CD, (b & 15) | ((b & 15) << 4));
        if (et_w32)
            outb(0x3CB, ((b >> 4) & 1) | (((b >> 4) & 1) << 4));
        vesa_cb = b;
        return;
    }
    if (svga_chip == CHIP_CIRRUS && !vp_split && n < 256) {
        gi = inb(0x3CE);                    /* Index des Programms lassen */
        outb(0x3CE, 0x09);
        outb(0x3CF, (unsigned char)n);
        outb(0x3CE, gi);
        vesa_cb = b;
        return;
    }
    if (svga_chip >= CHIP_S3 && vp_gmul == 1 && b < 64) {
        if (svga_chip == CHIP_S3V)
            s3_cr(0x6A, 1, b);
        else {
            s3_cr(0x35, 1, (s3_cr(0x35, 0, 0) & 0xF0) | (b & 15));
            s3_cr(0x51, 1, (s3_cr(0x51, 0, 0) & ~0x0C) | ((b >> 2) & 0x0C));
        }
        vesa_cb = b;
        return;
    }
    win_save(w);
    vesa_bank(n, vp_split);
    win_restore(w);
    vesa_cb = b;
}

/* Basis (fuer Deskriptoren) des 64-KB-Abschnitts b; Fenster: umstellen */
static unsigned long vesa_at(unsigned b)
{
    if (vp_gmul) {
        hwbank(b);
        return vesa_lin;
    }
    return vesa_lin + ((unsigned long)b << 16);
}
int vp_xm = 639, vp_ym = 479;
int __far vesa_bios(unsigned mode);     /* vesa.c                        */

static unsigned vesa_banks(int s)
{
    return (ses[s].vpg + 15) >> 4;
}

static unsigned vesa_limit(int s)       /* Grenze der gewaehlten Bank   */
{
    unsigned r = ses[s].vpg - (ses[s].gfx_plane << 4);
    return r >= 16 ? 0xFFFF : (r << 12) - 1;
}

static unsigned long save_part(int s, int part)
{
    unsigned long b = PG_LIN(ses[s].gfx_save);
    if (ses[s].gfx == VESAGFX)
        return part == 4 ? b + PG_LIN(VIMGPG(s)) :
               VNOSAVE(s) ? b : b + ((unsigned long)ses[s].gfx_plane << 16);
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

/* VESA vorn: ganzen Bildspeicher der Sitzung s loeschen, Bild dabei aus
   (SR01 Bit 5 und DAC-Tabelle schwarz - die Matrox nimmt die Tabelle
   auch bei High/True Color, als Gamma; 86Box beachtet SR01 bei ihr
   nicht). g != 0: Tabelle dort sichern und danach zurueck, sonst bleibt
   sie schwarz (die Karte geht gleich auf Text). Anlass (vom Nutzer
   gemeldet): beim Start der GUI stand das Bild der letzten GUI, bis sie
   neu gezeichnet hatte - schon waehrend das Video-BIOS den Modus
   einstellt (86Box: ~1 s), darum loescht vio_setgfx beim Beenden */
static void vesa_wipe(int s, unsigned char __far *g)
{
    unsigned b, n = vesa_banks(s), rest, sr1;
    if (g)
        dac_io(0, 0, 256, g);
    outb(0x3C8, 0);
    for (b = 0; b < 768; b++)
        outb(0x3C9, 0);
    outb(0x3C4, 1);
    sr1 = inb(0x3C5);
    seqr(1, sr1 | 0x20);
    for (b = 0; b < n; b++) {
        rest = b + 1 < n ? 16 : ses[s].vpg - (b << 4);  /* Seiten       */
        set_desc(SCRATCH2 >> 3, vesa_at(b), 0xFFFF, ACC_KDATA);
        zero_seg(SCRATCH2, rest << 11);
    }
    seqr(1, sr1 & ~0x20);
    if (g)
        dac_io(1, 0, 256, g);
}

/* VESA: Bild zwischen Bildspeicher und Puffer, Bank fuer Bank */
static void vesa_copy(int s, int out)
{
    unsigned b, n = vesa_banks(s), rest;
    unsigned long base = PG_LIN(ses[s].gfx_save);
    if (VNOSAVE(s)) {                   /* ohne Sicherung: Bild verloren */
        if (out)
            return;
        if (ses[s].gfx_lost == 2) {     /* frisch: Bildspeicher loeschen */
            scratch_map(save_part(s, 4), 4095);
            vesa_wipe(s, MK_FP(SCRATCH, VP_GAMMA));
        }
        ses[s].gfx_lost = 1;
        return;
    }
    for (b = 0; b < n; b++) {
        rest = b + 1 < n ? 16 : ses[s].vpg - (b << 4);  /* Seiten       */
        set_desc(SCRATCH2 >> 3, vesa_at(b), 0xFFFF, ACC_KDATA);
        scratch_map(base + ((unsigned long)b << 16), 0xFFFF);
        if (out)
            far_copy(SCRATCH, 0, SCRATCH2, 0, (rest > 8 ? 8 : rest) << 12);
        else
            far_copy(SCRATCH2, 0, SCRATCH, 0, (rest > 8 ? 8 : rest) << 12);
        if (rest > 8) {
            if (out)
                far_copy(SCRATCH, 0x8000, SCRATCH2, 0x8000, (rest - 8) << 12);
            else
                far_copy(SCRATCH2, 0x8000, SCRATCH, 0x8000, (rest - 8) << 12);
        }
    }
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

/* Selektor des Programms: vorn Bildspeicher, sonst Puffer (12h: Ebene) */
static void gfx_alias(int s)
{
    if (!ses[s].gfx_sel)
        return;
    if (ses[s].gfx == VESAGFX && s == fg && hw_gfx == VESAGFX)
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, vesa_at(ses[s].gfx_plane), vesa_limit(s));
    else if (ses[s].gfx == VESAGFX)         /* ohne Sicherung: eine Bank */
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, save_part(s, 0),
                VNOSAVE(s) ? 0xFFFF : vesa_limit(s));
    else if (s == fg && hw_gfx == ses[s].gfx)
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, 0xA0000UL,
                PLANAR(ses[s].gfx) && !ses[s].gfx_dir ? PLANE12 - 1 : 0xFFFF);
    else
        ldt_set(ses[s].gfx_task, ses[s].gfx_sel, save_part(s, ses[s].gfx_plane),
                PLANAR(ses[s].gfx) ? PLANE12 - 1 : 0xFFFF);
}

/* 6.9: Register der Grafikkarte in Ring 3 (DH_GFXMAP, Grafik-DDI DDI_MAP).
   Der Treiber gibt seinen Selektor von DH_PHYSMAP, das Programm bekommt
   einen Eintrag seiner LDT auf dieselben Seiten. Sobald die Karte umge-
   stellt wird oder die Sitzung nach hinten geht, liegt er auf dem Bank-
   Puffer der Sitzung (gmap_park) und bleibt dort, bis der Treiber ihn neu
   einrichtet: wer mitten in einer Registerfolge unterbrochen wurde, schreibt
   ihren Rest ins Leere statt auf eine umgestellte Karte. Das Programm merkt
   es an der Grenze (FFFFh, LSL) */
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit);
extern unsigned char k_alias;
extern int current;
static struct {
    unsigned sel;                           /* 0 = frei                  */
    signed char s;                          /* Sitzung                   */
} gmap[2];

static void gmap_park(void)
{
    int i, s;
    for (i = 0; i < 2; i++)
        if (gmap[i].sel) {
            s = gmap[i].s;
            ldt_set(ses[s].gfx_task, gmap[i].sel, save_part(s, 0), 0xFFFF);
        }
}
static void gmap_drop(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (gmap[i].sel)
            ldt_drop(ses[gmap[i].s].gfx_task, gmap[i].sel);
        gmap[i].sel = 0;
    }
}
unsigned __far gfx_map(unsigned ksel, unsigned slot)
{
    unsigned short w[8];
    int s = current < 0 ? -1 : task[current].session;
    struct desc __far *d = &gdt[ksel >> 3];
    unsigned long b;
    if (!ksel) {
        gmap_drop();
        return 0;
    }
    if (slot > 1 || !gfx_isfg(s) || !VNOSAVE(s) || ses[s].gfx_task != current)
        return 0;
    b = (d->base_lo | ((unsigned long)d->base_hi << 16) |
         ((unsigned long)(d->rsv & 0xFF00) << 16)) - (k_alias ? KALIAS : 0);
    if (gmap[slot].sel && gmap[slot].s != s)    /* gehoert einem anderen */
        return 0;
    if (!gmap[slot].sel) {
        win_save(w);
        pg_mmio_user(b, (unsigned)(((b & 0xFFF) + d->limit + 0x1000UL) >> 12));
        win_restore(w);
        gmap[slot].sel = kf_seg_alias(current, b, d->limit);
        if (gmap[slot].sel == FAPI_ERROR)
            gmap[slot].sel = 0;
        gmap[slot].s = (signed char)s;
    } else
        ldt_set(current, gmap[slot].sel, b, d->limit);
    return gmap[slot].sel;
}

/* 6.6: Direktzeichnen (VIOPL_DIRECT, fapi_abi.h). Vorn gehoeren dem Task
   die Register 3C4h/3C5h und 3CEh/3CFh (I/O-Bitmap seines TSS) und der
   ganze Bildspeicher; hinten loest der erste Portzugriff #GP aus, und
   dpmi_trap laesst ihn warten (vio_gdir_bg). Gesichert wird beim Wechsel
   wie bisher nur das Bild. */
static void gdir_ports(int s, int on)
{
    static const unsigned pp[4] = { 0x3C4, 0x3C5, 0x3CE, 0x3CF };
    struct tss386 __far *ts;
    unsigned i;
    if (ses[s].gfx_task < 0)
        return;
    ts = TSS(ses[s].gfx_task);
    for (i = 0; i < 4; i++)
        if (on)
            ts->iob[pp[i] >> 3] &= (unsigned char)~(1 << (pp[i] & 7));
        else
            ts->iob[pp[i] >> 3] |= (unsigned char)(1 << (pp[i] & 7));
}

/* Merker des Programms (struct fapi_gdir) ueber SCRATCH2 - der Kernel
   laeuft dabei meist im Zusammenhang eines anderen Tasks, also ueber den
   Deskriptor in dessen LDT. Seine Daten liegen im Programmbereich (linear
   1-2 GB), SCRATCH2 nimmt physische Adressen. 0 = gerade nicht erreichbar
   (ausgelagert) */
static struct fapi_gdir __far *gdir_lk(int s)
{
    struct desc __far *d;
    unsigned long b;
    int t = ses[s].gfx_task;
    if (!ses[s].gfx_dir || t < 0 || !ses[s].gfx_lsel)
        return 0;
    d = LDT(t, ses[s].gfx_lsel >> 3);
    if (!(d->access & 0x80) || d->limit < ses[s].gfx_loff + 3u)
        return 0;
    b = d->base_lo | ((unsigned long)d->base_hi << 16) |
        ((unsigned long)(d->rsv & 0xFF00) << 16);
    if (sa_is(d)) {
        if ((ses[s].gfx_loff + (unsigned)b & 0xFFF) > 0xFFC ||
            (b = sa_phys(b + ses[s].gfx_loff)) == 0)
            return 0;                       /* ueber eine Seitengrenze bzw. */
    } else                                  /* Seite nicht da               */
        b += ses[s].gfx_loff - (k_alias ? KALIAS : 0);
    scratch2_map(b, 3);
    return MK_FP(SCRATCH2, 0);
}

/* dpmi_trap (Ring-3-#GP eines FAPI-Programms): Task t zeichnet direkt
   und seine Sitzung ist hinten? -> Sitzung (Bild gilt dann nicht mehr),
   sonst -1 */
int __far vio_gdir_bg(int t)
{
    int s;
    for (s = 0; s < NSES; s++)
        if (ses[s].used && ses[s].gfx_dir && ses[s].gfx_task == t) {
            if (s == fg && hw_gfx == ses[s].gfx) {
                if (ses[s].gfx_lost == 2) {     /* gfx_in kam nicht an den  */
                    ses[s].gfx_lost = 3;        /* Merker: gleich noch      */
                    return s;                   /* einmal, mit Interrupts   */
                }
                if (ses[s].gfx_lost == 3) {     /* (Seitenfehler erlaubt)   */
                    struct fapi_gdir __far *g = MK_FP(ses[s].gfx_lsel, ses[s].gfx_loff);
                    g->gen++;
                    g->lost = 1;
                    ses[s].gfx_lost = 0;
                    gdir_ports(s, 1);
                }
                return -1;
            }
            ses[s].gfx_lost = 1;
            return s;
        }
    return -1;
}

/* Karte auf Text zurueck: Register, Palette, Zeichensatz (hw_lines = 0
   zwingt set_hw_lines zum Neuprogrammieren - 13h belegt auch Ebene 2) */
static void hw_text(void)
{
    gp_drawn = 0;
    if (!vga_ok) {                      /* EGA/CGA (Box-Grafik ueber ein
                                           Grafikmodul): die VGA-Tabelle hat
                                           400 Zeilen - Modus 3 ueber das BIOS */
        vesa_bios(3);
        hw_lines = 25;                  /* (ohne VGA nur 25 Zeilen;
                                           set_hw_lines tut dort nichts) */
        hw_gfx = 0;
        return;
    }
    vga_regs(vga_mode03);
    if (text_dac_ok)
        dac_io(1, 0, 64, (unsigned char __far *)text_dac);
    hw_lines = 0;
    hw_gfx = 0;
}


/* ---- Rohmodus (DOS-Boxen mit Grafik, virtuelle VGA Stufe 1) --------------
   Die Box stellt den Modus mit dem echten Video-BIOS ein und schreibt
   direkt in Bildspeicher und Register (Ports 3B0h-3DFh frei, A0000-BFFFF
   physisch). Beim Wechsel nach hinten sichert der Kernel alles: Misc,
   Sequenzer, CRTC, Grafik, Attribut (gleiche Folge wie die Tabellen,
   61 Byte), DAC und die vier Ebenen zu je 64 KB; die Box steht solange
   (v86.c friert sie ein). gfx_plane = 1: frisch, die Karte hat noch nichts
   von der Box. */
static unsigned char raw_t[61];

static void raw_regs_in(void)
{
    unsigned i;
    raw_t[0] = (unsigned char)inb(0x3CC);
    for (i = 0; i < 5; i++) {
        outb(0x3C4, i);
        raw_t[1 + i] = (unsigned char)inb(0x3C5);
    }
    for (i = 0; i < 25; i++)
        raw_t[6 + i] = (unsigned char)crtc_in(i);
    for (i = 0; i < 9; i++) {
        outb(0x3CE, i);
        raw_t[31 + i] = (unsigned char)inb(0x3CF);
    }
    for (i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(0x3C0, i);
        raw_t[40 + i] = (unsigned char)inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x3C0, 0x20);
}

/* Ebenen einzeln ansprechbar: A0000 64 KB, ohne Ketten, Schreibmodus 0 */
static void raw_flat(void)
{
    seqr(0x04, 0x06);
    gcr(0x01, 0x00);
    gcr(0x03, 0x00);
    gcr(0x05, 0x00);
    gcr(0x06, 0x05);
    gcr(0x08, 0xFF);
}

static void raw_copy(int s, int out)
{
    unsigned long b = PG_LIN(ses[s].gfx_save);
    unsigned p;
    raw_flat();
    scratch2_map(0xA0000UL, 0xFFFF);
    for (p = 0; p < 4; p++, b += 0x10000UL) {
        scratch_map(b, 0xFFFF);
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

/* Schatten fuer den Hintergrund (v86.c laesst die Box darauf weiterlaufen):
   nur, wenn der BIOS-Modus es erlaubt (13h, CGA 4-6) und die Register
   einfach sind - Chain-4 bzw. B8000, Schreibmodus 0 ohne Set/Reset,
   Drehen, Verknuepfung, Bitmaske FFh, Lesemodus 0. Dann ist das Bild,
   wie die CPU es sieht, ein Stueck linearer Speicher. */
static unsigned raw_kind(unsigned allow)
{
    if ((allow == 1 || allow == 2) && !(raw_t[5] & 0x08) && (raw_t[5] & 0x04) &&
        !(raw_t[36] & 0x10) && ((raw_t[37] >> 2) & 3) <= 1)
        return 2;                           /* planar (12h, EGA, Mode X): */
                                            /* v86.c blendet die Ebene der
                                               Map Mask aus dem Puffer ein */
    if (raw_t[32] || raw_t[34] || (raw_t[36] & 0x0B) || raw_t[39] != 0xFF)
        return 0;
    if (allow == 1 && (raw_t[5] & 0x08) && ((raw_t[37] >> 2) & 3) <= 1)
        return 1;
    if (allow == 3 && ((raw_t[37] >> 2) & 3) == 3 && !(raw_t[35] & 2))
        return 3;
    return 0;
}

/* Sicht der CPU zwischen Bildspeicher und Schatten kopieren */
static void raw_lin(int s, unsigned kind, int out)
{
    unsigned n = kind == 1 ? 0x8000 : 0x4000;   /* zwei Haelften (2*n */
    if (!vga_ok && vid_class == 1) {            /* CGA: nur 16 KB, bei BC000 */
        scratch_map(PG_LIN(ses[s].gfx_save) + RAW_LIN, 0xFFFF);   /* gespiegelt - */
        scratch2_map(0xB8000UL, 0x3FFF);        /* sonst ueberschriebe die  */
        if (out)                                /* zweite Haelfte die erste */
            far_copy(SCRATCH, 0, SCRATCH2, 0, 0x4000);
        else
            far_copy(SCRATCH2, 0, SCRATCH, 0, 0x4000);
        return;
    }
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_LIN, 0xFFFF);   /* waere 0) */
    scratch2_map(kind == 1 ? 0xA0000UL : 0xB8000UL, 0xFFFF);
    if (out) {
        far_copy(SCRATCH, 0, SCRATCH2, 0, n);
        far_copy(SCRATCH, n, SCRATCH2, n, n);
    } else {
        far_copy(SCRATCH2, 0, SCRATCH, 0, n);
        far_copy(SCRATCH2, n, SCRATCH, n, n);
    }
}

/* SVGA-Modus einer Box (VESA, 4F02h): Bildspeicher des Modus zwischen
   Karte und eigenen Seiten kopieren - linear ueber pg_lfb, sonst Fenster
   fuer Fenster ueber das BIOS (4F05h). out = 1: sichern */
static void raw_svimg(struct vbox *vb, unsigned long save, int out)
{
    unsigned long off, lin = 0, n;
    unsigned b = 0, half;
    if (vb->phys && (lin = pg_lfb(vb->phys, (unsigned)PAGES(vb->bytes))) == 0)
        return;
    for (off = 0; off < vb->bytes; off += 0x10000UL, b++) {
        n = vb->bytes - off > 0x10000UL ? 0x10000UL : vb->bytes - off;
        if (lin)
            set_desc(SCRATCH2 >> 3, lin + off, 0xFFFF, ACC_KDATA);
        else {
            vesa_bank(b * vb->gmul, vb->split);
            scratch2_map(0xA0000UL, 0xFFFF);
        }
        scratch_map(save + off, 0xFFFF);
        half = n > 0x8000UL ? 0x8000 : (unsigned)n;
        if (out)
            far_copy(SCRATCH, 0, SCRATCH2, 0, half);
        else
            far_copy(SCRATCH2, 0, SCRATCH, 0, half);
        if (n > 0x8000UL) {
            if (out)
                far_copy(SCRATCH, 0x8000, SCRATCH2, 0x8000, (unsigned)(n - 0x8000UL));
            else
                far_copy(SCRATCH2, 0x8000, SCRATCH, 0x8000, (unsigned)(n - 0x8000UL));
        }
    }
}

/* VESA-Modus der Box sichern (vor allem anderen in raw_out): Zustand per
   4F04h, Bildspeicher in eigene Seiten. -> 1 gesichert */
static int raw_svout(int s)
{
    unsigned long base = PG_LIN(ses[s].gfx_save);
    unsigned char __far *q;
    unsigned vm;
    pg_t pg;
    unsigned np, n, ba, bb, nost;
    struct vbox vb;
    scratch_map(base + RAW_REGS, 0xFFF);
    q = MK_FP(SCRATCH, 0);
    vm = *(unsigned __far *)(q + RAW_VMODE);
    q[RAW_SVOK] = 0;
    if (!vm)
        return 0;
    vesa_hw = 1;                            /* Text danach erst per BIOS 03h,
                                               auch wenn das Sichern scheitert
                                               (sonst bleiben die SVGA-
                                               Register der Karte stehen) */
    q[RAW_KIND] = 0;                        /* hinten erst mit Sicherung */
    if (vesa_boxinfo(vm, &vb) || vb.bytes > 0x400000UL)
        return 0;
    np = (unsigned)PAGES(vb.bytes);
    scratch_map(base + RAW_REGS, 0xFFF);
    pg = *(pg_t __far *)(q + RAW_SVPG);
    n = *(unsigned __far *)(q + RAW_SVN);
    if (pg && n != np) {                    /* andere Groesse: neu        */
        mem_free(pg, n);
        pg = 0;
    }
    if (!pg && (pg = mem_alloc_hi(np)) == 0) {
        *(pg_t __far *)(q + RAW_SVPG) = 0;
        return 0;
    }
    *(pg_t __far *)(q + RAW_SVPG) = pg;
    *(unsigned __far *)(q + RAW_SVN) = np;
    nost = !vesa_state(1, base + RAW_REGS + RAW_STATE);
    scratch_map(base + RAW_REGS, 0xFFF);    /* ohne 4F04h (VBE 1.2, z. B.  */
    q[RAW_SVNOST] = (unsigned char)nost;    /* Tseng): Modus stellt das    */
    if (nost)                               /* BIOS, dazu nur die Palette  */
        dac_io(0, 0, 256, q + 64);
    ba = vb.phys ? 0 : vesa_getbank(0);     /* Fenster der Box: hinten  */
    bb = vb.phys ? 0 : vb.split ? vesa_getbank(1) : ba;     /* weiter so */
    raw_svimg(&vb, PG_LIN(pg), 1);
    scratch_map(base + RAW_REGS, 0xFFF);
    *(unsigned long __far *)(q + RAW_SVPHYS) = vb.phys;
    *(unsigned long __far *)(q + RAW_SVBYTES) = vb.bytes;
    *(unsigned __far *)(q + RAW_SVGMUL) = vb.gmul;
    q[RAW_SVSPLIT] = vb.split;
    *(unsigned __far *)(q + RAW_SVBANK) = ba;
    *(unsigned __far *)(q + RAW_SVBANK + 2) = bb;
    q[RAW_SVOK] = 1;
    q[RAW_KIND] = 4;                        /* hinten: Bild in den Seiten */
    vesa_hw = 1;                            /* Text danach erst per BIOS 03h */
    return 1;
}

/* zurueck: Modus per BIOS (Bild nicht loeschen), Bild, dann der Zustand
   (setzt auch die Bank der Box wieder) -> 1 = erledigt */
static int raw_svin(int s)
{
    unsigned long base = PG_LIN(ses[s].gfx_save);
    unsigned char __far *q;
    unsigned vm;
    pg_t pg;
    unsigned ba, bb;
    struct vbox vb;
    scratch_map(base + RAW_REGS, 0xFFF);
    q = MK_FP(SCRATCH, 0);
    if (!q[RAW_SVOK])
        return 0;
    vm = *(unsigned __far *)(q + RAW_VMODE);
    pg = *(pg_t __far *)(q + RAW_SVPG);
    ba = *(unsigned __far *)(q + RAW_SVBANK);   /* hinten evtl. umgestellt */
    bb = *(unsigned __far *)(q + RAW_SVBANK + 2);
    if (vesa_boxinfo(vm, &vb) || vesa_bios((vm & 0x7FFF) | 0x8000))
        return 0;
    raw_svimg(&vb, PG_LIN(pg), 0);
    scratch_map(base + RAW_REGS, 0xFFF);
    if (q[RAW_SVNOST])                      /* ohne 4F04h: nur die Palette */
        dac_io(1, 0, 256, q + 64);
    else
        vesa_state(2, base + RAW_REGS + RAW_STATE);
    if (!vb.phys) {                         /* Fenster, wie die Box es  */
        vesa_bank(ba, 0);                   /* zuletzt gestellt hat     */
        if (vb.split)
            vesa_setwin(1, bb);
    }
    vesa_hw = 1;
    return 1;
}

/* Sicherung des SVGA-Bildes freigeben (Box verlaesst die Grafik) */
static void raw_svfree(int s)
{
    unsigned char __far *q;
    pg_t pg;
    if (!ses[s].gfx_save)
        return;
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 0xFFF);
    q = MK_FP(SCRATCH, 0);
    if (*(unsigned __far *)(q + RAW_VMODE))
        vesa_hw = 1;                        /* SVGA-Modus: Text per BIOS 03h */
    pg = *(pg_t __far *)(q + RAW_SVPG);
    if (pg)
        mem_free(pg, *(unsigned __far *)(q + RAW_SVN));
    *(pg_t __far *)(q + RAW_SVPG) = 0;
}

/* Kopf des Rohgrafik-Puffers leeren (Merker der Box) */
static void raw_init(int s)
{
    unsigned short w[8];
    if (!ses[s].gfx_save)                   /* Puffer erst beim Wegschalten: */
        return;                             /* sonst Nullen nach 40000h     */
    win_save(w);
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 1023);
    *(unsigned char __far *)MK_FP(SCRATCH, RAW_KIND) = 0;
    *(unsigned char __far *)MK_FP(SCRATCH, RAW_ALLOW) = 0;
    *(unsigned __far *)MK_FP(SCRATCH, RAW_VMODE) = 0;
    *(pg_t __far *)MK_FP(SCRATCH, RAW_SVPG) = 0;
    *(unsigned char __far *)MK_FP(SCRATCH, RAW_SVOK) = 0;
    win_restore(w);
}

/* fuer v86.c: BIOS-Modus der Box (fuer das Zurueckholen ohne Puffer) */
void __far vio_raw_mode(int s, unsigned m)
{
    if (s >= 0 && ses[s].gfx == RAWGFX)
        ses[s].vmode = m;
}

/* Grafikklasse der Karte: 3 VGA, 2 EGA (BDA 0487h: EGA da und aktiv),
   1 CGA, 0 MDA (Ausstattungswort Bits 4-5) */
unsigned __far vid_hwclass(void)
{
    unsigned short w[8];
    unsigned char e, q;
    if (vga_ok)
        return 3;
    win_save(w);
    scratch_map(0x400UL, 0xFF);
    e = *(unsigned char __far *)MK_FP(SCRATCH, 0x87);
    q = *(unsigned char __far *)MK_FP(SCRATCH, 0x10);
    win_restore(w);
    if (e && !(e & 0x08))
        return 2;
    return (q & 0x30) == 0x30 ? 0 : 1;
}

/* EGA/CGA: Register schreibt das Grafikmodul mit (die Karte kann man nicht
   lesen); Bild: EGA vier Ebenen wie die VGA, CGA 16 KB bei B8000 */
static void raw_out_mod(int s)
{
    unsigned i, k;
    unsigned char __far *q;
    for (i = 0; i < 61; i++)
        vid_regs[i] = 0;
    vdd_event(ses[s].gfx_task, VDD_EV_VSAVE, 0);
    for (i = 0; i < 61; i++)
        raw_t[i] = vid_regs[i];
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 1023);
    q = MK_FP(SCRATCH, 0);
    for (i = 0; i < 61; i++)
        q[i] = raw_t[i];
    k = raw_kind(q[RAW_ALLOW]);
    q[RAW_KIND] = (unsigned char)k;
    for (i = 0; i < 8; i++)
        q[RAW_ST + i] = 0;
    if (k & 1)
        raw_lin(s, k, 1);
    if (vid_class == 2)
        raw_copy(s, 1);
    else if (!(k & 1))
        raw_lin(s, 3, 1);
}

static void raw_in_mod(int s)
{
    unsigned k;
    unsigned char __far *q;
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 1023);
    q = MK_FP(SCRATCH, 0);
    k = q[RAW_KIND];
    raw_t[3] = q[3];
    if (vid_class == 2)
        raw_copy(s, 0);
    vdd_event(ses[s].gfx_task, VDD_EV_VREST, 0);
    if (k & 1) {                            /* was die Box hinten schrieb */
        if (vid_class == 2)
            seqr(0x02, k == 1 ? 0x0F : 0x03);
        raw_lin(s, k, 0);
        if (vid_class == 2)
            seqr(0x02, raw_t[3]);
    } else if (vid_class == 1)
        raw_lin(s, 3, 0);
}

static void raw_out(int s)
{
    unsigned i, k;
    unsigned char __far *q;
    unsigned char sq, gc, cr;
    if (!vga_ok) {
        raw_out_mod(s);
        return;
    }
    sq = (unsigned char)inb(0x3C4);         /* Indizes des Programms: manche */
    gc = (unsigned char)inb(0x3CE);         /* setzen sie einmal und danach  */
    cr = (unsigned char)inb(0x3D4);         /* nur noch die Daten (Mode X)   */
    if (raw_svout(s))                       /* VESA-Modus: Zustand + Bild */
        return;
    raw_regs_in();
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 1023);
    q = MK_FP(SCRATCH, 0);
    for (i = 0; i < 61; i++)
        q[i] = raw_t[i];
    dac_io(0, 0, 256, q + 64);
    k = raw_kind(q[RAW_ALLOW]);
    q[RAW_KIND] = (unsigned char)k;
    for (i = 2; i < 8; i++)
        q[RAW_ST + i] = 0;
    q[RAW_ST] = sq;
    q[RAW_ST + 1] = gc;
    q[RAW_CRTC] = cr;
    if (k & 1)
        raw_lin(s, k, 1);                   /* vor raw_flat (Register!)  */
    raw_copy(s, 1);
}

static void raw_in(int s)
{
    unsigned i, k;
    unsigned char __far *q;
    unsigned char sq, gc, cr;
    if (!vga_ok) {
        raw_in_mod(s);
        return;
    }
    if (raw_svin(s))
        return;
    raw_copy(s, 0);
    scratch_map(PG_LIN(ses[s].gfx_save) + RAW_REGS, 1023);
    q = MK_FP(SCRATCH, 0);
    for (i = 0; i < 61; i++)
        raw_t[i] = q[i];
    k = q[RAW_KIND];
    sq = q[RAW_ST];
    gc = q[RAW_ST + 1];
    cr = q[RAW_CRTC];
    dac_io(1, 0, 256, q + 64);
    vga_regs(raw_t);
    if (k & 1) {                            /* was die Box hinten schrieb
                                               (planar: steht schon in den
                                               Ebenen, raw_copy) */
        seqr(0x02, k == 1 ? 0x0F : 0x03);
        raw_lin(s, k, 0);
        seqr(0x02, raw_t[3]);
    }
    outb(0x3C4, sq);
    outb(0x3CE, gc);
    outb(0x3D4, cr);
}

/* fuer v86.c: Puffer einer Sitzung im Rohmodus (0 = keiner) */
unsigned long __far vio_raw_buf(int s)
{
    if (s < 0 || ses[s].gfx != RAWGFX || !ses[s].gfx_save)
        return 0;
    return PG_LIN(ses[s].gfx_save);
}

/* vesa.c (Matrox-Speicher): steht vorn Text auf der Karte? */
int __far gfx_textfg(void)
{
    return (fg < 0 || !ses[fg].gfx) && !vesa_hw;
}

/* vesa.c: ist eine Sitzung in einem VESA-Modus? */
int __far gfx_vesaused(void)
{
    int i;
    for (i = 0; i < NSES; i++)
        if (ses[i].used && ses[i].gfx == VESAGFX)
            return 1;
    return 0;
}

/* vesa.c: nach einem Moduswechsel per BIOS den Text neu einstellen */
void __far gfx_textback(void)
{
    hw_gfx = 0xFF;
    redraw();
}

/* Grafiksitzung kommt nach vorn: Karte umstellen, Bild und Palette aus
   dem Puffer, Selektor auf den Bildspeicher. -> 1 = Grafik vorn */
int __far gfx_in(void)
{
    unsigned short w[8];
    gmap_park();
    if (vesa_hw) {
        hwbank(0);                          /* CR6A der S3 kennt das BIOS nicht immer */
        gfx_note(-1, 3, 0, 0, 0, 0);        /* Grafiktreiber: Zeiger aus, */
    }                                       /* linearer Bildspeicher auch */
    if (vesa_hw && (fg < 0 || ses[fg].gfx != VESAGFX)) {
        vesa_bank(0, 1);                    /* Fenster auf 0: Modus 03h setzt
                                               das Segmentregister nicht immer
                                               zurueck (ET4000 3CDh) - sonst
                                               landet der Text in einer Bank */
        vesa_cb = 0;
        vesa_bios(3);                       /* SVGA-Register ueber das BIOS */
        vesa_hw = 0;                        /* zuruecksetzen            */
        hw_gfx = 0xFF;
    }
    if (fg < 0 || !ses[fg].gfx) {
        if (hw_gfx)
            hw_text();                      /* Textsitzung vorn         */
        return 0;
    }
    win_save(w);
    if (!text_dac_ok && vga_ok) {           /* Textpalette einmal merken */
        dac_io(0, 0, 64, (unsigned char __far *)text_dac);
        text_dac_ok = 1;
    }
    if (ses[fg].gfx == VESAGFX) {           /* VESA: BIOS, dann Bild     */
        scratch_map(save_part(fg, 4), 4095);
        vp_w = *(unsigned __far *)MK_FP(SCRATCH, VP_INFO);
        vp_h = *(unsigned __far *)MK_FP(SCRATCH, VP_INFO + 2);
        vp_pitch = *(unsigned __far *)MK_FP(SCRATCH, VP_INFO + 4);
        vp_bpp = *(unsigned __far *)MK_FP(SCRATCH, VP_INFO + 6);
        vp_gmul = *(unsigned __far *)MK_FP(SCRATCH, VP_INFO + 8);
        vp_split = (vp_gmul & VB_SPLIT) != 0;
        vp_gmul &= ~VB_SPLIT;               /* VB_DRV: Modus wie ein Fens- */
        if (vesa_bios(vp_gmul ? ses[fg].vmode : ses[fg].vmode | 0x4000)) {
            win_restore(w);
            return 0;
        }
        vesa_hw = 1;                        /* ter, linear macht ihn der  */
        vesa_cb = 0;                        /* Treiber (Bit 14); sonst    */
        gfx_note(fg, ses[fg].vmode |        /* steht das Fenster auf 0    */
                 (vp_gmul & VB_DRV ? 0x4000 : 0), vp_w, vp_h, vp_pitch, vp_bpp);
        vp_gmul &= ~VB_DRV;
        vesa_lin = vp_gmul ? 0xA0000UL : pg_lfb(vesa_phys, ses[fg].vpg);
        hw_gfx = VESAGFX;
        gp_drawn = 0;
        vesa_copy(fg, 0);
        hwbank(ses[fg].gfx_plane);
        map_save(fg, 4);
        if (vp_bpp <= 8)                    /* direkte Farbe: die Matrox- */
            dac_io(1, 0, 256, MK_FP(SCRATCH, 0));   /* DAC nimmt die     */
        vp_xm = vp_w - 1;                   /* Tabelle als Gamma; das    */
                                            /* BIOS hat sie gesetzt      */
        vp_ym = vp_h - 1;
        win_restore(w);
        gfx_alias(fg);
        return 1;
    }
    if (ses[fg].gfx == RAWGFX) {            /* DOS-Box: alles zurueck    */
        if (!ses[fg].gfx_plane)
            raw_in(fg);
        else if (ses[fg].gfx_plane == 2 && ses[fg].vmode) {
            vesa_bios(ses[fg].vmode);       /* ohne Puffer: nur der Modus */
            ses[fg].gfx_plane = 1;
        }
        hw_gfx = RAWGFX;
        gp_drawn = 0;
        win_restore(w);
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
    if (ses[fg].gfx_dir) {                  /* Direktzeichnen: Ports frei, */
        struct fapi_gdir __far *g;          /* Zurueckholen zaehlen        */
        if ((g = gdir_lk(fg)) != 0) {
            g->gen++;
            if (ses[fg].gfx_lost)
                g->lost = 1;
            ses[fg].gfx_lost = 0;
            gdir_ports(fg, 1);
        } else                              /* Merker ausgelagert: Ports    */
            ses[fg].gfx_lost = 2;           /* zu lassen, der erste Zugriff */
                                            /* holt es nach (vio_gdir_bg)   */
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
    gmap_park();
    gptr_remove();                          /* Zeiger nicht mitsichern  */
    win_save(w);
    if (ses[fg].gfx_dir) {                  /* Direktzeichnen: mitten in   */
        struct fapi_gdir __far *g = gdir_lk(fg);    /* einer Operation?    */
        if (!g || g->busy)
            ses[fg].gfx_lost = 1;
        gdir_ports(fg, 0);
        gcr(0x05, 0);                       /* Lesemodus 0 fuers Sichern   */
        gcr(0x03, 0);
        gcr(0x08, 0xFF);
    }
    if (hw_gfx == RAWGFX) {
        if (!ses[fg].gfx_save &&            /* erst jetzt: Puffer holen  */
            (ses[fg].gfx_save = mem_alloc(GFX_UNITS(RAWGFX))) != 0)
            raw_init(fg);
        if (ses[fg].gfx_save) {
            raw_out(fg);
            ses[fg].gfx_plane = 0;
        } else
            ses[fg].gfx_plane = 2;          /* kein Platz: Bild verloren, */
    } else if (hw_gfx == VESAGFX) {         /* beim Zurueck nur der Modus */
        gfx_note(-1, 0, 0, 0, 0, 0);        /* Grafiktreiber: Zeiger aus */
        vesa_copy(fg, 1);
        map_save(fg, 4);
        dac_io(0, 0, 256, MK_FP(SCRATCH, 0));
    } else
        gfx_copy(fg, 1);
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
pg_t __far kf_mem_get(unsigned n);         /* kernel.c: mit Auslagern */

int __far vio_setgfx(int s, int t, unsigned mode)
{
    unsigned short w[8];
    if (s < 0 || !ses[s].used)
        return -1;
    if (mode == 0) {
        if (!ses[s].gfx)
            return 0;
        if (ses[s].gfx_dir)
            gdir_ports(s, 0);
        ses[s].gfx_dir = 0;
        if (ses[s].gfx_sel)
            ldt_drop(ses[s].gfx_task, ses[s].gfx_sel);
        ses[s].gfx_sel = 0;
        if ((gmap[0].sel && gmap[0].s == s) || (gmap[1].sel && gmap[1].s == s)) {
            gmap_drop();                    /* Einheit zu Ende bringen,  */
            if (s == fg)                    /* bevor die CPU loescht     */
                gfx_note(-1, 0, 0, 0, 0, 0);
        }
        if (s == fg && ses[s].gfx == VESAGFX && hw_gfx == VESAGFX) {
            gptr_remove();                  /* vorn: Bildspeicher leer, */
            win_save(w);                    /* damit der naechste Start */
            vesa_wipe(s, 0);                /* nicht das alte Bild zeigt */
            win_restore(w);
        }
        if (ses[s].gfx == RAWGFX)
            raw_svfree(s);
        if (ses[s].gfx_save)                /* Rohgrafik: evtl. keiner  */
            mem_free(ses[s].gfx_save, GFX_UNITS_S(s));
        ses[s].gfx = 0;
        ses[s].gfx_save = 0;
        if (s == fg)
            redraw();                       /* Karte auf Text, Bild neu */
        return 0;
    }
    if ((mode != 0x13 && !PLANAR(mode) && mode != RAWGFX) ||
        (!vga_ok && (mode != RAWGFX || !vid_class)))
        return -1;                          /* EGA/CGA: nur Box-Grafik mit
                                               Grafikmodul (VEGA/VCGA)  */
    if (ses[s].gfx && ses[s].gfx != mode)   /* anderer Modus: neu       */
        vio_setgfx(s, t, 0);
    if (!ses[s].gfx) {
        /* FAPI (mit Kernelsperre): notfalls auslagern - sonst scheiterte
           die GUI bei 4 MB neben zwei Boxen; Box (ohne Sperre): nur frei */
        ses[s].gfx_save = mode == RAWGFX ? mem_alloc(GFX_UNITS(mode)) :
                                           kf_mem_get(GFX_UNITS(mode));
        if (!ses[s].gfx_save && mode != RAWGFX)
            return -1;                      /* Rohgrafik (Box) auch ohne:
                                               Puffer erst beim Wegschalten
                                               (gfx_out) - auf 2 MB fehlen
                                               die 324 KB oft */
    }
    if (ses[s].gfx == RAWGFX) {             /* neuer Modus der Box: Bild */
        win_save(w);                        /* des alten VESA-Modus weg  */
        raw_svfree(s);
        win_restore(w);
    }
    ses[s].gfx = (unsigned char)mode;
    ses[s].gfx_plane = 0;
    ses[s].gfx_page = 0;
    if (mode == RAWGFX) {                   /* Inhalt kommt vom BIOS    */
        raw_init(s);
        ses[s].vmode = 0;
        ses[s].gfx_plane = 1;               /* frisch                   */
        ses[s].gfx_task = (signed char)t;
        if (s == fg) {
            hw_gfx = 0xFF;
            redraw();
        }
        return 0;
    }
    win_save(w);                            /* Puffer: schwarz, Palette */
    if (mode == 0x13) {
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

/* VESA-Modus mode (Bild pages Seiten, Bildspeicher physisch phys) fuer
   Sitzung s: Puffer anlegen (schwarz, Vorgabepalette); vorn stellt
   redraw -> gfx_in das BIOS um. 0 = ok, -1 Fehler (kein Speicher) */
int __far vio_setvesa(int s, int t, struct fapi_vesamode __far *o, unsigned pages,
                      unsigned long phys, unsigned gmul, int nosave)
{
    unsigned short w[8];
    unsigned __far *vi;
    unsigned b;
    if (s < 0 || !ses[s].used || !vga_ok)
        return -1;
    if (ses[s].gfx)
        vio_setgfx(s, t, 0);
    ses[s].gfx_save = mem_alloc((nosave && pages > 16 ? 16 : pages) + 1);
    if (!ses[s].gfx_save)
        return -1;
    ses[s].gfx = VESAGFX;
    ses[s].vmode = o->mode;
    ses[s].vpg = pages;
    ses[s].gfx_plane = 0;
    ses[s].gfx_page = (unsigned char)(nosave && pages > 16);
    ses[s].gfx_lost = VNOSAVE(s) ? 2 : 0;   /* 2: vorn erst loeschen     */
    if (phys)
        vesa_phys = phys;
    win_save(w);
    for (b = 0; b < vesa_banks(s) && (b == 0 || !VNOSAVE(s)); b++) {
        scratch_map(PG_LIN(ses[s].gfx_save) + ((unsigned long)b << 16), 0xFFFF);
        zero_seg(SCRATCH, b + 1 < vesa_banks(s) && !VNOSAVE(s) ? 0x8000 :
                 (VIMGPG(s) - (b << 4)) << 11);
    }
    scratch_map(save_part(s, 4), 4095);
    def_palette(MK_FP(SCRATCH, 0));
    vi = MK_FP(SCRATCH, VP_INFO);
    vi[0] = o->width;
    vi[1] = o->height;
    vi[2] = o->pitch;
    vi[3] = o->bpp;
    vi[4] = gmul;
    win_restore(w);
    ses[s].gfx_task = (signed char)t;
    if (s == fg) {
        hw_gfx = 0xFF;
        redraw();
    }
    return 0;
}

/* VioGetPhysBuf: Basis des Bildes (vorn A0000h, sonst Puffer); merkt den
   Selektor, damit der Kernel ihn beim Wechsel umbiegen kann */
unsigned long __far vio_gfx_base(int s)
{
    if (ses[s].gfx == VESAGFX && s == fg && hw_gfx == VESAGFX)
        return vesa_at(ses[s].gfx_plane);
    if (s == fg && hw_gfx == ses[s].gfx)
        return 0xA0000UL;
    return save_part(s, ses[s].gfx_plane);
}

unsigned __far vio_gfx_limit(int s)
{
    if (ses[s].gfx == VESAGFX)
        return vesa_limit(s);
    return PLANAR(ses[s].gfx) ? PLANE12 - 1 : 0xFFFF;
}

/* VioSetPlane (12h): Ebene p (0-3) zum Schreiben und Lesen; p =
   VIOPL_DIRECT: Direktzeichnen, Merker bei sel:off (Task t) */
int __far vio_setplane(int s, unsigned p, int t, unsigned sel, unsigned off)
{
    if (p == VIOPL_DIRECT) {
        if (s < 0 || !ses[s].used || ses[s].gfx != 0x12 || !ses[s].gfx_sel ||
            ses[s].gfx_task != t)
            return -1;
        ses[s].gfx_lsel = sel;
        ses[s].gfx_loff = off;
        ses[s].gfx_lost = 0;
        ses[s].gfx_dir = 1;
        gfx_alias(s);
        if (s == fg && hw_gfx == ses[s].gfx)
            gdir_ports(s, 1);
        return 0;
    }
    if (s >= 0 && ses[s].used && ses[s].gfx == VESAGFX) {   /* Bank */
        if (p >= vesa_banks(s))
            return -1;
        ses[s].gfx_plane = (unsigned char)p;
        gfx_alias(s);
        if (VNOSAVE(s)) {                   /* hinten: Fehler; vorn nach   */
            if (s != fg || hw_gfx != VESAGFX)   /* dem Zurueckholen 1 =    */
                return -1;                  /* alles neu zeichnen          */
            if (ses[s].gfx_lost) {
                ses[s].gfx_lost = 0;
                return 1;
            }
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
   Farbe der Palette. Gerufen mit gesicherten Fenstern (gcomb). */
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

/* 16 x 16 -> 32 Bit ohne Laufzeitbibliothek */
static unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax] __modify [__ax __dx];

/* VESA: Punkt fuer Punkt wie gcomb_px, Zeile fuer Zeile ueber ein
   SCRATCH2-Fenster in den linearen Bildspeicher; der Hintergrund liegt
   im Puffer der Sitzung (VP_SAVE, je Zustand 16 x 10 Punkte zu 4 Byte -
   in DGROUP ist kein Platz). Weiss/schwarz: 8 Bit Farben 15/0 der
   Palette, sonst direkte Farbe. */
static unsigned long vpx_rd(unsigned char __far *a, unsigned bb)
{
    if (bb == 1)
        return *a;
    if (bb == 2)
        return *(unsigned short __far *)a;
    if (bb == 3)
        return *(unsigned short __far *)a | ((unsigned long)a[2] << 16);
    return *(unsigned long __far *)a;
}

static void vpx_wr(unsigned char __far *a, unsigned bb, unsigned long v)
{
    if (bb == 1)
        *a = (unsigned char)v;
    else if (bb == 2)
        *(unsigned short __far *)a = (unsigned short)v;
    else if (bb == 3) {
        *(unsigned short __far *)a = (unsigned short)v;
        a[2] = (unsigned char)(v >> 16);
    } else
        *(unsigned long __far *)a = v;
}

static void gcomb_vesa(const struct gpst *o, struct gpst *n)
{
    const struct gpst *g = n ? n : o;
    unsigned bb = (vp_bpp + 7) >> 3, os = 0, ns = 0;
    unsigned long white, cur, bg, val, row, pa;
    unsigned char __far *v = MK_FP(SCRATCH2, 0);
    unsigned long __far *sv = MK_FP(SCRATCH, 0);
    int x, y, oc, nc, x0, x1, y0, y1;
    unsigned a, mb = 0xFFFF;

    if (fg < 0 || ses[fg].gfx != VESAGFX || !ses[fg].gfx_save || !vp_w)
        return;
    white = vp_bpp == 8 ? 15 : vp_bpp == 15 ? 0x7FFF : vp_bpp == 16 ? 0xFFFF : 0xFFFFFFUL;
    if (o)
        os = o == &gst[1] ? 160 : 0;        /* Langwort-Index im Puffer */
    if (n)
        ns = n == &gst[1] ? 160 : 0;
    scratch_map(save_part(fg, 4) + VP_SAVE, 1279);
    x0 = o && n ? imin(o->x, n->x) : g->x;
    y0 = o && n ? imin(o->y, n->y) : g->y;
    x1 = imin((o && n ? imax(o->x, n->x) : g->x) + 10, (int)vp_w);
    y1 = imin((o && n ? imax(o->y, n->y) : g->y) + 16, (int)vp_h);
    if (x0 >= x1)
        return;
    for (y = y0; y < y1; y++) {
        row = mul16((unsigned)y, vp_pitch) + (unsigned)x0 * bb;
        if (!vp_gmul)                       /* linear: ein Fenster je Zeile */
            set_desc(SCRATCH2 >> 3, vesa_lin + row, (unsigned)(x1 - x0) * bb - 1, ACC_KDATA);
        for (x = x0; x < x1; x++) {
            oc = gpix(o, x, y);
            nc = gpix(n, x, y);
            if (oc < 0 && nc < 0)
                continue;
            a = (unsigned)(x - x0) * bb;
            if (vp_gmul) {                  /* Fenster: Abschnitt des Punkts */
                pa = row + a;
                if ((unsigned)(pa >> 16) != mb) {
                    mb = (unsigned)(pa >> 16);
                    set_desc(SCRATCH2 >> 3, vesa_at(mb), 0xFFFF, ACC_KDATA);
                }
                a = (unsigned)pa;           /* Punkte liegen nie ueber der Grenze */
            }
            cur = vpx_rd(v + a, bb);
            bg = oc >= 0 && cur == (vp_bpp == 8 ? (oc ? o->cw : o->cb) : oc ? white : 0) ?
                 sv[os + (y - o->y) * 10 + (x - o->x)] : cur;
            if (nc >= 0) {
                sv[ns + (y - n->y) * 10 + (x - n->x)] = bg;
                val = vp_bpp == 8 ? (nc ? n->cw : n->cb) : nc ? white : 0;
            } else
                val = bg;
            if (val != cur)
                vpx_wr(v + a, bb, val);
        }
    }
    hwbank(ses[fg].gfx_plane);              /* Fenster des Programms     */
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
    if (m == VESAGFX) {
        gcomb_vesa(o, n);
        win_restore(w);
        return;
    }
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
    int show = fg >= 0 && ses[fg].gfx && hw_gfx == ses[fg].gfx && mou_nbtn &&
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

/* DH_GFXFG (6.6): Sitzung s vorn, Karte haelt ihr Grafikbild? Treiber
   mit Zeichenwerk (MGA.SYS) zeichnen nur dann - sonst landete z. B. die
   GUI im Hintergrund im Bild einer Box mit Windows im selben Modus.
   Sitzungswechsel laufen nur im Kernel, nicht im Interrupt: zwischen
   dieser Pruefung und dem Ende der Treiberanforderung wechselt nichts */
int __far gfx_isfg(int s)
{
    return s >= 0 && s == fg && ses[s].gfx && hw_gfx == ses[s].gfx;
}

/* Energieverwaltung (apm.c): vor dem Schlaf das Grafikbild der Sitzung
   vorn sichern wie beim Sitzungswechsel; nach dem Aufwachen die Karte
   ganz neu einstellen (Text: Register, Zeichensatz, Zeilen; Grafik:
   Modus und Bild aus der Sicherung) - das BIOS stellt nach APM-Suspend
   meist nur den Modus 03h her, nach Strom aus gar nichts */
void __far vio_pm(int wake)
{
    if (!wake) {
        gfx_out();
        return;
    }
    hw_gfx = 0xFF;                      /* Karte haelt nichts            */
    hw_lines = 0;
    redraw();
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
