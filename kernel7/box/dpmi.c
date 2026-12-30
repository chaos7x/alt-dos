/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: DPMI-Wirt fuer 16- und 32-Bit-Programme im Protected Mode
 *
 * Verhalten wie kernel/v86.c und kernel/dosx.c der 6.x; dort und in docs/DOSBOX.md
 * steht, welches Programm was braucht. Anders ist der Aufbau: der Wirt laeuft in
 * Ring 3 im selben Adressraum wie das Programm (wie NTVDM), der Kernel fuehrt nur
 * Selektoren (NKVC_LDT) und Code aus. Alles, was ein Programm sieht, haengt an
 * struct host; startet es ein weiteres DPMI-Programm, wartet seine darunter.
 *
 * Der Wechsel zwischen Real und Protected Mode ist immer derselbe: der ganze Stand
 * der einen Seite kommt nach host.c[], die andere laeuft bis zu einem Stummel in
 * F000h (ARPL im Real Mode, HLT im Protected Mode), dann geht es zurueck. */
#include "dpmi.h"
#include "../../include/vdd.h"

/* Stummel in F000h */
#define DP_SW       0x510
#define DP_BACK     0x520               /* +8 RETF, +12 RETFD (0305h) */
#define DP_PM2RM    0x530
#define DP_RM2PM    0x534
#define DP_EXRET    0x540
#define DP_CBRET    0x548
#define DP_HWRET    0x54C
#define DP_MSDOS    0x550
#define DP_TRET     0x750               /* NTR x 4 */
#define DP_EXC      0x580               /* 32 x 4 */
#define DP_CB       0x700
#define DP_STUB     0xC00               /* 256 x 4: HLT; n */

enum { CT_INT, CT_DOS, CT_CALL, CT_DOSAL, CT_DOSFR, CT_HW, CT_MOU, CT_SDA, CT_PM };

#define FL_KEEP     0x0CD5UL
#define FL_ARITH    0x08D5UL
#define EXSTK       0x4000              /* Stapel des Wirts im PM: oben Ausnahmen, */
#define HSLVL       0x380
#define CBSTK       0x2000              /* ab der Mitte Rueckrufe und Interrupts */
#define RESERVE     (512 * 1024)        /* bleibt dem System */

struct host *H;
u32 dpmi_mb;                            /* DPMI_MEMORY_LIMIT + 1, 0 = Vorgabe */
static u32 sda;                         /* Swappable Data Area des DOS, linear */
static u32 avail;                       /* frei, als das erste Programm wechselte */

/* --- Selektoren --------------------------------------------------------- */

int sel_ok(u32 s)
{
    s &= 0xFFFF;
    return s & 4 && H->used[s >> 6] >> (s >> 3 & 7) & 1;
}
static u32 hi(u32 s) { return (u32)(H->ldt[(s & 0xFFFF) >> 3] >> 32); }
u32 dpmi_base(u32 s)
{
    uint64_t d = H->ldt[(s & 0xFFFF) >> 3];
    return s & 4 ? (u32)(d >> 56) << 24 | ((u32)(d >> 16) & 0xFFFFFF) : 0;
}
int dpmi_big(u32 s) { return !(s & 4) || hi(s) >> 22 & 1; }

static void put(u32 i, uint64_t d)
{
    H->ldt[i] = d;
    nk4(NK_VCPU, NKVC_LDT, i, 1, &H->ldt[i]);
}
/* fl: oberes Halbbyte von Byte 6 */
static void desc(u32 i, u32 base, u32 lim, u32 acc, u32 fl)
{
    if (lim > 0xFFFFF) {
        lim >>= 12;
        fl |= 8;
    }
    put(i, (uint64_t)((base & 0xFF000000UL) | (base >> 16 & 0xFF) | acc << 8 |
                      (lim & 0xF0000) | fl << 20) << 32 | base << 16 | (lim & 0xFFFF));
}
u32 sel_len(u32 s)
{
    u32 l = (hi(s) & 0xF0000) | ((u32)H->ldt[(s & 0xFFFF) >> 3] & 0xFFFF);
    return hi(s) & 0x800000 ? (l << 12 | 0xFFF) + 1 : l + 1;
}
void sel_base(u32 s, u32 b)
{
    uint64_t d = H->ldt[(s & 0xFFFF) >> 3] & 0x00FFFF000000FFFFULL;
    put((s & 0xFFFF) >> 3, d | (uint64_t)((b & 0xFF000000UL) | (b >> 16 & 0xFF)) << 32 | b << 16);
}
void sel_lim(u32 s, u32 len)
{
    desc((s & 0xFFFF) >> 3, dpmi_base(s), len - 1, hi(s) >> 8 & 0xFF, hi(s) >> 20 & 5);
}

static void mark(u32 i, int on)
{
    if (on)
        H->used[i >> 3] |= (u8)(1 << (i & 7));
    else
        H->used[i >> 3] &= (u8)~(1 << (i & 7));
}
/* n Eintraege am Stueck, 0 = keine */
static u32 ldt_get(u32 n)
{
    u32 i, k = 0;
    if (!n || n > NK_LDT_MAX)
        return 0;
    for (i = H->hint; i < NK_LDT_MAX && k < n; i++)
        k = H->used[i >> 3] >> (i & 7) & 1 ? 0 : k + 1;
    if (k < n)
        return 0;
    i -= n;
    if (n == 1)
        H->hint = i + 1;
    for (k = 0; k < n; k++) {
        mark(i + k, 1);
        desc(i + k, 0, 0, 0xF2, 0);
    }
    return i;
}
static void ldt_drop(u32 i)
{
    if (i < H->hint && i >= LDT_RES)
        H->hint = i;
    mark(i, 0);
    put(i, 0);
}
static u32 sel_new(u32 base, u32 lim, u32 acc, u32 fl)
{
    u32 i = ldt_get(1);
    if (!i)
        return 0;
    desc(i, base, lim, acc, fl);
    return SEL(i);
}

/* Segment -> Selektor: gleiches Segment, derselbe Selektor (0002h) */
u32 seg_sel(u32 seg)
{
    u32 i, b = (seg & 0xFFFF) << 4;
    uint64_t d;
    if (seg == H->psp)
        return PSPSEL;
    for (i = LDT_RES; i < NK_LDT_MAX; i++) {
        if (!(i & 7) && !H->used[i >> 3]) {
            i += 7;
            continue;
        }
        d = H->ldt[i];
        if (H->used[i >> 3] >> (i & 7) & 1 && (d & 0xFFFFULL) == 0xFFFF &&
            ((u32)(d >> 32) & 0xFFFFFE00UL) == 0xF200 && dpmi_base(SEL(i)) == b)
            return SEL(i);
    }
    return sel_new(b, 0xFFFF, 0xF2, 0);
}

/* Block unter 1 MB: genaue Grenze; 16-Bit-Programme bekommen je 64 KB einen
 * Selektor, der erste gilt fuer alles (0100h) */
