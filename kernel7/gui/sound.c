/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: Klaenge (GuiPlaySound, GuiMessageBeep)
 *
 * Wie sndPlaySound von Windows 3.1: der Name steht in WIN.INI [sounds] oder ist eine
 * Datei. Nebenher spielt ein eigener Thread; er haelt sich an die native API und kennt
 * weder Fenster noch die Sperre der Bibliothek. Endet das Programm, ist auch der Klang zu
 * Ende. */
#include "gi.h"
#include "../prog/nk.h"
#include "sounds.h"

/* PROGMAN nimmt nur diese Datei, ohne die Fenster der Bibliothek */
extern __typeof__(GuiLeave) GuiLeave __attribute__((weak));
extern __typeof__(GuiEnter) GuiEnter __attribute__((weak));

#define BUF     8192u
#define STACK   4096u

struct snd {
    int32_t file, out;                  /* -1 = nichts */
    uint32_t from, len;                 /* Werte in der Datei */
    uint8_t loop;
    volatile uint8_t stop, busy;
};
static struct snd s = { .file = -1, .out = -1 };
static uint8_t *room;                   /* Puffer, dahinter der Stapel */
static int32_t quit = -1;               /* Ereignis: der Thread ist fertig */

static int rd(int32_t h, uint32_t at, void *p, uint32_t n)
{
    return nk5(NK_READ, NK_U(h), NK_U(p), n, at, 0) == (int32_t)n;
}

/* fmt und data suchen */
static int parse(struct nk_sndfmt *f)
{
    uint32_t h[4], at = 12;
    struct { uint16_t tag, ch; uint32_t rate, bytes; uint16_t align, bits; } w = { 0 };
    if (!rd(s.file, 0, h, 12) || h[0] != 0x46464952 || h[2] != 0x45564157)
        return 0;
    while (rd(s.file, at, h, 8)) {
        if (h[0] == 0x20746D66 && h[1] >= sizeof w && !rd(s.file, at + 8, &w, sizeof w))
            return 0;
        if (h[0] == 0x61746164) {
            memset(f, 0, sizeof *f);
            f->rate = w.rate;
            f->channels = (uint8_t)w.ch;
            f->bits = (uint8_t)w.bits;
            s.from = at + 8;
            s.len = h[1];
            return w.tag == 1 && s.len;
        }
        if (h[1] > 0x7FFFFFFF - at - 9)
            return 0;
        at += 8 + h[1] + (h[1] & 1);
    }
    return 0;
}

static void play(void)
{
    uint32_t o = 0, n;
    int32_t r;
    while (!s.stop) {
        n = s.len - o < BUF ? s.len - o : BUF;
        r = n ? nk5(NK_READ, NK_U(s.file), NK_U(room), n, s.from + o, 0) : 0;
        if (r <= 0) {
            if (!s.loop || !o)
                break;
            o = 0;
            continue;
        }
        o += (uint32_t)r;
        if (nk_write(s.out, room, (uint32_t)r) < 0)
            break;
    }
    if (!s.stop)
        nk2(NK_SOUND, s.out, NKS_DRAIN);
    nk1(NK_CLOSE, s.out);
    nk1(NK_CLOSE, s.file);
    s.out = s.file = -1;
    s.busy = 0;
}

static void __attribute__((noreturn)) thread(void *arg)
{
    (void)arg;
    play();
    /* der Stapel wird erst nach quit wieder benutzt: ab hier ohne ihn */
    __asm__ volatile("int $0xC0\n1: mov %1, %%eax\n int $0xC0\n jmp 1b"
                     : : "a"(NK_SIGNAL), "i"(NK_THREAD_EXIT), "b"(quit), "c"(1), "d"(0),
                         "S"(0), "D"(0));
    __builtin_unreachable();
}

static void halt(void)
{
    s.stop = 1;
    if (s.out >= 0)                     /* weckt ihn aus NK_WRITE und NKS_DRAIN */
        nk2(NK_SOUND, s.out, NKS_STOP);
    if (quit >= 0)
        nk_wait1(quit, NK_FOREVER);     /* bleibt gesetzt */
    s.stop = 0;
}

