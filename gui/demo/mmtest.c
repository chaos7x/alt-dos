/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm MMTEST.EXE fuer die Aufnahme in MMSYSTEM
 * (docs/MULTIMEDIA.md Stufe 2): waveIn mit zwei Puffern und
 * Fensterrueckruf (MM_WIM_DATA), danach MCI waveaudio als Text
 * ("open new", "set", "record", "stop", "status", "save", "play").
 * MMTEST CD prueft stattdessen MCI cdaudio (Stufe 3) mit einer Audio-CD
 * aus drei Spuren zu je 8 s im ersten CD-Laufwerk, MMTEST AVI MCI
 * avivideo mit AVITEST.AVI (tools/mkavi.py) im aktuellen Verzeichnis;
 * MMTEST P DATEI spielt eine Datei nur ab (zum Ansehen), MMTEST I zeichnet
 * den MIDI-Eingang auf (erst Fenster-, dann Funktionsrueckruf, je bis zur
 * Meldung FEh bzw. 40 s; MMTEST M spielt je Kanal eine Note ueber den
 * Mapper; Daten tests/midi/midiin.txt).
 * Schreibt MMTEST.TXT ins aktuelle Verzeichnis (Zeilen "OK ..."/"FEHLER
 * ...") und beendet sich selbst. Ohne Laufzeitbibliothek wie HELLOW.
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

/* MCI avivideo (Stufe 4): AVITEST.AVI im aktuellen Verzeichnis, 160x120,
   90 Bilder zu 15/s mit Ton (tools/mkavi.py) */
static void t_avi(HWND h)
{
    char v[64];
    DWORD t;
    HWND w;
    res("open avi", mci("open AVITEST.AVI alias v", 0) == 0, 0);
    mci("capability v device type", v);
    res("device type", lstrcmp(v, "avivideo") == 0, 0);
    mci("capability v has video", v);
    res("has video", lstrcmp(v, "true") == 0, 0);
    mci("status v time format", v);
    res("Vorgabe frames", lstrcmp(v, "frames") == 0, 0);
    mci("status v length", v);
    res("Laenge 90", lstrcmp(v, "90") == 0, 0);
    mci("status v window handle", v);
    w = 0;
    { char *q; for (q = v; *q >= '0' && *q <= '9'; q++) w = w * 10 + (*q - '0'); }
    res("Fenster", w && IsWindow(w), (long)w);
    mci("where v source", v);
    res("Quelle 0 0 160 120", lstrcmp(v, "0 0 160 120") == 0, 0);
    mci("set v time format ms", 0);
    mci("status v length", v);
    res("Laenge 6000 ms", lstrcmp(v, "6000") == 0, 0);
    t = GetTickCount();
    res("play wait", mci("play v from 0 to 2000 wait", 0) == 0, 0);
    t = GetTickCount() - t;
    res("wait ~2 s", t >= 1500 && t < 4000, (long)t);
    res("Fenster sichtbar", IsWindowVisible(w), 0);
    mci("set v time format frames", 0);
    mci("status v position", v);
    res("Stelle 30", lstrcmp(v, "30") == 0, 0);
    res("seek 45", mci("seek v to 45", 0) == 0, 0);
    mci("status v position", v);
    res("Stelle 45", lstrcmp(v, "45") == 0, 0);
    res("step by 5", mci("step v by 5", 0) == 0, 0);
    mci("status v position", v);
    res("Stelle 50", lstrcmp(v, "50") == 0, 0);
    res("put destination", mci("put v destination at 0 0 320 240", 0) == 0, 0);
    mci("where v destination", v);
    res("Ziel 0 0 320 240", lstrcmp(v, "0 0 320 240") == 0, 0);
    mci("put v window at 20 20 320 240", 0);
    nfy = 0;
    t = GetTickCount();
    mciSendString("play v from 0 to 45 notify", v, sizeof(v), (UINT)h);
    pump(h, 1000);
    mci("status v mode", v);
    res("mode playing", lstrcmp(v, "playing") == 0, 0);
    while (!nfy && GetTickCount() - t < 12000)  /* 3 s Film; vergroessert
                                                   braucht der 386/40 in 16
                                                   Farben ~6 s (86Box)     */
        pump(h, 50);
    t = GetTickCount() - t;
    res("MM_MCINOTIFY", nfy == 1 && nfy_code == MCI_NOTIFY_SUCCESSFUL, nfy_code);
    res("notify nach 3 s oder spaeter", t >= 2500 && t < 12000, (long)t);
    res("play", mci("play v from 0", 0) == 0, 0);
    pump(h, 500);
    res("pause", mci("pause v", 0) == 0, 0);
    mci("status v mode", v);
    res("mode paused", lstrcmp(v, "paused") == 0, 0);
    res("resume", mci("resume v", 0) == 0, 0);
    pump(h, 500);
    res("stop", mci("stop v", 0) == 0, 0);
    mci("status v mode", v);
    res("mode stopped", lstrcmp(v, "stopped") == 0, 0);
    res("setaudio off", mci("setaudio v off", 0) == 0, 0);
    res("close", mci("close v", 0) == 0, 0);
    res("Fenster weg", !IsWindow(w), 0);
}

/* Cinepak (Stufe 4 Schritt 2): CVTEST.AVI (mkavi.py --cvid), 160x120,
   24 Bit, zwei Streifen, 90 Bilder mit Ton */
static void t_cvid(void)
{
    char v[64];
    DWORD t;
    res("open cvid", mci("open CVTEST.AVI alias c", 0) == 0, 0);
    mci("status c length", v);
    res("cvid Laenge 90", lstrcmp(v, "90") == 0, 0);
    mci("where c source", v);
    res("cvid Quelle 0 0 160 120", lstrcmp(v, "0 0 160 120") == 0, 0);
    t = GetTickCount();
    res("cvid play wait", mci("play c from 0 to 30 wait", 0) == 0, 0);
    t = GetTickCount() - t;
    res("cvid wait ~2 s", t >= 1500 && t < 9000, (long)t);  /* 386/40 16 Farben ~5,6 s */
    mci("status c position", v);
    res("cvid Stelle 30", lstrcmp(v, "30") == 0, 0);
    res("cvid seek 75", mci("seek c to 75", 0) == 0, 0);
    res("cvid close", mci("close c", 0) == 0, 0);
}

/* MSVIDEO (Video fuer Windows 1.1), eingebaut: DrawDib zeichnet ein
   8-Bit-DIB 4x2 (rot/blau) gestreckt auf 40x20, IC* findet nichts */
DWORD FAR PASCAL VideoForWindowsVersion(void);
WORD  FAR PASCAL DrawDibOpen(void);
BOOL  FAR PASCAL DrawDibClose(WORD h);
BOOL  FAR PASCAL DrawDibBegin(WORD h, HDC dc, int dxd, int dyd, LPBITMAPINFOHEADER bi,
                              int dxs, int dys, UINT fl);
BOOL  FAR PASCAL DrawDibDraw(WORD h, HDC dc, int xd, int yd, int dxd, int dyd,
                             LPBITMAPINFOHEADER bi, LPVOID bits, int xs, int ys,
                             int dxs, int dys, UINT fl);
BOOL  FAR PASCAL DrawDibEnd(WORD h);
HPALETTE FAR PASCAL DrawDibGetPalette(WORD h);
UINT  FAR PASCAL DrawDibRealize(WORD h, HDC dc, BOOL bg);
WORD  FAR PASCAL ICOpen(DWORD type, DWORD handler, UINT mode);
WORD  FAR PASCAL ICLocate(DWORD type, DWORD handler, LPBITMAPINFOHEADER in,
                          LPBITMAPINFOHEADER out, WORD fl);
static void t_vfw(HWND h)
{
    static struct { BITMAPINFOHEADER b; RGBQUAD c[2]; BYTE bits[8]; } d;
    WORD dd;
    HDC dc;
    COLORREF c0, c1;
    res("VideoForWindowsVersion 1.10", VideoForWindowsVersion() == 0x010AUL,
        (long)VideoForWindowsVersion());
    d.b.biSize = 40;
    d.b.biWidth = 4;
    d.b.biHeight = 2;
    d.b.biPlanes = 1;
    d.b.biBitCount = 8;
    d.b.biClrUsed = 2;
    d.c[0].rgbRed = 255;                /* 0 rot, 1 blau                 */
    d.c[1].rgbBlue = 255;
    d.bits[0] = d.bits[1] = 0;          /* untere Zeile: links rot ...   */
    d.bits[2] = d.bits[3] = 1;          /* ... rechts blau               */
    d.bits[4] = d.bits[5] = d.bits[6] = d.bits[7] = 1;  /* oben blau     */
    dd = DrawDibOpen();
    res("DrawDibOpen", dd != 0, (long)dd);
    dc = GetDC(h);
    res("DrawDibBegin", DrawDibBegin(dd, dc, 40, 20, &d.b, 4, 2, 0), 0);
    res("DrawDibDraw", DrawDibDraw(dd, dc, 0, 0, 40, 20, &d.b, d.bits, 0, 0, -1, -1, 0), 0);
    c0 = GetPixel(dc, 5, 15);           /* unten links: rot              */
    c1 = GetPixel(dc, 35, 5);           /* oben rechts: blau             */
    res("Punkt unten links rot", c0 == RGB(255, 0, 0), (long)c0);
    res("Punkt oben rechts blau", c1 == RGB(0, 0, 255), (long)c1);
    res("DrawDibGetPalette", DrawDibGetPalette(dd) != 0, 0);
    DrawDibRealize(dd, dc, FALSE);
    ReleaseDC(h, dc);
    res("ICOpen cvid -> 0", ICOpen(0x63646976UL, 0x64697663UL, 2) == 0, 0);
    res("ICLocate -> 0", ICLocate(0x63646976UL, 0, &d.b, 0, 2) == 0, 0);
    res("DrawDibEnd", DrawDibEnd(dd), 0);
    res("DrawDibClose", DrawDibClose(dd), 0);
}

/* MMTEST T: Zeit fuer StretchDIBits 160x120 1:1 mit 8 und 24 Bit
   (je 10 Aufrufe, Werte in ms; nur zum Messen, keine Pruefung) */
static void t_dibtime(HWND h)
{
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 40 + 1024 + 160L * 120 * 3);
    BYTE FAR *b = (BYTE FAR *)GlobalLock(g);
    BITMAPINFOHEADER FAR *bi = (BITMAPINFOHEADER FAR *)b;
    BYTE FAR *bits = b + 40 + 1024;
    HDC dc = GetDC(h);
    DWORD t;
    WORD i, k;
    char m[64];
    for (i = 0; i < 256; i++) {
        b[40 + i * 4] = (BYTE)(i * 7);
        b[41 + i * 4] = (BYTE)(i * 3);
        b[42 + i * 4] = (BYTE)i;
    }
    for (i = 0; i < 160 * 120 * 3U; i++)
        bits[i] = (BYTE)(i * 13 + (i >> 8));
    bi->biSize = 40;
    bi->biWidth = 160;
    bi->biHeight = 120;
    bi->biPlanes = 1;
    for (k = 8; k <= 24; k += 16) {
        bi->biBitCount = k;
        bi->biClrUsed = k == 8 ? 256 : 0;
        t = GetTickCount();
        for (i = 0; i < 10; i++)
            StretchDIBits(dc, 0, 0, 160, 120, 0, 0, 160, 120, bits,
                          (BITMAPINFO FAR *)bi, DIB_RGB_COLORS, SRCCOPY);
        t = GetTickCount() - t;
        wsprintf(m, "StretchDIBits %u Bit 10x", k);
        res(m, 1, (long)t);
    }
    ReleaseDC(h, dc);
    GlobalUnlock(g);
    GlobalFree(g);
}

