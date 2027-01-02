/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - SNDDEC: Ton einer Datei dekodieren (include/snddec.h)
 *
 * Die Medien-Bibliothek spielt wie immer, nur kommt statt der Karte die Leitung: der
 * Binder lenkt AudOpen und die anderen hierher um (-Wl,--wrap, build.sh). */
#include "../../apps/medlib.h"
#include "nk.h"
#include "../include/snddec.h"

static struct md m;
static struct snd_head hd = { .magic = SND_MAGIC };
static char args[FAPI_ARGLEN];

static void out(const void *b, uint32_t n)
{
    const char *p = b;
    int32_t k;
    for (; n; n -= (uint32_t)k, p += k) {
        k = nk5(NK_WRITE, 1, NK_U(p), n, NK_POS, NK_POS);
        if (k <= 0)
            DosExit(1);                 /* keiner hoert mehr zu */
    }
}
unsigned __wrap_AudOpen(const struct fapi_audfmt *f)
{
    if (hd.rate)                        /* die Leitung kennt nur ein Format */
        return f->rate == hd.rate && f->channels == hd.channels ? 0 : FAPI_ERROR;
    hd.rate = f->rate;
    hd.channels = f->channels;
    hd.total = m.total;
    out(&hd, sizeof hd);
    return 0;
}
unsigned __wrap_AudWrite(const void *b, unsigned n)
{
    out(b, n);
    return n;
}
unsigned __wrap_AudLeft(void) { return 0; }
unsigned __wrap_AudDrain(void) { return 0; }
unsigned __wrap_AudClose(void) { return 0; }

int main(void)
{
    unsigned long ms = 0;
    char *a = args;
    DosGetArgs(args);
    while (*a == ' ')
        a++;
    for (; *a >= '0' && *a <= '9'; a++)
        ms = ms * 10 + (unsigned)(*a - '0');
    while (*a == ' ')
        a++;
    if (md_open(&m, a) || !m.hasa)
        return 1;
    if (ms && md_seek(&m, ms))
        return 1;
    if (md_play(&m))
        return 1;
    while (md_poll(&m) == MDS_PLAY)
        DosSleep(50);
    return m.err != 0;
}
