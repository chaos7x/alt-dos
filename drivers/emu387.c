/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EMU387.SYS - x87-Emulator fuer Rechner ohne 287 - AT-DOS 5.x (286)
 *
 * CONFIG.SYS:  DEVICE=EMU387.SYS [/F]
 *   /F   auch mit 287 laden und ihn abschalten (zum Pruefen)
 *
 * Rueckport aus main 6.6 (Merkliste (78), docs/VERSIONEN.md): Rechenkern
 * fpcore.c/fptrans.c unveraendert (reiner 16-Bit-C-Code), nur dieser
 * Treiberteil in 286-Form - 16-Bit-Register und -Adressen, keine
 * DOS-Boxen im V86, kein FS/GS.
 *
 * Ohne 287 setzt der Kernel MSW.EM: jeder ESC-Befehl (D8h-DFh) loest #NM
 * aus. Der Kernel (start.asm exc7, kernel.c fpu_emu) ruft dann diesen
 * Treiber mit dem Registerrahmen; er liest den Befehl, rechnet ihn mit
 * dem Rechenkern aus und setzt IP dahinter - fuer Programme und Win16
 * (GUI.EXE, Emulator-Aufrufe INT 34h-3Dh werden zu ESC) gleich.
 *
 * Ablauf je Befehl: Befehl lesen, Adresse bilden, Operand pruefen und
 * lesen; Zustand des Tasks nach F holen (nur wenn ein anderer zuletzt
 * rechnete), rechnen, Zustand zurueck (96 Byte, gibt der Kernel);
 * Ergebnis in den Speicher des Programms schreiben, IP weiter.
 * Unmaskierte Ausnahmen setzen ES und B im Statuswort wie der 287, ein
 * Fehler-Interrupt (IRQ 13) folgt nicht.
 *
 * Gebaut mit -zu wie alle Treiber: keine Adressen lokaler Variablen.
 */
#include "drvlib.h"
#include "fpcore.h"

typedef unsigned (*fent_t)(void __far *);
extern fent_t fent_fn[5];
#pragma aux fent_fn "_fent_fn"
void fent0(void);

static struct fctx F;                   /* Arbeitszustand                */
static int f_task = -1;                 /* wessen Zustand in F steht     */
static u8 xb[108];                      /* Operand fuer den Kern (DS)    */
static u16 axv;                         /* FSTSW AX                      */
static char line[80];

/* ---- Selektoren pruefen (286) ----------------------------------------- */
static u16 lar16(u16 sel)               /* -> Zugriffsbyte << 8, 0 = ungueltig */
{
    u16 r = 0;
    __asm {
        mov cx, sel
        lar ax, cx
        jnz no
        mov r, ax
    no:
    }
    return r;
}

