/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * timecode.h - Timecode hh << 24 | mm << 16 | ss << 8 | Bild (codec.h
 * CTC_*, docs/MEDIEN.md), fuer Dekoder, Bibliothek und Programme.
 *
 * Gezaehlt wird mit der gerundeten Bildrate (30 bei 29,97). Drop-Frame
 * (CTC_DROP, nur bei 30 und 60) laesst je Minute die ersten zwei bzw. vier
 * Nummern aus, ausser in jeder zehnten; Bilder fallen dabei keine weg.
 */
#ifndef TIMECODE_H
#define TIMECODE_H
#include "codec.h"
#include "muldiv.h"

/* gerundete Bilder je Sekunde */
static unsigned tc_base(cod_u32 fnum, cod_u32 fden)
{
    cod_u32 b = fden ? muldiv(fnum + (fden >> 1), 1, fden) : 0;
    return b && b < 256 ? (unsigned)b : 25;
}
static unsigned tc_drop(unsigned fps, cod_u32 flags)
{
    return !(flags & CTC_DROP) ? 0 : fps == 30 ? 2 : fps == 60 ? 4 : 0;
}
/* Timecode -> Bilder seit 00:00:00:00 */
static cod_u32 tc_count(cod_u32 tc, cod_u32 flags, unsigned fps)
{
    unsigned h = (unsigned)(tc >> 24) & 255, m = (unsigned)(tc >> 16) & 255;
    unsigned mm = h * 60 + m;
    cod_u32 n = muldiv(muldiv(mm, 60, 1) + ((unsigned)(tc >> 8) & 255), fps, 1);
    return n + ((unsigned)tc & 255) - tc_drop(fps, flags) * (mm - mm / 10);
}
/* und zurueck, nach 24 Stunden wieder von vorn */
static cod_u32 tc_make(cod_u32 n, cod_u32 flags, unsigned fps)
{
    unsigned d = tc_drop(fps, flags), h, m, s;
    cod_u32 day = muldiv(86400UL, fps, 1) - 1296 * d, k, r;
    n -= muldiv(muldiv(n, 1, day), day, 1);
    if (d) {
        cod_u32 m1 = fps * 60 - d, m10 = m1 * 10 + d;
        k = muldiv(n, 1, m10);
        r = n - muldiv(k, m10, 1);
        n += muldiv(k, 9 * d, 1);
        if (r >= d)
            n += muldiv(muldiv(r - d, 1, m1), d, 1);
    }
    k = muldiv(n, 1, fps);              /* Sekunden                          */
    r = n - muldiv(k, fps, 1);
    h = (unsigned)muldiv(k, 1, 3600);
    k -= muldiv(h, 3600, 1);
    m = (unsigned)k / 60;
    s = (unsigned)k % 60;
    return (cod_u32)h << 24 | (cod_u32)m << 16 | s << 8 | (unsigned)r;
}
#endif
