/* SPDX-License-Identifier: GPL-2.0-or-later */
/* codstr.c - Codec-Dienst: Dateileser laden, siehe codstr.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "codstr.h"
#include "util.h"

void cs_rdfree(struct cs_rdr *d)
{
    if (d->mod)
        DosFreeModule(d->mod);
    d->mod = 0;
}
unsigned cs_rdload(struct cs_rdr *d, const char *path, struct rdr_info *ri)
{
    static struct fapi_procaddr pa;
    static struct rdr_req rq;
    cs_rdfree(d);
    if (FAPI_FAILED(DosLoadModule(path, &d->mod))) {
        d->mod = 0;
        return CS_NORDR;
    }
    pa.mod = d->mod;
    pa.ord = 0;
    scopy(pa.name, RDR_ENTRY, sizeof(pa.name));
    if (!FAPI_FAILED(DosGetProcAddr(&pa))) {
        d->fn = (RDFN)MK_FP(pa.sel, pa.off);
        rq.size = sizeof(rq);
        rq.fn = RD_INFO;
        rq.buf = (unsigned char __far *)ri;
        rq.bufsize = sizeof(*ri);
        if (d->fn(&rq) == RDR_OK && ri->abi >> 8 == RDR_ABI >> 8)
            return 0;
    }
    cs_rdfree(d);
    return CS_NORDR;
}
