/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.x - VESA 1.2 als Rueckfall fuer Karten ohne eigenen Chipweg
 * (liegt in KTEXT3). Fuer 640x480 mit 256 Farben (SVGA8) kennt vgagfx.c
 * ET4000 und Cirrus selbst; auf anderen Karten (Trident, OAK, Paradise,
 * Video7 ...) hilft das Video-BIOS, wenn es VBE 1.2 kann:
 *
 *  - Modus setzen (4F02h 101h) und zurueck auf Text (Modus 3) ueber einen
 *    kurzen Ausflug in den Real Mode. Der 286 kommt nur per Reset dorthin,
 *    also derselbe Weg wie die Kompatibilitaetsbox: ihr Stummel (start.asm
 *    rbs_*) in einem eigenen 8-KB-Block bei 1000h, als "Programm" nur
 *    INT 10h und INT E0h (zurueck). Was dort und in der IVT stand (die
 *    Box!), sichert der Kernel vorher und legt es danach zurueck; fuer den
 *    Aufruf gilt die IVT von vor der Box (Haken von Programmen der Box
 *    stoeren dann nicht). Nur beim Wechsel Text <-> Grafik, nie je Bank.
 *  - Bank waehlen ueber die Fensterfunktion der Karte (WinFuncPtr) direkt
 *    im Protected Mode, ueber einen Code-Deskriptor mit Basis Segment * 16.
 *    Vorher wird ihr Code gelesen (nur einfache Befehle, keine Segment-
 *    register, kein Speicher ausser ueber CS:) und die Bankumschaltung mit
 *    einem Muster in drei Baenken geprueft. Sonst kein VESA (die GUI nimmt
 *    dann 16 Farben wie bisher).
 *  - Ab einem 386 (31.12.2026): kann das BIOS nur VBE 2.0 mit einer Fenster-
 *    funktion aus 386-Befehlen (QEMU, virtuelle Maschinen), nimmt der
 *    Kernel den linearen Bildspeicher: VioSetPlane biegt dann nur den
 *    Selektor des Programms auf die naechsten 64 KB um (vgagfx.c, SV_LFB).
 */
#include "kern.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "svm.h"
#include "k2.h"                         /* KTEXT3: Hilfen ueber Thunks    */

extern unsigned short rbs_code, rbs_len, rbs_entry_off, rbs_inte0_off;
extern unsigned short gdtr[3];
extern void rb_reentry(void);
extern unsigned short irq_hcs[16], rb_drvirq;
extern unsigned char rb_svc;            /* kernel.c: Ausflug ohne blk_flush */
unsigned long __far rb_ivt_lin(void);   /* rbox.c: IVT von vor der Box    */
void __far kf_klog(unsigned sel, unsigned off, unsigned n);

/* Ergebnis der Probe ins Protokoll (DMESG) -> 0 */
static int vlog(const char *t)
{
    unsigned n = 0;
    while (t[n])
        n++;
    kf_klog(KDATA, (unsigned)t, n);
    return 0;
}

#define VBE_LIN  0x4000                 /* 4F02h: linear einblenden      */
#define VB_LIN   0x1000UL               /* Block unter 64 KB (nie vergeben) */
#define VB_SEG   0x0100
#define VB_SIZE  0x2000                 /* wie der Block der Box           */
#define VB_PROG  0x600                  /* INT 10h, INT E0h                */
#define VB_BUF   0x800                  /* ES:DI fuer 4F00h/4F01h          */
#define VB_SP    0x1600
/* Sicherung (kseg): 0 IVT, 400h Block, 2400h Ergebnis von 4F00h/4F01h */
#define SV_IVT   0
#define SV_BLK   0x400
#define SV_RES   0x2400
#define SV_BYTES 0x2600

static unsigned vb_sel;                 /* Sicherung                     */
static unsigned vb_cs;                  /* Code-Deskriptor Fensterfunktion */
static unsigned vb_wf;                  /* ... Offset darin              */
static unsigned char vb_two;            /* Fenster B liest, A schreibt   */
static unsigned char vb_mul;            /* 64 / Granularitaet (KB)       */
static unsigned char vb_busy;

