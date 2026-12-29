/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - NET SEND und NET NAME: den Nachrichtendienst (NETBIOS.EXE der 6.9)
 * gibt es hier noch nicht, also "nicht gestartet" */
#include "fapi32.h"
#include "../../include/nbmail.h"
#include "../../apps/nbapi.h"

unsigned NetMessageBufferSend(const char *srv, const char *to, const char *text, unsigned n)
{
    (void)srv, (void)to, (void)text, (void)n;
    return NBME_NOMSG;
}

unsigned NetMessageNameAdd(const char *srv, const char *name, int fwd)
{
    (void)srv, (void)name, (void)fwd;
    return NBME_NOMSG;
}

unsigned NetMessageNameDel(const char *srv, const char *name, int fwd)
{
    (void)srv, (void)name, (void)fwd;
    return NBME_NOMSG;
}

unsigned NbMessageNames(char *buf, unsigned len, unsigned short *n, unsigned short *on)
{
    (void)buf, (void)len;
    *n = *on = 0;
    return NBME_NOMSG;
}