u32 blk_sel(u32 b, u32 n)
{
    u32 i, m = H->is32 || !n ? 1 : ((n - 1) >> 16) + 1, k = ldt_get(m);
    if (!k)
        return 0;
    for (i = 0; i < m; i++, b += 0x10000, n -= 0x10000)
        desc(k + i, b, !i || n < 0x10000 ? n - 1 : 0xFFFF, 0xF2, 0);
    return SEL(k);
}
void blk_free(u32 s)
{
    u32 m = H->is32 ? 1 : ((sel_len(s) - 1) >> 16) + 1, i;
    for (i = (s & 0xFFFF) >> 3; m && i < NK_LDT_MAX; m--, i++)
        ldt_drop(i);
}

/* --- Speicher (05xxh) --------------------------------------------------- */

#define PG(n)   (((n) + 4095) & ~4095UL)

u32 mb_room(void)
{
    struct host *h;
    u32 n = avail, l = dpmi_mb ? dpmi_mb - 1 : 256;
    if (l < 1024 && n > l << 20)
        n = l << 20;
    for (h = H; h; h = h->up)
        n = n > h->total ? n - h->total : 0;
    return n & ~4095UL;
}
static u32 mem_get(u32 at, u32 len, u32 prot)
{
    int32_t r = nk3(NK_MEM_ALLOC, at, len, prot);
    return r < 0 ? 0 : (u32)r;
}
#define RWX (NKP_R | NKP_W | NKP_X)

/* Seiten je zugesagt oder nicht: erst wer das trennt, braucht die Liste */
static int mb_map(struct blk *b)
{
    if (!b->map) {
        b->map = (u8 *)mem_get(0, PG(b->len >> 12), RWX);
        if (b->map)
            memset(b->map, 1, b->len >> 12);
    }
    return b->map != 0;
}
void mb_drop(unsigned k)
{
    struct blk *b = &H->b[k];
    u32 i, n = b->len;
    for (i = 0; b->map && i < b->len >> 12; i++)
        if (!b->map[i])
            n -= 4096;
    if (b->map)
        nk2(NK_MEM_FREE, b->map, PG(b->len >> 12));
    nk2(NK_MEM_FREE, b->at, b->len);
    H->total -= n;
    memset(b, 0, sizeof *b);
}
unsigned mb_new(u32 at, u32 len, int com, unsigned *h)
{
    unsigned k;
    len = PG(len);
    for (k = 0; k < NBLK && H->b[k].len; k++)
        ;
    if (k == NBLK)
        return 0x8016;
    if (com && len > mb_room())
        return 0x8013;
    H->b[k].at = mem_get(at, len, com ? RWX : 0);
    if (!H->b[k].at)
        return 0x8012;
    H->b[k].len = len;
    if (com)
        H->total += len;
    else if (mb_map(&H->b[k]))
        memset(H->b[k].map, 0, len >> 12);
    else {
        H->total += len;
        mb_drop(k);
        return 0x8013;
    }
    *h = k;
    return 0;
}
unsigned mb_size(unsigned k, u32 len, int com)
{
    struct blk *b = &H->b[k];
    u32 old = b->len, i, at, n, was = b->at;
    u8 *m = 0;
    len = PG(len);
    if (len <= old) {
        for (i = len; i < old; i += 4096)
            if (!b->map || b->map[i >> 12])
                H->total -= 4096;
        if (len < old)
            nk2(NK_MEM_FREE, b->at + len, old - len);
        if (b->map && PG(len >> 12) < PG(old >> 12))
            nk2(NK_MEM_FREE, (u32)b->map + PG(len >> 12), PG(old >> 12) - PG(len >> 12));
        b->len = len;
        return 0;
    }
    if (com && len - old > mb_room())
        return 0x8013;
    if (b->map || !com) {               /* neue Liste */
        if (!mb_map(b) || (m = (u8 *)mem_get(0, PG(len >> 12), RWX)) == 0)
            return 0x8013;
        memcpy(m, b->map, old >> 12);
        memset(m + (old >> 12), com != 0, (len - old) >> 12);
    }
    at = b->at;
    if (mem_get(at + old, len - old, com ? RWX : 0) != at + old) {
        at = mem_get(0, len, RWX);      /* umziehen, Stueck fuer Stueck */
        if (!at) {
            if (m)
                nk2(NK_MEM_FREE, m, PG(len >> 12));
            return 0x8012;
        }
        for (i = 0; i < old; i += n) {
            n = 4096;
            if (!m || m[i >> 12]) {
                if (!m)
                    n = old - i < 0x40000 ? old - i : 0x40000;
                memcpy(box_mem + at + i, box_mem + was + i, n);
            } else
                nk3(NK_MEM_PROTECT, at + i, n, 0);
            if (m && m[i >> 12] == 2)
                nk3(NK_MEM_PROTECT, at + i, n, NKP_R | NKP_X);
            nk2(NK_MEM_FREE, was + i, n);
        }
        if (!com)
            nk3(NK_MEM_PROTECT, at + old, len - old, 0);
    }
    if (b->map)
        nk2(NK_MEM_FREE, b->map, PG(old >> 12));
    b->map = m;
    b->at = at;
    b->len = len;
    if (com)
        H->total += len - old;
    return 0;
}
/* Handle in SI:DI bzw. ESI: Programme mischen beides */
static unsigned mb_idx(u32 a, u32 b)
{
    u32 h = a & 0xFFFF ? a & 0xFFFF : b & 0xFFFF;
    return !h || h > NBLK || !H->b[h - 1].len ? NBLK : h - 1;
}

/* --- Wechsel ------------------------------------------------------------ */

static u32 rmvec(unsigned n) { return M32(0, n * 4); }

static struct dctx *ctx_push(u32 type)
{
    struct dctx *c;
    if (H->dep >= NCTX)
        return 0;
    c = &H->c[H->dep++];
    c->type = type;
    c->hs = 0;
    memcpy(c->r, cpu, CREGS);
    return c;
}
static void regs_back(const struct dctx *c)     /* ohne Segmente, EIP, ESP, Flags */
{
    cpu->edi = SR(c, edi); cpu->esi = SR(c, esi); cpu->ebp = SR(c, ebp);
    cpu->ebx = SR(c, ebx); cpu->edx = SR(c, edx); cpu->ecx = SR(c, ecx);
    cpu->eax = SR(c, eax);
}
static void rpush(u32 v)
{
    SP = (u16)(SP - 2);
    M16(cpu->ss, SP) = (u16)v;
}

/* Im Real Mode weiter bei to (seg:off), zurueck nach DP_BACK; ohne ss auf dem
 * Stapel des Wirts */
static void rm_go(u32 to, u32 ss, u32 sp, int iret)
{
    if (!ss) {
        ss = H->rmseg;
        sp = RMSTK - (H->dep - 1) * RMLVL;
    }
    cpu->pm = 0;
    cpu->ss = ss;
    cpu->esp = sp;
    if (iret)
        rpush((cpu->eflags & FL_KEEP) | FL_IF | 2);
    rpush(VBIOS);
    rpush(DP_BACK);
    cpu->cs = to >> 16;
    cpu->eip = to & 0xFFFF;
    cpu->eflags = (cpu->eflags & FL_KEEP) | 2;
}
static void rm_segs(void)
{
    cpu->ds = cpu->es = cpu->fs = cpu->gs = H->rmseg;
}

