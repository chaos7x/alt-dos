/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - uebersetzte Programmtexte (docs/MEHRSPRACHIG.md)
 *
 * Programme tragen ihre Texte auf Deutsch im Abbild und weitere Sprachen
 * als Ressource FXR_LANG (include/fx.h) hinter dem Abbild. load_image hat
 * die ganze Datei im Zwischenpuffer (Fenster SCRATCH) und ruft nls_patch,
 * bevor Code und Daten in das Programm wandern: die Texte der Sprache aus
 * LANG= (Umgebung des Aufrufers) ersetzen dort die deutschen. Das laufende
 * Programm merkt nichts davon und braucht keinen Speicher dafuer.
 */
#include "kern.h"
#include "ifs.h"
#include "mem.h"
#include "task.h"
#include "../include/fx.h"
#include "../include/fapi_abi.h"
#include "k2.h"

extern int current;
extern unsigned env_sel;                /* kernel.c: Systemumgebung      */

/* Sprachkuerzel aus LANG= (zwei Buchstaben, gross), 0 = nicht gesetzt */
static unsigned lang_get(void)
{
    char __far *e = current < 0 ? (char __far *)MK_FP(env_sel, 0) :
                    (char __far *)MK_FP(TD_SEL(PR(current)), TD_ENV);
    if (current < 0 && boot_lang)       /* Treiber beim Start: gilt auch, */
        return boot_lang;               /* wenn SET LANG= weiter unten steht */
    while (*e) {
        if (e[0] == 'L' && e[1] == 'A' && e[2] == 'N' && e[3] == 'G' &&
            e[4] == '=' && e[5] && e[6])
            return (unsigned)(e[5] & 0xDF) | (unsigned)(e[6] & 0xDF) << 8;
        while (*e++)
            ;
    }
    return 0;
}

unsigned __far nls_lang(void)
{
    return lang_get();
}

/* NE-Programm (GUI.EXE, neload.c ne_do): Texte des Segments `seg` (1..,
   Inhalt im Fenster SCRATCH2, size Byte) einsetzen. Die Liste liegt im
   Fenster SCRATCH bei p..end: {Segment, Stelle, Laenge, Bytes}, Ende mit
   Segment 0 (tools/nls.py ne_lang) */
void __far nls_ne(unsigned seg, unsigned long size, unsigned p, unsigned end)
{
    while (end - p > 6) {
        unsigned s = *(unsigned __far *)MK_FP(SCRATCH, p);
        unsigned off = *(unsigned __far *)MK_FP(SCRATCH, p + 2);
        unsigned len = *(unsigned __far *)MK_FP(SCRATCH, p + 4);
        p += 6;
        if (!s || len > end - p || s > seg)
            return;                     /* nach Segmenten geordnet       */
        if (s == seg && (unsigned long)off + len <= size)
            far_copy(SCRATCH2, off, SCRATCH, p, len);
        p += len;
    }
}

/* Texte einsetzen; alle Werte aus der Datei gegen fsize bzw. image_size
   geprueft, damit eine kaputte Datei nur sich selbst schadet.
   -> Sprachkuerzel oder 0 (nichts ersetzt) */
unsigned __far nls_patch(unsigned res_off, unsigned fsize,
                         unsigned image_off, unsigned image_size)
{
    struct fx_res __far *r = (struct fx_res __far *)MK_FP(SCRATCH, res_off);
    struct fx_res_ent __far *e = (struct fx_res_ent __far *)(r + 1);
    unsigned lang = lang_get(), n, p, end, off, len;

    if (!lang || res_off < image_off + image_size || res_off > fsize ||
        fsize - res_off < sizeof(*r) || r->sig != FX_RES_SIG ||
        r->count > (fsize - res_off - sizeof(*r)) / sizeof(*e))
        return 0;
    for (n = r->count; n; n--, e++)
        if (e->type == FXR_LANG && e->id == lang)
            break;
    if (!n || e->off > fsize - res_off || e->len > fsize - res_off - (unsigned)e->off)
        return 0;
    p = res_off + (unsigned)e->off;
    end = p + (unsigned)e->len;
    while (end - p > 4) {
        off = *(unsigned __far *)MK_FP(SCRATCH, p);
        len = *(unsigned __far *)MK_FP(SCRATCH, p + 2);
        p += 4;
        if (off >= image_size || len > image_size - off || len > end - p)
            break;                      /* Ende (FFFFh) oder kaputt      */
        far_copy(SCRATCH, image_off + off, SCRATCH, p, len);
        p += len;
    }
    return lang;
}
