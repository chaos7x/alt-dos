/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI32: Tastatur, Bildschirm, Strg+C
 *
 * Spricht die Konsole des Kernels an, bis es den Konsolendienst gibt. */
#include "lib.h"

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
unsigned VioCls(void) { return VioWrtTTY("\f", 1); }
unsigned VioGetRows(void)
{
    struct nk_sysinfo i;
    nk1(NK_SYSINFO, &i);
    return i.con_rows;
}
void puts(const char *s) { DosWrite(STDOUT, s, lib_len(s)); }
