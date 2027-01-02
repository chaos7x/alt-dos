/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: nebenher arbeiten, Werte spielen, WAV-Dateien
 *
 * Nur native API und GuiAlloc: PROGMAN nimmt es ohne die Fenster der Bibliothek. */
#include "media.h"

#define STACK   4096u
#define BUF     8192u

static void __attribute__((noreturn)) thread(void *arg)
{
    struct job *j = arg;
    j->fn(j->who);
    /* der Stapel wird erst nach done wieder benutzt: ab hier ohne ihn */
    __asm__ volatile("int $0xC0\n1: mov %1, %%eax\n int $0xC0\n jmp 1b"
                     : : "a"(NK_SIGNAL), "i"(NK_THREAD_EXIT), "b"(j->done), "c"(1), "d"(0),
                         "S"(0), "D"(0));
    __builtin_unreachable();
}
int job_start(struct job *j, void (*fn)(void *), void *who)
{
    int32_t t;
    if (!j->made) {
        j->stack = GuiAlloc(STACK);
        j->wake = nk2(NK_CREATE, NKO_EVENT, 0);
        j->done = nk2(NK_CREATE, NKO_EVENT, 1);
        if (!j->stack || j->wake < 0 || j->done < 0) {
            GuiFree(j->stack);
            if (j->wake >= 0)
                nk1(NK_CLOSE, j->wake);
            if (j->done >= 0)
                nk1(NK_CLOSE, j->done);
            return 0;
        }
        j->made = 1;
    }
    j->fn = fn;
    j->who = who;
    j->stop = 0;
    nk1(NK_RESET, j->wake);
    nk1(NK_RESET, j->done);
    t = nk4(NK_THREAD_START, thread, j->stack + STACK - 16, j, 9);
    if (t < 0) {
        nk1(NK_SIGNAL, j->done);
        return 0;
    }
    nk1(NK_CLOSE, t);
    return 1;
}
void job_ask(struct job *j)
{
    j->stop = 1;
    if (j->made)
        nk1(NK_SIGNAL, j->wake);
}
void job_wait(struct job *j)
{
    if (j->made)
        nk_wait1(j->done, NK_FOREVER);
}

/* --- Werte ------------------------------------------------------------------- */

static void shut(struct pcm *p)
{
    int32_t h = p->out;
    p->out = -1;
    nk1(NK_CLOSE, h);
    p->busy = 0;
}
static void play(void *who)
{
    struct pcm *p = who;
    uint32_t n, o;
    int32_t h[2], r = 0;
    h[0] = p->out;
    h[1] = p->j.wake;
    while (!p->j.stop && r >= 0 && (n = p->fill(p->who, p->room, BUF)) != 0)
        for (o = 0; o < n && !p->j.stop; o += (uint32_t)r) {
            r = nk5(NK_WRITE, NK_U(h[0]), NK_U(p->room + o), n - o, NK_TRY, NK_TRY);
            if (r < 0 && r != NK_E_TIMEOUT)
                break;
            if (r <= 0) {               /* voll */
                r = 0;
                nk4(NK_WAIT, h, 2, NKW_ANY, NK_FOREVER);
            }
            p->put += (uint32_t)r;
        }
    if (!p->j.stop)
        nk2(NK_SOUND, h[0], NKS_DRAIN);
    shut(p);
}
int pcm_open(struct pcm *p, const struct nk_sndfmt *f)
{
    int32_t r, h = nk2(NK_CREATE, NKO_SOUND, NKSO_PCM);
    if (h < 0)
        return h;
    r = nk3(NK_SOUND, h, NKS_FORMAT, f);
    if (!r && !p->room && !(p->room = GuiAlloc(BUF)))
        r = NK_E_NOMEM;
    if (r) {
        nk1(NK_CLOSE, h);
        return r;
    }
    p->put = p->last = 0;
    p->bps = f->rate * f->channels * (f->bits / 8U);
    p->busy = 1;
    p->out = h;
    return 0;
}
int pcm_start(struct pcm *p, uint32_t (*fill)(void *, uint8_t *, uint32_t), void *who)
{
    p->fill = fill;
    p->who = who;
    if (job_start(&p->j, play, p))
        return 1;
    shut(p);
    return 0;
}
/* Der Thread kann zwischen den beiden Fragen nachlegen: nie zurueck */
uint32_t pcm_heard(struct pcm *p)
{
    int32_t left = p->busy ? nk2(NK_SOUND, p->out, NKS_LEFT) : 0;
    uint32_t v = p->put;
    v = left > 0 ? v > (uint32_t)left ? v - (uint32_t)left : 0 : v;
    return p->last = v > p->last ? v : p->last;
}
void pcm_stop(struct pcm *p)
{
    if (p->busy) {
        pcm_heard(p);
        job_ask(&p->j);
        nk2(NK_SOUND, p->out, NKS_STOP);        /* weckt ihn auch aus NKS_DRAIN */
    }
    job_wait(&p->j);
}

