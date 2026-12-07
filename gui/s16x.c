/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - kleinere Module nach dem Umfang von Wine (docs/GUI-WIN16.md
 * "Win16 nach Wine"): SOUND (Notenschlange von Windows 3.0, gespielt ueber
 * den PC-Lautsprecher, FAPI_BEEP), KEYBOARD/DISPLAY/MOUSE (die Abfragen der
 * Treiber von Windows 3.x) und SHELL-Reste. Welche Aufrufe es gibt, steht
 * in den 16-Bit-Specs von Wine-20020228 (X11-Lizenz, nur nachgelesen);
 * der Code ist eigener.
 *
 * Uebersetzt mit GXFLAGS (Modell large, Texte im Code, Daten fern).
 */
#include "gui.h"

void  API MessageBeep(WORD t);
WORD  API VkKeyScan(WORD ch);
WORD  API MapVirtualKey(WORD code, WORD type);
WORD  API GetDriveType(WORD d);

/* ---- SOUND ---------------------------------------------------------------
   Eine Stimme. SetVoiceNote/SetVoiceSound legen in die Schlange, StartSound
   spielt sie ab. Der Lautsprecher wartet je Ton (DosBeep) - wie unter
   Windows 3.0, wo StartSound im Hintergrund lief, nur dass hier die
   Oberflaeche so lange steht; die Toene sind kurz. Noten 1..84 = C2..H8,
   0 = Pause; Laenge 1 ganze, 2 halbe, 4 viertel ...; Punkte je + 1/2. */
#define NSQ     64
static struct { WORD hz, ms; } sq[NSQ];
static WORD sq_n, sq_open, sq_tempo = 120, sq_mode, sq_thr;
static WORD thr_ev;                     /* GetThresholdEvent: Merker     */

/* Frequenzen der Oktave C2..H2 in Hz * 16 */
static const WORD oct2[12] = {
    1047, 1109, 1175, 1245, 1319, 1397, 1480, 1568, 1661, 1760, 1865, 1976
};

short API OpenSound(void)
{
    if (sq_open)
        return -1;                      /* S_SERDVNA: schon offen        */
    sq_open = 1;
    sq_n = 0;
    sq_tempo = 120;
    return 1;                           /* eine Stimme                   */
}
void API CloseSound(void) { sq_open = 0; sq_n = 0; }
short API SetVoiceQueueSize(short v, short n) { (void)v; (void)n; return 0; }

static short sq_put(WORD hz, WORD ms)
{
    if (sq_n >= NSQ)
        return -3;                      /* S_SERQFUL                     */
    sq[sq_n].hz = hz;
    sq[sq_n].ms = ms;
    sq_n++;
    return 0;
}

short API SetVoiceNote(short v, short note, short len, short dots)
{
    DWORD ms;
    WORD hz = 0;
    (void)v;
    if (len < 1 || note < 0 || note > 84)
        return -6;                      /* S_SERDLN / S_SERDNT           */
    ms = 240000UL / sq_tempo / len;     /* ganze Note = 4 Schlaege       */
    while (dots-- > 0)
        ms += ms / 2;
    if (note) {
        note--;
        hz = (WORD)(((DWORD)oct2[note % 12] << (note / 12)) >> 4);
    }
    if (sq_mode == 1)                   /* S_STACCATO: 3/4 klingen       */
        return sq_put(hz, (WORD)(ms * 3 / 4)) ? -3 : sq_put(0, (WORD)(ms / 4));
    return sq_put(hz, (WORD)ms);
}

short API SetVoiceAccent(short v, short tempo, short vol, short mode, short pitch)
{
    (void)v; (void)vol; (void)pitch;
    if (tempo < 32 || tempo > 255)
        return -8;                      /* S_SERDTP                      */
    sq_tempo = tempo;
    sq_mode = mode == 1;
    return 0;
}
short API SetVoiceEnvelope(short v, short shape, short rep) { (void)v; (void)shape; (void)rep; return 0; }
short API SetSoundNoise(short src, short dur) { (void)src; (void)dur; return 0; }

