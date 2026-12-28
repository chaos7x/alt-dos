/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Gruppendateien (.GRP) des Programm-Managers von Windows 3.x
 *
 * Alle Zahlen sind 16-Bit-Worte:
 *     0 "PMCC"  4 Pruefsumme  6 Beginn der Kennungen  8 nCmdShow  22 Name
 *    32 Zahl der Plaetze  34 je Platz die Stelle des Eintrags (0 = leer)
 * Eintrag: 4 Nummer des Symbols  18 Titel  20 Befehl  22 Symboldatei
 * Kennungen: Art, Platz, Laenge mit diesen sechs Byte, Daten - 8101h Verzeichnis,
 *     8102h Taste, 8103h Als Symbol, FFFFh Ende.
 * Wie apps/task_progman.c der 6.x; der Aufbau ist dort nachgelesen in grpfile.c des
 * Programm-Managers von Wine (LGPL). Die Bilder der Symbole bleiben liegen. */
#include <stddef.h>
#include "grpfile.h"

uint8_t uni_cp437(uint16_t u);          /* utf.c */
void *memset(void *a, int c, size_t n);

static const uint8_t *f;
static unsigned len;
static unsigned w16(unsigned at) { return at + 2 <= len ? f[at] | (unsigned)f[at + 1] << 8 : 0; }
static void text(unsigned at, char *d, unsigned max)
{
    unsigned n = 0;
    for (; at && at < len && f[at] && n + 1 < max; at++) {
        uint8_t c = f[at] < 128 ? f[at] : uni_cp437(f[at]);
        /* '|' und Steuerzeichen hat ATPROG.INI fuer sich */
        d[n++] = c < 32 || c == '|' ? ' ' : (char)c;
    }
    d[n] = 0;
}

int grp_read(const uint8_t *t, unsigned size, struct grp_file *g)
{
    static const char magic[4] = "PMCC";
    uint8_t at[GF_ITEMS];
    unsigned i, n, tag, k;
    f = t;
    len = size;
    memset(g, 0, sizeof *g);
    for (i = 0; i < 4; i++)
        if (size < 34 || t[i] != (uint8_t)magic[i])
            return 0;
    text(w16(22), g->name, sizeof g->name);
    k = w16(8);
    g->symbol = k == 2 || k == 6 || k == 7;     /* SW_SHOWMINIMIZED, _MINIMIZE, ... */
    n = w16(32);
    n = n > GF_ITEMS ? GF_ITEMS : n;
    for (i = 0; i < GF_ITEMS; i++) {
        struct grp_item *p = &g->it[g->n];
        unsigned o = i < n ? w16(34 + 2 * i) : 0;
        at[i] = 0xFF;
        if (!o || o + 24 > size)
            continue;
        text(w16(o + 18), p->title, sizeof p->title);
        text(w16(o + 20), p->cmd, sizeof p->cmd);
        text(w16(o + 22), p->icon, sizeof p->icon);
        p->idx = (uint8_t)w16(o + 4);
        if (*p->cmd)
            at[i] = (uint8_t)g->n++;
    }
    for (tag = w16(6); tag && tag + 6 <= size && w16(tag) != 0xFFFF; tag += k) {
        struct grp_item *p;
        i = w16(tag + 2);
        k = w16(tag + 4);
        if (k < 6)
            break;
        if (i >= GF_ITEMS || at[i] == 0xFF)
            continue;
        p = &g->it[at[i]];
        if (w16(tag) == 0x8101)
            text(tag + 6, p->dir, sizeof p->dir);
        else if (w16(tag) == 0x8102 && k >= 8)
            p->hot = (uint16_t)w16(tag + 6);
        else if (w16(tag) == 0x8103)
            p->small = 1;
    }
    return *g->name != 0;
}