/* --- Aufnahme ------------------------------------------------------------------ */

static void take(void *who)
{
    struct pcmrec *p = who;
    int32_t r;
    while ((r = nk5(NK_READ, NK_U(p->in), NK_U(p->room), BUF, NK_POS, NK_POS)) > 0)
        if (!p->sink(p->who, p->room, (uint32_t)r))
            break;
    p->bad = r < 0;
    nk1(NK_CLOSE, p->in);
    p->in = -1;
    p->busy = 0;
}
int rec_start(struct pcmrec *p, const struct nk_sndfmt *f,
              int (*sink)(void *, const uint8_t *, uint32_t), void *who)
{
    int32_t r, h;
    job_wait(&p->j);
    h = nk2(NK_CREATE, NKO_SOUND, NKSO_REC);
    if (h < 0)
        return h;
    r = p->room || (p->room = GuiAlloc(BUF)) ? nk3(NK_SOUND, h, NKS_FORMAT, f) : NK_E_NOMEM;
    if (!r) {
        p->sink = sink;
        p->who = who;
        p->in = h;
        p->bad = 0;
        p->busy = 1;
        if (job_start(&p->j, take, p))
            return 0;
        p->busy = 0;
        r = NK_E_NOMEM;
    }
    nk1(NK_CLOSE, h);
    return r;
}
void rec_stop(struct pcmrec *p)
{
    if (p->busy)
        nk2(NK_SOUND, p->in, NKS_STOP); /* der Thread holt noch den Rest */
    job_wait(&p->j);
}

/* --- WAV ----------------------------------------------------------------------- */

int file_at(int32_t h, uint32_t at, void *p, uint32_t n)
{
    return nk5(NK_READ, NK_U(h), NK_U(p), n, at, 0) == (int32_t)n;
}
int wav_parse(struct wav *w)
{
    uint32_t h[4], at = 12;
    struct { uint16_t tag, ch; uint32_t rate, bytes; uint16_t align, bits; } f = { 0 };
    if (!file_at(w->file, 0, h, 12) || h[0] != 0x46464952 || h[2] != 0x45564157)
        return 0;
    while (file_at(w->file, at, h, 8)) {
        if (h[0] == 0x20746D66 && h[1] >= sizeof f && !file_at(w->file, at + 8, &f, sizeof f))
            return 0;
        if (h[0] == 0x61746164) {
            w->f = (struct nk_sndfmt){ f.rate, (uint8_t)f.ch, (uint8_t)f.bits, 0 };
            w->from = at + 8;
            w->len = h[1];
            w->at = 0;
            return f.tag == 1 && w->len && (f.ch == 1 || f.ch == 2) &&
                   (f.bits == 8 || f.bits == 16);
        }
        if (h[1] > 0x7FFFFFFF - at - 9)
            return 0;
        at += 8 + h[1] + (h[1] & 1);
    }
    return 0;
}
uint32_t wav_fill(void *who, uint8_t *b, uint32_t n)
{
    struct wav *w = who;
    uint32_t k;
    int32_t r;
    while (w->dec) {                    /* zu Ende ist, wenn nichts mehr kommt */
        k = w->len == ~0U || n < w->len - w->at ? n : w->len - w->at;
        r = k && w->file >= 0 ? nk5(NK_READ, NK_U(w->file), NK_U(b), k, NK_POS, NK_POS) : 0;
        if (r > 0) {
            w->at += (uint32_t)r;
            return (uint32_t)r;
        }
        if (!w->loop || !w->at || !dec_seek(w, 0))
            return 0;
        w->len = ~0U;
    }
    for (;;) {
        k = n < w->len - w->at ? n : w->len - w->at;
        r = k ? nk5(NK_READ, NK_U(w->file), NK_U(b), k, w->from + w->at, 0) : 0;
        if (r > 0) {
            w->at += (uint32_t)r;
            return (uint32_t)r;
        }
        if (!w->loop || !w->at)
            return 0;
        w->at = 0;
    }
}
