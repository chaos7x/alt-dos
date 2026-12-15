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
 */
#include "kern.h"
#include "mem.h"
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
