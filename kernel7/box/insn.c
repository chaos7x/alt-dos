/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Befehle nachbilden, die auf den Bildspeicher zugreifen
 *
 * Hierher kommt nur, was die VGA beim Zugriff umrechnet (vga.c): mehrere Ebenen auf
 * einmal, Verknuepfen, Zwischenspeicher. Alles andere laeuft im Prozessor. */
#include "box.h"

static int a32, w;                      /* Adressen mit 32 Bit, Breite des Befehls */
static u32 ip, cs0;                     /* naechstes Byte, Basis von CS */
static int sreg;                        /* Segment, -1 = das uebliche */
static u32 wrote, touched;             /* der Befehl schreibt auf die Karte, benutzt sie */

static u32 *r32(unsigned i)
{
    switch (i & 7) {
    case 0: return &cpu->eax;
    case 1: return &cpu->ecx;
    case 2: return &cpu->edx;
    case 3: return &cpu->ebx;
    case 4: return &cpu->esp;
    case 5: return &cpu->ebp;
    case 6: return &cpu->esi;
    }
    return &cpu->edi;
}
static u32 rget(unsigned i, int n)
{
    if (n == 1)
        return (u8)(*r32(i & 3) >> (i & 4 ? 8 : 0));
    return n == 2 ? (u16)*r32(i) : *r32(i);
}
static void rput(unsigned i, int n, u32 v)
{
    if (n == 1)
        ((u8 *)r32(i & 3))[i >> 2 & 1] = (u8)v;
    else if (n == 2)
        *(u16 *)(void *)r32(i) = (u16)v;
    else
        *r32(i) = v;
}
static u32 *seg(int i)
{
    switch (i) {
    case 0: return &cpu->es;
    case 1: return &cpu->cs;
    case 2: return &cpu->ss;
    case 3: return &cpu->ds;
    case 4: return &cpu->fs;
    }
    return &cpu->gs;
}
static u32 base(int i) { return seg_base(*seg(i)); }
static u32 mip, msp;                    /* Breite von EIP und ESP */

/* --- Speicher ----------------------------------------------------------- */

#define ONCARD(a)   ((a) - 0xA0000UL < 0x10000UL && !vga_shows)

static u32 rd(u32 a, int n)
{
    u32 v = 0;
    int i;
    if (!ONCARD(a)) {
        memcpy(&v, box_mem + a, (size_t)n);
        return v;
    }
    for (i = 0; i < n; i++)
        v |= (u32)vga_rd(a - 0xA0000 + (u32)i) << 8 * i;
    return v;
}
static void wr(u32 a, int n, u32 v)
{
    int i;
    if (!ONCARD(a)) {
        memcpy(box_mem + a, &v, (size_t)n);
        return;
    }
    wrote = 1;
    for (i = 0; i < n; i++)
        vga_wr(a - 0xA0000 + (u32)i, (u8)(v >> 8 * i));
}

/* n Bytes aufwaerts, eins nach dem anderen, wie es die CPU macht */
void mem_copy(u32 d, u32 s, u32 n)
{
    int dc = ONCARD(d), sc = ONCARD(s);
    u32 k;
    if (dc)
        wrote = 1;
    if (dc && sc ? vga_blt(d - 0xA0000, s - 0xA0000, n) :
        dc ? vga_put_n(d - 0xA0000, box_mem + s, n) : sc && vga_get_n(s - 0xA0000, box_mem + d, n))
        return;
    if (!dc && !sc && (d <= s || d >= s + n)) {
        memcpy(box_mem + d, box_mem + s, n);
        return;
    }
    for (k = 0; k < n; k++)
        wr(d + k, 1, rd(s + k, 1));
}

/* --- Rechnen: der Prozessor selbst liefert die Flags -------------------- */

#define FL  0x8D5UL
#define DO(n, s, t) \
    __asm__ volatile("push %2\n\tpopf\n\t" n s " %3, %0\n\tpushf\n\tpop %1" \
                     : "+q"(*(t *)(void *)&a), "=r"(f) : "r"(f), "q"((t)b) : "cc")
#define ALU(i, n) \
    case i: if (k == 1) DO(n, "b", u8); else if (k == 2) DO(n, "w", u16); else DO(n, "l", u32); break;
