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

/* Geraetenamen wie bei MS-DOS (in jedem Verzeichnis, Endung egal):
   PRN/LPT1 -> 1, LPT2 -> 2, LPT3 -> 3, NUL -> 9, COM1-9 -> 11-14 bzw.
   20-24, CON -> 15, sonst 0 */
int __far dev_name(const char *canon)
{
    const char *b = canon, *p;
    for (p = canon; *p; p++)
        if (*p == '\\')
            b = p + 1;
    if (b[0] == 'P' && b[1] == 'R' && b[2] == 'N' && (!b[3] || b[3] == '.'))
        return 1;
    if (b[0] == 'N' && b[1] == 'U' && b[2] == 'L' && (!b[3] || b[3] == '.'))
        return 9;
    if (b[0] == 'L' && b[1] == 'P' && b[2] == 'T' && b[3] >= '1' && b[3] <= '3' &&
        (!b[4] || b[4] == '.'))
        return b[3] - '0';
    if (b[0] == 'A' && b[1] == 'U' && b[2] == 'X' && (!b[3] || b[3] == '.'))
        return 11;                          /* AUX = COM1                */
    if (b[0] == 'C' && b[1] == 'O' && b[2] == 'M' && b[3] >= '1' && b[3] <= '9' &&
        (!b[4] || b[4] == '.'))             /* COM5-9: Treiber (comreg.c) */
        return b[3] - '0' + (b[3] <= '4' ? 10 : 15);
    if (b[0] == 'C' && b[1] == 'O' && b[2] == 'N' && (!b[3] || b[3] == '.'))
        return 15;                          /* CON (COPY CON, TYPE CON)  */
    return 0;
}

/* Geraetename wie MS-DOS/Windows (auch mit Endung): CON PRN AUX NUL,
   COM1-9, LPT1-9 - als Datei- oder Verzeichnisname verboten */
int __far res_name(const char *canon)
{
    const char *b = canon, *p;
    unsigned n;
    for (p = canon; *p; p++)
        if (*p == '\\')
            b = p + 1;
    for (n = 0; b[n] && b[n] != '.'; n++)
        ;
    if (n == 3)
        return (b[0] == 'C' && b[1] == 'O' && b[2] == 'N') ||
               (b[0] == 'P' && b[1] == 'R' && b[2] == 'N') ||
               (b[0] == 'A' && b[1] == 'U' && b[2] == 'X') ||
               (b[0] == 'N' && b[1] == 'U' && b[2] == 'L');
    return n == 4 && b[3] >= '1' && b[3] <= '9' &&
           ((b[0] == 'C' && b[1] == 'O' && b[2] == 'M') ||
            (b[0] == 'L' && b[1] == 'P' && b[2] == 'T'));
}
