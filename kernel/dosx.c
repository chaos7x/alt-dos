/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - INT 21h aus dem Protected Mode der DOS-Box (KTEXT6)
 *
 * DPMI 0.9 kennt nur INT 31h; was INT 21h mit Zeigern macht, ist Sache des
 * Wirts. Windows uebersetzt sie (Erweiterung "MS-DOS", INT 2Fh 168Ah):
 * DS:(E)DX und die anderen Zeiger sind Selektoren, die Daten laufen ueber
 * einen Puffer unter 1 MB. Darauf verlassen sich Borlands DPMI-Programme
 * (Borland Pascal 7, Borland C++ 3.1/4.5: BP.EXE, BC.EXE, BCC.EXE, RTM) -
 * bis 6.7 ging INT 21h unuebersetzt an den Real Mode, und das Oeffnen einer
 * Datei bekam eine zufaellige Adresse als Namen. DOS/4GW, CWSDPMI und
 * DOS/16M uebersetzen selbst (0300h) und kommen hier nicht vorbei,
 * Windows 3.1 hat seine Uebersetzung in WINLDR.COM.
 *
 * v86.c ruft dosx_in vor dem Wechsel in den Real Mode (dp_reflect) und
 * dosx_out nach der Rueckkehr (dp_back). Puffer: 4 KB hinter dem Stapel des
 * Wirts im Speicher, den das Programm beim Moduswechsel uebergibt (SI aus
 * 1687h). Zustand je Verschachtelung und die DTA in der Zustandsseite der
 * Box (hinter den Rahmen, v86int.h).
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "v86int.h"
#include "k2.h"                         /* KTEXT6, k2.h zuletzt           */

#define PTE_P   1UL                     /* wie v86.c, swap.c              */
#define PTE_W   2UL
#define PTE_AD  0x60UL                  /* benutzt, geschrieben           */

extern pg_t pd_box[NBOX];               /* v86.c                          */
int __far swap_need(int t, unsigned long lp);

/* Art der Nachbereitung */
#define K_RAW   0                       /* wie aus dem Real Mode          */
#define K_BUF   1                       /* Puffer A/B zurueckkopieren     */
#define K_RD    2                       /* 3Fh in Stuecken                */
#define K_WR    3                       /* 40h in Stuecken                */
#define K_FIND  4                       /* erst 1Ah, dann 4Eh/4Fh         */
#define K_ESBX  5                       /* ES:BX -> Selektor              */
#define K_DSBX  6                       /* DS:BX -> Selektor              */
#define K_DSSI  7                       /* DS:SI -> Selektor              */
#define K_BXSEL 8                       /* BX Segment -> Selektor         */
#define K_AXSEL 9                       /* AX Segment -> Selektor (48h)   */
#define K_BLK   10                      /* 49h, 4Ah: Selektor nachziehen  */

#define F_BX    1                       /* BX des Programms zurueck       */
#define F_SI    2                       /* SI aus dem Real Mode behalten  */
#define F_ASZ   4                       /* A bzw. B ist eine Zeichenkette */
#define F_BSZ   8
#define F_SIREL 16                      /* SI um das Gelesene weiter (29h) */
#define F_DX    32                      /* DX ist ein Ergebnis            */

struct dx {                             /* 32 Byte je Ebene               */
    unsigned short kind, fl, na, nb;    /* na/nb: Bytes zurueck           */
    unsigned long  ua, ub;              /* linear beim Programm           */
    unsigned long  rest, done;          /* K_RD/K_WR                      */
    unsigned short n, ax;               /* Stueck; AX fuer den 2. Schritt */
    unsigned short r[2];
};
#define DX_AT(d)  (2560 + (d) * 32)     /* in der Zustandsseite           */
#define DTA_AT    2816                  /* Selektor, Offset (32 Bit)      */
#define BUFA      DPX_BUF               /* Offsets hinter rmseg           */
#define BUFB      (DPX_BUF + 0x800)

#define R16(r)  (*(unsigned short *)&(r))
#define AL_     (*(unsigned char *)&f->eax)
#define AH_     (*((unsigned char *)&f->eax + 1))
#define AX_     R16(f->eax)
#define BX_     R16(f->ebx)
#define CX_     R16(f->ecx)
#define DX_     R16(f->edx)
#define SI_     R16(f->esi)
#define DI_     R16(f->edi)
#define OFF(r)  (is32 ? (r) : (unsigned long)(unsigned short)(r))

static unsigned long ent(unsigned long pg, unsigned i)
{
    scratch_map(pg & ~0xFFFUL, 4095);
    return *(unsigned long __far *)MK_FP(SCRATCH, i * 4);
}

/* physische Adresse zu lin der Box (Seite wenn noetig holen), wr: als
   geschrieben merken - ueber das Fenster setzt die CPU das Bit nicht;
   0 = dort ist nichts */
static unsigned long phys(int t, unsigned long lin, int wr)
{
    unsigned long d, e;
    unsigned i = (unsigned)(lin >> 12) & 0x3FF, n;

    for (n = 0; n < 4; n++) {
        d = ent(PG_LIN(pd_box[t]), (unsigned)(lin >> 22));
        if (!(d & PTE_P))
            return 0;
        e = ent(d, i);
        if (e & PTE_P) {
            if (wr && !(e & PTE_W))
                return 0;
            if (wr)
                *(unsigned long __far *)MK_FP(SCRATCH, i * 4) = e | PTE_AD;
            return (e & ~0xFFFUL) | ((unsigned)lin & 0xFFF);
        }
        if (!e || !swap_need(t, lin >> 12))
            return 0;
    }
    return 0;
}

/* n Bytes von src nach dst (linear in der Box) -> kopiert */
static unsigned lcopy(int t, unsigned long dst, unsigned long src, unsigned n)
{
    unsigned long a, b;
    unsigned k, m, got = 0;

    while (n) {
        k = 4096 - ((unsigned)src & 0xFFF);
        m = 4096 - ((unsigned)dst & 0xFFF);
        if (k > m)
            k = m;
        if (k > n)
            k = n;
        a = phys(t, src, 0);
        b = phys(t, dst, 1);            /* kann die erste verdraengen    */
        if (!a || !b)
            break;
        if (phys(t, src, 0) != a)
            continue;
        scratch_map(a & ~0xFFFUL, 4095);
        scratch2_map(b & ~0xFFFUL, 4095);
        far_copy(SCRATCH2, (unsigned)b & 0xFFF, SCRATCH, (unsigned)a & 0xFFF, k);
        src += k;
        dst += k;
        got += k;
        n -= k;
    }
    return got;
}

/* n Bytes zwischen lin der Box und dem Kernelpuffer off: wr 0 lesen,
   1 schreiben, 2 nur pruefen, ob sich schreiben laesst -> Bytes */
unsigned __far dosx_kmem(int t, unsigned long lin, unsigned off, unsigned n, int wr)
{
    unsigned long a;
    unsigned k, got = 0;
    while (got < n) {
        k = 4096 - ((unsigned)lin & 0xFFF);
        if (k > n - got)
            k = n - got;
        if (!(a = phys(t, lin, wr)))
            break;
        scratch_map(a & ~0xFFFUL, 4095);
        if (wr == 1)
            far_copy(SCRATCH, (unsigned)a & 0xFFF, KDATA, off, k);
        else if (!wr)
            far_copy(KDATA, off, SCRATCH, (unsigned)a & 0xFFF, k);
        lin += k;
        off += k;
        got += k;
    }
    return got;
}

static unsigned rb(int t, unsigned long lin)
{
    unsigned long a = phys(t, lin, 0);
    if (!a)
        return 0;
    scratch_map(a & ~0xFFFUL, 4095);
    return *(unsigned char __far *)MK_FP(SCRATCH, (unsigned)a & 0xFFF);
}

static void wb(int t, unsigned long lin, unsigned v)
{
    unsigned long a = phys(t, lin, 1);
    if (!a)
        return;
    scratch_map(a & ~0xFFFUL, 4095);
    *(unsigned char __far *)MK_FP(SCRATCH, (unsigned)a & 0xFFF) = (unsigned char)v;
}

static unsigned rw(int t, unsigned long lin)
{
    return rb(t, lin) | (rb(t, lin + 1) << 8);
}

static void ww(int t, unsigned long lin, unsigned v)
{
    wb(t, lin, v);
    wb(t, lin + 1, v >> 8);
}

/* Name (hoechstens 260 Zeichen) in den Puffer; was dahinter mitkommt,
   stoert nicht */
static void sz_in(int t, unsigned long dst, unsigned long src)
{
    wb(t, dst + lcopy(t, dst, src, 260), 0);
}