/* v[] auf den Stapel des Programms, 16 oder 32 Bit */
static void ppush(const u32 *v, int n)
{
    u32 m = dpmi_big(cpu->ss) ? 0xFFFFFFFFUL : 0xFFFF, w = H->is32 ? 4 : 2, b = dpmi_base(cpu->ss);
    u32 sp = cpu->esp & m;
    while (n--) {
        sp = (sp - w) & m;
        if (w == 4)
            L32(b + sp) = v[n];
        else
            L16(b + sp) = (u16)v[n];
    }
    cpu->esp = (cpu->esp & ~m) | sp;
}
static void ppop(u32 *v, int n)
{
    u32 m = dpmi_big(cpu->ss) ? 0xFFFFFFFFUL : 0xFFFF, w = H->is32 ? 4 : 2, b = dpmi_base(cpu->ss);
    u32 sp = cpu->esp & m;
    for (; n--; v++, sp = (sp + w) & m)
        *v = w == 4 ? L32(b + sp) : L16(b + sp);
    cpu->esp = (cpu->esp & ~m) | sp;
}
/* an den Handler des Programms; das Interruptflag bleibt, wie es ist: nach
 * einem IRET im Protected Mode kaeme es nicht von selbst zurueck */
static void to_vec(const struct pvec *v)
{
    u32 f[3] = { cpu->eip, cpu->cs, cpu->eflags };
    ppush(f, 3);
    cpu->cs = v->sel;
    cpu->eip = v->off;
    cpu->eflags &= ~0x100UL;
}

static int hooked(unsigned n)
{
    return H->pv[n].sel != H->stub || H->pv[n].off != DP_STUB + n * 4;
}

/* Laeuft das Programm noch, dem H gehoert? Sein Speicher traegt seinen PSP */
static int alive(const struct host *h)
{
    return M16(h->psp - 1, 1) == h->psp;
}
int dpmi_hooked(unsigned n) { return H && hooked(n) && (cpu->pm || alive(H)); }

/* tiefste Stelle auf dem Stapel des Wirts, die noch jemand braucht */
static u32 exlow(u32 top)
{
    u32 i, low = top;
    for (i = 0; i < H->dep; i++)
        if (SR(&H->c[i], pm) && SR(&H->c[i], ss) == H->exss && SR(&H->c[i], esp) < low)
            low = SR(&H->c[i], esp) & ~3UL;
    if (cpu->pm && cpu->ss == H->exss && cpu->esp < low)
        low = cpu->esp & ~3UL;
    return low;
}
/* Ein Handler, der auf dem Stapel des Wirts begann, kann laengst auf einem
 * eigenen laufen (DOS/4GW), wenn der naechste kommt: seine Rahmen liegen noch
 * da, SS zeigt es nicht mehr. Darum bleiben je Eintritt HSLVL Byte frei. */
static void host_stack(void)
{
    u32 i, low = exlow(CBSTK);
    for (i = 0; i < H->dep; i++)
        if (H->c[i].hs && H->c[i].hs - HSLVL < low)
            low = H->c[i].hs - HSLVL;
    if (low < 0x80 || low > CBSTK)
        crash("Zu viele Interrupts ineinander (DPMI)");
    if (H->dep && !H->c[H->dep - 1].hs)     /* Rueckrufe haben keinen eigenen */
        H->c[H->dep - 1].hs = low;
    cpu->esp = low;
    cpu->ss = H->exss;
    cpu->pm = 1;
}

/* Interrupt aus dem Real Mode an den Handler im Protected Mode */
int dpmi_rmint(unsigned n)
{
    struct dctx *c;
    u32 i;
    if (!H || cpu->pm || !dpmi_hooked(n))
        return 0;
    for (i = 0; n == 0x1C && i < H->dep; i++)   /* der Handler gibt ihn nur weiter */
        if (H->c[i].type == CT_PM && H->c[i].lin == n)
            return 0;
    if (!(c = ctx_push(CT_PM)))
        return 0;
    c->lin = n;
    host_stack();
    cpu->cs = H->stub;
    cpu->eip = DP_HWRET;
    cpu->ds = cpu->es = cpu->fs = cpu->gs = 0;
    cpu->eflags = (cpu->eflags & FL_KEEP) | FL_IF | 2;
    to_vec(&H->pv[n]);
    return 1;
}

/* Laeuft der Handler des letzten Takts noch? Handler erlauben Interrupts
 * gleich nach dem EOI; ein nachgeholter Takt kaeme dann mitten hinein und der
 * naechste wieder, bis DOS/4GW (DOOM) der Stapel ausgeht. Deshalb kehrt jeder
 * ueber DP_TRET zurueck. Wer nie zurueckkehrt, haelt die Uhr nur 50 ms an. */
static u32 tback, tlong;                /* zuletzt zurueck, so lange dauerte er */
int dpmi_tbusy(void)
{
    u32 i;
    if (H && tlong > 1000 && box_us() - tback < tlong)
        return 1;                       /* langsamer Rechner: auch das Programm kommt dran */
    for (i = 0; H && i < NTR; i++)
        if (H->tr[i].cs && H->tr[i].since && box_us() - H->tr[i].since < 50000)
            return 1;
    return 0;
}

/* Hardware-Interrupt, clk = Zeitgeber; 0 = der Real Mode ist dran, -1 = spaeter */
/* Laeuft ein Interrupt-Handler im Protected Mode? Er kehrt ueber DP_TRET zurueck,
 * verloren geht die Freigabe dort nicht */
int dpmi_inirq(void)
{
    u32 i;
    for (i = 0; H && i < NTR; i++)
        if (H->tr[i].cs)
            return 1;
    return 0;
}
int dpmi_irq(unsigned n, int clk)
{
    if (!H)
        return 0;
    if (!cpu->pm)
        return M16(0, n * 4 + 2) == VBIOS ? dpmi_rmint(n) : 0;
    if (hooked(n)) {
        u32 i;
        for (i = 0; i < NTR; i++)
            if (!H->tr[i].cs) {
                H->tr[i].cs = cpu->cs;
                H->tr[i].eip = cpu->eip;
                H->tr[i].since = clk ? box_us() | 1 : 0;
                cpu->cs = H->stub;
                cpu->eip = DP_TRET + i * 4;
                break;
            }
        to_vec(&H->pv[n]);
        if (i < NTR)                    /* wie bei einem Interrupt-Gate; der Stummel */
            cpu->eflags &= ~FL_IF;      /* stellt sie wieder an, ein IRET kann es nicht */
        return 1;
    }
    if (!ctx_push(CT_HW))
        return -1;
    rm_segs();
    rm_go(rmvec(n), 0, 0, 1);
    return 1;
}

/* Rueckruf der Maus, waehrend das Programm im Protected Mode ist */
int dpmi_cb(u32 to, const u16 *r, int ps2)
{
    if (!H || !cpu->pm || !ctx_push(CT_MOU))
        return 0;
    rm_segs();
    cpu->eax = r[0]; cpu->ebx = r[1]; cpu->ecx = r[2];
    cpu->edx = r[3]; cpu->esi = r[4]; cpu->edi = r[5];
    if (ps2) {
        u32 sp = RMSTK - (H->dep - 1) * RMLVL - 8, i;
        for (i = 0; i < 4; i++)
            M16(H->rmseg, sp + 6 - i * 2) = r[i];
        rm_go(to, H->rmseg, sp, 0);
    } else
        rm_go(to, 0, 0, 0);
    return 1;
}