/* Frequenz als 16.16 Hz, Dauer in Takten (je 1/18,2 s) */
short API SetVoiceSound(short v, DWORD freq, short dur)
{
    (void)v;
    return sq_put((WORD)(freq >> 16), (WORD)((DWORD)dur * 55));
}

short API StartSound(void)
{
    WORD i;
    for (i = 0; i < sq_n; i++) {
        if (sq[i].hz >= 37)
            fapi_call(FAPI_BEEP, sq[i].hz, sq[i].ms, 0);
        else if (sq[i].ms)
            DosSleep(sq[i].ms);
    }
    sq_n = 0;
    thr_ev = 1;
    return 0;
}
short API StopSound(void) { sq_n = 0; return 0; }
short API WaitSoundState(short st) { (void)st; return 0; }
short API SyncAllVoices(void) { return 0; }
short API CountVoiceNotes(short v) { (void)v; return (short)sq_n; }
WORD FAR * API GetThresholdEvent(void) { return (WORD FAR *)&thr_ev; }
short API GetThresholdStatus(void) { return sq_n <= sq_thr; }
short API SetVoiceThreshold(short v, short n) { (void)v; sq_thr = n; return 0; }
void API DoBeep(void) { MessageBeep(0); }

/* ---- KEYBOARD ------------------------------------------------------------ */
/* KBINFO: Bereiche der Doppelbyte-Zeichen (keine), Groesse des Zustands */
short API KB_Inquire(BYTE FAR *ki)
{
    if (ki)
        fmemset(ki, 0, 6);
    return 6;
}
void API KB_Enable(DWORD proc, BYTE FAR *state) { (void)proc; (void)state; }
void API KB_Disable(void) { }
void API ScreenSwitchEnable(WORD on) { (void)on; }
WORD API GetTableSeg(void) { return 0; }
void API NewTable(void) { }
BOOL API EnableKBSysReq(WORD f) { (void)f; return 0; }
DWORD API GetBiosKeyProc(void) { return 0; }

/* OemKeyScan: Scancode (Bit 0-7) und Umschaltung (Bit 16-23) eines Zeichens */
DWORD API OemKeyScan(WORD ch)
{
    WORD v = VkKeyScan(ch);
    if (v == 0xFFFF)
        return 0xFFFFFFFFUL;
    return (DWORD)(v >> 8) << 16 | MapVirtualKey(v & 0xFF, 0);
}

/* GetKeyboardType: 0 Art (4 = erweiterte Tastatur, 101/102 Tasten),
   1 Untertyp, 2 Zahl der Funktionstasten */
short API GetKeyboardType(short what)
{
    return what == 0 ? 4 : what == 2 ? 12 : 0;
}

/* ---- DISPLAY und MOUSE (Treiberabfragen) --------------------------------- */
/* CURSORINFO: Zeigergeschwindigkeit X/Y */
short API DSP_Inquire(WORD FAR *ci)
{
    if (ci)
        ci[0] = ci[1] = 1;
    return 4;
}
void API DSP_SetCursor(DWORD p) { (void)p; }
void API DSP_MoveCursor(short x, short y) { (void)x; (void)y; }
void API DSP_CheckCursor(void) { }
WORD API GetDriverResourceID(WORD id, LPCSTR name) { (void)name; return id; }
void API UserRepaintDisable(BOOL f) { (void)f; }

/* MOUSEINFO: da, relativ, Tasten, Rate, Schwellen X/Y, Aufloesung X/Y */
short API MOU_Inquire(BYTE FAR *mi)
{
    if (mi) {
        WORD FAR *w = (WORD FAR *)(mi + 2);
        mi[0] = 1;
        mi[1] = 1;
        w[0] = 2;                       /* Tasten                        */
        w[1] = 34;                      /* Meldungen je Sekunde          */
        w[2] = 6;
        w[3] = 6;
        w[4] = 0;
        w[5] = 0;
    }
    return 14;
}
void API MOU_Enable(DWORD proc) { (void)proc; }
void API MOU_Disable(void) { }

/* ---- SHELL --------------------------------------------------------------- */
WORD API DriveType(WORD d) { return GetDriveType(d); }
DWORD API ShellHookProc(short code, WORD wp, DWORD lp) { (void)code; (void)wp; (void)lp; return 0; }
