/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM-Reste nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"; Aufrufe aus dlls/winmm/mmsystem.spec von
 * Wine-20020228, X11-Lizenz, nur nachgelesen; Code eigen): Joystick ueber
 * NKD_JOYSTICK, AUX (CD-Lautstaerke ueber den Mischer der Karte),
 * DriverCallback, PlaySound, mmTask, MCI-Treiberhilfen. MIDI-Eingang,
 * Mixer- und midiStream-Geraete (Windows 95) gibt es nicht: die Aufrufe
 * melden "kein Geraet".
 *
 * Uebersetzt mit GXFLAGS (Modell large, Texte im Code, Daten fern).
 */
#include "gui.h"

BOOL  API PostMessage(HWND h, WORD m, WORD wp, DWORD lp);
BOOL  API PostAppMessage(WORD t, WORD m, WORD wp, DWORD lp);
BOOL  API IsWindow(HWND h);
WORD  API FindResource(WORD hinst, LPCSTR name, LPCSTR type);
WORD  API LoadResource(WORD hinst, WORD hr);
LPSTR API LockResource(WORD h);
BOOL  API Yield(void);
DWORD API GetTickCount(void);
DWORD API GetCurrentTask(void);
BOOL  API sndPlaySound(LPCSTR name, WORD fl);
WORD  API midiOutGetErrorText(WORD e, LPSTR buf, WORD n);

#define MMSYSERR_NOERROR        0
#define MMSYSERR_BADDEVICEID    2
#define MMSYSERR_NOTENABLED     3
#define MMSYSERR_INVALHANDLE    5
#define MMSYSERR_NODRIVER       6
#define MMSYSERR_NOMEM          7
#define MMSYSERR_NOTSUPPORTED   8
#define MMSYSERR_INVALPARAM     11
#define JOYERR_PARMS            165
#define JOYERR_NOCANDO          166
#define JOYERR_UNPLUGGED        167
#define MM_JOY1MOVE             0x3A0
#define MM_JOY2MOVE             0x3A1
#define MM_JOY1BUTTONDOWN       0x3B5
#define MM_JOY2BUTTONDOWN       0x3B6
#define MM_JOY1BUTTONUP         0x3B7
#define MM_JOY2BUTTONUP         0x3B8
#define MM_MCINOTIFY            0x3B9

/* ---- Joystick ------------------------------------------------------------
   Achsen in Mikrosekunden (Gameport, bis ~1,2 ms) -> 0..65535 */
static struct fapi_joy jy;
static struct jcap {
    HWND  hwnd;
    WORD  period, changed, thr;
    DWORD last;
    WORD  x, y, b;
} jc[2] = { { 0, 0, 0, 1000 }, { 0, 0, 0, 1000 } };

static BOOL joy_read(void)
{
    return !NK_FAILED(fapi_sel(NKD_JOYSTICK, SELOF((void FAR *)&jy),
                                 OFFOF((void FAR *)&jy), 0, 0));
}
static WORD axis(WORD us)
{
    DWORD v;
    if (us == 0xFFFF)
        return 0x7FFF;
    v = (DWORD)us * 65535UL / 1200;
    return v > 65535UL ? 65535U : (WORD)v;
}
/* Joystick id da? (Achsen X/Y des Gameports) */
static BOOL joy_there(WORD id)
{
    if (id > 1 || !joy_read())
        return 0;
    return jy.axis[id * 2] != 0xFFFF && jy.axis[id * 2 + 1] != 0xFFFF;
}

WORD API joyGetNumDevs(void)
{
    return joy_read() ? 2 : 0;
}

