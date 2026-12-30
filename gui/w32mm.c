/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - WINMM (Klaenge, MCI, waveOut, midiOut, mmio, Zeitgeber,
 * Joystick), MPR (Netz: nur, wer angemeldet ist) und WINSPOOL (Drucker
 * aufzaehlen und einrichten) ueber die Win16-Funktionen (docs/WIN32S.md).
 * Was nur Argumente umsetzt, steht in w32sig.h.
 */
#include "w32.h"
#include "mm.h"

BOOL  API sndPlaySound(LPCSTR name, WORD fl);
DWORD API mciSendCommand(WORD id, WORD msg, DWORD fl, DWORD parm);
WORD  API waveOutGetDevCaps(WORD dev, void FAR *p, WORD sz);
WORD  API waveOutOpen(WORD FAR *ph, WORD dev, const PCMWAVEFORMAT FAR *f, DWORD cb, DWORD inst, DWORD fl);
WORD  API waveOutPrepareHeader(WORD h, LPWAVEHDR w, WORD sz);
WORD  API waveOutUnprepareHeader(WORD h, LPWAVEHDR w, WORD sz);
WORD  API waveOutWrite(WORD h, LPWAVEHDR w, WORD sz);
WORD  API waveOutGetPosition(WORD h, void FAR *mt, WORD sz);
WORD  API midiOutGetDevCaps(WORD dev, void FAR *p, WORD sz);
WORD  API midiOutOpen(WORD FAR *ph, WORD dev, DWORD cb, DWORD inst, DWORD fl);
WORD  API midiOutPrepareHeader(WORD h, void FAR *m, WORD sz);
WORD  API midiOutUnprepareHeader(WORD h, void FAR *m, WORD sz);
WORD  API midiOutLongMsg(WORD h, void FAR *m, WORD sz);
WORD  API timeSetEvent(WORD delay, WORD res, DWORD proc, DWORD user, WORD fl);
WORD  API joyGetPos(WORD id, WORD FAR *ji);
WORD  API joyGetPosEx(WORD id, DWORD FAR *jx);
WORD  API mmioOpen(LPSTR name, void FAR *in, DWORD fl);
WORD  API mmioClose(WORD h, WORD fl);
long  API mmioRead(WORD h, BYTE __huge *p, long n);
long  API mmioWrite(WORD h, const char FAR *src, long n);
long  API mmioSeek(WORD h, long off, short how);
WORD  API mmioDescend(WORD h, void FAR *ck, const void FAR *par, WORD fl);
WORD  API mmioAscend(WORD h, void FAR *ck, WORD fl);
WORD  API WNetGetUser(LPSTR dev, LPSTR user, WORD FAR *n);
DWORD API DeviceCapabilities(LPCSTR dev, LPCSTR prt, WORD cap, LPSTR out, const void FAR *dm);
short API ExtDeviceMode(HWND w, WORD hdrv, BYTE FAR *out, LPCSTR dev, LPCSTR prt,
                        const BYTE FAR *in, LPCSTR prof, WORD mode);
short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);

/* Nummer oder Klang mit n Byte (Kacheln, __AHINCR 8) aus dem Fenster holen */
static void big_get(DWORD off, WORD sel, WORD o, DWORD n)
{
    while (n) {
        WORD k = 0x8000U - (o & 0x7FFF);
        if (k > n)
            k = (WORD)n;
        GET(off, MKFP(sel, o), k);
        off += k;
        n -= k;
        if ((o += k) == 0)
            sel += 8;
    }
}