/* 0-7 wie im Befehl, 8 = TEST */
static u32 alu(unsigned op, int k, u32 a, u32 b)
{
    u32 f = cpu->eflags & FL;
    switch (op) {
    ALU(0, "add") ALU(1, "or") ALU(2, "adc") ALU(3, "sbb")
    ALU(4, "and") ALU(5, "sub") ALU(6, "xor") ALU(7, "cmp") ALU(8, "test")
    }
    cpu->eflags = (cpu->eflags & ~FL) | (f & FL);
    return a;
}
#define SH1(n, s, t) \
    __asm__ volatile("push %2\n\tpopf\n\t" n s " %%cl, %0\n\tpushf\n\tpop %1" \
                     : "+q"(*(t *)(void *)&a), "=r"(f) : "r"(f), "c"(b) : "cc")
#define SHF(i, n) \
    case i: if (k == 1) SH1(n, "b", u8); else if (k == 2) SH1(n, "w", u16); else SH1(n, "l", u32); break;
static u32 shift(unsigned op, int k, u32 a, u32 b)
{
    u32 f = cpu->eflags & FL;
    switch (op) {
    SHF(0, "rol") SHF(1, "ror") SHF(2, "rcl") SHF(3, "rcr")
    SHF(4, "shl") SHF(5, "shr") SHF(6, "shl") SHF(7, "sar")
    }
    cpu->eflags = (cpu->eflags & ~FL) | (f & FL);
    return a;
}
static u32 step(int k, u32 a, int d)    /* INC, DEC lassen CF stehen */
{
    u32 c = cpu->eflags & FL_CF;
    a = alu(d > 0 ? 0 : 5, k, a, 1);
    cpu->eflags = (cpu->eflags & ~FL_CF) | c;
    return a;
}

/* --- Befehl lesen ------------------------------------------------------- */

static u32 fetch(int n)
{
    u32 v = 0;
    memcpy(&v, box_mem + cs0 + ip, (size_t)n);
    ip += (u32)n;
    return v;
}
static u32 imm(int n) { return n == 1 ? fetch(1) : fetch(n); }

static u8 mod, reg, rm;
static u32 ea;                          /* linear */
static void modrm(void)
{
    static const u8 b1[8] = { 3, 3, 5, 5, 6, 7, 5, 3 };
    u32 a = 0;
    int s = 3;
    u8 m = (u8)fetch(1);
    mod = m >> 6;
    reg = m >> 3 & 7;
    rm = m & 7;
    if (mod == 3)
        return;
    if (!a32) {
        if (!mod && rm == 6)
            a = fetch(2);
        else {
            a = *r32(b1[rm]);
            if (rm < 4)
                a += *r32(rm & 1 ? 7 : 6);
            if (rm == 2 || rm == 3 || rm == 6)
                s = 2;
            if (mod == 1)
                a += (u32)(int32_t)(int8_t)fetch(1);
            else if (mod == 2)
                a += fetch(2);
        }
        a &= 0xFFFF;
    } else {
        unsigned b = rm;
        if (rm == 4) {
            u8 sib = (u8)fetch(1);
            b = sib & 7;
            if ((sib >> 3 & 7) != 4)
                a = *r32(sib >> 3 & 7) << (sib >> 6);
        }
        if (b == 5 && !mod)
            a += fetch(4);
        else {
            a += *r32(b);
            if (b == 4 || b == 5)
                s = 2;
        }
        if (mod == 1)
            a += (u32)(int32_t)(int8_t)fetch(1);
        else if (mod == 2)
            a += fetch(4);
    }
    ea = base(sreg >= 0 ? sreg : s) + a;
}
static u32 eget(int n) { return mod == 3 ? rget(rm, n) : rd(ea, n); }
static void eput(int n, u32 v)
{
    if (mod == 3)
        rput(rm, n, v);
    else
        wr(ea, n, v);
}

/* --- Zeichenkettenbefehle ----------------------------------------------- */

static void add(unsigned r, u32 d)
{
    if (a32)
        *r32(r) += d;
    else
        *(u16 *)(void *)r32(r) = (u16)(*r32(r) + d);
}
static u32 off(unsigned r) { return a32 ? *r32(r) : *r32(r) & 0xFFFF; }

