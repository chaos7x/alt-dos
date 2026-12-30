/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Kunden des Dienstes NETBIOS.EXE, von apps/task_netbios.c
 * eingebunden: statt der Bruecke im Kernel (FAPI_NBQ) und des gemeinsamen
 * Segments der 6.x der Port aus nbport.h. Kunde k ist fuer den Rest "Box"
 * WCLI + k; endet sein Programm, ist seine Pipe zu. */
#include "lib.h"
#include "nbport.h"

struct nb_req {                         /* wie struct fapi_nbq, breiter */
    unsigned       id, box, len, dir;
    unsigned long  lin, off;
    unsigned char  ncb[64];
};
#define fapi_nbq    nb_req

#define NRQ         32                  /* offene Auftraege */
static int32_t nb_port;
static struct {
    int32_t        r, w;                /* 0 = frei */
    unsigned       got;                 /* vom Auftrag gelesen */
    struct nb_msg  h;
    unsigned char *buf;
} cl[NBW_NCLI];
static struct {
    unsigned char *buf;                 /* 0 = frei */
    unsigned       len, k;
    uint32_t       id;
    int32_t        w;
} rq[NRQ];
static int nb_open;                     /* net_poll darf wegen der Kunden enden */

static struct nb_req q;
static unsigned do_ncb(unsigned b);
static void box_reset(unsigned b);
static void pend_drop(unsigned b, unsigned num, unsigned rc);
static void ss_box_end(unsigned b);
static void ml_box_end(unsigned b);
static void local_pump(void);

static void *nb_alloc(unsigned n)
{
    unsigned r = DosAllocSeg(n ? n : 1);
    return FAPI_FAILED(r) ? 0 : (void *)r;
}

static unsigned nbq_xfer(struct nb_req *r)
{
    unsigned char *p = r->id < NRQ ? rq[r->id].buf : 0;
    if (!p || r->lin > rq[r->id].len || r->len > rq[r->id].len - r->lin)
        return FAPI_ERROR;
    if (r->dir)
        memcpy(p + r->lin, (void *)r->off, r->len);
    else
        memcpy((void *)r->off, p + r->lin, r->len);
    return 0;
}

static int gives(const unsigned char *n)    /* Befehl liefert Daten? */
{
    switch (n[0] & 0x7F) {
    case NBM_CMD:
        return n[3] == NBM_READ || n[3] == NBM_PEEK || n[3] == NBM_NAMES;
    case 0x15: case 0x16: case 0x21: case 0x23: case 0x33: case 0x34: case 0x78:
        return 1;
    }
    return 0;
}

static void nbq_done(struct nb_req *r)
{
    struct nb_msg m;
    unsigned i = r->id;
    if (i >= NRQ || !rq[i].buf)
        return;
    m.id = rq[i].id;
    memcpy(m.ncb, r->ncb, 64);
    m.len = gives(m.ncb) ? m.ncb[8] | (unsigned)m.ncb[9] << 8 : 0;
    if (m.len > rq[i].len)
        m.len = rq[i].len;
    if (rq[i].w && nk_write(rq[i].w, &m, sizeof m) == sizeof m && m.len)
        nk_write(rq[i].w, rq[i].buf, m.len);
    DosFreeSeg((unsigned)rq[i].buf);
    rq[i].buf = 0;
}

static int w_alive(unsigned k) { return k < NBW_NCLI && cl[k].r; }

static void cl_end(unsigned k)
{
    unsigned i, b = WCLI + k;
    nk1(NK_CLOSE, cl[k].r);
    nk1(NK_CLOSE, cl[k].w);
    if (cl[k].buf)
        DosFreeSeg((unsigned)cl[k].buf);
    memset(&cl[k], 0, sizeof cl[k]);
    pend_drop(b, 0, 0);
    for (i = 0; i < NRQ; i++)
        if (rq[i].buf && rq[i].k == k) {
            DosFreeSeg((unsigned)rq[i].buf);
            rq[i].buf = 0;
        }
    ss_box_end(b);
    ml_box_end(b);
    box_reset(b);
    boxon[b] = 0;
}

static void cl_run(unsigned k)          /* der Auftrag ist vollstaendig */
{
    unsigned i, r;
    for (i = 0; i < NRQ && rq[i].buf; i++)
        ;
    cl[k].got = 0;
    if (i == NRQ) {
        cl[k].h.ncb[NCB_RET] = cl[k].h.ncb[NCB_CPLT] = R_TOOMANY;
        cl[k].h.len = 0;
        nk_write(cl[k].w, &cl[k].h, sizeof cl[k].h);
        DosFreeSeg((unsigned)cl[k].buf);
        cl[k].buf = 0;
        return;
    }
    rq[i].buf = cl[k].buf;
    rq[i].len = cl[k].h.len;
    rq[i].id = cl[k].h.id;
    rq[i].w = cl[k].w;
    rq[i].k = k;
    cl[k].buf = 0;
    q.id = i;
    q.box = WCLI + k;
    q.lin = cl[k].h.id;                 /* CANCEL nennt den Auftrag so */
    memcpy(q.ncb, cl[k].h.ncb, 64);
    r = do_ncb(q.box);
    if (r != R_PEND) {
        q.id = i;
        q.ncb[NCB_RET] = q.ncb[NCB_CPLT] = (unsigned char)r;
        nbq_done(&q);
    }
    local_pump();
}

/* neue Kunden und Auftraege. Gelesen wird nur, was schon da ist: ein Kunde,
 * der mitten im Auftrag stehen bleibt, haelt niemanden auf */
static void w_poll(void)
{
    unsigned k, n, any;
    int32_t h[2], r;
    while (nk2(NK_ACCEPT, nb_port, NK_U(h)) >= 0) {
        for (k = 0; k < NBW_NCLI && cl[k].r; k++)
            ;
        if (k == NBW_NCLI) {
            nk1(NK_CLOSE, h[0]);
            nk1(NK_CLOSE, h[1]);
            continue;
        }
        cl[k].r = h[0];
        cl[k].w = h[1];
    }
    do
        for (any = k = 0; k < NBW_NCLI; k++) {
            if (!cl[k].r || nk4(NK_WAIT, &cl[k].r, 1, NKW_ANY, 0))
                continue;
            any = 1;
            n = sizeof cl[k].h;
            if (cl[k].got < n)
                r = rd(cl[k].r, (char *)&cl[k].h + cl[k].got, n - cl[k].got);
            else
                r = rd(cl[k].r, cl[k].buf + cl[k].got - n, n + cl[k].h.len - cl[k].got);
            if (r <= 0) {
                cl_end(k);
                continue;
            }
            cl[k].got += (unsigned)r;
            if (cl[k].got == n && (cl[k].h.len > NB_MAX || !(cl[k].buf = nb_alloc(cl[k].h.len))))
                cl_end(k);
            else if (cl[k].got >= n && cl[k].got == n + cl[k].h.len)
                cl_run(k);
        }
    while (any);
}

/* fapi/net.c: worauf NET_SELECT sonst noch wartet */
unsigned lib_sel_extra(int32_t *h)
{
    unsigned k, n = 0;
    if (!nb_open)
        return 0;
    h[n++] = nb_port;
    for (k = 0; k < NBW_NCLI; k++)
        if (cl[k].r)
            h[n++] = cl[k].r;
    return n;
}