/* Datei zum Namen; "" = keine */
static void find(const char *name, char *p, int n)
{
    const char *def = name;
    int i;
    unsigned h;
    for (i = 0; i < NSNDDEF; i++)
        if (!s_icmp(name, snd_def[i].key))
            def = snd_def[i].file;
    GuiGetProfile("WIN.INI", "sounds", name, def, p, n);
    for (i = 0; p[i] && p[i] != ','; i++)
        ;
    p[i] = 0;
    if (!s_icmp(p, "none"))
        *p = 0;
    if (!*p)
        return;
    for (i = 0; p[i] && p[i] != '\\' && p[i] != ':'; i++)
        ;
    if (!p[i]) {                        /* nur ein Name: erst \DOS */
        char q[FAPI_PATHLEN];
        i = GuiGetWindowsDirectory(q, sizeof q - 1);
        q[i++] = '\\';
        s_cpy(q + i, p, (int)sizeof q - i);
        h = DosOpen(q);
        if (!FAPI_FAILED(h)) {
            DosClose(h);
            s_cpy(p, q, n);
        }
    }
}

static int begin(const char *path, WORD fl)
{
    struct nk_sndfmt f;
    unsigned h = *path ? DosOpen(path) : FAPI_ERROR;
    if (FAPI_FAILED(h))
        return 0;
    s.file = (int32_t)h;
    if (parse(&f)) {
        s.out = nk2(NK_CREATE, NKO_SOUND, NKSO_PCM);
        if (s.out >= 0 && !nk3(NK_SOUND, s.out, NKS_FORMAT, &f)) {
            s.loop = (fl & SND_LOOP) && (fl & SND_ASYNC);
            return 1;
        }
        if (s.out >= 0)
            nk1(NK_CLOSE, s.out);
        s.out = -1;
    }
    nk1(NK_CLOSE, s.file);
    s.file = -1;
    return 0;
}

BOOL GuiPlaySound(const char *name, WORD fl)
{
    char p[FAPI_PATHLEN];
    int32_t t;
    if (s.busy && name && (fl & SND_NOSTOP))
        return 0;
    halt();
    if (!name)
        return 1;
    /* ohne Karte gar nicht erst nach der Datei suchen */
    t = nk2(NK_CREATE, NKO_SOUND, NKSO_PCM);
    if (t < 0)
        return 0;
    nk1(NK_CLOSE, t);
    find(name, p, sizeof p);
    if (!begin(p, fl)) {
        if (fl & SND_NODEFAULT)
            return 0;
        find("SystemDefault", p, sizeof p);
        if (!begin(p, fl))
            return 0;
    }
    if (!room) {
        room = GuiAlloc(BUF + STACK);
        quit = nk2(NK_CREATE, NKO_EVENT, 0);
    }
    s.busy = 1;
    if (room && quit >= 0) {
        nk1(NK_RESET, quit);
        t = nk4(NK_THREAD_START, thread, room + BUF + STACK - 16, 0, 9);
        if (t >= 0) {
            nk1(NK_CLOSE, t);
            if (!(fl & SND_ASYNC)) {
                if (GuiLeave)
                    GuiLeave();
                nk_wait1(quit, NK_FOREVER);
                if (GuiEnter)
                    GuiEnter();
            }
            return 1;
        }
    }
    if (quit >= 0)
        nk1(NK_SIGNAL, quit);           /* halt() wartet darauf */
    nk1(NK_CLOSE, s.out);
    nk1(NK_CLOSE, s.file);
    s.out = s.file = -1;
    s.busy = 0;
    return 0;
}

/* Klang aus WIN.INI, ohne Karte ein kurzer Piepser. "Systemklaenge aktivieren" aus
 * (WIN.INI [windows] Beep=no): ganz still, wie Windows 3.1 */
void GuiMessageBeep(WORD type)
{
    char b[4];
    GuiGetProfile("WIN.INI", "windows", "Beep", "yes", b, sizeof b);
    if ((*b | 0x20) == 'n' || *b == '0')
        return;
    if (!GuiPlaySound(type == 0x10 ? "SystemHand" : type == 0x20 ? "SystemQuestion" :
                      type == 0x30 ? "SystemExclamation" : type == 0x40 ? "SystemAsterisk" :
                      "SystemDefault", SND_ASYNC | SND_NODEFAULT))
        DosBeep(880, 80);
}
