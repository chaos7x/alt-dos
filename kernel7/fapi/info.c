/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Angaben ueber Speicher und Programme (MEM, PS)
 *
 * Die Gruppen heissen wie in der 6.x; was es hier nicht gibt (Boxen, DLLs,
 * Auslagerung), bleibt 0. */
#include "lib.h"

static struct nk_procstat ps;
static unsigned ps_next;                /* so viele sind durch, ps = letzter */

/* Programm Nummer i ab 0; am Stueck gefragt, kostet jedes nur einen Aufruf */
static int get(unsigned i)
{
    if (i + 1 == ps_next && i)
        return 1;
    if (i < ps_next || !i) {
        ps_next = 0;
        ps.id = 0;
    }
    for (; ps_next <= i; ps_next++)
        if (nk2(NK_PROC_NEXT, ps.id, &ps)) {
            ps_next = 0;
            return 0;
        }
    return 1;
}

unsigned DosProc(unsigned what, unsigned i, void *buf)
{
    struct fapi_proc3 *q = buf;
    struct nk_procstat t;
    unsigned n;

    if (what != PROC_INFO && what != PROC_INFO2 && what != PROC_INFO3)
        return FAPI_ERR_NOSUPPORT;
    if (!get(i))
        return FAPI_ERR_NOMORE;
    memset(q, 0, what == PROC_INFO ? sizeof q->p2.p
              : what == PROC_INFO2 ? sizeof q->p2 : sizeof *q);
    q->p2.p.state = 1;
    q->p2.p.parent = 0xFF;
    q->p2.p.session = (unsigned char)(ps.session - 1);  /* FFh: keine */
    q->p2.p.kb = (unsigned short)((ps.code_pages + ps.data_pages) * 4);
    lib_cp437(q->p2.p.name, sizeof q->p2.p.name, ps.name, lib_len(ps.name));
    for (n = 0; q->p2.p.name[n]; n++)
        q->p2.p.name[n] = lib_up(q->p2.p.name[n]);
    if (what == PROC_INFO)
        return 0;
    q->p2.now = DosQTicks();
    if (what == PROC_INFO2)
        return 0;
    q->code_kb = ps.code_pages * 4;
    q->data_kb = (ps.data_pages + ps.stack_pages) * 4;
    q->alloc_kb = ps.alloc_pages * 4;
    for (t.id = 0; ps.file && !nk2(NK_PROC_NEXT, t.id, &t);)
        if (t.id != ps.id && t.file == ps.file && t.volume == ps.volume &&
            q->shared < 255)
            q->shared++;
    n = ps.handles;
    q->nseg = (unsigned short)n;
    return 0;
}

unsigned DosMemInfo(struct fapi_meminfo *m)
{
    struct nk_sysinfo s;
    struct nk_procstat p;
    memset(m, 0, sizeof *m);
    nk1(NK_SYSINFO, &s);
    for (p.id = 0; !nk2(NK_PROC_NEXT, p.id, &p);) {
        m->apps_kb = (unsigned short)(m->apps_kb +
                                      (p.data_pages + p.stack_pages) * 4);
        m->alloc_kb = (unsigned short)(m->alloc_kb + p.alloc_pages * 4);
    }
    m->total_kb32 = s.total_pages * 4 + s.low_kb;
    m->free_kb32 = (s.free_pages - s.idle_pages) * 4;
    m->total_kb = m->total_kb32 > 0xFFFF ? 0xFFFF : (unsigned short)m->total_kb32;
    m->free_kb = m->free_kb32 > 0xFFFF ? 0xFFFF : (unsigned short)m->free_kb32;
    m->kernel_kb = (unsigned short)(s.kernel_pages * 4);
    m->ktab_kb = s.object_pages * 4;
    m->task_kb = s.stack_pages * 4;
    m->pgt_kb = (s.table_pages + s.space_pages) * 4;
    m->conv_kb = (unsigned short)s.low_kb;
    return 0;
}

unsigned lib_cacheinfo(struct fapi_cacheinfo *c, unsigned n)
{
    struct nk_sysinfo s;
    unsigned kb;
    if (n < sizeof *c)
        return FAPI_ERR_ARG;
    nk1(NK_SYSINFO, &s);
    kb = s.cache_pages * 4;
    c->kb = kb > 0xFFFF ? 0xFFFF : (unsigned short)kb;
    c->delay_s = 2;                     /* 1,5 s, siehe docs */
    c->hits = s.cache_hits;
    c->misses = s.cache_misses;
    c->dirty = (unsigned short)s.dirty_pages;
    kb = (s.cache_pages - s.idle_pages) * 4;    /* davon in Gebrauch */
    c->min_kb = kb > 0xFFFF ? 0xFFFF : (unsigned short)kb;
    kb = (s.cache_pages - s.idle_pages + s.free_pages) * 4;
    c->max_kb = kb > 0xFFFF ? 0xFFFF : (unsigned short)kb;
    return 0;
}