static void string(u8 b, int rep)
{
    int k = b & 1 ? w : 1;
    u32 n = rep ? off(1) : 1, s = base(sreg >= 0 ? sreg : 3), d = base(0), v, m;
    int32_t st = cpu->eflags & 0x400 ? -k : k;
    unsigned op = b & 0xFE;

    while (n) {
        m = 1;
        if (st > 0 && (op == 0xA4 || op == 0xAA)) {     /* so viel am Stueck */
            m = n;
            if (!a32) {                 /* bis zum Ende des Segments */
                v = (0x10000 - off(7)) / (u32)k;
                if (v && v < m)
                    m = v;
                v = (0x10000 - off(6)) / (u32)k;
                if (op == 0xA4 && v && v < m)
                    m = v;
            }
            v = d + off(7);             /* und des Bildspeichers */
            if (v < 0xA0000 && v + m * (u32)k > 0xA0000)
                m = (0xA0000 - v) / (u32)k;
            else if (v - 0xA0000 < 0x10000 && v + m * (u32)k > 0xB0000)
                m = (0xB0000 - v) / (u32)k;
            if (op == 0xA4) {
                v = s + off(6);
                if (v < 0xA0000 && v + m * (u32)k > 0xA0000)
                    m = (0xA0000 - v) / (u32)k;
                else if (v - 0xA0000 < 0x10000 && v + m * (u32)k > 0xB0000)
                    m = (0xB0000 - v) / (u32)k;
            }
            m = m ? m : 1;
        }
        switch (op) {
        case 0xA4:
            if (st > 0 && (k == 1 || !ONCARD(d + off(7)) || !ONCARD(s + off(6))))
                mem_copy(d + off(7), s + off(6), m * (u32)k);
            else {                      /* ueber die Zwischenspeicher zaehlt die Breite */
                m = 1;
                wr(d + off(7), k, rd(s + off(6), k));
            }
            break;
        case 0xAA:
            v = rget(0, k);
            if (m > 1 && ONCARD(d + off(7)) &&
                (k == 1 || v == (k == 2 ? (v & 255) * 0x101 : (v & 255) * 0x1010101UL)) &&
                vga_fill(d + off(7) - 0xA0000, (u8)v, m * (u32)k)) {
                wrote = 1;
                break;
            }
            m = 1;
            wr(d + off(7), k, v);
            break;
        case 0xAC: rput(0, k, rd(s + off(6), k)); break;
        case 0xA6: alu(7, k, rd(s + off(6), k), rd(d + off(7), k)); break;
        case 0xAE: alu(7, k, rget(0, k), rd(d + off(7), k)); break;
        }
        if (op != 0xAA && op != 0xAE)
            add(6, m * (u32)st);
        if (op != 0xAC)
            add(7, m * (u32)st);
        n -= m;
        if (rep) {
            add(1, -m);
            if ((op == 0xA6 || op == 0xAE) && ((cpu->eflags & FL_ZF) != 0) != (rep == 2))
                break;
        }
    }
}