static void sz_out(int t, unsigned long dst, unsigned long src, unsigned max)
{
    unsigned n = 0;
    while (n < max && rb(t, src + n))
        n++;
    lcopy(t, dst, src, n < max ? n + 1 : max);
}

static void dx_xfer(pg_t st, unsigned at, void *p, unsigned n, int wr)
{
    scratch_map(PG_LIN(st), 4095);
    if (wr)
        far_copy(SCRATCH, at, KDATA, (unsigned)p, n);
    else
        far_copy(KDATA, (unsigned)p, SCRATCH, at, n);
}

struct dta { unsigned long off; unsigned short sel, rsv; };

/* neues DPMI-Programm: DTA wie DOS bei PSP:80h */
void __far dosx_init(pg_t st, unsigned psel)
{
    struct dta d;
    d.off = 0x80;
    d.sel = psel;
    d.rsv = 0;
    dx_xfer(st, DTA_AT, &d, sizeof(d), 1);
}

/* naechstes Stueck von 3Fh/40h: Register, bei 40h die Daten */
static void chunk(struct v86_frame *f, int t, unsigned long buf, struct dx *x)
{
    x->n = x->rest > DPX_BUFSZ ? DPX_BUFSZ : (unsigned)x->rest;
    AX_ = x->ax;
    CX_ = x->n;
    DX_ = BUFA;
    if (x->kind == K_WR)
        lcopy(t, buf, x->ua + x->done, x->n);
}

/* 48h, 49h, 4Ah: Microsofts "MS-DOS API Extensions for DPMI Hosts" (0.04,
   8.2.7) nimmt den Speicher oberhalb von 1 MB, nicht aus DOS - der Real
   Mode sieht ihn nicht, wer das braucht, nimmt DPMI 0100h. LINK von C/C++
   7.0 startet CVPACK und liess ihm sonst zu wenig unter 1 MB. Der Block
   ist einer wie aus 0501h; reicht der Speicher nicht, geht es wie vor 6.8
   an DOS. */
static unsigned mb_new(int t, unsigned long at, unsigned long n, int com, unsigned *h);
static unsigned mb_size(int t, unsigned k, unsigned long n, int com);
static void mb_drop(int t, unsigned long lp, unsigned long n);

#define XM_PG(p)  (((p) + 255) >> 8)            /* Absaetze -> Seiten     */

/* CF und 8 (kein Speicher), (E)BX = groesster Block */
static int xm_err(struct v86_frame *f, unsigned long max, int is32)
{
    AX_ = 8;
    if (is32 && (f->ebx >> 16))
        f->ebx = max;
    else
        BX_ = max > 0xF000UL ? 0xF000U : (unsigned)max;
    f->r.eflags |= 1;
    return 1;
}

/* 48h -> 0 an DOS weiter */
static int xm_new(struct v86_frame *f, int t, int is32)
{
    unsigned long p = OFF(f->ebx), room;
    unsigned k, s;
    if (p == 0xFFFFUL || p > 0xFFFFFFUL) {      /* Frage nach dem groessten */
        room = v86_mem(VM_ROOM, t, 0, 0);
        return room ? xm_err(f, room << 8, is32) : 0;
    }
    if (!p)
        p = 1;
    if (mb_new(t, 0, XM_PG(p), 1, &k))
        return 0;
    s = (unsigned)v86_mem(VM_BLK, t, DPM(t, k).lpg << 12, p << 4);
    if (!s) {                                   /* kein Selektor mehr     */
        mb_drop(t, DPM(t, k).lpg, DPM(t, k).npg);
        DPM(t, k).npg = 0;
        return xm_err(f, 0, is32);
    }
    AX_ = s;
    f->r.eflags &= ~1UL;
    return 1;
}

/* 49h, 4Ah: ES ein Block von oben? -> 0 nein, an DOS weiter */
static int xm_set(struct v86_frame *f, int t, int is32)
{
    unsigned short *sg = (unsigned short *)f;
    unsigned long p = OFF(f->ebx), b = v86_selb(t, sg[0]), l, r[4];
    unsigned k, s = sg[0], m, o, i;
    if (!s || ((unsigned)b & 0xFFF))
        return 0;
    for (k = 0; k < NDPM; k++)
        if (DPM(t, k).npg && DPM(t, k).lpg == b >> 12)
            break;
    if (k == NDPM)
        return 0;
    if (AH_ == 0x49) {
        v86_mem(VM_FREE, t, s, 0);
        mb_drop(t, DPM(t, k).lpg, DPM(t, k).npg);
        DPM(t, k).npg = 0;
        for (i = 0; i < 4; i++)                 /* GS, FS, ES, DS: weg   */
            if (!v86_mem(VM_ISSEL, t, sg[(int)i - 2], 0))
                sg[(int)i - 2] = 0;
        f->r.eflags &= ~1UL;
        return 1;
    }
    if (!p)
        p = 1;
    o = m = 1;                                  /* Selektoren je 64 KB   */
    if (!is32) {
        o = (unsigned)((DPM(t, k).npg - 1) >> 4) + 1;
        m = (unsigned)((p - 1) >> 12) + 1;
        if (m > o)                              /* dahinter liegen andere */
            return xm_err(f, (unsigned long)o << 12, is32);
    }
    if (p > 0xFFFFFFUL || mb_size(t, k, XM_PG(p), 1))
        return xm_err(f, (DPM(t, k).npg + v86_mem(VM_ROOM, t, 0, 0)) << 8, is32);
    r[0] = f->eax;
    r[1] = f->ebx;
    r[2] = f->ecx;
    r[3] = f->edx;
    b = DPM(t, k).lpg << 12;
    l = p << 4;
    for (i = 0; i < o; i++, s += 8, b += 0x10000UL, l -= 0x10000UL) {
        if (i >= m) {
            v86_mem(VM_FREE, t, s, 0);
            continue;
        }
        AX_ = 0x0007;                           /* Basis: evtl. umgezogen */
        BX_ = s;
        CX_ = (unsigned)(b >> 16);
        DX_ = (unsigned)b;
        v86_dp31(f, t);
        v86_mem(VM_LIM, t, s, !i || l < 0x10000UL ? l : 0x10000UL);
    }
    f->eax = r[0];
    f->ebx = r[1];
    f->ecx = r[2];
    f->edx = r[3];
    f->r.eflags &= ~1UL;
    return 1;
}

/* INT 21h aus dem PM vor dem Wechsel in den Real Mode. dep = Ebene (der
   Rahmen ist schon gesichert), is32 = 32-Bit-Programm.
   -> 0 weiter an den Real Mode, 1 fertig (Register stimmen) */
