/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Speicher ueber 640 KB. XMS 3.0 samt HMA und UMBs (wie
 * kernel/v86.c der 6.x, dort steht, welches Programm was braucht) und der
 * Speicher hinter dem EMS-Modul.
 *
 * Alles ist gewoehnlicher Speicher des Programms und bekommt seine Seiten erst
 * beim ersten Zugriff. Was im oberen Speicher erscheint, blendet NKVC_MAP ein. */
#include "box.h"
#define VDD_FLAT
#include "../../include/vdd.h"

#define PG      4096UL
#define HMA     0x100000UL
#define NXH     32
#define EMS_MEM 0x2000000UL             /* Bereich des EMS-Moduls (VS_VRES) */
#define SPARE   64                      /* Seiten, die dem System bleiben */

u32 xms_kb = 2048, ems_kb = 2048;
u8 ems_frame = 0xE0;                    /* erste Seite des Rahmens, 0 = keiner */

static struct { u32 base, kb; u8 used, lock; } xh[NXH];
static u8 *hma, a20_glob, a20_on, hma_used;
static u16 a20_loc;
static u8 umb[0xF0 - 0xC8];             /* 1 = belegt, 2 = Anfang */
static u32 snap;                        /* Gesamtgroesse, die das Programm kennt */

static void move(u8 *d, const u8 *s, u32 n)     /* darf sich ueberlappen */
{
    if (d <= s || d >= s + n)
        memcpy(d, s, n);
    else
        while (n--)
            d[n] = s[n];
}

static int32_t map(u32 at, u32 from, u32 n)
{
    return nk4(NK_VCPU, NKVC_MAP, at, from, n);
}

static u32 room(void)                   /* freie Seiten */
{
    struct nk_sysinfo i;
    if (nk1(NK_SYSINFO, &i) || i.free_pages <= SPARE)
        return 0;
    return i.free_pages - SPARE;
}

/* --- A20 ---------------------------------------------------------------- */

int a20_get(void) { return a20_on; }

/* Aus: 1 MB aufwaerts zeigt auf den Anfang wie beim 8086 */
int a20_set(int on)
{
    if (on == a20_on)
        return 1;
    if (map(HMA, on ? (u32)hma : (u32)box_mem, 16))
        return 0;
    a20_on = (u8)on;
    return 1;
}

/* --- XMS ---------------------------------------------------------------- */

static u32 used(void)
{
    u32 i, u = 0;
    for (i = 0; i < NXH; i++)
        if (xh[i].used)
            u += xh[i].kb;
    return u;
}

/* Gesamt, wie es CMOS und Tabelle melden: bleibt fest, bis das naechste
 * Programm startet, sonst waere bei MEM mehr frei als da */
u32 xms_total(void)
{
    if (!snap) {
        u32 r = room() * 4, u = used();
        snap = (xms_kb < u + r ? xms_kb : u + r) + 1;
    }
    return snap - 1;
}
void xms_fresh(void) { snap = 0; }

static u32 avail(void)
{
    u32 u = used(), t = xms_total(), r = room() * 4;
    t = t > u ? t - u : 0;
    return (t < r ? t : r) & ~3UL;
}

static u8 *entry(u8 *e, unsigned fl, unsigned lk, u32 at, u32 kb)
{
    e[0] = (u8)fl;
    e[1] = (u8)lk;
    *(u32 *)(void *)(e + 2) = at;
    *(u32 *)(void *)(e + 6) = kb;
    return e + 10;
}

/* Tabelle von HIMEM fuer INT 2Fh 4309h: MEM von MS-DOS zaehlt daraus. Die UMBs
 * stehen als belegter Block darin, wie bei EMM386 */
static void table(void)
{
    u8 *h = mp(VBIOS, XMS_TAB), *e = h + 16;
    u32 at = 1088, i, g, u = used(), t = xms_total();
    for (i = 0; i < NXH; i++)
        if (xh[i].used) {
            e = entry(e, 2, xh[i].lock, at, xh[i].kb);
            at += xh[i].kb;
        }
    for (g = 0, i = 0xC8; i < 0xF0; i++)
        if (!ems_frame || i < ems_frame || i >= ems_frame + 16U)
            g += 4;
    e = entry(e, 2, 1, 1088 + t, g);
    if (t > u)
        e = entry(e, 1, 0, at, t - u);
    h[0] = 1;
    h[1] = 10;
    *(u16 *)(void *)(h + 2) = (u16)((u32)(e - h - 16) / 10);
    *(u16 *)(void *)(h + 4) = XMS_TAB + 16;
    *(u16 *)(void *)(h + 6) = VBIOS;
}