/* Den Befehl bei CS:IP ausfuehren; 0 = kennt ihn nicht */
static int insn_one(void)
{
    int rep = 0, k;
    u32 v;
    u8 b;

    int big = cpu->pm && dpmi_big(cpu->cs);
    mip = big ? 0xFFFFFFFFUL : 0xFFFF;
    msp = cpu->pm && dpmi_big(cpu->ss) ? 0xFFFFFFFFUL : 0xFFFF;
    w = big ? 4 : 2;
    a32 = big;
    sreg = -1;
    cs0 = base(1);
    ip = cpu->eip & mip;
    wrote = 0;
    for (;;) {
        b = (u8)fetch(1);
        if (b == 0x66) w = big ? 2 : 4;
        else if (b == 0x67) a32 = !big;
        else if (b == 0xF2) rep = 1;    /* bis gleich */
        else if (b == 0xF3) rep = 2;
        else if ((b & 0xE7) == 0x26) sreg = b >> 3 & 3;
        else if (b == 0x64 || b == 0x65) sreg = b - 0x60;
        else if (b != 0xF0) break;
        if (ip - (cpu->eip & mip) > 14)
            return 0;
    }
    k = b & 1 ? w : 1;
    if (b < 0x40 && (b & 7) < 4) {
        modrm();
        if (b & 2) {
            v = alu(b >> 3, k, rget(reg, k), eget(k));
            if (b >> 3 != 7)
                rput(reg, k, v);
        } else {
            v = alu(b >> 3, k, eget(k), rget(reg, k));
            if (b >> 3 != 7)
                eput(k, v);
        }
        goto done;
    }
    switch (b) {
    case 0x80: case 0x81: case 0x82: case 0x83:
        modrm();
        v = b == 0x81 ? imm(w) : (u32)(int32_t)(int8_t)fetch(1);
        v = alu(reg, k, eget(k), v);
        if (reg != 7)
            eput(k, v);
        break;
    case 0x84: case 0x85: modrm(); alu(8, k, eget(k), rget(reg, k)); break;
    case 0x86: case 0x87:
        modrm();
        v = eget(k);
        eput(k, rget(reg, k));
        rput(reg, k, v);
        break;
    case 0x88: case 0x89: modrm(); eput(k, rget(reg, k)); break;
    case 0x8A: case 0x8B: modrm(); rput(reg, k, eget(k)); break;
    case 0x8C: modrm(); eput(2, *seg(reg)); break;
    case 0x8E: modrm(); *seg(reg) = eget(2); break;
    case 0x8F:
        modrm();
        v = rd(base(2) + (cpu->esp & msp), w);
        cpu->esp = (cpu->esp & ~msp) | ((cpu->esp + (u32)w) & msp);
        eput(w, v);
        break;
    case 0xA0: case 0xA1: case 0xA2: case 0xA3:
        ea = base(sreg >= 0 ? sreg : 3) + fetch(a32 ? 4 : 2);
        if (b & 2)
            wr(ea, k, rget(0, k));
        else
            rput(0, k, rd(ea, k));
        break;
    case 0xA4: case 0xA5: case 0xA6: case 0xA7:
    case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        string(b, rep);
        break;
    case 0xC0: case 0xC1: modrm(); v = fetch(1) & 31; goto shifts;
    case 0xD0: case 0xD1: modrm(); v = 1; goto shifts;
    case 0xD2: case 0xD3: modrm(); v = CL & 31;
    shifts:
        eput(k, shift(reg, k, eget(k), v));
        break;
    case 0xC4: case 0xC5:
        modrm();
        v = rd(ea + (u32)w, 2);
        rput(reg, w, rd(ea, w));
        *seg(b == 0xC4 ? 0 : 3) = v;
        break;
    case 0xC6: case 0xC7: modrm(); v = imm(k); eput(k, v); break;
    case 0xF6: case 0xF7:
        modrm();
        if (reg < 2)
            alu(8, k, eget(k), imm(k));
        else if (reg == 2)
            eput(k, ~eget(k));
        else if (reg == 3)
            eput(k, alu(5, k, 0, eget(k)));
        else if (reg == 4 && k == 4) {
            uint64_t l = (uint64_t)cpu->eax * eget(4);
            cpu->eax = (u32)l;
            cpu->edx = (u32)(l >> 32);
            cpu->eflags = (cpu->eflags & ~0x801UL) | (cpu->edx ? 0x801 : 0);
        } else if (reg == 4) {
            v = rget(0, k) * eget(k);
            if (k == 1)
                AX = (u16)v;
            else {
                AX = (u16)v;
                DX = (u16)(v >> 16);
            }
            cpu->eflags = (cpu->eflags & ~0x801UL) | (v >> 8 * k ? 0x801 : 0);
        } else
            return 0;
        break;
    case 0xFE: case 0xFF:
        modrm();
        if (reg < 2)
            eput(k, step(k, eget(k), reg ? -1 : 1));
        else if (reg == 6 && b & 1) {
            v = eget(w);
            cpu->esp = (cpu->esp & ~msp) | ((cpu->esp - (u32)w) & msp);
            wr(base(2) + (cpu->esp & msp), w, v);
        } else
            return 0;
        break;
    case 0x0F:
        b = (u8)fetch(1);
        modrm();
        k = b & 1 ? 2 : 1;
        if (b == 0xB6 || b == 0xB7)
            rput(reg, w, eget(k));
        else if (b == 0xBE)
            rput(reg, w, (u32)(int32_t)(int8_t)eget(1));
        else if (b == 0xBF)
            rput(reg, w, (u32)(int32_t)(int16_t)eget(2));
        else
            return 0;
        break;
    default:
        return 0;
    }
done:
    cpu->eip = ip & mip;
    if (touched)
        vga_seen(wrote != 0);
    return 1;
}

