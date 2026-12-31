/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_MM.EXE: MMSYSTEM (docs/WIN16-TEST.md): mmio,
 * waveOut mit Kopf-Zustaenden und Meldungen, sndPlaySound, MIDI, Zeitgeber,
 * MCI als Text und als Befehl. Windows 3.1 braucht dafuer einen Tontreiber
 * (tests/durchsicht/README.md); 8 Bit bis 22 kHz kann jeder.
 * "/n" (Ziffer) auf der Befehlszeile: nur dieser Teil. Protokoll R_MM.LOG
 */
#include <windows.h>
#include <mmsystem.h>
#include "w16log.h"

#pragma disable_message(309)


static HWND hw;
static HINSTANCE inst;
static char s[260], t[260], dir[144];
static char ev[200];                    /* Folge der Meldungen               */
static WAVEHDR h1, h2;
static BYTE FAR *snd;                   /* 32 KB Stille mit etwas Ton        */

static void zap(void FAR *p, WORD n)
{
    BYTE FAR *q = (BYTE FAR *)p;
    while (n--)
        *q++ = 0;
}
static LPSTR pf(LPSTR o, LPCSTR f)      /* Pfad der Testdatei                */
{
    lstrcpy(o, dir);
    lstrcat(o, f);
    return o;
}
static void add(LPCSTR a)
{
    if (lstrlen(ev) < 180) {
        if (ev[0])
            lstrcat(ev, " ");
        lstrcat(ev, a);
    }
}
LRESULT CALLBACK __export wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char b[24];
    switch (m) {
    case MM_WOM_OPEN:  add("open"); return 0;
    case MM_WOM_CLOSE: add("close"); return 0;
    case MM_WOM_DONE:
        wsprintf(b, "done%d", (WAVEHDR FAR *)l == (WAVEHDR FAR *)&h1 ? 1 :
                 (WAVEHDR FAR *)l == (WAVEHDR FAR *)&h2 ? 2 : 0);
        add(b);
        return 0;
    case MM_MOM_OPEN:  add("mopen"); return 0;
    case MM_MOM_CLOSE: add("mclose"); return 0;
    case MM_MOM_DONE:  add("mdone"); return 0;
    case MM_MCINOTIFY:
        wsprintf(b, "notify%u", (WORD)w);
        add(b);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
static void pump(WORD ms)               /* Nachrichten abarbeiten            */
{
    MSG g;
    DWORD a = GetTickCount();
    do {
        while (PeekMessage(&g, NULL, 0, 0, PM_REMOVE))
            DispatchMessage(&g);
    } while (GetTickCount() - a < ms);
}
/* warten, bis die Folge so viele Worte hat */
static void wait_ev(LPCSTR last, WORD ms)
{
    MSG g;
    DWORD a = GetTickCount();
    do {
        while (PeekMessage(&g, NULL, 0, 0, PM_REMOVE))
            DispatchMessage(&g);
        if (lstrlen(ev) >= lstrlen(last) &&
            !lstrcmp(ev + lstrlen(ev) - lstrlen(last), last))
            return;
    } while (GetTickCount() - a < ms);
}

/* ---- Testdateien ---------------------------------------------------------- */
static void w4(HFILE f, DWORD v) { _lwrite(f, (LPCSTR)&v, 4); }
static void w2(HFILE f, WORD v) { _lwrite(f, (LPCSTR)&v, 2); }
static void mkwav(LPCSTR n, DWORD rate, WORD bits, WORD ch, WORD len)
{
    HFILE f = _lcreat(pf(t, n), 0);
    WORD al = ch * bits / 8, i;
    DWORD by = rate;
    for (i = 1; i < al; i++)
        by += rate;
    _lwrite(f, "RIFF", 4);
    w4(f, 36L + len + (len & 1));
    _lwrite(f, "WAVEfmt ", 8);
    w4(f, 16L);
    w2(f, 1);
    w2(f, ch);
    w4(f, rate);
    w4(f, by);
    w2(f, al);
    w2(f, bits);
    _lwrite(f, "data", 4);
    w4(f, (DWORD)len);
    _lwrite(f, (LPCSTR)snd, len + (len & 1));
    _lclose(f);
}
/* Format 0, eine Spur: Tempo 250000, vier Noten; Laenge 384 Takte */
static void mkmid(LPCSTR n, BYTE d1, BYTE d2)
{
    static const BYTE k[] = {
        'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96,
        'M','T','r','k', 0,0,0,46,
        0, 0xFF,0x51,3, 3,0xD0,0x90,
        0, 0xC0, 5,
        0, 0x90, 60, 64,  96, 0x80, 60, 0,
        0, 0x90, 62, 64,  96, 0x80, 62, 0,
        0, 0x90, 64, 64,  96, 0x80, 64, 0,
        0, 0x90, 65, 64,  96, 0x80, 65, 0,
        0, 0xFF, 0x2F, 0 };
    HFILE f = _lcreat(pf(t, n), 0);
    _lwrite(f, (LPCSTR)k, 12);
    _lwrite(f, (LPCSTR)&d1, 1);
    _lwrite(f, (LPCSTR)&d2, 1);
    _lwrite(f, (LPCSTR)k + 14, sizeof(k) - 14);
    _lclose(f);
}

/* ---- 1: mmio -------------------------------------------------------------- */
static void info(LPCSTR k, HMMIO h)
{
    MMIOINFO i;
    char b[80];
    zap(&i, sizeof(i));
    if (mmioGetInfo(h, &i, 0)) {
        lg_str(k, "(Fehler)");
        return;
    }
    wsprintf(b, "fl=%lX err=%u buf=%ld next=%ld rd=%ld wr=%ld off=%ld disk=%ld",
             i.dwFlags, i.wErrorRet, i.cchBuffer, i.pchNext ? (LONG)(WORD)((LPSTR)i.pchNext - (LPSTR)i.pchBuffer) : -1L,
             i.pchEndRead ? (LONG)(WORD)((LPSTR)i.pchEndRead - (LPSTR)i.pchBuffer) : -1L,
             i.pchEndWrite ? (LONG)(WORD)((LPSTR)i.pchEndWrite - (LPSTR)i.pchBuffer) : -1L,
             i.lBufOffset, i.lDiskOffset);
    lg_raw(k, b);
}
static void ck(LPCSTR k, WORD rc, MMCKINFO *c)
{
    char b[80];
    wsprintf(b, "rc=%u id=%lX size=%ld form=%lX off=%ld fl=%lX", rc, c->ckid, c->cksize, c->fccType,
             c->dwDataOffset, c->dwFlags);
    lg_raw(k, b);
}
static void teil1(void)
{
    HMMIO h;
    MMIOINFO i;
    MMCKINFO r, c, d;
    char b[64];
    static char mem[64];
    WORD e;
    HGLOBAL g;
    lg_group("mmio");
    lg_hex("fourcc", mmioStringToFOURCC("wave", 0));
    lg_hex("fourcc.gross", mmioStringToFOURCC("wave", MMIO_TOUPPER));
    lg_hex("fourcc.kurz", mmioStringToFOURCC("ab", 0));
    lg_hex("fourcc.lang", mmioStringToFOURCC("abcdef", 0));
    pf(s, "M1.RIF");
    OpenFile(s, (OFSTRUCT FAR *)t, OF_DELETE);
    lg_yes("open.fehlt", mmioOpen(s, NULL, MMIO_READ) != 0);
    zap(&i, sizeof(i));
    lg_yes("open.fehlt.info", mmioOpen(s, &i, MMIO_READ) != 0);
    lg_num("open.fehlt.err", i.wErrorRet);
    lg_num("exist.fehlt", (WORD)mmioOpen(s, NULL, MMIO_EXIST));
    lg_num("delete.fehlt", (WORD)mmioOpen(s, NULL, MMIO_DELETE));
    lstrcpy(t, "NIX.X");
    lg_num("parse", (WORD)mmioOpen(t, NULL, MMIO_PARSE));
    lg_yes("parse.voll", t[1] == ':' && lstrlen(t) > 5);
    h = mmioOpen(s, NULL, MMIO_CREATE | MMIO_READWRITE | MMIO_ALLOCBUF);
    lg_yes("create", h != 0);
    if (!h)
        return;
    info("neu", h);
    zap(&r, sizeof(r));
    r.fccType = mmioStringToFOURCC("TEST", 0);
    e = mmioCreateChunk(h, &r, MMIO_CREATERIFF);
    ck("riff", e, &r);
    zap(&c, sizeof(c));
    c.ckid = mmioStringToFOURCC("eins", 0);
    e = mmioCreateChunk(h, &c, 0);
    ck("eins", e, &c);
    lg_num("write", mmioWrite(h, "ABCDE", 5L));
    lg_num("ascend", mmioAscend(h, &c, 0));
    ck("eins.nach", 0, &c);
    zap(&c, sizeof(c));
    c.ckid = mmioStringToFOURCC("zwei", 0);
    c.cksize = 4;
    mmioCreateChunk(h, &c, 0);
    lg_num("write2", mmioWrite(h, "WXYZ", 4L));
    lg_num("ascend2", mmioAscend(h, &c, 0));
    zap(&d, sizeof(d));
    d.fccType = mmioStringToFOURCC("INFO", 0);
    e = mmioCreateChunk(h, &d, MMIO_CREATELIST);
    ck("liste", e, &d);
    zap(&c, sizeof(c));
    c.ckid = mmioStringToFOURCC("drei", 0);
    mmioCreateChunk(h, &c, 0);
    mmioWrite(h, "123", 3L);
    mmioAscend(h, &c, 0);
    lg_num("ascend.liste", mmioAscend(h, &d, 0));
    info("vor.riff", h);
    lg_num("ascend.riff", mmioAscend(h, &r, 0));
    ck("riff.nach", 0, &r);
    info("nach.riff", h);
    lg_num("tell", mmioSeek(h, 0L, SEEK_CUR));
    lg_num("close", mmioClose(h, 0));

    h = mmioOpen(s, NULL, MMIO_READ);
    info("ro", h);
    zap(b, sizeof(b));
    lg_num("read", mmioRead(h, b, 60L));
    lg_bytes("datei", (BYTE FAR *)b, 60);
    lg_num("read2", mmioRead(h, b, 60L));
    lg_num("read.ende", mmioRead(h, b, 60L));
    lg_num("write.ro", mmioWrite(h, b, 4L));
    lg_num("seek.ende", mmioSeek(h, -4L, SEEK_END));
    lg_num("seek.minus", mmioSeek(h, -4L, SEEK_SET));
    lg_num("seek.weit", mmioSeek(h, 1000L, SEEK_SET));
    lg_num("seek.0", mmioSeek(h, 0L, SEEK_SET));
    lg_num("setbuffer", mmioSetBuffer(h, NULL, 16L, 0));
    info("puffer16", h);
    zap(&r, sizeof(r));
    e = mmioDescend(h, &r, NULL, 0);
    ck("d.riff", e, &r);
    zap(&c, sizeof(c));
    c.ckid = mmioStringToFOURCC("zwei", 0);
    e = mmioDescend(h, &c, &r, MMIO_FINDCHUNK);
    ck("d.zwei", e, &c);
    lg_num("d.tell", mmioSeek(h, 0L, SEEK_CUR));
    mmioRead(h, b, 2L);
    lg_num("d.ascend", mmioAscend(h, &c, 0));
    lg_num("d.tell2", mmioSeek(h, 0L, SEEK_CUR));
    zap(&c, sizeof(c));
    c.fccType = mmioStringToFOURCC("INFO", 0);
    e = mmioDescend(h, &c, &r, MMIO_FINDLIST);
    ck("d.liste", e, &c);
    zap(&d, sizeof(d));
    d.ckid = mmioStringToFOURCC("nixx", 0);
    e = mmioDescend(h, &d, &c, MMIO_FINDCHUNK);
    ck("d.nixx", e, &d);
    lg_num("d.tell3", mmioSeek(h, 0L, SEEK_CUR));
    mmioSeek(h, 0L, SEEK_SET);
    zap(&c, sizeof(c));
    c.fccType = mmioStringToFOURCC("WAVE", 0);
    e = mmioDescend(h, &c, NULL, MMIO_FINDRIFF);
    ck("d.wave", e, &c);
    mmioSeek(h, 0L, SEEK_SET);
    zap(&i, sizeof(i));
    mmioGetInfo(h, &i, 0);
    lg_num("advance", mmioAdvance(h, &i, MMIO_READ));
    mmioSetInfo(h, &i, 0);
    info("advance.info", h);
    lg_num("setbuffer.0", mmioSetBuffer(h, NULL, 0L, 0));
    info("puffer0", h);
    lg_num("advance.ohne", mmioAdvance(h, NULL, MMIO_READ));
    lg_num("flush", mmioFlush(h, 0));
    lg_num("close2", mmioClose(h, 0));
    lg_num("close3", mmioClose(h, 0));
    lg_num("read.zu", mmioRead(h, b, 4L));
    lg_num("seek.zu", mmioSeek(h, 0L, SEEK_SET));

    lg_num("exist", mmioOpen(s, NULL, MMIO_EXIST) != 0);
    pf(t, "M2.RIF");
    OpenFile(t, (OFSTRUCT FAR *)ev, OF_DELETE);
    pf(t, "M2.RIF");
    ev[0] = 0;
    lg_num("rename", mmioRename(s, t, NULL, 0));
    lg_num("rename.fehlt", mmioRename(s, t, NULL, 0));
    lg_num("delete", (WORD)mmioOpen(t, NULL, MMIO_DELETE));
    lg_num("delete.weg", mmioOpen(t, NULL, MMIO_EXIST) != 0);

    /* Speicherdateien */
    zap(&i, sizeof(i));
    i.fccIOProc = FOURCC_MEM;
    i.pchBuffer = (HPSTR)(LPSTR)mem;
    i.cchBuffer = 16;
    h = mmioOpen(NULL, &i, MMIO_READWRITE);
    lg_yes("mem.open", h != 0);
    if (h) {
        info("mem", h);
        lg_num("mem.write", mmioWrite(h, "0123456789", 10L));
        info("mem.w", h);
        lg_num("mem.voll", mmioWrite(h, "0123456789", 10L));
        lg_num("mem.tell", mmioSeek(h, 0L, SEEK_CUR));
        lg_num("mem.ende", mmioSeek(h, 0L, SEEK_END));
        lg_num("mem.weit", mmioSeek(h, 40L, SEEK_SET));
        lg_num("mem.0", mmioSeek(h, 0L, SEEK_SET));
        zap(b, sizeof(b));
        lg_num("mem.read", mmioRead(h, b, 20L));
        lg_str("mem.inhalt", b);
        lg_num("mem.close", mmioClose(h, 0));
    }
    zap(&i, sizeof(i));                 /* wachsend                          */
    i.fccIOProc = FOURCC_MEM;
    i.adwInfo[0] = 32;
    h = mmioOpen(NULL, &i, MMIO_CREATE | MMIO_READWRITE);
    lg_yes("wachs.open", h != 0);
    if (h) {
        info("wachs", h);
        for (e = 0; e < 5; e++)
            mmioWrite(h, "0123456789", 10L);
        info("wachs.50", h);
        lg_num("wachs.ende", mmioSeek(h, 0L, SEEK_END));
        mmioSeek(h, 28L, SEEK_SET);
        zap(b, sizeof(b));
        lg_num("wachs.read", mmioRead(h, b, 8L));
        lg_str("wachs.inhalt", b);
        zap(&i, sizeof(i));
        mmioGetInfo(h, &i, 0);
        g = (HGLOBAL)LOWORD(GlobalHandle(HIWORD((DWORD)i.pchBuffer)));
        lg_yes("wachs.global", g != 0);
        lg_num("wachs.close", mmioClose(h, 0));
    }
}

/* ---- 2: waveOut ----------------------------------------------------------- */
static void fmt(PCMWAVEFORMAT *w, WORD tag, WORD ch, DWORD rate, WORD bits)
{
    w->wf.wFormatTag = tag;
    w->wf.nChannels = ch;
    w->wf.nSamplesPerSec = rate;
    w->wf.nBlockAlign = ch * bits / 8;
    w->wf.nAvgBytesPerSec = w->wf.nBlockAlign == 2 ? rate << 1 : w->wf.nBlockAlign == 4 ? rate << 2 : rate;
    w->wBitsPerSample = bits;
}
#define WQ(w) waveOutOpen(NULL, (UINT)WAVE_MAPPER, (LPWAVEFORMAT)&(w), 0L, 0L, WAVE_FORMAT_QUERY)
static void hdr(WAVEHDR *h, WORD n)
{
    zap(h, sizeof(*h));
    h->lpData = (LPSTR)snd;
    h->dwBufferLength = n;
}
static void pos(LPCSTR k, HWAVEOUT h, WORD ty)
{
    MMTIME m;
    char b[40];
    WORD e;
    zap(&m, sizeof(m));
    m.wType = ty;
    e = waveOutGetPosition(h, &m, sizeof(m));
    wsprintf(b, "rc=%u typ=%u wert=%ld", e, m.wType, m.u.ms);
    lg_raw(k, b);
}
static void teil2(void)
{
    PCMWAVEFORMAT w;
    WAVEOUTCAPS c;
    HWAVEOUT h, g;
    DWORD v;
    UINT id;
    WORD i, e;
    lg_group("waveOut");
    lg_yes("geraete", waveOutGetNumDevs() != 0);
    lg_num("caps.weg", waveOutGetDevCaps(99, &c, sizeof(c)));
    lg_num("caps.mapper", waveOutGetDevCaps((UINT)WAVE_MAPPER, &c, sizeof(c)));
    lg_num("caps", waveOutGetDevCaps(0, &c, sizeof(c)));
    lg_num("text.0", waveOutGetErrorText(0, s, sizeof(s)));
    lg_num("text.12", waveOutGetErrorText(12, s, sizeof(s)));
    lg_num("text.32", waveOutGetErrorText(32, s, sizeof(s)));
    lg_num("text.99", waveOutGetErrorText(99, s, sizeof(s)));
    lg_num("text.kurz", waveOutGetErrorText(2, s, 5));
    lg_num("text.kurz.n", lstrlen(s));
    fmt(&w, 1, 1, 11025, 8);
    lg_num("frage", WQ(w));
    lg_num("frage.weg", waveOutOpen(NULL, 99, (LPWAVEFORMAT)&w, 0L, 0L, WAVE_FORMAT_QUERY));
    lg_num("frage.leer", waveOutOpen(&h, (UINT)WAVE_MAPPER, NULL, 0L, 0L, WAVE_FORMAT_QUERY));
    fmt(&w, 1, 3, 11025, 8);
    lg_num("frage.3kanal", WQ(w));
    fmt(&w, 1, 1, 11025, 12);
    lg_num("frage.12bit", WQ(w));
    fmt(&w, 1, 0, 11025, 8);
    lg_num("frage.0kanal", WQ(w));
    fmt(&w, 2, 1, 11025, 8);
    lg_num("frage.adpcm", WQ(w));
    fmt(&w, 0x7777, 1, 11025, 8);
    lg_num("frage.fremd", WQ(w));
    fmt(&w, 1, 1, 11025, 8);
    w.wf.nBlockAlign = 2;
    lg_num("frage.align", WQ(w));
    fmt(&w, 1, 1, 11025, 8);
    w.wf.nAvgBytesPerSec = 5;
    lg_num("frage.avg", WQ(w));
    fmt(&w, 1, 1, 11025, 8);
    lg_num("open.fenster0", waveOutOpen(&h, 0, (LPWAVEFORMAT)&w, 0L, 0L, CALLBACK_WINDOW));
    waveOutClose(h);
    e = waveOutOpen(&h, 0, (LPWAVEFORMAT)&w, 0x1234L, 0L, CALLBACK_WINDOW);
    if (!e)
        waveOutClose(h);
    lg_num("open.fensterX", e);

    ev[0] = 0;
    h = 0;
    e = waveOutOpen(&h, 0, (LPWAVEFORMAT)&w, (DWORD)hw, 0L, CALLBACK_WINDOW);
    lg_num("open", e);
    if (e)
        return;
    lg_num("open.zwei", waveOutOpen(&g, 0, (LPWAVEFORMAT)&w, 0L, 0L, 0L));
    lg_num("frage.belegt", WQ(w));
    lg_num("getid", waveOutGetID(h, &id));
    lg_num("getid.id", id);
    lg_num("getid.weg", waveOutGetID((HWAVEOUT)0, &id));
    pos("pos.byte", h, TIME_BYTES);
    pos("pos.wert", h, TIME_SAMPLES);
    pos("pos.ms", h, TIME_MS);
    pos("pos.smpte", h, TIME_SMPTE);
    hdr(&h1, 2756);
    lg_num("write.roh", waveOutWrite(h, &h1, sizeof(h1)));
    lg_num("unprep.roh", waveOutUnprepareHeader(h, &h1, sizeof(h1)));
    lg_num("prep", waveOutPrepareHeader(h, &h1, sizeof(h1)));
    lg_hex("prep.fl", h1.dwFlags);
    lg_num("prep.zwei", waveOutPrepareHeader(h, &h1, sizeof(h1)));
    lg_num("pause", waveOutPause(h));
    lg_num("write", waveOutWrite(h, &h1, sizeof(h1)));
    lg_hex("write.fl", h1.dwFlags);
    lg_num("write.nochmal", waveOutWrite(h, &h1, sizeof(h1)));
    lg_num("unprep.spielt", waveOutUnprepareHeader(h, &h1, sizeof(h1)));
    lg_num("close.spielt", waveOutClose(h));
    pump(300);
    pos("pos.pause", h, TIME_BYTES);
    lg_raw("folge.pause", ev);
    lg_num("restart", waveOutRestart(h));
    wait_ev("done1", 3000);
    lg_raw("folge.done", ev);
    lg_hex("done.fl", h1.dwFlags);
    pos("pos.done", h, TIME_BYTES);
    pos("pos.done.wert", h, TIME_SAMPLES);
    /* zwei Puffer, dann Reset */
    ev[0] = 0;
    hdr(&h2, 11025);
    waveOutPrepareHeader(h, &h2, sizeof(h2));
    lg_num("write.b", waveOutWrite(h, &h2, sizeof(h2)));
    lg_num("write.c", waveOutWrite(h, &h1, sizeof(h1)));
    pump(100);
    lg_num("reset", waveOutReset(h));
    lg_hex("reset.fl2", h2.dwFlags);
    lg_hex("reset.fl1", h1.dwFlags);
    pump(100);
    lg_raw("folge.reset", ev);
    pos("pos.reset", h, TIME_BYTES);
    /* Schleifen */
    ev[0] = 0;
    h1.dwFlags = (h1.dwFlags & ~(DWORD)WHDR_DONE) | WHDR_BEGINLOOP | WHDR_ENDLOOP;
    h1.dwLoops = 3;
    lg_num("loop", waveOutWrite(h, &h1, sizeof(h1)));
    wait_ev("done1", 4000);
    lg_raw("folge.loop", ev);
    lg_hex("loop.fl", h1.dwFlags);
    pos("pos.loop", h, TIME_BYTES);
    lg_num("breakloop.ohne", waveOutBreakLoop(h));
    waveOutReset(h);
    h1.dwFlags &= ~(DWORD)WHDR_DONE;
    h1.dwLoops = 2;
    waveOutWrite(h, &h1, sizeof(h1));
    wait_ev("done1 done1", 4000);
    pos("pos.loop2", h, TIME_BYTES);
    waveOutReset(h);
    h1.dwFlags &= ~(DWORD)(WHDR_DONE | WHDR_BEGINLOOP | WHDR_ENDLOOP);
    h1.dwLoops = 0;
    /* leer, 1 Byte */
    ev[0] = 0;
    h1.dwBufferLength = 0;
    lg_num("write.0", waveOutWrite(h, &h1, sizeof(h1)));
    wait_ev("done1", 1500);
    lg_raw("folge.0", ev);
    waveOutReset(h);
    lg_num("unprep", waveOutUnprepareHeader(h, &h1, sizeof(h1)));
    lg_hex("unprep.fl", h1.dwFlags);
    lg_num("unprep.zwei", waveOutUnprepareHeader(h, &h1, sizeof(h1)));
    waveOutUnprepareHeader(h, &h2, sizeof(h2));
    lg_num("prep.null", waveOutPrepareHeader(h, NULL, sizeof(h1)));
    lg_num("prep.kurz", waveOutPrepareHeader(h, &h1, 8));
    ev[0] = 0;
    lg_num("close", waveOutClose(h));
    pump(50);
    lg_raw("folge.close", ev);
    lg_num("close.zu", waveOutClose(h));
    lg_num("write.zu", waveOutWrite(h, &h1, sizeof(h1)));
    lg_num("reset.zu", waveOutReset(h));
    lg_num("volume.weg", waveOutGetVolume(99, &v));
    lg_num("volume.0", waveOutSetVolume(99, 0L));
    for (i = 0; i < 1; i++)
        lg_num("in.caps.weg", waveInGetDevCaps(99, (LPWAVEINCAPS)&c, sizeof(WAVEINCAPS)));
    lg_num("in.open.leer", waveInOpen((LPHWAVEIN)&g, 0, NULL, 0L, 0L, 0L));
    lg_num("in.start.zu", waveInStart((HWAVEIN)0));
}

/* ---- 3: sndPlaySound ------------------------------------------------------ */
static WORD dauer;                      /* in Zehntelsekunden, gerundet      */
static int sp(LPCSTR n, WORD fl)
{
    DWORD a = GetTickCount();
    int r = sndPlaySound(n, fl);
    dauer = (WORD)(GetTickCount() - a);
    return r;
}
static void lang(LPCSTR k, WORD von, WORD bis)
{
    lg_str(k, dauer < von ? "zu kurz" : dauer > bis ? "zu lang" : "passt");
}
static int frei(void)                   /* Geraet frei?                      */
{
    PCMWAVEFORMAT w;
    HWAVEOUT h;
    WORD e;
    fmt(&w, 1, 1, 11025, 8);
    e = waveOutOpen(&h, 0, (LPWAVEFORMAT)&w, 0L, 0L, 0L);
    if (!e)
        waveOutClose(h);
    return !e;
}
static void teil3(void)
{
    PCMWAVEFORMAT w;
    HWAVEOUT h;
    HGLOBAL g;
    BYTE FAR *p;
    HFILE f;
    WORD n;
    lg_group("snd");
    lg_num("sync", sp(pf(s, "T8.WAV"), SND_SYNC));
    lang("sync.zeit", 350, 1400);
    lg_num("async", sp(pf(s, "T8.WAV"), SND_ASYNC));
    lang("async.zeit", 0, 300);
    lg_yes("async.frei", frei());
    lg_num("nostop", sp(pf(s, "T8.WAV"), SND_ASYNC | SND_NOSTOP));
    lg_num("null", sp(NULL, 0));
    lg_yes("null.frei", frei());
    lg_num("fehlt", sp(pf(s, "NIX.WAV"), SND_ASYNC | SND_NODEFAULT));
    lg_num("fehlt.def", sp(pf(s, "NIX.WAV"), SND_ASYNC));
    sndPlaySound(NULL, 0);
    pump(300);
    lg_num("alias.fehlt", sp("GibtEsNicht", SND_ASYNC | SND_NODEFAULT));
    WriteProfileString("sounds", "RmmLeer", ",Leer");
    WriteProfileString("sounds", "RmmTon", pf(s, "T8.WAV,Ton"));
    lg_num("alias.leer", sp("RmmLeer", SND_ASYNC | SND_NODEFAULT));
    lg_num("alias.leer.def", sp("RmmLeer", SND_ASYNC));
    sndPlaySound(NULL, 0);
    lg_num("alias.ton", sp("RmmTon", SND_SYNC));
    lang("alias.zeit", 350, 1400);
    WriteProfileString("sounds", "RmmLeer", NULL);
    WriteProfileString("sounds", "RmmTon", NULL);
    lg_num("ungerade", sp(pf(s, "TU.WAV"), SND_SYNC));
    lang("ungerade.zeit", 100, 1400);
    f = _lcreat(pf(s, "KAPUTT.WAV"), 0);
    _lwrite(f, "RIFFxxxxWAVE", 12);
    _lclose(f);
    lg_num("kaputt", sp(s, SND_SYNC | SND_NODEFAULT));
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, 8000L);
    p = (BYTE FAR *)GlobalLock(g);
    f = _lopen(pf(s, "T8.WAV"), 0);
    n = _lread(f, (LPSTR)p, 8000);
    _lclose(f);
    lg_num("mem.gelesen", n);
    lg_num("mem", sp((LPCSTR)p, SND_SYNC | SND_MEMORY));
    lang("mem.zeit", 350, 1400);
    p[0] = 'X';
    lg_num("mem.kaputt", sp((LPCSTR)p, SND_SYNC | SND_MEMORY | SND_NODEFAULT));
    GlobalUnlock(g);
    GlobalFree(g);
    lg_num("mem.null", sp(NULL, SND_MEMORY));
    fmt(&w, 1, 1, 11025, 8);
    waveOutOpen(&h, 0, (LPWAVEFORMAT)&w, 0L, 0L, 0L);
    lg_num("belegt", sp(pf(s, "T8.WAV"), SND_ASYNC));
    lg_num("belegt.sync", sp(pf(s, "T8.WAV"), SND_SYNC));
    lang("belegt.zeit", 0, 300);
    waveOutClose(h);
    lg_num("loop", sp(pf(s, "T8.WAV"), SND_ASYNC | SND_LOOP));
    pump(900);
    lg_yes("loop.frei", frei());
    lg_num("loop.stop", sp(NULL, 0));
    lg_yes("loop.aus", frei());
}