#define BB(o)   (((unsigned char __far *)MK_FP(SCRATCH, 0))[VB_LIN + (o)])
#define BW(o)   (*(unsigned short __far *)MK_FP(SCRATCH, (unsigned)VB_LIN + (o)))
#define LW(o)   (*(unsigned short __far *)MK_FP(SCRATCH, (o)))
#define RES(o)  (((unsigned char __far *)MK_FP(vb_sel, SV_RES))[o])
#define RESW(o) (*(unsigned short __far *)MK_FP(vb_sel, SV_RES + (o)))

/* INT 10h im Real Mode mit AX, BX, CX (ES:DI = Puffer); -> AX */
static unsigned bios10(unsigned ax, unsigned bx, unsigned cx)
{
    unsigned short w[8];
    unsigned char __far *cod = MK_FP(KCODE2, rbs_code);
    unsigned long ivt;
    unsigned i, m = 0, f;

    if (!vb_sel || vb_busy)
        return 0xFFFF;
    vb_busy = 1;
    f = irq_off();
    win_save(w);
    scratch_map(0, 0xFFFF);
    far_copy(vb_sel, SV_IVT, SCRATCH, 0, 0x400);
    far_copy(vb_sel, SV_BLK, SCRATCH, (unsigned)VB_LIN, VB_SIZE);
    ivt = rb_ivt_lin();
    if (ivt) {                              /* Box: IVT von vor der Box  */
        scratch2_map(ivt, 0x3FF);
        far_copy(SCRATCH, 0, SCRATCH2, 0, 0x400);
    }
    for (i = 0; i < 0x80; i++)
        BB(i) = 0;
    for (i = 0; i < rbs_len; i++)
        BB(0x80 + i) = cod[i];
    BB(VB_PROG) = 0xCD;
    BB(VB_PROG + 1) = 0x10;
    BB(VB_PROG + 2) = 0xCD;
    BB(VB_PROG + 3) = 0xE0;
    for (i = 0; i < 0x100; i += 2)          /* IVT 300h-3FFh: der Stummel */
        BW(0x1B00 + i) = *(unsigned short __far *)MK_FP(SCRATCH, 0x300 + i);
    BW(0x1B00 + 0x80) = rbs_inte0_off;      /* holt sie nach dem Reset   */
    BW(0x1B00 + 0x82) = VB_SEG;             /* von dort; INT E0h zurueck */
    BW(0) = ax;
    BW(2) = bx;
    BW(4) = cx;
    BW(10) = VB_BUF;                        /* DI                        */
    BW(14) = BW(16) = VB_SEG;               /* DS, ES                    */
    BW(18) = VB_SP;
    BW(20) = BW(24) = BW(50) = VB_SEG;      /* SS, CS, Segment des Blocks */
    BW(22) = VB_PROG;
    BW(26) = 0x0202;
    BB(28) = 0xFA;                          /* nur Takt (und Kaskade):   */
    BB(29) = 0xFF;                          /* BIOS-Wartezeiten laufen   */
    BW(32) = gdtr[0];
    BW(34) = gdtr[1];
    BW(36) = gdtr[2];
    BW(38) = (unsigned)rb_reentry;
    BW(40) = KCODE;
    BB(74) = 1;                             /* Bild nicht anfassen       */
    LW(0x467) = rbs_entry_off;              /* Einsprung nach dem Reset  */
    LW(0x469) = VB_SEG;
    for (i = 3; i < 16; i++)                /* IRQs der Treiber danach   */
        if (irq_hcs[i])                     /* nachholen (wie die Box)   */
            m |= 1u << i;
    rb_drvirq = m;
    outb(0x70, 0x8F);                       /* Shutdown-Code 0Ah         */
    outb(0x71, 0x0A);
    rb_svc = 1;
    kf_rb_hw(VB_LIN);                       /* kommt mit IF = 0 zurueck  */
    rb_svc = 0;
    outb(0x70, 0x8F);
    outb(0x71, 0x00);
    outb(0x70, 0x0D);                       /* NMI wieder an             */
    scratch_map(0, 0xFFFF);
    ax = BW(0);
    far_copy(vb_sel, SV_RES, SCRATCH, (unsigned)VB_LIN + VB_BUF, 0x200);
    far_copy(SCRATCH, (unsigned)VB_LIN, vb_sel, SV_BLK, VB_SIZE);
    far_copy(SCRATCH, 0, vb_sel, SV_IVT, 0x400);
    win_restore(w);
    irq_restore(f);
    vb_busy = 0;
    return ax;
}