int __far dosx_in(struct v86_frame *f, int t, pg_t st, unsigned dep,
                  unsigned rmseg, int is32)
{
    unsigned short *sg = (unsigned short *)f;   /* [0] ES, [1] DS         */
    unsigned long es = v86_selb(t, sg[0]), ds = v86_selb(t, sg[1]);
    unsigned long buf = ((unsigned long)rmseg << 4) + BUFA, bufb = buf + 0x800;
    unsigned long dsdx = ds + OFF(f->edx), dssi = ds + OFF(f->esi);
    unsigned long esdi = es + OFF(f->edi), l;
    unsigned i;
    struct dx x;
    struct dta d;

    for (i = 0; i < sizeof(x); i++)
        ((unsigned char *)&x)[i] = 0;
    x.ax = AX_;
    f->r.ds = f->r.es = rmseg;
    switch (AH_) {
    case 0x09:                                  /* Text bis '$'          */
        wb(t, buf + lcopy(t, buf, dsdx, DPX_BUFSZ - 1), '$');
        DX_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x0A:                                  /* Zeile eingeben        */
        x.na = rb(t, dsdx) + 2;
        lcopy(t, buf, dsdx, x.na);
        x.ua = dsdx;
        DX_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x1A:                                  /* DTA setzen, holen     */
        d.off = OFF(f->edx);
        d.sel = sg[1];
        d.rsv = 0;
        dx_xfer(st, DTA_AT, &d, sizeof(d), 1);
        return 1;
    case 0x2F:
        dx_xfer(st, DTA_AT, &d, sizeof(d), 0);
        if (is32)
            f->ebx = d.off;
        else
            BX_ = (unsigned)d.off;
        sg[0] = d.sel;
        return 1;
    case 0x25: case 0x35:                       /* Vektor des PM (0204h) */
        l = f->edx;
        i = CX_;
        es = f->ebx;
        BX_ = x.ax & 0xFF;
        if ((x.ax >> 8) == 0x25) {
            CX_ = sg[1];
            AX_ = 0x0205;
            v86_dp31(f, t);
            f->ebx = es;
        } else {
            AX_ = 0x0204;
            v86_dp31(f, t);
            sg[0] = CX_;
            f->ebx = is32 ? f->edx : (es & 0xFFFF0000UL) | DX_;
        }
        f->edx = l;
        CX_ = i;
        AX_ = x.ax;
        return 1;
    case 0x1B: case 0x1C: case 0x1F: case 0x32:
        x.kind = K_DSBX;
        x.fl = F_DX;
        break;
    case 0x34: case 0x52:
        x.kind = K_ESBX;
        break;
    case 0x26: case 0x55:                       /* neuer PSP             */
        DX_ = (unsigned)(v86_selb(t, DX_) >> 4);
        x.kind = K_BUF;
        break;
    case 0x29:                                  /* Name -> FCB           */
        lcopy(t, buf, dssi, 128);
        lcopy(t, bufb, esdi, 37);
        x.ub = esdi;
        x.nb = 37;
        SI_ = BUFA;
        DI_ = BUFB;
        x.kind = K_BUF;
        x.fl = F_SIREL;
        break;
    case 0x38:
        x.kind = K_BUF;
        if (DX_ == 0xFFFF)                      /* Land setzen           */
            break;
        x.ua = dsdx;
        x.na = 34;
        DX_ = BUFA;
        break;
    case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D:
    case 0x41: case 0x43: case 0x5B:            /* Name DS:DX            */
        sz_in(t, buf, dsdx);
        DX_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x5A:                                  /* Name hin und zurueck  */
        sz_in(t, buf, dsdx);
        DX_ = BUFA;
        x.kind = K_BUF;
        x.fl = F_ASZ;
        x.ua = dsdx;
        x.na = 260;
        break;
    case 0x3F: case 0x40:
        x.rest = is32 ? f->ecx : CX_;
        if (!is32 && dsdx + x.rest <= 0x100000UL && x.rest <= 0xFFF0U) {
            f->r.ds = (unsigned)(dsdx >> 4);    /* schon unter 1 MB      */
            DX_ = (unsigned)dsdx & 15;
            x.kind = K_BUF;
            break;
        }
        x.kind = AH_ == 0x3F ? K_RD : K_WR;
        x.ua = dsdx;
        chunk(f, t, buf, &x);
        break;
    case 0x44:                                  /* IOCTL                 */
        if (AL_ >= 2 && AL_ <= 5) {
            x.n = CX_ > DPX_BUFSZ ? DPX_BUFSZ : CX_;
            CX_ = x.n;
            if (AL_ & 1)
                lcopy(t, buf, dsdx, x.n);
            else
                x.na = x.n;
        } else if (AL_ == 0x0C || AL_ == 0x0D)
            x.na = lcopy(t, buf, dsdx, 256);    /* hin und zurueck: der  */
        else                                    /* Rest bleibt gleich    */
            break;
        x.ua = dsdx;
        DX_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x47:
        x.ua = dssi;
        x.na = 64;
        x.fl = F_ASZ;
        SI_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x48:
        if (xm_new(f, t, is32))
            return 1;
        x.kind = K_AXSEL;                       /* sonst unter 1 MB      */
        break;
    case 0x49: case 0x4A:
        if (xm_set(f, t, is32))
            return 1;
        f->r.es = (unsigned)(es >> 4);
        x.kind = K_BLK;
        break;
    case 0x4B:                                  /* Programm starten      */
        l = es + OFF(f->ebx);
        sz_in(t, buf, dsdx);
        lcopy(t, bufb, l, 14);
        i = rw(t, bufb);
        if (AL_ == 3) {                         /* Overlay: Segment,     */
            ww(t, bufb, (unsigned)(v86_selb(t, i) >> 4));
            i = rw(t, bufb + 2);                /* Relokation            */
            ww(t, bufb + 2, (unsigned)(v86_selb(t, i) >> 4));
        } else {
            unsigned long p;
            if (is32) {
                /* 32 Bit: Umgebung, zwei Fuellbytes, 48-Bit-Zeiger - oder
                   (Microsofts DOSX32, C/C++ 7.0) gleich der 48-Bit-Zeiger
                   auf die Befehlszeile und immer die Umgebung im PSP */
                p = l + 4;
                if (!v86_mem(VM_ISSEL, t, rw(t, l + 8), 0) &&
                    v86_mem(VM_ISSEL, t, rw(t, l + 4), 0)) {
                    p = l;
                    i = 0;
                }
                p = v86_selb(t, rw(t, p + 4)) + rw(t, p) +
                    ((unsigned long)rw(t, p + 2) << 16);
            } else
                p = v86_selb(t, rw(t, l + 4)) + rw(t, l + 2);
            if (!i)                             /* geerbt: im PSP steht  */
                i = rw(t, v86_selb(t, DP_PSPSEL) + 0x2C);   /* ein Selektor */
            ww(t, bufb, (unsigned)(v86_selb(t, i) >> 4));
            lcopy(t, bufb + 0x20, p, 128);      /* Befehlszeile          */
            ww(t, bufb + 2, BUFB + 0x20);
            ww(t, bufb + 4, rmseg);
            for (i = 0; i < 74; i++)            /* zwei leere FCBs       */
                wb(t, bufb + 0xA0 + i, i % 37 && i % 37 < 12 ? ' ' : 0);
            ww(t, bufb + 6, BUFB + 0xA0);
            ww(t, bufb + 8, rmseg);
            ww(t, bufb + 10, BUFB + 0xA0 + 37);
            ww(t, bufb + 12, rmseg);
        }
        DX_ = BUFA;
        BX_ = BUFB;
        x.kind = K_BUF;
        x.fl = F_BX;
        break;
    case 0x4E: case 0x4F:                       /* erst DTA = Puffer     */
        dx_xfer(st, DTA_AT, &d, sizeof(d), 0);
        x.ub = v86_selb(t, d.sel) + d.off;
        if (AH_ == 0x4E)
            sz_in(t, buf, dsdx);
        else
            lcopy(t, bufb, x.ub, 43);           /* Suchzustand           */
        x.n = 1;
        x.kind = K_FIND;
        AX_ = 0x1A00;
        DX_ = BUFB;
        break;
    case 0x50:                                  /* PSP setzen, holen     */
        if (es = v86_selb(t, BX_), es)
            BX_ = (unsigned)(es >> 4);
        x.kind = K_BUF;
        x.fl = F_BX;
        break;
    case 0x51: case 0x62:
        x.kind = K_BXSEL;
        break;
    case 0x56:
        sz_in(t, buf, dsdx);
        sz_in(t, bufb, esdi);
        DX_ = BUFA;
        DI_ = BUFB;
        x.kind = K_BUF;
        break;
    case 0x5D:
        if (AL_ == 0x06)
            x.kind = K_DSSI, x.fl = F_SI | F_DX;
        else {
            lcopy(t, buf, dsdx, 22);
            DX_ = BUFA;
            x.kind = K_BUF;
        }
        break;
    case 0x5E:
        if (AL_)
            break;
        x.ua = dsdx;
        x.na = 16;
        DX_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x5F:                                  /* Netzlaufwerke         */
        lcopy(t, buf, dssi, 128);
        lcopy(t, bufb, esdi, 256);
        if (AL_ == 2 || AL_ == 5) {
            x.ua = dssi;
            x.na = 16;
            x.ub = esdi;
            x.nb = 128;
        }
        SI_ = BUFA;
        DI_ = BUFB;
        x.kind = K_BUF;
        break;
    case 0x60:
        sz_in(t, buf, dssi);
        x.ub = esdi;
        x.nb = 128;
        x.fl = F_BSZ;
        SI_ = BUFA;
        DI_ = BUFB;
        x.kind = K_BUF;
        break;
    case 0x65:
        if (AL_ >= 1 && AL_ <= 7) {
            x.ub = esdi;
            x.nb = CX_ > 0x800 ? 0x800 : CX_;
            DI_ = BUFB;
        } else if (AL_ == 0x21 || AL_ == 0x22) {
            x.ua = dsdx;
            x.na = AL_ == 0x22 ? 260 : CX_ > DPX_BUFSZ ? DPX_BUFSZ : CX_;
            x.na = lcopy(t, buf, dsdx, x.na);
            x.fl = AL_ == 0x22 ? F_ASZ : 0;
            DX_ = BUFA;
        } else
            break;
        x.kind = K_BUF;
        break;
    case 0x6C:
        sz_in(t, buf, dssi);
        SI_ = BUFA;
        x.kind = K_BUF;
        break;
    case 0x71:                                  /* lange Namen: nur ueber */
        AX_ = 0x7100;                           /* 0300h                  */
        f->r.eflags |= 1;
        return 1;
    }
    dx_xfer(st, DX_AT(dep), &x, sizeof(x), 1);
    return 0;
}