/* ---- 4: MIDI -------------------------------------------------------------- */
static void teil4(void)
{
    HMIDIOUT h, g;
    MIDIHDR m;
    MIDIOUTCAPS c;
    static BYTE d[8] = { 0xF0, 0x7E, 0x7F, 9, 1, 0xF7 };
    UINT id;
    WORD e;
    lg_group("midi");
    lg_yes("geraete", midiOutGetNumDevs() != 0);
    lg_num("caps.weg", midiOutGetDevCaps(99, &c, sizeof(c)));
    lg_num("caps.mapper", midiOutGetDevCaps((UINT)MIDI_MAPPER, &c, sizeof(c)));
    lg_num("text.64", midiOutGetErrorText(64, s, sizeof(s)));
    lg_num("text.32", midiOutGetErrorText(32, s, sizeof(s)));
    lg_num("text.99", midiOutGetErrorText(99, s, sizeof(s)));
    lg_num("open.weg", midiOutOpen(&h, 99, 0L, 0L, 0L));
    ev[0] = 0;
    e = midiOutOpen(&h, 0, (DWORD)hw, 0L, CALLBACK_WINDOW);
    lg_num("open", e);
    if (e)
        return;
    lg_num("open.zwei", midiOutOpen(&g, 0, 0L, 0L, 0L));
    lg_num("getid", midiOutGetID(h, &id));
    lg_num("kurz", midiOutShortMsg(h, 0x00403C90L));
    lg_num("kurz.lauf", midiOutShortMsg(h, 0x0000003CL));
    zap(&m, sizeof(m));
    m.lpData = (LPSTR)d;
    m.dwBufferLength = 6;
    lg_num("lang.roh", midiOutLongMsg(h, &m, sizeof(m)));
    lg_num("prep", midiOutPrepareHeader(h, &m, sizeof(m)));
    lg_hex("prep.fl", m.dwFlags);
    lg_num("lang", midiOutLongMsg(h, &m, sizeof(m)));
    pump(100);
    lg_hex("lang.fl", m.dwFlags);
    lg_num("unprep", midiOutUnprepareHeader(h, &m, sizeof(m)));
    lg_hex("unprep.fl", m.dwFlags);
    lg_num("reset", midiOutReset(h));
    lg_num("close", midiOutClose(h));
    pump(50);
    lg_raw("folge", ev);
    lg_num("close.zu", midiOutClose(h));
    lg_num("kurz.zu", midiOutShortMsg(h, 0x00403C90L));
    lg_num("in.caps.weg", midiInGetDevCaps(99, (LPMIDIINCAPS)&c, sizeof(MIDIINCAPS)));
    lg_num("in.open.weg", midiInOpen((LPHMIDIIN)&h, 99, 0L, 0L, 0L));
    lg_num("in.start.zu", midiInStart((HMIDIIN)0));
}

