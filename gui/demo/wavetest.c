/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - WAVETEST: Pruefprogramm fuer verdichteten Ton in waveOut, MCI
   und sndPlaySound (docs/CODEC.md "Tonausgabe der Oberflaeche").
   WAVETEST Protokoll Datei.wav [Puffer]: spielt die Datei dreimal und nennt
   Zeiten, Stellen und Ergebnisse. */
#include <windows.h>
#include <mmsystem.h>

#define NB 4
static HFILE lg, in;
static char line[200], ret[80];
static BYTE f[64], b[12];
static WAVEHDR FAR *w[NB];
static HWAVEOUT ho;
static MMTIME mt;

static void out(void) { _lwrite(lg, line, lstrlen(line)); }
static void mci(LPSTR c)
{
    DWORD t = GetTickCount(), r;
    ret[0] = 0;
    r = mciSendString(c, ret, sizeof(ret), 0);
    wsprintf(line, "%s: %lu \"%s\" %lu ms\r\n", c, r, (LPSTR)ret, GetTickCount() - t);
    out();
}
static void yield(void)
{
    MSG m;
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        DispatchMessage(&m);
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR a, int show)
{
    static char n[2][80], c[120];
    WORD i, k, bs = 4096, rc, nf = 0;
    DWORD len = 0, left, t0, sz;
    (void)hi; (void)prev; (void)show;
    for (i = 0; i < 2; i++) {
        for (k = 0; *a && *a != ' '; a++)
            if (k < 79)
                n[i][k++] = *a;
        while (*a == ' ')
            a++;
    }
    if (*a)
        for (bs = 0; *a >= '0' && *a <= '9'; a++)
            bs = bs * 10 + *a - '0';
    lg = _lcreat(n[0], 0);
    in = _lopen(n[1], 0);
    if (lg == HFILE_ERROR || in == HFILE_ERROR)
        return 1;
    _lread(in, b, 12);
    while (_lread(in, b, 8) == 8) {
        sz = *(DWORD *)(b + 4);
        if (*(DWORD *)b == 0x20746D66UL) {
            nf = sz > sizeof(f) ? sizeof(f) : (WORD)sz;
            _lread(in, f, nf);
            _llseek(in, sz - nf, 1);
        } else if (*(DWORD *)b == 0x61746164UL) {
            len = sz;
            break;
        } else
            _llseek(in, sz + (sz & 1), 1);
    }
    wsprintf(line, "Art %x, %u Kanaele, %lu Hz, %lu Byte\r\n", *(WORD *)f, *(WORD *)(f + 2), *(DWORD *)(f + 4), len);
    out();
    rc = waveOutOpen(0, (UINT)-1, (LPWAVEFORMAT)f, 0, 0, WAVE_FORMAT_QUERY);
    wsprintf(line, "Frage %u\r\n", rc);
    out();
    rc = waveOutOpen(&ho, (UINT)-1, (LPWAVEFORMAT)f, 0, 0, 0);
    wsprintf(line, "Oeffnen %u\r\n", rc);
    out();
    if (!rc) {
        for (i = 0; i < NB; i++) {
            w[i] = (WAVEHDR FAR *)GlobalLock(GlobalAlloc(GHND, sizeof(WAVEHDR)));
            w[i]->lpData = GlobalLock(GlobalAlloc(GHND, bs));
            w[i]->dwBufferLength = bs;
            waveOutPrepareHeader(ho, w[i], sizeof(WAVEHDR));
            w[i]->dwFlags |= WHDR_DONE;
        }
        t0 = GetTickCount();
        for (left = len, i = 0; left; i = (i + 1) % NB) {
            while (!(w[i]->dwFlags & WHDR_DONE))
                yield();
            k = left > bs ? bs : (WORD)left;
            _lread(in, w[i]->lpData, k);
            w[i]->dwBufferLength = k;
            left -= k;
            waveOutWrite(ho, w[i], sizeof(WAVEHDR));
        }
        for (i = 0; i < NB; i++)
            while (!(w[i]->dwFlags & WHDR_DONE))
                yield();
        for (k = 1; k < 5; k <<= 1) {
            mt.wType = k;
            waveOutGetPosition(ho, &mt, sizeof(mt));
            wsprintf(line, "Stelle %u: %lu\r\n", mt.wType, mt.u.ms);
            out();
        }
        wsprintf(line, "gespielt in %lu ms\r\n", GetTickCount() - t0);
        out();
        /* Abbruch mitten im Ton, danach noch einmal */
        waveOutWrite(ho, w[0], sizeof(WAVEHDR));
        rc = waveOutReset(ho);
        wsprintf(line, "Abbruch %u, Flags %lx, Schliessen %u\r\n", rc, w[0]->dwFlags, waveOutClose(ho));
        out();
    }
    _lclose(in);
    wsprintf(c, "open %s type waveaudio alias w", (LPSTR)n[1]);
    mci(c);
    mci("status w format tag");
    mci("status w length");
    mci("play w from 1000 to 2500 wait");
    mci("status w position");
    mci("set w time format samples");
    mci("status w length");
    mci("play w");
    for (t0 = GetTickCount(); GetTickCount() - t0 < 1000; )
        yield();
    mci("pause w");
    mci("status w position");
    mci("close w");
    t0 = GetTickCount();
    rc = sndPlaySound(n[1], SND_SYNC | SND_NODEFAULT);
    wsprintf(line, "sndPlaySound %u, %lu ms\r\nEnde\r\n", rc, GetTickCount() - t0);
    out();
    _lclose(lg);
    return 0;
}