/* ---- Fensterfunktion lesen, bevor wir sie im Protected Mode rufen ----
   Folgt allen Spruengen (bis 16 Ziele, 400 Befehle). Erlaubt sind
   Register-, Port- und Sprungbefehle; Speicher nur ueber CS: (Tabellen im
   ROM). Abgelehnt: Segmentregister laden, andere Segmente, Stringbefehle,
   INT, ferne Spruenge, indirekte Spruenge, HLT. Ende mit RETF. */
static unsigned char __far *wc;

/* ModRM ab ip: Laenge; *mem = Speicheroperand */
static unsigned mrm(unsigned ip, int *mem)
{
    unsigned m = wc[ip], mod = m >> 6;
    *mem = mod != 3;
    if (mod == 0)
        return (m & 7) == 6 ? 3 : 1;
    return mod == 1 ? 2 : mod == 2 ? 3 : 1;
}

static int wf_ok(unsigned start)
{
    unsigned todo[16], seen[16];
    unsigned nt = 0, ns = 0, n = 0, ip, l, k;
    int mem, cs, end;
    unsigned char o;

    todo[nt++] = start;
    while (nt) {
        ip = todo[--nt];
        for (end = 0; !end; ) {
            if (++n > 400 || ip > 0xFFE0)
                return 0;
            cs = 0;
            o = wc[ip];
            if (o == 0x2E) {                /* CS: davor                 */
                cs = 1;
                o = wc[++ip];
            }
            l = 1;
            mem = 0;
            if (o < 0x40) {
                switch (o & 7) {
                case 0: case 1: case 2: case 3:
                    l = 1 + mrm(ip + 1, &mem);
                    break;
                case 4: l = 2; break;
                case 5: l = 3; break;
                case 6:                     /* PUSH Seg bzw. Praefix     */
                    if (o >= 0x20)
                        return 0;
                    break;
                default:                    /* POP Seg, 0Fh: nein; DAA.. */
                    if (o < 0x20)
                        return 0;
                    break;
                }
            } else if (o < 0x62 || o == 0x9C || o == 0x9D || o == 0x9E ||
                       o == 0x9F || (o >= 0x90 && o <= 0x99) || o == 0xC9 ||
                       (o >= 0xEC && o <= 0xEF) || o == 0xF5 ||
                       (o >= 0xF8 && o <= 0xFD))
                ;                           /* ein Byte                  */
            else if (o == 0x68 || o == 0xA9 || (o >= 0xB8 && o <= 0xBF))
                l = 3;
            else if (o == 0x6A || o == 0xA8 || (o >= 0xB0 && o <= 0xB7) ||
                     (o >= 0xE4 && o <= 0xE7) || o == 0xD4 || o == 0xD5)
                l = 2;
            else if ((o >= 0x70 && o <= 0x7F) || (o >= 0xE0 && o <= 0xE3) ||
                     o == 0xEB || o == 0xE8 || o == 0xE9) {
                unsigned t;
                if (o == 0xE8 || o == 0xE9) {
                    t = ip + 3 + *(unsigned short __far *)(wc + ip + 1);
                    l = 3;
                } else {
                    t = ip + 2 + (int)(signed char)wc[ip + 1];
                    l = 2;
                }
                for (k = 0; k < ns && seen[k] != t; k++)
                    ;
                if (k == ns) {              /* neues Ziel                */
                    if (ns == 16 || nt == 16)
                        return 0;
                    seen[ns++] = t;
                    todo[nt++] = t;
                }
                if (o == 0xEB || o == 0xE9)
                    end = 1;                /* unbedingt: Pfad zu Ende   */
            } else if (o == 0x80 || o == 0x82 || o == 0x83 || o == 0xC0 ||
                       o == 0xC1 || o == 0xC6)
                l = 2 + mrm(ip + 1, &mem);
            else if (o == 0x81 || o == 0xC7)
                l = 3 + mrm(ip + 1, &mem);
            else if ((o >= 0x84 && o <= 0x8D) || o == 0x8F ||
                     (o >= 0xD0 && o <= 0xD3) || o == 0xFE) {
                l = 1 + mrm(ip + 1, &mem);
                if (o == 0x8D)
                    mem = 0;                /* LEA rechnet nur           */
            } else if (o == 0xF6 || o == 0xF7) {
                l = 1 + mrm(ip + 1, &mem);
                if (!(wc[ip + 1] & 0x38))   /* TEST mit Konstante        */
                    l += o == 0xF6 ? 1 : 2;
            } else if (o == 0xFF) {
                k = (wc[ip + 1] >> 3) & 7;
                if (k >= 2 && k <= 5)       /* indirekt rufen/springen   */
                    return 0;
                l = 1 + mrm(ip + 1, &mem);
            } else if (o >= 0xA0 && o <= 0xA3) {
                l = 3;
                mem = 1;
            } else if (o == 0xD7)
                mem = 1;                    /* XLAT                      */
            else if (o == 0xC3 || o == 0xC2 || o == 0xCB || o == 0xCA)
                end = 1;                    /* RET bzw. RETF             */
            else
                return 0;
            if (mem && !cs)
                return 0;
            ip += l;
        }
    }
    return 1;
}

