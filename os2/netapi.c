/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NETAPI.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md): NetBios* wie der LAN
 * Manager fuer OS/2 (NetBiosOpen/Close/Enum/GetInfo/Submit). Der Kern
 * ist derselbe wie fuer FAPI-Programme (include/nbapi.h); jedes NCB fuehrt
 * der Dienst NETBIOS.EXE aus (docs/NETBIOS-BOX.md "FAPI und OS/2").
 * Eigener Code nach der veroeffentlichten Schnittstelle; Fehlernummern
 * wie LAN Manager (2102 NERR_NetNotStarted, 2123 NERR_BufTooSmall).
 */
#include "os2dll.h"
#define NBA_F(fn, a1, a2, a3) F((fn), (a1), (a2), (a3))
#define NBA_NOMAIL                      /* Mailslots nur fuer FAPI       */
#include "../include/nbapi.h"

const char os2_mod[] = "NETAPI";

USHORT API NETBIOSOPEN(PSZ dev, PSZ res, USHORT opt, PUSHORT ph)
{
    (void)res;
    return nba_open(dev, opt, ph);
}

USHORT API NETBIOSCLOSE(USHORT h, USHORT res)
{
    (void)res;
    return nba_close(h);
}

USHORT API NETBIOSENUM(PSZ srv, SHORT level, PBYTE buf, USHORT cb,
                       PUSHORT rd, PUSHORT tot)
{
    return nba_enum(srv, level, buf, cb, rd, tot);
}

USHORT API NETBIOSGETINFO(PSZ srv, PSZ dev, SHORT level, PBYTE buf,
                          USHORT cb, PUSHORT avail)
{
    return nba_getinfo(srv, dev, level, buf, cb, avail);
}

USHORT API NETBIOSSUBMIT(USHORT h, USHORT opt, PBYTE ncb)
{
    return nba_submit(h, opt, ncb);
}