int dpmi_mine(u32 a)
{
    static u32 k;                       /* meist derselbe Block wie eben */
    u32 i;
    if (!H || !cpu->pm)
        return 0;
    for (i = 0; i < NBLK; i++, k = (k + 1) % NBLK)
        if (a - H->b[k].at < H->b[k].len && a - H->b[k].at + 4 <= H->b[k].len && !H->b[k].map)
            return 1;
    return 0;
}

static void dpmi_end(void)
{
    struct host *h = H;
    unsigned i, n;
    vdd_event(VDD_EV_PMEND, 0);
    for (i = 0; i < NBLK; i++)
        if (h->b[i].len)
            mb_drop(i);
    nk2(NK_MEM_FREE, h->exlin, EXSTK);
    H = h->up;
    nk2(NK_MEM_FREE, h, PG(sizeof *h));
    if (!H)
        return;
    for (i = NK_LDT_MAX / 8; i && !H->used[i - 1]; i--)
        ;
    for (n = 0; n < i * 8; n += 512)
        nk4(NK_VCPU, NKVC_LDT, n, 512, H->ldt + n);
}
/* Neues Programm in der Box: tote davor aufraeumen */
void dpmi_prog(void)
{
    while (H && !alive(H))
        dpmi_end();
}
static u32 cur_psp(void) { return L16(sda + 0x10); }

/* INT 21h und alles andere ohne Handler: an den Real Mode */
static void reflect(unsigned n, u32 type)
{
    struct dctx *c;
    if ((n == 0x21 && AH == 0x4C) || n == 0x20) {   /* DOS kehrt nicht zurueck */
        u32 seg = H->rmseg;
        cpu->ds = cpu->es = cpu->fs = cpu->gs = H->psp;
        /* endet ein anderer als der, der wechselte, ist es ein Kind im selben
         * Wirt (Borlands RTM schaltet mit 50h um): der Wirt bleibt */
        H->dep++;
        rm_go(rmvec(n), seg, RMSTK - (H->dep - 1) * RMLVL, 1);
        H->dep--;
        if (cur_psp() == H->psp)
            dpmi_end();
        return;
    }
    if (!(c = ctx_push(type)))
        crash("DPMI zu tief verschachtelt");
    rm_segs();
    if (type == CT_DOS && dosx_in(c)) {
        H->dep--;
        cpu->ds = SR(c, ds); cpu->es = SR(c, es);
        cpu->fs = SR(c, fs); cpu->gs = SR(c, gs);
        return;
    }
    rm_go(rmvec(n), 0, 0, 1);
}

static void to_struct(u32 a, u32 fl)
{
    L32(a) = cpu->edi; L32(a + 4) = cpu->esi; L32(a + 8) = cpu->ebp;
    L32(a + 0x10) = cpu->ebx; L32(a + 0x14) = cpu->edx;
    L32(a + 0x18) = cpu->ecx; L32(a + 0x1C) = cpu->eax;
    L16(a + 0x20) = (u16)fl;
    L16(a + 0x22) = ES; L16(a + 0x24) = DS;
    L16(a + 0x26) = (u16)cpu->fs; L16(a + 0x28) = (u16)cpu->gs;
}
static void from_struct(u32 a)
{
    cpu->edi = L32(a); cpu->esi = L32(a + 4); cpu->ebp = L32(a + 8);
    cpu->ebx = L32(a + 0x10); cpu->edx = L32(a + 0x14);
    cpu->ecx = L32(a + 0x18); cpu->eax = L32(a + 0x1C);
    cpu->es = L16(a + 0x22); cpu->ds = L16(a + 0x24);
    cpu->fs = L16(a + 0x26); cpu->gs = L16(a + 0x28);
}

static void enter(void);

/* Der Real Mode ist fertig (F000:DP_BACK) */
static void back(void)
{
    struct dctx *c;
    u32 fl = cpu->eflags, ax = AX, i;

    while (H && !H->dep && H->up)       /* ein Kind endete im Real Mode */
        dpmi_end();
    if (!H || !H->dep)
        crash("DPMI ohne Aufrufer");
    c = &H->c[--H->dep];
    switch (c->type) {
    case CT_DOS:
        if (dosx_out(c)) {
            H->dep++;
            rm_go(rmvec(0x21), 0, 0, 1);
            return;
        }
        fl = cpu->eflags;
        break;
    case CT_CALL:
        to_struct(c->lin, fl);
        regs_back(c);
        fl &= ~FL_CF;                   /* 0300h selbst hat geklappt */
        break;
    case CT_DOSAL:
        i = 0;
        if (!(fl & FL_CF) && !(i = blk_sel(ax << 4, (SR(c, ebx) & 0xFFFF) << 4))) {
            fl |= FL_CF;
            ax = 8;
        }
        {
            u16 bx = BX;
            regs_back(c);
            AX = (u16)ax;
            if (fl & FL_CF)
                BX = bx;
            else
                DX = (u16)i;
        }
        break;
    case CT_DOSFR:
        regs_back(c);
        if (fl & FL_CF)
            AX = (u16)ax;
        break;
    default:                            /* CT_HW, CT_MOU: als waere nichts gewesen */
        if (c->type != CT_INT) {
            memcpy(cpu, c->r, CREGS);
            if (c->type == CT_MOU)
                vdd_cb_done();
            return;
        }
    }
    cpu->pm = 1;
    cpu->eip = SR(c, eip); cpu->cs = SR(c, cs);
    cpu->esp = SR(c, esp); cpu->ss = SR(c, ss);
    cpu->es = SR(c, es); cpu->ds = SR(c, ds);
    cpu->fs = SR(c, fs); cpu->gs = SR(c, gs);
    cpu->eflags = (SR(c, eflags) & ~FL_ARITH) | (fl & FL_ARITH);
}

/* INT n ohne Handler des Programms */
static void dflt(unsigned n)
{
    if (n == 0x31) {
        dp31();
        return;
    }
    if (n == 0x2F) {
        if (AX == 0x1680) {
            box_sleep(10);
            AL = 0;
            return;
        }
        if (AX == 0x1686) {             /* bin ich im Protected Mode? */
            AX = 0;
            return;
        }
        if (AX == 0x168A) {             /* "MS-DOS", wie Windows: INT 21h mit */
            u32 a = dpmi_base(cpu->ds) + OFF(esi);      /* Selektoren */
            if (L32(a) == 0x442D534D && L32(a + 4) == 0x0000534F) {
                AL = 0;
                cpu->es = H->stub;
                H->is32 ? (cpu->edi = DP_MSDOS) : (DI = DP_MSDOS);
                return;
            }
        }
    }
    /* im Real Mode Tabellen oder der Debugger */
    if (n == 0x1D || n == 0x1E || n == 0x1F || n == 0x41 || n == 0x43 || n == 0x44 || n == 0x46)
        return;
    reflect(n, n == 0x21 ? CT_DOS : CT_INT);
}

/* --- INT 31h ------------------------------------------------------------ */

#define ERR(c)  do { AX = (c); cpu->eflags |= FL_CF; return; } while (0)