/* zurueck aus dem Real Mode: Ergebnisse umkopieren, Zeiger als Selektoren.
   f: Register aus dem Real Mode, c: gesicherter Rahmen des Programms
   -> 0 fertig, 1 noch einmal INT 21h (Register stehen) */
int __far dosx_out(struct v86_frame *f, int t, pg_t st, unsigned dep,
                   unsigned rmseg, int is32)
{
    unsigned long buf = ((unsigned long)rmseg << 4) + BUFA, bufb = buf + 0x800;
    unsigned cf = (unsigned)f->r.eflags & 1, ds = (unsigned)f->r.ds, es = (unsigned)f->r.es;
    struct dx x;
    struct dpctx c;

    dx_xfer(st, DX_AT(dep), &x, sizeof(x), 0);
    if (x.kind == K_RAW)
        return 0;
    dx_xfer(st, DPCTX_AT(dep), &c, sizeof(c), 0);
    f->r.ds = f->r.es = rmseg;
    switch (x.kind) {
    case K_RD: case K_WR:
        if (cf) {
            if (x.done)                         /* Teil schon erledigt   */
                f->r.eflags &= ~1UL;
        } else {
            if (x.kind == K_RD)
                lcopy(t, x.ua + x.done, buf, AX_);
            x.done += AX_;
            x.rest -= AX_;
            if (AX_ == x.n && x.rest) {
                chunk(f, t, buf, &x);
                dx_xfer(st, DX_AT(dep), &x, sizeof(x), 1);
                return 1;
            }
        }
        if (!cf || x.done) {
            if (is32)
                f->eax = x.done;
            else
                AX_ = (unsigned)x.done;
        }
        f->ecx = c.r[6];
        break;
    case K_FIND:
        if (x.n) {                              /* DTA steht: suchen     */
            x.n = 0;
            dx_xfer(st, DX_AT(dep), &x, sizeof(x), 1);
            AX_ = x.ax;
            DX_ = BUFA;
            return 1;
        }
        if (!cf)
            lcopy(t, x.ub, bufb, 43);
        break;
    case K_ESBX:
        c.es = v86_segsel(t, es);
        break;
    case K_DSBX:
        if (AL_ != 0xFF)
            c.ds = v86_segsel(t, ds);
        break;
    case K_DSSI:
        c.ds = v86_segsel(t, ds);
        break;
    case K_BXSEL:
        BX_ = v86_segsel(t, BX_);
        break;
    case K_AXSEL:                           /* c.r[4]: Absaetze (BX)    */
        if (!cf && (AX_ = (unsigned)v86_mem(VM_BLK, t, (unsigned long)AX_ << 4,
                                            (c.r[4] & 0xFFFF) << 4)) == 0) {
            AX_ = 8;                            /* keine Selektoren mehr */
            f->r.eflags |= 1;
        }
        break;
    case K_BLK:                                 /* 49h, 4Ah              */
        if (cf || c.es == DP_PSPSEL)
            break;
        if ((unsigned char)(x.ax >> 8) == 0x49)
            v86_mem(VM_FREE, t, c.es, 0);
        else
            v86_mem(VM_LIM, t, c.es, (c.r[4] & 0xFFFF) << 4);
        break;
    case K_BUF:
        if (cf)
            break;
        if (x.na) {
            if (x.fl & F_ASZ)
                sz_out(t, x.ua, buf, x.na);
            else
                lcopy(t, x.ua, buf, x.na);
        }
        if (x.nb) {
            if (x.fl & F_BSZ)
                sz_out(t, x.ub, bufb, x.nb);
            else
                lcopy(t, x.ub, bufb, x.nb);
        }
        break;
    }
    dx_xfer(st, DPCTX_AT(dep), &c, sizeof(c), 1);
    if (!(x.fl & F_DX))                         /* Zeiger des Programms  */
        f->edx = c.r[5];
    f->edi = c.r[0];
    if (x.fl & F_SIREL)
        f->esi = c.r[1] + (unsigned)(SI_ - BUFA);
    else if (!(x.fl & F_SI))
        f->esi = c.r[1];
    if (x.fl & F_BX)
        f->ebx = c.r[4];
    return 0;
}

/* 0Fh v p ohne Ring 0, in V86 und PM gleich: MOV r32,CRn/DRn liest feste
   Werte, MOV CRn/DRn,r32, CLTS, INVD und WBINVD (Cache-Tests) wirken nicht,
   wie EMM386. Borlands 32RTM (BCC32) fragt CR0 so im Protected Mode.
   -> Bytes hinter 0Fh, 0 = etwas anderes */
unsigned __far priv0f(struct v86_frame *f, unsigned v, unsigned p)
{
    unsigned long x = 0;
    if (v == 0x06 || v == 0x08 || v == 0x09)
        return 1;
    if (v < 0x20 || v > 0x23 || (p & 0xC0) != 0xC0)
        return 0;
    if (v & 2)
        return 2;
    if (v == 0x20 && !(p & 0x38))
        x = 0x80000011UL;                       /* CR0: PG, ET, PE       */
    else if (v == 0x21 && (p & 0x38) == 0x30)
        x = 0xFFFF0FF0UL;                       /* DR6 Ruhewert          */
    else if (v == 0x21 && (p & 0x38) == 0x38)
        x = 0x00000400UL;                       /* DR7 Ruhewert          */
    switch (p & 7) {
    case 0: f->eax = x; break;
    case 1: f->ecx = x; break;
    case 2: f->edx = x; break;
    case 3: f->ebx = x; break;
    case 4: f->r.esp = x; break;
    case 5: f->ebp = x; break;
    case 6: f->esi = x; break;
    default: f->edi = x; break;
    }
    return 2;
}

/* ---- INT 31h 0401h und 0501h-050Bh: Speicher ----
   0501h-0503h (DPMI 0.9) und die Aufrufe aus DPMI 1.0 fuer Speicher, der
   nur Adressen reserviert ("uncommitted"): so arbeiten 32-Bit-Programme
   von Borland (32RTM, DPMI32VM: BCC32, TLINK32). Drei Arten von Seiten:
   nicht zugesagt = Eintrag 0 (Zugriff gibt Ausnahme 14), zugesagt =
   PTE_LAZY (die Seite holt swap_pf beim ersten Zugriff), im Speicher bzw.
   ausgelagert. */
#define PTE_U    4UL
#define PTE_OWN  0x200UL
#define PTE_HAS  (PTE_P | PTE_SWP | PTE_LAZY)
#define MLAZY    (PTE_LAZY | PTE_U | PTE_OWN)
/* eingeblendet (0508h, 0509h): die Seite gehoert dem Block nicht. Der
   Geraetespeicher einer Box, die hinten in einem SVGA-Modus laeuft, ist
   verborgen: Eintrag ohne P mit der Adresse, dpx_dev stellt ihn um */
#define HID(e)    (((e) & (PTE_HAS | PTE_U)) == PTE_U)
#define MAPPED(e) (((e) & (PTE_P | PTE_OWN)) == PTE_P || HID(e))
#define MERR(c)  do { AX_ = (c); f->r.eflags |= 1; return 0; } while (0)

/* nicht zugesagte Seiten der Box zaehlen (DPMI_MEMORY_LIMIT) */
static unsigned long unc(int t, long d)
{
    unsigned long __far *p;
    scratch_map(PG_LIN(dp_st[t]), 4095);
    p = MK_FP(SCRATCH, DP_UNC);
    *p += d;
    return *p;
}

/* n Seiten eines Blocks ab lp weg */
static void mb_drop(int t, unsigned long lp, unsigned long n)
{
    unsigned long i, z = 0, e;
    if (unc(t, 0)) {
        for (i = 0; i < n; i++) {
            e = v86_mem(VM_GET, t, lp + i, 0);
            if (!(e & PTE_HAS) || MAPPED(e))
                z++;
        }
        unc(t, -(long)z);
    }
    v86_mem(VM_UNMAP, t, lp, n);
}

/* Handle (hi:lo) -> Index, NDPM = keiner. 0501h meldet es in SI, 0504h in
   ESI: Programme mischen beides, daher gilt lo, wenn hi 0 ist. */
static unsigned mb_idx(int t, unsigned hi, unsigned lo)
{
    unsigned h = hi ? hi : lo;
    if (!h || h > NDPM || !DPM(t, h - 1).npg)
        return NDPM;
    return h - 1;
}

