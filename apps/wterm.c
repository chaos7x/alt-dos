/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Verbindung zum Fenster von TERMINAL.EXE, siehe wterm.h */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "wterm.h"

unsigned wt_h, wt_rows = 24;
static unsigned char gb[64];            /* fuer wt_getc                   */
static unsigned gn, go;
static unsigned char gone;              /* Fenster zu                     */

int wt_open(const char *name, unsigned rows)
{
    static struct fapi_npstate s;
    unsigned h = DosOpen(name);
    if (FAPI_FAILED(h))
        return -1;
    s.mask = NPX_MODE;
    s.mode = NPM_NOWAIT;
    if (DosQNmPipeState(h, &s)) {
        DosClose(h);
        return -1;
    }
    wt_h = h;
    if (rows >= 10 && rows <= 50)
        wt_rows = rows;
    return 0;
}

void wt_data(const void *d, unsigned n)
{
    const char *p = d;
    unsigned r;
    while (n && !gone) {
        r = DosWrite(wt_h, p, n);
        if (FAPI_FAILED(r)) {
            gone = 1;
            return;
        }
        p += r;
        n -= r;
        if (n)                          /* voll: das Fenster zeichnet     */
            DosSleep(10);
    }
}

void wt_text(const char *s, unsigned n)
{
    wt_data("\033[?437h", 7);
    wt_data(s, n);
    wt_data("\033[?437l", 7);
}

int wt_read(void *b, unsigned max)
{
    unsigned r, k;
    if (go < gn) {                      /* Rest von wt_getc zuerst        */
        for (k = 0; k < max && go < gn; k++)
            ((unsigned char *)b)[k] = gb[go++];
        return (int)k;
    }
    if (gone)
        return -1;
    r = DosRead(wt_h, b, max);
    if (r == FAPI_ERR_AGAIN)
        return 0;
    if (!r || FAPI_FAILED(r)) {
        gone = 1;
        return -1;
    }
    return (int)r;
}

unsigned wt_getc(void)
{
    int r;
    unsigned c, esc = 0;
    for (;;) {
        if (go >= gn) {
            r = wt_read(gb, sizeof(gb));
            if (r < 0)
                return 3;
            if (!r) {
                if (esc == 1)           /* Esc allein                     */
                    return 27;
                DosSleep(20);
                continue;
            }
            gn = (unsigned)r;
            go = 0;
        }
        c = gb[go++];
        if (esc == 1 && (c == '[' || c == 'O'))
            esc = 2;
        else if (esc == 2) {
            if (c >= 0x40)              /* Ende der Folge                 */
                esc = 0;
        } else if (c == 27)
            esc = 1;
        else
            return c;
    }
}
