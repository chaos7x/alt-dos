/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm MMTEST.EXE fuer die Aufnahme in MMSYSTEM
 * (docs/MULTIMEDIA.md Stufe 2): waveIn mit zwei Puffern und
 * Fensterrueckruf (MM_WIM_DATA), danach MCI waveaudio als Text
 * ("open new", "set", "record", "stop", "status", "save", "play").
 * MMTEST CD prueft stattdessen MCI cdaudio (Stufe 3) mit einer Audio-CD
 * aus drei Spuren zu je 8 s im ersten CD-Laufwerk.
 * Schreibt MMTEST.TXT ins aktuelle Verzeichnis (Zeilen "OK ..."/"FEHLER
 * ...") und beendet sich selbst. Ohne Laufzeitbibliothek wie HALLOW.
 */
#include <windows.h>
#include <mmsystem.h>

static HFILE lf = HFILE_ERROR;
static char buf[256];
static int bad;

static void out(LPCSTR s)
{
    if (lf != HFILE_ERROR)
        _lwrite(lf, s, lstrlen(s));
}
static void res(LPCSTR what, int ok, long v)
{
    wsprintf(buf, "%s %s (%ld)\r\n", (LPSTR)(ok ? "OK" : "FEHLER"), what, v);
    out(buf);
    if (!ok)
        bad++;
}
/* Nachrichten abholen, bis ms vergangen sind */
static void pump(HWND h, DWORD ms)
{
    MSG m;
    DWORD t = GetTickCount();
    while (GetTickCount() - t < ms) {
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        (void)h;
    }
}

static DWORD wi_bytes;
static int wi_data, wi_open, wi_close;
static HWAVEIN hwi;
static WAVEHDR wh[2];
static char wb[2][4096];
static BOOL again = TRUE;
static int nfy, nfy_code;

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case MM_WIM_OPEN:
        wi_open++;
        return 0;
    case MM_WIM_CLOSE:
        wi_close++;
        return 0;
    case MM_MCINOTIFY:
        nfy++;
        nfy_code = w;
        return 0;
    case MM_WIM_DATA: {
        LPWAVEHDR p = (LPWAVEHDR)l;
        wi_data++;
        wi_bytes += p->dwBytesRecorded;
        if (again)
            waveInAddBuffer((HWAVEIN)w, p, sizeof(WAVEHDR));
        return 0;
    }
    }
    return DefWindowProc(h, m, w, l);
}

static void t_wavein(HWND h)
{
    PCMWAVEFORMAT f;
    UINT r, i;
    MMTIME mt;
    res("waveInGetNumDevs", waveInGetNumDevs() == 1, waveInGetNumDevs());
    f.wf.wFormatTag = WAVE_FORMAT_PCM;
    f.wf.nChannels = 1;
    f.wf.nSamplesPerSec = 11025;
    f.wf.nAvgBytesPerSec = 11025;
    f.wf.nBlockAlign = 1;
    f.wBitsPerSample = 8;
    r = waveInOpen(&hwi, 0, (LPWAVEFORMAT)&f, (DWORD)(UINT)h, 0, CALLBACK_WINDOW);
    res("waveInOpen", r == 0, r);
    if (r)
        return;
    pump(h, 100);
    res("MM_WIM_OPEN", wi_open == 1, wi_open);
    for (i = 0; i < 2; i++) {
        wh[i].lpData = wb[i];
        wh[i].dwBufferLength = sizeof(wb[i]);
        wh[i].dwFlags = 0;
        waveInPrepareHeader(hwi, &wh[i], sizeof(WAVEHDR));
        waveInAddBuffer(hwi, &wh[i], sizeof(WAVEHDR));
    }
    r = waveInStart(hwi);
    res("waveInStart", r == 0, r);
    pump(h, 2000);
    mt.wType = TIME_BYTES;
    waveInGetPosition(hwi, &mt, sizeof(mt));
    /* 2 s mit 11025 Byte/s: mindestens 4 volle Puffer (16 KB) */
    res("MM_WIM_DATA nach 2 s", wi_data >= 4, wi_data);
    res("Bytes nach 2 s (>= 16384)", wi_bytes >= 16384UL, (long)wi_bytes);
    res("waveInGetPosition", mt.u.cb >= wi_bytes, (long)mt.u.cb);
    again = FALSE;
    waveInStop(hwi);
    r = waveInReset(hwi);
    res("waveInReset", r == 0, r);
    pump(h, 200);
    res("Puffer zurueck", (wh[0].dwFlags & WHDR_DONE) && (wh[1].dwFlags & WHDR_DONE),
        wh[0].dwFlags | (wh[1].dwFlags << 8));
    for (i = 0; i < 2; i++)
        waveInUnprepareHeader(hwi, &wh[i], sizeof(WAVEHDR));
    r = waveInClose(hwi);
    res("waveInClose", r == 0, r);
    pump(h, 100);
    res("MM_WIM_CLOSE", wi_close == 1, wi_close);
}

static DWORD mci(LPCSTR c, LPSTR ret)
{
    DWORD r;
    static char tmp[64];
    if (!ret)
        ret = tmp;
    ret[0] = 0;
    r = mciSendString(c, ret, 64, 0);
    wsprintf(buf, "  %s -> %ld \"%s\"\r\n", c, r, ret);
    out(buf);
    return r;
}