/* Fensterfunktion: BX = Fenster, DX = Lage in Granularitaetseinheiten */
void vb_wcall(unsigned bx, unsigned dx, unsigned off, unsigned sel);
#pragma aux vb_wcall = \
    "push bp" "push si" "push di" "push ds" "push es" \
    "push cx" "push ax" "mov bp,sp" "call dword ptr [bp]" "add sp,4" \
    "pop es" "pop ds" "pop di" "pop si" "pop bp" \
    __parm [__bx] [__dx] [__ax] [__cx] __modify [__ax __bx __cx __dx];

/* 64-KB-Abschnitt b fuer Lesen und Schreiben */
void __far vbe_bank(unsigned b)
{
    unsigned p = b * vb_mul;
    vb_wcall(0, p, vb_wf, vb_cs);
    if (vb_two)
        vb_wcall(1, p, vb_wf, vb_cs);
}

/* 4F02h 101h (1) bzw. Modus 3 (0); -> 0 ok */
int __far vbe_mode(int on)
{
    if (on)
        return bios10(0x4F02, 0x0101, 0) != 0x004F;
    bios10(0x0003, 0, 0);
    return 0;
}

/* Gibt es VBE 1.2 mit 101h, Fenster bei A000h und eine Fensterfunktion,
   die wir rufen koennen? Laesst die Karte im BIOS-Textmodus 3. */
