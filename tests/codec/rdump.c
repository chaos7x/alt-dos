/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdump.c - Dateileser pruefen (Linux): Inhalt einer Spur nach stdout, je Paket
   eine Zeile "pts laenge K" nach stderr. DATEI [SPUR [SPRUNG]] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include "../../codec/codec.h"
#include "../../codec/reader.h"
short RDRENTRY(struct rdr_req *);
int main(int ac, char **av)
{
    static unsigned char buf[RD_MINBUF], st[65536];
    struct rdr_req r;
    int t = ac > 2 ? atoi(av[2]) : 0, i;
    unsigned n = 0;
    memset(&r, 0, sizeof(r));
    r.size = sizeof(r);
    r.buf = buf;
    r.bufsize = sizeof(buf);
    r.state = st;
    r.file = open(av[1], O_RDONLY);
    r.flags = RO_EXT;
    r.fn = RD_OPEN;
    if ((i = RDRENTRY(&r)) != 0)
        return fprintf(stderr, "oeffnen %d\n", i), 1;
    for (i = 0; i < r.ntracks; i++) {
        struct rdr_track *k = (void *)buf;
        r.fn = RD_TRACK;
        r.track = i;
        RDRENTRY(&r);
        if (ac < 3)
            printf("%d: Art %d %.4s id %X %u/%u laenge %u rate %u kan %u bits %u %ux%u flags %x kopf %u\n", i, k->kind,
                   (char *)&k->format, k->id, k->tnum, k->tden, k->total.lo, k->rate, k->chans, k->bits,
                   k->width, k->height, k->flags, r.len);
    }
    if (ac < 3)
        return 0;
    if (ac > 3) {
        r.fn = RD_SEEKT;
        r.track = t;
        r.pts.lo = atoi(av[3]);
        r.pts.hi = 0;
        i = RDRENTRY(&r);
        fprintf(stderr, "Sprung %d ab %u\n", i, r.pts.lo);
    }
    r.mask = 1UL << t;
    for (;;) {
        r.fn = RD_NEXT;
        r.bufsize = sizeof(buf);
        if (RDRENTRY(&r) || !r.len)
            return 0;
        if (r.track != t)
            return fprintf(stderr, "falsche Spur\n"), 1;
        if (r.pflags & CP_START)
            n = 0;
        n += r.len;
        fwrite(buf, 1, r.len, stdout);
        if (r.pflags & CP_END)
            fprintf(stderr, r.pflags & CP_PTS || 1 ? "%d %u %s\n" : "- %u %s\n", (int)r.pts.lo, n, r.pflags & CP_KEY ? "K" : "");
        if (r.pflags & CP_LAST)
            return 0;
    }
}