static u16 lsl16(u16 sel)
{
    u16 r = 0;
    __asm {
        mov cx, sel
        lsl ax, cx
        jnz no
        mov r, ax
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
static int chk(u16 sel, u16 off, u16 n, int wr)
{
    u16 ar, lim, end = off + n - 1;
    if (!(sel & ~3) || end < off)
        return 1;
    ar = lar16(sel);
    if (!(ar & 0x8000) || !verx(sel, wr))
        return 1;                       /* fehlt / nicht present         */
    lim = lsl16(sel);
    if ((ar & 0x0C00) == 0x0400)        /* Daten, nach unten wachsend    */
        return off <= lim;
    return end > lim;
}

u8 rd8(u16 sel, u16 off);
#pragma aux rd8 = "push es" "mov es,cx" "mov al,es:[bx]" "pop es" \
    __parm [__cx] [__bx] __value [__al];
void wr8(u16 sel, u16 off, u8 v);
#pragma aux wr8 = "push es" "mov es,cx" "mov es:[bx],al" "pop es" \
    __parm [__cx] [__bx] [__al];

/* ---- ein Befehl --------------------------------------------------------- */
static u16 d_ip, d_clim, d_cs;          /* Befehl (nichts schlaeft hier) */
static unsigned d_k;                    /* gelesene Bytes                */

static int getb(void)                   /* naechstes Befehlsbyte, -1     */
{
    u16 x = d_ip + d_k;
    if (x > d_clim)
        return -1;
    d_k++;
    return rd8(d_cs, x);
}

static unsigned emu(void __far *p)
{
    struct emu_req __far *q = p;
    struct emu_regs __far *r = MK_FP(q->regs_sel, q->regs_off);
    u16 __far *st;
    static u8 mb[108];                  /* Operand                       */
    int seg = -1, defs = 3;
    int esc, modrm, mode, n = 0, ns, i, wr = 0, c;
    u16 cs = r->cs, sv = 0, ea = 0;

    d_cs = cs;
    d_ip = r->ip;
    d_k = 0;
    if (!(lar16(cs) & 0x8000) || !verx(cs, 0))
        return 1;
    d_clim = lsl16(cs);
#define GETB(v)  do { if ((v = getb()) < 0) return 1; } while (0)

    for (;;) {
        if (d_k >= 10)
            return 1;
        GETB(c);
        switch (c) {
        case 0x26: seg = 0; continue;
        case 0x2E: seg = 1; continue;
        case 0x36: seg = 2; continue;
        case 0x3E: seg = 3; continue;
        case 0xF0: case 0xF2: case 0xF3: continue;
        case 0x9B:                      /* WAIT: nichts zu tun           */
            goto done;
        }
        break;
    }
    if ((c & 0xF8) != 0xD8)
        return 1;
    esc = c & 7;
    GETB(modrm);
    mode = FXM_PM;

    if (modrm < 0xC0) {                 /* ---- Adresse bilden ----------- */
        int md = modrm >> 6, rm = modrm & 7;
        u16 rg[9];
        static const u8 b1[8] = { 3, 3, 5, 5, 6, 7, 5, 3 };
        static const u8 b2[8] = { 6, 7, 6, 7, 8, 8, 8, 8 };
        rg[0] = r->ax; rg[1] = r->cx; rg[2] = r->dx; rg[3] = r->bx;
        rg[4] = r->sp; rg[5] = r->bp; rg[6] = r->si; rg[7] = r->di;
        rg[8] = 0;
        if (md == 0 && rm == 6) {
            GETB(c); GETB(i);
            ea = c | (i << 8);
        } else {
            ea = rg[b1[rm]] + rg[b2[rm]];
            if (rm == 2 || rm == 3 || rm == 6)
                defs = 2;
            if (md == 1) {
                GETB(c);
                ea += (u16)(int)(s8)c;
            } else if (md == 2) {
                GETB(c); GETB(i);
                ea += c | (i << 8);
            }
        }
        if (seg < 0)
            seg = defs;
        switch (seg) {
        case 0: sv = r->es; break;
        case 1: sv = cs; break;
        case 2: sv = r->ss; break;
        default: sv = r->ds;
        }
        n = fx_msize(esc, (modrm >> 3) & 7, mode);
        wr = (n & FXS_ST) != 0;
        n &= 0xFF;
        if (n) {                        /* pruefen, Operand lesen          */
            if (chk(sv, ea, n, wr))
                return 1;
            if (!wr)
                for (i = 0; i < n; i++)
                    mb[i] = rd8(sv, ea + i);
        }
    }

    /* ---- rechnen ------------------------------------------------------ */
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
            F.cs = st[44];
            F.ds = st[45];
            F.ip = st[46];
            F.dp = st[47];
        }
        f_task = q->task;
    }
    if (!fx_control(esc, modrm)) {      /* letzter Befehl fuer FSTENV     */
        F.op = (esc << 8) | modrm;
        F.ip = d_ip;
        F.cs = cs;
        if (modrm < 0xC0) {
            F.dp = ea;
            F.ds = sv;
        }
    }
    if (n && !wr)
        for (i = 0; i < n; i++)
            xb[i] = mb[i];
    axv = r->ax;
    ns = fx_exec(&F, esc, modrm, xb, mode, &axv);
    r->ax = axv;
    {
        u16 *w = (u16 *)F.r;
        for (i = 0; i < 40; i++)
            st[i] = w[i];
        st[40] = F.cw; st[41] = F.sw; st[42] = F.tw;
        st[43] = F.op;
        st[44] = F.cs;
        st[45] = F.ds;
        st[46] = (u16)F.ip;
        st[47] = (u16)F.dp;
    }
    if (ns > n)
        ns = n;

    /* ---- Ergebnis schreiben ------------------------------------------- */
    for (i = 0; i < ns; i++)
        wr8(sv, ea + i, xb[i]);
done:
    r->ip = d_ip + d_k;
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
    fent_fn[0] = emu_entry;
    rc = devhlp(DH_FPUEMU, 0, (unsigned)fent0, fl);
    if (rc == 1) {
        dputs("  EMU387.SYS: 287 vorhanden, Emulator nicht geladen\n");
        return;
    }
    if (rc) {
        dputs("  EMU387.SYS: schon ein Emulator geladen\n");
        return;
    }
    s = scat(line, "  x87-Emulator geladen");
    if (fl & EMU_FORCE)
        s = scat(s, " (/F: 287 abgeschaltet)");
    scat(s, "\n");
    dputs(line);
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    default:                            /* auch DRV_DEINIT: bleibt        */
        r->status = DRV_ERR_CMD;
    }
}

#include "fpcore.c"