/* neuer Block -> 0 oder Fehler; at 0 = irgendwo */
static unsigned mb_new(int t, unsigned long at, unsigned long n, int com, unsigned *h)
{
    unsigned k;
    unsigned long lp;
    for (k = 0; k < NDPM && DPM(t, k).npg; k++)
        ;
    if (k == NDPM)
        return 0x8016;
    if (com && n > v86_mem(VM_ROOM, t, 0, 0))
        return 0x8013;
    lp = v86_mem(VM_GAP, t, n, at);
    if (!lp || (at && lp != at))
        return 0x8012;
    if (com) {
        if (!v86_mem(VM_RES, t, lp, n))
            return 0x8013;
    } else
        unc(t, n);
    DPM(t, k).lpg = lp;
    DPM(t, k).npg = n;
    v86_mem(VM_TLB, t, 0, 0);
    *h = k;
    return 0;
}

/* Block k auf n Seiten, neue Seiten zugesagt oder nicht -> 0/Fehler */
static unsigned mb_size(int t, unsigned k, unsigned long n, int com)
{
    unsigned long old = DPM(t, k).npg, from = DPM(t, k).lpg, lp, j, e;
    if (n <= old) {
        mb_drop(t, from + n, old - n);
        DPM(t, k).npg = n;
        return 0;
    }
    if (com && n - old > v86_mem(VM_ROOM, t, 0, 0))
        return 0x8013;
    /* neu anlegen, damit alle Seitentabellen da sind, dann umhaengen */
    if (!(lp = v86_mem(VM_GAP, t, n, 0)))
        return 0x8012;
    if (!v86_mem(VM_RES, t, lp, n))
        return 0x8013;
    v86_mem(VM_UNMAP, t, lp, com ? old : n);
    for (j = 0; j < old; j++) {
        e = v86_mem(VM_GET, t, from + j, 0);
        v86_mem(VM_SET, t, from + j, 0);
        v86_mem(VM_SET, t, lp + j, e);
    }
    if (!com)
        unc(t, n - old);
    DPM(t, k).lpg = lp;
    DPM(t, k).npg = n;
    v86_mem(VM_TLB, t, 0, 0);
    return 0;
}

static int wput(int t, unsigned long lin, unsigned v)
{
    unsigned i;
    unsigned long a;
    for (i = 0; i < 2; i++) {
        if (!(a = phys(t, lin + i, 1)))
            return 0;
        scratch_map(a & ~0xFFFUL, 4095);
        *(unsigned char __far *)MK_FP(SCRATCH, (unsigned)a & 0xFFF) =
            (unsigned char)(i ? v >> 8 : v);
    }
    return 1;
}

static void lput(int t, unsigned long lin, unsigned long v)
{
    wput(t, lin, (unsigned)v);
    wput(t, lin + 2, (unsigned)(v >> 16));
}

/* ---- DPMI 1.0: erweiterter Ausnahmerahmen (0210h-0213h), Geraete- und
   DOS-Speicher einblenden (0508h, 0509h), docs/DOSBOX.md "DPMI 1.0" ---- */
static unsigned long lget(int t, unsigned long lin)
{
    unsigned a = rb(t, lin) | (rb(t, lin + 1) << 8);
    unsigned b = rb(t, lin + 2) | (rb(t, lin + 3) << 8);
    return ((unsigned long)b << 16) | a;
}

/* Handler holen/setzen: Bit 0 Ausnahmen im Real Mode, Bit 1 setzen. Die
   Tabelle fuer das PM ist die von 0202h/0203h. Erst mit dem ersten Setzen
   bekommt das Programm den erweiterten Rahmen, sonst bleibt alles wie
   bei DPMI 0.9. */
static unsigned dpx_vec(struct v86_frame *f, int t)
{
    unsigned long __far *v;
    unsigned n = BX_ & 0xFF, is32 = (unsigned)v86_mem(VM_IS32, t, 0, 0);
    if (n > 31)
        MERR(0x8021);
    if ((AX_ & 2) && CX_ != dp_stub[t] && !v86_mem(VM_ISSEL, t, CX_, 0))
        MERR(0x8022);
    scratch_map(PG_LIN(dp_st[t]), 4095);
    v = MK_FP(SCRATCH, (AX_ & 1 ? DP_RXV : 1536) + n * 6);
    if (AX_ & 2) {
        v[0] = OFF(f->edx);
        *(unsigned short __far *)(v + 1) = CX_;
        dp_xf[t] |= XF_EXC;
    } else {
        CX_ = *(unsigned short __far *)(v + 1);
        f->edx = v[0];
    }
    return 0;
}

/* erweiterten Rahmen ab Stapel + 20h schreiben */
void __far dpx_put(struct v86_frame *f, int t, unsigned sp, unsigned long fl,
                   unsigned long cr2)
{
    unsigned short *sg = (unsigned short *)f;   /* ES, DS, darunter FS, GS */
    unsigned rm = (unsigned)(fl >> 17) & 1, i;
    unsigned long b = v86_selb(t, dp_exss[t]) + sp, x[14];
    if (v86_mem(VM_IS32, t, 0, 0)) {
        x[0] = DP_EXRX;
        x[1] = dp_stub[t];
    } else {
        x[0] = ((unsigned long)dp_stub[t] << 16) | DP_EXRX;
        x[1] = 0;
    }
    x[2] = f->vec == 1 && (fl & 0x100) ? 0x8000UL : f->err;  /* Einzelschritt */
    x[3] = f->r.eip;
    x[4] = f->r.cs & 0xFFFF;                    /* oben 0: im Programm,  */
    x[5] = fl;                                  /* wiederholbar          */
    x[6] = f->r.esp;
    x[7] = f->r.ss & 0xFFFF;
    x[8] = rm ? f->r.es & 0xFFFF : sg[0];
    x[9] = rm ? f->r.ds & 0xFFFF : sg[1];
    x[10] = rm ? f->r.fs & 0xFFFF : sg[-1];
    x[11] = rm ? f->r.gs & 0xFFFF : sg[-2];
    x[12] = x[13] = 0;
    if (f->vec == 14) {
        x[12] = cr2;
        if (cr2 < 0x40000000UL)                 /* nur der Teil der Box  */
            x[13] = v86_mem(VM_GET, t, cr2 >> 12, 0) & 0xFF;
    }
    for (i = 0; i < 14; i++)
        lput(t, b + 0x20 + i * 4, x[i]);
}

/* Zustand aus dem erweiterten Rahmen (fr = Anfang des alten) -> 0 weiter
   im PM, 2 im Real Mode, 1 ungueltig. EFLAGS roh, der Rufer prueft sie. */
int __far dpx_ret(struct v86_frame *f, int t, unsigned long fr)
{
    unsigned short *sg = (unsigned short *)f;
    unsigned long fl = lget(t, fr + 0x34);
    unsigned cs = (unsigned)lget(t, fr + 0x30), ss = (unsigned)lget(t, fr + 0x3C);
    unsigned i, s[4];
    int rm = (fl & 0x20000UL) != 0;
    for (i = 0; i < 4; i++) {                   /* ES, DS, FS, GS        */
        s[i] = (unsigned)lget(t, fr + 0x40 + i * 4);
        if (!rm && !v86_mem(VM_ISSEL, t, s[i], 0))
            s[i] = 0;
    }
    if (rm) {
        f->r.es = s[0];
        f->r.ds = s[1];
        f->r.fs = s[2];
        f->r.gs = s[3];
    } else {
        if (!v86_mem(VM_ISSEL, t, cs, 0) || !v86_mem(VM_ISSEL, t, ss, 0))
            return 1;
        sg[0] = s[0];
        sg[1] = s[1];
        sg[-1] = s[2];
        sg[-2] = s[3];
    }
    f->r.eip = lget(t, fr + 0x2C);
    f->r.cs = cs;
    f->r.eflags = fl;
    f->r.esp = lget(t, fr + 0x38);
    f->r.ss = ss;
    return rm ? 2 : 0;
}

/* Darf ein Programm n Seiten ab pp als Geraet sehen? Nie RAM, nie APIC und
   BIOS (ab FEC00000h), nie die Register von Karten, die Treiber des Kernels
   bedienen: Platten, Netz, Bruecken, System, USB. Laengen der PCI-Bereiche
   sind nicht bekannt (Messen hiesse Schreiben): es zaehlt der naechste
   Anfang darunter und jeder im Bereich. */
