/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Dateiliste der Packprogramme, siehe flist.h */
#include <i86.h>
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "flist.h"

#define LISTSZ 61440U
#define SMALL  8192U

unsigned list_each(const char *dir, const char *pat,
                   void (*fn)(const char *path, struct fapi_dirent *e), int *more)
{
    static struct fapi_dirent e;
    static char full[FAPI_PATHLEN];
    unsigned sel, len = LISTSZ, n, end = 0, hits = 0;
    unsigned char __far *l;
    unsigned __far *w;
    char *b;

    *more = 0;
    sel = DosAllocSeg(len);
    if (FAPI_FAILED(sel) || !sel) {
        len = SMALL;
        sel = DosAllocSeg(len);
        if (FAPI_FAILED(sel) || !sel) {
            *more = 1;
            return 0;
        }
    }
    l = MK_FP(sel, 0);
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dir)); n++) {
        if ((e.attr & 0x18) || !match(e.name, pat))
            continue;
        if (len - end < slen(e.name) + 9) {
            *more = 1;
            break;
        }
        w = (unsigned __far *)(l + end);
        w[0] = e.date;
        w[1] = e.time;
        *(unsigned long __far *)(w + 2) = e.size;
        end += 8;
        for (b = e.name; (l[end++] = *b) != 0; b++)
            ;
        hits++;
    }
    for (n = 0; n < end; ) {
        w = (unsigned __far *)(l + n);
        e.attr = 0;
        e.date = w[0];
        e.time = w[1];
        e.size = *(unsigned long __far *)(w + 2);
        n += 8;
        for (b = e.name; (*b = l[n++]) != 0; b++)
            ;
        join(full, dir, e.name, sizeof(full));
        fn(full, &e);
    }
    DosFreeSeg(sel);
    return hits;
}

int end_file(unsigned h, int sync)
{
    int bad = sync && FAPI_FAILED(DosBufReset(h));
    return FAPI_FAILED(DosClose(h)) || bad;
}
