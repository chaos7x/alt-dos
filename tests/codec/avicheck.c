/* SPDX-License-Identifier: GPL-2.0-or-later */
/* avicheck.c - AVI.RDR unter Linux: Nach jedem Sprung muessen Zeit und Inhalt
   der Stuecke aller Spuren zu denen beim Durchlauf passen.
     avicheck DATEI SPRUENGE   (docs/MEDIEN.md) */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include "../../codec/reader.h"
short RDRENTRY(struct rdr_req *r);
static struct { unsigned sum, pts, track; } list[400000];
static unsigned nlist;
static struct rdr_req r;
static unsigned char buf[0x7000 + 64];
static char state[32768];

static short call(unsigned fn)
{
    r.fn = fn;
    return RDRENTRY(&r);
}
static unsigned sum(void)
{
    unsigned c = r.len, i;
    for (i = 0; i < r.len && i < 600; i++)
        c = c * 31 + buf[i];
    return c;
}
int main(int ac, char **av)
{
    unsigned total, i, n, k, want, key, video, seen = 0, bad = 0;
    r.size = sizeof(r);
    r.buf = buf;
    r.bufsize = 0x7000;
    r.state = state;
    r.file = open(av[1], O_RDONLY);
    r.flags = RO_EXT;
    if (call(RD_OPEN))
        return printf("RD_OPEN\n");
    r.track = 0;
    call(RD_TRACK);
    total = ((struct rdr_track *)buf)->total.lo;
    for (call(RD_NEXT); r.len; call(RD_NEXT))
        if (r.pflags & CP_PTS && nlist < 400000) {
            list[nlist].sum = sum();
            list[nlist].pts = r.pts.lo;
            list[nlist++].track = r.track;
        }
    for (k = atoi(av[2]); k; k--) {
        want = rand() % total;
        r.track = 0;
        r.pts.lo = want;
        r.pts.hi = 0;
        call(RD_SEEKT);
        key = r.pts.lo;
        for (n = video = 0; n < 12; n++) {
            call(RD_NEXT);
            if (!r.len)
                break;
            if (!(r.pflags & CP_PTS))
                continue;
            if (!r.track && !video++ && (r.pts.lo != key || key > want))
                bad++;
            for (i = 0; i < nlist; i++)
                if (list[i].track == r.track && list[i].pts == r.pts.lo && list[i].sum == sum())
                    break;
            seen++;
            bad += i == nlist;
        }
    }
    printf("%u Stuecke, nach Spruengen %u geprueft, %u falsch\n", nlist, seen, bad);
    return bad != 0;
}
