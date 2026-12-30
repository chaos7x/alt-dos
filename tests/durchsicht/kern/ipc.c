/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Warteschlange: PEEK hinter einem Eintrag, den es nicht mehr gibt, darf
   nicht warten; Uhr stellen nimmt keinen 31.2. (kern/zahlen.sh) */
#include "fapi.h"

static struct fapi_queue q;
static unsigned short dt[2], alt[2];

static void zeig(const char *t, unsigned r)
{
    static char b[5];
    unsigned k;
    puts(t);
    for (k = 0; k < 4; k++, r <<= 4)
        b[k] = "0123456789ABCDEF"[r >> 12];
    puts(b);
    puts("\r\n");
}

static void put(unsigned n)
{
    q.request = n;
    q.len = 0;
    q.prty = 0;
    DosQueue(QUEUE_WRITE, &q, 0);
}

static void tag(const char *t, unsigned d, unsigned m, unsigned y)
{
    dt[0] = (unsigned short)(((y - 1980) << 9) | (m << 5) | d);
    dt[1] = 12 << 11;
    zeig(t, DosSetDateTime(dt));
}

void main(void)
{
    unsigned e;
    q.order = QUE_FIFO;
    zeig("CREATE            ", DosQueue(QUEUE_CREATE, &q, "\\QUEUES\\PROBE"));
    put(1);
    put(2);
    q.elem = 0;
    q.ms = 0;
    zeig("PEEK erster       ", DosQueue(QUEUE_PEEK, &q, 0));
    e = q.elem;
    zeig("PEEK zweiter      ", DosQueue(QUEUE_PEEK, &q, 0));
    q.elem = e;
    zeig("READ erster       ", DosQueue(QUEUE_READ, &q, 0));
    q.elem = e;
    q.ms = 500;
    zeig("PEEK hinter Weg   ", DosQueue(QUEUE_PEEK, &q, 0));
    q.elem = 0;
    q.ms = 0;
    zeig("PEEK von vorn     ", DosQueue(QUEUE_PEEK, &q, 0));
    zeig("  Kennwort        ", q.request);
    zeig("PEEK hinter letzt ", DosQueue(QUEUE_PEEK, &q, 0));
    DosQueue(QUEUE_CLOSE, &q, 0);
    DosGetDateTime(alt);
    tag("31.02.2026        ", 31, 2, 2026);
    tag("29.02.2026        ", 29, 2, 2026);
    tag("29.02.2028        ", 29, 2, 2028);
    tag("31.04.2027        ", 31, 4, 2027);
    tag("30.04.2027        ", 30, 4, 2027);
    tag("31.12.2027        ", 31, 12, 2027);
    DosSetDateTime(alt);
}