static int dev_ok(unsigned long pp, unsigned long n)
{
    struct fapi_pcidev d;
    unsigned i, r, bad, own = 0;
    unsigned long v, best = 0;
    if (pp < mem_top_pg() || pp >= 0xFEC00UL || n > 0xFEC00UL - pp)
        return 0;
    for (i = 0; !pci_info(i, &d); i++) {
        if ((unsigned)(pci_read(d.loc, 0x0C) >> 16) & 0x7F)
            continue;                           /* PCI-PCI-Bruecke       */
        bad = d.cls == 1 || d.cls == 2 || d.cls == 6 || d.cls == 8 || d.cls == 12;
        for (r = 0x10; r <= 0x24; r += 4) {
            v = pci_read(d.loc, r);
            if ((v & 1) || !(v & ~15UL))
                continue;
            if ((v & 6) == 4)                   /* 64 Bit: obere Haelfte */
                r += 4;
            v >>= 12;
            if (v > pp) {
                if (v - pp < n && bad)
                    return 0;
            } else if (v >= best) {
                best = v;
                own = bad;
            }
        }
    }
    return !own;
}

/* 0508h/0509h: ECX Seiten ab EDX in Block ESI ab EBX -> 0 oder Fehler */
static unsigned dpx_map(struct v86_frame *f, int t)
{
    unsigned k = mb_idx(t, (unsigned)(f->esi >> 16), SI_), dev = AX_ == 0x0508;
    unsigned long lp = f->ebx >> 12, pp = f->edx >> 12, n = f->ecx, i, e, o;
    if (k == NDPM)
        return 0x8023;
    if ((((unsigned)f->ebx | (unsigned)f->edx) & 0xFFF) || lp > DPM(t, k).npg ||
        n > DPM(t, k).npg - lp)
        return 0x8025;
    if (!n)
        return 0;
    if (dev) {
        if (!dev_ok(pp, n))
            return 0x8003;
    } else {
        if (pp >= 0xA0 || n > 0xA0 - pp)        /* nur Speicher der Box  */
            return 0x8003;
        dp_xf[t] |= XF_PIN;
        for (i = 0; i < n; i++) {               /* da haben und festhalten */
            while (!((e = v86_mem(VM_GET, t, pp + i, 0)) & PTE_P))
                if (!swap_need(t, pp + i))
                    return 0x8013;
            v86_mem(VM_SET, t, pp + i, e | PTE_LAZY);
        }
    }
    lp += DPM(t, k).lpg;
    if (dev)                    /* vorn: auch wenn es unterwegs scheitert */
        dp_xf[t] |= XF_DEV;
    for (i = 0; i < n; i++) {
        o = v86_mem(VM_GET, t, lp + i, 0);
        if ((o & PTE_HAS) && !MAPPED(o)) {      /* zaehlt jetzt als nicht */
            v86_mem(VM_UNMAP, t, lp + i, 1);    /* zugesagt              */
            unc(t, 1);
        }
        if (dev)                                /* ohne Cache ab 486     */
            e = PG_LIN(pp + i) | PTE_P | PTE_W | PTE_U | (cpu_486 ? 0x10 : 0);
        else
            e = (v86_mem(VM_GET, t, pp + i, 0) & (~0xFFFUL | PTE_W)) | PTE_P | PTE_U;
        if (!v86_mem(VM_SET, t, lp + i, e)) {
            v86_mem(VM_TLB, t, 0, 0);
            return 0x8013;
        }
    }
    if (dev)
        v86_mem(VM_SV, t, 0, 0);                /* laeuft sie hinten?    */
    v86_mem(VM_TLB, t, 0, 0);
    return 0;
}

/* Box geht in einem SVGA-Modus nach hinten (bg 1) oder kommt vor: ihren
   Geraetespeicher aus 0508h verbergen bzw. wieder zeigen. Ein Zugriff
   dazwischen wartet, bis sie vorn ist (vga_pf). */
void __far dpx_dev(int t, int bg)
{
    unsigned k;
    unsigned long i, e;
    for (k = 0; k < NDPM; k++)
        for (i = 0; i < DPM(t, k).npg; i++) {
            e = v86_mem(VM_GET, t, DPM(t, k).lpg + i, 0);
            if (bg ? (e & (PTE_P | PTE_OWN)) == PTE_P && (e >> 12) >= mem_top_pg() : HID(e))
                v86_mem(VM_SET, t, DPM(t, k).lpg + i, bg ? e & ~PTE_P : e | PTE_P);
        }
}

int __far dpx_hid(int t, unsigned long lp)
{
    unsigned long e;
    if (!(dp_xf[t] & XF_DEV) || lp >= 0x40000UL)
        return 0;
    e = v86_mem(VM_GET, t, lp, 0);
    return HID(e);
}

/* letztes DPMI-Programm fertig: Seiten aus 0509h duerfen wieder hinaus */
void __far dpx_end(int t)
{
    unsigned i;
    unsigned long e;
    for (i = 0; i < 0xA0; i++) {
        e = v86_mem(VM_GET, t, i, 0);
        if ((e & (PTE_P | PTE_LAZY)) == (PTE_P | PTE_LAZY))
            v86_mem(VM_SET, t, i, e & ~PTE_LAZY);
    }
}