/* 0 = seg:off der Box, sonst Versatz im Block */
static u8 *addr(unsigned h, u32 off, u32 len)
{
    if (!h) {
        u32 l = ((off >> 16) << 4) + (off & 0xFFFF);
        return l > NK_VCPU_MEM || len > NK_VCPU_MEM - l ? 0 : box_mem + l;
    }
    if (h > NXH || !xh[h - 1].used || off > xh[h - 1].kb << 10 ||
        len > (xh[h - 1].kb << 10) - off)
        return 0;
    return (u8 *)xh[h - 1].base + off;
}

static u32 get(u32 kb)                  /* Adresse, 0 = kein Speicher */
{
    int32_t r;
    if (kb > avail())
        return 0;
    r = nk3(NK_MEM_ALLOC, 0, kb << 10, NKP_R | NKP_W);
    return r < 0 && r > -4096 ? 0 : (u32)r;
}

static unsigned umb_run(unsigned p)     /* freie Seiten ab p */
{
    unsigned n = 0;
    while (p + n < 0xF0 && !umb[p + n - 0xC8] &&
           (!ems_frame || p + n < ems_frame || p + n >= ems_frame + 16U))
        n++;
    return n;
}

#define FAIL(c)  do { AX = 0; BL = (c); return; } while (0)

void xms(void)
{
    unsigned h = DX, i, n, best, at;
    u32 kb, t;
    u8 *s, *d;

    if (AH >= 0x0A && AH <= 0x0F && AH != 0x0B && (!h || h > NXH || !xh[h - 1].used))
        FAIL(0xA2);
    if ((AH == 0x8E || AH == 0x8F) && (!h || h > NXH || !xh[h - 1].used))
        FAIL(0xA2);
    switch (AH) {
    case 0x00: AX = 0x0300; BX = 0x0301; DX = 1; return;
    case 0x01:
        if (hma_used)
            FAIL(0x91);
        hma_used = 1;
        break;
    case 0x02:
        if (!hma_used)
            FAIL(0x93);
        hma_used = 0;
        break;
    case 0x03: case 0x05:
        if (AH == 3)
            a20_glob = 1;
        else
            a20_loc++;
        if (!a20_set(1))
            FAIL(0x82);
        break;
    case 0x04: case 0x06:
        if (AH == 4)
            a20_glob = 0;
        else if (a20_loc)
            a20_loc--;
        if (!a20_glob && !a20_loc)
            a20_set(0);
        break;
    case 0x07: AX = a20_on; BL = 0; return;
    case 0x08: case 0x88:
        kb = avail();
        if (AH == 0x88) {
            cpu->eax = cpu->edx = kb;
            cpu->ecx = ((1088 + xms_total()) << 10) - 1;
        } else
            AX = DX = (u16)(kb > 0xFFFC ? 0xFFFC : kb);
        BL = kb ? 0 : 0xA0;
        return;
    case 0x09: case 0x89:
        kb = AH == 0x89 ? cpu->edx : DX;
        for (i = 0; i < NXH && xh[i].used; i++)
            ;
        if (i == NXH)
            FAIL(0xA1);
        t = 0;
        if (kb && !(t = get(kb)))
            FAIL(0xA0);
        xh[i].base = t;
        xh[i].kb = (kb + 3) & ~3UL;
        xh[i].used = 1;
        xh[i].lock = 0;
        DX = (u16)(i + 1);
        break;
    case 0x0A:
        if (xh[h - 1].lock)
            FAIL(0xAB);
        if (xh[h - 1].kb)
            nk2(NK_MEM_FREE, xh[h - 1].base, 0);
        xh[h - 1].used = 0;
        break;
    case 0x0B:
        kb = M32(DS, SI);
        s = addr(M16(DS, SI + 4), M32(DS, SI + 6), kb);
        d = addr(M16(DS, SI + 10), M32(DS, SI + 12), kb);
        if (!s)
            FAIL(0xA4);
        if (!d)
            FAIL(0xA6);
        move(d, s, kb);
        BL = 0;
        break;
    case 0x0C:
        if (xh[h - 1].lock == 255)
            FAIL(0xAC);
        xh[h - 1].lock++;
        DX = (u16)(xh[h - 1].base >> 16);
        BX = (u16)xh[h - 1].base;
        break;
    case 0x0D:
        if (!xh[h - 1].lock)
            FAIL(0xAA);
        xh[h - 1].lock--;
        break;
    case 0x0E: case 0x8E:
        for (i = n = 0; i < NXH; i++)
            n += !xh[i].used;
        BH = xh[h - 1].lock;
        if (AH == 0x8E) {
            CX = (u16)n;
            cpu->edx = xh[h - 1].kb;
        } else {
            BL = (u8)n;
            DX = (u16)xh[h - 1].kb;
        }
        break;
    case 0x0F: case 0x8F:
        kb = AH == 0x8F ? cpu->ebx : BX;
        if (kb > 0x3FFFFF)
            FAIL(0xA0);
        kb = (kb + 3) & ~3UL;
        if (xh[h - 1].lock)
            FAIL(0xAB);
        if (kb == xh[h - 1].kb)
            break;
        t = 0;
        if (kb && !(t = get(kb)))
            FAIL(0xA0);
        n = kb < xh[h - 1].kb ? kb : xh[h - 1].kb;
        if (n)
            memcpy((void *)t, (void *)xh[h - 1].base, n << 10);
        if (xh[h - 1].kb)
            nk2(NK_MEM_FREE, xh[h - 1].base, 0);
        xh[h - 1].base = t;
        xh[h - 1].kb = kb;
        break;
    case 0x10:
        n = (DX + 255) >> 8;
        for (best = at = 0, i = 0xC8; i < 0xF0; i++) {
            unsigned r = umb_run(i);
            if (r > best)
                best = r;
            if (!at && n && r >= n)
                at = i;
            if (r)
                i += r - 1;
        }
        if (!at) {
            DX = (u16)(best << 8);
            FAIL(best ? 0xB0 : 0xB1);
        }
        for (i = 0; i < n; i++)
            umb[at + i - 0xC8] = i ? 1 : 2;
        BX = (u16)(at << 8);
        DX = (u16)(n << 8);
        break;
    case 0x11:
        i = DX >> 8;
        if (DX & 0xFF || i < 0xC8 || i >= 0xF0 || umb[i - 0xC8] != 2)
            FAIL(0xB2);
        do {
            umb[i - 0xC8] = 0;
            map(i << 12, 1, 1);
        } while (++i < 0xF0 && umb[i - 0xC8] == 1);
        break;
    default:
        FAIL(0x80);
    }
    AX = 1;
}