WORD API joyGetDevCaps(WORD id, BYTE FAR *jc_, WORD sz)
{
    static const char nm[] = "Gameport";
    if (id > 1)
        return MMSYSERR_NODRIVER;
    if (!jc_ || sz < 54)
        return MMSYSERR_INVALPARAM;
    fmemset(jc_, 0, 54);
    ((WORD FAR *)jc_)[0] = 1;                   /* MM_MICROSOFT          */
    ((WORD FAR *)jc_)[1] = 2;
    fmemcpy(jc_ + 4, (const void FAR *)nm, sizeof(nm));
    ((WORD FAR *)(jc_ + 36))[1] = 0xFFFF;       /* X max                 */
    ((WORD FAR *)(jc_ + 36))[3] = 0xFFFF;       /* Y max                 */
    ((WORD FAR *)(jc_ + 36))[6] = id ? 2 : 4;   /* Tasten                */
    ((WORD FAR *)(jc_ + 36))[7] = 10;           /* Abfrage min/max ms    */
    ((WORD FAR *)(jc_ + 36))[8] = 1000;
    return 0;
}

static void joy_pos(WORD id, WORD FAR *x, WORD FAR *y, WORD FAR *b)
{
    WORD bt = jy.buttons;
    *x = axis(jy.axis[id * 2]);
    *y = axis(jy.axis[id * 2 + 1]);
    *b = id ? (bt >> 2) & 3 : bt & 15;
}

WORD API joyGetPos(WORD id, WORD FAR *ji)
{
    if (!ji)
        return MMSYSERR_INVALPARAM;
    if (!joy_there(id))
        return JOYERR_UNPLUGGED;
    joy_pos(id, ji, ji + 1, ji + 3);
    ji[2] = 0;
    return 0;
}

/* JOYINFOEX: Groesse, Merker, X Y Z R U V, Tasten, Tastennummer, POV */
WORD API joyGetPosEx(WORD id, DWORD FAR *jx)
{
    WORD x, y, b, i;
    if (!jx || jx[0] < 52)
        return MMSYSERR_INVALPARAM;
    if (!joy_there(id))
        return JOYERR_UNPLUGGED;
    joy_pos(id, (WORD FAR *)&x, (WORD FAR *)&y, (WORD FAR *)&b);
    for (i = 2; i < 13; i++)
        jx[i] = 0;
    jx[2] = x;
    jx[3] = y;
    jx[8] = b;
    for (i = 0; i < 4; i++)
        if (b & (1 << i)) {
            jx[9] = i + 1;
            break;
        }
    jx[10] = 0xFFFF;                            /* JOY_POVCENTERED       */
    return 0;
}

WORD API joyGetThreshold(WORD id, WORD FAR *t)
{
    if (id > 1 || !t)
        return MMSYSERR_INVALPARAM;
    *t = jc[id].thr;
    return 0;
}
WORD API joySetThreshold(WORD id, WORD t)
{
    if (id > 1)
        return MMSYSERR_INVALPARAM;
    jc[id].thr = t;
    return 0;
}
WORD API joySetCalibration(WORD id, WORD FAR *xb, WORD FAR *xd, WORD FAR *yb,
                           WORD FAR *yd, WORD FAR *zb, WORD FAR *zd)
{
    if (id > 1)
        return JOYERR_PARMS;
    if (xb) *xb = 0;
    if (xd) *xd = 1;
    if (yb) *yb = 0;
    if (yd) *yd = 1;
    if (zb) *zb = 0;
    if (zd) *zd = 1;
    return 0;
}

WORD API joySetCapture(HWND h, WORD id, WORD period, BOOL changed)
{
    if (id > 1 || !IsWindow(h))
        return JOYERR_PARMS;
    if (jc[id].hwnd && IsWindow(jc[id].hwnd))
        return JOYERR_NOCANDO;
    if (!joy_there(id))
        return JOYERR_UNPLUGGED;
    jc[id].hwnd = h;
    jc[id].period = period < 10 ? 10 : period;
    jc[id].changed = changed;
    jc[id].last = 0;
    jc[id].b = 0;
    jc[id].x = jc[id].y = 0x7FFF;
    return 0;
}
WORD API joyReleaseCapture(WORD id)
{
    if (id > 1)
        return JOYERR_PARMS;
    jc[id].hwnd = 0;
    return 0;
}

static WORD adiff(WORD a, WORD b) { return a > b ? a - b : b - a; }