/* ---- Klaenge ---------------------------------------------------------------- */
static void snd_free(void)
{
    if (PENV->snd) {
        sndPlaySound(0, 0);
        GlobalFree(PENV->snd);
        PENV->snd = 0;
    }
}
static WORD snd_mem(DWORD off, DWORD len, WORD fl)
{
    WORD g, r;
    if (!(g = GlobalAlloc(0x42, len + 16)))
        return 0;
    big_get(off, SELOF(GlobalLock(g)), 0, len);
    r = sndPlaySound((LPCSTR)GlobalLock(g), (fl & 0x1F) | SND_MEMORY);
    if (r && (fl & SND_ASYNC))
        PENV->snd = g;                   /* bis zum naechsten Klang        */
    else
        GlobalFree(g);
    return r;
}
static DWORD __far __cdecl m_PlaySound(DWORD name, DWORD mod, DWORD fl)
{
    char b[260];
    DWORD h[2], id, base = ENV->rbase;
    WORD g, r;
    snd_free();
    if (!name)
        return sndPlaySound(0, 0);
    if ((fl & 0x40004UL) == 0x40004UL) {        /* SND_RESOURCE           */
        ENV->rbase = mod;
        r = 0;
        if ((id = w32_res_find(0, "WAVE", w32_text(name, b, sizeof(b)))) != 0 && (g = w32_res_load(id)) != 0) {
            r = sndPlaySound((LPCSTR)GlobalLock(g), SND_MEMORY | ((WORD)fl & 0x1A));
            GlobalFree(g);
        }
        ENV->rbase = base;
        return r;
    }
    if (fl & SND_MEMORY) {
        GET(name, h, 8);
        return snd_mem(name, h[1] + 8, (WORD)fl);
    }
    return sndPlaySound(w32_text(name, b, sizeof(b)), (WORD)fl & 0x1F);
}
static DWORD __far __cdecl m_sndPlaySound(DWORD name, DWORD fl)
{
    return m_PlaySound(name, 0, fl & 0x1F);
}

/* ---- MCI ---------------------------------------------------------------------- */
/* Die Strukturen haben bei Windows 3.1 zu jedem WORD ein Fuellwort, der
   Aufbau ist also derselbe; umzusetzen sind Texte und Rechtecke */
#define MCI_OPEN_    0x803
#define MCI_INFO_    0x80A
#define MCI_SYSINFO_ 0x810
#define MCI_SAVE_    0x813
#define MCI_WINDOW_  0x841
#define MCI_PUT_     0x842
#define MCI_WHERE_   0x843
#define MCI_LOAD_    0x850
#define MCI_UPDATE_  0x854
static DWORD __far __cdecl m_mciSendCommand(DWORD id, DWORD msg, DWORD fl, DWORD p)
{
    static const struct { WORD msg; BYTE n; } __far sz[] = {
        { MCI_OPEN_, 20 }, { 0x806, 12 }, { 0x807, 8 }, { MCI_INFO_, 12 }, { 0x80B, 12 }, { 0x80D, 12 },
        { 0x80F, 12 }, { MCI_SYSINFO_, 20 }, { MCI_SAVE_, 8 }, { 0x814, 16 }, { MCI_WINDOW_, 16 },
        { MCI_LOAD_, 8 }, { 0, 0 }
    };
    DWORD a[12], r, w = 0;
    char s[3][160];
    WORD i, n = 4;
    fmemset(a, 0, sizeof(a));
    if (!p)
        return mciSendCommand(LOWORD(id), LOWORD(msg), fl, 0);
    for (i = 0; sz[i].msg; i++)
        if (sz[i].msg == LOWORD(msg))
            n = sz[i].n;
    if (LOWORD(msg) == MCI_OPEN_ && (fl & 0xFFFF0000UL))
        n = 28;                         /* wave: Puffer; AVI: Stil, Vater */
    if (LOWORD(msg) == 0x80D && (fl & 0xFFFF0000UL))
        n = 40;                         /* MCI_WAVE_SET_...               */
    GET(p, a, n);
    switch (LOWORD(msg)) {
    case MCI_OPEN_:
        if ((fl & 0x2000) && !(fl & 0x1000))
            a[2] = (DWORD)w32_text(a[2], s[0], sizeof(s[0]));
        if ((fl & 0x200) && !(fl & 0x800))
            a[3] = (DWORD)w32_text(a[3], s[1], sizeof(s[1]));
        if (fl & 0x400)
            a[4] = (DWORD)w32_text(a[4], s[2], sizeof(s[2]));
        break;
    case MCI_SAVE_: case MCI_LOAD_:
        a[1] = (DWORD)w32_text(a[1], s[0], sizeof(s[0]));
        break;
    case MCI_WINDOW_:
        if (fl & 0x40000UL)
            a[3] = (DWORD)w32_text(a[3], s[0], sizeof(s[0]));
        break;
    case MCI_INFO_: case MCI_SYSINFO_:
        w = a[1];
        s[0][0] = 0;
        a[1] = (DWORD)(LPSTR)s[0];
        if (a[2] > sizeof(s[0]))
            a[2] = sizeof(s[0]);
        break;
    case MCI_PUT_: case MCI_WHERE_: case MCI_UPDATE_:
        w32_get("cccc", (WORD FAR *)&a[1], p + 4);
        if (LOWORD(msg) == MCI_UPDATE_)
            GET(p + 20, &a[3], 4);      /* hDC                            */
        break;
    }
    r = mciSendCommand(LOWORD(id), LOWORD(msg), fl, (DWORD)(void FAR *)a);
    if (r)
        return r;
    switch (LOWORD(msg)) {
    case MCI_OPEN_:
        a[1] = LOWORD(a[1]);
        /* fall through */
    case 0x80B: case 0x814:             /* GETDEVCAPS, STATUS             */
        PUT(p + 4, &a[1], 4);
        break;
    case MCI_INFO_: case MCI_SYSINFO_:
        if (!w)
            break;
        if (LOWORD(msg) == MCI_SYSINFO_ && (fl & 0x100))
            PUT(w, s[0], 4);            /* QUANTITY: eine Zahl            */
        else
            PUT(w, s[0], fstrlen(s[0]) + 1);
        break;
    case MCI_WHERE_:
        w32_put("cccc", (WORD FAR *)&a[1], p + 4);
        break;
    }
    return 0;
}