/* Nach einem Zugriff auf die Karte kommt meist gleich der naechste (Schleifen, die Byte fuer Byte
 * kopieren). Anhalten kostet mehr als ein Dutzend nachgebildete Befehle, darum geht es hier
 * weiter: Rechnen, Spruenge, Zugriffe auf die Karte und auf Speicher, der sicher da ist. */
#define AHEAD   12                      /* so viele Befehle ohne Zugriff */
static void insn_ahead(void)
{
    int big = cpu->pm && dpmi_big(cpu->cs), n, left = 2000;
    for (n = AHEAD; n && left && !vga_shows && !cpu->kick && !(cpu->eflags & 0x100); n--, left--) {
        u32 was = cpu->eip & mip, f = cpu->eflags;
        u8 b;
        int k, op;
        w = big ? 4 : 2;
        a32 = big;
        sreg = -1;
        ip = was;
        if ((b = (u8)fetch(1)) == 0x66) {
            w = big ? 2 : 4;
            b = (u8)fetch(1);
        }
        k = b & 1 ? w : 1;
        op = 0;
        if (b < 0x40 && (b & 7) < 4)
            op = 1;
        else if (b < 0x40 && (b & 6) == 4) {            /* AL, EAX mit Zahl */
            u32 v = alu(b >> 3, k, rget(0, k), imm(k));
            if (b >> 3 != 7)
                rput(0, k, v);
        } else if (b >= 0x40 && b < 0x50)
            rput(b & 7, w, step(w, rget(b & 7, w), b & 8 ? -1 : 1));
        else if ((b & 0xF0) == 0x70 || b == 0xEB || b == 0xE2) {
            u32 d = (u32)(int32_t)(int8_t)fetch(1);
            int c = b & 14, yes = c == 0 ? f & 0x800 : c == 2 ? f & 1 : c == 4 ? f & 0x40 :
                c == 6 ? f & 0x41 : c == 8 ? f & 0x80 : c == 10 ? f & 4 :
                c == 12 ? !(f & 0x80) != !(f & 0x800) :
                f & 0x40 || !(f & 0x80) != !(f & 0x800);
            if (b == 0xE2) {
                if (a32)
                    yes = --cpu->ecx != 0;
                else
                    yes = --CX != 0;
            } else if (b == 0xEB)
                yes = 1;
            else if (b & 1)
                yes = !yes;
            if (yes)
                ip += d;
            if (!big)
                ip &= 0xFFFF;
        } else if ((b >= 0x80 && b < 0x8C) || (b & 0xFE) == 0xC6 || (b & 0xFE) == 0xC0 ||
                   (b & 0xFC) == 0xD0)
            op = 1;
        else if (b == 0xFE || b == 0xFF) {
            op = (fetch(1) >> 3 & 7) < 2;
            if (!op)
                return;
        } else
            return;
        if (!op) {
            cpu->eip = ip & mip;
            continue;
        }
        ip = was + (w == (big ? 2 : 4) ? 2 : 1);
        modrm();
        if (mod != 3) {
            if (ONCARD(ea))
                n = AHEAD + 1;
            else if (ea >= 0xA0000 && !dpmi_mine(ea))
                return;
        }
        touched = mod != 3 && ONCARD(ea);
        if (!insn_one())
            return;
    }
}
int insn_page(void)
{
    touched = 1;
    if (!insn_one())
        return 0;
    insn_ahead();
    return 1;
}

/* Rechner ohne Koprozessor: der Befehl laeuft wie im echten ins Leere */
int insn_esc(void)
{
    int big = cpu->pm && dpmi_big(cpu->cs);
    u32 was = ip = cpu->eip & (big ? 0xFFFFFFFFUL : 0xFFFF);
    u8 b;
    a32 = big;
    sreg = -1;
    cs0 = base(1);
    while (ip - was < 8) {
        b = (u8)fetch(1);
        if (b == 0x9B) {
            cpu->eip = ip;
            return 1;
        }
        if ((b & 0xF8) == 0xD8) {
            modrm();
            cpu->eip = big ? ip : ip & 0xFFFF;
            return 1;
        }
        if (b == 0x67)
            a32 = !big;
        else if (b != 0x66 && (b & 0xE7) != 0x26 && b != 0x64 && b != 0x65)
            break;
    }
    return 0;
}
