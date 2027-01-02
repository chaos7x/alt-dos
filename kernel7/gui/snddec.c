/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: Ton, den nur ein Dekoder lesen kann
 *
 * Dekodiert wird in einem eigenen Programm (include/snddec.h), gelesen aus einer
 * Leitung. So bleiben Programme mit Klaengen klein, der Dekoder kostet nur Speicher,
 * solange er rechnet, und eine kaputte Datei reisst niemanden mit. */
#include "media.h"
#include "../fapi/lib.h"
#include "../include/snddec.h"

/* w->path nennt die Datei (ganzer Pfad in UTF-8); auch aus dem Thread, der spielt */
static int dec_start(struct wav *w, uint32_t ms)
{
    char args[FAPI_PATHLEN * 2 + 12], num[10];
    struct snd_head hd;
    struct nk_start s;
    int32_t p[2], h, r;
    uint32_t i = 0, n = 0, bps;
    do
        num[i++] = (char)('0' + ms % 10);
    while ((ms /= 10) != 0);
    while (i)
        args[n++] = num[--i];
    args[n++] = ' ';
    i = lib_len(w->path);
    if (!i || n + i >= sizeof args || nk1(NK_PIPE, p))
        return 0;
    memcpy(args + n, w->path, i);
    memset(&s, 0, sizeof s);
    s.name = w->prog;
    s.name_len = lib_len(w->prog);
    s.args = args;
    s.args_len = n + i;
    s.std[0] = s.std[2] = -1;
    s.std[1] = p[1];
    s.filter = NK_ALLCALLS;
    s.env = w->env;
    s.env_len = w->nenv;
    s.flags = NKB_TIED | NKB_NOCONSOLE;
    h = nk1(NK_PROC_START, &s);
    nk1(NK_CLOSE, p[1]);
    if (h >= 0)
        nk1(NK_CLOSE, h);
    for (i = 0; h >= 0 && i < sizeof hd; i += (uint32_t)r) {
        r = nk5(NK_READ, NK_U(p[0]), NK_U((char *)&hd + i), sizeof hd - i, NK_POS, NK_POS);
        if (r <= 0)
            break;
    }
    if (i < sizeof hd || hd.magic != SND_MAGIC || !hd.rate || hd.channels - 1 > 1) {
        nk1(NK_CLOSE, p[0]);
        return 0;
    }
    w->f = (struct nk_sndfmt){ hd.rate, (uint8_t)hd.channels, 16, 0 };
    bps = hd.rate * hd.channels * 2;
    n = hd.total ? hd.total : 3600000;
    w->len = n / 1000 >= 0x7FFFFFFF / bps ? 0x7FFFFF00
             : n / 1000 * bps + n % 1000 * hd.rate / 1000 * hd.channels * 2;
    w->file = p[0];
    return 1;
}
int dec_open(struct wav *w, const char *path, uint32_t ms)
{
    static char env[NK_ENVMAX];
    unsigned n;
    const char *p = lib_path(path, 0, &n);
    if (!p || n >= sizeof w->path)
        return 0;
    memcpy(w->path, p, n + 1);
    n = GuiGetWindowsDirectory(w->prog, sizeof w->prog - 20);
    memcpy(w->prog + n - (n && w->prog[n - 1] == '\\'), "\\SYSTEM\\SNDDEC.EXE", 19);
    w->env = env;
    w->nenv = lib_env_pack(env);
    w->dec = 1;
    w->at = 0;
    if (dec_start(w, ms))
        return 1;
    w->dec = 0;
    return 0;
}
void dec_rest(struct wav *w)
{
    if (w->dec && w->file >= 0) {
        nk1(NK_CLOSE, w->file);
        w->file = -1;
    }
}
/* an eine andere Stelle; 0 = geht nicht mehr */
int dec_seek(struct wav *w, uint32_t ms)
{
    dec_rest(w);
    w->at = 0;
    return dec_start(w, ms);
}
/* path ist offen in w->file: PCM liest das Programm selbst, sonst die Leitung */
int wav_open(struct wav *w, const char *path)
{
    w->dec = 0;
    if (wav_parse(w))
        return 1;
    nk1(NK_CLOSE, w->file);
    w->file = -1;
    return dec_open(w, path, 0);
}