int __far vbe_probe(void)
{
    unsigned i, g, a, seg, off;
    unsigned char __far *v;
    static const unsigned char bk[3] = { 4, 1, 0 };
    int ok = 0;

    if (!vb_sel && !(vb_sel = kseg_alloc(SV_BYTES)))
        return 0;
    if (bios10(0x4F00, 0, 0) != 0x004F || RES(0) != 'V' || RES(1) != 'E' ||
        RES(2) != 'S' || RES(3) != 'A' || RESW(4) < 0x0102)
        return vlog("VESA: kein VBE 1.2 im BIOS\n");
    if (bios10(0x4F01, 0, 0x0101) != 0x004F)
        return vlog("VESA: Modus 101h fehlt\n");
    a = RESW(0);                            /* unterstuetzt, Farbe, Grafik */
    g = RESW(4);
    off = RESW(12);
    seg = RESW(14);
    if ((a & 0x19) != 0x19 || RESW(6) != 64 || !g || g > 64 || 64 % g ||
        ((a & 2) && RESW(16) != 640) || !(seg | off))
        return vlog("VESA: Modus 101h passt nicht\n");
    vb_mul = (unsigned char)(64 / g);
    if ((RES(2) & 7) == 7 && RESW(8) == 0xA000)
        vb_two = 0;                         /* A liest und schreibt      */
    else if ((RES(2) & 5) == 5 && (RES(3) & 3) == 3 && RESW(8) == 0xA000 &&
             RESW(10) == 0xA000)
        vb_two = 1;                         /* A schreibt, B liest       */
    else
        return vlog("VESA: Fenster passt nicht\n");
    {                                       /* Code lesen                */
        unsigned short w[8];
        win_save(w);
        scratch2_map((unsigned long)seg << 4, 0xFFFF);
        wc = MK_FP(SCRATCH2, 0);
        i = wf_ok(off);
        win_restore(w);
        if (!i)
            return vlog("VESA: Fensterfunktion nicht im Protected Mode rufbar\n");
    }
    if (!vb_cs) {                           /* freien Platz der Kernel-  */
        for (i = 0; i < NKSEG && gdt[KSEG_IDX(i)].access; i++)
            ;                               /* segmente als Code         */
        if (i == NKSEG)
            return 0;
        vb_cs = KSEG_IDX(i) * 8;            /* (set_desc liegt im ersten */
        gdt[KSEG_IDX(i)].limit = 0xFFFF;    /* Segment)                  */
        gdt[KSEG_IDX(i)].base_lo = seg << 4;
        gdt[KSEG_IDX(i)].base_hi = (unsigned char)(seg >> 12);
        gdt[KSEG_IDX(i)].rsv = 0;
        gdt[KSEG_IDX(i)].access = 0x9A;     /* P, DPL 0, Code, lesbar    */
    }
    vb_wf = off;
    if (vbe_mode(1)) {
        vbe_mode(0);
        return vlog("VESA: Modus 101h laesst sich nicht setzen\n");
    }
    {                                       /* Muster in Bank 4, 1, 0    */
        unsigned short w[8];
        win_save(w);
        scratch_map(0xA0000UL, 0xFFFF);
        v = MK_FP(SCRATCH, 0);
        for (i = 0; i < 3; i++) {
            vbe_bank(bk[i]);
            v[0x1234] = (unsigned char)(0x5A + bk[i]);
        }
        ok = 1;
        for (i = 0; i < 3; i++) {
            vbe_bank(bk[i]);
            if (v[0x1234] != (unsigned char)(0x5A + bk[i]))
                ok = 0;
        }
        vbe_bank(0);
        win_restore(w);
    }
    vbe_mode(0);
    return ok ? !vlog("VESA 1.2: 640x480x256 ueber BIOS und Fensterfunktion\n")
              : vlog("VESA: Bankprobe fehlgeschlagen\n");
}

/* ---- weitere Modi fuer VIO_SVGA8 (Merkliste 66, 17.12.2026) ----------
   vgagfx.c fragt hier das BIOS: Liste der VBE-Modi, Angaben je Modus und
   Modus setzen (je ein Ausflug in den Real Mode) */

/* INT 10h AX/BX/CX fuer vgagfx.c (Sicherung bei Bedarf anlegen) -> AX */
unsigned __far vbe_call(unsigned ax, unsigned bx, unsigned cx)
{
    if (!vb_sel && !(vb_sel = kseg_alloc(SV_BYTES)))
        return 0xFFFF;
    return bios10(ax, bx, cx);
}

/* VBE-Modusnummern aus 4F00h nach out (bis max) -> Anzahl; *kb =
   Bildspeicher laut BIOS (0 = kein VBE) */
int __far vbe_list(unsigned *out, int max, unsigned *kb)
{
    unsigned short w[8];
    unsigned off, seg, m, i;
    int n = 0;
    *kb = 0;
    if (vbe_call(0x4F00, 0, 0) != 0x004F || RES(0) != 'V' || RES(1) != 'E' ||
        RES(2) != 'S' || RES(3) != 'A' || RESW(4) < 0x0102)
        return 0;
    *kb = RESW(18) * 64;
    off = RESW(14);
    seg = RESW(16);
    for (i = 0; i < 64 && n < max; i++) {
        unsigned o = off + 2 * i;
        if (seg == VB_SEG && o >= VB_BUF && o < VB_BUF + 0x1FE)
            m = RESW(o - VB_BUF);           /* Liste im Puffer selbst    */
        else {
            win_save(w);
            scratch2_map(((unsigned long)seg << 4) + o, 1);
            m = *(unsigned short __far *)MK_FP(SCRATCH2, 0);
            win_restore(w);
        }
        if (m == 0xFFFF)
            break;
        out[n++] = m;
    }
    return n;
}