unsigned __far dpm31(struct v86_frame *f, int t)
{
    unsigned short *sg = (unsigned short *)f;   /* ES, DS                */
    unsigned long n, lp, e, w, room, at;
    unsigned k, r, i;

    if (AX_ == 0x0401) {                        /* Faehigkeiten          */
        at = v86_selb(t, sg[0]) + (v86_mem(VM_IS32, t, 0, 0) ? f->edi : DI_);
        for (i = 0; i < 128; i += 2)
            wput(t, at + i, 0);
        wput(t, at, 0x0006);                    /* Wirt 6.x              */
        lput(t, at + 2, 0x442D5441UL);          /* "AT-DOS"              */
        wput(t, at + 6, 0x534F);
        AX_ = 0x003F;                           /* A/D-Bits, Ausnahmen   */
        CX_ = DX_ = 0;                          /* wiederholbar, 0508h,  */
        return 0;                               /* 0509h, genullt,       */
    }                                           /* Schreibschutz         */
    if (AX_ >= 0x0210 && AX_ <= 0x0213)
        return dpx_vec(f, t);
    if (AX_ == 0x0508 || AX_ == 0x0509) {
        if ((r = dpx_map(f, t)) != 0)
            MERR(r);
        return 0;
    }
    if (AX_ == 0x0501 || AX_ == 0x0503) {
        n = ((((unsigned long)BX_ << 16) | CX_) + 4095) >> 12;
        if (!n)
            MERR(0x8021);
        if (AX_ == 0x0501)
            r = mb_new(t, 0, n, 1, &k);
        else if ((k = mb_idx(t, SI_, DI_)) == NDPM)
            MERR(0x8023);
        else
            r = mb_size(t, k, n, 1);
        if (r)
            MERR(r);
        n = DPM(t, k).lpg << 12;
        BX_ = (unsigned)(n >> 16);
        CX_ = (unsigned)n;
        SI_ = k + 1;
        DI_ = 0;
        return 0;
    }
    if (AX_ == 0x0502) {                        /* freigeben             */
        if ((k = mb_idx(t, SI_, DI_)) == NDPM)
            MERR(0x8023);
        mb_drop(t, DPM(t, k).lpg, DPM(t, k).npg);
        DPM(t, k).npg = 0;
        return 0;
    }
    if (AX_ == 0x0504) {                        /* EBX Adresse, ECX Groesse */
        if (f->ebx & 0xFFF)                     /* EDX Bit 0: zugesagt   */
            MERR(0x8025);
        if (!f->ecx || f->ecx > 0xFFFFF000UL)
            MERR(0x8021);
        if ((r = mb_new(t, f->ebx >> 12, (f->ecx + 4095) >> 12, DX_ & 1, &k)) != 0)
            MERR(r);
        f->ebx = DPM(t, k).lpg << 12;
        f->esi = k + 1;
        return 0;
    }
    if (AX_ >= 0x0505 && AX_ <= 0x0507) {
        if ((k = mb_idx(t, (unsigned)(f->esi >> 16), SI_)) == NDPM)
            MERR(0x8023);
        if (AX_ == 0x0505) {                    /* ECX Groesse, EDX wie oben */
            unsigned long o = DPM(t, k).lpg << 12, m = DPM(t, k).npg << 12;
            unsigned long c = f->ecx, d = f->edx, a = f->eax;
            if (!f->ecx || f->ecx > 0xFFFFF000UL)
                MERR(0x8021);
            if ((r = mb_size(t, k, (f->ecx + 4095) >> 12, DX_ & 1)) != 0)
                MERR(r);
            lp = DPM(t, k).lpg << 12;
            if ((d & 2) && lp != o) {           /* DI Selektoren ab ES:EBX */
                at = v86_selb(t, sg[0]) + f->ebx;
                for (i = 0; i < DI_; i++) {
                    r = rb(t, at + i * 2UL) | (rb(t, at + i * 2UL + 1) << 8);
                    w = v86_selb(t, r);
                    if (w < o || w - o >= m)
                        continue;
                    w += lp - o;                /* Basis nachziehen      */
                    BX_ = r;
                    CX_ = (unsigned)(w >> 16);
                    DX_ = (unsigned)w;
                    AX_ = 0x0007;
                    v86_dp31(f, t);
                }
            }
            f->eax = a;
            f->ecx = c;
            f->edx = d;
            f->r.eflags &= ~1UL;
            f->ebx = lp;
            f->esi = k + 1;
            return 0;
        }
        /* 0506h/0507h: Attribute von ECX Seiten ab EBX im Block, ein Wort
           je Seite ab ES:EDX: Bits 0-2 Art (0 nicht zugesagt, 1 zugesagt,
           3 nur Attribute), 3 beschreibbar, 4 Bits 5/6 (benutzt,
           geschrieben, wie im Seiteneintrag) gelten */
        lp = f->ebx >> 12;
        if (lp >= DPM(t, k).npg || f->ecx > DPM(t, k).npg - lp)
            MERR(0x8025);
        lp += DPM(t, k).lpg;
        at = v86_selb(t, sg[0]) + f->edx;
        room = AX_ == 0x0507 ? v86_mem(VM_ROOM, t, 0, 0) : 0;
        r = 0;
        for (n = 0; n < f->ecx; n++) {
            e = v86_mem(VM_GET, t, lp + n, 0);
            if (AX_ == 0x0506) {
                w = 0;
                if (e)
                    w = (MAPPED(e) ? 2 : 1) | ((e & PTE_W) << 2);
                if (e & PTE_P)
                    w |= 0x10 | (e & PTE_AD);
                if (!wput(t, at + n * 2, (unsigned)w)) {
                    r = 0x8022;
                    break;
                }
                continue;
            }
            w = rb(t, at + n * 2) | ((unsigned long)rb(t, at + n * 2 + 1) << 8);
            i = (unsigned)w & 7;
            if (i < 2 && MAPPED(e)) {           /* war nur eingeblendet  */
                v86_mem(VM_SET, t, lp + n, 0);
                e = 0;
            }
            if (i == 0) {
                if (e & PTE_HAS) {
                    v86_mem(VM_UNMAP, t, lp + n, 1);
                    unc(t, 1);
                    room++;
                }
                continue;
            }
            if (i == 1 && !(e & PTE_HAS)) {
                if (!room) {
                    r = 0x8013;
                    break;
                }
                if (!v86_mem(VM_RES, t, lp + n, 1)) {
                    r = 0x8013;
                    break;
                }
                room--;
                unc(t, -1);
                e = PTE_W | MLAZY;
            } else if (i != 1 && i != 3) {
                r = 0x8021;
                break;
            } else if (!e) {
                r = 0x8002;
                break;
            } else {                            /* swap_out kann e geaendert haben */
                e = v86_mem(VM_GET, t, lp + n, 0);
            }
            e = (e & ~PTE_W) | ((w & 8) >> 2);
            if ((w & 0x10) && (e & PTE_P))
                e = (e & ~PTE_AD) | (w & PTE_AD);
            v86_mem(VM_SET, t, lp + n, e);
        }
        if (AX_ == 0x0507)
            v86_mem(VM_TLB, t, 0, 0);
        if (r) {
            f->ecx = n;                         /* so viele erledigt     */
            MERR(r);
        }
        return 0;
    }
    if (AX_ == 0x050A) {                        /* Block: Groesse, Adresse */
        if ((k = mb_idx(t, SI_, DI_)) == NDPM)
            MERR(0x8023);
        n = DPM(t, k).npg << 12;
        lp = DPM(t, k).lpg << 12;
        SI_ = (unsigned)(n >> 16);
        DI_ = (unsigned)n;
        BX_ = (unsigned)(lp >> 16);
        CX_ = (unsigned)lp;
        return 0;
    }
    if (AX_ == 0x050B) {                        /* Speicher in Byte      */
        at = v86_selb(t, sg[0]) + (v86_mem(VM_IS32, t, 0, 0) ? f->edi : DI_);
        room = v86_mem(VM_ROOM, t, 0, 0);
        if (room > 0x3C000UL)
            room = 0x3C000UL;                   /* wie 0500h             */
        w = 0;
        for (k = 0; k < NDPM; k++)
            w += DPM(t, k).npg;
        w -= unc(t, 0);
        w <<= 12;
        room <<= 12;
        for (i = 0; i < 128; i += 4)
            lput(t, at + i, i == 8 || i == 0x10 || i == 0x18 || i == 0x28 ? room :
                 i < 0x18 ? w : i == 0x24 ? 0x3FFFFFFFUL :
                 i == 0x2C || i == 0x30 ? 4096UL : 0UL);
        return 0;
    }
    MERR(0x8001);                               /* nicht unterstuetzt    */
}

/* ---- aus v86.c hierher (6.8, KTEXT3 ist voll) ---- */
/* Schreiben auf die Stummelseite F0000h (bei echter Hardware ROM):
   verpufft wie beim ROM.  Den Befehl bei CS:IP decodieren und ueber-
   springen (RAM-Proben im oberen Speicher, z. B. CheckIt: 55AAh nach
   F000:0000 schreiben und zuruecklesen).  -> 1 uebersprungen */
int __far rom_skip(struct v86_frame *f, int t, unsigned long a)
{
    unsigned long c = (f->r.cs & 0xFFFF) << 4;
    unsigned ip = (unsigned)f->r.eip, i, m, md, rm;
    unsigned char op, o32 = 0, a32 = 0, rep = 0, imm = 0, mod = 1;
    if ((f->err & 7) != 7 || (unsigned)(a >> 12) != 0xF0)
        return 0;
    for (i = 0; i < 15; i++) {
        op = (unsigned char)rb(t, c + (unsigned)(ip + i));
        if (op == 0x66) o32 = 1;
        else if (op == 0x67) a32 = 1;
        else if (op == 0xF2 || op == 0xF3) rep = 1;
        else if (op != 0xF0 && op != 0x26 && op != 0x2E && op != 0x36 &&
                 op != 0x3E && op != 0x64 && op != 0x65)
            break;
    }
    ip += i + 1;
    if (op == 0xA4 || op == 0xA5 || op == 0xAA || op == 0xAB) {  /* MOVS/STOS */
        unsigned long n = rep ? (a32 ? f->ecx : (f->ecx & 0xFFFF)) : 1, d;
        d = n << (op & 1 ? (o32 ? 2 : 1) : 0);   /* ohne __U4M */
        if (f->r.eflags & 0x400)
            d = 0 - d;
        if (a32) {
            f->edi += d;
            if (op < 0xAA) f->esi += d;
        } else {
            f->edi = (f->edi & 0xFFFF0000UL) | ((unsigned)f->edi + (unsigned)d);
            if (op < 0xAA)
                f->esi = (f->esi & 0xFFFF0000UL) | ((unsigned)f->esi + (unsigned)d);
        }
        if (rep)
            f->ecx = a32 ? 0 : f->ecx & 0xFFFF0000UL;
        f->r.eip = ip;
        return 1;
    }
    if (op == 0x0F) {                   /* SETcc, BTS/BTR/BTC, SHLD/SHRD */
        op = (unsigned char)rb(t, c + (unsigned)(ip++));
        if (op == 0xA4 || op == 0xAC || op == 0xBA)
            imm = 1;
        else if (!((op >= 0x90 && op <= 0x9F) || op == 0xA5 || op == 0xAD ||
                   op == 0xAB || op == 0xB3 || op == 0xBB))
            return 0;
    } else if (op < 0x40 && (op & 7) < 4)
        ;                               /* ALU r/m, reg               */
    else if (op == 0x80 || op == 0x83 || op == 0xC0 || op == 0xC1 || op == 0xC6)
        imm = 1;
    else if (op == 0x81 || op == 0xC7)
        imm = o32 ? 4 : 2;
    else if (op == 0x86 || op == 0x87 || op == 0x88 || op == 0x89 ||
             op == 0x8C || op == 0x8F || (op >= 0xD0 && op <= 0xD3) ||
             op == 0xFE || op == 0xFF || (op >= 0xD8 && op <= 0xDF))
        ;
    else if (op == 0xF6 || op == 0xF7) {
        if (!((unsigned char)rb(t, c + (unsigned)(ip)) & 0x30))      /* TEST mit Wert (schreibt nicht) */
            return 0;
    } else if (op == 0xA2 || op == 0xA3) {  /* MOV moffs, AL/AX          */
        mod = 0;
        imm = a32 ? 4 : 2;
    } else
        return 0;
    if (mod) {
        m = (unsigned char)rb(t, c + (unsigned)(ip++));
        md = m >> 6;
        rm = m & 7;
        if (md == 3)
            return 0;
        if (a32) {
            if (rm == 4 && ((unsigned char)rb(t, c + (unsigned)(ip++)) & 7) == 5 && md == 0)
                ip += 4;
            if (md == 0 && rm == 5) ip += 4;
            else if (md == 1) ip++;
            else if (md == 2) ip += 4;
        } else {
            if (md == 0 && rm == 6) ip += 2;
            else if (md == 1) ip++;
            else if (md == 2) ip += 2;
        }
    }
    f->r.eip = ip + imm;
    return 1;
}

