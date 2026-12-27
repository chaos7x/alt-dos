/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Textart am Anfang einer Datei erraten (FILE, ICONV): wird per #include
 * eingebunden. Nicht ASCII heisst: gueltiges UTF-8, sonst entscheiden die
 * Umlaute und die Haeufigkeit der Rahmenzeichen zwischen ANSI (Windows)
 * und OEM (DOS-Codepage).
 */
#ifndef TXTKIND_H
#define TXTKIND_H

#define TK_EMPTY  0
#define TK_BIN    1
#define TK_ASCII  2
#define TK_UTF8   3
#define TK_UTF16L 4
#define TK_UTF16B 5
#define TK_ANSI   6
#define TK_OEM    7

static int in_set(unsigned char c, const unsigned char *s)
{
    while (*s)
        if (*s++ == c)
            return 1;
    return 0;
}

/* whole: b enthaelt die ganze Datei (sonst darf am Ende ein UTF-8-Zeichen
   abgeschnitten sein) */
static int txt_kind(const unsigned char *b, unsigned n, int whole)
{
    static const unsigned char oem[] = { 0x84, 0x94, 0x81, 0x8E, 0x99, 0x9A, 0xE1, 0x82, 0x8A, 0 };
    static const unsigned char ansi[] = { 0xE4, 0xF6, 0xFC, 0xC4, 0xD6, 0xDC, 0xDF, 0xE9, 0xE8,
                                          0x96, 0x93, 0x92, 0xAB, 0xBB, 0 };
    unsigned i, k, high = 0, utf = 1, no = 0, na = 0, ctl = 0;
    if (!n)
        return TK_EMPTY;
    if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE)
        return TK_UTF16L;
    if (n >= 2 && b[0] == 0xFE && b[1] == 0xFF)
        return TK_UTF16B;
    for (i = 0; i < n; i++) {
        if (!b[i])
            return TK_BIN;
        if (b[i] < 32 && !(b[i] >= 7 && b[i] <= 13) && b[i] != 27 && b[i] != 26)
            ctl++;
        if (b[i] < 0x80)
            continue;
        high = 1;
        if (in_set(b[i], oem) || (b[i] >= 0xB0 && b[i] <= 0xDF && i && b[i - 1] == b[i]))
            no++;
        if (in_set(b[i], ansi))
            na++;
    }
    if (ctl > n / 50)
        return TK_BIN;
    if (!high)
        return TK_ASCII;
    for (i = 0; i < n && utf; ) {
        if (b[i] < 0x80) {
            i++;
            continue;
        }
        k = b[i] >= 0xC2 && b[i] < 0xE0 ? 1 : b[i] >= 0xE0 && b[i] < 0xF0 ? 2 :
            b[i] >= 0xF0 && b[i] < 0xF5 ? 3 : 0;
        if (!k)
            utf = 0;
        for (i++; k && utf; k--, i++) {
            if (i >= n) {
                if (whole)
                    utf = 0;
                break;
            }
            if ((b[i] & 0xC0) != 0x80)
                utf = 0;
        }
    }
    return utf ? TK_UTF8 : na > no ? TK_ANSI : TK_OEM;
}

#endif
