/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: GuiHelpReq, die Seite von WINHELP
 *
 * Ein Thread nimmt die Auftraege aus der Pipe (helpreq.c) und meldet dem Hauptfenster
 * WM_HLPREQ. */
#include "gi.h"

#define WM_HLPREQ   (WM_USER + 0x0700)
#define REQ         296
#define NREQ        4

static uint8_t req[NREQ][REQ];
static unsigned at, count;
static uint8_t running;

static void serve(void *p)
{
    unsigned h = (unsigned)(uintptr_t)p, n, r;
    static uint8_t b[REQ];
    struct wnd *w;
    for (;;) {
        GuiLeave();
        for (n = 0; !(r = DosConnectNmPipe(h)) && n < REQ; n += r) {
            r = DosRead(h, b + n, REQ - n);
            if (!r || FAPI_FAILED(r))
                break;
        }
        DosDisConnectNmPipe(h);
        if (FAPI_FAILED(r) && !n)
            DosSleep(100);
        GuiEnter();
        if (n < REQ)
            continue;
        if (count == NREQ) {            /* den aeltesten verwerfen */
            at = (at + 1) % NREQ;
            count--;
        }
        memcpy(req[(at + count++) % NREQ], b, REQ);
        for (w = desk->child; w && s_icmp(w->cls->name, "MS_WINHELP"); w = w->next)
            ;
        if (w)
            GuiPostMessage(w->h, WM_HLPREQ, 0, 0);
    }
}

/* der erste Aufruf legt die Pipe an; hat sie schon ein anderes WINHELP, bleibt es
 * beim Auftrag der Befehlszeile */
BOOL GuiHelpReq(void *buf, WORD n)
{
    if (!running) {
        unsigned h = DosMakeNmPipe("\\PIPE\\ATHELP", 0);
        running = 1;
        if (!FAPI_FAILED(h))
            GuiThread(serve, (void *)(uintptr_t)h, 0);
    }
    if (!count)
        return 0;
    memcpy(buf, req[at], n < REQ ? n : REQ);
    at = (at + 1) % NREQ;
    count--;
    return 1;
}