/* ---- 5: Zeitgeber --------------------------------------------------------- */
static WORD tn;
void CALLBACK __export tick(UINT id, UINT m, DWORD u, DWORD a, DWORD b)
{                                       /* im Interrupt: DS ist fremd        */
    (void)id; (void)m; (void)a; (void)b;
    if (u)
        ++*(WORD FAR *)u;
}
static void teil5(void)
{
    TIMECAPS c;
    MMTIME m;
    WORD id, i;
    DWORD a;
    LPTIMECALLBACK tk;
    lg_group("time");
    lg_num("caps", timeGetDevCaps(&c, sizeof(c)));
    lg_num("caps.kurz", timeGetDevCaps(&c, 2));
    lg_num("begin.0", timeBeginPeriod(0));
    lg_num("begin.5", timeBeginPeriod(5));
    lg_num("end.5", timeEndPeriod(5));
    lg_num("end.nochmal", timeEndPeriod(5));
    lg_num("end.0", timeEndPeriod(0));
    lg_num("begin.gross", timeBeginPeriod(0xFFFF));
    timeEndPeriod(0xFFFF);
    zap(&m, sizeof(m));
    m.wType = TIME_BYTES;
    i = timeGetSystemTime(&m, sizeof(m));
    a = m.u.ms - timeGetTime() + 100;
    lg_num("systime", i);
    lg_num("systime.typ", m.wType);
    lg_yes("systime.nah", a < 200);
    tk = (LPTIMECALLBACK)MakeProcInstance((FARPROC)tick, inst);
    GlobalPageLock((HGLOBAL)HIWORD((DWORD)(FARPROC)tick));
    lg_num("set.0", timeSetEvent(0, 0, tk, 0L, TIME_ONESHOT));
    lg_num("set.gross", timeSetEvent(0xFFFF, 0, tk, 0L, TIME_ONESHOT));
    lg_num("kill.weg", timeKillEvent(0x7777));
    timeBeginPeriod(10);
    id = timeSetEvent(50, 10, tk, (DWORD)(WORD FAR *)&tn, TIME_ONESHOT);
    lg_yes("oneshot", id != 0);
    pump(400);
    lg_num("oneshot.zahl", tn);
    lg_num("oneshot.kill", timeKillEvent(id));
    for (i = 0; i < 2; i++) {
        WORD per = i ? 25 : 50;
        tn = 0;
        a = timeGetTime();
        id = timeSetEvent(per, 5, tk, (DWORD)(WORD FAR *)&tn, TIME_PERIODIC);
        while (timeGetTime() - a < 2000)
            pump(1);
        lg_num(i ? "periodic25.kill" : "periodic50.kill", timeKillEvent(id));
        lg_str(i ? "periodic25" : "periodic50", tn < (i ? 76 : 38) ? "zu selten" : tn > (i ? 84 : 42) ? "zu oft" : "passt");
        lg_env(i ? "zahl25" : "zahl50", tn);
    }
    timeEndPeriod(10);
    GlobalPageUnlock((HGLOBAL)HIWORD((DWORD)(FARPROC)tick));
    FreeProcInstance((FARPROC)tk);
}

