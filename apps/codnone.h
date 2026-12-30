/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codnone.h - Ersatz fuer codstr.h in der 7.x: dort gibt es den Codec-
 * Dienst der 6.9 noch nicht (docs/KERNEL7-START.md). Kein Leser kennt eine
 * Endung, jede Datei gilt als unbekannt.
 */
#ifndef CODNONE_H
#define CODNONE_H
#define CB_NOMEM    1
#define CB_NOCPU    2
#define CB_NOFPU    3
#define CB_NOFILE   4
#define CB_FORMAT   5
#define CS_FILE     16
#define CS_UNKNOWN  17
#define CS_EMPTY    18
#define CS_NODEC    19
#define CS_NORDR    20
#define CSR_END     0
#define CSR_NOAUD   2
#define CODEC_ID(a, b, c, d)    ((unsigned long)(a) | (unsigned long)(b) << 8 | \
                                 (unsigned long)(c) << 16 | (unsigned long)(d) << 24)
#define cs_known(n)         0
#define cs_open(p, o, d)    CS_UNKNOWN
#define cs_close()          ((void)0)
#define cs_seek(p)          (p)
#define cs_go()             1
#define cs_stop()           ((void)0)
#define cs_where()          0UL
#define cs_busy             0
#define cs_result           0
#define cs_mod_path         ""
#define muldiv(a, b, c)     ((a) * (b) / (c))
struct cs_info { unsigned long format, bitrate, total; };
static struct cs_info cs;
#endif
