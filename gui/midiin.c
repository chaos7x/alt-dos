/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: MIDI-Eingang (midiIn*, 6.8, docs/MULTIMEDIA.md
 * "MIDI-Eingang"). Ein Geraet: der Anschluss der Karte (AUDCAP_MIDIIN,
 * MPU-401 oder GUS), ein Programm zur Zeit.
 *
 * Der Tonthread holt die Bytes alle 10 ms beim Treiber ab und legt sie mit
 * der Zeit in einen Ring (mi_feed, mmmidi.c). Hier in der Hauptschleife
 * werden daraus Nachrichten: MIM_DATA (laufender Status ergaenzt), System-
 * Exklusiv in die Puffer des Programms (MIM_LONGDATA), Datenbytes ohne
 * Status MIM_ERROR. Echtzeitbytes (F8h-FFh) duerfen ueberall dazwischen
 * stehen. Ist die Schlange des Programms voll, bleibt der Rest im Ring.
 *
 * Teil von WIN16.DLL (GXFLAGS); mi_pump laeuft nur, solange ein Programm
 * den Eingang offen hat.
 */
#include "mm.h"

#define MM_MIM_OPEN     0x3C1
#define MM_MIM_CLOSE    0x3C2
#define MM_MIM_DATA     0x3C3
#define MM_MIM_LONGDATA 0x3C4
#define MM_MIM_ERROR    0x3C5
#define MM_MIM_LONGERROR 0x3C6
#define MHDR_DONE       0x01
#define MHDR_PREPARED   0x02
#define MHDR_INQUEUE    0x04
#define MIDIERR_UNPREPARED   64
#define MIDIERR_STILLPLAYING 65
#define HMI     0x0D02

WORD API midiOutGetErrorText(WORD e, LPSTR buf, WORD n);
WORD API midiInGetNumDevs(void);

typedef struct midihdr {
    char FAR *lpData;
    DWORD dwBufferLength, dwBytesRecorded, dwUser, dwFlags;
    struct midihdr FAR *lpNext;
    DWORD reserved;
} MIDIHDR;

static struct {
    DWORD cb, inst, flags;
    MIDIHDR FAR *head, FAR *tail;
    BYTE  st, d1, have, need;           /* laufender Status, Datenbytes   */
    BYTE  sx;                           /* mitten in System-Exklusiv      */
} mi;
static const char __far s_in[] = "AT-DOS MIDI-Eingang";

