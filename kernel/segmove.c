/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.8 - Segmente zusammenschieben (KTEXT3; seit 5.4 in kernel.c, dort
 * war das erste Codesegment voll). Aufrufer: mem_get, kf_mem_shrink.
 *
 * Bei vollem Speicher laeuft seg_compact fuer jedes Segment, das ein
 * grosses Programm holt. Bis zur 5.7 fragte es dabei jede Einheit einzeln
 * (mem_used) und jeden der bis zu 8192 LDT-Eintraege je Task zweimal mit
 * allen Regeln: Word verbrachte auf einem 286 mit 4 MB die Haelfte der
 * Rechenzeit hier (gemessen in 86Box, 28.12.2026). Jetzt byteweise ueber
 * die Belegungskarte, und die Regeln nur fuer Eintraege, die in Frage
 * kommen.
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "segmove.h"
#include "k2.h"                         /* KTEXT3: Hilfen ueber Thunks    */

unsigned __far kf_mem_top(void);
void __far kf_mem_take(unsigned u);

#define MAP     ((unsigned char __far *)MK_FP(MEMMAP_SEL, 0))
#define UBIT(u) ((unsigned char)(1 << ((u) & 7)))
#define USED(u) (MAP[(u) >> 3] & UBIT(u))

/* alle Datensegmente im RAM von Task t: i, d (Vorauswahl vor seg_movable) */
#define EACH_SEG(t, i, d) \
    for (i = 1; i += ldt_skip(LDT(t, i), LDTN(t) - i), d = LDT(t, i), i < LDTN(t); i++)

static int task_skip(int t)
{
    return task[t].state == T_FREE || t == rb_task || (t == current ? !seg_cur : t == klock);
}

static unsigned seg_units(int t, unsigned i)
{
    return i == 1 ? task[t].img_cnt : (LDT(t, i)->limit >> 8) + 1;
}

static void seg_copy(unsigned to, unsigned from, unsigned k)
{
    scratch_map((unsigned long)from << 8, k * MEM_UNIT - 1);
    scratch2_map((unsigned long)to << 8, k * MEM_UNIT - 1);
    far_copy(SCRATCH2, 0, SCRATCH, 0, k == 256 ? 0x8000 : k * MEM_UNIT);
    if (k == 256)
        far_copy(SCRATCH2, 0x8000, SCRATCH, 0x8000, 0x8000);
}

static void seg_base(int t, unsigned i, unsigned u)
{
    struct desc __far *d = LDT(t, i);
    d->base_lo = (unsigned short)(u << 8);
    d->base_hi = (unsigned char)(u >> 8);
    if (i == 1)
        task[t].img_unit = u;
}

/* bm[i] = map[i] & ~bm[i]: aus "verschiebbar" wird "fest" (w Worte) */
static void fix_map(unsigned char __far *bm, unsigned msel, unsigned w);
#pragma aux fix_map = "push ds" "mov ds,ax" "xor si,si" "cld" \
    "l1: lodsw" "not word ptr es:[di]" "and es:[di],ax" "inc di" "inc di" "loop l1" "pop ds" \
    __parm [__es __di] [__ax] [__cx] __modify [__ax __si __di __cx];
/* wie viele der n > 0 Bytes ab p sind gleich v bzw. bis zum ersten v */
static unsigned run_of(const unsigned char __far *p, unsigned n, unsigned char v);
#pragma aux run_of = "mov dx,cx" "cld" "repe scasb" "je l1" "inc cx" "l1: sub dx,cx" \
    __parm [__es __di] [__cx] [__al] __value [__dx] __modify [__di __cx];
static unsigned run_to(const unsigned char __far *p, unsigned n, unsigned char v);
#pragma aux run_to = "mov dx,cx" "cld" "repne scasb" "jne l1" "inc cx" "l1: sub dx,cx" \
    __parm [__es __di] [__cx] [__al] __value [__dx] __modify [__di __cx];

/* belegte unter den acht Einheiten ab b * 8. Eigene Funktion statt eines
   Zeigers in win_find: dort verlor Watcom dessen Selektor (#GP) */
static unsigned used8(unsigned b)
{
    static const unsigned char pop[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };
    unsigned char m = MAP[b];
    return pop[m & 15] + pop[m >> 4];
}

/* Fenster aus n Einheiten ohne etwas Festes (fx: Bit je Einheit), in dem
   nicht schon alle frei sind -> erste Einheit, 0 = keins. Erst das mit dem
   wenigsten Belegten, auf ganze Bytes gerundet: wenig zu kopieren, und das
   Wenige findet anderswo eher Platz (das erste beste scheiterte bei Word
   in vier von fuenf Faellen daran) */
