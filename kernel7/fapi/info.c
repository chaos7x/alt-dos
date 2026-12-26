/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Angaben ueber Speicher und Programme (MEM, PS)
 *
 * Die Gruppen heissen wie in der 6.x; was es hier nicht gibt (Boxen, DLLs,
 * Auslagerung), bleibt 0. */
#include "lib.h"

/* Wie in der 6.x hat jedes Programm einen Platz, solange es laeuft; hier merkt
 * ihn sich jedes Programm fuer sich. Die Nummern des Kernels sind eindeutig:
 * PROC_KILL trifft also nie ein anderes, das inzwischen entstand. Ein neues
 * bekommt den Platz, der am laengsten frei ist. Platz 0 fragt alle neu ab. */
static uint32_t ids[FAPI_NPROC];        /* 0 = frei */
static uint8_t prot[FAPI_NPROC];        /* er selbst und woran er haengt */
static struct nk_procstat ps;

static int get(uint32_t id)             /* -> ps */
{
    return id && !nk2(NK_PROC_NEXT, id - 1, &ps) && ps.id == id;
}

static void refresh(void)
{
    static uint8_t seen[FAPI_NPROC];
    static unsigned last;
    uint32_t me = 0;
    unsigned i, k;

    memset(seen, 0, sizeof seen);
    for (ps.id = 0; !nk2(NK_PROC_NEXT, ps.id, &ps);) {
        if (ps.flags & NKQ_SELF)
            me = ps.id;
        for (i = 0; i < FAPI_NPROC && ids[i] != ps.id; i++)
            ;
        for (k = 0; i == FAPI_NPROC && k < FAPI_NPROC; k++)
            if (!ids[(last + k) % FAPI_NPROC]) {
                i = (last + k) % FAPI_NPROC;
                last = i + 1;
                ids[i] = ps.id;
            }
        if (i < FAPI_NPROC)             /* sonst mehr, als hineinpassen */
            seen[i] = 1;
    }
    for (i = 0; i < FAPI_NPROC; i++)
        if (!seen[i])
            ids[i] = 0;
    memset(prot, 0, sizeof prot);
    while (get(me)) {
        for (i = 0; i < FAPI_NPROC; i++)
            if (ids[i] == me)
                prot[i] = 1;
        me = ps.flags & NKQ_TIED ? ps.parent : 0;
    }
}

unsigned DosProcId(unsigned i) { return i < FAPI_NPROC ? ids[i] : 0; }

static unsigned end_proc(uint32_t id)
{
    int32_t h, r;
    h = nk1(NK_PROC_OPEN, id);
    if (h < 0)
        return lib_err(h);
    r = nk2(NK_PROC_KILL, h, 255);
    if (!r)
        r = nk_wait1(h, 2000);          /* raeumt erst noch auf */
    nk1(NK_CLOSE, h);
    return r > 0 ? 0 : lib_err(r);
}

unsigned DosProc(unsigned what, unsigned i, void *buf)
{
    struct fapi_proc3 *q = buf;
    struct nk_procstat t;
    uint32_t parent;
    unsigned n;

    if (what > PROC_INFO3)
        return FAPI_ERR_NOSUPPORT;
    if (i >= FAPI_NPROC)
        return FAPI_ERR_NOMORE;
    if (what == PROC_KILL)
        return !ids[i] ? FAPI_ERR_NOMORE :
               prot[i] ? FAPI_ERR_DENIED : end_proc(ids[i]);
    if (!i)
        refresh();
    memset(q, 0, what == PROC_INFO ? sizeof q->p2.p
              : what == PROC_INFO2 ? sizeof q->p2 : sizeof *q);
    if (!get(ids[i]))
        return 0;                       /* Platz frei */
    q->p2.p.state = ps.flags & NKQ_READY ? 1 : 2;
    q->p2.p.flags = (unsigned char)((ps.flags & NKQ_SELF ? PROC_SELF : 0) |
                                    (ps.flags & NKQ_FIXED || prot[i] ? PROC_PROT : 0));
    q->p2.p.session = (unsigned char)(ps.session - 1);  /* FFh: keine */
    q->p2.p.kb = (unsigned short)((ps.code_pages + ps.data_pages) * 4);
    lib_cp437(q->p2.p.name, sizeof q->p2.p.name, ps.name, lib_len(ps.name));
    lib_cp437(q->p2.p.args, sizeof q->p2.p.args, ps.args, lib_len(ps.args));
    for (n = 0; q->p2.p.name[n]; n++)
        q->p2.p.name[n] = lib_up(q->p2.p.name[n]);
    /* wer nicht daran haengt (START, DETACH, RUN=), steht fuer sich */
    parent = ps.flags & NKQ_TIED ? ps.parent : 0;
    for (n = 0; n < FAPI_NPROC && (!parent || ids[n] != parent); n++)
        ;
    q->p2.p.parent = (unsigned char)(n < FAPI_NPROC ? n : 0xFF);
    if (what == PROC_INFO)
        return 0;
    q->p2.now = DosQTicks();
    q->p2.cpu = lib_ticks(ps.cpu_us);
    q->p2.age = lib_ticks(ps.age_us);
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
