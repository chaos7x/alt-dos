/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * guijrn.c - Eingaben aufzeichnen und abspielen (atgui.h, GuiJournal*)
 *
 * Eigener Teil der Kundenbibliothek, nur wer ihn braucht, bindet ihn ein.
 * Server: gui/journal.c.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "atgui.h"
#include "../include/guiproto.h"
#include "../build/guinat.h"
#include "atguiint.h"

static void get(void *d, WORD o, WORD n)
{
    BYTE *p = d;
    WORD i;
    for (i = 0; i < n; i++)
        p[i] = FP(o)[i];
}

BOOL GuiJournalRecord(HWND h) { CALL(GnJrnRec); gw(h); return RW(); }
WORD GuiJournalRead(GUIJOURNAL *ev, WORD n)
{
    WORD o, r;
    if (n > 128)
        n = 128;
    CALL(GnJrnRead); o = gbuf(n * sizeof(*ev)); gw(n);
    r = RW();
    get(ev, o, r * sizeof(*ev));
    return r;
}
WORD GuiJournalPlay(HWND h, const GUIJOURNAL *ev, WORD n)
{
    if (n > 128)
        n = 128;
    CALL(GnJrnPlay); gw(h);
    if (n)
        gfdat(ev, n * sizeof(*ev));
    else {
        gw(0); gw(0);
    }
    gw(n);
    return RW();
}
WORD GuiJournalWindow(HWND h, char *b, WORD n)
{
    WORD o, r;
    CALL(GnJrnWin); gw(h); o = gbuf(n); gw(n);
    r = RW();
    get(b, o, r);
    return r;
}
HWND GuiJournalFind(const char *b, WORD n)
{
    CALL(GnJrnFind); gfdat(b, n); gw(n);
    return RW();
}