/* 4F01h: 8 Bit gepackt, Grafik, Fenster A bei A000h mit 64 KB; bei der
   Fensterfunktion (bank) auch dieselbe Granularitaet wie 101h.
   wh = Breite, Hoehe, Zeilenlaenge -> 1 = brauchbar */
int __far vbe_info(unsigned m, unsigned *wh, int bank)
{
    unsigned a, g;
    if (vbe_call(0x4F01, 0, m) != 0x004F)
        return 0;
    a = RESW(0);
    g = RESW(4);
    if (sv_chip == SV_LFB) {
        if ((a & 0x9B) != 0x9B || RES(0x19) != 8 || RES(0x1B) != 4 ||
            *(unsigned long __far *)&RESW(0x28) != sv_lfb)
            return 0;
        goto size;
    }
    if ((a & 0x1B) != 0x1B || RESW(6) != 64 || RESW(8) != 0xA000 ||
        !(RES(2) & 1) || RES(0x19) != 8 || RES(0x1B) != 4)
        return 0;
    if (bank && (!g || g * vb_mul != 64))
        return 0;
size:
    wh[0] = RESW(0x12);
    wh[1] = RESW(0x14);
    wh[2] = RESW(0x10);
    return 1;
}

/* 64-KB-Abschnitte des Modus k */
static unsigned sv_nbank(int k)         /* (ohne __U4M: aufsummiert)  */
{
    unsigned y, b = 1, o = 0, p = svm[k].pitch;
    for (y = 0; y < svm[k].h; y++) {
        if (o + p < o)
            b++;
        o += p;
    }
    return o ? b : b - 1;
}

/* ---- FAPI_VESA auf dem 286 (Merkliste 66, 17.12.2026) -----------------
   Wie main, aber nur 256 Farben gepackt und immer ueber das Fenster
   (VESA_BANKED); die GUI waehlt damit Aufloesung und Farbtiefe. */

/* Modus k pruefen: setzen, Muster in erster und letzter Bank -> 1 ok */
static int sv_try(int k)
{
    unsigned char __far *v = MK_FP(SCRATCH, 0);
    unsigned nb = sv_nb[k];
    int ok;
    if (sv_fbios(k))
        return 0;
    sv_fbank(nb - 1);
    v[0x1234] = 0xA5;
    sv_fbank(0);
    v[0x1234] = 0x5A;
    sv_fbank(nb - 1);
    ok = v[0x1234] == 0xA5;
    sv_fbank(0);
    return ok && v[0x1234] == 0x5A;
}

/* VBE 2.0 mit linearem Bildspeicher (nur ab 386)? -> sv_chip = SV_LFB.
   Laesst die Karte im BIOS-Textmodus 3 */
int __far vbe_lfb(void)
{
    unsigned wh[3], ok;
    unsigned short w[8];
    if (vbe_call(0x4F00, 0, 0) != 0x004F || RES(0) != 'V' || RES(1) != 'E' ||
        RES(2) != 'S' || RES(3) != 'A' || RESW(4) < 0x0200 ||
        vbe_call(0x4F01, 0, 0x0101) != 0x004F)
        return 0;
    sv_lfb = *(unsigned long __far *)&RESW(0x28);
    sv_chip = SV_LFB;
    ok = sv_lfb >= 0x100000UL && !(unsigned)sv_lfb && vbe_info(0x0101, wh, 0) &&
         wh[0] == 640 && wh[1] == 480 && wh[2] >= 640;
    if (ok) {
        svm[0].mode = 0x0101 | VBE_LIN;
        svm[0].pitch = wh[2];
        svm[0].how = 1;
        sv_nb[0] = (unsigned char)sv_nbank(0);
        win_save(w);
        ok = sv_try(0);
        win_restore(w);
        vbe_mode(0);
    }
    if (ok)
        return !vlog("VESA 2.0: 640x480x256 ueber das BIOS, Bildspeicher linear\n");
    svm[0].mode = 0x0101;
    svm[0].pitch = 640;
    svm[0].how = 0;
    sv_nb[0] = 5;
    sv_chip = SV_NONE;
    return vlog("VESA: kein linearer Bildspeicher\n");
}

