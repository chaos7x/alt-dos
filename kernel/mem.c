/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - physische Speicherverwaltung
 *
 * Der Adressraum des 286 (16 MB) wird in Einheiten zu 256 Byte verwaltet.
 * Damit passt jede Einheitennummer in 16 Bit (Einheit u = linear u * 256),
 * und ein Segment von hoechstens 64 KB umfasst hoechstens 256 Einheiten.
 * Belegung als Bitmap: 65536 Einheiten = 8 KB, 1 = belegt.
 *
 * Nutzbar sind zwei Stuecke: unter 640 KB (ab 128 KB, darunter liegen
 * BIOS-Daten, Bootbereich, DMA-Puffer und Kernel) und ab 1 MB. Das Loch
 * dazwischen (Video, ROMs) bleibt dauerhaft belegt.
 */
#include <i86.h>
#include "mem.h"

/* Die Bitmap liegt nicht im Kernelsegment (dort ist der Platz knapp),
   sondern bei linear 9000h-AFFFh bzw. hinter dem DMA-Puffer ueber 1 MB
   (memmap_lin), Selektor MEMMAP_SEL (kern.h) */
#define bitmap ((unsigned char __far *)MK_FP(MEMMAP_SEL, 0))
#define BITMAP_SIZE 8192U
static unsigned      free_units, mem_end;

#define USED(u)     (bitmap[(u) >> 3] & (1 << ((u) & 7)))
#define SET(u)      (bitmap[(u) >> 3] |= (unsigned char)(1 << ((u) & 7)))
#define CLR(u)      (bitmap[(u) >> 3] &= (unsigned char)~(1 << ((u) & 7)))

/* Merker: ab 1 MB ist darunter nichts frei (try_alloc beginnt dort) */
static unsigned      hint = MEM_HIGH_START;
static unsigned      full_lo;   /* zwischen dem Byte mit hint und diesem Byte
                                   der Bitmap ist keins ganz frei         */
static unsigned      word_lo;   /* ebenso: kein freies Wort (gerade Stelle) */

/* Merker je Groesse n < KL_N: vor kl_lo[n] beginnt ab 1 MB kein freies
   Stueck von n Einheiten. Sonst lief jede Anforderung (GlobalAlloc) durch
   alle kleineren Luecken davor (23.12.2026) */
#define KL_N 15
static unsigned      kl_lo[KL_N];

/* erstes Byte ungleich FFh in n > 0 Bytes ab p -> Restzahl samt diesem
   Byte, 0 = alle FFh. Der belegte Teil der Karte ist bei 4 MB bis 2 KB
   lang; in C kostete jede Suche auf dem 286/25 gut 2 ms */
unsigned skip_ff(const unsigned char __far *p, unsigned n);
#pragma aux skip_ff = "mov al,0FFh" "cld" "repe scasb" "je l1" "inc cx" "l1:" \
    parm [es di] [cx] value [cx] modify [ax di];

/* ebenso: erstes Byte gleich 0 (acht freie Einheiten) */
unsigned skip_used(const unsigned char __far *p, unsigned n);
#pragma aux skip_used = "xor al,al" "cld" "repne scasb" "jne l1" "inc cx" "l1:" \
    parm [es di] [cx] value [cx] modify [ax di];

/* dasselbe in Worten: sechzehn freie Einheiten ab einer geraden Stelle.
   Ab 31 Einheiten steckt immer ein solches Wort darin; die Karte ist bei
   16 MB 8 KB lang, und je 64-KB-Segment lief die Suche durch */
unsigned skip_usedw(const unsigned char __far *p, unsigned n);
#pragma aux skip_usedw = "xor ax,ax" "cld" "repne scasw" "jne l1" "inc cx" "l1:" \
    parm [es di] [cx] value [cx] modify [ax di];

/* n Einheiten ab u als belegt eintragen (waren alle frei) */
static void take_range(unsigned u, unsigned n)
{
    while (n && (u & 7)) {
        SET(u);
        u++;
        n--;
    }
    for (; n >= 8; n -= 8, u += 8)
        bitmap[u >> 3] = 0xFF;
    while (n--) {
        SET(u);
        u++;
    }
}