/* 0506h, 0507h: Zustand von ECX Seiten ab EBX im Block, je ein Wort ab ES:EDX */
static void pages(unsigned k)
{
    struct blk *b = &H->b[k];
    u32 at = dpmi_base(cpu->es) + cpu->edx, lp = cpu->ebx >> 12, i, p;
    if (lp > b->len >> 12 || cpu->ecx > (b->len >> 12) - lp)
        ERR(0x8025);
    if (AX == 0x0507 && !mb_map(b))
        ERR(0x8013);
    for (i = 0; i < cpu->ecx; i++) {
        u8 *m = b->map ? &b->map[lp + i] : 0;
        u32 v = L16(at + i * 2), ty = v & 7, was = m ? *m : 1;
        p = b->at + ((lp + i) << 12);
        if (AX == 0x0506) {             /* 1 beschreibbar, 2 nur lesen */
            L16(at + i * 2) = was == 1 ? 9 : was ? 1 : 0;
            continue;
        }
        if (!ty) {
            if (was) {                  /* der Inhalt geht mit */
                nk2(NK_MEM_FREE, p, 4096);
                mem_get(p, 4096, 0);
                H->total -= 4096;
            }
            *m = 0;
            continue;
        }
        if (ty == 1 && !was) {
            if (!mb_room()) {
                cpu->ecx = i;
                ERR(0x8013);
            }
            H->total += 4096;
        } else if (ty != 1 && (ty != 3 || !was)) {
            cpu->ecx = i;
            ERR(ty == 3 ? 0x8002 : 0x8021);
        }
        *m = v & 8 ? 1 : 2;
        if (was != *m)
            nk3(NK_MEM_PROTECT, p, 4096, *m == 1 ? RWX : NKP_R | NKP_X);
    }
}

static void meminfo(u32 at, int bytes)
{
    u32 r = mb_room(), i;
    for (i = 0; i < (bytes ? 32 : 12); i++)
        L32(at + i * 4) = bytes ? 0 : 0xFFFFFFFFUL;
    if (bytes) {
        L32(at) = L32(at + 4) = L32(at + 0xC) = L32(at + 0x14) = H->total;
        L32(at + 8) = L32(at + 0x10) = L32(at + 0x18) = L32(at + 0x28) = r;
        L32(at + 0x24) = 0x3FFFFFFFUL;
        L32(at + 0x2C) = L32(at + 0x30) = 4096;
    } else {
        L32(at) = r;
        L32(at + 4) = L32(at + 8) = L32(at + 0x10) = L32(at + 0x18) = r >> 12;
    }
}