/* ---- 6, 7: MCI als Text --------------------------------------------------- */
static void m(LPCSTR k, LPCSTR c)       /* {D} = Verzeichnis                 */
{
    static char o[128], b[200];
    LPSTR q = t;
    DWORD e;
    for (; *c; c++)
        if (*c == '#') {
            lstrcpy(q, dir);
            q += lstrlen(q);
        } else
            *q++ = *c;
    *q = 0;
    lstrcpy(o, "~");
    e = mciSendString(t, o, sizeof(o), hw);
    wsprintf(b, "rc=%lu [%s]", e, (LPSTR)o);
    if (*k)
        lg_raw(k, b);
}
static void teil6(void)
{
    lg_group("mci");
    m("leer", "");
    m("unsinn", "gibtsnicht");
    m("unsinn2", "gibtsnicht a");
    m("nur.verb", "play");
    m("play.fehlt", "play a");
    m("open.fehlt", "open #NIX.WAV alias a");
    m("open.geraet", "open gibtsnicht alias a");
    m("open.endung", "open #M.XYZ alias a");
    m("open.ohne", "open");
    m("open", "open #T8.WAV alias a");
    m("open.doppelt", "open #T8.WAV alias a");
    m("open.wieder", "open #T8.WAV alias b");
    m("open.alias2", "open #TU.WAV alias a");
    m("mode", "status a mode");
    m("mode.name", "status #T8.WAV mode");
    m("ready", "status a ready");
    m("laenge", "status a length");
    m("stelle", "status a position");
    m("start", "status a start position");
    m("spuren", "status a number of tracks");
    m("spur", "status a current track");
    m("laenge.spur1", "status a length track 1");
    m("laenge.spur2", "status a length track 2");
    m("media", "status a media present");
    m("zeitformat", "status a time format");
    m("kanaele", "status a channels");
    m("bits", "status a bitspersample");
    m("bytes", "status a bytespersec");
    m("align", "status a alignment");
    m("rate", "status a samplespersec");
    m("tag", "status a format tag");
    m("eingang", "status a input");
    m("ausgang", "status a output");
    m("pegel", "status a foo");
    m("status.ohne", "status a");
    m("zwei", "status a mode length");
    m("set.bytes", "set a time format bytes");
    m("laenge.b", "status a length");
    m("zeitformat.b", "status a time format");
    m("set.samples", "set a time format samples");
    m("laenge.s", "status a length");
    m("zeitformat.s", "status a time format");
    m("set.tmsf", "set a time format tmsf");
    m("set.msf", "set a time format msf");
    m("set.frames", "set a time format frames");
    m("set.unsinn", "set a time format xyz");
    m("set.ms", "set a time format milliseconds");
    m("set.ms2", "set a time format ms");
    m("set.audio", "set a audio all off");
    m("set.audio.an", "set a audio all on");
    m("set.audio.links", "set a audio left on");
    m("set.tuer", "set a door open");
    m("set.leer", "set a");
    m("cap.play", "capability a can play");
    m("cap.record", "capability a can record");
    m("cap.save", "capability a can save");
    m("cap.eject", "capability a can eject");
    m("cap.typ", "capability a device type");
    m("cap.audio", "capability a has audio");
    m("cap.video", "capability a has video");
    m("cap.files", "capability a uses files");
    m("cap.compound", "capability a compound device");
    m("cap.unsinn", "capability a xyz");
    m("info.file", "info a file");
    m("info.leer", "info a");
    m("info.input", "info a input");
    m("sys.quantity", "sysinfo waveaudio quantity");
    m("sys.offen", "sysinfo waveaudio quantity open");
    m("sys.alle", "sysinfo all quantity open");
    m("sys.name", "sysinfo waveaudio name 1 open");
    m("sys.name2", "sysinfo waveaudio name 2 open");
    m("sys.unsinn", "sysinfo waveaudio");
    m("seek.ende", "seek a to end");
    m("stelle.ende", "status a position");
    m("seek.start", "seek a to start");
    m("seek.100", "seek a to 100 wait");
    m("stelle.100", "status a position");
    m("seek.weit", "seek a to 99999");
    m("seek.leer", "seek a");
    m("seek.unsinn", "seek a to abc");
    m("play.weit", "play a from 99999");
    m("play.verkehrt", "play a from 300 to 100");
    m("play.zahl", "play a from abc");
    m("play.wort", "play a schnell");
    m("play.wait", "play a from 0 to 200 wait");
    m("mode.wait", "status a mode");
    m("stelle.wait", "status a position");
    m("play.wait2", "play a wait");
    m("stelle.wait2", "status a position");
    m("play", "play a from 0");
    m("mode.play", "status a mode");
    m("pause", "pause a");
    m("mode.pause", "status a mode");
    m("pause2", "pause a");
    m("resume", "resume a");
    m("mode.resume", "status a mode");
    m("stop", "stop a");
    m("mode.stop", "status a mode");
    m("stop2", "stop a");
    m("pause.stop", "pause a");
    m("resume.stop", "resume a");
    m("step", "step a");
    m("delete", "delete a from 100 to 200");
    m("save.leer", "save a");
    m("load", "load a #TU.WAV");
    m("cue", "cue a output");
    m("cue.leer", "cue a");
    m("window", "window a state hide");
    m("record", "record a to 10");
    m("notify", "stop a notify");
    m("close", "close a");
    m("close2", "close a");
    m("break", "break a on 5");
    m("quoted", "open \"#T8.WAV\" alias \"mein\"");
    m("quoted.mode", "status mein mode");
    m("quoted.close", "close mein");
    m("gross", "OPEN #t8.wav ALIAS Abc");
    m("gross.mode", "STATUS aBC MODE");
    m("gross.close", "CLOSE abc");
    m("typ", "open #T8.WAV type waveaudio alias c");
    m("typ.close", "close c");
    m("typ.falsch", "open #T8.WAV type sequencer alias c");
    m("typ.falsch.close", "close c");
    m("typ.fremd", "open #T8.WAV type xyz alias c");
    m("bang", "open waveaudio!#T8.WAV alias d");
    m("bang.laenge", "status d length");
    m("bang.close", "close d");
    m("geraet", "open waveaudio");
    m("geraet.mode", "status waveaudio mode");
    m("geraet.laenge", "status waveaudio length");
    m("geraet.play", "play waveaudio");
    m("geraet.zwei", "open waveaudio alias e");
    m("geraet.zwei.close", "close e");
    m("geraet.close", "close waveaudio");
    m("new.ohne", "open new alias f");
    m("new", "open new type waveaudio alias f");
    m("new.laenge", "status f length");
    m("new.mode", "status f mode");
    m("new.play", "play f wait");
    m("new.rate", "status f samplespersec");
    m("new.set", "set f samplespersec 11025");
    m("new.save", "save f");
    m("new.close", "close f");
    m("cap.zu", "capability waveaudio can play");
    m("status.zu", "status waveaudio mode");
    m("auto.status", "status #T8.WAV length");
    m("auto.danach", "open #T8.WAV alias g");
    m("auto.danach.close", "close g");
    m("auto.play", "play #T8.WAV wait");
    m("auto.play.danach", "open #T8.WAV alias g");
    m("auto.play.close", "close g");
    m("shared", "open #T8.WAV alias h shareable");
    m("shared.2", "open #T8.WAV alias i shareable");
    m("shared.closei", "close i");
    m("shared.closeh", "close h");
    m("", "open #T8.WAV alias j");
    m("all.play", "play all");
    m("all.close", "close all");
    m("all.danach", "status j mode");
    m("all.leer", "close all");
    lg_yes("text.263", mciGetErrorString(263, s, sizeof(s)));
    lg_yes("text.0", mciGetErrorString(0, s, sizeof(s)));
    lg_yes("text.1", mciGetErrorString(1, s, sizeof(s)));
    lg_yes("text.999", mciGetErrorString(999, s, sizeof(s)));
    lg_num("id.fehlt", mciGetDeviceID("nix"));
}
static void teil7(void)
{
    lg_group("seq");
    m("open", "open #L.MID alias a");
    m("mode", "status a mode");
    m("laenge", "status a length");
    m("zeitformat", "status a time format");
    m("tempo", "status a tempo");
    m("division", "status a division type");
    m("spuren", "status a number of tracks");
    m("spur1", "status a length track 1");
    m("port", "status a port");
    m("slave", "status a slave");
    m("master", "status a master");
    m("offset", "status a offset");
    m("cap.typ", "capability a device type");
    m("cap.record", "capability a can record");
    m("cap.save", "capability a can save");
    m("cap.compound", "capability a compound device");
    m("info", "info a file");
    m("set.ms", "set a time format milliseconds");
    m("laenge.ms", "status a length");
    m("zeitformat.ms", "status a time format");
    m("set.song", "set a time format song pointer");
    m("laenge.song", "status a length");
    m("zeitformat.song", "status a time format");
    m("set.smpte", "set a time format smpte 25");
    m("set.bytes", "set a time format bytes");
    m("set.tempo", "set a tempo 120");
    m("tempo2", "status a tempo");
    m("", "set a time format milliseconds");
    m("laenge.tempo", "status a length");
    m("", "set a tempo 240");
    m("seek.ende", "seek a to end");
    m("stelle.ende", "status a position");
    m("seek.start", "seek a to start");
    m("stelle.start", "status a position");
    m("seek.500", "seek a to 500");
    m("stelle.500", "status a position");
    m("seek.weit", "seek a to 99999");
    m("play.verkehrt", "play a from 300 to 100");
    m("play.wait", "play a from 0 wait");
    m("stelle.wait", "status a position");
    m("mode.wait", "status a mode");
    m("play", "play a from 0");
    m("mode.play", "status a mode");
    m("pause", "pause a");
    m("mode.pause", "status a mode");
    m("resume", "resume a");
    m("play2", "play a");
    m("stop", "stop a");
    m("mode.stop", "status a mode");
    m("close", "close a");
    m("smpte", "open #S.MID alias s");
    m("smpte.division", "status s division type");
    m("smpte.tempo", "status s tempo");
    m("smpte.zeitformat", "status s time format");
    m("smpte.laenge", "status s length");
    m("smpte.close", "close s");
    {                                   /* auch ohne Teil 3 vorhanden     */
        HFILE f = _lcreat(pf(s, "KAPUTT.WAV"), 0);
        _lwrite(f, "RIFFxxxxWAVE", 12);
        _lclose(f);
    }
    m("smf", "open #KAPUTT.WAV type sequencer alias k");
    m("smf.close", "close k");
}

