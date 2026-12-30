/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: INT 21h aus dem Protected Mode
 *
 * Wie kernel/dosx.c der 6.x (dort steht, warum): Zeiger sind Selektoren, die Daten
 * laufen ueber einen Puffer unter 1 MB. dosx_in vor dem Wechsel in den Real Mode,
 * dosx_out danach. Hier liegt alles im selben Adressraum, kopiert wird direkt. */
#include "dpmi.h"

/* Art der Nachbereitung */
enum { K_RAW, K_BUF, K_RD, K_WR, K_FIND, K_ESBX, K_DSBX, K_DSSI, K_BXSEL, K_AXSEL, K_BLK };

#define F_BX    1                       /* BX des Programms zurueck */
#define F_SI    2                       /* SI aus dem Real Mode behalten */
#define F_ASZ   4                       /* A bzw. B ist eine Zeichenkette */
#define F_BSZ   8
#define F_SIREL 16                      /* SI um das Gelesene weiter (29h) */
#define F_DX    32                      /* DX ist ein Ergebnis */
#define BUFA    DXBUF
#define BUFB    (DXBUF + 0x800)

/* Darf man dort lesen und schreiben? Bytes bis zum Ende, 0 = nein */
static u32 room(u32 a)
{
    struct host *h;
    unsigned k;
    if (a < NK_VCPU_MEM)
        return NK_VCPU_MEM - a;
    for (h = H; h; h = h->up)
        for (k = 0; k < NBLK; k++)
            if (a - h->b[k].at < h->b[k].len) {
                a -= h->b[k].at;
                if (!h->b[k].map)
                    return h->b[k].len - a;
                return h->b[k].map[a >> 12] ? 4096 - (a & 4095) : 0;
            }
    return 0;
}
static u32 lcopy(u32 d, u32 s, u32 n)
{
    u32 k, got;
    for (got = 0; got < n; got += k) {
        k = n - got;
        if (k > room(s + got))
            k = room(s + got);
        if (k > room(d + got))
            k = room(d + got);
        if (!k)
            break;
        mem_copy(d + got, s + got, k);
    }
    return got;
}
static u8 rb(u32 a) { return room(a) ? L8(a) : 0; }
static u16 rw(u32 a) { return (u16)(rb(a) | rb(a + 1) << 8); }

/* Name (hoechstens 260 Zeichen) in den Puffer */
static void sz_in(u32 d, u32 s) { L8(d + lcopy(d, s, 260)) = 0; }
static void sz_out(u32 d, u32 s, u32 max)
{
    u32 n = 0;
    while (n < max && L8(s + n))
        n++;
    lcopy(d, s, n < max ? n + 1 : max);
}

/* naechstes Stueck von 3Fh/40h */
static void chunk(u32 buf, struct dx *x)
{
    x->n = x->rest > DXBUFSZ ? DXBUFSZ : (u16)x->rest;
    AX = x->ax;
    CX = x->n;
    DX = BUFA;
    if (x->kind == K_WR)
        lcopy(buf, x->ua + x->done, x->n);
}

/* --- 48h, 49h, 4Ah: Speicher oberhalb von 1 MB --------------------------- */

static int xm_err(u32 max)              /* (E)BX = groesster Block */
{
    AX = 8;
    if (H->is32 && cpu->ebx >> 16)
        cpu->ebx = max;
    else
        BX = max > 0xF000 ? 0xF000 : (u16)max;
    cpu->eflags |= FL_CF;
    return 1;
}
static int xm_new(void)
{
    u32 p = OFF(ebx), s;
    unsigned k;
    if (p == 0xFFFF || p > 0xFFFFFF)    /* Frage nach dem groessten */
        return mb_room() ? xm_err(mb_room() >> 4) : 0;
    if (!p)
        p = 1;
    if (mb_new(0, p << 4, 1, &k))
        return 0;
    s = blk_sel(H->b[k].at, p << 4);
    if (!s) {
        mb_drop(k);
        return xm_err(0);
    }
    AX = (u16)s;
    cpu->eflags &= ~FL_CF;
    return 1;
}
static void gone(u32 *s) { if (*s & 4 && !sel_ok(*s)) *s = 0; }