void dp31(void)
{
    u32 i, k, a, s = BX;
    unsigned h, r;
    uint64_t d;
    struct dctx *c;

    cpu->eflags &= ~FL_CF;
    switch (AX) {
    case 0x0000:
        if (!(k = ldt_get(CX)))
            ERR(0x8011);
        AX = (u16)SEL(k);
        return;
    case 0x0001:
        if (!sel_ok(s))
            ERR(0x8022);
        ldt_drop(s >> 3);
        if (((cpu->ds ^ s) & 0xFFF8) == 0) cpu->ds = 0;
        if (((cpu->es ^ s) & 0xFFF8) == 0) cpu->es = 0;
        if (((cpu->fs ^ s) & 0xFFF8) == 0) cpu->fs = 0;
        if (((cpu->gs ^ s) & 0xFFF8) == 0) cpu->gs = 0;
        return;
    case 0x0002:
        if (!(k = seg_sel(s)))
            ERR(0x8011);
        AX = (u16)k;
        return;
    case 0x0003: AX = 8; return;
    case 0x0004: case 0x0005: return;   /* sperren: nichts zu tun */
    case 0x0006:
        if (!sel_ok(s))
            ERR(0x8022);
        a = dpmi_base(s);
        CX = (u16)(a >> 16);
        DX = (u16)a;
        return;
    case 0x0007:
        if (!sel_ok(s))
            ERR(0x8022);
        sel_base(s, (u32)CX << 16 | DX);
        return;
    case 0x0008:
        if (!sel_ok(s))
            ERR(0x8022);
        desc(s >> 3, dpmi_base(s), (u32)CX << 16 | DX, hi(s) >> 8 & 0xFF, hi(s) >> 20 & 7);
        return;
    case 0x0009:                        /* DPL immer 3, wie andere Wirte (iMUSE setzt 93h) */
        if (!sel_ok(s))
            ERR(0x8022);
        if (!(CL & 0x10))
            ERR(0x8021);
        d = H->ldt[s >> 3] & 0xFF0F00FFFFFFFFFFULL;
        put(s >> 3, d | (uint64_t)((u32)(CL | 0xE0) << 8 | (u32)(CH & 0xD0) << 16) << 32);
        return;
    case 0x000A:
        if (!sel_ok(s) || !(k = ldt_get(1)))
            ERR(0x8022);
        put(k, (H->ldt[s >> 3] & 0xFFFF00FFFFFFFFFFULL) | (uint64_t)0xF200 << 32);
        AX = (u16)SEL(k);
        return;
    case 0x000B: case 0x000C:
        if (!sel_ok(s))
            ERR(0x8022);
        a = dpmi_base(cpu->es) + OFF(edi);
        if (AX == 0x0B)
            memcpy(box_mem + a, &H->ldt[s >> 3], 8);
        else {
            memcpy(&d, box_mem + a, 8);
            if (!(d >> 44 & 1))
                ERR(0x8021);
            put(s >> 3, d | (uint64_t)0x6000 << 32);
        }
        return;
    case 0x000D:
        if (!(s & 4) || s >> 3 >= LDT_RES)
            ERR(0x8022);
        if (sel_ok(s))
            ERR(0x8011);
        mark(s >> 3, 1);
        desc(s >> 3, 0, 0, 0xF2, 0);
        return;
    case 0x0100: case 0x0101:
        k = AX;
        if (k == 0x101 && !sel_ok(DX))
            ERR(0x8022);
        if (!ctx_push(k == 0x100 ? CT_DOSAL : CT_DOSFR))
            ERR(0x8010);
        rm_segs();
        if (k == 0x101) {
            cpu->es = dpmi_base(DX) >> 4;
            blk_free(DX);
            AX = 0x4900;
        } else
            AX = 0x4800;
        rm_go(rmvec(0x21), 0, 0, 1);
        return;
    case 0x0102:
        if (!sel_ok(DX))
            ERR(0x8022);
        if (H->is32 || BX <= 0x1000) {
            c = ctx_push(CT_INT);
            if (!c)
                ERR(0x8010);
            sel_lim(DX, (u32)BX << 4);
            H->dep--;
        }
        ERR(8);
    case 0x0200:
        CX = M16(0, BL * 4 + 2);
        DX = M16(0, BL * 4);
        return;
    case 0x0201:
        M16(0, BL * 4 + 2) = CX;
        M16(0, BL * 4) = DX;
        return;
    case 0x0202: case 0x0203: case 0x0204: case 0x0205: {
        struct pvec *v = AX < 0x0204 ? &H->ev[BL & 31] : &H->pv[BL];
        if (AX < 0x0204 && BL > 31)
            ERR(0x8021);
        if (!(AX & 1)) {
            CX = v->sel;
            cpu->edx = v->off;
            return;
        }
        if (AX == 0x0203 || AX == 0x0205) {
            if (!sel_ok(CX))
                ERR(0x8022);
            v->sel = CX;
            v->off = OFF(edx);
            if (AX == 0x0205)
                vdd_event(VDD_EV_PMHOOK, BL);
        }
        return;
    }
    case 0x0300: case 0x0301: case 0x0302: {
        u32 fn = AX, to, nw = CX, n = BL, rss, rsp, m = dpmi_big(cpu->ss) ? ~0UL : 0xFFFF;
        u32 st = dpmi_base(cpu->ss) + (cpu->esp & m);
        a = dpmi_base(cpu->es) + OFF(edi);
        if (!(c = ctx_push(CT_CALL)))
            ERR(0x8010);
        c->lin = a;
        from_struct(a);
        to = L32(a + 0x2A);
        rsp = L16(a + 0x2E);
        rss = L16(a + 0x30);
        cpu->eflags = L16(a + 0x20);
        if (fn == 0x0300)
            to = rmvec(n);
        if (!rss) {
            rss = H->rmseg;
            rsp = RMSTK - (H->dep - 1) * RMLVL;
            if (nw > 64)
                nw = 0;
        }
        if (nw < rsp >> 1)
            for (rsp -= 2 * nw, i = 0; i < nw; i++)
                M16(rss, rsp + 2 * i) = L16(st + 2 * i);
        rm_go(to, rss, rsp, fn != 0x0301);
        return;
    }
    case 0x0303:
        for (k = 0; k < NCB && H->cb[k].psel; k++)
            ;
        if (k == NCB)
            ERR(0x8015);
        H->cb[k].psel = DS;
        H->cb[k].poff = OFF(esi);
        H->cb[k].ssel = ES;
        H->cb[k].soff = OFF(edi);
        CX = VBIOS;
        DX = (u16)(DP_CB + k * 4);
        return;
    case 0x0304:
        k = (DX - DP_CB) >> 2;
        if (CX != VBIOS || DX < DP_CB || k >= NCB || !H->cb[k].psel)
            ERR(0x8024);
        H->cb[k].psel = 0;
        return;
    case 0x0305:                        /* nichts zu sichern */
        AX = 0;
        BX = VBIOS;
        CX = DP_BACK + 8;
        SI = H->stub;
        cpu->edi = H->is32 ? DP_BACK + 12 : DP_BACK + 8;
        return;
    case 0x0306:
        BX = VBIOS;
        CX = DP_RM2PM;
        SI = H->stub;
        cpu->edi = DP_PM2RM;
        return;
    case 0x0400:
        AX = 0x0100;
        BX = 3;
        CL = 4;
        DX = 0x0870;
        return;
    case 0x0401:
        a = dpmi_base(cpu->es) + OFF(edi);
        memset(box_mem + a, 0, 128);
        L16(a) = 7;
        memcpy(box_mem + a + 2, "AT-DOS", 6);
        AX = 0x0030;                    /* genullt, Schreibschutz */
        CX = DX = 0;
        return;
    case 0x0500: meminfo(dpmi_base(cpu->es) + OFF(edi), 0); return;
    case 0x050B: meminfo(dpmi_base(cpu->es) + OFF(edi), 1); return;
    case 0x0501: case 0x0503:
        a = (u32)BX << 16 | CX;
        if (!a || a > 0x7FFF0000UL)
            ERR(a ? 0x8012 : 0x8021);
        if (AX == 0x0501)
            r = mb_new(0, a, 1, &h);
        else {
            if ((h = mb_idx(SI, DI)) == NBLK)
                ERR(0x8023);
            r = mb_size(h, a, 1);
        }
        if (r)
            ERR(r);
        a = H->b[h].at;
        BX = (u16)(a >> 16);
        CX = (u16)a;
        SI = (u16)(h + 1);
        DI = 0;
        return;
    case 0x0502:
        if ((h = mb_idx(SI, DI)) == NBLK)
            ERR(0x8023);
        mb_drop(h);
        return;
    case 0x0504:                        /* EBX Adresse, ECX Groesse, EDX Bit 0: zugesagt */
        if (cpu->ebx & 0xFFF)
            ERR(0x8025);
        if (!cpu->ecx || cpu->ecx > 0x7FFF0000UL)
            ERR(0x8021);
        if ((r = mb_new(cpu->ebx, cpu->ecx, DX & 1, &h)) != 0)
            ERR(r);
        cpu->ebx = H->b[h].at;
        cpu->esi = h + 1;
        return;
    case 0x0505: {
        u32 o, l;
        if ((h = mb_idx(cpu->esi >> 16, cpu->esi)) == NBLK)
            ERR(0x8023);
        if (!cpu->ecx || cpu->ecx > 0x7FFF0000UL)
            ERR(0x8021);
        o = H->b[h].at;
        l = H->b[h].len;
        if ((r = mb_size(h, cpu->ecx, DX & 1)) != 0)
            ERR(r);
        a = H->b[h].at;
        if (DX & 2 && a != o)           /* DI Selektoren ab ES:EBX nachziehen */
            for (i = 0; i < DI; i++) {
                s = L16(dpmi_base(cpu->es) + cpu->ebx + i * 2);
                if (sel_ok(s) && dpmi_base(s) - o < l)
                    sel_base(s, dpmi_base(s) - o + a);
            }
        cpu->ebx = a;
        cpu->esi = h + 1;
        return;
    }
    case 0x0506: case 0x0507:
        if ((h = mb_idx(cpu->esi >> 16, cpu->esi)) == NBLK)
            ERR(0x8023);
        pages(h);
        return;
    case 0x050A:
        if ((h = mb_idx(SI, DI)) == NBLK)
            ERR(0x8023);
        SI = (u16)(H->b[h].len >> 16);
        DI = (u16)H->b[h].len;
        BX = (u16)(H->b[h].at >> 16);
        CX = (u16)H->b[h].at;
        return;
    case 0x0600: case 0x0601: case 0x0602: case 0x0603: case 0x0702: case 0x0703:
        return;                         /* ausgelagert wird nichts */
    case 0x0604:
        BX = 0;
        CX = 4096;
        return;
    case 0x0900: case 0x0901: case 0x0902:
        k = (cpu->eflags & FL_IF) != 0;
        if (AX == 0x0900)
            cpu->eflags &= ~FL_IF;
        else if (AX == 0x0901)
            cpu->eflags |= FL_IF;
        AL = (u8)k;
        return;
    }
    ERR(0x8001);
}

/* --- Ausnahmen ---------------------------------------------------------- */

/* Rahmen nach DPMI 0.9 auf dem Stapel des Wirts, Ruecksprung mit RETF. Faellt
 * eine, waehrend ein Handler noch dort laeuft, kommt sie 256 Byte darunter */
