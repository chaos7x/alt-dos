/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * THUMB.EXE - ein Vorschaubild aus einem Film holen (docs/MEDIEN.md
 * "Vorschaubilder"). Der Datei-Manager startet es im Hintergrund und beendet
 * es, wenn der Benutzer weitergeht: Dekoder und Leser laufen so nicht in ihm,
 * und ein haengendes Netzlaufwerk haelt ihn nicht auf.
 *     THUMB name stelle       (include/thumb.h)
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "medlib.h"
#include "../codec/muldiv.h"
#include "../include/thumb.h"

#ifdef FAPI32                           /* 7.x: Ergebnis ueber die Leitung   */
int __real_med_thread(void (*fn)(void), void *sp, unsigned prio);
int __wrap_med_thread(void (*fn)(void), void *sp, unsigned prio)
{                                       /* alle hinter den normalen (8)      */
    return __real_med_thread(fn, sp, prio > 7 ? prio - 6 : 1);
}
static void out(const void *b, unsigned n)
{
    const char *p = b;
    unsigned k;
    for (; n; n -= k, p += k) {
        k = DosWrite(STDOUT, p, n);
        if (FAPI_FAILED(k) || !k)
            DosExit(1);
    }
}
#endif
static struct md med;
static char args[FAPI_ARGLEN], name[40] = "\\SHAREMEM\\", path[FAPI_PATHLEN];
static volatile unsigned shown;

static void show(struct md *m)
{
    m = m;
    shown = 1;
}
/* Etwas zu sehen? Schwarze und einfarbige Bilder (Anfang, Blende) haben kaum
   ungleiche Nachbarn */
static int plain(void)
{
    unsigned char __far *p = (unsigned char __far *)MK_FP(med.pic.sel[med.pic.cur * med.pic.nseg], 0);
    unsigned b = (med.fmt + 7) >> 3, x, y, n = 0;
    for (y = 0; y < med.pic.h; y++, p += med.pic.pitch)
        for (x = b; x < med.pic.w * b; x++)
            if (p[x] > p[x - b] + 8 || p[x] + 8 < p[x - b])
                n++;
    return n < med.pic.w * med.pic.h / 32;
}

void main(void)
{
    static const unsigned char part[3] = { 8, 3, 2 };   /* Film / n          */
    struct thumb __far *t;
    unsigned off = 0, i, k;
    unsigned long f;
    char *a;
#ifdef FAPI32
    static struct thumb th;
    DosGetArgs(args);
    a = skip(args);
    if (!*a) {
        puts("THUMB holt Vorschaubilder f\x81r den Datei-Manager.\r\n");
        DosExit(1);
    }
    scopy(path, a, sizeof(path));
    t = &th;
    t->size = sizeof(th);
    t->fmt = CVF_24;
    off = ((TH_W * 3 + 3) & ~3U) * TH_H;
#else
    struct fapi_prty pr;
    unsigned seg;
    DosGetArgs(args);
    a = skip(args);
    word(a, name + 10, sizeof(name) - 10);
    for (a = next_word(a); *a >= '0' && *a <= '9'; a++)
        off = off * 10 + *a - '0';
    seg = DosGetShrSeg(name);
    if (!off || FAPI_FAILED(seg)) {
        puts("THUMB holt Vorschaubilder f\x81r den Datei-Manager.\r\n");
        DosExit(1);
    }
    t = (struct thumb __far *)MK_FP(seg, off);
    for (i = 0; i < sizeof(path) - 1 && (path[i] = t->path[i]) != 0; i++)
        ;
    pr.scope = PRTYS_PROCESS;           /* hinter allem anderen              */
    pr.cls = PRTYC_IDLE;
    pr.delta = 0;
    pr.rsv = 0;
    pr.id = 0xFFFF;
    DosSetPrty(&pr);
#endif
    med.show = show;
    med.fmt = t->fmt;
    med.maxw = TH_W;
    med.maxh = TH_H;
    med.mute = med.nearkey = 1;
    k = md_open(&med, path);
    if (!k && (!med.hasv || med.pic.nseg != 1 || (unsigned long)med.pic.h * med.pic.pitch > off))
        k = MDE_NONE;
    for (i = 0; !k && i < 3; i++) {
        f = med.frames ? muldiv(med.frames, 1, part[i]) : 0;
        shown = 0;
        k = md_goto(&med, f);
        while (!k && !shown) {          /* zu Ende, ohne dass eines kam?     */
            if (!med.live[1]) {         /* Bildthread                        */
                if (!shown)
                    k = MDE_NONE;
                break;
            }
            DosSleep(20);
        }
        if (k || !med.frames || !plain())
            break;
    }
    if (shown) {                        /* auch das letzte einfarbige zeigen */
        unsigned char __far *q = (unsigned char __far *)MK_FP(med.pic.sel[med.pic.cur * med.pic.nseg], 0);
#ifndef FAPI32
        unsigned char __far *z = (unsigned char __far *)MK_FP(seg, 0);
        for (i = 0; i < med.pic.h * med.pic.pitch; i++)
            z[i] = q[i];
#endif
        t->w = med.pic.w;
        t->h = med.pic.h;
        t->pitch = med.pic.pitch;
        t->vw = (unsigned)med.vt.width;
        t->vh = (unsigned)med.vt.height;
        t->ms = med.total;
        t->state = TH_OK;
#ifdef FAPI32
        t->pitch = (unsigned short)((t->w * 3 + 3) & ~3U);      /* wie ein DIB */
        out(t, sizeof(*t));
        for (i = med.pic.h; i--; )
            out(q + i * med.pic.pitch, t->pitch);
#endif
    } else {
        t->err = k;
        t->state = TH_FAIL;
#ifdef FAPI32
        out(t, sizeof(*t));
#endif
    }
    md_close(&med);
    DosExit(0);
}