static int xm_set(struct dctx *c)
{
    u32 s = SR(c, es) & 0xFFFF, b = dpmi_base(s), p = OFF(ebx), l, i, o = 1, m = 1;
    unsigned k;
    if (!s || b & 0xFFF)
        return 0;
    for (k = 0; k < NBLK && (!H->b[k].len || H->b[k].at != b); k++)
        ;
    if (k == NBLK)
        return 0;
    if (AH == 0x49) {
        blk_free(s);
        mb_drop(k);
        gone(&SR(c, es)); gone(&SR(c, ds)); gone(&SR(c, fs)); gone(&SR(c, gs));
        cpu->eflags &= ~FL_CF;
        return 1;
    }
    if (!p)
        p = 1;
    if (!H->is32) {                     /* Selektoren je 64 KB */
        o = ((H->b[k].len - 1) >> 16) + 1;
        m = ((p - 1) >> 12) + 1;
        if (m > o)                      /* dahinter liegen andere */
            return xm_err(o << 12);
    }
    if (p > 0xFFFFFF || mb_size(k, p << 4, 1))
        return xm_err((H->b[k].len + mb_room()) >> 4);
    b = H->b[k].at;
    l = p << 4;
    for (i = 0; i < o; i++, s += 8, b += 0x10000, l -= 0x10000) {
        if (i >= m) {
            sel_lim(s, 1);              /* blk_free gibt genau einen frei */
            blk_free(s);
            continue;
        }
        sel_base(s, b);
        sel_lim(s, !i || l < 0x10000 ? l : 0x10000);
    }
    cpu->eflags &= ~FL_CF;
    return 1;
}

/* ------------------------------------------------------------------------ */

