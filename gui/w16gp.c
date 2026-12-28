/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Befehle nachbilden, die Windows 3.x einem Win16-Programm
 * erlaubt und die hier #GP ergeben (WIN16.DLL, 6.8; vorher im Kernel).
 *
 * Selektor 0040h: Windows 3.x hat in der GDT einen Eintrag 40h auf den
 * BIOS-Datenbereich, und manche Programme laden ihn fest statt ueber
 * KERNEL.__0040H (Laufzeit-Startcode von ClipStack und WPlany). Dafuer
 * steht das Abbild aus exports.c (bda_sel): MOV Sreg, r/m16, POP Sreg,
 * LES/LDS mit 16-Bit-Adressen, fuer ES/DS/FS/GS.
 *
 * Ports 70h/71h: Windows laesst das CMOS durch, MSINFO (Word 6 "?"/Info/
 * Systeminfo) liest dort den erweiterten Speicher. Das Programm sieht ein
 * nachgebildetes CMOS (Uhr, Speicher, Ausstattung), Schreiben wird
 * verworfen. Nur IN/OUT mit imm8 oder DX. CLI und STI laufen unter
 * Windows ebenfalls; hier tun sie nichts (Treiber gibt es nicht, und der
 * Taktgeber darf nicht stehen bleiben).
 *
 * Alle uebrigen Ports antworten wie ein leerer Steckplatz: IN liefert
 * FFh, OUT verpufft. Windows laesst sie zur Hardware durch; QuickTime
 * 2.1.2 (QTHVWD.QTC) sucht dort beim Start nach bekannten Grafikchips
 * und nimmt ohne Treffer den Weg ueber GDI.
 *
 * Alles andere geht zurueck: SEG_GPHND CX = 1, dann behandelt der Kernel
 * den Fehler als Ausnahme (gui_xcpt).
 */
#include "gui.h"

DWORD API GetFreeMemInfo(void);         /* HIWORD alle Seiten             */

#ifdef CPU386
typedef DWORD greg;
#else
typedef WORD greg;
#endif

/* Rahmen von gp_entry (w16gpa.asm) auf dem Stapel des Programms */
struct gpfr {
#ifdef CPU386
    WORD gs, fs;
#endif
    WORD es, ds;
    greg r[8];                          /* DI SI BP SP BX DX CX AX        */
    WORD err, ip, cs, fl;
};
#define REG(f, n)   (*(WORD FAR *)&(f)->r[7 - (n)])     /* 0 AX ... 7 DI */
#define R_AX 0
#define R_DX 2
#define R_BX 3
#define R_SP 4
#define R_BP 5
#define R_SI 6

unsigned gp_verr(unsigned sel);         /* lesbar? 0 = nein               */
#pragma aux gp_verr = 0xB8 0x01 0x00 0x0F 0x00 0xE3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
unsigned gp_lsl(unsigned sel);          /* Grenze, 0 = ungueltig          */
#pragma aux gp_lsl = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];

/* n Byte (1 oder 2) bei sel:off -> *v; 0 = nicht lesbar */
static BOOL gp_rd(WORD sel, WORD off, WORD n, WORD FAR *v)
{
    WORD lim;
    if (!(sel & 0xFFFC) || !gp_verr(sel))
        return 0;
    lim = gp_lsl(sel);
    if (off > lim || (n == 2 && off >= lim))
        return 0;
    *v = n == 2 ? *(WORD FAR *)MKFP(sel, off) : *(BYTE FAR *)MKFP(sel, off);
    return 1;
}

/* Segmentregister r (0 ES, 3 DS, 4 FS, 5 GS); 0 = nicht nachgebildet */
static WORD FAR *gp_sreg(struct gpfr FAR *f, WORD r)
{
    if (r == 0)
        return &f->es;
    if (r == 3)
        return &f->ds;
#ifdef CPU386
    if (r == 4)
        return &f->fs;
    if (r == 5)
        return &f->gs;
#endif
    return 0;
}

#define IS40(v)     (((v) & 0xFFFC) == 0x40)

