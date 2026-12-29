/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * NetBios* fuer FAPI-Programme (Schnittstelle apps/nbapi.h). Der Kern
 * steht in include/nbapi.h und gilt ebenso fuer NETAPI.DLL der OS/2-1.x-
 * Schicht (os2/netapi.c).
 */
#define FAPI_NO_IMPL                    /* puts usw. liefert das Programm */
#include "fapi.h"
#define NBA_F(fn, a1, a2, a3) fapi_call((fn), (a1), (a2), (a3))
#include "../include/nbapi.h"
#include "nbapi.h"

unsigned NetBiosOpen(const char __far *dev, char __far *res, unsigned opt,
                     unsigned short __far *ph)
{
    (void)res;
    return nba_open(dev, opt, ph);
}

unsigned NetBiosClose(unsigned h, unsigned res)
{
    (void)res;
    return nba_close(h);
}

unsigned NetBiosSubmit(unsigned h, unsigned opt, unsigned char __far *ncb)
{
    return nba_submit(h, opt, ncb);
}

unsigned NetBiosEnum(const char __far *srv, int level, char __far *buf,
                     unsigned cb, unsigned short __far *rd,
                     unsigned short __far *tot)
{
    return nba_enum(srv, level, (unsigned char __far *)buf, cb, rd, tot);
}

unsigned NetBiosGetInfo(const char __far *srv, const char __far *dev,
                        int level, char __far *buf, unsigned cb,
                        unsigned short __far *avail)
{
    return nba_getinfo(srv, dev, level, (unsigned char __far *)buf, cb, avail);
}

unsigned DosMakeMailslot(const char __far *name, unsigned msgsize,
                         unsigned slotsize, unsigned short __far *ph)
{
    return nba_mmake(name, msgsize, slotsize, ph);
}

unsigned DosDeleteMailslot(unsigned h) { return nba_mdel(h); }

unsigned DosMailslotInfo(unsigned h, unsigned short __far *msgsize,
                         unsigned short __far *slotsize,
                         unsigned short __far *next, unsigned short __far *prio,
                         unsigned short __far *count)
{
    static unsigned short w[5];
    unsigned r = nba_minfo(h, w);
    if (r)
        return r;
    *msgsize = w[0];
    *slotsize = w[1];
    *next = w[2];
    *prio = w[3];
    *count = w[4];
    return 0;
}

unsigned DosReadMailslot(unsigned h, char __far *buf, unsigned short __far *ret,
                         unsigned short __far *next, unsigned short __far *prio,
                         unsigned long ms)
{
    return nba_mread(h, NBM_READ, buf, ret, next, prio, ms);
}

unsigned DosPeekMailslot(unsigned h, char __far *buf, unsigned short __far *ret,
                         unsigned short __far *next, unsigned short __far *prio)
{
    return nba_mread(h, NBM_PEEK, buf, ret, next, prio, 0);
}

unsigned DosWriteMailslot(const char __far *name, const char __far *msg,
                          unsigned len, unsigned prio, unsigned cls,
                          unsigned long ms)
{
    (void)ms;                           /* wartet nie                     */
    return nba_mwrite(name, msg, len, prio, cls);
}

unsigned NetMessageBufferSend(const char __far *srv, const char __far *to,
                              const char __far *text, unsigned len)
{
    if (srv && *srv)
        return NBA_ERR_INVALID_PARAM;   /* nur von diesem Rechner aus     */
    return nba_msend(to, text, len);
}

unsigned NetMessageNameAdd(const char __far *srv, const char __far *name, int fwd)
{
    if ((srv && *srv) || fwd)
        return NBA_ERR_INVALID_PARAM;
    return nba_malias(name, 1);
}

unsigned NetMessageNameDel(const char __far *srv, const char __far *name, int fwd)
{
    if ((srv && *srv) || fwd)
        return NBA_ERR_INVALID_PARAM;
    return nba_malias(name, 0);
}

unsigned NbMessageNames(char __far *buf, unsigned len, unsigned short __far *n,
                        unsigned short __far *on)
{
    return nba_mnames(buf, len, n, on);
}
