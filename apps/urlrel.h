/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Ziel einer Weiterleitung (WGET, CURL): "Location" darf seit RFC 7231
 * auch nur der Teil sein, der sich aendert ("neu/datei", "?x=1", "../a").
 */
#ifndef URLREL_H
#define URLREL_H

/* 0: path (Platz max) zeigt jetzt auf das Ziel am selben Rechner,
   1: l ist eine ganze Adresse, 2: l ist "//rechner/pfad" */
static int url_rel(char *path, unsigned max, const char *l)
{
    const char *p;
    unsigned n = 0;
    if (l[0] == '/' && l[1] == '/')
        return 2;
    for (p = l; *p && *p != '/' && *p != '?' && *p != '#'; p++)
        if (*p == ':')
            return 1;
    if (l[0] != '/') {
        while (path[n] && (path[n] != '?' || l[0] == '#'))
            n++;
        if (l[0] && l[0] != '?' && l[0] != '#')
            while (n && path[n - 1] != '/')
                n--;
        while (l[0] == '.' && (l[1] == '/' || (l[1] == '.' && l[2] == '/')))
            if (l[1] == '/')
                l += 2;
            else {
                l += 3;
                if (n > 1)
                    for (n--; path[n - 1] != '/'; n--)
                        ;
            }
    }
    while (*l && *l != '#' && n < max - 1)
        path[n++] = *l++;
    path[n] = 0;
    return 0;
}

#endif
