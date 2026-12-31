/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * medcd.c - Medien-Bibliothek: Audio-CD (6.10, docs/MEDIEN.md)
 *
 * Eine Quelle nach struct md_ext (medlib.h). Pfad "cdda:" = erstes Laufwerk mit
 * einer Audio-CD, "cdda:D" = Laufwerk D. Jede Tonspur ist ein Stueck (md.item,
 * md_item); am Ende einer Spur geht es mit der naechsten weiter. Der Ton
 * laeuft im Laufwerk (FAPI_CDAUDIO) und kommt ueber das CD-Kabel in die
 * Soundkarte, hier wird nur gesteuert - ohne Thread. Das Laufwerk antwortet
 * langsam: gefragt wird zweimal je Sekunde, dazwischen zaehlt die Uhr.
 */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "medlib.h"
#include "../codec/muldiv.h"

static struct md *own;
static unsigned drv;
static struct fapi_cdaudio q;
static unsigned char buf[808];
static unsigned long st[100], lead;     /* Anfang je Spur (1-99), Auslauf    */
static unsigned char data[100];         /* Datenspur                         */
static unsigned long pos;               /* ms in der Spur bei last           */
static unsigned last, asked, bad;       /* DosQTicks                         */
static unsigned char paused;            /* das Laufwerk haelt an der Stelle  */

static unsigned cd(unsigned fn, unsigned long a, unsigned long b, unsigned n)
{
    q.a = a;
    q.b = b;
    q.len = n;
    q.buf = (unsigned)buf;
    return fapi_call(FAPI_CDAUDIO, drv, fn, (unsigned)&q);
}
static unsigned long be32(unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
/* Inhaltsverzeichnis: 0 oder MDE_NOCD (kein Laufwerk, keine CD) */
static unsigned toc(struct md *m)
{
    unsigned n, i;
    unsigned char *e;
    if (FAPI_FAILED(cd(CDA_TOC, 0, 0, sizeof(buf))))
        return MDE_NOCD;
    n = q.len > sizeof(buf) ? sizeof(buf) : q.len;
    lead = 0;
    for (i = 0; i < 100; i++)
        data[i] = 1;
    for (e = buf + 4; e + 8 <= buf + n; e += 8)
        if (e[2] == 0xAA)
            lead = be32(e + 4);
        else if (e[2] && e[2] < 100) {
            st[e[2]] = be32(e + 4);
            data[e[2]] = e[1] >> 2 & 1;
        }
    m->first = m->items = 0;
    for (i = 1; i < 100; i++)
        if (!data[i]) {
            if (!m->first)
                m->first = (unsigned char)i;
            m->items = (unsigned char)i;
        }
    return m->first && lead ? 0 : MDE_NOCD;
}
/* Ende der Spur t: Anfang der naechsten, die es gibt */
static unsigned long tend(unsigned t)
{
    unsigned long e = lead;
    unsigned i;
    for (i = t + 1; i < 100; i++)
        if (st[i] > st[t] && st[i] < e)
            e = st[i];
    return e;
}
static void enter(struct md *m)         /* Laenge der Spur m->item           */
{
    m->total = muldiv(tend(m->item) - st[m->item], 40, 3);      /* 75 je s   */
}
static void c_close(struct md *m)
{
    if (own != m)
        return;
    cd(CDA_STOP, 0, 0, 0);
    own = 0;
}
static unsigned c_open(struct md *m, const char *path)
{
    static const char pre[] = "CDDA:";
    unsigned i, r = MDE_NOCD, one;
    for (i = 0; i < 5; i++)
        if ((path[i] >= 'a' ? path[i] - 32 : path[i]) != pre[i])
            return CS_UNKNOWN;
    if (own)
        return MDE_NOAUD;
    for (i = 0; i < 100; i++)
        st[i] = 0;
    one = path[5] & 0x1F;
    for (drv = one ? one - 1 : 2; drv < 26; drv++)
        if ((r = toc(m)) == 0 || one)
            break;
    if (r) {
        m->first = m->items = 0;
        return r;
    }
    own = m;
    m->item = m->first;
    enter(m);
    m->seek = 1;
    m->chan = AUDMIX_CD;
    pos = 0;
    paused = 0;
    return 0;
}
static unsigned c_run(struct md *m, unsigned long ms, unsigned play)
{
    unsigned r;
    unsigned long a, e;
    while (data[m->item] && m->item < m->items) {
        m->item++;                      /* Datenspur: die naechste           */
        ms = 0;
    }
    enter(m);
    if (!play) {
        if (paused != 2)
            cd(CDA_STOP, 0, 0, 0);
        paused = 2;
        pos = ms;
        return 0;
    }
    if (paused == 1 && ms == pos)
        r = cd(CDA_RESUME, 0, 0, 0);
    else {
        /* bis vor die naechste Datenspur */
        for (r = m->item, e = tend(r); r < m->items && !data[r + 1]; r++)
            e = tend(r + 1);
        a = st[m->item] + muldiv(ms, 3, 40);
        r = a >= e ? cd(CDA_STOP, 0, 0, 0) : cd(CDA_PLAY, a, e, 0);
    }
    if (FAPI_FAILED(r))
        return r == FAPI_ERR_NOTREADY ? MDE_NOCD : MDE_NOAUD;
    paused = 0;
    pos = ms;
    bad = 0;
    last = asked = DosQTicks();
    return 0;
}
static void c_pause(struct md *m)
{
    cd(CDA_PAUSE, 0, 0, 0);
    pos = m->base;
    paused = 1;
}
static unsigned long c_where(struct md *m)
{
    unsigned long t = pos + (unsigned)(DosQTicks() - last) * 10UL;
    return t > m->total ? m->total : t;
}
/* 1 = CD zu Ende oder heraus */
static unsigned c_poll(struct md *m)
{
    unsigned n = DosQTicks(), r;
    if ((unsigned)(n - asked) < 50)
        return 0;
    asked = n;
    r = cd(CDA_STATUS, 0, 0, 16);
    if (r == FAPI_ERR_NOTREADY) {
        m->err = MDE_NOCD;
        return 1;
    }
    if (FAPI_FAILED(r) || buf[1] != 0x11) {
        /* gleich nach dem Anlaufen melden manche Laufwerke noch nichts */
        if ((FAPI_FAILED(r) || buf[1] != 0x13) && ++bad < 4)
            return 0;
        if (FAPI_FAILED(r) || m->item >= m->items)
            return 1;
        m->item++;                      /* hinter einer Datenspur weiter     */
        m->base = 0;
        return c_run(m, 0, 1) != 0;
    }
    bad = 0;
    if (buf[6] >= m->first && buf[6] <= m->items && buf[6] != m->item) {
        m->item = buf[6];
        enter(m);
    }
    pos = buf[12] & 0x80 ? 0 : muldiv(be32(buf + 12), 40, 3);   /* Vorlauf   */
    last = DosQTicks();
    return 0;
}
const struct md_ext md_cd = { "", c_open, c_close, c_run, c_pause, c_where, c_poll };