int dosx_in(struct dctx *c)
{
    u32 es = dpmi_base(SR(c, es)), ds = dpmi_base(SR(c, ds));
    u32 buf = ((u32)H->rmseg << 4) + BUFA, bufb = buf + 0x800;
    u32 dsdx = ds + OFF(edx), dssi = ds + OFF(esi), esdi = es + OFF(edi), l, i;
    struct dx *x = &c->x;

    memset(x, 0, sizeof *x);
    x->ax = AX;
    switch (AH) {
    case 0x09:                          /* Text bis '$' */
        L8(buf + lcopy(buf, dsdx, DXBUFSZ - 1)) = '$';
        DX = BUFA;
        x->kind = K_BUF;
        break;
    case 0x0A:                          /* Zeile eingeben */
        x->na = rb(dsdx) + 2;
        lcopy(buf, dsdx, x->na);
        x->ua = dsdx;
        DX = BUFA;
        x->kind = K_BUF;
        break;
    case 0x1A:                          /* DTA setzen, holen */
        H->dta_off = OFF(edx);
        H->dta_sel = (u16)SR(c, ds);
        return 1;
    case 0x2F:
        if (H->is32)
            cpu->ebx = H->dta_off;
        else
            BX = (u16)H->dta_off;
        SR(c, es) = H->dta_sel;
        return 1;
    case 0x25:                          /* Vektor des Protected Mode */
        l = cpu->eflags;
        i = BX;
        BL = AL;
        es = CX;
        CX = (u16)SR(c, ds);
        AX = 0x0205;
        dp31();
        cpu->eflags = l;
        AX = x->ax;
        BX = (u16)i;
        CX = (u16)es;
        return 1;
    case 0x35:
        SR(c, es) = H->pv[AL].sel;
        if (H->is32)
            cpu->ebx = H->pv[AL].off;
        else
            BX = (u16)H->pv[AL].off;
        return 1;
    case 0x1B: case 0x1C: case 0x1F: case 0x32:
        x->kind = K_DSBX;
        x->fl = F_DX;
        break;
    case 0x34: case 0x52:
        x->kind = K_ESBX;
        break;
    case 0x26: case 0x55:               /* neuer PSP */
        DX = (u16)(dpmi_base(DX) >> 4);
        x->kind = K_BUF;
        break;
    case 0x29:                          /* Name -> FCB */
        lcopy(buf, dssi, 128);
        lcopy(bufb, esdi, 37);
        x->ub = esdi;
        x->nb = 37;
        SI = BUFA;
        DI = BUFB;
        x->kind = K_BUF;
        x->fl = F_SIREL;
        break;
    case 0x38:
        x->kind = K_BUF;
        if (DX == 0xFFFF)               /* Land setzen */
            break;
        x->ua = dsdx;
        x->na = 34;
        DX = BUFA;
        break;
    case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D:
    case 0x41: case 0x43: case 0x5B:    /* Name DS:DX */
        sz_in(buf, dsdx);
        DX = BUFA;
        x->kind = K_BUF;
        break;
    case 0x5A:                          /* Name hin und zurueck */
        sz_in(buf, dsdx);
        DX = BUFA;
        x->kind = K_BUF;
        x->fl = F_ASZ;
        x->ua = dsdx;
        x->na = 260;
        break;
    case 0x3F: case 0x40:
        x->rest = H->is32 ? cpu->ecx : CX;
        if (!H->is32 && dsdx + x->rest <= 0x100000 && x->rest <= 0xFFF0) {
            cpu->ds = dsdx >> 4;        /* schon unter 1 MB */
            DX = (u16)(dsdx & 15);
            x->kind = K_BUF;
            break;
        }
        x->kind = AH == 0x3F ? K_RD : K_WR;
        x->ua = dsdx;
        chunk(buf, x);
        break;
    case 0x44:                          /* IOCTL */
        if (AL >= 2 && AL <= 5) {
            x->n = CX > DXBUFSZ ? DXBUFSZ : CX;
            CX = x->n;
            if (AL & 1)
                lcopy(buf, dsdx, x->n);
            else
                x->na = x->n;
        } else if (AL == 0x0C || AL == 0x0D)
            x->na = (u16)lcopy(buf, dsdx, 256);     /* hin und zurueck: der */
        else                                        /* Rest bleibt gleich */
            break;
        x->ua = dsdx;
        DX = BUFA;
        x->kind = K_BUF;
        break;
    case 0x47:
        x->ua = dssi;
        x->na = 64;
        x->fl = F_ASZ;
        SI = BUFA;
        x->kind = K_BUF;
        break;
    case 0x48:
        if (xm_new())
            return 1;
        x->kind = K_AXSEL;              /* sonst unter 1 MB */
        break;
    case 0x49: case 0x4A:
        if (xm_set(c))
            return 1;
        cpu->es = es >> 4;
        x->kind = K_BLK;
        break;
    case 0x4B:                          /* Programm starten */
        l = es + OFF(ebx);
        sz_in(buf, dsdx);
        lcopy(bufb, l, 14);
        i = L16(bufb);
        if (AL == 3) {                  /* Overlay: Segment, Relokation */
            L16(bufb) = (u16)(dpmi_base(i) >> 4);
            L16(bufb + 2) = (u16)(dpmi_base(L16(bufb + 2)) >> 4);
        } else {
            u32 p;
            if (H->is32) {
                /* Umgebung, zwei Fuellbytes, 48-Bit-Zeiger - oder (Microsofts
                 * DOSX32) gleich der 48-Bit-Zeiger auf die Befehlszeile und
                 * immer die Umgebung im PSP */
                p = l + 4;
                if (!sel_ok(rw(l + 8)) && sel_ok(rw(l + 4))) {
                    p = l;
                    i = 0;
                }
                p = dpmi_base(rw(p + 4)) + rw(p) + ((u32)rw(p + 2) << 16);
            } else
                p = dpmi_base(rw(l + 4)) + rw(l + 2);
            if (!i)                     /* geerbt: im PSP steht ein Selektor */
                i = M16(H->psp, 0x2C);
            L16(bufb) = (u16)(dpmi_base(i) >> 4);
            lcopy(bufb + 0x20, p, 128); /* Befehlszeile */
            L16(bufb + 2) = BUFB + 0x20;
            L16(bufb + 4) = H->rmseg;
            for (i = 0; i < 74; i++)    /* zwei leere FCBs */
                L8(bufb + 0xA0 + i) = i % 37 && i % 37 < 12 ? ' ' : 0;
            L16(bufb + 6) = BUFB + 0xA0;
            L16(bufb + 8) = H->rmseg;
            L16(bufb + 10) = BUFB + 0xA0 + 37;
            L16(bufb + 12) = H->rmseg;
        }
        DX = BUFA;
        BX = BUFB;
        x->kind = K_BUF;
        x->fl = F_BX;
        break;
    case 0x4E: case 0x4F:               /* erst DTA = Puffer */
        x->ub = dpmi_base(H->dta_sel) + H->dta_off;
        if (AH == 0x4E)
            sz_in(buf, dsdx);
        else
            lcopy(bufb, x->ub, 43);     /* Suchzustand */
        x->n = 1;
        x->kind = K_FIND;
        AX = 0x1A00;
        DX = BUFB;
        break;
    case 0x50:                          /* PSP setzen, holen */
        es = dpmi_base(BX);
        if (es)
            BX = (u16)(es >> 4);
        x->kind = K_BUF;
        x->fl = F_BX;
        break;
    case 0x51: case 0x62:
        x->kind = K_BXSEL;
        break;
    case 0x56:
        sz_in(buf, dsdx);
        sz_in(bufb, esdi);
        DX = BUFA;
        DI = BUFB;
        x->kind = K_BUF;
        break;
    case 0x5D:
        if (AL == 0x06) {
            x->kind = K_DSSI;
            x->fl = F_SI | F_DX;
        } else {
            lcopy(buf, dsdx, 22);
            DX = BUFA;
            x->kind = K_BUF;
        }
        break;
    case 0x5E:
        if (AL)
            break;
        x->ua = dsdx;
        x->na = 16;
        DX = BUFA;
        x->kind = K_BUF;
        break;
    case 0x5F:                          /* Netzlaufwerke */
        lcopy(buf, dssi, 128);
        lcopy(bufb, esdi, 256);
        if (AL == 2 || AL == 5) {
            x->ua = dssi;
            x->na = 16;
            x->ub = esdi;
            x->nb = 128;
        }
        SI = BUFA;
        DI = BUFB;
        x->kind = K_BUF;
        break;
    case 0x60:
        sz_in(buf, dssi);
        x->ub = esdi;
        x->nb = 128;
        x->fl = F_BSZ;
        SI = BUFA;
        DI = BUFB;
        x->kind = K_BUF;
        break;
    case 0x65:
        if (AL >= 1 && AL <= 7) {
            x->ub = esdi;
            x->nb = CX > 0x800 ? 0x800 : CX;
            DI = BUFB;
        } else if (AL == 0x21 || AL == 0x22) {
            x->ua = dsdx;
            x->na = (u16)lcopy(buf, dsdx, AL == 0x22 ? 260 : CX > DXBUFSZ ? DXBUFSZ : CX);
            x->fl = AL == 0x22 ? F_ASZ : 0;
            DX = BUFA;
        } else
            break;
        x->kind = K_BUF;
        break;
    case 0x6C:
        sz_in(buf, dssi);
        SI = BUFA;
        x->kind = K_BUF;
        break;
    case 0x71:                          /* lange Namen: nur ueber 0300h */
        AX = 0x7100;
        cpu->eflags |= FL_CF;
        return 1;
    }
    return 0;
}