static unsigned win_find(const unsigned char __far *fx, unsigned n, unsigned top)
{
    unsigned b, e, u, run, sum, end = top >> 3, w = (n + 7) >> 3;
    unsigned best = 0xFFFF, at = 0, mv = 0;

    for (b = 1; b < end; b = e) {
        b += run_to(fx + b, end - b, 0);
        if (b >= end)
            break;
        e = b + run_of(fx + b, end - b, 0);     /* b..e-1 ohne Festes     */
        if (e - b < w)
            continue;
        for (sum = 0, u = b; u < e; u++) {
            sum += used8(u);
            if (u - b >= w)
                sum -= used8(u - w);
            if (u - b + 1 >= w && sum && sum < best) {
                best = sum;
                at = (u + 1 - w) << 3;
            }
        }
    }
    if (at)
        return at;
    for (u = 8, run = 0; u < top; u++) {        /* sonst das erste genaue */
        if (!(u & 7) && u >> 3 < end && (b = run_of(fx + (u >> 3), end - (u >> 3), 0xFF)) != 0) {
            run = 0;
            u += (b << 3) - 1;
            continue;
        }
        if (fx[u >> 3] & UBIT(u)) {
            run = 0;
            continue;
        }
        if (USED(u))
            mv = u + 1;                 /* hinter dem letzten Belegten    */
        if (++run >= n && mv > u + 1 - n)
            return u + 1 - n;
    }
    return 0;
}

int __far seg_compact(unsigned n)
{
    unsigned top = kf_mem_top(), u, p, e, q, i, k, s, nu, nm = 0;
    static unsigned oldu[256], oldn[256];  /* Segmente im Fenster (< n)  */
    unsigned bmu, bmn;
    unsigned char __far *bm;
    struct desc __far *d;
    int t, r = 0;
    static unsigned char took[32];      /* bis 256 Einheiten             */

    if (n > 256 || mem_noswap)
        return 0;
    bmn = ((top >> 3) + 2 + MEM_UNIT - 1) >> 8;
    if (!(bmu = mem_alloc(bmn)))
        return 0;
    scratch2_map((unsigned long)bmu << 8, bmn * MEM_UNIT - 1);
    zero_seg(SCRATCH2, bmn * (MEM_UNIT / 2));
    bm = MK_FP(SCRATCH2, 0);
    for (t = 0; t < NTASK; t++) {       /* Einheit gehoert verschiebbarem */
        if (task_skip(t))
            continue;
        EACH_SEG(t, i, d) {
            if (!seg_movable(t, i) || (k = seg_units(t, i)) >= n)
                continue;
            for (u = seg_start(d); k; ) {
                if (!(u & 7) && k >= 8) {
                    bm[u >> 3] = 0xFF;
                    u += 8;
                    k -= 8;
                } else {
                    bm[u >> 3] |= UBIT(u);
                    u++;
                    k--;
                }
            }
        }
    }
    fix_map(bm, MEMMAP_SEL, (top >> 4) + 1);
    p = win_find(bm, n, top);
    mem_free(bmu, bmn);
    if (!p)
        return 0;
    e = p + n;
    for (i = 0; i < 32; i++)
        took[i] = 0;
    for (q = p; q < e; q++)             /* freie Einheiten festhalten    */
        if (!USED(q)) {
            kf_mem_take(q);
            took[(q - p) >> 3] |= UBIT(q - p);
        }
    for (t = 0; t < NTASK && r >= 0; t++) {
        if (task_skip(t))
            continue;
        EACH_SEG(t, i, d) {
            if ((s = seg_start(d)) >= e || (s < p && p - s >= 256) ||
                !seg_movable(t, i) || (k = seg_units(t, i)) >= n || s + k <= p)
                continue;
            if (nm == 256 || !(nu = mem_alloc(k))) {
                r = -1;
                break;
            }
            seg_copy(nu, s, k);
            seg_base(t, i, nu);
            oldu[nm] = s;
            oldn[nm++] = k;
        }
    }
    for (q = p; q < e; q++)
        if (took[(q - p) >> 3] & UBIT(q - p))
            mem_free(q, 1);
    for (i = 0; i < nm; i++)
        mem_free(oldu[i], oldn[i]);
    for (q = p; q < e && !USED(q); q++)
        ;
    return nm && q == e;                /* nur Erfolg, wenn es frei ist  */
}

/* Letzter Ausweg, wenn auch seg_out nichts mehr schafft (Datei voll, der
   freie Speicher zerstueckelt): Datensegmente der Reihe nach nach unten
   schieben, ohne Platz zum Zwischenlagern, bis n Einheiten am Stueck frei
   sind. Langsam (je Schritt einmal durch alle LDTs) -> 1 = geschafft */
int __far seg_slide(unsigned n)
{
    unsigned top = kf_mem_top(), u, q, i, j, k = 0;
    struct desc __far *d;
    int t, hit;

    if (mem_noswap)
        return 0;
    for (u = 1; u < top; ) {
        if (USED(u)) {
            u++;
            continue;
        }
        for (q = u; q < top && !USED(q); q++)
            if (q - u >= n - 1)
                return 1;
        if (q >= top)
            return 0;
        hit = 0;                        /* u..q-1 frei, wem gehoert q?   */
        for (t = 0; t < NTASK && !hit; t++) {
            if (task_skip(t))
                continue;
            EACH_SEG(t, i, d) {
                if (seg_start(d) != q || !seg_movable(t, i))
                    continue;
                k = seg_units(t, i);
                seg_copy(u, q, k);
                for (j = u; j < u + k; j++)
                    kf_mem_take(j);
                mem_free(u + k > q ? u + k : q, u + k > q ? q - u : k);
                seg_base(t, i, u);
                hit = 1;
                break;
            }
        }
        u = hit ? u + k : q;            /* fest: dahinter weiter         */
    }
    return 0;
}