/* Hauptschleife: eingefangene Joysticks abfragen und melden */
void joy_poll(void)
{
    WORD id, x, y, b;
    DWORD now = 0;
    BYTE rd = 0;
    for (id = 0; id < 2; id++) {
        struct jcap *c = &jc[id];
        if (!c->hwnd)
            continue;
        if (!IsWindow(c->hwnd)) {
            c->hwnd = 0;
            continue;
        }
        if (!now)
            now = GetTickCount();
        if (now - c->last < c->period)
            continue;
        c->last = now;
        if (!rd && !joy_read())
            return;
        rd = 1;
        joy_pos(id, (WORD FAR *)&x, (WORD FAR *)&y, (WORD FAR *)&b);
        if (b != c->b) {
            WORD dn = b & ~c->b, up = c->b & ~b;
            if (dn)
                PostMessage(c->hwnd, MM_JOY1BUTTONDOWN + id, (dn << 8) | b,
                            MAKELONG(x, y));
            if (up)
                PostMessage(c->hwnd, MM_JOY1BUTTONUP + id, (up << 8) | b,
                            MAKELONG(x, y));
            c->b = b;
        }
        if (!c->changed || adiff(x, c->x) > c->thr || adiff(y, c->y) > c->thr) {
            PostMessage(c->hwnd, MM_JOY1MOVE + id, b, MAKELONG(x, y));
            c->x = x;
            c->y = y;
        }
    }
}