/* Bildspeicher in 64-KB-Baenken zaehlen (im zuletzt gesetzten Modus) */
static unsigned sv_count(void)
{
    unsigned char __far *v = MK_FP(SCRATCH, 0);
    int b;
    for (b = 31; b >= 0; b--) {             /* kleinere Karten spiegeln  */
        sv_fbank((unsigned)b);
        v[0] = (unsigned char)(0x40 + b);
    }
    for (b = 0; b < 32; b++) {
        sv_fbank((unsigned)b);
        if (v[0] != (unsigned char)(0x40 + b))
            break;
    }
    if (sv_chip == SV_ET4 && b > 16)        /* 3CDh: nur 4 Bit Bank      */
        b = 16;
    return (unsigned)b * 64;
}

/* Liste einmal aufbauen; danach steht die Karte im BIOS-Textmodus */
static void sv_listmodes(void)
{
    unsigned ml[64], wh[3], kb = 0, i, j;
    unsigned short w[8];
    int n, last = 0;
    sv_listed = 1;
    if (sv_chip < SV_ET4)
        return;
    n = vbe_list(ml, 64, &kb);
    for (i = 0; i < (unsigned)n && nsvm < NSVM; i++) {
        if (!vbe_info(ml[i], wh, sv_chip == SV_VBE) || wh[0] <= 640 ||
            wh[0] > 1280 || wh[1] > 1024 || wh[2] < wh[0])
            continue;
        for (j = 1; j < nsvm && (svm[j].w != wh[0] || svm[j].h != wh[1]); j++)
            ;
        if (j < nsvm)
            continue;                       /* gleiche Groesse schon da  */
        svm[nsvm].mode = ml[i] | (sv_chip == SV_LFB ? VBE_LIN : 0);
        svm[nsvm].w = wh[0];
        svm[nsvm].h = wh[1];
        svm[nsvm].pitch = wh[2];
        svm[nsvm].how = 1;
        nsvm++;
    }
    if (n == 0 && sv_chip == SV_ET4) {      /* Tseng-BIOS ohne VBE       */
        static const struct svm et[2] = {
            { 0x30, 800, 600, 800, 2 }, { 0x38, 1024, 768, 1024, 2 } };
        svm[1] = et[0];
        svm[2] = et[1];
        nsvm = 3;
    }
    win_save(w);
    scratch_map(0xA0000UL, 0xFFFF);
    for (i = 1; i < nsvm; ) {               /* nur, was wirklich geht    */
        sv_nb[i] = (unsigned char)sv_nbank((int)i);
        if (sv_try((int)i)) {
            last = (int)i++;
            continue;
        }
        for (j = i; j + 1 < nsvm; j++)
            svm[j] = svm[j + 1];
        nsvm--;
    }
    if (!kb && last)
        kb = sv_count();
    if (kb > sv_memkb)
        sv_memkb = kb;
    win_restore(w);
    if (nsvm > 1 || n)
        vbe_call(0x0003, 0, 0);             /* BIOS-Text, dann AT-DOS    */
}

int __far vio_vesa(int s, int t, unsigned sub, unsigned n, unsigned sel, unsigned off)
{
    struct fapi_vesamode __far *p = MK_FP(sel, off);
    unsigned k;
    if (s < 0 || !sv_fok(s))
        return -1;
    if (sv_chip == SV_UNK || !sv_listed) {
        sv_fprep();
        if (!sv_listed)
            sv_listmodes();
        sv_ftext();                         /* nach den BIOS-Ausfluegen  */
    }
    if (sv_chip < SV_ET4)
        return -1;
    if (sub == VESA_MODE) {
        if (n >= nsvm)
            return -1;
        k = n;
    } else if (sub == VESA_SET || sub == VESA_SETNS) {
        for (k = 0; k < nsvm && svm[k].mode != n; k++)
            ;
        if (k == nsvm)
            return -1;
    } else
        return -1;
    p->mode = svm[k].mode;
    p->width = svm[k].w;
    p->height = svm[k].h;
    p->pitch = svm[k].pitch;
    p->bpp = 8;
    p->model = 4 | VESA_BANKED;
    p->mem_kb = sv_memkb;
    p->version = sv_chip == SV_LFB ? 0x0200 : 0x0102;
    if (sub == VESA_MODE)
        return 0;
    return sv_fset(s, t, (int)k);
}

