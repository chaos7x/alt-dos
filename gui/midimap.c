/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: Einstellung des MIDI-Mappers lesen (6.8,
 * docs/MULTIMEDIA.md "MIDI-Mapper"). Sie steht in MIDIMAP.INI im Windows-
 * Verzeichnis, das Format in include/midimap.h. Gelesen wird beim
 * Oeffnen des Mappers in einem Rutsch (hoechstens 32 KB), die Tabellen
 * liegen danach fertig in einem Segment.
 */
#include "mm.h"
#include <i86.h>
#define MIDIMAP_READ
#include "../include/midimap.h"
WORD mm_mapload(void);

#define MMAX    MIDIMAP_MAX

static const char __far s_file[] = "MIDIMAP.INI";

/* -> Segment mit struct midimap, 0 = keine Einstellung (direkt) */
WORD mm_mapload(void)
{
    WORD ms, b, h, n = 0, r;
    struct midimap FAR *m;
    if ((ms = seg_new(sizeof(struct midimap))) == 0)
        return 0;
    m = (struct midimap FAR *)MKFP(ms, 0);
    fmemset(m, 0, sizeof(*m));
    r = GetWindowsDirectory(m->path, 100);
    if (r && m->path[r - 1] != '\\')
        m->path[r++] = '\\';
    fstrncpy(m->path + r, s_file, 16);
    h = fapi_sel(NK_OPEN, ms, OFFOF(m->path), 0, 0);
    if (NK_FAILED(h)) {
        seg_del(ms);
        return 0;
    }
    if ((b = seg_new(MMAX + 1)) != 0) {
        while (n < MMAX) {
            r = fapi_sel(NK_READ, b, h, n, MMAX - n > 0x4000 ? 0x4000 : MMAX - n);
            if (NK_FAILED(r) || !r)
                break;
            n += r;
        }
        *(char FAR *)MKFP(b, n) = 0;
    }
    DosClose(h);
    r = b && mm_build(m, b);
    if (b)
        seg_del(b);
    if (!r) {
        seg_del(ms);
        ms = 0;
    }
    return ms;
}