/* MMTEST I: MIDI-Eingang. Jede Nachricht eine Zeile (Nachricht, Daten,
   bei Puffern Laenge und Bytes); FEh (Active Sensing) beendet die Runde */
static HMIDIIN hmi;
static MIDIHDR mh[2];
static char mb[2][16];
static DWORD mlog[256];                 /* Funktionsrueckruf: nur merken  */
static WORD mln, mtm[256];
static int mi_end;

static void mi_line(WORD msg, DWORD p)
{
    if (msg == MIM_LONGDATA || msg == MIM_LONGERROR) {
        MIDIHDR FAR *m = (MIDIHDR FAR *)p;
        WORD i;
        int n = wsprintf(buf, "%x lang %ld:", msg, m->dwBytesRecorded);
        for (i = 0; i < (WORD)m->dwBytesRecorded; i++)
            n += wsprintf(buf + n, " %02x", (WORD)(BYTE)m->lpData[i]);
        lstrcat(buf, "\r\n");
        out(buf);
        if (m->dwBytesRecorded)
            midiInAddBuffer(hmi, m, sizeof(MIDIHDR));
    } else {
        wsprintf(buf, "%x %06lx\r\n", msg, p);
        out(buf);
        if (msg == MIM_DATA && (BYTE)p == 0xFE)
            mi_end = 1;
    }
}
void FAR PASCAL __export MiProc(HMIDIIN h, UINT msg, DWORD inst, DWORD p1, DWORD p2)
{
    (void)h;
    if (inst == 4711 && mln < 256) {
        mtm[mln] = (WORD)p2;
        mlog[mln++] = msg == MIM_DATA ? p1 | 0xFF000000UL : (DWORD)msg;
    }
    if (msg == MIM_DATA && (BYTE)p1 == 0xFE)
        mi_end = 1;
}
static void t_midiin(HWND h)
{
    MIDIINCAPS c;
    MSG m;
    DWORD t;
    WORD i, last = 0;
    int mono = 1;
    res("midiInGetNumDevs", midiInGetNumDevs() == 1, midiInGetNumDevs());
    res("midiInGetDevCaps", midiInGetDevCaps(0, &c, sizeof(c)) == 0, 0);
    out(c.szPname);
    out("\r\n");
    res("Geraet 1 -> 2", midiInGetDevCaps(1, &c, sizeof(c)) == 2, 0);
    res("midiInOpen Fenster", midiInOpen(&hmi, 0, (DWORD)(WORD)h, 0, CALLBACK_WINDOW) == 0, hmi);
    {
        HMIDIIN h2;
        res("zweites Oeffnen -> 4", midiInOpen(&h2, 0, 0, 0, 0) == 4, 0);
    }
    for (i = 0; i < 2; i++) {
        mh[i].lpData = mb[i];
        mh[i].dwBufferLength = 16;
        mh[i].dwFlags = 0;
        if (!i)
            res("unvorbereitet -> 64", midiInAddBuffer(hmi, &mh[i], sizeof(MIDIHDR)) == 64, 0);
        res("Prepare/Add", !midiInPrepareHeader(hmi, &mh[i], sizeof(MIDIHDR)) &&
                           !midiInAddBuffer(hmi, &mh[i], sizeof(MIDIHDR)), 0);
    }
    res("midiInStart", midiInStart(hmi) == 0, 0);
    res("Close mit Puffern -> 65", midiInClose(hmi) == 65, 0);
    for (t = GetTickCount(), mi_end = 0; !mi_end && GetTickCount() - t < 40000UL; )
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            if (m.message >= MM_MIM_OPEN && m.message <= MM_MIM_LONGERROR)
                mi_line(m.message, m.lParam);
            DispatchMessage(&m);
        }
    res("midiInStop", midiInStop(hmi) == 0, 0);
    res("midiInReset", midiInReset(hmi) == 0, 0);
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
        if (m.message == MM_MIM_LONGDATA)
            mi_line(m.message, m.lParam);
    res("Unprepare", !midiInUnprepareHeader(hmi, &mh[0], sizeof(MIDIHDR)) &&
                     !midiInUnprepareHeader(hmi, &mh[1], sizeof(MIDIHDR)), 0);
    res("midiInClose", midiInClose(hmi) == 0, 0);

    /* zweite Runde neben einem Klang: beide am selben Interrupt */
    res("Klang dazu", sndPlaySound("SOUND.WAV", SND_ASYNC | SND_LOOP | SND_NODEFAULT), 0);
    res("midiInOpen Funktion", midiInOpen(&hmi, 0, (DWORD)(FARPROC)MiProc, 4711, CALLBACK_FUNCTION) == 0, hmi);
    midiInStart(hmi);
    for (t = GetTickCount(), mi_end = 0; !mi_end && GetTickCount() - t < 40000UL; )
        pump(h, 50);
    midiInStop(hmi);
    res("midiInClose", midiInClose(hmi) == 0, 0);
    sndPlaySound(0, 0);
    for (i = 0; i < mln; i++) {
        if (mlog[i] & 0xFF000000UL) {
            wsprintf(buf, "%06lx %u\r\n", mlog[i] & 0xFFFFFFUL, mtm[i]);
            if (mtm[i] < last)
                mono = 0;
            last = mtm[i];
        } else
            wsprintf(buf, "%lx\r\n", mlog[i]);
        out(buf);
    }
    res("Zeiten steigen", mono, mln);
}

