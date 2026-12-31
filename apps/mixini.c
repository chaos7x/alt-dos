/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mixini.c - Lautstaerken in X:\DOS\SYSTEM\MIXER.INI merken, X = Laufwerk
 * von COMSPEC (Startlaufwerk). Gestellt werden sie vom Kernel, siehe
 * include/mixini.h. Ohne util.c, damit CONTROL es mitbenutzen kann.
 */
#define FAPI_NO_IMPL
#define MIXINI_PARSE
#include "fapi.h"
#include "mixini.h"

static unsigned put(char *b, unsigned n, const char *s)
{
    while (*s)
        b[n++] = *s++;
    return n;
}

int mix_save(const unsigned char *v)
{
    static const char *const nm[MIX_N] = { "MASTER=", "WAVE=", "FM=", "CD=", "LINE=", "MIC=" };
    static char path[] = "C:\\DOS\\SYSTEM\\MIXER.INI";
    unsigned char m[MIX_N];
    char b[MIX_MAX];
    unsigned h, n, c, bad;

    if (!FAPI_FAILED(DosGetEnv("COMSPEC", b, sizeof(b))) && b[1] == ':')
        path[0] = b[0];
    for (c = 0; c < MIX_N; c++)
        m[c] = MIX_NONE;
    h = DosOpen(path);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, b, sizeof(b));
        DosClose(h);
        if (!FAPI_FAILED(n))
            mix_parse(b, n, m);
    }
    for (n = c = 0; c < MIX_N; c++) {
        if (v[c] != MIX_NONE)
            m[c] = v[c] > 100 ? 100 : v[c];
        if (m[c] == MIX_NONE)
            continue;
        n = put(b, n, nm[c]);
        if (m[c] >= 100)
            b[n++] = '1';
        if (m[c] >= 10)
            b[n++] = (char)('0' + m[c] / 10 % 10);
        b[n++] = (char)('0' + m[c] % 10);
        n = put(b, n, "\r\n");
    }
    h = DosCreate(path);
    if (FAPI_FAILED(h))
        return -1;
    bad = DosWrite(h, b, n) != n;
    if (FAPI_FAILED(DosClose(h)))
        bad = 1;
    return bad ? -1 : 0;
}
