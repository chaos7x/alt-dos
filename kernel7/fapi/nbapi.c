/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Mailslots und Kurznachrichten fuer Programme (apps/nbapi.h) ueber
 * den Dienst NETBIOS.EXE. Eine Verbindung je Programm, ein Auftrag zur Zeit;
 * mit ihr enden auch die Mailslots des Programms. */
#include "lib.h"
#include "nbport.h"
#include "../../include/nbmail.h"
#include "../../apps/nbapi.h"

static int32_t con[2];

static int all(void *b, uint32_t n)
{
    int32_t r;
    for (; n; n -= (uint32_t)r, b = (char *)b + r)
        if ((r = rd(con[0], b, n)) <= 0)
            return 0;
    return 1;
}

static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned g16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

/* sub mit p0.. in m->ncb; o1/o2 gehen hin, nach in kommt zurueck -> NBME_* */
static unsigned call(struct nb_msg *m, unsigned sub, const void *o1, unsigned l1,
                     const char *name, void *in)
{
    uint8_t *n = m->ncb;
    uint32_t l2 = name ? strlen(name) : 0;
    int again;

    n[0] = NBM_CMD;
    n[3] = (uint8_t)sub;
    w16(n + 8, l1);
    memset(n + 4, 0, 4);
    if (name) {
        w16(n + 10, l2);
        w16(n + 12, l1);
        w16(n + 14, 0);
    }
    memcpy(n + NBM_SIG, "ATMS", 4);
    m->id = 1;
    m->len = l1 + l2;
    for (again = 0; again < 2; again++) {
        if (!con[0] && nk3(NK_CONNECT, NB_PORT, sizeof NB_PORT - 1, con)) {
            con[0] = 0;
            return NBME_NETDOWN;
        }
        if (nk_write(con[1], m, sizeof *m) == sizeof *m &&
            (!l1 || nk_write(con[1], o1 ? o1 : in, l1) == (int32_t)l1) &&
            (!l2 || nk_write(con[1], name, l2) == (int32_t)l2) && all(m, sizeof *m)) {
            if (m->len && (m->len > l1 || !in || !all(in, m->len)))
                break;
            return n[1] ? NBME_NOMSG : g16(n + NBM_ERR);
        }
        nk1(NK_CLOSE, con[0]);          /* der Dienst wurde neu gestartet */
        nk1(NK_CLOSE, con[1]);
        con[0] = 0;
    }
    return NBME_NETDOWN;
}

unsigned DosMakeMailslot(const char *name, unsigned msgsize, unsigned slotsize, unsigned short *ph)
{
    struct nb_msg m = { 0 };
    unsigned r;
    w16(m.ncb + NBM_P1, msgsize);
    w16(m.ncb + NBM_P2, slotsize);
    r = call(&m, NBM_MAKE, 0, 0, name, 0);
    *ph = r ? 0 : (unsigned short)g16(m.ncb + NBM_P0);
    return r;
}

unsigned DosDeleteMailslot(unsigned h)
{
    struct nb_msg m = { 0 };
    w16(m.ncb + NBM_P0, h);
    return call(&m, NBM_DELETE, 0, 0, 0, 0);
}

unsigned DosMailslotInfo(unsigned h, unsigned short *msgsize, unsigned short *slotsize,
                         unsigned short *next, unsigned short *prio, unsigned short *count)
{
    struct nb_msg m = { 0 };
    unsigned r;
    w16(m.ncb + NBM_P0, h);
    r = call(&m, NBM_INFO, 0, 0, 0, 0);
    if (r)
        return r;
    *msgsize = (unsigned short)g16(m.ncb + NBM_P0);
    *slotsize = (unsigned short)g16(m.ncb + NBM_P1);
    *next = (unsigned short)g16(m.ncb + NBM_P2);
    *prio = (unsigned short)g16(m.ncb + NBM_P3);
    *count = (unsigned short)g16(m.ncb + NBM_P4);
    return 0;
}

/* wie in der 6.x sagt der Rufer nicht, wie gross buf ist: so gross wie die
 * groesste Nachricht des Mailslots */
static unsigned take(unsigned sub, unsigned h, char *buf, unsigned short *ret,
                     unsigned short *next, unsigned short *prio, unsigned long ms)
{
    struct nb_msg m = { 0 };
    unsigned short i[5];
    unsigned r = DosMailslotInfo(h, &i[0], &i[1], &i[2], &i[3], &i[4]);
    if (r)
        return r;
    if (i[2] == 0xFFFF && sub == NBM_READ && !ms)
        return NBME_TIMEOUT;
    w16(m.ncb + NBM_P0, h);
    w16(m.ncb + NBM_P4, ms & 0xFFFF);
    w16(m.ncb + NBM_P5, ms >> 16);
    r = call(&m, sub, 0, i[0], 0, buf);
    if (r)
        return r;
    *ret = (unsigned short)g16(m.ncb + NBM_P0);
    *next = (unsigned short)g16(m.ncb + NBM_P1);
    *prio = (unsigned short)g16(m.ncb + NBM_P2);
    return 0;
}
unsigned DosReadMailslot(unsigned h, char *buf, unsigned short *ret, unsigned short *next,
                         unsigned short *prio, unsigned long ms)
{
    return take(NBM_READ, h, buf, ret, next, prio, ms);
}
unsigned DosPeekMailslot(unsigned h, char *buf, unsigned short *ret, unsigned short *next,
                         unsigned short *prio)
{
    return take(NBM_PEEK, h, buf, ret, next, prio, 0);
}

unsigned DosWriteMailslot(const char *name, const char *msg, unsigned len, unsigned prio,
                          unsigned cls, unsigned long ms)
{
    struct nb_msg m = { 0 };
    (void)ms;                           /* wartet nie */
    w16(m.ncb + NBM_P2, cls);
    w16(m.ncb + NBM_P3, prio);
    return len > 0xFFFF ? NBME_BUFSIZE : call(&m, NBM_WRITE, msg, len, name, 0);
}

unsigned NetMessageBufferSend(const char *srv, const char *to, const char *text, unsigned len)
{
    struct nb_msg m = { 0 };
    if (srv && *srv)
        return NBME_PARAM;              /* nur von diesem Rechner aus */
    return len > NBM_MSGMAX ? NBME_BUFSIZE : call(&m, NBM_SEND, text, len, to, 0);
}

static unsigned alias(const char *srv, const char *name, int fwd, unsigned add)
{
    struct nb_msg m = { 0 };
    if ((srv && *srv) || fwd)
        return NBME_PARAM;
    w16(m.ncb + NBM_P1, add);
    return call(&m, NBM_ALIAS, 0, 0, name, 0);
}
unsigned NetMessageNameAdd(const char *srv, const char *name, int fwd) { return alias(srv, name, fwd, 1); }
unsigned NetMessageNameDel(const char *srv, const char *name, int fwd) { return alias(srv, name, fwd, 0); }

unsigned NbMessageNames(char *buf, unsigned len, unsigned short *n, unsigned short *on)
{
    struct nb_msg m = { 0 };
    unsigned r = call(&m, NBM_NAMES, 0, len, 0, buf);
    *n = r ? 0 : (unsigned short)g16(m.ncb + NBM_P0);
    *on = r ? 0 : (unsigned short)g16(m.ncb + NBM_P1);
    return r;
}