/* ---- waveOut, midiOut ------------------------------------------------------------ */
/* Je vorbereitetem Puffer ein Block: Kopf fuer die 16-Bit-Seite, dahinter die
   Daten (kopiert beim Schreiben). Den Zustand traegt w32_mmsync ins Fenster
   nach: beim Holen der Nachrichten, in Sleep und mit der Fertigmeldung - so
   sehen ihn auch Programme, die nur dwFlags abfragen */
#define MB_DATA 64
struct mb { WAVEHDR h; WORD next, g; DWORD off, len; };
#define MB(g) ((struct mb FAR *)GlobalLock(g))

void w32_mmsync(void)
{
    WORD g = PENV->mmh;
    struct mb FAR *b;
    for (; g; g = b->next) {
        b = MB(g);
        PUT(b->off + 16, &b->h.dwFlags, 4);
    }
}
/* lParam einer Fertigmeldung: der Kopf im Fenster */
DWORD w32_mmhdr(WORD m, DWORD lp)
{
    struct mb FAR *b = (struct mb FAR *)lp;
    WORD g;
    if (m != MM_WOM_DONE && m != MM_MOM_DONE)
        return lp;
    for (g = PENV->mmh; g; g = MB(g)->next)
        if (MB(g) == b) {
            PUT(b->off + 16, &b->h.dwFlags, 4);
            return b->off;
        }
    return lp;
}
static struct mb FAR *mb_find(DWORD off)
{
    WORD g;
    for (g = PENV->mmh; g; g = MB(g)->next)
        if (MB(g)->off == off)
            return MB(g);
    return 0;
}
typedef WORD (API *HDRFN)(WORD h, void FAR *w, WORD sz);
static DWORD hdr_prep(HDRFN fn, WORD h, DWORD off)
{
    DWORD a[4];
    struct mb FAR *b;
    WORD g, r;
    if (mb_find(off))
        return 0;
    GET(off, a, sizeof(a));
    if (!(g = GlobalAlloc(0x42, a[1] + MB_DATA)))
        return MMSYSERR_NOMEM;
    b = MB(g);
    b->off = off;
    b->g = g;
    b->len = b->h.dwBufferLength = a[1];
    b->h.lpData = (char FAR *)b + MB_DATA;
    b->h.dwUser = a[3];
    GET(off + 16, &b->h.dwFlags, 8);    /* dwFlags, dwLoops               */
    if ((r = fn(h, &b->h, sizeof(WAVEHDR))) != 0) {
        GlobalFree(g);
        return r;
    }
    b->next = PENV->mmh;
    PENV->mmh = g;
    PUT(off + 16, &b->h.dwFlags, 4);
    return 0;
}
static DWORD hdr_free(HDRFN fn, WORD h, DWORD off)
{
    struct mb FAR *b = mb_find(off);
    WORD g, FAR *v = &PENV->mmh;
    DWORD f;
    WORD r;
    if (!b)
        return 0;
    if ((r = fn(h, &b->h, sizeof(WAVEHDR))) != 0)
        return r;
    f = b->h.dwFlags;
    g = b->g;
    while (*v && *v != g)
        v = &MB(*v)->next;
    *v = b->next;
    GlobalFree(g);
    PUT(off + 16, &f, 4);
    return 0;
}
static DWORD hdr_out(HDRFN fn, WORD h, DWORD off, WORD unprep)
{
    struct mb FAR *b = mb_find(off);
    DWORD n, d;
    WORD r;
    if (!b)
        return unprep;
    GET(off, &d, 4);
    GET(off + 4, &n, 4);
    if (n > b->len)
        n = b->len;
    b->h.dwBufferLength = n;
    GET(off + 16, &b->h.dwFlags, 8);
    big_get(d, SELOF(b), MB_DATA, n);
    r = fn(h, &b->h, sizeof(WAVEHDR));
    PUT(off + 16, &b->h.dwFlags, 4);
    return r;
}
static DWORD __far __cdecl m_wPrep(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_prep((HDRFN)waveOutPrepareHeader, LOWORD(h), p);
}
static DWORD __far __cdecl m_wUnprep(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_free((HDRFN)waveOutUnprepareHeader, LOWORD(h), p);
}
static DWORD __far __cdecl m_wWrite(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_out((HDRFN)waveOutWrite, LOWORD(h), p, WAVERR_UNPREPARED);
}
static DWORD __far __cdecl m_mPrep(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_prep((HDRFN)midiOutPrepareHeader, LOWORD(h), p);
}
static DWORD __far __cdecl m_mUnprep(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_free((HDRFN)midiOutUnprepareHeader, LOWORD(h), p);
}
static DWORD __far __cdecl m_mLong(DWORD h, DWORD p, DWORD n)
{
    (void)n;
    return hdr_out((HDRFN)midiOutLongMsg, LOWORD(h), p, 64);
}
static DWORD cb16(DWORD cb, DWORD fl)
{
    return (fl & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION ? w32_mkproc(cb, P_MM) : cb;
}
static DWORD __far __cdecl m_waveOutOpen(DWORD ph, DWORD dev, DWORD pf, DWORD cb, DWORD inst, DWORD fl)
{
    WAVEFMT f;
    WORD h = 0, r;
    DWORD v;
    GET(pf, &f, sizeof(f.f));
    f.cb = 0;
    if (f.f.wFormatTag != 1) {          /* WAVEFORMATEX mit Anhang       */
        GET(pf + 16, &f.cb, 2);
        if (f.cb)
            GET(pf + 18, f.x, WAVEFMTN(&f) - 18);
    }
    r = waveOutOpen(ph ? &h : 0, LOWORD(dev), &f.f, cb16(cb, fl), inst, fl & ~8UL);
    v = h;
    if (!r && ph && !(fl & WAVE_FORMAT_QUERY))
        PUT(ph, &v, 4);
    return r;
}
static DWORD __far __cdecl m_midiOutOpen(DWORD ph, DWORD dev, DWORD cb, DWORD inst, DWORD fl)
{
    WORD h = 0, r = midiOutOpen(&h, LOWORD(dev), cb16(cb, fl), inst, fl);
    DWORD v = h;
    if (!r)
        PUT(ph, &v, 4);
    return r;
}
/* Kopf der ...CAPS: wMid, wPid, Version (bei Win32 32 Bit), Name[32], Rest */
static DWORD caps_out(WORD r, const BYTE FAR *c, DWORD p, DWORD n)
{
    BYTE b[52];
    if (r)
        return r;
    fmemset(b, 0, sizeof(b));
    fmemcpy(b, c, 6);
    fmemcpy(b + 8, c + 6, 36);
    fmemcpy(b + 44, c + 42, 2);
    PUT(p, b, n > 52 ? 52 : (WORD)n);
    return 0;
}
static DWORD __far __cdecl m_waveOutGetDevCaps(DWORD dev, DWORD p, DWORD n)
{
    BYTE c[52];
    DWORD z;
    WORD r;
    fmemset(c, 0, sizeof(c));
    r = waveOutGetDevCaps(LOWORD(dev), c, 48);
    z = *(DWORD FAR *)&c[44];
    if (!caps_out(r, c, p, n) && n >= 52)
        PUT(p + 48, &z, 4);             /* dwSupport                      */
    return r;
}
static DWORD __far __cdecl m_midiOutGetDevCaps(DWORD dev, DWORD p, DWORD n)
{
    BYTE c[52];
    DWORD z;
    WORD r;
    fmemset(c, 0, sizeof(c));
    r = midiOutGetDevCaps(LOWORD(dev), c, 50);
    if (!caps_out(r, c, p, n) && n >= 52) {
        PUT(p + 46, &c[44], 2);         /* wChannelMask                   */
        z = *(DWORD FAR *)&c[46];
        PUT(p + 48, &z, 4);
    }
    return r;
}
static DWORD __far __cdecl m_waveOutGetPosition(DWORD h, DWORD p, DWORD n)
{
    WORD t[6], r;
    DWORD v;
    (void)n;
    w32_mmsync();
    fmemset(t, 0, sizeof(t));
    GET(p, t, 2);
    r = waveOutGetPosition(LOWORD(h), t, 8);
    if (r)
        return r;
    v = t[0];
    PUT(p, &v, 4);
    PUT(p + 4, &t[1], 4);
    return 0;
}

/* ---- Zeitgeber, Joystick -------------------------------------------------------- */
static DWORD __far __cdecl m_timeSetEvent(DWORD ms, DWORD res, DWORD fn, DWORD user, DWORD fl)
{
    return timeSetEvent(ms > 0xFFFFUL ? 0xFFFF : (WORD)ms, LOWORD(res), w32_mkproc(fn, P_MM), user, LOWORD(fl) & 1);
}
static DWORD __far __cdecl m_timeGetDevCaps(DWORD p, DWORD n)
{
    static const DWORD __far c[2] = { 10, 65535UL };
    if (n < 8)
        return 97;                      /* TIMERR_NOCANDO                 */
    PUT(p, c, 8);
    return 0;
}
static DWORD __far __cdecl m_joyGetPos(DWORD id, DWORD p)
{
    WORD a[4], r = joyGetPos(LOWORD(id), a);
    if (!r)
        w32_put("wwww", a, p);
    return r;
}
static DWORD __far __cdecl m_joyGetPosEx(DWORD id, DWORD p)
{
    DWORD a[13];
    WORD r;
    GET(p, a, 52);
    r = joyGetPosEx(LOWORD(id), a);
    if (!r)
        PUT(p, a, 52);
    return r;
}

/* ---- mmio (nur Dateien) ----------------------------------------------------------- */
static DWORD __far __cdecl m_mmioOpen(DWORD name, DWORD info, DWORD fl)
{
    char b[260];
    if (info) {
        DWORD a[2];
        GET(info, a, 8);
        if (a[1] && a[1] != 0x20534F44UL)       /* nicht "DOS "           */
            return 0;
    }
    if (!name)
        return 0;
    w32_text(name, b, sizeof(b));
    return mmioOpen(b, 0, fl);
}
static DWORD __far __cdecl m_mmioClose(DWORD h, DWORD fl) { return mmioClose(LOWORD(h), LOWORD(fl)); }
static DWORD __far __cdecl m_mmioSeek(DWORD h, DWORD off, DWORD how)
{
    return mmioSeek(LOWORD(h), off, (short)how);
}
static DWORD rw(WORD h, DWORD p, DWORD n, int wr)
{
    WORD s = seg_new(0x2000), k;
    DWORD z = 0;
    long r;
    if (!s)
        return 0xFFFFFFFFUL;
    while (z < n) {
        k = n - z > 0x2000 ? 0x2000 : (WORD)(n - z);
        if (wr)
            GET(p + z, MKFP(s, 0), k);
        r = wr ? mmioWrite(h, MKFP(s, 0), k) : mmioRead(h, (BYTE __huge *)MKFP(s, 0), k);
        if (r <= 0) {
            if (r < 0 && !z)
                z = r;
            break;
        }
        if (!wr)
            PUT(p + z, MKFP(s, 0), (WORD)r);
        z += r;
        if ((WORD)r < k)
            break;
    }
    seg_del(s);
    return z;
}
static DWORD __far __cdecl m_mmioRead(DWORD h, DWORD p, DWORD n) { return rw(LOWORD(h), p, n, 0); }
static DWORD __far __cdecl m_mmioWrite(DWORD h, DWORD p, DWORD n) { return rw(LOWORD(h), p, n, 1); }
/* MMCKINFO ist bei beiden gleich */
static DWORD __far __cdecl m_mmioDescend(DWORD h, DWORD ck, DWORD par, DWORD fl)
{
    DWORD a[5], b[5];
    WORD r;
    GET(ck, a, 20);
    if (par)
        GET(par, b, 20);
    r = mmioDescend(LOWORD(h), a, par ? b : 0, LOWORD(fl));
    if (!r)
        PUT(ck, a, 20);
    return r;
}
static DWORD __far __cdecl m_mmioAscend(DWORD h, DWORD ck, DWORD fl)
{
    DWORD a[5];
    WORD r;
    GET(ck, a, 20);
    r = mmioAscend(LOWORD(h), a, LOWORD(fl));
    PUT(ck, a, 20);
    return r;
}

/* ---- MPR ------------------------------------------------------------------------------ */
#define ERR_NOT_CONNECTED 2250
#define ERR_NO_NETWORK    1222
static DWORD __far __cdecl n_WNetGetUser(DWORD dev, DWORD p, DWORD pn)
{
    char b[64];
    WORD k = sizeof(b);
    DWORD n;
    (void)dev;
    if (WNetGetUser(0, b, &k))
        return ERR_NO_NETWORK;
    GET(pn, &n, 4);
    if (fstrlen(b) >= n) {
        n = fstrlen(b) + 1;
        PUT(pn, &n, 4);
        return 234;
    }
    PUT(p, b, fstrlen(b) + 1);
    return 0;
}
static DWORD __far __cdecl n_nc(void) { return ERR_NOT_CONNECTED; }
static DWORD __far __cdecl n_nn(void) { return ERR_NO_NETWORK; }

/* ---- WINSPOOL --------------------------------------------------------------------------- */
/* Drucker n aus WIN.INI [devices]: "Name=Treiber,Anschluss". Griffe sind
   Nummer + 1 | 5000h */
struct prt { char name[64], drv[32], port[32]; };
static int prt_get(WORD n, struct prt FAR *q)
{
    char b[512], v[80];
    WORD i = 0, k;
    b[0] = b[1] = 0;
    GetProfileString("devices", 0, "", b, sizeof(b) - 1);
    b[sizeof(b) - 1] = 0;
    for (; n && b[i]; n--)
        i += fstrlen(b + i) + 1;
    if (!b[i])
        return 0;
    fstrncpy(q->name, b + i, sizeof(q->name));
    GetProfileString("devices", q->name, "", v, sizeof(v));
    for (i = 0; v[i] && v[i] != ','; i++)
        ;
    k = i;
    if (v[i])
        i++;
    v[k] = 0;
    fstrncpy(q->drv, v, sizeof(q->drv));
    for (k = i; v[k] && v[k] != ','; k++)
        ;
    v[k] = 0;
    fstrncpy(q->port, v + i, sizeof(q->port));
    return 1;
}
static DWORD __far __cdecl p_OpenPrinter(DWORD name, DWORD ph, DWORD def)
{
    struct prt q;
    char b[64];
    DWORD h;
    WORD i;
    (void)def;
    if (!name)
        return 0;
    w32_text(name, b, sizeof(b));
    for (i = 0; prt_get(i, &q); i++)
        if (!fstricmp(q.name, b)) {
            h = 0x5001 + i;
            PUT(ph, &h, 4);
            return 1;
        }
    return 0;
}
static DWORD __far __cdecl p_ClosePrinter(DWORD h) { return h > 0x5000 && h < 0x5100; }
static DWORD __far __cdecl p_DocumentProperties(DWORD w, DWORD h, DWORD dev, DWORD out, DWORD in, DWORD mode)
{
    struct prt q;
    BYTE a[256], b[256];
    WORD n = 0, x;
    long r;
    if (!prt_get(LOWORD(h) - 0x5001, &q))
        fmemset(&q, 0, sizeof(q));
    if (dev)
        w32_text(dev, q.name, sizeof(q.name));
    fmemset(a, 0, sizeof(a));
    fmemset(b, 0, sizeof(b));
    if (!mode)
        out = 0;
    if ((mode & 8) && in) {             /* dmSize, dmDriverExtra ab 36    */
        GET(in, a, 40);
        n = *(WORD FAR *)(a + 36);
        x = *(WORD FAR *)(a + 38);
        n = n > sizeof(a) || x > sizeof(a) - n ? 68 : n + x;
        GET(in, a, n);
    } else
        mode &= ~8UL;
    r = ExtDeviceMode(LOWORD(w), 0, out ? b : 0, q.name, q.port, a, 0, LOWORD(mode));
    if (r >= 0 && (mode & 2) && out) {
        n = *(WORD FAR *)(b + 36);
        if (n > sizeof(b))
            n = 68;
        PUT(out, b, n);
    }
    return r;
}
static DWORD __far __cdecl p_DeviceCapabilities(DWORD dev, DWORD port, DWORD cap, DWORD out, DWORD dm)
{
    char d[64], p[32];
    BYTE b[256];
    DWORD r;
    WORD n, i;
    (void)dm;
    w32_text(dev, d, sizeof(d));
    r = DeviceCapabilities(d, port ? w32_text(port, p, sizeof(p)) : 0, LOWORD(cap), 0, 0);
    if (!out || !r || r > 4)
        return r;
    fmemset(b, 0, sizeof(b));
    n = (WORD)r;
    switch (LOWORD(cap)) {
    case 2: case 6:  n *= 2; break;     /* Papier, Schaechte              */
    case 12: n *= 24; break;
    case 13: n *= 8; break;
    case 16: n *= 64; break;
    case 3: break;                      /* POINT: bei Win32 je 32 Bit     */
    default: return r;
    }
    DeviceCapabilities(d, 0, LOWORD(cap), (LPSTR)b, 0);
    if (LOWORD(cap) == 3)
        for (i = 0; i < n; i++)
            w32_put("cc", b + 4 * i, out + 8 * i);
    else
        PUT(out, b, n);
    return r;
}
/* Stufe 1, 2, 4 und 5: nur Name, Treiber und Anschluss */
static DWORD __far __cdecl p_EnumPrinters(DWORD fl, DWORD name, DWORD lev, DWORD p, DWORD cb, DWORD pneed, DWORD pret)
{
    static const BYTE __far sz[] = { 0, 16, 84, 0, 12, 20 };
    struct prt q;
    DWORD a[21], need = 0, n = 0, top, z;
    WORD i, k, j;
    (void)name;
    k = lev < sizeof(sz) ? sz[(WORD)lev] : 0;
    if (!k)
        return 0;
    if (fl & 6)                         /* PRINTER_ENUM_LOCAL, CONNECTIONS */
        for (; prt_get((WORD)n, &q); n++)
            need += k + fstrlen(q.name) + fstrlen(q.drv) + fstrlen(q.port) + 3;
    PUT(pneed, &need, 4);
    z = 0;
    PUT(pret, &z, 4);
    if (cb < need)
        return 0;
    top = p + n * k;
    for (i = 0; i < (WORD)n && prt_get(i, &q); i++) {
        DWORD nm = top, dr, po;
        PUT(top, q.name, j = fstrlen(q.name) + 1);
        dr = top += j;
        PUT(top, q.drv, j = fstrlen(q.drv) + 1);
        po = top += j;
        PUT(top, q.port, j = fstrlen(q.port) + 1);
        top += j;
        fmemset(a, 0, sizeof(a));
        switch ((WORD)lev) {
        case 1: a[0] = 0x00800000UL; a[1] = a[2] = nm; a[3] = top - 1; break;
        case 2: a[1] = nm; a[2] = top - 1; a[3] = po; a[4] = dr; a[5] = a[6] = a[8] = top - 1;
                a[13] = 0x40; break;    /* PRINTER_ATTRIBUTE_LOCAL        */
        case 4: a[0] = nm; a[2] = 0x40; break;
        case 5: a[0] = nm; a[1] = po; a[2] = 0x40; a[3] = 15000; a[4] = 45000UL; break;
        }
        PUT(p + (DWORD)i * k, a, k);
    }
    PUT(pret, &n, 4);
    return 1;
}
/* DRIVER_INFO_1 bis 3 bei p, Texte ab top: je Druckertreiber der Name des
   Druckers und die Datei; mehr fuehrt AT-DOS nicht */
static DWORD drv_info(DWORD lev, DWORD p, DWORD top, struct prt FAR *q)
{
    DWORD a[10], nm = top, fi;
    WORD j;
    char f[40];
    fstrncpy(f, q->drv, 32);
    f[31] = 0;
    fstrncpy(f + fstrlen(f), ".DRV", 5);
    PUT(top, q->name, j = fstrlen(q->name) + 1);
    fi = top += j;
    PUT(top, f, j = fstrlen(f) + 1);
    top += j;
    fmemset(a, 0, sizeof(a));
    if (lev == 1)
        a[0] = nm;
    else {
        a[1] = nm;                      /* a[0] Version: 0                */
        a[2] = top - 1;                 /* Umgebung: leer                 */
        a[3] = a[4] = a[5] = fi;
        a[6] = a[7] = a[8] = a[9] = top - 1;
    }
    PUT(p, a, lev == 1 ? 4 : lev == 2 ? 24 : 40);
    return top;
}
#define DRV_LEN(q) (fstrlen((q).name) + fstrlen((q).drv) + 6)
static DWORD __far __cdecl p_EnumPrinterDrivers(DWORD srv, DWORD env, DWORD lev, DWORD p, DWORD cb,
                                                DWORD pneed, DWORD pret)
{
    static const BYTE __far sz[] = { 0, 4, 24, 40 };
    struct prt q;
    DWORD need = 0, n = 0, top, z = 0;
    WORD i, k = lev < sizeof(sz) ? sz[(WORD)lev] : 0;
    (void)srv; (void)env;
    if (!k)
        return 0;
    for (; prt_get((WORD)n, &q); n++)
        need += k + DRV_LEN(q);
    PUT(pneed, &need, 4);
    PUT(pret, &z, 4);
    if (cb < need)
        return 0;
    top = p + n * k;
    for (i = 0; i < (WORD)n && prt_get(i, &q); i++)
        top = drv_info(lev, p + (DWORD)i * k, top, &q);
    PUT(pret, &n, 4);
    return 1;
}
static DWORD __far __cdecl p_GetPrinterDriver(DWORD h, DWORD env, DWORD lev, DWORD p, DWORD cb, DWORD pneed)
{
    struct prt q;
    DWORD need;
    WORD k = lev == 1 ? 4 : lev == 2 ? 24 : lev == 3 ? 40 : 0;
    (void)env;
    if (!k || !prt_get(LOWORD(h) - 0x5001, &q))
        return 0;
    need = k + DRV_LEN(q);
    PUT(pneed, &need, 4);
    if (cb < need)
        return 0;
    drv_info(lev, p, p + k, &q);
    return 1;
}

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_mmtab[] = {       /* WINMM                  */
    F("PlaySoundA", m_PlaySound, 3),
    F("PlaySound", m_PlaySound, 3),
    F("#2", m_PlaySound, 3),            /* aeltere Importbibliotheken     */
    F("sndPlaySoundA", m_sndPlaySound, 2),
    F("mciSendCommandA", m_mciSendCommand, 4),
    F("waveOutOpen", m_waveOutOpen, 6),
    F("waveOutPrepareHeader", m_wPrep, 3),
    F("waveOutUnprepareHeader", m_wUnprep, 3),
    F("waveOutWrite", m_wWrite, 3),
    F("waveOutGetPosition", m_waveOutGetPosition, 3),
    F("waveOutGetDevCapsA", m_waveOutGetDevCaps, 3),
    F("midiOutOpen", m_midiOutOpen, 5),
    F("midiOutPrepareHeader", m_mPrep, 3),
    F("midiOutUnprepareHeader", m_mUnprep, 3),
    F("midiOutLongMsg", m_mLong, 3),
    F("midiOutGetDevCapsA", m_midiOutGetDevCaps, 3),
    F("timeSetEvent", m_timeSetEvent, 5),
    F("timeGetDevCaps", m_timeGetDevCaps, 2),
    F("joyGetPos", m_joyGetPos, 2),
    F("joyGetPosEx", m_joyGetPosEx, 2),
    F("mmioOpenA", m_mmioOpen, 3),
    F("mmioClose", m_mmioClose, 2),
    F("mmioSeek", m_mmioSeek, 3),
    F("mmioRead", m_mmioRead, 3),
    F("mmioWrite", m_mmioWrite, 3),
    F("mmioDescend", m_mmioDescend, 4),
    F("mmioAscend", m_mmioAscend, 3),
    { 0, 0, 0 }
};
const struct w32imp __far w32_mprtab[] = {      /* MPR                    */
    F("WNetGetUserA", n_WNetGetUser, 3),
    F("WNetGetConnectionA", n_nc, 3),
    F("WNetAddConnectionA", n_nn, 3),
    F("WNetCancelConnectionA", n_nc, 2),
    F("WNetAddConnection2A", n_nn, 4),
    F("WNetCancelConnection2A", n_nc, 3),
    F("WNetConnectionDialog", n_nn, 2),
    F("WNetDisconnectDialog", n_nn, 2),
    F("WNetOpenEnumA", n_nn, 5),
    F("WNetGetLastErrorA", n_nn, 5),
    { 0, 0, 0 }
};
const struct w32imp __far w32_spltab[] = {      /* WINSPOOL.DRV           */
    F("OpenPrinterA", p_OpenPrinter, 3),
    F("ClosePrinter", p_ClosePrinter, 1),
    F("DocumentPropertiesA", p_DocumentProperties, 6),
    F("DeviceCapabilitiesA", p_DeviceCapabilities, 5),
    F("EnumPrintersA", p_EnumPrinters, 7),
    F("EnumPrinterDriversA", p_EnumPrinterDrivers, 7),
    F("GetPrinterDriverA", p_GetPrinterDriver, 6),
    { 0, 0, 0 }
};