/* Register aus dem Real Mode in cpu, die des Programms in c; 1 = noch einmal
 * INT 21h */
int dosx_out(struct dctx *c)
{
    u32 buf = ((u32)H->rmseg << 4) + BUFA, bufb = buf + 0x800;
    u32 cf = cpu->eflags & FL_CF, ds = DS, es = ES;
    struct dx *x = &c->x;

    if (x->kind == K_RAW)
        return 0;
    cpu->ds = cpu->es = H->rmseg;
    switch (x->kind) {
    case K_RD: case K_WR:
        if (cf) {
            if (x->done)                /* Teil schon erledigt */
                cpu->eflags &= ~FL_CF;
        } else {
            if (x->kind == K_RD)
                lcopy(x->ua + x->done, buf, AX);
            x->done += AX;
            x->rest -= AX;
            if (AX == x->n && x->rest) {
                chunk(buf, x);
                return 1;
            }
        }
        if (!cf || x->done) {
            if (H->is32)
                cpu->eax = x->done;
            else
                AX = (u16)x->done;
        }
        cpu->ecx = SR(c, ecx);
        break;
    case K_FIND:
        if (x->n) {                     /* DTA steht: suchen */
            x->n = 0;
            AX = x->ax;
            DX = BUFA;
            return 1;
        }
        if (!cf)
            lcopy(x->ub, bufb, 43);
        break;
    case K_ESBX: SR(c, es) = seg_sel(es); break;
    case K_DSBX:
        if (AL != 0xFF)
            SR(c, ds) = seg_sel(ds);
        break;
    case K_DSSI: SR(c, ds) = seg_sel(ds); break;
    case K_BXSEL: BX = (u16)seg_sel(BX); break;
    case K_AXSEL:
        if (!cf && (AX = (u16)blk_sel((u32)AX << 4, (SR(c, ebx) & 0xFFFF) << 4)) == 0) {
            AX = 8;                     /* keine Selektoren mehr */
            cpu->eflags |= FL_CF;
        }
        break;
    case K_BLK:
        if (cf || (SR(c, es) & 0xFFFF) == PSPSEL || !sel_ok(SR(c, es)))
            break;
        if (x->ax >> 8 == 0x49) {
            blk_free(SR(c, es));
            gone(&SR(c, es)); gone(&SR(c, ds)); gone(&SR(c, fs)); gone(&SR(c, gs));
        } else
            sel_lim(SR(c, es), (SR(c, ebx) & 0xFFFF) << 4);
        break;
    case K_BUF:
        if (cf)
            break;
        if (x->na)
            x->fl & F_ASZ ? sz_out(x->ua, buf, x->na) : (void)lcopy(x->ua, buf, x->na);
        if (x->nb)
            x->fl & F_BSZ ? sz_out(x->ub, bufb, x->nb) : (void)lcopy(x->ub, bufb, x->nb);
        break;
    }
    if (!(x->fl & F_DX))                /* Zeiger des Programms */
        cpu->edx = SR(c, edx);
    cpu->edi = SR(c, edi);
    if (x->fl & F_SIREL)
        cpu->esi = SR(c, esi) + (u16)(SI - BUFA);
    else if (!(x->fl & F_SI))
        cpu->esi = SR(c, esi);
    if (x->fl & F_BX)
        cpu->ebx = SR(c, ebx);
    return 0;
}