/* Nachricht an das Programm; p2 = Zeit (nur Funktionsrueckruf) */
static void fire(WORD msg, DWORD p1, DWORD p2)
{
    BYTE n = S->qn;
    mm_cbfire(mi.cb, mi.flags, S->mi_task, HMI, msg, mi.inst, p1);
    if (S->qn > n)
        S->q[S->qn - 1].p2 = p2;
}
/* noch Platz fuer eine Nachricht? */
static int room(void)
{
    switch (mi.flags & CALLBACK_TYPEMASK) {
    case CALLBACK_FUNCTION:
        return S->qn < NCB - 1;
    case CALLBACK_WINDOW:
    case CALLBACK_TASK: {
        struct wtask *w = &wt[S->mi_task];
        return (WORD)(w->qh + NQ - w->qt - 1) % NQ > NQ / 2;
    }
    }
    return 1;
}
/* vordersten Puffer zurueckgeben */
static void retire(WORD msg, DWORD tm)
{
    MIDIHDR FAR *h = mi.head;
    if (!h)
        return;
    mi.head = h->lpNext;
    if (!mi.head)
        mi.tail = 0;
    h->lpNext = 0;
    h->dwFlags = (h->dwFlags & ~(DWORD)MHDR_INQUEUE) | MHDR_DONE;
    fire(msg, (DWORD)h, tm);
}
static void sx_byte(BYTE b, DWORD tm)
{
    MIDIHDR FAR *h = mi.head;
    if (!h)
        return;                         /* kein Puffer: geht verloren     */
    h->lpData[(WORD)h->dwBytesRecorded] = b;
    h->dwBytesRecorded++;
    if (b == 0xF7 || h->dwBytesRecorded >= h->dwBufferLength)
        retire(MM_MIM_LONGDATA, tm);
}
static void in_byte(BYTE b, DWORD tm)
{
    if (b >= 0xF8) {                    /* Echtzeit                       */
        fire(MM_MIM_DATA, b, tm);
        return;
    }
    if (b & 0x80) {
        if (mi.sx) {                    /* Ende oder abgebrochen          */
            mi.sx = 0;
            if (b == 0xF7) {
                sx_byte(b, tm);
                return;
            }
            if (mi.head && mi.head->dwBytesRecorded)
                retire(MM_MIM_LONGERROR, tm);
        }
        mi.have = 0;
        mi.st = b;
        switch (b & 0xF0) {
        case 0xC0:
        case 0xD0:
            mi.need = 1;
            return;
        case 0xF0:
            if (b == 0xF0) {
                mi.st = 0;
                mi.sx = 1;
                sx_byte(b, tm);
                return;
            }
            mi.need = b == 0xF2 ? 2 : b == 0xF1 || b == 0xF3 ? 1 : 0;
            if (!mi.need) {
                mi.st = 0;
                if (b == 0xF7)
                    return;
                fire(MM_MIM_DATA, b, tm);
            }
            return;
        }
        mi.need = 2;
        return;
    }
    if (mi.sx) {
        sx_byte(b, tm);
        return;
    }
    if (!mi.st) {                       /* Daten ohne Status              */
        fire(MM_MIM_ERROR, b, tm);
        return;
    }
    if (mi.need == 2 && !mi.have) {
        mi.d1 = b;
        mi.have = 1;
        return;
    }
    fire(MM_MIM_DATA, mi.need == 2 ? mi.st | ((DWORD)mi.d1 << 8) | ((DWORD)b << 16)
                                   : mi.st | ((DWORD)b << 8), tm);
    mi.have = 0;
    if (mi.st >= 0xF0)                  /* System allgemein: kein laufender */
        mi.st = 0;
}

/* Hauptschleife (mm_pump, unter der Sperre) */
void mi_pump(void)
{
    BYTE b;
    DWORD t;
    while (room() && mi_get(&b, &t))
        if (S->mi_run)
            in_byte(b, t - S->mi_t0);
}

WORD API midiInGetDevCaps(WORD id, void FAR *c, WORD sz)
{
    static BYTE b[38];
    if (id >= midiInGetNumDevs())
        return MMSYSERR_BADDEVICEID;
    fmemset(b, 0, sizeof(b));
    b[0] = 2; b[2] = 3;                 /* wie der Ausgang (mmmidi.c)     */
    b[4] = 0x0A; b[5] = 3;
    fstrncpy((char FAR *)&b[6], s_in, 32);
    fmemcpy(c, b, sz < sizeof(b) ? sz : sizeof(b));
    return 0;
}
WORD API midiInGetErrorText(WORD e, LPSTR buf, WORD n) { return midiOutGetErrorText(e, buf, n); }

static WORD open_u(WORD FAR *ph, WORD id, DWORD cb, DWORD inst, DWORD fl)
{
    WORD r;
    if (id >= midiInGetNumDevs())
        return MMSYSERR_BADDEVICEID;
    if (!mm_init())
        return MMSYSERR_NOMEM;
    if (S->mi_open)
        return MMSYSERR_ALLOCATED;
    if ((r = mi_start()) != 0)
        return r;
    fmemset(&mi, 0, sizeof(mi));
    mi.cb = (fl & CALLBACK_TYPEMASK) ? cb : 0;
    mi.inst = inst;
    mi.flags = fl;
    S->mi_task = cur_task;
    S->mi_run = 0;
    S->mi_open = 1;
    if (ph)
        *ph = HMI;
    mm_cbopen(mi.cb, fl, HMI, MM_MIM_OPEN, inst);
    return 0;
}
WORD API midiInOpen(WORD FAR *h, WORD id, DWORD cb, DWORD inst, DWORD fl)
{
    WORD r;
    mm_lock();
    r = open_u(h, id, cb, inst, fl);
    mm_unlock();
    return r;
}
static int ok(WORD h) { return mm_sel && S->mi_open && h == HMI; }