/* 1, 2 oder 4 Byte ab lin */
static unsigned long lrd(int t, unsigned long lin, unsigned n)
{
    unsigned long v = 0;
    while (n--)
        v = (v << 8) | rb(t, lin + n);
    return v;
}

/* Selektor 40h aus dem Speicher: LES/LDS/LSS/LFS/LGS r,m und MOV
   Sreg,m16 (KRNL286 von Windows 3.1 holt Zeiger 0040:xxxx). lin zeigt
   auf den Befehl; s4 = sein Selektor in v86.c -> 1 erledigt */
static int sel40m(struct v86_frame *f, int t, unsigned long lin, unsigned *s4)
{
    unsigned short *sg = (unsigned short *)f;
    unsigned o32 = (v86_mem(VM_FL, t, (unsigned)f->r.cs, 0) & 0x40) ? 1 : 0;
    unsigned a32 = o32, i = 0, sego = 9, md, rm, reg, sr, k;
    unsigned char op, m;
    unsigned long ea = 0, off, sel;
    for (;; i++) {                              /* Praefixe              */
        op = (unsigned char)lrd(t, lin + i, 1);
        if (op == 0x66) o32 ^= 1;
        else if (op == 0x67) a32 ^= 1;
        else if (op == 0x26) sego = 0;
        else if (op == 0x2E) sego = 1;
        else if (op == 0x36) sego = 2;
        else if (op == 0x3E) sego = 3;
        else if (op == 0x64) sego = 4;
        else if (op == 0x65) sego = 5;
        else break;
        if (i > 6)
            return 0;
    }
    i++;
    if (op == 0x0F) {
        op = (unsigned char)lrd(t, lin + i++, 1);
        sr = op == 0xB2 ? 2 : op == 0xB4 ? 4 : op == 0xB5 ? 5 : 9;
    } else
        sr = op == 0xC4 ? 0 : op == 0xC5 ? 3 : op == 0x8E ? 8 : 9;
    if (sr == 9)
        return 0;
    m = (unsigned char)lrd(t, lin + i++, 1);
    md = m >> 6;
    rm = m & 7;
    reg = (m >> 3) & 7;
    if (md == 3)
        return 0;
    if (sr == 8) {                              /* MOV Sreg,m16          */
        sr = reg;
        if (sr == 1 || sr > 5)
            return 0;
    }
    if (a32) {                                  /* 32 Bit: ohne SIB      */
        if (rm == 4)
            return 0;
        if (md == 0 && rm == 5) {
            ea = lrd(t, lin + i, 4);
            i += 4;
        } else {
            ea = *(&f->edi + (7 - rm));
            if (rm == 5 && sego == 9) sego = 2;
            if (md == 1) { k = (unsigned)lrd(t, lin + i++, 1); ea += (unsigned long)(long)(signed char)k; }
            else if (md == 2) { ea += lrd(t, lin + i, 4); i += 4; }
        }
    } else {
        static const unsigned char r1[8] = { 3, 3, 5, 5, 6, 7, 5, 3 };  /* BX BX BP BP SI DI BP BX */
        unsigned v;
        if (md == 0 && rm == 6) {
            v = (unsigned)lrd(t, lin + i, 2);
            i += 2;
        } else {
            v = (unsigned)*(&f->edi + (7 - r1[rm]));
            if (rm < 4)
                v += (unsigned)*(&f->edi + (7 - (rm & 1 ? 7 : 6)));
            if ((rm == 2 || rm == 3 || rm == 6) && sego == 9)
                sego = 2;
            if (md == 1) v += (unsigned)(int)(signed char)lrd(t, lin + i++, 1);
            else if (md == 2) { v += (unsigned)lrd(t, lin + i, 2); i += 2; }
        }
        ea = v;
    }
    if (sego == 9) sego = 3;
    k = sego == 0 ? sg[0] : sego == 1 ? (unsigned)f->r.cs : sego == 2 ? (unsigned)f->r.ss :
        sego == 3 ? sg[1] : sego == 4 ? sg[-1] : sg[-2];
    ea += v86_selb(t, k);
    if (op == 0x8E) {
        sel = lrd(t, ea, 2);
        off = 0;
    } else {
        off = lrd(t, ea, o32 ? 4 : 2);
        sel = lrd(t, ea + (o32 ? 4 : 2), 2);
    }
    if ((sel & 0xFFFC) != 0x40)
        return 0;
    if (!*s4) {
        if ((*s4 = (unsigned)v86_mem(VM_BLK, t, 0x400, 0x10000UL)) == 0)
            return 0;
    }
    if (op != 0x8E) {                           /* Offset ins Register   */
        unsigned long *r = &f->edi + (7 - reg);
        *r = o32 ? off : (*r & 0xFFFF0000UL) | (unsigned)off;
    }
    if (sr == 0) sg[0] = *s4;
    else if (sr == 3) sg[1] = *s4;
    else if (sr == 2) f->r.ss = *s4;
    else if (sr == 4) sg[-1] = *s4;
    else sg[-2] = *s4;
    f->r.eip += i;
    return 1;
}

/* Selektor 40h (BIOS-Datenbereich) wie Windows/DOSEMU: DOS/4GW laedt ihn
   in seinem 16-Bit-Teil (push 40h; pop es; mov al,[es:6Ch] - Sam & Max
   CD beim Start). Bei uns ist GDT 40h ein Kernelfenster -> #GP mit
   Fehlercode 40h. POP ES/DS/FS/GS und MOV Sreg,r16 laden statt dessen
   einen LDT-Eintrag mit Basis 400h, Grenze FFFFh. -> 1 erledigt */
int __far sel40(struct v86_frame *f, int t, unsigned long lin, unsigned char op,
                unsigned *s4)
{
    unsigned short *sg = (unsigned short *)f;  /* [0] ES [1] DS, darunter FS, GS */
    unsigned o32 = (v86_mem(VM_FL, t, (unsigned)f->r.cs, 0) & 0x40) ? 1 : 0, len = 1, r;
    unsigned s32 = (v86_mem(VM_FL, t, (unsigned)f->r.ss, 0) & 0x40) ? 1 : 0;
    if (op == 0x66) {
        o32 ^= 1;
        op = (unsigned char)lrd(t, lin + 1, 1);
        len = 2;
    }
    if (op == 0x07) r = 0;
    else if (op == 0x1F) r = 3;
    else if (op == 0x0F) {
        op = (unsigned char)lrd(t, lin + len, 1);
        len++;
        if (op == 0xA1) r = 4;
        else if (op == 0xA9) r = 5;
        else if (op == 0xB2 || op == 0xB4 || op == 0xB5)
            return sel40m(f, t, lin, s4);
        else return 0;
    } else if (op == 0x8E) {
        op = (unsigned char)lrd(t, lin + len, 1);
        len++;
        if ((op & 0xC0) != 0xC0)                /* aus dem Speicher       */
            return sel40m(f, t, lin, s4);
        r = (op >> 3) & 7;
        if (r != 0 && r != 3 && r != 4 && r != 5)
            return 0;
        o32 = 2;                                /* kein POP              */
    } else if (op == 0xC4 || op == 0xC5) {      /* LES/LDS r,m (Windows: */
        return sel40m(f, t, lin, s4);            /* Zeiger 0040:xxxx)     */
    } else
        return 0;
    if (!*s4) {
        if ((*s4 = (unsigned)v86_mem(VM_BLK, t, 0x400, 0x10000UL)) == 0)
            return 0;
    }
    if (o32 != 2) {                             /* POP: Stapel weiter    */
        if (s32)
            f->r.esp += o32 ? 4 : 2;
        else
            f->r.esp = (f->r.esp & 0xFFFF0000UL) | (unsigned)((unsigned)f->r.esp + (o32 ? 4 : 2));
    }
    if (r == 0) sg[0] = *s4;
    else if (r == 3) sg[1] = *s4;
    else if (r == 4) sg[-1] = *s4;
    else sg[-2] = *s4;
    f->r.eip += len;
    return 1;
}