static void t_mci(HWND h)
{
    char v[64];
    long n;
    int i;
    res("open new", mci("open new type waveaudio alias rec", 0) == 0, 0);
    res("set", mci("set rec bitspersample 8 samplespersec 11025 channels 1", 0) == 0, 0);
    mci("capability rec can record", v);
    res("can record", lstrcmp(v, "true") == 0, 0);
    res("record", mci("record rec", 0) == 0, 0);
    pump(h, 1500);
    mci("status rec mode", v);
    res("mode recording", lstrcmp(v, "recording") == 0, 0);
    res("stop", mci("stop rec", 0) == 0, 0);
    mci("set rec time format bytes", 0);
    mci("status rec length", v);
    for (n = 0, i = 0; v[i] >= '0' && v[i] <= '9'; i++)
        n = (n << 3) + (n << 1) + (v[i] - '0');
    res("Laenge nach 1,5 s (>= 11025 Byte)", n >= 11025L, n);
    res("record dazu", mci("record rec", 0) == 0, 0);
    pump(h, 500);
    mci("stop rec", 0);
    mci("status rec length", v);
    {
        long m;
        for (m = 0, i = 0; v[i] >= '0' && v[i] <= '9'; i++)
            m = (m << 3) + (m << 1) + (v[i] - '0');
        res("angehaengt", m > n, m);
    }
    res("save", mci("save rec MMREC.WAV", 0) == 0, 0);
    mci("set rec time format ms", 0);
    res("play wait", mci("play rec from 0 wait", 0) == 0, 0);
    res("close", mci("close rec", 0) == 0, 0);
    res("open gespeicherte", mci("open MMREC.WAV alias w", 0) == 0, 0);
    mci("status w length", v);
    mci("status w samplespersec", v);
    res("Rate 11025", lstrcmp(v, "11025") == 0, 0);
    mci("close w", 0);
}

static void t_cd(HWND h)
{
    char v[64];
    DWORD t;
    res("open cdaudio", mci("open cdaudio alias cd", 0) == 0, 0);
    mci("status cd media present", v);
    res("media present", lstrcmp(v, "true") == 0, 0);
    mci("status cd number of tracks", v);
    res("3 Spuren", lstrcmp(v, "3") == 0, 0);
    mci("capability cd device type", v);
    res("device type", lstrcmp(v, "cdaudio") == 0, 0);
    mci("sysinfo cdaudio quantity", v);
    mci("status cd time format", v);
    res("Vorgabe msf", lstrcmp(v, "msf") == 0, 0);
    mci("status cd length", v);
    res("Laenge 00:24:00", lstrcmp(v, "00:24:00") == 0, 0);
    mci("status cd position track 2", v);
    res("Spur 2 bei 00:10:00", lstrcmp(v, "00:10:00") == 0, 0);
    mci("set cd time format tmsf", 0);
    mci("status cd length track 2", v);
    res("Laenge Spur 2", lstrcmp(v, "00:08:00") == 0, 0);
    mci("status cd position track 3", v);
    res("TMSF Spur 3", lstrcmp(v, "03:00:00:00") == 0, 0);
    mci("status cd type track 1", v);
    res("type audio", lstrcmp(v, "audio") == 0, 0);
    mci("info cd identity", v);
    res("play 2 bis 3", mci("play cd from 2 to 3", 0) == 0, 0);
    pump(h, 2000);
    mci("status cd mode", v);
    res("mode playing", lstrcmp(v, "playing") == 0, 0);
    mci("status cd current track", v);
    res("current track 2", lstrcmp(v, "2") == 0, 0);
    mci("status cd position", v);
    res("pause", mci("pause cd", 0) == 0, 0);
    pump(h, 300);
    mci("status cd mode", v);
    res("mode paused", lstrcmp(v, "paused") == 0, 0);
    res("resume", mci("resume cd", 0) == 0, 0);
    pump(h, 1000);
    res("stop", mci("stop cd", 0) == 0, 0);
    mci("status cd mode", v);
    res("mode stopped", lstrcmp(v, "stopped") == 0, 0);
    mci("set cd time format ms", 0);
    t = GetTickCount();
    res("play 1:00:05 wait", mci("play cd from 20000 to 23000 wait", 0) == 0, 0);
    t = GetTickCount() - t;
    res("wait ~3 s", t >= 2500 && t < 6000, (long)t);
    nfy = 0;
    mciSendString("play cd from 2000 to 3000 notify", v, sizeof(v), (UINT)h);
    pump(h, 3000);
    res("MM_MCINOTIFY", nfy == 1 && nfy_code == MCI_NOTIFY_SUCCESSFUL, nfy_code);
    res("close", mci("close cd", 0) == 0, 0);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND h;
    (void)show;
    if (!hp) {
        wc.style = 0;
        wc.lpfnWndProc = WndProc;
        wc.cbClsExtra = wc.cbWndExtra = 0;
        wc.hInstance = hi;
        wc.hIcon = 0;
        wc.hCursor = LoadCursor(0, IDC_ARROW);
        wc.hbrBackground = GetStockObject(WHITE_BRUSH);
        wc.lpszMenuName = 0;
        wc.lpszClassName = "MMTest";
        RegisterClass(&wc);
    }
    h = CreateWindow("MMTest", "MMTEST - Aufnahme", WS_OVERLAPPEDWINDOW,
                     40, 40, 300, 100, 0, 0, hi, 0);
    ShowWindow(h, SW_SHOWNORMAL);
    lf = _lcreat("MMTEST.TXT", 0);
    if (cmd && (cmd[0] == 'C' || cmd[0] == 'c')) {
        out("MMTEST - MCI cdaudio\r\n");
        t_cd(h);
    } else {
        out("MMTEST - Aufnahme in MMSYSTEM\r\n");
        t_wavein(h);
        t_mci(h);
    }
    wsprintf(buf, "Ende: %d Fehler\r\n", bad);
    out(buf);
    _lclose(lf);
    DestroyWindow(h);
    return 0;
}
