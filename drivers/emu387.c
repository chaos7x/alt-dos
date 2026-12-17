/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EMU387.SYS - x87-Emulator fuer Rechner ohne 387 - AT-DOS 6.6
 *
 * CONFIG.SYS:  DEVICE=EMU387.SYS [/NB] [/F]
 *   /NB  nicht in DOS-Boxen (dort werden ESC-Befehle weiter wie ohne
 *        Koprozessor uebersprungen - fuer Programme, deren eigene
 *        Emulation schneller ist als der Weg ueber die Ausnahme)
 *   /F   auch mit 387 laden und ihn abschalten (zum Pruefen)
 *
 * Ohne 387 setzt der Kernel MSW.EM: jeder ESC-Befehl (D8h-DFh) loest #NM
 * aus. Der Kernel (start.asm exc7, kernel.c fpu_emu) ruft dann diesen
 * Treiber mit dem Registerrahmen; er liest den Befehl, rechnet ihn mit
 * dem Rechenkern (fpcore.c, fptrans.c) aus und setzt EIP dahinter - fuer
 * Programme, Win16 (GUI.EXE, Emulator-Aufrufe INT 34h-3Dh werden zu
 * ESC) und DOS-Boxen samt DPMI gleich. docs/OPTIMIERUNG.md D3.
 *
 * Ablauf je Befehl in drei Schritten, weil ein Zugriff auf Speicher des
 * Programms ueber einen Seitenfehler schlafen kann (ausgelagert) und
 * derweil ein anderer Task rechnet:
 *   1. Befehl lesen, Adresse bilden, Operand pruefen und lesen - auf den
 *      Kernelstapel des Tasks (mb), der bleibt ihm beim Schlafen.
 *   2. ohne Unterbrechung (Ring 0 wird nicht verdraengt): Zustand des
 *      Tasks nach F holen (nur wenn ein anderer zuletzt rechnete),
 *      rechnen, Zustand zurueck nach TD_FPU (96 Byte, gibt der Kernel).
 *   3. Ergebnis in den Speicher des Programms schreiben, EIP weiter.
 * Unmaskierte Ausnahmen setzen ES und B im Statuswort wie der 387, ein
 * Fehler-Interrupt (IRQ 13, #MF) folgt nicht - Stufe 1.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "fpcore.h"
#include "drvinfo.h"

typedef unsigned (*fent_t)(void __far *);
extern fent_t fent_fn[5];
#pragma aux fent_fn "_fent_fn"
void fent0(void);

static struct fctx F;                   /* Arbeitszustand                */
static int f_task = -1;                 /* wessen Zustand in F steht     */
static u8 xb[108];                      /* Operand fuer den Kern (DS)    */
static u16 axv;                         /* FSTSW AX                      */
static char line[80];

/* ---- Selektoren pruefen (386) ----------------------------------------- */
static u32 lar32(u16 sel)               /* -> Zugriffsrechte, 0 = ungueltig */
{
    u32 r = 0;
    __asm {
        mov cx, sel
        lar eax, ecx
        jnz no
        mov word ptr r, ax
        shr eax, 16
        mov word ptr r+2, ax
    no:
    }
    return r;
}

static u32 lsl32(u16 sel)
{
    u32 r = 0;
    __asm {
        mov cx, sel
        lsl eax, ecx
        jnz no
        mov word ptr r, ax
        shr eax, 16
        mov word ptr r+2, ax
    no:
    }
    return r;
}

static int verx(u16 sel, int wr)        /* -> 1 zugaenglich              */
{
    int r = 0;
    if (wr) {
        __asm {
            verw sel
            jnz no1
            mov r, 1
        no1:
        }
    } else {
        __asm {
            verr sel
            jnz no2
            mov r, 1
        no2:
        }
    }
    return r;
}

/* sel:off .. off+n-1 lesen bzw. schreiben erlaubt? -> 0 ja */
static int chk(u16 sel, u32 off, u16 n, int wr)
{
    u32 ar, lim, end = off + n - 1;
    if (!(sel & ~3) || end < off)
        return 1;
    ar = lar32(sel);
    if (!(ar & 0x8000) || !verx(sel, wr))
        return 1;                       /* fehlt / nicht present         */
    lim = lsl32(sel);
    if ((ar & 0x0C00) == 0x0400)        /* Daten, nach unten wachsend    */
        return off <= lim || end > ((ar & 0x400000UL) ? 0xFFFFFFFFUL : 0xFFFFUL);
    return end > lim;
}

/* Byte ueber sel:off mit 32-Bit-Versatz (DPMI-Programme mit 32 Bit) */
u8 rd8(u16 sel, u32 off);
#pragma aux rd8 = "push es" "mov es,cx" "shl edx,16" "mov dx,ax" \
    "mov al,es:[edx]" "pop es" \
    __parm [__cx] [__dx __ax] __value [__al] __modify [__dx];
void wr8(u16 sel, u32 off, u8 v);
#pragma aux wr8 = "push es" "mov es,cx" "shl edx,16" "mov dx,ax" \
    "mov es:[edx],bl" "pop es" \
    __parm [__cx] [__dx __ax] [__bl] __modify [__dx];

/* ---- ein Befehl --------------------------------------------------------- */
#define VLIM    0x10FFEFUL              /* letzte Adresse ueber vsel      */

struct dec {                            /* auf dem Kernelstapel (Schlaf)  */
    u32 eip, clim, base;
    u16 cs, vsel;
    int vm, d32;
    unsigned k;                         /* gelesene Bytes                */
};

static u32 ipof(struct dec __far *d, unsigned k)
{
    return d->d32 ? d->eip + k : (u32)(u16)(d->eip + k);
}

static int getb(struct dec __far *d)    /* naechstes Befehlsbyte, -1     */
{
    u32 x = ipof(d, d->k);
    if (d->vm ? d->base + x > VLIM : x > d->clim)
        return -1;
    d->k++;
    return d->vm ? rd8(d->vsel, d->base + x) : rd8(d->cs, x);
}

static unsigned emu(void __far *p)
{
    struct emu_req __far *q = p;
    struct emu_regs __far *r = MK_FP(q->regs_sel, q->regs_off);
    u16 __far *st;
    u8 mb[108];                         /* Operand (Kernelstapel)        */
    struct dec d;
    int vm = q->flags & EMR_VM, o32, a32, seg = -1, defs = 3;
    int esc, modrm, mode, n = 0, ns, i, wr = 0, c;
    u16 cs = (u16)r->cs, sv = 0, vsel = q->vsel;
    u32 ea = 0;

    d.vm = vm;
    d.cs = cs;
    d.vsel = vsel;
    d.eip = r->eip;
    d.k = 0;
    d.d32 = 0;
    d.clim = 0xFFFF;
    d.base = 0;
    if (vm)
        d.base = (u32)cs << 4;
    else {
        if (!(lar32(cs) & 0x8000) || !verx(cs, 0))
            return 1;
        d.d32 = (lar32(cs) & 0x400000UL) != 0;
        d.clim = lsl32(cs);
    }
    if (!d.d32)
        d.eip &= 0xFFFF;
#define GETB(v)  do { if ((v = getb(&d)) < 0) return 1; } while (0)

    o32 = a32 = d.d32;
    for (;;) {
        if (d.k >= 14)
            return 1;
        GETB(c);
        switch (c) {
        case 0x26: seg = 0; continue;
        case 0x2E: seg = 1; continue;
        case 0x36: seg = 2; continue;
        case 0x3E: seg = 3; continue;
        case 0x64: seg = 4; continue;
        case 0x65: seg = 5; continue;
        case 0x66: o32 = !d.d32; continue;
        case 0x67: a32 = !d.d32; continue;
        case 0xF0: case 0xF2: case 0xF3: continue;
        case 0x9B:                      /* WAIT (MP+TS): nichts zu tun    */
            goto done;
        }
        break;
    }
    if ((c & 0xF8) != 0xD8)
        return 1;
    esc = c & 7;
    GETB(modrm);
    mode = (vm ? 0 : FXM_PM) | (o32 ? FXM_O32 : 0);

    if (modrm < 0xC0) {                 /* ---- Adresse bilden ----------- */
        int md = modrm >> 6, rm = modrm & 7;
        u32 rg[8];
        rg[0] = r->eax; rg[1] = r->ecx; rg[2] = r->edx; rg[3] = r->ebx;
        rg[4] = r->esp; rg[5] = r->ebp; rg[6] = r->esi; rg[7] = r->edi;
        if (!a32) {
            static const u8 b1[8] = { 3, 3, 5, 5, 6, 7, 5, 3 };
            static const u8 b2[8] = { 6, 7, 6, 7, 8, 8, 8, 8 };
            if (md == 0 && rm == 6) {
                GETB(c); GETB(i);
                ea = c | (i << 8);
            } else {
                ea = (u16)rg[b1[rm]];
                if (b2[rm] < 8)
                    ea += (u16)rg[b2[rm]];
                if (rm == 2 || rm == 3 || rm == 6)
                    defs = 2;
                if (md == 1) {
                    GETB(c);
                    ea += (u32)(long)(s8)c;
                } else if (md == 2) {
                    GETB(c); GETB(i);
                    ea += c | (i << 8);
                }
            }
            ea &= 0xFFFF;
        } else {
            int bs = rm, ix = 4, sc = 0;
            if (rm == 4) {
                GETB(c);
                bs = c & 7;
                ix = (c >> 3) & 7;
                sc = c >> 6;
            }
            if (md == 0 && bs == 5)
                bs = 8;                 /* nur disp32                     */
            else {
                ea = rg[bs];
                if (bs == 4 || bs == 5)
                    defs = 2;
            }
            if (ix != 4)
                ea += rg[ix] << sc;
            if (md == 1) {
                GETB(c);
                ea += (u32)(long)(s8)c;
            } else if (md == 2 || bs == 8) {
                int d0, d1, d2, d3;
                GETB(d0); GETB(d1); GETB(d2); GETB(d3);
                ea += d0 | ((u32)d1 << 8) | ((u32)d2 << 16) | ((u32)d3 << 24);
            }
        }
        if (seg < 0)
            seg = defs;
        if (vm) {
            switch (seg) {
            case 0: sv = (u16)r->ves; break;
            case 1: sv = cs; break;
            case 2: sv = (u16)r->ss; break;
            case 3: sv = (u16)r->vds; break;
            case 4: sv = (u16)r->vfs; break;
            default: sv = (u16)r->vgs;
            }
        } else {
            switch (seg) {
            case 0: sv = r->es; break;
            case 1: sv = cs; break;
            case 2: sv = (u16)r->ss; break;
            case 3: sv = r->ds; break;
            case 4: sv = r->fs; break;
            default: sv = r->gs;
            }
        }
        n = fx_msize(esc, (modrm >> 3) & 7, mode);
        wr = (n & FXS_ST) != 0;
        n &= 0xFF;
        if (n) {                        /* pruefen, Operand lesen          */
            if (vm) {
                if (ea + n - 1 > 0xFFFF)
                    return 1;           /* ueber das Segmentende: #GP      */
                ea += (u32)sv << 4;     /* ab hier linear                  */
                if (ea + n - 1 > VLIM)
                    return 1;
            } else if (chk(sv, ea, n, wr))
                return 1;
            if (!wr)
                for (i = 0; i < n; i++)
                    mb[i] = rd8(vm ? vsel : sv, ea + i);
        }
    }

    /* ---- 2: rechnen (kein Seitenfehler, keine Unterbrechung) ---------- */
    st = MK_FP(q->st_sel, q->st_off);
    if ((q->flags & EMR_NEW) || f_task != (int)q->task) {
        if (q->flags & EMR_NEW)
            fx_init(&F);
        else {
            u16 *w = (u16 *)F.r;        /* 40 Worte Register             */
            for (i = 0; i < 40; i++)
                w[i] = st[i];
            F.cw = st[40]; F.sw = st[41]; F.tw = st[42];
            F.op = st[43];
            F.ip = st[46];
            F.dp = st[47];
            if (vm) {                   /* Real-Mode-Form: linear, 20 Bit */
                F.ip |= (u32)st[44] << 16;
                F.dp |= (u32)st[45] << 16;
                F.cs = F.ds = 0;
            } else {                    /* 32-Bit-Teile gehen verloren    */
                F.cs = st[44];          /* wie FSAVE mit 16 Bit           */
                F.ds = st[45];
            }
        }
        f_task = q->task;
    }
    if (!fx_control(esc, modrm)) {      /* letzter Befehl fuer FSTENV     */
        F.op = (esc << 8) | modrm;
        F.ip = d.base + ipof(&d, 0);
        F.cs = cs;
        if (modrm < 0xC0) {
            F.dp = ea;
            F.ds = sv;
        }
    }
    if (n && !wr)
        for (i = 0; i < n; i++)
            xb[i] = mb[i];
    axv = (u16)r->eax;
    ns = fx_exec(&F, esc, modrm, xb, mode, &axv);
    *(u16 __far *)&r->eax = axv;
    {
        u16 *w = (u16 *)F.r;
        for (i = 0; i < 40; i++)
            st[i] = w[i];
        st[40] = F.cw; st[41] = F.sw; st[42] = F.tw;
        st[43] = F.op;
        st[44] = vm ? (u16)(F.ip >> 16) : F.cs;
        st[45] = vm ? (u16)(F.dp >> 16) : F.ds;
        st[46] = (u16)F.ip;
        st[47] = (u16)F.dp;
    }
    if (ns > n)
        ns = n;
    for (i = 0; i < ns; i++)
        mb[i] = xb[i];

    /* ---- 3: Ergebnis schreiben ---------------------------------------- */
    for (i = 0; i < ns; i++)
        wr8(vm ? vsel : sv, ea + i, mb[i]);
done:
    r->eip = ipof(&d, d.k);
    return 0;
}

static unsigned emu_entry(void __far *p)
{
    struct emu_req __far *q = p;
    q->status = emu(p);
    return 0;
}

#pragma code_seg("ITEXT", "ICODE")   /* nur beim INIT */
static void init(void)
{
    struct drv_req __far *r = REQ;
    unsigned fl = 0, rc;
    char *s;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    if (has_opt(r->args, "/F"))
        fl |= EMU_FORCE;
    if (has_opt(r->args, "/NB"))
        fl |= EMU_NOBOX;
    fent_fn[0] = emu_entry;
    rc = devhlp(DH_FPUEMU, 0, (unsigned)fent0, fl);
    if (rc == 1) {
        dputs("  EMU387.SYS: 387 vorhanden, Emulator nicht geladen\n");
        return;
    }
    if (rc) {
        dputs("  EMU387.SYS: schon ein Emulator geladen\n");
        return;
    }
    s = scat(line, "  x87-Emulator geladen");
    if (fl & EMU_FORCE)
        s = scat(s, " (/F: 387 abgeschaltet)");
    if (fl & EMU_NOBOX)
        s = scat(s, ", nicht in DOS-Boxen");
    scat(s, "\n");
    dputs(line);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INFO:                      /* DDI, docs/DDI.md               */
        drv_info_put(r, DRVC_OTHER, DRVB_OTHER, DRVF_SUSPEND, "x87-Emulator", 0, 0, 0xFF, 0xFFFF);
        break;
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_SUSPEND:                   /* Zustand liegt im Speicher      */
    case DRV_RESUME:
        r->status = DRV_OK;
        break;
    default:                            /* auch DRV_DEINIT: bleibt        */
        r->status = DRV_ERR_CMD;
    }
}

#include "fpcore.c"
