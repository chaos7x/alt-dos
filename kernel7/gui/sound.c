/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: Klaenge (GuiPlaySound, GuiMessageBeep)
 *
 * Wie sndPlaySound von Windows 3.1: der Name steht in WIN.INI [sounds] oder ist eine
 * Datei. Nebenher spielt ein eigener Thread; er haelt sich an die native API und kennt
 * weder Fenster noch die Sperre der Bibliothek. Endet das Programm, ist auch der Klang zu
 * Ende. */
#include "media.h"
#include "sounds.h"

/* PROGMAN nimmt nur diese Datei, ohne die Fenster der Bibliothek */
extern __typeof__(GuiLeave) GuiLeave __attribute__((weak));
extern __typeof__(GuiEnter) GuiEnter __attribute__((weak));

static struct pcm s = { .out = -1 };
static struct wav w = { .file = -1 };

/* am Ende gleich zu, die Datei soll nicht bis zum naechsten Klang gesperrt sein */
static uint32_t fill(void *who, uint8_t *b, uint32_t n)
{
    n = wav_fill(who, b, n);
    if (!n) {
        if (w.file >= 0)
            nk1(NK_CLOSE, w.file);
        w.file = -1;
    }
    return n;
}
static void halt(void)
{
    pcm_stop(&s);
    if (w.file >= 0)
        nk1(NK_CLOSE, w.file);
    w.file = -1;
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
    int k;
    unsigned h = *path ? DosOpen(path) : FAPI_ERROR;
    if (FAPI_FAILED(h))
        return 0;
    w.file = (int32_t)h;
    w.loop = (fl & SND_LOOP) && (fl & SND_ASYNC);
    k = wav_open(&w, path);
    if (k && w.dec)
        w.len = ~0U;                    /* bis zum Ende, nicht bis zur Schaetzung */
    if (k && !pcm_open(&s, &w.f) && pcm_start(&s, fill, &w))
        return 1;
    halt();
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
    if (!(fl & SND_ASYNC)) {
        if (GuiLeave)
            GuiLeave();
        job_wait(&s.j);
        if (GuiEnter)
            GuiEnter();
    }
    return 1;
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
