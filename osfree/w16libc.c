/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Kleine C-Laufzeit fuer die Win16-Zubehoerprogramme aus osFree
 * (osfree/README.md). build.sh baut Win16-Programme ohne die
 * Watcom-Bibliotheken (-zl, gui/demo/w16crt.asm, tools/w16imp.py); was
 * Kartei, Reversi, Minesweeper und Paintbrush aus der C-Bibliothek
 * brauchen, steht hier - eigener Code, nur so viel, wie sie benutzen.
 * Speicher ueber den lokalen Heap (LocalAlloc), Text ueber wvsprintf.
 * Kleines Modell (-ms): nahe Zeiger, Daten und Stapel in DGROUP.
 */
#include <windows.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdio.h>
#include "athelp16.h"

void *malloc(size_t n)
{
    return (void *)LocalAlloc(LMEM_FIXED, n ? n : 1);
}

void free(void *p)
{
    if (p)
        LocalFree((HLOCAL)p);
}

void *memcpy(void *d, const void *s, size_t n)
{
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
    return d;
}

void *memset(void *d, int c, size_t n)
{
    char *a = d;
    while (n--)
        *a++ = (char)c;
    return d;
}

int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = x, *b = y;
    for (; n; n--, a++, b++)
        if (*a != *b)
            return *a - *b;
    return 0;
}

void __far *_fmemcpy(void __far *d, const void __far *s, size_t n)
{
    char __far *a = d;
    const char __far *b = s;
    while (n--)
        *a++ = *b++;
    return d;
}

void __far *_fmemset(void __far *d, int c, size_t n)
{
    char __far *a = d;
    while (n--)
        *a++ = (char)c;
    return d;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return p - s;
}

char *strcpy(char *d, const char *s)
{
    char *a = d;
    while ((*a++ = *s++) != 0)
        ;
    return d;
}

char *strrchr(const char *s, int c)
{
    const char *r = 0;
    do {
        if (*s == (char)c)
            r = s;
    } while (*s++);
    return (char *)r;
}

char *strstr(const char *s, const char *t)
{
    size_t n = strlen(t);
    for (; *s; s++)
        if (memcmp(s, t, n) == 0)
            return (char *)s;
    return n ? 0 : (char *)s;
}

int toupper(int c)
{
    return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

int abs(int i)
{
    return i < 0 ? -i : i;
}

int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

/* Zufall wie die C-Bibliothek von Microsoft (LCG, 15 Bit) */
static unsigned long seed = 1;

void srand(unsigned s)
{
    seed = s;
}

int rand(void)
{
    seed = seed * 214013UL + 2531011UL;
    return (int)((seed >> 16) & 0x7FFF);
}

/* %d, %u, %x, %s, %c, %ld, %lx ... wie wvsprintf von USER (Zahlen
 * ohne l sind 16 Bit, wie in Win16 ueblich) */
int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = wvsprintf((LPSTR)buf, (LPCSTR)fmt, (const void FAR *)ap);
    va_end(ap);
    return n;
}

/* Nur was Reversi braucht: Zahlen mit %d/%u/%x, auch mit l davor,
 * Leerraum und feste Zeichen dazwischen; Ergebnis Anzahl der Felder */
int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    int cnt = 0;
    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt == '%') {
            int lng = 0, base = 10, neg = 0, any = 0;
            unsigned long v = 0;
            fmt++;
            if (*fmt == 'l') {
                lng = 1;
                fmt++;
            }
            if (*fmt == 'x' || *fmt == 'X')
                base = 16;
            else if (*fmt != 'd' && *fmt != 'u' && *fmt != 'i')
                break;
            fmt++;
            while (*s == ' ' || *s == '\t')
                s++;
            if (base == 10 && (*s == '-' || *s == '+'))
                neg = *s++ == '-';
            if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
                s += 2;
            for (;;) {
                int d;
                if (*s >= '0' && *s <= '9')
                    d = *s - '0';
                else if (base == 16 && toupper(*s) >= 'A' && toupper(*s) <= 'F')
                    d = toupper(*s) - 'A' + 10;
                else
                    break;
                v = v * base + d;
                any = 1;
                s++;
            }
            if (!any)
                break;
            if (neg)
                v = 0 - v;
            if (lng)
                *va_arg(ap, unsigned long *) = v;
            else
                *va_arg(ap, unsigned *) = (unsigned)v;
            cnt++;
        } else if (*fmt == ' ') {
            while (*s == ' ' || *s == '\t')
                s++;
            fmt++;
        } else {
            if (*s != *fmt)
                break;
            s++;
            fmt++;
        }
    }
    va_end(ap);
    return cnt;
}

/* Hilfe: eine Datei je Sprache, SET LANG=EN wie bei den Programmen des Systems */
void AtHelp(HWND h, WORD topic)
{
    LPSTR p = GetDOSEnvironment();
    BOOL en = FALSE;
    for (; *p; p += lstrlen(p) + 1)
        if (p[0] == 'L' && p[1] == 'A' && p[2] == 'N' && p[3] == 'G' && p[4] == '=')
            en = (p[5] | 32) == 'e' && (p[6] | 32) == 'n';
    WinHelp(h, en ? "ATDOSEN.HLP" : "ATDOSDE.HLP", HELP_CONTEXT, topic);
}
