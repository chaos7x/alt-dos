/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Tastatur, Bildschirm, Strg+C
 *
 * Duenne Anpassung an die Konsole der eigenen Sitzung (NK_CON_*). Losgeloeste
 * Programme (EXEC_DETACH) haben keine: FAPI_ERR_NOCON. */
#include "lib.h"

_Static_assert(NKM_SHIFT == KBDSHIFT_SHIFT && NKM_CTRL == KBDSHIFT_CTRL &&
               NKM_ALT == KBDSHIFT_ALT && NKM_ALTGR == KBDSHIFT_ALTGR &&
               NKM_NUM == KBDSHIFT_NUM && NKM_CAPS == KBDSHIFT_CAPS, "KbdShift");

static int32_t con = -1;
int32_t lib_brk = -1;
static sig_fn handler;
static uint16_t ahead;                  /* von KbdPeek geholt */

int32_t lib_con(void)
{
    if (con < 0)
        con = nk2(NK_CREATE, NKO_CONSOLE, 0);
    return con;
}

/* --- Strg+C ------------------------------------------------------------- */

int lib_brk_hold(void)
{
    if (lib_brk >= 0)
        return 1;
    lib_brk = nk2(NK_CREATE, NKO_BREAK, 0);
    return 0;
}
void lib_brk_drop(void)
{
    nk1(NK_CLOSE, lib_brk);
    lib_brk = -1;
}
void lib_brk_call(void)
{
    if (handler)
        handler(SIG_BREAK);
}
int lib_brk_poll(void)
{
    if (lib_brk < 0 || nk_wait1(lib_brk, 0))
        return 0;
    lib_brk_call();
    return 1;
}

unsigned DosSetSigHandler(sig_fn fn, unsigned mask)
{
    handler = mask & SIG_BREAK ? fn : 0;
    if (handler)
        lib_brk_hold();
    else if (lib_brk >= 0)
        lib_brk_drop();
    return 0;
}

/* --- Tastatur ----------------------------------------------------------- */

static uint16_t get(void)
{
    uint16_t k = 0;
    if (nk5(NK_READ, lib_con(), NK_U(&k), 2, NK_POS, NK_POS) != 2)
        return 0;
    return k & 0x100 ? (uint16_t)(k << 8) : k;  /* Sondertaste: Scancode */
}

unsigned KbdCharIn(void)
{
    int32_t w[2];
    uint16_t k = ahead;
    if (k) {
        ahead = 0;
        return k;
    }
    w[0] = lib_con();
    if (w[0] < 0)
        return FAPI_ERR_NOCON;
    w[1] = lib_brk;
    if (lib_brk >= 0 &&
        nk4(NK_WAIT, w, 2, NKW_ANY, NK_FOREVER) == 1) {
        lib_brk_call();
        return 0;
    }
    return get();
}

unsigned KbdPeek(void)
{
    lib_brk_poll();
    if (!ahead && !nk_wait1(lib_con(), 0))
        ahead = get();
    return ahead;
}

/* --- Bildschirm --------------------------------------------------------- */

unsigned VioWrtTTY(const char *s, unsigned n)
{
    return lib_err(nk_write(lib_con(), s, n)) == n ? 0 : FAPI_ERROR;
}
unsigned VioWrtTTYAtt(const char *s, unsigned n, unsigned a)
{
    return lib_err(nk5(NK_WRITE, NK_U(lib_con()), NK_U(s), n, a, NK_COLOR)) == n ? 0 : FAPI_ERROR;
}
unsigned VioCls(void) { return VioWrtTTY("\f", 1); }
unsigned VioGetRows(void)
{
    struct nk_coninfo i;
    nk2(NK_CON_INFO, lib_con(), &i);
    return i.rows;
}

static unsigned draw(unsigned pos, const uint16_t *c, unsigned n)
{
    return lib_err(nk4(NK_CON_DRAW, lib_con(), c, n, pos));
}

/* Text ab Zeile r, Spalte c, hoechstens bis zum Zeilenende */
unsigned VioWrtStrAtt(unsigned r, unsigned c, const char *s, unsigned a)
{
    uint16_t z[80];
    unsigned n;
    if (c >= 80)
        return FAPI_ERR_ARG;
    for (n = 0; s[n] && c + n < 80; n++)
        z[n] = (uint16_t)((uint8_t)s[n] | a << 8);
    return draw(r * 80 + c, z, n);
}
unsigned VioWrtStr(unsigned r, unsigned c, const char *s)
{
    return VioWrtStrAtt(r, c, s, 0x07);
}

unsigned VioSetCurPos(unsigned r, unsigned c)
{
    struct nk_coninfo i;
    if (r == 0xFF && c == 0xFE) {       /* nur fragen */
        nk2(NK_CON_INFO, lib_con(), &i);
        return i.row << 8 | i.col | (i.flags & NKC_HIDDEN ? 0x8000 : 0);
    }
    i.row = r;                          /* FFh liegt ausserhalb: bleibt */
    i.col = c;
    i.flags = r == 0xFF ? NKC_HIDDEN : 0;
    return lib_err(nk3(NK_CON_SET, lib_con(), &i, NKC_SET_CURSOR));
}

unsigned lib_title(const char *t)       /* VioSetTitle */
{
    struct nk_coninfo i;
    unsigned n;
    for (n = 0; t && t[n] && n < NK_TITLE - 1; n++)
        i.title[n] = t[n];
    i.title[n] = 0;
    return lib_err(nk3(NK_CON_SET, lib_con(), &i, NKC_SET_TITLE));
}

unsigned VioSetMode(unsigned on)        /* 1 = alle Zeilen; -> Zeilen */
{
    struct nk_coninfo i;
    unsigned r;
    i.flags = on ? NKC_FULL : 0;
    r = lib_err(nk3(NK_CON_SET, lib_con(), &i, NKC_SET_FULL));
    return r ? r : VioGetRows();
}

/* Bild im Programm: beginnt leer (6.x: was die Sitzung gerade zeigt) */
static uint16_t lvb[50 * 80];
unsigned VioGetBuf(void)
{
    unsigned i;
    if (!lvb[0])
        for (i = 0; i < 50 * 80; i++)
            lvb[i] = 0x0720;
    return (unsigned)lvb;
}
unsigned VioShowBuf(unsigned a, unsigned b)
{
    if (a > b || b >= 50)
        return FAPI_ERR_ARG;
    return draw(a * 80, lvb + a * 80, (b - a + 1) * 80);
}

unsigned KbdShift(void)                 /* Bits wie KBDSHIFT_* */
{
    struct nk_coninfo i;
    nk2(NK_CON_INFO, lib_con(), &i);
    return i.mods;
}

unsigned KbdRate(unsigned v) { return (unsigned)nk1(NK_KEYRATE, v > 0x7F ? -1 : (int)v); }

void puts(const char *s) { DosWrite(STDOUT, s, lib_len(s)); }
