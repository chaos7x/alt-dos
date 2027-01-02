/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * medtest.c - Medien-Bibliothek (apps/medlib.h) ohne Oberflaeche pruefen
 *   MEDTEST Datei [Sekunden]
 * spielt an, haelt an, geht einzelne Bilder vor und zurueck, springt und
 * vergleicht: dasselbe Bild muss auf jedem Weg gleich aussehen.
 */
#include <i86.h>
#include "../../apps/fapi.h"
#include "../../apps/util.h"
#include "../../apps/medlib.h"

static struct md med;
static char args[FAPI_ARGLEN], name[FAPI_PATHLEN];
static volatile unsigned shown;
static unsigned bad;

static void n_(const char *s, unsigned long v)
{
    puts(s);
    put_num(v, 0, 0);
}
static void show(struct md *m)
{
    m = m;
    shown++;
}
static unsigned long sum(void)          /* Pruefsumme des sichtbaren Bildes  */
{
    unsigned long c = 0;
    unsigned s, i, y = 0, k, b = med.pic.cur;
    for (s = 0; s < med.pic.nseg; s++, y += k) {
        unsigned short __far *p = (unsigned short __far *)MK_FP(med.pic.sel[b * med.pic.nseg + s], 0);
        k = med.pic.h - y > med.pic.rps ? med.pic.rps : med.pic.h - y;
        for (i = 0; i < (k * med.pic.pitch) >> 1; i++)
            c = (c << 1 | c >> 31) + p[i];
    }
    return c;
}
static void settle(unsigned long f)
{
    unsigned i;
    for (i = 0; i < 1000 && !(med.vready && med.cur == f); i++)
        DosSleep(10);
    if (i == 1000) {
        n_("  FEHLER: Bild ", f);
        n_(" kommt nicht, sichtbar ", med.cur);
        puts("\r\n");
        bad++;
    }
}
static unsigned long at(unsigned long f)
{
    if (md_goto(&med, f))
        bad++;
    settle(f);
    return sum();
}
static void state(const char *w)
{
    char tc[16];
    puts(w);
    n_(": Bild ", med.cur);
    md_tctext(&med, med.cur, tc);
    puts(" = ");
    puts(tc);
    n_(", ", md_ms(&med));
    n_(" ms, gezeigt ", shown);
    n_(", ausgelassen ", med.dropped);
    n_(", Tonpausen ", med.gaps);
    puts("\r\n");
}

void main(void)
{
    char *a;
    unsigned r, i, s = 5, t;
    unsigned long f, c[5], g, ms;
    DosGetArgs(args);
    a = skip(args);
    word(a, name, sizeof(name));
    a = next_word(a);
    if (*a >= '0' && *a <= '9')
        for (s = 0; *a >= '0' && *a <= '9'; a++)
            s = s * 10 + *a - '0';
    med.show = show;
    med.fmt = CVF_565;
    r = md_open(&med, name);
    puts(name);
    if (r) {
        n_(": Fehler ", r);
        puts("\r\n");
        DosExit(1);
    }
    n_(": Bild ", med.hasv);
    n_(" ", med.vt.width);
    n_("x", med.vt.height);
    n_(", ", med.vt.fnum);
    n_("/", med.vt.fden);
    n_(", ", med.frames);
    n_(" Bilder, ", med.total);
    n_(" ms, Ton ", med.hasa);
    n_(" ", med.at.rate);
    n_(" Hz (", med.verr);
    n_("/", med.aerr);
    puts(")\r\n");
    r = md_play(&med);
    for (i = 0; i < s; i++) {
        DosSleep(1000);
        md_poll(&med);
        state("  spielt");
    }
    if (med.hasv) {
        md_pause(&med);
        state("  Pause");
        f = med.frames > 60 ? med.frames >> 1 : 5;
        for (i = 0; i < 5; i++)
            c[i] = at(f + i);
        at(f);
        for (i = 1; i < 5; i++) {       /* einzeln vor                       */
            md_step(&med, 1);
            settle(f + i);
            if (sum() != c[i])
                n_("  FEHLER: vor ", i), bad++;
        }
        for (i = 4; i--; ) {            /* und zurueck                       */
            md_step(&med, -1);
            settle(f + i);
            if (sum() != c[i])
                n_("  FEHLER: zurueck ", i), bad++;
        }
        state("  Einzelbild");
        for (g = 0; g < 200; g++) {     /* Zeit und Timecode hin und zurueck */
            char tc[16];
            unsigned long x;
            if (md_msf(&med, md_fms(&med, g)) != g)
                n_("  FEHLER: Zeit ", g), bad++;
            md_tctext(&med, g, tc);
            if (g < med.frames && (!md_tcframe(&med, tc, &x) || x != g))
                n_("  FEHLER: Timecode ", g), bad++;
        }
    }
    /* Springen beim Spielen: laeuft die Uhr von dort weiter? */
    if (med.state != MDS_PLAY)
        md_play(&med);
    ms = med.total >> 2;
    t = DosQTicks();
    md_seek(&med, ms);
    n_("  Sprung nach ", ms);
    n_(" ms in ", (unsigned long)(DosQTicks() - t) * 10);
    puts(" ms\r\n");
    DosSleep(2000);
    state("  spielt");
    ms = med.total - 1500;              /* bis zum Ende                      */
    md_seek(&med, ms);
    for (i = 0; i < 100 && md_poll(&med) == MDS_PLAY; i++)
        DosSleep(100);
    n_("  Ende nach ", i * 100UL);
    state(" ms");
    if (med.state != MDS_END)
        puts("  FEHLER: kein Ende\r\n"), bad++;
    if (med.err)
        n_("  err ", med.err);
    md_close(&med);
    n_("  Fehler: ", bad);
    puts("\r\n");
}