static void exc(unsigned n, u32 err)
{
    static const char *const nm[] = { "Teilen durch 0", "Einzelschritt", 0, "Haltepunkt",
        "\x9A" "berlauf", "Grenze \x81" "berschritten", "ung\x81ltiger Befehl", "kein Koprozessor" };
    u32 low = exlow(EXSTK), f[8] = { DP_EXRET, H->stub, err, cpu->eip, cpu->cs, cpu->eflags,
                                     cpu->esp, cpu->ss };
    if (n > 31 || (H->ev[n].sel == H->stub && H->ev[n].off == DP_EXC + n * 4))
        crash(n < 8 && nm[n] ? nm[n] : n == 14 ? "Speicherzugriff (DPMI)" : "Schutzverletzung (DPMI)");
    if (low < CBSTK) {
        u32 i;                          /* Rueckrufe liegen dort auch: nur Handler zaehlen */
        low = EXSTK;
        for (i = 0; i < H->dep; i++)
            if (SR(&H->c[i], pm) && SR(&H->c[i], ss) == H->exss &&
                SR(&H->c[i], esp) >= CBSTK && SR(&H->c[i], esp) < low)
                low = SR(&H->c[i], esp) & ~3UL;
        if (cpu->ss == H->exss && cpu->esp >= CBSTK && cpu->esp < low)
            low = cpu->esp & ~3UL;
    }
    if (low < EXSTK)
        low -= 0x100;
    if (low < CBSTK + 0x200)
        crash("Ausnahme im Ausnahme-Handler (DPMI)");
    cpu->ss = H->exss;
    cpu->esp = low;
    ppush(f, 8);
    cpu->cs = H->ev[n].sel;
    cpu->eip = H->ev[n].off;
    cpu->eflags &= ~(0x100UL | FL_IF);
}
static void exc_ret(void)               /* hinter dem RETF des Handlers */
{
    u32 f[6];
    ppop(f, 6);
    cpu->eip = f[1]; cpu->cs = f[2] & 0xFFFF;
    cpu->eflags = (f[3] & (FL_KEEP | 0x100 | FL_IF)) | 2;
    cpu->esp = f[4]; cpu->ss = f[5] & 0xFFFF;
}

/* Callback (0303h) aus dem Real Mode */
static void cb_call(unsigned k)
{
    u32 a, sp = SP;
    if (!H || k >= NCB || !H->cb[k].psel)
        crash("DPMI-Callback ohne Prozedur");
    a = dpmi_base(H->cb[k].ssel) + H->cb[k].soff;
    to_struct(a, cpu->eflags);
    L16(a + 0x2A) = (u16)cpu->eip; L16(a + 0x2C) = (u16)cpu->cs;
    L16(a + 0x2E) = SP; L16(a + 0x30) = (u16)cpu->ss;
    desc(H->cbss >> 3, (cpu->ss & 0xFFFF) << 4, 0xFFFF, 0xF2, 0);
    host_stack();
    cpu->cs = H->stub;
    cpu->eip = DP_CBRET;
    cpu->eflags = (cpu->eflags & FL_KEEP) | 2;
    to_vec(&(struct pvec){ H->cb[k].poff, H->cb[k].psel });
    cpu->ds = H->cbss;
    cpu->es = H->cb[k].ssel;
    cpu->fs = cpu->gs = 0;
    cpu->esi = sp;
    cpu->edi = H->cb[k].soff;
}
static void cb_ret(void)                /* ES:(E)DI = Struktur: so geht es weiter */
{
    u32 a = dpmi_base(cpu->es) + OFF(edi);
    from_struct(a);
    cpu->eflags = L16(a + 0x20) | 2UL;
    cpu->eip = L16(a + 0x2A); cpu->cs = L16(a + 0x2C);
    cpu->esp = L16(a + 0x2E); cpu->ss = L16(a + 0x30);
    cpu->pm = 0;
}

/* HLT in einem Stummel */
static void stub(u32 ip)
{
    u32 f[3];
    if (ip >= DP_STUB && ip < DP_STUB + 0x400 && !(ip & 3)) {
        unsigned n = (ip - DP_STUB) >> 2;       /* Standard-Vektor: erst das IRET */
        ppop(f, 3);
        cpu->eip = f[0];
        cpu->cs = f[1] & 0xFFFF;
        cpu->eflags = (f[2] & (FL_KEEP | FL_IF)) | 2;
        if ((n & 0xF8) == 8 || (n & 0xF8) == 0x70) {    /* Hardware */
            if (n != 8 && n != 9 && vec_def(n)) {       /* niemand da: quittieren */
                dev_eoi(n < 16 ? n - 8 : n - 0x70 + 8);
                return;
            }
            reflect(n, CT_HW);
        } else
            dflt(n);
        return;
    }
    if (ip >= DP_TRET && ip < DP_TRET + NTR * 4) {
        ip = (ip - DP_TRET) >> 2;
        cpu->cs = H->tr[ip].cs;
        cpu->eip = H->tr[ip].eip;
        cpu->eflags |= FL_IF;               /* sonst waere er nicht gekommen */
        H->tr[ip].cs = 0;
        if (H->tr[ip].since) {
            tback = box_us();
            tlong = tback - H->tr[ip].since;
        }
        return;
    }
    if (ip >= DP_EXC && ip < DP_EXC + 128) {    /* der Handler gibt weiter */
        ip = (ip - DP_EXC) >> 2;
        cpu->esp += H->is32 ? 8 : 4;
        exc_ret();
        if (ip > 5)
            crash("Schutzverletzung (DPMI)");
        reflect(ip, CT_INT);
        return;
    }
    switch (ip) {
    case DP_EXRET: exc_ret(); return;
    case DP_CBRET: cb_ret(); return;
    case DP_HWRET:
        if (H->dep && H->c[H->dep - 1].type == CT_PM)
            memcpy(cpu, H->c[--H->dep].r, CREGS);
        return;
    case DP_MSDOS:                      /* Dienste von Windows: keine */
        ppop(f, 2);
        cpu->eip = f[0];
        cpu->cs = f[1] & 0xFFFF;
        cpu->eflags |= FL_CF;
        return;
    case DP_PM2RM:
        cpu->ds = AX; cpu->es = CX; cpu->ss = DX;
        cpu->esp = BX;
        cpu->cs = SI;
        cpu->eip = DI;
        cpu->fs = cpu->gs = 0;
        cpu->eflags = (cpu->eflags & (FL_KEEP | FL_IF)) | 2;
        cpu->pm = 0;
        return;
    }
    crash("DPMI: unbekannter Stummel");
}

/* Der Protected Mode kam heraus: Ausnahme cpu->addr, Fehlercode cpu->write.
 * 0 = ein Befehl, den op() nachbildet */
int dpmi_trap(void)
{
    u32 n = cpu->addr, e = cpu->write, lin;
    if (n == 3 || n == 4) {             /* INT3, INTO: EIP steht dahinter */
        hooked(n) ? to_vec(&H->pv[n]) : exc(n, 0);
        return 1;
    }
    if (n == 13 && e & 2) {             /* INT n */
        n = e >> 3;
        cpu->eip += 2;
        if (!dpmi_big(cpu->cs))
            cpu->eip &= 0xFFFF;
        if (!hooked(n))
            dflt(n);
        else {                          /* wie in der 6.x: DOS/4GW vertraegt im */
            to_vec(&H->pv[n]);          /* Eintritt keinen Interrupt und stellt */
            cpu->eflags &= ~FL_IF;      /* sie danach selbst wieder an */
        }
        return 1;
    }
    if (n == 7 && insn_esc())           /* ohne Koprozessor ins Leere */
        return 1;
    if (n != 13 || e) {
        exc(n, e);
        return 1;
    }
    if ((cpu->cs & 0xFFFF) == H->stub) {
        lin = cpu->eip & 0xFFFF;
        if (M8(VBIOS, lin) == 0xF4) {
            stub(lin);
            return 1;
        }
    }
    return 0;
}
void dpmi_fault(void) { exc(cpu->addr, cpu->write); }
void dpmi_page(void) { exc(14, cpu->write << 1 | 4); }
void dpmi_fpu(void) { hooked(0x75) ? to_vec(&H->pv[0x75]) : exc(16, 0); }

