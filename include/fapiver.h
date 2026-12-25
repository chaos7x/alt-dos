/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * FAPI-Version, fuer die uebersetzt wird (Haupt << 8 | Neben * 10, 6.7 =
 * 0646h). Hier im Quellbaum kommt sie aus der Datei VERSION (build.sh);
 * im SDK liegt an dieser Stelle eine Fassung mit fester Nummer und ohne
 * atver.h (docs/SDK-DDK.md). Wer fuer eine aeltere Version uebersetzt,
 * gibt sie vor: wcc -dFAPI_VERSION=0x063C.
 */
#ifndef FAPIVER_H
#define FAPIVER_H

#ifndef FAPI_VERSION
#include "../build/atver.h"             /* aus VERSION, erzeugt von build.sh */
#define FAPI_VERSION        ATDOS_FAPI
#endif

#endif