/* ---- MIDI-Eingang: keine Geraete ---- */
WORD API midiInGetDevCaps(WORD id, void FAR *c, WORD sz) { (void)id; (void)c; (void)sz; return MMSYSERR_BADDEVICEID; }
WORD API midiInGetErrorText(WORD e, LPSTR buf, WORD n) { return midiOutGetErrorText(e, buf, n); }
WORD API midiInOpen(WORD FAR *h, WORD id, DWORD cb, DWORD inst, DWORD fl)
{
    (void)id; (void)cb; (void)inst; (void)fl;
    if (h)
        *h = 0;
    return MMSYSERR_BADDEVICEID;
}
WORD API midiInClose(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiInPrepareHeader(WORD h, void FAR *m, WORD sz) { (void)h; (void)m; (void)sz; return MMSYSERR_INVALHANDLE; }
WORD API midiInUnprepareHeader(WORD h, void FAR *m, WORD sz) { (void)h; (void)m; (void)sz; return MMSYSERR_INVALHANDLE; }
WORD API midiInAddBuffer(WORD h, void FAR *m, WORD sz) { (void)h; (void)m; (void)sz; return MMSYSERR_INVALHANDLE; }
WORD API midiInStart(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiInStop(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiInReset(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiInGetID(WORD h, WORD FAR *id) { (void)h; (void)id; return MMSYSERR_INVALHANDLE; }
DWORD API midiInMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return MMSYSERR_INVALHANDLE; }

/* ---- AUX: CD-Audio ueber den Mischer der Karte ---- */
static BOOL aux_ok(void)
{
    return !NK_FAILED(fapi_call(NKD_AUDIO, AUD_MIXER, AUDMIX_CD, 0xFFFF));
}
WORD API auxGetNumDevs(void) { return aux_ok() ? 1 : 0; }
WORD API auxGetDevCaps(WORD id, BYTE FAR *c, WORD sz)
{
    static const char nm[] = "CD-Audio (Mischer)";
    if (id != 0 && id != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (!aux_ok())
        return MMSYSERR_NODRIVER;
    if (!c || sz < 44)
        return MMSYSERR_INVALPARAM;
    fmemset(c, 0, 44);
    ((WORD FAR *)c)[0] = 1;
    ((WORD FAR *)c)[1] = 6;
    ((WORD FAR *)c)[2] = 0x0100;
    fmemcpy(c + 6, (const void FAR *)nm, sizeof(nm));
    *(WORD FAR *)(c + 38) = 1;                  /* AUXCAPS_CDAUDIO       */
    *(DWORD FAR *)(c + 40) = 3;                 /* VOLUME | LRVOLUME     */
    return 0;
}
WORD API auxGetVolume(WORD id, DWORD FAR *v)
{
    WORD x;
    if (id != 0 && id != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    x = fapi_call(NKD_AUDIO, AUD_MIXER, AUDMIX_CD, 0xFFFF);
    if (NK_FAILED(x))
        return MMSYSERR_NODRIVER;
    x = (WORD)((DWORD)x * 0xFFFF / 100);
    if (v)
        *v = MAKELONG(x, x);
    return 0;
}
WORD API auxSetVolume(WORD id, DWORD v)
{
    WORD l = LOWORD(v), r = HIWORD(v);
    if (id != 0 && id != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (NK_FAILED(fapi_call(NKD_AUDIO, AUD_MIXER, AUDMIX_CD,
                              (WORD)(((DWORD)(l > r ? l : r) * 100) / 0xFFFF))))
        return MMSYSERR_NODRIVER;
    return 0;
}
DWORD API auxOutMessage(WORD id, WORD m, DWORD a, DWORD b)
{
    (void)id; (void)m; (void)a; (void)b;
    return MMSYSERR_NOTSUPPORTED;
}

/* ---- Mixer und midiStream (Windows 95): keine Geraete ---- */
WORD API mixerGetNumDevs(void) { return 0; }
WORD API mixerGetDevCaps(WORD id, void FAR *c, WORD sz) { (void)id; (void)c; (void)sz; return MMSYSERR_BADDEVICEID; }
WORD API mixerOpen(WORD FAR *h, WORD id, DWORD cb, DWORD inst, DWORD fl)
{
    (void)id; (void)cb; (void)inst; (void)fl;
    if (h)
        *h = 0;
    return MMSYSERR_BADDEVICEID;
}
WORD API mixerClose(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
DWORD API mixerMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return MMSYSERR_INVALHANDLE; }
WORD API mixerGetLineInfo(WORD h, void FAR *l, DWORD fl) { (void)h; (void)l; (void)fl; return MMSYSERR_INVALHANDLE; }
WORD API mixerGetID(WORD h, WORD FAR *id, DWORD fl) { (void)h; (void)id; (void)fl; return MMSYSERR_INVALHANDLE; }
WORD API mixerGetLineControls(WORD h, void FAR *l, DWORD fl) { (void)h; (void)l; (void)fl; return MMSYSERR_INVALHANDLE; }
WORD API mixerGetControlDetails(WORD h, void FAR *l, DWORD fl) { (void)h; (void)l; (void)fl; return MMSYSERR_INVALHANDLE; }
WORD API mixerSetControlDetails(WORD h, void FAR *l, DWORD fl) { (void)h; (void)l; (void)fl; return MMSYSERR_INVALHANDLE; }

WORD API midiStreamOpen(WORD FAR *h, WORD FAR *id, DWORD n, DWORD cb, DWORD inst, DWORD fl)
{
    (void)id; (void)n; (void)cb; (void)inst; (void)fl;
    if (h)
        *h = 0;
    return MMSYSERR_NOTSUPPORTED;
}
WORD API midiStreamClose(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamProperty(WORD h, BYTE FAR *p, DWORD fl) { (void)h; (void)p; (void)fl; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamPosition(WORD h, void FAR *t, WORD sz) { (void)h; (void)t; (void)sz; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamOut(WORD h, void FAR *m, WORD sz) { (void)h; (void)m; (void)sz; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamPause(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamRestart(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }
WORD API midiStreamStop(WORD h) { (void)h; return MMSYSERR_INVALHANDLE; }

/* ---- Rueckrufe, PlaySound ---- */
#define DCB_WINDOW      1
#define DCB_TASK        2
#define DCB_FUNCTION    3
#define DCB_TYPEMASK    7

BOOL API DriverCallback(DWORD cb, WORD fl, WORD dev, WORD msg, DWORD user,
                        DWORD p1, DWORD p2)
{
    switch (fl & DCB_TYPEMASK) {
    case DCB_WINDOW:
        return PostMessage((HWND)cb, msg, dev, p1);
    case DCB_TASK:
        return PostAppMessage((WORD)cb, msg, dev, p1);
    case DCB_FUNCTION: {
        WORD a[8];
        if (!cb)
            return 0;
        a[0] = dev; a[1] = msg;
        a[2] = HIWORD(user); a[3] = LOWORD(user);
        a[4] = HIWORD(p1); a[5] = LOWORD(p1);
        a[6] = HIWORD(p2); a[7] = LOWORD(p2);
        call16f((void FAR *)cb, cur_task >= 0 ? wt[cur_task].hinst : gui_ds, 8,
                (const WORD FAR *)a);
        return 1;
    }
    }
    return 0;
}

void API StackEnter(void) { }
void API StackLeave(void) { }
void API WMMMidiRunOnce(void) { }

#define SND_RESOURCE    0x00040004UL
static const char s_rwave[] = "WAVE";
/* PlaySound (Windows 95): Name, Modul, SND_* - wie sndPlaySound */
BOOL API PlaySound(LPCSTR name, WORD hmod, DWORD fl)
{
    WORD r, g;
    LPCSTR p;
    if (name && (fl & SND_RESOURCE) == SND_RESOURCE) {  /* enthaelt SND_MEMORY */
        if (!(r = FindResource(hmod, name, s_rwave)) || !(g = LoadResource(hmod, r)) ||
            !(p = LockResource(g)))
            return 0;                   /* bleibt geladen: ASYNC spielt weiter */
        return sndPlaySound(p, (WORD)fl);
    }
    return sndPlaySound(name, (WORD)fl);
}

/* ---- MCI-Treiberhilfen ---- */
static DWORD mci_dd[16];
BOOL API mciSetDriverData(WORD id, DWORD d)
{
    if (!id || id > 16)
        return 0;
    mci_dd[id - 1] = d;
    return 1;
}
DWORD API mciGetDriverData(WORD id) { return id && id <= 16 ? mci_dd[id - 1] : 0; }
WORD API mciDriverYield(WORD id) { (void)id; Yield(); return 0; }
BOOL API mciDriverNotify(HWND h, WORD id, WORD st)
{
    return h ? PostMessage(h, MM_MCINOTIFY, st, id) : 0;
}
WORD API mciLoadCommandResource(WORD inst, LPCSTR name, WORD type)
{
    (void)inst; (void)name; (void)type;
    return 0xFFFF;                              /* MCI_NO_COMMAND_TABLE  */
}
BOOL API mciFreeCommandResource(WORD t) { (void)t; return 1; }
WORD API mciParseCommand(WORD id, LPSTR cmd, LPCSTR dev, LPSTR FAR *out, WORD FAR *tab)
{
    (void)id; (void)cmd; (void)dev; (void)out; (void)tab;
    return 0;
}
WORD API mciGetDeviceIDFromElementID(DWORD el, LPCSTR type) { (void)el; (void)type; return 0; }

/* ---- Multimedia-Tasks (Windows 3.1) ---- */
WORD API mmTaskCreate(void FAR *fn, WORD FAR *h, DWORD inst)
{
    (void)fn; (void)inst;
    if (h)
        *h = 0;
    return 1;                                   /* TASKERR_OUTOFMEMORY   */
}
void API mmTaskBlock(WORD t) { (void)t; Yield(); }
BOOL API mmTaskSignal(WORD t) { return PostAppMessage(t, 0, 0, 0); }
WORD API mmGetCurrentTask(void) { return LOWORD(GetCurrentTask()); }
void API mmTaskYield(void) { Yield(); }

/* mmThread (Windows 95): nicht vorhanden */
WORD API mmThreadCreate(void FAR *fn, WORD FAR *h, DWORD inst, DWORD fl)
{
    (void)fn; (void)inst; (void)fl;
    if (h)
        *h = 0;
    return MMSYSERR_NOMEM;
}
void API mmThreadSignal(WORD h) { (void)h; }
void API mmThreadBlock(WORD h) { (void)h; Yield(); }
BOOL API mmThreadIsCurrent(WORD h) { (void)h; return 0; }
BOOL API mmThreadIsValid(WORD h) { (void)h; return 0; }
WORD API mmThreadGetTask(WORD h) { (void)h; return 0; }
