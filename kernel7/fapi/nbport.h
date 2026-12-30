/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Weg zum Dienst NETBIOS.EXE (apps/task_netbios.c)
 *
 * In der 6.x sind es eine Kernelbruecke fuer die DOS-Box und ein gemeinsames
 * Segment fuer Programme, hier fuer alle derselbe Port. Ein Auftrag ist ein
 * Block der Pipe: struct nb_msg, dahinter der Puffer des NCB (len) und der
 * zweite (NCB+10 Laenge). Die Adressen im NCB (4 und 12) sind Stellen in diesen
 * Daten. Die Antwort traegt dieselbe id und bei Befehlen, die etwas holen, die
 * Daten; mehrere Auftraege duerfen zugleich offen sein. */
#ifndef NBPORT_H
#define NBPORT_H
#include <stdint.h>

#define NB_PORT     "NETBIOS"
#define NB_MAX      0x10200             /* Daten je Auftrag */
#define rd(h, p, n)  nk5(NK_READ, NK_U(h), NK_U(p), n, NK_POS, NK_POS)

struct nb_msg {
    uint32_t len;                       /* Bytes hinter dem Kopf */
    uint32_t id;                        /* waehlt der Rufer */
    uint8_t  ncb[64];
};
#endif
