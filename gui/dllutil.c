/* SPDX-License-Identifier: GPL-2.0-or-later */
/* dllutil.c - die Hilfen aus util.c, die codreg.c braucht, fuer DLLs
   (MSACM.DLL, WAVEDEC.DLL): util.c selbst setzt SS = DS voraus */
char up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
void scopy(char *d, const char *s, unsigned n)
{
    while (n > 1 && *s)
        *d++ = *s++, n--;
    if (n)
        *d = 0;
}
void scat(char *d, const char *s, unsigned n)
{
    while (n && *d)
        d++, n--;
    scopy(d, s, n);
}
int same(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}