/* INT 2Fh: XMS da? 1 = beantwortet */
int mem_2f(void)
{
    if (AX == 0x4300)
        AL = 0x80;
    else if (AX == 0x4310) {
        cpu->es = VBIOS;
        BX = XMS_STUB;
    } else if (AX == 0x4309) {
        table();
        AL = 0x43;
        cpu->es = VBIOS;
        BX = XMS_TAB;
    } else if (AX == 0x1687)
        return dpmi_2f();
    else
        return 0;
    return 1;
}

/* --- Dienste fuer das EMS-Modul ----------------------------------------- */

static u8 *vm;                          /* Bereich, entsteht mit der ersten Seite */
static u32 nres;                        /* zugesagte Seiten */

static u8 *va(unsigned ty, u32 a, u32 len)
{
    if (ty == VA_BOX)
        return a > NK_VCPU_MEM || len > NK_VCPU_MEM - a ? 0 : box_mem + a;
    if (ty == VA_VMEM)
        return !vm || a > EMS_MEM || len > EMS_MEM - a ? 0 : vm + a;
    return ty == VA_MOD ? (u8 *)a : 0;
}

unsigned mem_svc(const struct vdd_svc *k)
{
    u8 *s, *d;
    int32_t r;
    switch (k->fn) {
    case VS_RD: case VS_WR:
        s = va(VA_BOX, k->lin, k->len);
        if (!s)
            return 0xFFFF;
        k->fn == VS_RD ? memcpy((void *)k->buf, s, k->len) : memcpy(s, (void *)k->buf, k->len);
        return 0;
    case VS_COPY:
        s = va(k->ty1, k->lin, k->len);
        d = va(k->ty2, k->lin2, k->len);
        if (!s || !d)
            return 0xFFFF;
        move(d, s, k->len);
        return 0;
    case VS_INFO:
        switch (k->a1) {
        case VI_EMSFRAME: return ems_frame;
        case VI_EMSLIM:   return ems_kb / 16 + 1;
        case VI_VIDEO:    return 3;
        }
        return room() >> 2 > 0xFFFE ? 0xFFFE : room() >> 2;
    case VS_VRES:
        if (!vm) {
            r = nk3(NK_MEM_ALLOC, 0, EMS_MEM, NKP_R | NKP_W);
            if (r < 0 && r > -4096)
                return 0xFFFF;
            vm = (u8 *)r;
        }
        if ((k->lin + k->a1) * PG > EMS_MEM)
            return 0xFFFF;
        nres += k->a1;
        return 0;
    case VS_VFREE:
        nres -= k->a1;
        if (!nres && vm) {              /* alles zurueck, samt den Seiten */
            nk2(NK_MEM_FREE, vm, 0);
            vm = 0;
        }
        return 0;
    case VS_VMAP:
        r = map(k->a1 * PG, k->a3 & 1 ? (u32)vm + k->lin * PG : 1, k->a2);
        return r ? 0xFFFF : 0;
    }
    return 0xFFFF;
}

void mem_init(void)
{
    int32_t r = nk3(NK_MEM_ALLOC, 0, 0x10000, NKP_R | NKP_W);
    hma = (u8 *)r;
    a20_on = 2;
    if ((r < 0 && r > -4096) || !a20_set(0))
        a20_on = 1;                     /* dann bleibt es beim leeren Bereich */
}