/* -> 0 nicht zustaendig, 1 erledigt, 2 erledigt und ein Wort vom Stapel */
static int gp_sel40(struct gpfr FAR *f)
{
    WORD b[7], seg = 0xFFFF, op, m, mod, rm, ea, v, o, len, i, r;
    WORD FAR *sr;
    if (!bda_sel)
        return 0;
    for (i = 0; i < 7; i++)             /* hinter dem Segmentende: 0      */
        if (!gp_rd(f->cs, f->ip + i, 1, &b[i]))
            b[i] = 0;
    for (i = 0; i < 3; i++) {           /* Segmentpraefixe                */
        op = b[i];
        if (op == 0x26) seg = 0;
        else if (op == 0x2E) seg = 1;
        else if (op == 0x36) seg = 2;
        else if (op == 0x3E) seg = 3;
        else if (op == 0x64) seg = 4;
        else if (op == 0x65) seg = 5;
        else
            break;                      /* 66h/67h: unten abgelehnt       */
    }
    op = b[i++];
    if (op == 0x07 || op == 0x1F || (op == 0x0F && (b[i] == 0xA1 || b[i] == 0xA9))) {
        r = op == 0x07 ? 0 : op == 0x1F ? 3 : b[i++] == 0xA1 ? 4 : 5;
        sr = gp_sreg(f, r);
        if (!sr || !IS40(((WORD FAR *)(f + 1))[0]))
            return 0;                   /* POP: Wert liegt ueber dem Rahmen */
        *sr = bda_sel;
        f->ip += i;
        return 2;
    }
    if (op != 0x8E && op != 0xC4 && op != 0xC5)
        return 0;
    m = b[i++];
    mod = m >> 6;
    rm = m & 7;
    r = (m >> 3) & 7;
    len = i + (mod == 1 ? 1 : mod == 2 || (mod == 0 && rm == 6) ? 2 : 0);
    if (i + 1 >= sizeof(b) / sizeof(b[0]) && len > i)
        return 0;
    sr = gp_sreg(f, op == 0x8E ? r : op == 0xC4 ? 0 : 3);
    if (!sr)
        return 0;
    if (mod == 3) {
        if (op != 0x8E || rm == R_SP || !IS40(REG(f, rm)))
            return 0;
        *sr = bda_sel;
        f->ip += len;
        return 1;
    }
    /* Speicheroperand: effektive Adresse (16 Bit).
       rm: 0 BX+SI, 1 BX+DI, 2 BP+SI, 3 BP+DI, 4 SI, 5 DI, 6 BP, 7 BX */
    if (mod == 0 && rm == 6) {
        ea = b[i] | b[i + 1] << 8;
        if (seg == 0xFFFF)
            seg = 3;
    } else {
        ea = REG(f, rm < 2 || rm == 7 ? R_BX : rm < 4 || rm == 6 ? R_BP : rm + 2);
        if (rm < 4)
            ea += REG(f, R_SI + (rm & 1));
        if (mod == 1)
            ea += (signed char)b[i];
        else if (mod == 2)
            ea += b[i] | b[i + 1] << 8;
        if (seg == 0xFFFF)
            seg = rm == 2 || rm == 3 || rm == 6 ? 2 : 3;
    }
    if (seg == 1)
        v = f->cs;
    else if (seg == 2)
        v = SELOF(f);
    else {
        WORD FAR *s = gp_sreg(f, seg);
        if (!s)
            return 0;
        v = *s;
    }
    if (op == 0x8E) {
        if (!gp_rd(v, ea, 2, &m) || !IS40(m))
            return 0;
    } else {                            /* LES/LDS r16, m16:16            */
        if (r == R_SP || !gp_rd(v, ea + 2, 2, &m) || !IS40(m) || !gp_rd(v, ea, 2, &o))
            return 0;
        REG(f, r) = o;
    }
    *sr = bda_sel;
    f->ip += len;
    return 1;
}

static BYTE cm_ix;                      /* Index aus OUT 70h              */

static WORD bcd(WORD v)
{
    return (v / 10 << 4) | v % 10;
}