static void release_range(unsigned from, unsigned to)   /* [from, to) */
{
    unsigned u;
    unsigned lo = from > KL_N ? from - (KL_N - 1) : 0;
    /* kann mit Freiem davor zusammenwachsen. Nie auf kl_lo aufschlagen: bei
       vollen 16 MB steht es auf FFFFh und liefe ueber, dann fand keine kleine
       Anforderung mehr Platz ab 1 MB (Office blieb stehen, 31.12.2026) */
    for (u = 1; u < KL_N; u++)
        if (kl_lo[u] > lo)
            kl_lo[u] = lo;
    if (to > MEM_HIGH_START) {
        u = (from > MEM_HIGH_START ? from : MEM_HIGH_START) >> 3;
        if (u < full_lo)
            full_lo = u;
        if (u < word_lo)
            word_lo = u & ~1;
    }
    if (from < hint && to > MEM_HIGH_START)
        hint = from > MEM_HIGH_START ? from : MEM_HIGH_START;
    for (u = from; u < to; u++) {
        if ((u & 7) == 0 && to - u >= 8 && bitmap[u >> 3] == 0xFF) {
            bitmap[u >> 3] = 0;         /* ganzes Byte                   */
            free_units += 8;
            u += 7;
            continue;
        }
        if (USED(u)) {
            CLR(u);
            free_units++;
        }
    }
}

void mem_init(unsigned low, unsigned conv_kb, unsigned ext_kb)
{
    unsigned i;
    unsigned long end;

    for (i = 0; i < BITMAP_SIZE; i++)
        bitmap[i] = 0xFF;
    free_units = 0;

    if (conv_kb > 640)
        conv_kb = 640;
    release_range(low, conv_kb * 4);

    end = MEM_HIGH_START + (unsigned long)ext_kb * 4;
    if (end > 0xFFFFUL)
        end = 0xFFFFUL;                 /* letzte Einheit opfern wir     */
    release_range(MEM_HIGH_START, (unsigned)end);
    mem_end = (unsigned)end;
}

unsigned (*mem_reclaim)(unsigned units);

/* erst ab 1 MB suchen, dann darunter: der konventionelle Speicher bleibt
   moeglichst frei (5.1: er gehoert der Kompatibilitaetsbox) */
static unsigned try_range(unsigned units, unsigned from, unsigned to)
{
    unsigned u = from, run = 0, start = 0, k;
    unsigned char b;

    while (u < to && u >= from) {       /* u >= from: Ueberlauf bei 16 MB */
        if (run == 0 && units >= 15 && (u & 7) == 0 && u > from) {
            /* 15 Einheiten am Stueck enthalten ein ganz freies Byte:
               dorthin springen, dann die freien Bits davor mitnehmen  */
            unsigned at = u >> 3, end = ((to - 1) >> 3) + 1;
            if (units < 31 && from == hint && at < full_lo && full_lo < end)
                at = full_lo;           /* davor schon einmal gesucht    */
            if (units >= 31) {          /* wortweise                     */
                unsigned base = ((from >> 3) + 2) & ~1;
                at = (at + 1) & ~1;
                if (from == hint && at < word_lo)
                    at = word_lo;
                k = at + 1 < end ? (end - at) >> 1 : 0;
                b = from == hint && (at == word_lo || at <= base);
                if (k)
                    k = skip_usedw(bitmap + at, k) << 1;
                at = k ? (end & ~1) - k : end & ~1;
                if (b)
                    word_lo = at;       /* davor kein freies Wort        */
                k = k ? end - at : 0;
            } else
                k = skip_used(bitmap + at, end - at);
            if (k == 0)
                return 0;
            u = (end - k) << 3;
            if (units < 31 && from == hint && (at == full_lo || at == (from >> 3) + 1))
                full_lo = u >> 3;
            while (u > from && !USED(u - 1))
                u--;
            start = u;
            while (u & 7) {
                u++;
                run++;
            }
            if (run == 0)
                start = u;
        }
        if ((u & 7) == 0) {
            b = bitmap[u >> 3];
            if (b == 0xFF) {            /* belegte Bytes ueberspringen   */
                run = 0;
                k = ((to - 1) >> 3) - (u >> 3) + 1;
                k -= skip_ff(bitmap + (u >> 3), k);
                if (k >= ((to - 1) >> 3) - (u >> 3) + 1)
                    return 0;
                u += k << 3;
                continue;
            }
            if (b == 0 && units - run >= 8) {   /* acht freie am Stueck  */
                if (run == 0)
                    start = u;
                u += 8;
                if ((run += 8) == units)
                    goto found;
                continue;
            }
            if (to - u >= 8) {          /* gemischtes Byte am Stueck     */
                unsigned char f = (unsigned char)~b, m;
                if (run) {              /* Luecke davor geht hier weiter? */
                    for (m = 1; f & m; m <<= 1)
                        if (++run == units)
                            goto found;
                }
                if (units < 8) {        /* Bit i in m: ab i passt es      */
                    m = f;
                    for (k = 1; k < units && m; k++)
                        m &= m >> 1;
                    if (m) {
                        for (start = u; !(m & 1); m >>= 1)
                            start++;
                        goto found;
                    }
                }
                u += 8;
                for (run = 0; f & 0x80; f <<= 1)
                    run++;              /* freies Ende des Bytes          */
                start = u - run;
                continue;
            }
        }
        if (USED(u))
            run = 0;
        else {
            if (run == 0)
                start = u;
            if (++run == units)
                goto found;
        }
        u++;
    }
    return 0;
found:
    take_range(start, units);
    free_units -= units;
    if (start == hint)
        hint = start + units;
    return start;
}