/* MMTEST M: je Kanal Klang 12, Lautstaerke 100, Note 36 ueber den MIDI-
   Mapper (CTLMIDI, docs/MULTIMEDIA.md); was herauskommt, zeigt der Emulator */
static void t_mapper(HWND h)
{
    HMIDIOUT o;
    MIDIOUTCAPS c;
    UINT id = 99;
    DWORD i;
    res("midiOutGetDevCaps -1", midiOutGetDevCaps((UINT)-1, &c, sizeof(c)) == 0, c.wTechnology);
    res("midiOutOpen -1", midiOutOpen(&o, (UINT)-1, 0, 0, 0) == 0, o);
    res("midiOutGetID", midiOutGetID(o, &id) == 0 && id == (UINT)-1, id);
    for (i = 0; i < 16; i++) {
        midiOutShortMsg(o, 0x0CC0UL | i);
        midiOutShortMsg(o, 0x6407B0UL | i);
        midiOutShortMsg(o, 0x402490UL | i);
        pump(h, 100);
        midiOutShortMsg(o, 0x402480UL | i);
    }
    res("midiOutClose", midiOutClose(o) == 0, 0);
}

/* MMTEST P DATEI: Datei ueber MCI abspielen (ohne Pruefung, zum Ansehen) */
static void t_play(LPSTR f)
{
    char c[160];
    wsprintf(c, "open %s alias p", f);
    res(c, mci(c, 0) == 0, 0);
    res("play wait", mci("play p wait", 0) == 0, 0);
    mci("close p", 0);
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
    if (cmd && (cmd[0] == 'P' || cmd[0] == 'p') && cmd[1] == ' ') {
        out("MMTEST - abspielen\r\n");
        t_play(cmd + 2);
    } else if (cmd && (cmd[0] == 'I' || cmd[0] == 'i')) {
        out("MMTEST - MIDI-Eingang\r\n");
        t_midiin(h);
    } else if (cmd && (cmd[0] == 'M' || cmd[0] == 'm')) {
        out("MMTEST - MIDI-Mapper\r\n");
        t_mapper(h);
    } else if (cmd && (cmd[0] == 'V' || cmd[0] == 'v')) {
        out("MMTEST - MSVIDEO\r\n");
        t_vfw(h);
    } else if (cmd && (cmd[0] == 'T' || cmd[0] == 't')) {
        out("MMTEST - Zeit StretchDIBits\r\n");
        t_dibtime(h);
    } else if (cmd && (cmd[0] == 'A' || cmd[0] == 'a')) {
        out("MMTEST - MCI avivideo\r\n");
        t_avi(h);
        t_cvid();
    } else if (cmd && (cmd[0] == 'C' || cmd[0] == 'c')) {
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