static WORD cm_read(WORD i)
{
    static const BYTE wt[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    WORD now[2], d, t, y, m, x;
    gui_now(now);
    d = now[0];
    t = now[1];
    y = (d >> 9) + 1980;
    m = (d >> 5) & 15;
    switch (i) {
    case 0x00: return bcd((t & 31) * 2);
    case 0x02: return bcd((t >> 5) & 63);
    case 0x04: return bcd(t >> 11);
    case 0x06:                          /* Wochentag, 1 = Sonntag         */
        x = m < 3 ? y - 1 : y;
        return (x + x / 4 - x / 100 + x / 400 + wt[(m - 1) % 12] + (d & 31)) % 7 + 1;
    case 0x07: return bcd(d & 31);
    case 0x08: return bcd(m);
    case 0x09: return bcd(y % 100);
    case 0x32: return bcd(y / 100);
    case 0x0A: return 0x26;             /* 32768 Hz, 1024 Hz              */
    case 0x0B: return 0x02;             /* BCD, 24 Stunden                */
    case 0x0D: return 0x80;             /* Batterie gut                   */
    case 0x10: return 0x40;             /* A: 1,44 MB                     */
    case 0x14: return 0x21;             /* wie bda_tick                   */
    case 0x15: return 640 & 0xFF;
    case 0x16: return 640 >> 8;
    case 0x17: case 0x18: case 0x30: case 0x31:     /* KB ueber 1 MB      */
        x = HIWORD(GetFreeMemInfo());
        x = x <= 160 ? 0 : x >= 16384 ? 0xFC00 :        /* ohne die 640 KB   */
            ((x - 160 + 255) & ~255) * 4;       /* unten, volle MB        */
        return i & 1 ? (i == 0x17 ? x & 0xFF : x >> 8) : (i == 0x30 ? x & 0xFF : x >> 8);
    }
    return 0;
}

static int gp_priv(struct gpfr FAR *f)
{
    WORD op, port, len = 1;
    if (!gp_rd(f->cs, f->ip, 1, &op))
        return 0;
    if (op == 0xFA || op == 0xFB) {     /* CLI, STI: ohne Wirkung         */
        f->ip++;
        return 1;
    }
    if (op >= 0xE4 && op <= 0xE7) {
        if (!gp_rd(f->cs, f->ip + 1, 1, &port))
            return 0;
        len = 2;
    } else if (op >= 0xEC && op <= 0xEF)
        port = REG(f, R_DX);
    else
        return 0;
    if ((op & 1) || (port != 0x70 && port != 0x71)) {
        if (!(op & 2)) {                /* IN AX bzw. IN AL               */
            if (op & 1)
                REG(f, R_AX) = 0xFFFF;
            else if (port == 0x3DA || port == 0x3BA) {
                static BYTE vs;         /* VGA-Status: Ruecklauf wechselt, */
                *(BYTE FAR *)&REG(f, R_AX) = vs ^= 9;   /* sonst wartet    */
            } else                      /* das Programm ewig darauf        */
                *(BYTE FAR *)&REG(f, R_AX) = 0xFF;
        }
        f->ip += len;
        return 1;
    }
    if (op & 2) {                       /* OUT                            */
        if (port == 0x70)
            cm_ix = (BYTE)(REG(f, R_AX) & 0x7F);
    } else
        *(BYTE FAR *)&REG(f, R_AX) = (BYTE)(port == 0x70 ? cm_ix : cm_read(cm_ix));
    f->ip += len;
    return 1;
}

/* aus gp_entry: -> Offset des Rahmens (SP) */
WORD __far gp_fix(struct gpfr FAR *f)
{
    int r = 0;
    if (IS40(f->err))
        r = gp_sel40(f);
    else if (!f->err)
        r = gp_priv(f);
    if (!r)
        fapi_call(NK_SEGCTL, SEG_GPHND, 1, 0);
    if (r == 2) {                       /* POP: alles ein Wort hoeher     */
        WORD FAR *w = (WORD FAR *)f;
        WORD i;
        for (i = sizeof(*f) / 2; i > 0; i--)
            w[i] = w[i - 1];
        return OFFOF(f) + 2;
    }
    return OFFOF(f);
}