/* hint ueber Belegtes nachziehen: er rueckte nur weiter, wenn eine
   Anforderung genau dort begann - sonst lief jede ueber dieselben
   belegten Bytes (beim Start von Word 0,9 s) */
static void hint_up(void)
{
    unsigned k;
    while (hint < mem_end && (hint & 7) && USED(hint))
        hint++;
    if (hint < mem_end && !(hint & 7) && bitmap[hint >> 3] == 0xFF) {
        k = ((mem_end - 1) >> 3) - (hint >> 3) + 1;
        k -= skip_ff(bitmap + (hint >> 3), k);
        k += hint >> 3;
        hint = k > ((mem_end - 1) >> 3) ? mem_end : k << 3;
    }
}

static unsigned try_alloc(unsigned units)
{
    unsigned u, k;
    if (units == 0 || units > free_units)
        return 0;
    hint_up();
    u = hint;
    if (units < KL_N && kl_lo[units] > u)
        u = kl_lo[units];
    u = u < mem_end ? try_range(units, u, mem_end) : 0;
    for (k = units; k < KL_N; k++)      /* davor passt auch nichts Groesseres */
        if (kl_lo[k] < (u ? u : mem_end))
            kl_lo[k] = u ? u : mem_end;
    return u ? u : try_range(units, 1, MEM_HIGH_START);
}

/* Kein Platz? Dann gibt der Platten-Cache Stuecke ab (wie der Cache-
   Manager bei NT, hier noch in festen 16-KB-Stuecken), bis es passt */
unsigned mem_alloc(unsigned units)
{
    unsigned u;
    if (units == 0)
        return 0;
    while ((u = try_alloc(units)) == 0 && mem_reclaim && mem_reclaim(units))
        ;
    return u;
}

/* Fuer alles, was liegen bleibt (Programmcode der GUI, DMA-Puffer): erst
   ueber 1 MB, notfalls gibt der Platten-Cache dort Platz ab, und nur wenn
   das nicht reicht unter 640 KB. mem_alloc nimmt sonst den freien
   Speicher unten, bevor es den Cache anfasst - der 286 braucht ihn aber
   leer fuer die DOS-Box */
unsigned mem_alloc_hi(unsigned units)
{
    unsigned u = 0;
    if (units == 0)
        return 0;
    hint_up();
    while ((units > free_units || !(u = try_range(units, hint, mem_end))) &&
           mem_reclaim && mem_reclaim(units))
        ;
    return u ? u : mem_alloc(units);
}

int mem_is_free(unsigned from, unsigned to)
{
    unsigned u;
    for (u = from; u < to; u++)
        if (USED(u))
            return 0;
    return 1;
}

void mem_reserve(unsigned from, unsigned to)
{
    unsigned u;
    for (u = from; u < to; u++)
        if (!USED(u)) {
            SET(u);
            free_units--;
        }
}

void mem_free(unsigned start, unsigned units)
{
    release_range(start, start + units);
}

int mem_used(unsigned u)                /* Einheit belegt? (seg_compact) */
{
    return USED(u) != 0;
}

void mem_take(unsigned u)               /* freie Einheit festhalten      */
{
    if (!USED(u)) {
        SET(u);
        free_units--;
    }
}

unsigned mem_top(void)                  /* hinter der letzten Einheit    */
{
    return mem_end;
}

unsigned mem_free_kb(void)
{
    return free_units / 4;
}
