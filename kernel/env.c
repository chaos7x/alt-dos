/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Umgebung der Programme (KTEXT4, 27.12.2026 aus kernel.c:
 * das erste Codesegment war voll). Aufbau siehe kernel.c "Umgebung".
 */
#include "../include/fapi_abi.h"
#include "k2.h"
#include "ifs.h"
#include "task.h"

/* Laenge des belegten Teils (ohne die abschliessende Null) */
static unsigned env_used(int t)
{
    char __far *e = ENVP(t);
    unsigned n = 0;
    while (e[n] && n < FAPI_ENVSIZE - 1)
        while (e[n++] && n < FAPI_ENVSIZE - 1)
            ;
    return n;
}

/* Eintrag zu name (Laenge nl, Grossbuchstaben) suchen -> Offset im Block */
int __far env_find(int t, const char *name, unsigned nl)
{
    char __far *e = ENVP(t);
    unsigned i = 0, k;
    while (e[i]) {
        for (k = 0; k < nl && e[i + k] == name[k]; k++)
            ;
        if (k == nl && e[i + k] == '=')
            return (int)i;
        while (e[i++])
            ;
    }
    return -1;
}

/* "NAME=WERT" setzen; leerer Wert loescht. 0 = ok, -1 Format, -2 voll */
int __far env_set(int t, const char *entry)
{
    static char name[64];
    char __far *e = ENVP(t);
    unsigned nl, used, len, i;
    int at;

    for (nl = 0; entry[nl] && entry[nl] != '=' && nl < sizeof(name) - 1; nl++)
        name[nl] = entry[nl] >= 'a' && entry[nl] <= 'z' ? (char)(entry[nl] - 32) : entry[nl];
    while (nl > 0 && name[nl - 1] == ' ')
        nl--;
    if (nl == 0 || entry[nl] != '=' && entry[nl] != ' ')
        return -1;
    while (*entry && *entry != '=')
        entry++;
    if (!*entry)
        return -1;
    entry++;
    at = env_find(t, name, nl);
    used = env_used(t);
    if (at >= 0) {                      /* alten Eintrag entfernen       */
        for (len = 0; e[at + len]; len++)
            ;
        len++;
        for (i = (unsigned)at; i + len <= used; i++)
            e[i] = e[i + len];
        used -= len;
        e[used] = 0;
    }
    for (len = 0; entry[len]; len++)
        ;
    if (len == 0)
        return 0;                       /* nur loeschen                  */
    if (used + nl + 1 + len + 2 > FAPI_ENVSIZE)
        return -2;
    for (i = 0; i < nl; i++)
        e[used++] = name[i];
    e[used++] = '=';
    for (i = 0; i < len; i++)
        e[used++] = entry[i];
    e[used++] = 0;
    e[used] = 0;
    return 0;
}
int __far kf_env_set(const char *e) { return env_set(-1, e); }   /* cfgboot.c */
