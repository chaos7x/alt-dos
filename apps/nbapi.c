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