/* ---- 8: MCI als Befehl ---------------------------------------------------- */
static void ce(LPCSTR k, DWORD e)
{
    char b[40];
    wsprintf(b, "%u hoch=%d", LOWORD(e), HIWORD(e) != 0);
    lg_raw(k, b);
}
static void teil8(void)
{
    MCI_OPEN_PARMS o;
    MCI_GENERIC_PARMS g;
    MCI_PLAY_PARMS p;
    MCI_STATUS_PARMS st;
    MCI_GETDEVCAPS_PARMS c;
    MCI_INFO_PARMS in;
    WORD id;
    DWORD e;
    lg_group("cmd");
    ce("weg", mciSendCommand(99, MCI_PLAY, 0L, 0L));
    zap(&o, sizeof(o));
    o.lpstrDeviceType = "gibtsnicht";
    ce("open.geraet", mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE, (DWORD)(LPVOID)&o));
    ce("open.null", mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE, 0L));
    ce("open.leer", mciSendCommand(0, MCI_OPEN, 0L, (DWORD)(LPVOID)&o));
    zap(&o, sizeof(o));
    o.lpstrDeviceType = (LPCSTR)MCI_DEVTYPE_WAVEFORM_AUDIO;
    o.lpstrElementName = pf(s, "T8.WAV");
    e = mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE | MCI_OPEN_TYPE_ID | MCI_OPEN_ELEMENT | MCI_WAIT,
                       (DWORD)(LPVOID)&o);
    ce("open", e);
    id = o.wDeviceID;
    if (e)
        return;
    lg_yes("id.name", mciGetDeviceID(s) == id);
    lg_yes("creator", mciGetCreatorTask(id) == GetCurrentTask());
    zap(&st, sizeof(st));
    st.dwItem = MCI_STATUS_LENGTH;
    e = mciSendCommand(id, MCI_STATUS, MCI_STATUS_ITEM, (DWORD)(LPVOID)&st);
    ce("length", e);
    lg_num("length.wert", st.dwReturn);
    st.dwItem = MCI_STATUS_MODE;
    e = mciSendCommand(id, MCI_STATUS, MCI_STATUS_ITEM, (DWORD)(LPVOID)&st);
    ce("mode", e);
    lg_num("mode.wert", st.dwReturn);
    st.dwItem = 0x7777;
    ce("status.fremd", mciSendCommand(id, MCI_STATUS, MCI_STATUS_ITEM, (DWORD)(LPVOID)&st));
    ce("status.ohne", mciSendCommand(id, MCI_STATUS, 0L, (DWORD)(LPVOID)&st));
    ce("status.null", mciSendCommand(id, MCI_STATUS, MCI_STATUS_ITEM, 0L));
    zap(&c, sizeof(c));
    c.dwItem = MCI_GETDEVCAPS_DEVICE_TYPE;
    ce("caps", mciSendCommand(id, MCI_GETDEVCAPS, MCI_GETDEVCAPS_ITEM, (DWORD)(LPVOID)&c));
    lg_num("caps.wert", c.dwReturn);
    zap(&in, sizeof(in));
    in.lpstrReturn = t;
    in.dwRetSize = 5;
    e = mciSendCommand(id, MCI_INFO, MCI_INFO_FILE, (DWORD)(LPVOID)&in);
    ce("info.kurz", e);
    lg_num("info.kurz.n", lstrlen(t));
    in.dwRetSize = sizeof(t);
    ce("info", mciSendCommand(id, MCI_INFO, MCI_INFO_FILE, (DWORD)(LPVOID)&in));
    lg_yes("info.gleich", !lstrcmpi(s, t));
    /* Meldungen; was Teil 5 bis 7 noch eingereiht haben, faellt weg */
    pump(50);
    ev[0] = 0;
    zap(&p, sizeof(p));
    p.dwCallback = (DWORD)hw;
    ce("play", mciSendCommand(id, MCI_PLAY, MCI_NOTIFY, (DWORD)(LPVOID)&p));
    wait_ev("notify1", 3000);
    lg_raw("notify.ende", ev);
    ev[0] = 0;
    p.dwFrom = 0;
    mciSendCommand(id, MCI_PLAY, MCI_NOTIFY | MCI_FROM, (DWORD)(LPVOID)&p);
    pump(100);
    mciSendCommand(id, MCI_PLAY, MCI_NOTIFY | MCI_FROM, (DWORD)(LPVOID)&p);
    pump(100);
    lg_raw("notify.neu", ev);
    zap(&g, sizeof(g));
    mciSendCommand(id, MCI_STOP, 0L, (DWORD)(LPVOID)&g);
    pump(100);
    lg_raw("notify.stop", ev);
    ev[0] = 0;
    mciSendCommand(id, MCI_PLAY, MCI_NOTIFY | MCI_FROM, (DWORD)(LPVOID)&p);
    g.dwCallback = (DWORD)hw;
    mciSendCommand(id, MCI_PAUSE, MCI_NOTIFY, (DWORD)(LPVOID)&g);
    pump(100);
    lg_raw("notify.pause", ev);
    ce("resume", mciSendCommand(id, MCI_RESUME, 0L, (DWORD)(LPVOID)&g));
    mciSendCommand(id, MCI_PLAY, 0L, (DWORD)(LPVOID)&p);
    pump(900);
    lg_raw("notify.weiter", ev);
    ev[0] = 0;
    mciSendCommand(id, MCI_PLAY, MCI_NOTIFY | MCI_FROM, (DWORD)(LPVOID)&p);
    pump(100);
    ce("close", mciSendCommand(id, MCI_CLOSE, 0L, (DWORD)(LPVOID)&g));
    pump(100);
    lg_raw("notify.close", ev);
    ce("close.zu", mciSendCommand(id, MCI_CLOSE, 0L, (DWORD)(LPVOID)&g));
    ce("caps.zu", mciSendCommand(0, MCI_GETDEVCAPS, MCI_GETDEVCAPS_ITEM, (DWORD)(LPVOID)&c));
    ev[0] = 0;
    lg_num("text.notify", LOWORD(mciSendString("play R_MMNIX.WAV notify", t, 100, hw)));
    pump(100);
    lg_raw("text.notify.folge", ev);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static void (*const teil[])(void) = { teil1, teil2, teil3, teil4, teil5, teil6, teil7, teil8 };
    WNDCLASS wc;
    HGLOBAL g;
    int nur = 0, i;
    WORD k;
    (void)hp; (void)show;
    inst = hi;
    for (; *cmd; cmd++)
        if (*cmd == '/' && cmd[1] >= '1' && cmd[1] <= '8')
            nur = cmd[1] - '0';
    lg_open(hi, "R_MM");
    lg_dir(dir, "");
    zap(&wc, sizeof(wc));
    wc.lpfnWndProc = wp;
    wc.hInstance = hi;
    wc.lpszClassName = "RmmKlasse";
    RegisterClass(&wc);
    hw = CreateWindow("RmmKlasse", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, hi, NULL);
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, 32768L);
    snd = (BYTE FAR *)GlobalLock(g);
    for (k = 0; k < 32768U; k++)
        snd[k] = (BYTE)(k & 16 ? 0x88 : 0x78);
    mkwav("T8.WAV", 11025L, 8, 1, 5513);        /* rund 0,5 s                */
    mkwav("TU.WAV", 11025L, 8, 2, 5513);        /* ungerade in Stereo        */
    mkmid("L.MID", 0, 96);
    mkmid("S.MID", 0xE7, 4);
    lg_yes("fenster", hw != 0);
    sndPlaySound(NULL, 0);              /* Windows spielt noch seinen Startklang */
    for (i = 0; i < 8; i++)
        if (!nur || nur == i + 1) {
            char b[16];
            wsprintf(b, "Teil %d", i + 1);
            lg_group("");
            lg_note(b);
            teil[i]();
            sndPlaySound(NULL, 0);
            mciSendString("close all", NULL, 0, NULL);
        }
    DestroyWindow(hw);
    GlobalUnlock(g);
    GlobalFree(g);
    lg_group("");
    lg_note("ende");
    lg_close();
    return 0;
}