WORD API midiInClose(WORD h)
{
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    if (mi.head)
        return MIDIERR_STILLPLAYING;
    mm_lock();
    mi_stop();
    mm_cbopen(mi.cb, mi.flags, HMI, MM_MIM_CLOSE, mi.inst);
    mm_unlock();
    return 0;
}
WORD API midiInPrepareHeader(WORD h, MIDIHDR FAR *m, WORD sz)
{
    (void)sz;
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m)
        return MMSYSERR_INVALPARAM;
    m->dwFlags = MHDR_PREPARED;
    m->lpNext = 0;
    return 0;
}
WORD API midiInUnprepareHeader(WORD h, MIDIHDR FAR *m, WORD sz)
{
    (void)sz;
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m)
        return MMSYSERR_INVALPARAM;
    if (m->dwFlags & MHDR_INQUEUE)
        return MIDIERR_STILLPLAYING;
    m->dwFlags &= ~(DWORD)MHDR_PREPARED;
    return 0;
}
WORD API midiInAddBuffer(WORD h, MIDIHDR FAR *m, WORD sz)
{
    (void)sz;
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!m || !m->dwBufferLength)
        return MMSYSERR_INVALPARAM;
    if (!(m->dwFlags & MHDR_PREPARED))
        return MIDIERR_UNPREPARED;
    if (m->dwFlags & MHDR_INQUEUE)
        return MIDIERR_STILLPLAYING;
    m->dwFlags = (m->dwFlags & ~(DWORD)MHDR_DONE) | MHDR_INQUEUE;
    m->dwBytesRecorded = 0;
    m->lpNext = 0;
    if (mi.tail)
        mi.tail->lpNext = m;
    else
        mi.head = m;
    mi.tail = m;
    return 0;
}
WORD API midiInStart(WORD h)
{
    BYTE b;
    DWORD t;
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    if (!S->mi_run) {
        mi_feed();
        while (mi_get(&b, &t))          /* was vorher kam, zaehlt nicht   */
            ;
        mi.st = mi.have = mi.sx = 0;
        S->mi_t0 = timeGetTime();
        S->mi_run = 1;
    }
    mm_unlock();
    return 0;
}
/* Stop: ein angefangener Puffer kommt zurueck, die anderen bleiben */
WORD API midiInStop(WORD h)
{
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    if (S->mi_run) {
        mi_feed();
        mi_pump();
        S->mi_run = 0;
        if (mi.head && mi.head->dwBytesRecorded)
            retire(MM_MIM_LONGDATA, timeGetTime() - S->mi_t0);
        mi.sx = 0;
    }
    mm_unlock();
    return 0;
}
/* Reset: anhalten und alle Puffer zurueck */
WORD API midiInReset(WORD h)
{
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    S->mi_run = 0;
    mi.st = mi.have = mi.sx = 0;
    while (mi.head)
        retire(MM_MIM_LONGDATA, timeGetTime() - S->mi_t0);
    mm_unlock();
    return 0;
}
WORD API midiInGetID(WORD h, WORD FAR *id)
{
    if (!ok(h))
        return MMSYSERR_INVALHANDLE;
    *id = 0;
    return 0;
}
DWORD API midiInMessage(WORD h, WORD m, DWORD a, DWORD b)
{
    (void)m; (void)a; (void)b;
    return ok(h) ? MMSYSERR_NOTSUPPORTED : MMSYSERR_INVALHANDLE;
}
