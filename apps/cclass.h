/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Zeichenklassen [:digit:], [:alpha:] ... in den Ausdruecken von GREP und
 * SED (wie POSIX, nur ASCII). Per #include eingebunden, nicht gelinkt.
 */
#ifndef CCLASS_H
#define CCLASS_H

static const char *const cc_nam[] = {
    "alpha", "digit", "alnum", "upper", "lower", "space", "blank", "punct",
    "print", "graph", "cntrl", "xdigit", 0
};

/* p zeigt auf "[:name:]": -> Laenge, 0 = keine Klasse; *kp Nummer */
static int cc_find(const char *p, int *kp)
{
    int k, n;
    for (k = 0; cc_nam[k]; k++) {
        const char *s = cc_nam[k];
        for (n = 0; s[n] && s[n] == p[2 + n]; n++)
            ;
        if (!s[n] && p[2 + n] == ':' && p[3 + n] == ']') {
            *kp = k;
            return n + 4;
        }
    }
    return 0;
}

static int cc_is(int k, unsigned char c)
{
    int up_ = c >= 'A' && c <= 'Z', lo_ = c >= 'a' && c <= 'z', di = c >= '0' && c <= '9';
    switch (k) {
    case 0: return up_ || lo_;
    case 1: return di;
    case 2: return up_ || lo_ || di;
    case 3: return up_;
    case 4: return lo_;
    case 5: return c == ' ' || (c >= 9 && c <= 13);
    case 6: return c == ' ' || c == '\t';
    case 7: return c > ' ' && c < 127 && !up_ && !lo_ && !di;
    case 8: return c >= ' ' && c < 127;
    case 9: return c > ' ' && c < 127;
    case 10: return c < ' ' || c == 127;
    }
    return di || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}
#endif