/* --- Eintritt ----------------------------------------------------------- */

int dpmi_2f(void)
{
    if (dpmi_mb == 1)                   /* DPMI_MEMORY_LIMIT=0: keins */
        return 0;
    AX = 0;
    BX = 1;
    CL = 4;
    DX = 0x0100;
    SI = HOSTMEM >> 4;
    cpu->es = VBIOS;
    DI = DP_SW;
    return 1;
}

static void enter(void)
{
    struct nk_sysinfo si;
    struct host *h;
    u32 psp = cur_psp(), i, env, ip = M16(cpu->ss, SP), cs = M16(cpu->ss, SP + 2);
    u32 cd, dd, sd;

    while (H && (!alive(H) || H->psp == psp))
        dpmi_end();
    if (!H) {
        nk1(NK_SYSINFO, &si);
        avail = si.free_pages << 12;
        avail = avail > RESERVE ? avail - RESERVE : 0;
    }
    h = (struct host *)mem_get(0, PG(sizeof *h), RWX);
    if (!h) {
        cpu->eflags |= FL_CF;
        return;
    }
    h->exlin = mem_get(0, EXSTK, RWX);
    if (!h->exlin) {
        nk2(NK_MEM_FREE, h, PG(sizeof *h));
        cpu->eflags |= FL_CF;
        return;
    }
    h->up = H;
    H = h;
    if (h->up)                          /* nichts vom Elternprogramm stehen lassen */
        for (i = 0; i < NK_LDT_MAX && (i < 512 || h->up->used[i >> 3]); i += 512)
            nk4(NK_VCPU, NKVC_LDT, i, 512, h->ldt + i);
    h->is32 = AL & 1;
    h->rmseg = ES;
    h->psp = (u16)psp;
    h->hint = LDT_RES;
    env = M16(psp, 0x2C);
    cd = sel_new(cs << 4, 0xFFFF, 0xFA, 0);
    dd = sel_new((u32)DS << 4, 0xFFFF, 0xF2, 0);
    sd = sel_new((cpu->ss & 0xFFFF) << 4, 0xFFFF, 0xF2, 0);
    sel_new(psp << 4, 0xFF, 0xF2, 0);
    M16(psp, 0x2C) = (u16)sel_new(env << 4, 0x7FFF, 0xF2, 0);
    h->stub = (u16)sel_new(0xF0000, 0xFFFF, 0xFA, 0);
    h->exss = (u16)sel_new(h->exlin, EXSTK - 1, 0xF2, h->is32 ? 4 : 0);
    h->cbss = (u16)sel_new(0, 0xFFFF, 0xF2, 0);
    for (i = 0; i < 256; i++) {
        h->pv[i].sel = h->stub;
        h->pv[i].off = DP_STUB + i * 4;
    }
    for (i = 0; i < 32; i++) {
        h->ev[i].sel = h->stub;
        h->ev[i].off = DP_EXC + i * 4;
    }
    h->dta_sel = PSPSEL;
    h->dta_off = 0x80;

    cpu->pm = 1;
    cpu->eip = ip;
    cpu->cs = cd;
    cpu->esp = (SP + 4) & 0xFFFF;
    cpu->ss = sd;
    cpu->ds = dd;
    cpu->es = PSPSEL;
    cpu->fs = cpu->gs = 0;
    cpu->eflags = (cpu->eflags & (FL_KEEP & ~FL_CF)) | FL_IF | 2;
    /* oben leer: 16-Bit-Code, der sich als 32 Bit anmeldet, setzt nur unten */
    cpu->eax &= 0xFFFF; cpu->ebx &= 0xFFFF; cpu->ecx &= 0xFFFF; cpu->edx &= 0xFFFF;
    cpu->esi &= 0xFFFF; cpu->edi &= 0xFFFF; cpu->ebp &= 0xFFFF;
}

/* ARPL bei F000:ip; 0 = nicht von uns */
int dpmi_stub(u32 ip)
{
    static u32 save[17];
    static u8 ask;
    if (ip == DP_SW) {
        if (sda) {
            enter();
            return 1;
        }
        memcpy(save, cpu, CREGS);       /* einmal das DOS fragen, wo es den */
        ask = 1;                        /* laufenden PSP fuehrt */
        rpush(cpu->eflags);
        rpush(VBIOS);
        rpush(DP_BACK);
        AX = 0x5D06;
        cpu->cs = M16(0, 0x86);
        cpu->eip = M16(0, 0x84);
        return 1;
    }
    if (ip == DP_BACK) {
        if (ask) {
            ask = 0;
            sda = ((u32)DS << 4) + SI;
            memcpy(cpu, save, CREGS);
            enter();
        } else
            back();
        return 1;
    }
    if (ip == DP_RM2PM && H) {
        if (!sel_ok(SI) || !sel_ok(DX))
            crash("DPMI: ung\x81ltiger Selektor");
        cpu->ds = AX; cpu->es = CX; cpu->ss = DX;
        cpu->esp = H->is32 ? cpu->ebx : BX;
        cpu->cs = SI;
        cpu->eip = OFF(edi);
        cpu->fs = cpu->gs = 0;
        cpu->eflags = (cpu->eflags & FL_KEEP) | FL_IF | 2;
        cpu->pm = 1;
        return 1;
    }
    if (ip >= DP_CB && ip < DP_CB + NCB * 4) {
        cb_call((ip - DP_CB) >> 2);
        return 1;
    }
    return 0;
}

void dpmi_init(void)
{
    static const u16 at[] = { DP_PM2RM, DP_EXRET, DP_CBRET, DP_HWRET, DP_MSDOS };
    u32 i;
    M32(VBIOS, DP_SW) = 0x90CBE263;     /* ARPL; RETF */
    M32(VBIOS, DP_BACK) = 0x9090E363;
    M32(VBIOS, DP_BACK + 8) = 0x909090CB;
    M32(VBIOS, DP_BACK + 12) = 0x9090CB66;
    M32(VBIOS, DP_RM2PM) = 0x9090E463;
    for (i = 0; i < NCB; i++)
        M32(VBIOS, DP_CB + i * 4) = 0x9090E563;
    for (i = 0; i < sizeof at / sizeof *at; i++)
        M32(VBIOS, at[i]) = 0x909090F4;
    for (i = 0; i < NTR; i++)
        M32(VBIOS, DP_TRET + i * 4) = 0x909090F4;
    for (i = 0; i < 32; i++)
        M32(VBIOS, DP_EXC + i * 4) = 0x909090F4;
    for (i = 0; i < 256; i++)
        M32(VBIOS, DP_STUB + i * 4) = 0x909090F4;
}
