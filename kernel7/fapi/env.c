/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Umgebung und aktuelle Verzeichnisse
 *
 * Beides kommt im Umgebungsblock vom Elternteil und geht so an Kinder weiter
 * (include/nkapi.h). Innen in CP437, "NAME=WERT\\0" hintereinander. */
#include "lib.h"

char lib_cur[26][FAPI_CURDIRLEN];
unsigned lib_disk = 2;
static char env[FAPI_ENVSIZE];
static unsigned used;

void lib_env_init(const char *e, uint32_t len)
{
    const char *end = e + len;
    static char t[FAPI_ENVSIZE];
    while (e < end) {
        unsigned n = 0;
        while (e + n < end && e[n])
            n++;
        lib_cp437(t, sizeof t, e, n);
        if (*t != '=')
            DosSetEnv(t);
        else if (t[1] == ':' && t[2] == '=' && t[3] >= 'A' && t[3] <= 'Z')
            lib_disk = (unsigned)(t[3] - 'A');
        else if (t[1] >= 'A' && t[1] <= 'Z' && t[2] == ':' && t[3] == '=' &&
                 lib_len(t) > 7 && lib_len(t + 7) < FAPI_CURDIRLEN)
            memcpy(lib_cur[t[1] - 'A'], t + 7, lib_len(t + 7) + 1);
        e += n + 1;
    }
}

unsigned lib_env_pack(char *d)
{
    static char t[8 + FAPI_CURDIRLEN];
    unsigned i, n, k = 0;
    for (i = 0; i < used; i += lib_len(env + i) + 1) {
        n = lib_utf8(d + k, NK_ENVMAX - k, env + i);
        if (!n)
            return 0;
        k += n + 1;
    }
    for (i = 0; i <= 26; i++) {
        if (i == 26) {
            memcpy(t, "=:=", 4);
            t[3] = (char)('A' + lib_disk);
            t[4] = 0;
        } else if (*lib_cur[i]) {
            memcpy(t, "= := :\\", 7);
            t[1] = t[4] = (char)('A' + i);
            memcpy(t + 7, lib_cur[i], lib_len(lib_cur[i]) + 1);
        } else
            continue;
        n = lib_utf8(d + k, NK_ENVMAX - k, t);
        if (!n)
            return 0;
        k += n + 1;
    }
    return k;
}

static int find(const char *name, unsigned n)   /* Lage oder -1 */
{
    unsigned i, k;
    for (i = 0; i < used; i += lib_len(env + i) + 1) {
        for (k = 0; k < n && lib_up(env[i + k]) == lib_up(name[k]); k++)
            ;
        if (k == n && env[i + k] == '=')
            return (int)i;
    }
    return -1;
}

static unsigned copy(char *buf, unsigned max, const char *s)
{
    unsigned n = lib_len(s);
    memcpy(buf, s, n < max ? n + 1 : max);
    return n;
}

unsigned DosGetEnv(const char *name, char *buf, unsigned max)
{
    unsigned n = lib_len(name);
    int i = find(name, n);
    return i < 0 ? FAPI_ERR_NOENV : copy(buf, max, env + i + n + 1);
}

unsigned DosEnvEntry(unsigned nr, char *buf, unsigned max)
{
    unsigned i;
    for (i = 0; i < used && nr; nr--)
        i += lib_len(env + i) + 1;
    return i < used ? copy(buf, max, env + i) : FAPI_ERR_NOMORE;
}

unsigned DosSetEnv(const char *e)
{
    unsigned n = 0, len = lib_len(e) + 1, alt = 0, k;
    int i;
    while (e[n] && e[n] != '=')
        n++;
    if (!n || n > 63 || !e[n])
        return FAPI_ERR_ARG;
    i = find(e, n);
    if (i >= 0)
        alt = lib_len(env + i) + 1;
    if (e[n + 1] && used - alt + len > sizeof env)
        return FAPI_ERR_FULL;
    if (i >= 0) {
        for (k = (unsigned)i; k + alt < used; k++)
            env[k] = env[k + alt];
        used -= alt;
    }
    if (e[n + 1]) {
        for (k = 0; k < len; k++)       /* Namen gross wie in der 6.x */
            env[used + k] = k < n ? lib_up(e[k]) : e[k];
        used += len;
    }
    return 0;
}
