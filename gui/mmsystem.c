/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM (Windows 3.1): Ton fuer Win16-Programme.
 *
 * sndPlaySound (Datei, WIN.INI [sounds], Speicher, Schleife), waveOut*,
 * die Zeitfunktionen und die Wiedergabe fuer MCI waveaudio (mci.c). Ausgegeben wird ueber die Audio-FAPI
 * (NKD_AUDIO, Treiber SB16.SYS). Der Kernel kennt je AT-DOS-Task einen
 * Strom - die GUI ist ein Task, also gibt es ein Wave-Geraet, das
 * sndPlaySound und waveOut sich teilen (wie bei Windows mit einer SB).
 *
 * Nachfuettern: die Hauptschleife ruft mm_pump(). AUD_WRITE wartet, bis
 * die Daten im Puffer der Karte liegen; die GUI schreibt deshalb nur so
 * viel, wie nach der Uhr (DosQTicks, 100 Hz) seither abgespielt sein kann
 * plus ein Vorrat von drei Abschnitten - laeuft die Karte langsamer als
 * die Uhr, wartet der Aufruf kurz und gleicht sich selbst aus. Ein Puffer
 * gilt als fertig (MM_WOM_DONE), wenn er nach dieser Schaetzung gespielt
 * ist, nicht schon beim Schreiben - sonst schnitte waveOutClose das Ende ab.
 *
 * Rueckrufe: Fenster (post_msg) und Task gleich aus der Hauptschleife,
 * Funktionen erst im Zusammenhang des Programms (mm_task in
 * GetMessage), auf dessen Stapel mit dessen DS - wie ein Zeitgeber.
 *
 * Verdichteter Ton (ADPCM, A-law, MP3 ...; 6.9): st_open/st_write nehmen
 * ihn wie PCM, der Dekoder sitzt dazwischen (mmdec.c, WAVEDEC.DLL).
 *
 * Zustand in einem eigenen Segment (DGROUP der GUI ist knapp).
 */
#include "mm.h"
BOOL API IsWindow(HWND h);
BOOL API PostAppMessage(WORD t, WORD m, WORD wp, DWORD lp);
#include "wavedec.h"

WORD mm_sel;

short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API GetTempFileName(BYTE drv, LPCSTR pre, WORD uniq, LPSTR buf);
int  path_find(LPCSTR name, LPSTR out, WORD n);

static void mm_thr_start(void);
int mm_init(void)
{
    if (!mm_sel) {
        mm_sel = seg_new(sizeof(struct mmst));
        if (!mm_sel)
            return 0;
        fmemset(S, 0, sizeof(struct mmst));
        if (mm_caps())                  /* Tonthread, wenn es Ton gibt   */
            mm_thr_start();
    }
    return 1;
}

WORD mm_qticks(void) { return DosQTicks(); }
WORD mm_caps(void)
{
    WORD c = fapi_call(NKD_AUDIO, AUD_CAPS, 0, 0);
    return NK_FAILED(c) ? 0 : c;
}

/* ---- Strom zur Karte ------------------------------------------------- */
static WORD fmt_ok(const PCMWAVEFORMAT FAR *f)
{
    if (f->wFormatTag != 1 || (f->nChannels != 1 && f->nChannels != 2) ||
        (f->wBitsPerSample != 8 && f->wBitsPerSample != 16) ||
        f->nSamplesPerSec < 4000 || f->nSamplesPerSec > 48000)
        return WAVERR_BADFORMAT;
    return 0;
}
WORD mm_fmtchk(const PCMWAVEFORMAT FAR *f) { return fmt_ok(f); }
WORD mm_fmtany(const WAVEFMT FAR *f)
{
    return !fmt_ok(&f->f) || dec_can(f) ? 0 : WAVERR_BADFORMAT;
}
/* Karte oeffnen, f = PCM */
static int st_card(const PCMWAVEFORMAT FAR *f, BYTE who)
{
    static struct fapi_audfmt af;
    WORD seg, big;
    if (fmt_ok(f))
        return WAVERR_BADFORMAT;
    af.rate = (WORD)f->nSamplesPerSec;
    af.channels = (BYTE)f->nChannels;
    S->align = f->nChannels * (f->wBitsPerSample >> 3);
    S->bps = (DWORD)f->nSamplesPerSec * S->align;
    /* SB16.SYS: mit AUD_SMALL Abschnitt rate/32 Werte (512..8192 Byte),
       sonst fest 4096 Byte, je vier davon. sndPlaySound (who 2) nimmt
       den grossen Puffer, wo er laenger reicht: Systemklaenge brauchen
       keine kurze Verzoegerung, stocken aber sonst, wenn die Oberflaeche
       gerade viel zu tun hat (Startklang auf dem 386 in 86Box) */
    seg = (WORD)(S->bps >> 5);
    if (seg < 512) seg = 512;
    if (seg > 8192) seg = 8192;
    big = who == 2 && seg < 4096;
    if (big)
        seg = 4096;
    af.bits = (BYTE)f->wBitsPerSample | (big ? 0 : AUD_SMALL);
    if (NK_FAILED(fapi_call(NKD_AUDIO, AUD_OPEN, (WORD)&af, 0)))
        return WAVERR_BADFORMAT;
    S->owner = who;
    S->rate = af.rate;
    S->ch = af.channels;
    S->bits = (BYTE)f->wBitsPerSample;
    S->cap = (DWORD)seg * 3;
    S->backlog = S->rem = 0;
    S->last = mm_qticks();
    S->written = S->pcmw = 0;
    S->pend = S->cin = 0;
    return 0;
}
static int st_open(const WAVEFMT FAR *f, BYTE who)
{
    static PCMWAVEFORMAT __far p;
    DWORD hz;
    int r;
    if (!fmt_ok(&f->f)) {
        S->dec = 0;
        r = st_card(&f->f, who);
        S->cbps = S->bps;
        return r;
    }
    if (!dec_open(f))
        return WAVERR_BADFORMAT;
    fmemcpy(&p, f, sizeof(p));
    p.wFormatTag = 1;                   /* der Dekoder liefert 16 Bit    */
    p.wBitsPerSample = 16;
    if (p.nChannels > 2)                /* codec/pcmout.h                */
        p.nChannels = 2;
    for (hz = f->f.nSamplesPerSec; hz > 48000UL; )
        hz >>= 1;                       /* nicht in p: Watcom schiebt ein
                                           fernes DWORD ohne ES           */
    p.nSamplesPerSec = hz;
    r = st_card(&p, who);
    S->dec = r == 0;
    if (r)
        dec_drop();
    S->cbps = dec_avg(f);
    return r;
}
static void st_close(void)
{
    if (S->owner)
        fapi_call(NKD_AUDIO, AUD_CLOSE, 0, 0);
    S->owner = 0;
    S->dec = 0;
}
static void st_clock(void);
static WORD st_write(WORD sel, WORD off, WORD n);
/* fuer avi.c: Ton einer AVI-Datei (Besitzer 4) */
int  mm_stopen(const WAVEFMT FAR *f, BYTE who) { return st_open(f, who); }
void mm_stclose(void) { st_close(); }
void mm_stclock(void) { st_clock(); }
WORD mm_stwrite(WORD sel, WORD off, WORD n) { return st_write(sel, off, n); }
/* Uhr nachfuehren: was seit dem letzten Mal gespielt sein kann */
static void st_clock(void)
{
    WORD now = mm_qticks(), dt = now - S->last;
    DWORD p;
    S->last = now;
    if (dt > 100)
        dt = 100;
    p = S->bps * dt + S->rem;            /* Byte * 100 */
    S->rem = p % 100;
    p /= 100;
    S->backlog = p >= S->backlog ? 0 : S->backlog - p;
}
/* gespielte Byte der Karte -> Millisekunden, Byte des Rufers */
DWORD mm_stms(void)
{
    DWORD p = S->pcmw - S->backlog, b = S->bps;
    return b ? (p / b) * 1000 + (p % b) * 1000 / b : 0;
}
static DWORD st_pos(void)
{
    DWORD p = S->pcmw - S->backlog, m;
    if (!S->dec)
        return p;
    m = mm_stms();
    p = (m / 1000) * S->cbps + (m % 1000) * S->cbps / 1000;
    return p > S->written ? S->written : p;
}
/* bis zu n Byte PCM von sel:off schreiben, soweit der Vorrat es zulaesst */
static WORD st_pcm(WORD sel, WORD off, WORD n)
{
    DWORD room = S->cap > S->backlog ? S->cap - S->backlog : 0;
    if (room < n)
        n = (WORD)room;
    n -= n % S->align;
    if (!n)
        return 0;
    fapi_sel(NKD_AUDIO, sel, AUD_WRITE, off, n);
    S->backlog += n;
    S->pcmw += n;
    return n;
}
/* dasselbe fuer Daten des Rufers; n = 0: nur fertigen Ton nachschieben */
static WORD st_write(WORD sel, WORD off, WORD n)
{
    static WORD __far ds, __far dof;
    WORD m, w, used = 0;
    if (!S->dec) {
        w = n ? st_pcm(sel, off, n) : 0;
        S->written += w;
        return w;
    }
    for (;;) {
        m = dec_get(&ds, &dof);
        S->pend = m;
        if (m) {
            w = st_pcm(ds, dof, m);
            if (!w)
                break;                  /* Vorrat voll                   */
            dec_take(w);
            S->pend = m - w;
        } else {
            if (used == n)
                break;
            w = dec_put(sel, off + used, n - used);
            if (!w)
                break;
            used += w;
        }
    }
    S->written += used;
    return used;
}
/* der Rufer hat nichts mehr: Rest aus dem Dekoder holen */
static void st_rest(void)
{
    if (S->dec) {
        dec_op(WD_LAST);
        st_write(0, 0, 0);
    }
}
int mm_stidle(void)
{
    st_rest();
    return !S->backlog && !S->pend;
}
/* Takte, bis der Vorrat gespielt ist */
static WORD st_lag(void)
{
    WORD t = S->bps ? (WORD)((S->backlog + S->pend) * 100 / S->bps) + 1 : 0;
    return S->dec ? t + (WORD)((DWORD)S->cin * 100 / S->cbps) : t;
}

/* ---- Rueckrufe -------------------------------------------------------- */
void mm_cbfire(DWORD cb, DWORD flags, int t, WORD h, WORD msg, DWORD inst, DWORD p1)
{
    switch (flags & CALLBACK_TYPEMASK) {
    case CALLBACK_WINDOW:
        if (LOWORD(cb))
            post_msg(LOWORD(cb), msg, h, p1);
        break;
    case CALLBACK_TASK:                 /* HTASK wie von GetCurrentTask  */
        PostAppMessage(LOWORD(cb), msg, h, p1);
        break;
    case CALLBACK_FUNCTION:
        if (cb && S->qn < NCB && t >= 0) {
            struct mmcb FAR *c = &S->q[S->qn++];
            c->t = (BYTE)t; c->fn = cb; c->h = h; c->msg = msg;
            c->inst = inst; c->p1 = p1; c->p2 = 0;
        }
        break;
    }
}
static WORD cbw[8];
void mm_cbcall(DWORD fn, WORD h, WORD msg, DWORD inst, DWORD p1, DWORD p2, int t)
{
    cbw[0] = h; cbw[1] = msg;
    cbw[2] = HIWORD(inst); cbw[3] = LOWORD(inst);
    cbw[4] = HIWORD(p1); cbw[5] = LOWORD(p1);
    cbw[6] = HIWORD(p2); cbw[7] = LOWORD(p2);
    call16((void FAR *)fn, wt[t].hinst, 8, cbw);
}
/* aus GetMessage (Zusammenhang des Programms t): Funktionsrueckrufe */
/* Multimedia-Zeitgeber (timeSetEvent, unten) */
#define NTE 8
#define TIME_PERIODIC 1
#define TIMERR_NOCANDO 97
static struct { DWORD fn, user, due; WORD per; BYTE on, rep, t; } te[NTE];
static int te_due(int t, int run);
void mm_task(int t)
{
    static struct mmcb c;
    WORD i;
    te_due(t, 1);
    if (!mm_sel)
        return;
    for (i = 0; i < S->qn; ) {
        if (S->q[i].t != t) {
            i++;
            continue;
        }
        fmemcpy(&c, &S->q[i], sizeof(c));
        fmemmove(&S->q[i], &S->q[i + 1], (S->qn - i - 1) * sizeof(c));
        S->qn--;
        mm_cbcall(c.fn, c.h, c.msg, c.inst, c.p1, c.p2, t);
    }
}
int mm_has_work(int t)
{
    WORD i;
    if (te_due(t, 0))
        return 1;
    if (!mm_sel)
        return 0;
    for (i = 0; i < S->qn; i++)
        if (S->q[i].t == t)
            return 1;
    return 0;
}

/* ---- waveOut ---------------------------------------------------------- */
static void wo_done(LPWAVEHDR h)
{
    h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
    mm_cbfire(S->cb, S->woflags, S->wo_task, HWO, MM_WOM_DONE, S->inst, (DWORD)h);
}
/* fertige Puffer vorn aus der Schlange nehmen */
static void wo_retire(int all)
{
    WORD now = mm_qticks();
    while (S->head && (all || (S->head != S->wr && S->head != S->loopstart &&
           (short)(now - (WORD)S->head->reserved) >= 0))) {
        LPWAVEHDR h = S->head;
        S->head = h->lpNext;
        if (!S->head)
            S->tail = 0;
        if (S->wr == h)
            S->wr = S->head;
        wo_done(h);
    }
}
static void wo_pump(void)
{
    WORD n;
    if (!S->wr && S->dec && !S->paused)
        st_write(0, 0, 0);              /* was der Dekoder noch hat       */
    while (S->wr && !S->paused) {
        LPWAVEHDR h = S->wr;
        DWORD left = h->dwBufferLength - S->wpos;
        DWORD at = OFFOF(h->lpData) + S->wpos;  /* Kacheln, __AHINCR 8 */
        WORD off = LOWORD(at);
        if (left > 0x8000UL)
            left = 0x8000UL;
        if ((DWORD)off + left > 0x10000UL)
            left = 0x10000UL - off;
        if (left) {
            if (left < S->align && !S->dec) {   /* Bruchstueck eines Werts */
                if (h->dwBufferLength - S->wpos >= S->align) {
                    WORD FAR *z = (WORD FAR *)S->buf;   /* ueber die Kante */
                    BYTE FAR *q = MKFP(SELOF(h->lpData) + HIWORD(at) * 8, off);
                    BYTE i;
                    for (i = 0; i < S->align; i++)
                        ((BYTE FAR *)z)[i] = i < left ? q[i] :
                            ((BYTE FAR *)MKFP(SELOF(h->lpData) + (HIWORD(at) + 1) * 8, 0))[i - (WORD)left];
                    if (!st_write(mm_sel, OFFOF(S->buf), S->align))
                        return;
                    S->wpos += S->align;
                } else
                    S->wpos = h->dwBufferLength;        /* Rest am Ende  */
                if (S->wpos < h->dwBufferLength)
                    continue;
                goto voll;
            }
            n = st_write(SELOF(h->lpData) + HIWORD(at) * 8, off, (WORD)left);
            if (!n)
                return;                 /* Vorrat voll */
            S->wpos += n;
            if (S->wpos < h->dwBufferLength)
                continue;
        }
    voll:
        /* Puffer ganz geschrieben: Schleife? */
        if (h->dwFlags & WHDR_BEGINLOOP) {
            S->loopstart = h;
            if (!S->loops)
                S->loops = h->dwLoops;
        }
        if ((h->dwFlags & WHDR_ENDLOOP) && S->loopstart && S->loops > 1) {
            S->loops--;
            S->wr = S->loopstart;
            S->wpos = 0;
            continue;
        }
        if (h->dwFlags & WHDR_ENDLOOP) {
            S->loopstart = 0;
            S->loops = 0;
        }
        h->reserved = (WORD)(mm_qticks() + st_lag());
        S->wr = h->lpNext;
        S->wpos = 0;
    }
}

WORD API waveOutGetNumDevs(void) { return (mm_caps() & AUDCAP_PCM) ? 1 : 0; }

WORD API waveOutGetDevCaps(WORD dev, void FAR *p, WORD sz)
{
    static BYTE c[52];
    if (dev != 0 && dev != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (!waveOutGetNumDevs())
        return MMSYSERR_NODRIVER;
    fmemset(c, 0, sizeof(c));
    c[0] = 2; c[2] = 1;                         /* wMid, wPid (Creative)   */
    c[4] = 0x0A; c[5] = 3;                      /* Version 3.10            */
    fstrncpy((char FAR *)&c[6], "AT-DOS Wave (FAPI)", 32);
    *(DWORD *)&c[38] = 0x0FFFUL;                /* 11/22/44 kHz, 8/16, mono/stereo */
    *(WORD *)&c[42] = 2;
    *(DWORD *)&c[44] = 0x0004UL;                /* WAVECAPS_VOLUME         */
    fmemcpy(p, c, sz < sizeof(c) ? sz : sizeof(c));
    return 0;
}

static WORD waveOutOpen_u(WORD FAR *ph, WORD dev, const WAVEFMT FAR *f,
                     DWORD cb, DWORD inst, DWORD flags)
{
    WORD r;
    if (!mm_init())
        return MMSYSERR_NOMEM;
    if (dev != 0 && dev != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (!waveOutGetNumDevs())
        return MMSYSERR_NODRIVER;
    if (!f || mm_fmtany(f))
        return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY)
        return 0;
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_WINDOW && !IsWindow(LOWORD(cb)))
        return MMSYSERR_INVALPARAM;
    if (S->wo_open || S->owner >= 3)
        return MMSYSERR_ALLOCATED;
    if (S->owner == 2) {                        /* sndPlaySound weicht     */
        S->snd = 0;
        if (S->fh) { DosClose(S->fh); S->fh = 0; }
        st_close();
    }
    if ((r = st_open(f, 1)) != 0)
        return r;
    S->wo_open = 1;
    S->paused = 0;
    S->wo_task = cur_task;
    S->cb = (flags & CALLBACK_TYPEMASK) ? cb : 0;
    S->inst = inst;
    S->woflags = flags;
    S->head = S->tail = S->wr = S->loopstart = 0;
    S->wpos = S->loops = 0;
    if (ph)
        *ph = HWO;
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        if (cb && cur_task >= 0)
            mm_cbcall(cb, HWO, MM_WOM_OPEN, inst, 0, 0, cur_task);
    } else
        mm_cbfire(cb, flags, cur_task, HWO, MM_WOM_OPEN, inst, 0);
    return 0;
}
WORD API waveOutOpen(WORD FAR *ph, WORD dev, const PCMWAVEFORMAT FAR *f,
                     DWORD cb, DWORD inst, DWORD flags)
{
    WORD r;
    mm_lock();
    r = waveOutOpen_u(ph, dev, (const WAVEFMT FAR *)f, cb, inst, flags);
    mm_unlock();
    return r;
}

static int wo_ok(WORD h) { return mm_sel && S->wo_open && h == HWO; }

static WORD waveOutClose_u(WORD h)
{
    DWORD fl;
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (S->head)
        return WAVERR_STILLPLAYING;
    fl = S->woflags;
    st_close();
    dec_drop();
    S->wo_open = 0;
    if ((fl & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        if (S->cb && cur_task >= 0)
            mm_cbcall(S->cb, HWO, MM_WOM_CLOSE, S->inst, 0, 0, cur_task);
    } else
        mm_cbfire(S->cb, fl, cur_task, HWO, MM_WOM_CLOSE, S->inst, 0);
    return 0;
}
WORD API waveOutClose(WORD h)
{
    WORD r;
    mm_lock();
    r = waveOutClose_u(h);
    mm_unlock();
    return r;
}
WORD API waveOutPrepareHeader(WORD h, LPWAVEHDR w, WORD sz)
{
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w || sz < sizeof(WAVEHDR))
        return MMSYSERR_INVALPARAM;
    w->dwFlags |= WHDR_PREPARED;
    return 0;
}
WORD API waveOutUnprepareHeader(WORD h, LPWAVEHDR w, WORD sz)
{
    (void)sz;
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w)
        return MMSYSERR_INVALPARAM;
    if (w->dwFlags & WHDR_INQUEUE)
        return WAVERR_STILLPLAYING;
    w->dwFlags &= ~WHDR_PREPARED;
    return 0;
}
static WORD waveOutWrite_u(WORD h, LPWAVEHDR w, WORD sz)
{
    (void)sz;
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w)
        return MMSYSERR_INVALPARAM;
    if (!(w->dwFlags & WHDR_PREPARED))
        return WAVERR_UNPREPARED;
    if (w->dwFlags & WHDR_INQUEUE)      /* steht schon in der Schlange   */
        return WAVERR_STILLPLAYING;
    w->dwFlags = (w->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
    w->lpNext = 0;
    w->reserved = 0;
    if (S->tail)
        S->tail->lpNext = w;
    else
        S->head = w;
    S->tail = w;
    if (!S->wr) {
        S->wr = w;
        S->wpos = 0;
    }
    st_clock();
    wo_pump();
    return 0;
}
WORD API waveOutWrite(WORD h, LPWAVEHDR w, WORD sz)
{
    WORD r;
    mm_lock();
    r = waveOutWrite_u(h, w, sz);
    mm_unlock();
    return r;
}
WORD API waveOutPause(WORD h)   { if (!wo_ok(h)) return MMSYSERR_INVALHANDLE; S->paused = 1; return 0; }
WORD API waveOutRestart(WORD h) { if (!wo_ok(h)) return MMSYSERR_INVALHANDLE; S->paused = 0; return 0; }
static WORD waveOutReset_u(WORD h)
{
    static PCMWAVEFORMAT f;
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    /* Strom neu oeffnen: der Vorrat in der Karte verstummt */
    f.wFormatTag = 1; f.nChannels = S->ch; f.nSamplesPerSec = S->rate;
    f.wBitsPerSample = S->bits;
    fapi_call(NKD_AUDIO, AUD_CLOSE, 0, 0);
    S->owner = 0;
    if (S->dec)
        dec_op(WD_FLUSH);
    if (st_card(&f, 1))
        S->dec = 0;
    S->wr = 0;
    S->loopstart = 0;
    S->loops = 0;
    wo_retire(1);
    S->paused = 0;
    return 0;
}
WORD API waveOutReset(WORD h)
{
    WORD r;
    mm_lock();
    r = waveOutReset_u(h);
    mm_unlock();
    return r;
}
WORD API waveOutBreakLoop(WORD h)
{
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    if (S->loopstart)                   /* sonst liefe die naechste      */
        S->loops = 1;                   /* Schleife nur einmal           */
    mm_unlock();
    return 0;
}
static WORD waveOutGetPosition_u(WORD h, void FAR *mt, WORD sz)
{
    WORD FAR *t = mt;
    DWORD b;
    (void)sz;
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    st_clock();
    b = st_pos();
    if (t[0] == 1) {                            /* TIME_MS */
        *(DWORD FAR *)(t + 1) = mm_stms();
    } else if (t[0] == 2) {                     /* TIME_SAMPLES */
        *(DWORD FAR *)(t + 1) = (S->pcmw - S->backlog) / S->align;
    } else {
        t[0] = 4;                               /* TIME_BYTES */
        *(DWORD FAR *)(t + 1) = b;
    }
    return 0;
}
WORD API waveOutGetPosition(WORD h, void FAR *mt, WORD sz)
{
    WORD r;
    mm_lock();
    r = waveOutGetPosition_u(h, mt, sz);
    mm_unlock();
    return r;
}
WORD API waveOutGetVolume(WORD dev, DWORD FAR *v)
{
    WORD x = fapi_call(NKD_AUDIO, AUD_MIXER, AUDMIX_WAVE, 0xFFFF);
    if (dev && dev != 0xFFFF && dev != HWO)
        return MMSYSERR_BADDEVICEID;
    if (NK_FAILED(x))
        x = 100;
    x = (WORD)((DWORD)x * 0xFFFF / 100);
    *v = MAKELONG(x, x);
    return 0;
}
WORD API waveOutSetVolume(WORD dev, DWORD v)
{
    WORD l = LOWORD(v), r = HIWORD(v);
    if (dev && dev != 0xFFFF && dev != HWO)
        return MMSYSERR_BADDEVICEID;
    fapi_call(NKD_AUDIO, AUD_MIXER, AUDMIX_WAVE, (WORD)(((DWORD)(l > r ? l : r) * 100) / 0xFFFF));
    return 0;
}
WORD API waveOutGetID(WORD h, WORD FAR *id)
{
    if (!wo_ok(h))
        return MMSYSERR_INVALHANDLE;
    *id = 0;
    return 0;
}
WORD API waveOutGetPitch(WORD h, DWORD FAR *p) { (void)h; (void)p; return MMSYSERR_NOTSUPPORTED; }
WORD API waveOutSetPitch(WORD h, DWORD p) { (void)h; (void)p; return MMSYSERR_NOTSUPPORTED; }
WORD API waveOutGetPlaybackRate(WORD h, DWORD FAR *p) { (void)h; (void)p; return MMSYSERR_NOTSUPPORTED; }
WORD API waveOutSetPlaybackRate(WORD h, DWORD p) { (void)h; (void)p; return MMSYSERR_NOTSUPPORTED; }
DWORD API waveOutMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return MMSYSERR_NOTSUPPORTED; }

static const char *const mmerr[] = {
    "Kein Fehler.", "Unbekannter Fehler.", "Ung\xFCltige Ger\xE4tekennung.",
    "Treiber nicht aktiviert.", "Ger\xE4t ist bereits belegt.",
    "Ung\xFCltige Zugriffsnummer.", "Kein Treiber installiert.",
    "Nicht gen\xFCgend Arbeitsspeicher.", "Funktion wird nicht unterst\xFCtzt.",
    "Fehlernummer au\xDF" "erhalb des Bereichs.", "Ung\xFCltiges Flag.",
    "Ung\xFCltiger Parameter."
};
WORD mm_errtext(WORD e, LPSTR buf, WORD n)
{
    const char *s;
    if (!buf || !n)
        return MMSYSERR_INVALPARAM;
    if (e < sizeof(mmerr) / sizeof(mmerr[0]))
        s = mmerr[e];
    else if (e == WAVERR_BADFORMAT)
        s = "Das Format wird nicht unterst\xFCtzt.";
    else if (e == WAVERR_STILLPLAYING)
        s = "Es wird noch abgespielt.";
    else if (e == WAVERR_UNPREPARED)
        s = "Der Puffer ist nicht vorbereitet.";
    else {
        buf[0] = 0;
        return 9;                               /* MMSYSERR_BADERRNUM */
    }
    fstrncpy(buf, s, n);
    return 0;
}
WORD API waveOutGetErrorText(WORD e, LPSTR buf, WORD n) { return mm_errtext(e, buf, n); }
WORD API waveInGetErrorText(WORD e, LPSTR buf, WORD n) { return mm_errtext(e, buf, n); }
/* ---- waveIn (6.6, docs/MULTIMEDIA.md Stufe 2) ---------------------------
   Aufnahme ueber die Audio-FAPI (AUD_RECOPEN/AUD_READ). AUD_READ wartet
   auf die Karte, deshalb liest ein eigener Thread (zeitkritisch wie der
   Tonthread) in einen Zwischenpuffer und verteilt dann unter der Sperre
   auf die Puffer des Programms. Volle Puffer kommen in wi_dq; MM_WIM_DATA
   schickt die Hauptschleife (mm_pump) - Rueckrufe wie bei waveOut nur im
   Zusammenhang des Programms. Kein Puffer in der Schlange: die Daten
   gehen verloren (wie bei Windows). Waehrend der Aufnahme ist keine
   Wiedergabe zu hoeren (der Kernel laesst sie stumm weiterlaufen). */
static BYTE thr_on;
#define WI_BUF  4096
#ifndef THR_STK
#define THR_STK 2048
#endif
static WORD wi_ss, wi_sel;              /* Stapel und Zwischenpuffer      */
static BYTE wi_thr;                     /* 1 laeuft, 2 ging nicht         */
static BYTE wi_rec;                     /* Aufnahme beim Kernel offen     */
static WORD wi_chunk;

WORD API waveInGetNumDevs(void) { return (mm_caps() & AUDCAP_REC) ? 1 : 0; }
WORD API waveInGetDevCaps(WORD dev, void FAR *p, WORD sz)
{
    static BYTE c[44];
    if (dev != 0 && dev != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (!waveInGetNumDevs())
        return MMSYSERR_NODRIVER;
    fmemset(c, 0, sizeof(c));
    c[0] = 2; c[2] = 1;
    c[4] = 0x0A; c[5] = 3;
    fstrncpy((char FAR *)&c[6], "AT-DOS Aufnahme (FAPI)", 32);
    *(DWORD *)&c[38] = 0x0FFFUL;
    *(WORD *)&c[42] = 2;
    fmemcpy(p, c, sz < sizeof(c) ? sz : sizeof(c));
    return 0;
}
static int wi_ok(WORD h) { return mm_sel && S->wi_open && h == HWI; }

/* Thread: Karte lesen, verteilen */
static void wi_take(WORD n)
{
    WORD k, off = 0;
    while (n && S->wi_head && S->wi_dn < NWID) {
        LPWAVEHDR h = S->wi_head;
        DWORD left = h->dwBufferLength - h->dwBytesRecorded;
        DWORD at = OFFOF(h->lpData) + h->dwBytesRecorded;   /* __AHINCR 8 */
        WORD o = LOWORD(at);
        k = left < n ? (WORD)left : n;
        if ((DWORD)o + k > 0x10000UL)
            k = (WORD)(0x10000UL - o);
        fmemcpy(MKFP(SELOF(h->lpData) + HIWORD(at) * 8, o), MKFP(wi_sel, off), k);
        h->dwBytesRecorded += k;
        S->wi_bytes += k;
        off += k;
        n -= k;
        if (h->dwBytesRecorded >= h->dwBufferLength) {
            S->wi_head = h->lpNext;
            if (!S->wi_head)
                S->wi_tail = 0;
            S->wi_dq[S->wi_dn++] = h;
        }
    }
}
static void __far wi_thread(void)
{
    WORD n;
    for (;;) {
        if (!wi_rec) {
            DosSleep(50);
            continue;
        }
        n = fapi_sel(NKD_AUDIO, wi_sel, AUD_READ, 0, wi_chunk);
        if (NK_FAILED(n) || !n) {
            DosSleep(20);
            continue;
        }
        mm_lock();
        if (S->wi_run)
            wi_take(n);
        mm_unlock();
    }
}
static int wi_thr_start(void)
{
    static struct fapi_thread tc;
    static struct fapi_prty pr;
    void (__far *fn)(void) = wi_thread;
    WORD r;
    if (wi_thr)
        return wi_thr == 1;
    if (thr_on != 1)                    /* Sperre gibt es nur mit Tonthread */
        return 0;
    wi_thr = 2;
    if ((wi_ss = seg_new(THR_STK)) == 0)
        return 0;
    if ((wi_sel = seg_new(WI_BUF)) == 0) {
        seg_del(wi_ss);
        return 0;
    }
    tc.ip = OFFOF(fn);
    tc.cs = SELOF(fn);
    tc.sp = THR_STK;
    tc.ss = wi_ss;
    tc.ds = gui_ds;
    r = DosCreateThread(&tc);
    if (NK_FAILED(r)) {
        seg_del(wi_sel);
        seg_del(wi_ss);
        return 0;
    }
    pr.scope = PRTYS_THREAD;
    pr.cls = PRTYC_TIMECRITICAL;
    pr.delta = 0;
    pr.id = r;
    fapi_call(NK_PRTY, PRTY_SET, (WORD)&pr, 0);
    wi_thr = 1;
    return 1;
}
/* Aufnahme beim Kernel an/aus */
static WORD wi_kstart(void)
{
    static struct fapi_audfmt af;
    WORD c;
    af.rate = (WORD)S->wi_f.nSamplesPerSec;
    af.channels = (BYTE)S->wi_f.nChannels;
    af.bits = (BYTE)S->wi_f.wBitsPerSample | AUD_SMALL;     /* ~30 ms   */
    if (NK_FAILED(fapi_call(NKD_AUDIO, AUD_RECOPEN, (WORD)&af, 0)))
        return MMSYSERR_ALLOCATED;
    c = (WORD)(S->wi_f.nSamplesPerSec / 32) * S->wi_f.nChannels *
        (S->wi_f.wBitsPerSample >> 3);
    if (c < 256) c = 256;
    if (c > WI_BUF) c = WI_BUF;
    wi_chunk = c;
    wi_rec = 1;
    return 0;
}
static void wi_kstop(void)
{
    if (wi_rec) {
        wi_rec = 0;
        fapi_call(NKD_AUDIO, AUD_RECCLOSE, 0, 0);
    }
}
static void wi_retire(void);
/* alle Puffer zurueck (waveInReset/Close/Task-Ende): als fertig melden */
static void wi_flush(void)
{
    while (S->wi_head) {
        LPWAVEHDR h = S->wi_head;
        if (S->wi_dn == NWID)           /* Platz schaffen, Reihe bleibt  */
            wi_retire();
        S->wi_head = h->lpNext;
        S->wi_dq[S->wi_dn++] = h;
    }
    S->wi_tail = 0;
}
/* Hauptschleife: MM_WIM_DATA */
static void mr_data(LPWAVEHDR h);
static void wi_retire(void)
{
    BYTE i, n = S->wi_dn;
    S->wi_dn = 0;
    for (i = 0; i < n; i++) {
        LPWAVEHDR h = S->wi_dq[i];
        h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
        if (S->wi_mci)
            mr_data(h);
        else
            mm_cbfire(S->wi_cb, S->wi_flags, S->wi_task, HWI, MM_WIM_DATA, S->wi_inst, (DWORD)h);
    }
}

static WORD waveInOpen_u(WORD FAR *ph, WORD dev, const PCMWAVEFORMAT FAR *f,
                         DWORD cb, DWORD inst, DWORD flags)
{
    if (!mm_init())
        return MMSYSERR_NOMEM;
    if (dev != 0 && dev != 0xFFFF)
        return MMSYSERR_BADDEVICEID;
    if (!waveInGetNumDevs())
        return MMSYSERR_NODRIVER;
    if (!f || fmt_ok(f))
        return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY)
        return 0;
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_WINDOW && !IsWindow(LOWORD(cb)))
        return MMSYSERR_INVALPARAM;
    if (S->wi_open)
        return MMSYSERR_ALLOCATED;
    if (!wi_thr_start())
        return MMSYSERR_NOMEM;
    fmemcpy(&S->wi_f, f, sizeof(PCMWAVEFORMAT));
    S->wi_open = 1;
    S->wi_run = 0;
    S->wi_dn = 0;
    S->wi_task = cur_task;
    S->wi_cb = (flags & CALLBACK_TYPEMASK) ? cb : 0;
    S->wi_inst = inst;
    S->wi_flags = flags;
    S->wi_head = S->wi_tail = 0;
    S->wi_bytes = 0;
    if (ph)
        *ph = HWI;
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        if (cb && cur_task >= 0)
            mm_cbcall(cb, HWI, MM_WIM_OPEN, inst, 0, 0, cur_task);
    } else
        mm_cbfire(cb, flags, cur_task, HWI, MM_WIM_OPEN, inst, 0);
    return 0;
}
WORD API waveInOpen(WORD FAR *ph, WORD dev, const PCMWAVEFORMAT FAR *f,
                    DWORD cb, DWORD inst, DWORD flags)
{
    WORD r;
    mm_lock();
    r = waveInOpen_u(ph, dev, f, cb, inst, flags);
    mm_unlock();
    return r;
}
static void wi_close_u(void)
{
    S->wi_run = 0;
    wi_kstop();
    wi_flush();
    wi_retire();
    S->wi_open = 0;
}
WORD API waveInClose(WORD h)
{
    DWORD fl;
    mm_lock();
    if (!wi_ok(h)) {
        mm_unlock();
        return MMSYSERR_INVALHANDLE;
    }
    if (S->wi_head) {
        mm_unlock();
        return WAVERR_STILLPLAYING;
    }
    fl = S->wi_flags;
    wi_close_u();
    mm_unlock();
    if ((fl & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        if (S->wi_cb && cur_task >= 0)
            mm_cbcall(S->wi_cb, HWI, MM_WIM_CLOSE, S->wi_inst, 0, 0, cur_task);
    } else
        mm_cbfire(S->wi_cb, fl, cur_task, HWI, MM_WIM_CLOSE, S->wi_inst, 0);
    return 0;
}
WORD API waveInPrepareHeader(WORD h, LPWAVEHDR w, WORD s)
{
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w || s < sizeof(WAVEHDR))
        return MMSYSERR_INVALPARAM;
    w->dwFlags |= WHDR_PREPARED;
    return 0;
}
WORD API waveInUnprepareHeader(WORD h, LPWAVEHDR w, WORD s)
{
    (void)s;
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w)
        return MMSYSERR_INVALPARAM;
    if (w->dwFlags & WHDR_INQUEUE)
        return WAVERR_STILLPLAYING;
    w->dwFlags &= ~WHDR_PREPARED;
    return 0;
}
WORD API waveInAddBuffer(WORD h, LPWAVEHDR w, WORD s)
{
    (void)s;
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    if (!w)
        return MMSYSERR_INVALPARAM;
    if (!(w->dwFlags & WHDR_PREPARED))
        return WAVERR_UNPREPARED;
    if (w->dwFlags & WHDR_INQUEUE)
        return WAVERR_STILLPLAYING;
    mm_lock();
    w->dwFlags = (w->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
    w->dwBytesRecorded = 0;
    w->lpNext = 0;
    if (S->wi_tail)
        S->wi_tail->lpNext = w;
    else
        S->wi_head = w;
    S->wi_tail = w;
    mm_unlock();
    return 0;
}
WORD API waveInStart(WORD h)
{
    WORD r = 0;
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    if (!wi_rec)
        r = wi_kstart();
    if (!r)
        S->wi_run = 1;
    mm_unlock();
    return r;
}
/* Stop: der angefangene Puffer kommt zurueck, der Rest bleibt stehen */
WORD API waveInStop(WORD h)
{
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    S->wi_run = 0;
    wi_kstop();
    if (S->wi_head && S->wi_head->dwBytesRecorded) {
        LPWAVEHDR w = S->wi_head;
        if (S->wi_dn == NWID)
            wi_retire();
        S->wi_head = w->lpNext;
        if (!S->wi_head)
            S->wi_tail = 0;
        S->wi_dq[S->wi_dn++] = w;
    }
    mm_unlock();
    return 0;
}
WORD API waveInReset(WORD h)
{
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    mm_lock();
    S->wi_run = 0;
    wi_kstop();
    wi_flush();
    wi_retire();
    S->wi_bytes = 0;
    mm_unlock();
    return 0;
}
WORD API waveInGetPosition(WORD h, void FAR *mt, WORD sz)
{
    WORD FAR *t = mt;
    DWORD b, bps;
    (void)sz;
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    b = S->wi_bytes;
    bps = S->wi_f.nSamplesPerSec * S->wi_f.nChannels * (S->wi_f.wBitsPerSample >> 3);
    if (t[0] == 1)
        *(DWORD FAR *)(t + 1) = bps ? (b / bps) * 1000 + (b % bps) * 1000 / bps : 0;
    else if (t[0] == 2)
        *(DWORD FAR *)(t + 1) = b / (S->wi_f.nChannels * (S->wi_f.wBitsPerSample >> 3));
    else {
        t[0] = 4;
        *(DWORD FAR *)(t + 1) = b;
    }
    return 0;
}
WORD API waveInGetID(WORD h, WORD FAR *id)
{
    if (!wi_ok(h))
        return MMSYSERR_INVALHANDLE;
    *id = 0;
    return 0;
}
DWORD API waveInMessage(WORD h, WORD m, DWORD a, DWORD b) { (void)h; (void)m; (void)a; (void)b; return MMSYSERR_NOTSUPPORTED; }

/* ---- sndPlaySound ----------------------------------------------------- */
static void snd_stop(void)
{
    if (!mm_sel)
        return;
    if (S->owner == 2) {
        st_close();
        dec_drop();
    }
    if (S->fh) {
        DosClose(S->fh);
        S->fh = 0;
    }
    S->snd = 0;
}
/* Zeiger in einen Block ueber 64 KB (Kacheln, __AHINCR 8) */
static const void FAR *mm_hadd(const void FAR *p, DWORD n)
{
    n += OFFOF(p);
    return MKFP(SELOF(p) + HIWORD(n) * 8, LOWORD(n));
}
/* RIFF/WAVE im Puffer bzw. ueber die Datei: fmt und data finden */
static int snd_parse(WORD fh, int mem, WAVEFMT FAR *f, DWORD FAR *ds, DWORD FAR *dl)
{
    static BYTE hd[8];
    DWORD p = 12, sz, end, fact = 0;
    const BYTE FAR *m = S->mp;
#define MEMP(o) ((const BYTE FAR *)mm_hadd(m, o))
    if (mem) {
        if (*(DWORD FAR *)m != 0x46464952UL || *(DWORD FAR *)(m + 8) != 0x45564157UL)
            return 0;
        end = *(DWORD FAR *)(m + 4) + 8;
    } else {
        if (fapi_sel(NK_READ, mm_sel, fh, OFFOF(S->buf), 12) != 12)
            return 0;
        if (*(DWORD FAR *)S->buf != 0x46464952UL || *(DWORD FAR *)(S->buf + 8) != 0x45564157UL)
            return 0;
        end = *(DWORD FAR *)(S->buf + 4) + 8;
    }
    fmemset(f, 0, sizeof(*f));
    while (p + 8 <= end) {
        if (mem)
            fmemcpy(hd, MEMP(p), 8);
        else {
            S->seekpos = p;
            fapi_sel(NK_SEEK, mm_sel, fh, OFFOF(&S->seekpos), 0);
            if (fapi_sel(NK_READ, mm_sel, fh, OFFOF(S->buf), 8) != 8)
                return 0;
            fmemcpy(hd, S->buf, 8);
        }
        sz = *(DWORD *)(hd + 4);
        if (sz > end && *(DWORD *)hd != 0x61746164UL)
            return 0;                           /* p liefe ueber         */
        if (*(DWORD *)hd == 0x20746D66UL) {     /* "fmt " */
            if (mem)
                fmemcpy(f, MEMP(p + 8), sz < sizeof(*f) ? (WORD)sz : sizeof(*f));
            else
                fapi_sel(NK_READ, mm_sel, fh, OFFOF(S->buf),
                         sz < sizeof(*f) ? (WORD)sz : sizeof(*f)),
                fmemcpy(f, S->buf, sz < sizeof(*f) ? (WORD)sz : sizeof(*f));
        } else if (*(DWORD *)hd == 0x74636166UL && sz >= 4 && f->f.nSamplesPerSec) {
            if (mem)                            /* "fact": Zahl der Werte */
                fact = *(DWORD FAR *)MEMP(p + 8);
            else if (fapi_sel(NK_READ, mm_sel, fh, OFFOF(S->buf), 4) == 4)
                fact = *(DWORD FAR *)S->buf;
        } else if (*(DWORD *)hd == 0x61746164UL) {  /* "data" */
            *ds = p + 8;
            *dl = sz;
            if (*ds + sz > end)
                *dl = end > *ds ? end - *ds : 0;
            if (f->f.wFormatTag >= 0x50 && fact) {      /* MPEG: wirkliche  */
                DWORD ms = fact / f->f.nSamplesPerSec * 1000 +
                           fact % f->f.nSamplesPerSec * 1000 / f->f.nSamplesPerSec;
                if (ms > 100)                           /* mittlere Rate    */
                    f->f.nAvgBytesPerSec = *dl / ms * 1000 + *dl % ms * 1000 / ms;
            }
            if (f->f.wFormatTag != 1)
                f->f.nAvgBytesPerSec = dec_avg(f);
            return f->f.wFormatTag != 0 && f->f.nBlockAlign;
        }
        p += 8 + sz + (sz & 1);
    }
    return 0;
}
static void snd_rewind(void)
{
    S->dleft = S->dlen;
    S->bpos = S->blen = 0;
    if (!S->smem) {
        S->seekpos = S->dstart;
        fapi_sel(NK_SEEK, mm_sel, S->fh, OFFOF(&S->seekpos), 0);
    }
}
/* Daten weiterreichen; -> 0 fertig */
static int snd_pump(WORD fh, int mem, int loop)
{
    for (;;) {
        WORD n, w;
        if (S->bpos == S->blen) {
            if (!S->dleft) {
                if (!loop || S->dlen < S->align)
                    return 0;
                snd_rewind();
                continue;
            }
            n = S->dleft > SBUF ? SBUF : (WORD)S->dleft;    /* 4096: ganze Werte */
            if (mem) {
                DWORD o = S->dstart + (S->dlen - S->dleft) + OFFOF(S->mp);
                w = (DWORD)LOWORD(o) + n > 0x10000UL ? (WORD)(0x10000UL - LOWORD(o)) : n;
                fmemcpy(S->buf, MKFP(SELOF(S->mp) + HIWORD(o) * 8, LOWORD(o)), w);
                if (w < n)                      /* ueber die 64-KB-Kante   */
                    fmemcpy(S->buf + w, MKFP(SELOF(S->mp) + HIWORD(o) * 8 + 8, 0), n - w);
            } else {
                n = fapi_sel(NK_READ, mm_sel, fh, OFFOF(S->buf), n);
                if (NK_FAILED(n) || !n) {
                    S->dleft = 0;               /* abgeschnittene Datei    */
                    return 0;
                }
            }
            S->dleft -= n;
            S->bpos = 0;
            S->blen = n;
        }
        if (!S->dec && S->blen - S->bpos < S->align) {
            S->bpos = S->blen;                  /* halber Wert am Ende     */
            continue;
        }
        w = st_write(mm_sel, OFFOF(S->buf) + S->bpos, S->blen - S->bpos);
        if (!w)
            return 1;
        S->bpos += w;
    }
}

/* Name -> Datei: WIN.INI [sounds] (Eintrag vor dem Komma), sonst Pfad */
static int snd_find(LPCSTR name, WORD fl)
{
    WORD i;
    GetProfileString("sounds", name, "", S->prof, sizeof(S->prof));
    for (i = 0; S->prof[i] && S->prof[i] != ','; i++)
        ;
    S->prof[i] = 0;
    if (S->prof[0] && fstricmp(S->prof, "none") && path_find(S->prof, S->path, sizeof(S->path)))
        return 1;
    if (path_find(name, S->path, sizeof(S->path)))
        return 1;
    if (fl & SND_NODEFAULT)
        return 0;
    GetProfileString("sounds", "SystemDefault", "", S->prof, sizeof(S->prof));
    for (i = 0; S->prof[i] && S->prof[i] != ','; i++)
        ;
    S->prof[i] = 0;
    return S->prof[0] && path_find(S->prof, S->path, sizeof(S->path));
}

static BOOL sndPlaySound_u(LPCSTR name, WORD fl)
{
    static WAVEFMT __far f;
    if (!mm_init())
        return 0;
    if (!name) {
        snd_stop();
        return 1;
    }
    if (S->wo_open || S->owner >= 3)    /* Geraet gehoert waveOut/MCI    */
        return 0;
    if (S->snd && (fl & SND_NOSTOP))
        return 0;
    snd_stop();
    S->smem = (fl & SND_MEMORY) != 0;
    S->sloop = (fl & SND_LOOP) && (fl & SND_ASYNC);
    S->smtask = own_task();
    if (S->smem)
        S->mp = (const BYTE FAR *)name;
    else {
        WORD h;
        if (!snd_find(name, fl))
            return 0;
        h = fapi_sel(NK_OPEN, mm_sel, OFFOF(S->path), 0, 0);
        if (NK_FAILED(h))
            return 0;
        S->fh = h;
    }
    if (!snd_parse(S->fh, S->smem, &f, &S->dstart, &S->dlen) || st_open(&f, 2)) {
        snd_stop();
        return 0;
    }
    S->snd = 1;
    snd_rewind();
    if (fl & SND_ASYNC)
        return 1;
    /* synchron: hier abspielen, dann warten, bis es verklungen ist */
    while (snd_pump(S->fh, S->smem, S->sloop)) {
        DosSleep(10);
        st_clock();
    }
    while (!mm_stidle()) {
        DosSleep(10);
        st_clock();
    }
    snd_stop();
    return 1;
}
BOOL API sndPlaySound(LPCSTR name, WORD fl)
{
    BOOL r;
    mm_lock();
    r = sndPlaySound_u(name, fl);
    mm_unlock();
    return r;
}


/* ---- MCI waveaudio: eine geladene Datei ------------------------------- */
/* ein anderes Geraet kommt an die Reihe (mci.c). alt = der Stand des
   bisherigen; spielt oder nimmt es auf, gehoert die Karte so lange
   niemandem (Besitzer 5), bis es wieder dran ist */
void mw_swap(struct mwst FAR *alt, struct mwst FAR *neu)
{
    if (!mm_init())
        return;
    if (alt)
        fmemcpy(alt, &S->w, sizeof(struct mwst));
    fmemcpy(&S->w, neu, sizeof(struct mwst));
}
WORD mw_load(LPCSTR path)
{
    WORD h;
    if (!mm_init())
        return MCIERR_OUT_OF_MEMORY;
    mw_unload();
    fstrncpy(S->prof, path, sizeof(S->prof));
    h = fapi_sel(NK_OPEN, mm_sel, OFFOF(S->prof), 0, 0);
    if (NK_FAILED(h))
        return MCIERR_FILE_NOT_FOUND;
    if (!snd_parse(h, 0, &S->mw_x, &S->mw_dstart, &S->mw_dlen) || mm_fmtany(&S->mw_x)) {
        DosClose(h);
        return MCIERR_INVALID_FILE;
    }
    S->mw_fh = h;
    S->mw_pos = 0;
    S->mw_done = 0;
    return 0;
}
void mw_unload(void)
{
    if (!mm_sel)
        return;
    mw_halt();
    dec_drop();
    if (S->mw_fh)
        DosClose(S->mw_fh);
    S->mw_fh = 0;
    S->mw_dlen = 0;
}
int mw_playing(void) { return mm_sel && S->owner == 3; }
/* from/to in Byte der Daten */
WORD mw_play(DWORD from, DWORD to)
{
    if (!mm_sel || !S->mw_fh)
        return MCIERR_FILE_NOT_FOUND;
    if (S->wi_mci && !S->mr_on)         /* ein anderes Geraet nimmt auf  */
        return MCIERR_WAVE_OUTPUTSINUSE;
    if (S->wo_open || S->owner >= 4)    /* waveOut, AVI-Ton, anderes MCI */
        return MCIERR_WAVE_OUTPUTSINUSE;
    mw_halt();
    if (S->owner == 2)
        snd_stop();
    if (to > S->mw_dlen)
        to = S->mw_dlen;
    from -= from % S->mw_f.nBlockAlign;
    if (from > to)
        from = to;
    if (st_open(&S->mw_x, 3))
        return MCIERR_WAVE_OUTPUTSINUSE;
    S->mw_base = from;
    S->mw_to = to;
    S->mw_done = 0;
    S->dleft = to - from;
    S->bpos = S->blen = 0;
    S->seekpos = S->mw_dstart + from;
    fapi_sel(NK_SEEK, mm_sel, S->mw_fh, OFFOF(&S->seekpos), 0);
    snd_pump(S->mw_fh, 0, 0);
    return 0;
}
DWORD mw_where(void)
{
    DWORD p;
    if (!mm_sel)
        return 0;
    if (S->owner != 3)
        return S->mw_pos;
    st_clock();
    p = S->mw_base + st_pos();
    return p > S->mw_to ? S->mw_to : p;
}
void mw_halt(void)
{
    if (!mm_sel || S->owner != 3)
        return;
    S->mw_pos = mw_where();
    st_close();
}
void mw_seek(DWORD b)
{
    if (!mm_sel)
        return;
    mw_halt();
    S->mw_pos = b > S->mw_dlen ? S->mw_dlen : b - b % S->mw_f.nBlockAlign;
}
void mm_cbopen(DWORD cb, DWORD flags, WORD h, WORD msg, DWORD inst)
{
    if ((flags & CALLBACK_TYPEMASK) == CALLBACK_FUNCTION) {
        if (cb && cur_task >= 0)
            mm_cbcall(cb, h, msg, inst, 0, 0, cur_task);
    } else
        mm_cbfire(cb, flags, cur_task, h, msg, inst, 0);
}

/* ---- MCI waveaudio: Aufnahme (6.6) --------------------------------------
   record schreibt ueber waveIn (zwei Puffer zu 8 KB, Besitzer MCI) in eine
   Zwischendatei im TEMP-Verzeichnis, die gleich eine WAV-Datei ist (Kopf
   44 Byte, Laengen beim Stoppen nachgetragen) - danach spielt waveaudio
   sie wie jede andere. Ein weiteres record haengt an (wie der Klangrecorder
   von Windows 3.1, der ans Ende anfuegt), auf eine geladene Datei folgt
   eine neue Aufnahme. save kopiert die Zwischendatei. */
#define MR_BUF  8192
static WORD mr_hdr(void)                /* RIFF-Kopf fuer mr_len         */
{
    BYTE FAR *b = MKFP(S->mr_sel, 0);
    PCMWAVEFORMAT FAR *f = &S->mr_f;
    fmemset(b, 0, 44);
    *(DWORD FAR *)b = 0x46464952UL;                         /* RIFF      */
    *(DWORD FAR *)(b + 4) = 36 + S->mr_len;
    *(DWORD FAR *)(b + 8) = 0x45564157UL;                   /* WAVE      */
    *(DWORD FAR *)(b + 12) = 0x20746D66UL;                  /* "fmt "    */
    *(DWORD FAR *)(b + 16) = 16;
    fmemcpy(b + 20, f, 16);
    *(DWORD FAR *)(b + 36) = 0x61746164UL;                  /* data      */
    *(DWORD FAR *)(b + 40) = S->mr_len;
    S->seekpos = 0;
    fapi_sel(NK_SEEK, mm_sel, S->mr_fh, OFFOF(&S->seekpos), 0);
    return fapi_sel(NK_WRITE, S->mr_sel, S->mr_fh, 0, 44) == 44;
}
static void mr_fmt(void)
{
    PCMWAVEFORMAT FAR *f = &S->mr_f;
    if (fmt_ok(f)) {                    /* Vorgabe wie Windows 3.1       */
        f->wFormatTag = 1;
        f->nChannels = 1;
        f->nSamplesPerSec = 11025;
        f->wBitsPerSample = 8;
    }
    f->nBlockAlign = f->nChannels * (f->wBitsPerSample >> 3);
    f->nAvgBytesPerSec = f->nSamplesPerSec * f->nBlockAlign;
}
void mr_discard(void)
{
    if (!mm_sel)
        return;
    mr_stop();
    if (S->mr_tmp) {
        mw_unload();
        fapi_sel(NK_DELETE, mm_sel, OFFOF(S->mr_path), 0, 0);
        S->mr_tmp = 0;
    }
}
void mr_new(void)
{
    if (!mm_init())
        return;
    mr_discard();
    mw_unload();
    mr_fmt();
    fmemcpy(&S->mw_f, &S->mr_f, sizeof(PCMWAVEFORMAT));
    S->mw_pos = 0;
}
static void mr_data(LPWAVEHDR h)
{
    WORD n = (WORD)h->dwBytesRecorded;
    if (S->mr_to && S->mr_len + n > S->mr_to)
        n = (WORD)(S->mr_to - S->mr_len);
    n -= n % S->mr_f.nBlockAlign;
    if (n && fapi_sel(NK_WRITE, SELOF(h->lpData), S->mr_fh, OFFOF(h->lpData), n) == n)
        S->mr_len += n;
    else if (n) {                       /* Platte voll: hier ist Schluss */
        S->mr_end = 2;
        return;
    }
    if (S->mr_to && S->mr_len >= S->mr_to) {
        S->mr_end = 1;                  /* mci_poll stoppt und meldet    */
        return;
    }
    if (S->mr_on && S->wi_run)          /* weiter aufnehmen              */
        waveInAddBuffer(HWI, h, sizeof(WAVEHDR));
}
WORD mr_record(DWORD to)
{
    WORD k, h;
    if (!mm_init())
        return MCIERR_OUT_OF_MEMORY;
    if (S->mr_on)
        return 0;
    if (S->wi_open || S->owner == 5)
        return MCIERR_WAVE_INPUTSINUSE;
    if (!S->mr_sel && (S->mr_sel = seg_new(2 * MR_BUF)) == 0)
        return MCIERR_OUT_OF_MEMORY;
    mr_fmt();
    if (S->mr_tmp && S->mw_fh) {        /* anhaengen                     */
        DosClose(S->mw_fh);
        S->mw_fh = 0;
        h = fapi_sel(NK_OPEN, mm_sel, OFFOF(S->mr_path), OPEN_RW, 0);
        if (NK_FAILED(h))
            return MCIERR_FILE_NOT_FOUND;
        S->mr_len = S->mw_dlen;
        fmemcpy(&S->mr_f, &S->mw_f, sizeof(PCMWAVEFORMAT));
    } else {
        mr_discard();
        mw_unload();
        if (!GetTempFileName(0, "~WR", 0, S->mr_path))
            return MCIERR_FILE_NOT_SAVED;
        h = fapi_sel(NK_OPEN, mm_sel, OFFOF(S->mr_path), OPEN_RW, 0);
        if (NK_FAILED(h))
            return MCIERR_FILE_NOT_SAVED;
        S->mr_tmp = 1;
        S->mr_len = 0;
    }
    S->mr_fh = h;
    S->seekpos = 44 + S->mr_len;
    if (!mr_hdr() || NK_FAILED(fapi_sel(NK_SEEK, mm_sel, h, OFFOF(&S->seekpos), 0))) {
        DosClose(h);
        S->mr_fh = 0;
        return MCIERR_FILE_NOT_SAVED;
    }
    S->seekpos = 44 + S->mr_len;
    fapi_sel(NK_SEEK, mm_sel, h, OFFOF(&S->seekpos), 0);
    S->mr_to = to;
    S->mr_end = 0;
    if (waveInOpen_u(0, 0, &S->mr_f, 0, 0, 0)) {
        DosClose(h);
        S->mr_fh = 0;
        return MCIERR_WAVE_INPUTSUNSUITABLE;
    }
    S->wi_mci = 1;
    for (k = 0; k < 2; k++) {
        LPWAVEHDR w = &S->mr_h[k];
        fmemset(w, 0, sizeof(WAVEHDR));
        w->lpData = MKFP(S->mr_sel, k * MR_BUF);
        w->dwBufferLength = MR_BUF - MR_BUF % S->mr_f.nBlockAlign;
        w->dwFlags = WHDR_PREPARED;
        waveInAddBuffer(HWI, w, sizeof(WAVEHDR));
    }
    S->mr_on = 1;
    if (waveInStart(HWI)) {
        mr_stop();
        return MCIERR_WAVE_INPUTSINUSE;
    }
    return 0;
}
/* Aufnahme beenden, Kopf nachtragen, Datei zum Abspielen laden */
void mr_stop(void)
{
    if (!mm_sel || !S->mr_on)
        return;
    S->mr_on = 0;
    waveInStop(HWI);
    wi_retire();                        /* angefangener Puffer -> Datei  */
    wi_close_u();
    S->wi_mci = 0;
    mr_hdr();
    DosClose(S->mr_fh);
    S->mr_fh = 0;
    mw_load(S->mr_path);
    S->mw_pos = S->mw_dlen;             /* steht am Ende                 */
}
WORD mr_save(LPCSTR path, LPCSTR von)
{
    WORD in, out, n;
    if (!mm_sel || !S->mw_fh)
        return MCIERR_FILE_NOT_FOUND;
    mr_stop();
    if (S->wi_mci)                      /* ein anderes Geraet nimmt auf:  */
        return MCIERR_WAVE_INPUTSINUSE; /* mr_sel sind seine Puffer       */
    if (!S->mr_tmp) {                   /* nichts aufgenommen: geladene  */
        if (!fstricmp(path, von))       /* Datei; auf sich selbst        */
            return 0;
        fstrncpy(S->mr_path, von, sizeof(S->mr_path));
    }
    if (!S->mr_sel && (S->mr_sel = seg_new(2 * MR_BUF)) == 0)
        return MCIERR_OUT_OF_MEMORY;
    fstrncpy(S->path, path, sizeof(S->path));
    in = fapi_sel(NK_OPEN, mm_sel, OFFOF(S->mr_path), 0, 0);
    if (NK_FAILED(in))
        return MCIERR_FILE_NOT_FOUND;
    out = fapi_sel(NK_CREATE, mm_sel, OFFOF(S->path), 0, 0);
    if (NK_FAILED(out)) {
        DosClose(in);
        return MCIERR_FILE_NOT_SAVED;
    }
    while ((n = fapi_sel(NK_READ, S->mr_sel, in, 0, 2 * MR_BUF)) != 0 && !NK_FAILED(n))
        if (fapi_sel(NK_WRITE, S->mr_sel, out, 0, n) != n) {
            n = NK_ERROR;
            break;
        }
    DosClose(in);
    if (NK_FAILED(DosClose(out)))
        n = NK_ERROR;
    return NK_FAILED(n) ? MCIERR_FILE_NOT_SAVED : 0;
}

/* Hauptschleife */
static void mm_pump_u(void)
{
    if (!mm_sel)
        return;
    sq_pump();
    if (S->mi_open) {
        mi_feed();
        mi_pump();                      /* MM_MIM_DATA                    */
    }
    if (S->wi_dn)
        wi_retire();                    /* MM_WIM_DATA                    */
    mci_poll();
    if (!S->owner)
        return;
    st_clock();
    if (S->owner == 1) {
        wo_pump();
        wo_retire(0);
    } else if (S->owner == 2 && S->snd) {
        if (!snd_pump(S->fh, S->smem, S->sloop) && mm_stidle())
            snd_stop();
    } else if (S->owner == 3) {
        if (!snd_pump(S->mw_fh, 0, 0) && mm_stidle()) {
            S->mw_pos = S->mw_to;
            st_close();
            S->mw_done = 1;
        }
    } else if (S->owner == 4) {         /* AVI-Ton (avi.c)                */
        if (!av_feed() && mm_stidle())
            st_close();
    }
}
/* ---- Tonthread (6.5 Stufe 6) ------------------------------------------
   Ein eigener Thread des GUI-Prozesses fuettert alle 10 ms die Karte nach
   (waveOut, sndPlaySound, MCI waveaudio, MIDI-Sequenzer) - auch wenn ein
   Programm lange rechnet und die Hauptschleife nicht drankommt (vorher
   riss der Ton dann ab). Rueckrufe, MM_WOM_DONE und MCI-Benachrichtigungen
   bleiben in der Hauptschleife (mm_pump), sie beruehren Fenster und
   Schlangen der Programme. Den gemeinsamen Zustand (S, M, die MCI-Geraete)
   schuetzt eine RAM-Semaphore; der Hauptthread nimmt sie geschachtelt -
   alle Win16-Programme laufen auf ihm, ein Rueckruf darf wieder in
   MMSYSTEM rufen. Gestartet wird der Thread beim ersten Aufruf (mm_init),
   nicht erst aus der Hauptschleife - ein Programm, das gleich nach
   sndPlaySound rechnet, kaeme sonst nie dahin. Ohne Thread (kein Platz)
   bleibt alles wie bisher. */
static DWORD lk_ram;
static struct fapi_sem lk_sem;
static WORD lk_depth;                   /* Hauptthread: Schachtelung      */
static WORD thr_ss;                     /* Stapel des Tonthreads          */
#ifndef THR_STK
#define THR_STK 2048
#endif
WORD mm_getss(void);
#pragma aux mm_getss = "mov ax, ss" value [ax];
/* laeuft gerade der Ton- oder der Aufnahmethread? (krnl.c np_fail) */
int mm_isthr(void)
{
    return thr_on == 1 && (mm_getss() == thr_ss || mm_getss() == wi_ss);
}

void mm_lock(void)
{
    if (thr_on == 1 && (mm_getss() == thr_ss || mm_getss() == wi_ss)) {  /* Ton-/Aufnahmethread */
        DosSemRequest(&lk_sem);
        return;
    }
    if (lk_depth++ == 0 && thr_on == 1)
        DosSemRequest(&lk_sem);
}
void mm_unlock(void)
{
    if (thr_on == 1 && (mm_getss() == thr_ss || mm_getss() == wi_ss)) {
        DosSemClear(&lk_sem);
        return;
    }
    if (--lk_depth == 0 && thr_on == 1)
        DosSemClear(&lk_sem);
}
/* MCI_WAIT: Sperre fuer die Dauer des Wartens ganz abgeben, sonst
   steht der Tonthread (mciSendCommand/-String halten sie) und speist nur
   noch die Warteschleife nach - mit AVI zwischen zwei Bildern zu selten,
   der Ton stockte auf dem 386 (86Box n386) und das Spielen dauerte
   doppelt so lange. -> Tiefe fuer mm_lkback */
WORD mm_lkfree(void)
{
    WORD d = lk_depth;
    if (d && thr_on == 1)
        DosSemClear(&lk_sem);
    lk_depth = 0;
    return d;
}
void mm_lkback(WORD d)
{
    if (d && thr_on == 1)
        DosSemRequest(&lk_sem);
    lk_depth = d;
}

/* nur Daten nachschieben - keine Rueckrufe, nichts beenden (das macht
   die Hauptschleife, wenn sie drankommt) -> 1 = es spielt etwas */
static int mm_feed(void)
{
    int on = 0;
    if (!mm_sel)
        return 0;
    if (sq_playing()) {
        sq_pump();
        on = 1;
    }
    if (S->mi_open) {
        mi_feed();
        on = 1;
    }
    if (!S->owner)
        return on;
    st_clock();
    if (S->owner == 1)
        wo_pump();
    else if (!(S->owner == 2 ? S->snd && snd_pump(S->fh, S->smem, S->sloop) :
               S->owner == 3 ? snd_pump(S->mw_fh, 0, 0) :
               S->owner == 4 && av_feed()))
        st_rest();
    return 1;
}

static void __far mm_thread(void)
{
    int on;
    for (;;) {
        mm_lock();
        on = mm_feed();
        mm_unlock();
        DosSleep(on ? 10 : 100);        /* ohne Ton seltener nachsehen    */
    }
}

static void mm_thr_start(void)
{
    static struct fapi_thread tc;
    void (__far *fn)(void) = mm_thread;
    WORD r;
    thr_on = 2;
    if ((thr_ss = seg_new(THR_STK)) == 0)
        return;
    lk_sem.sem = (DWORD)(void FAR *)&lk_ram;
    lk_sem.ms = 0xFFFFFFFFUL;
    tc.ip = OFFOF(fn);
    tc.cs = SELOF(fn);
    tc.sp = THR_STK;
    tc.ss = thr_ss;
    tc.ds = gui_ds;
    thr_on = 1;                         /* vor dem Start: er sperrt gleich */
    if (lk_depth)                       /* wir stehen in einer gesperrten  */
        DosSemRequest(&lk_sem);         /* Stelle: Semaphore nachnehmen    */
    r = DosCreateThread(&tc);
    if (NK_FAILED(r)) {
        if (lk_depth)
            DosSemClear(&lk_sem);
        thr_on = 2;
        seg_del(thr_ss);
        thr_ss = 0;
        glog("Tonthread: kein Platz - Ton nur aus der Hauptschleife");
    } else {
        /* zeitkritisch wie die Audio-Threads von OS/2: sonst kam er auf
           dem 386 (86Box) neben Hauptschleife und Programmen nur alle
           ~150 ms dran, der kurze Vorrat (AUD_SMALL) lief leer und der
           Klang stockte in Stuecken von 50 ms */
        static struct fapi_prty pr;
        pr.scope = PRTYS_THREAD;
        pr.cls = PRTYC_TIMECRITICAL;
        pr.delta = 0;
        pr.id = r;
        fapi_call(NK_PRTY, PRTY_SET, (WORD)&pr, 0);
        glogn("Tonthread: Thread ", r);
    }
}

/* busy: in diesem Durchlauf liefen Programme. Dann kommt das Video
   hoechstens alle 50 ms dran (gerechnet ab dem Ende des letzten Bildes),
   damit die Oberflaeche neben einem Video bedienbar bleibt, auch wenn
   ein Bild laenger braucht als seine Zeit (True Color, langsame Karte) */
void mm_pump_b(int busy)
{
    static WORD av_last;
    mm_lock();
    mm_pump_u();
    mm_unlock();
    if (busy && (WORD)(mm_qticks() - av_last) < 5)
        return;
    av_tick();                          /* Bild dekodieren: ohne Sperre,  */
    av_last = mm_qticks();              /* der Tonthread laeuft weiter    */
}
void mm_pump(void)
{
    mm_pump_b(0);
}

/* Task endet: was ihm gehoert, schliessen */
static void mm_task_end_u(int t);
void mm_task_end(int t)
{
    mm_lock();
    mm_task_end_u(t);
    mm_unlock();
}
/* Thread t endet: Klang und Zeitgeber gehen an das Programm p */
void mm_task_move(int t, int p)
{
    WORD i;
    for (i = 0; i < NTE; i++)
        if (te[i].t == (BYTE)t)
            te[i].t = (BYTE)p;
    if (!mm_sel)
        return;
    mm_lock();
    if (S->wo_task == t)
        S->wo_task = p;
    if (S->wi_task == t)
        S->wi_task = p;
    if (S->mi_task == t)
        S->mi_task = p;
    for (i = 0; i < S->qn; i++)
        if (S->q[i].t == t)
            S->q[i].t = p;
    md_task_move(t, p);
    mm_unlock();
}
static void mm_task_end_u(int t)
{
    WORD i;
    for (i = 0; i < NTE; i++)
        if (te[i].t == (BYTE)t)
            te[i].on = 0;
    if (!mm_sel)
        return;
    if (S->wo_open && S->wo_task == t) {
        S->head = S->tail = S->wr = 0;
        st_close();
        dec_drop();
        S->wo_open = 0;
    }
    if (S->wi_open && S->wi_task == t) {
        S->wi_run = 0;
        wi_kstop();
        S->wi_head = S->wi_tail = 0;
        S->wi_dn = 0;
        S->wi_open = 0;
    }
    if (S->snd && S->smem && S->smtask == t)
        snd_stop();                     /* sein Speicher geht mit        */
    if (S->mi_open && S->mi_task == t)
        mi_stop();
    md_task_end(t);
    mci_task_end(t);
    mmio_task_end(t);
    for (i = 0; i < S->qn; )
        if (S->q[i].t == t) {
            fmemmove(&S->q[i], &S->q[i + 1], (S->qn - i - 1) * sizeof(struct mmcb));
            S->qn--;
        } else
            i++;
}

/* MessageBeep: Klang aus WIN.INI, sonst Piepser. Ohne "Systemklaenge
   aktivieren" (WIN.INI [windows] Beep=no, Klang der Systemsteuerung) wie
   Windows 3.1 ganz still */
static const char __far k_beep[] = "Beep";
static const char __far k_wnd[] = "windows";
static const char __far k_yes[] = "yes";
void mm_beep(WORD type)
{
    const char *k = "SystemDefault";
    char b[4];
    GetProfileString(k_wnd, k_beep, k_yes, b, sizeof(b));
    if ((b[0] | 0x20) == 'n' || b[0] == '0')
        return;
    if (type == 0x10) k = "SystemHand";
    else if (type == 0x20) k = "SystemQuestion";
    else if (type == 0x30) k = "SystemExclamation";
    else if (type == 0x40) k = "SystemAsterisk";
    if (type != 0xFFFF && waveOutGetNumDevs() && mm_init() && !S->wo_open &&
        sndPlaySound(k, SND_ASYNC | SND_NODEFAULT))
        return;
    fapi_call(NKD_BEEP, 880, 80, 0);
}

/* Start und Ende der Oberflaeche (main.c): SystemStart nebenher,
   SystemExit bis zum Ende abspielen - wie Windows 3.1 auch ohne
   Beep=yes; ohne Karte oder Eintrag still */
void mm_sysnd(LPCSTR key, int sync)
{
    if (mm_caps() && waveOutGetNumDevs() && mm_init() && !S->wo_open)
        sndPlaySound(key, (sync ? 0 : SND_ASYNC) | SND_NODEFAULT);
}

/* ---- Zeit, Version, Kleinkram ----------------------------------------- */
WORD  API mmsystemGetVersion(void) { return 0x030A; }
/* Takte (100 Hz) mit 32 Bit; DosQTicks laeuft nach 655 s ueber. Weiter
   zaehlt nur der Hauptthread (mm_ticks), der Tonthread liest mit
   (timeGetTime): zwei Faecher, umgeschaltet mit einem Byte, damit er nie
   einen halb geschriebenen Stand sieht. Bis 26.12.2026 gab timeGetTime nur
   16 Bit * 10 zurueck - ein MIDI-Stueck brach beim Ueberlauf ab. */
static struct { DWORD t; WORD last; } tk[2];
static BYTE tk_cur;
DWORD mm_ticks(void)
{
    BYTE c = tk_cur, o = (BYTE)(c ^ 1);
    WORD n = DosQTicks();
    tk[o].t = tk[c].t + (WORD)(n - tk[c].last);
    tk[o].last = n;
    tk_cur = o;
    return tk[o].t;
}
DWORD mm_tick0(void) { return tk[tk_cur].t; }
DWORD API timeGetTime(void)
{
    BYTE c;
    DWORD t;
    do {
        c = tk_cur;
        t = tk[c].t + (WORD)(DosQTicks() - tk[c].last);
    } while (c != tk_cur);
    return t * 10;
}
WORD API timeGetSystemTime(WORD FAR *mt, WORD sz)
{
    (void)sz;
    mt[0] = 1;
    *(DWORD FAR *)(mt + 1) = timeGetTime();
    return 0;
}
WORD API timeGetDevCaps(WORD FAR *tc, WORD sz)
{
    if (sz < 4)
        return TIMERR_NOCANDO;
    tc[0] = 10;                                 /* wPeriodMin (ms) */
    tc[1] = 65535;
    return 0;
}
WORD API timeBeginPeriod(WORD p) { (void)p; return 0; }
WORD API timeEndPeriod(WORD p) { (void)p; return 0; }
void API OutputDebugStr(LPCSTR s) { glogs("OutputDebugStr: ", s); }
WORD API midiInGetNumDevs(void) { return (mm_caps() & AUDCAP_MIDIIN) ? 1 : 0; }

/* Multimedia-Zeitgeber mit Rueckruf. Windows ruft ihn aus dem Interrupt;
   hier wie die anderen Funktionsrueckrufe beim Abholen von Nachrichten im
   Zusammenhang der Task, die ihn angelegt hat (mm_task) - Aufloesung also
   ein Takt (10 ms) und nur, wenn die Task Nachrichten abholt. VBA.DLL legt
   beim Start von Excel 5 einen an und bricht ohne ihn ab ("Beim
   Initialisieren der VBA-Bibliotheken ..."). Rueckruf: TimeProc(id, msg,
   dwUser, dw1, dw2). */
WORD API timeSetEvent(WORD delay, WORD res, DWORD proc, DWORD user, WORD fl)
{
    WORD i;
    (void)res;
    if (cur_task < 0 || !proc || !delay)
        return 0;
    for (i = 0; i < NTE && te[i].on; i++)
        ;
    if (i == NTE)
        return 0;
    te[i].fn = proc;
    te[i].user = user;
    te[i].per = delay;                  /* ms: 25 ms sind im Mittel 25   */
    te[i].due = timeGetTime() + delay;
    te[i].rep = (fl & TIME_PERIODIC) != 0;
    te[i].t = (BYTE)cur_task;
    te[i].on = 1;
    return i + 1;
}
WORD API timeKillEvent(WORD id)
{
    if (id && id <= NTE)                /* abgelaufen/unbekannt: auch 0,  */
        te[id - 1].on = 0;              /* wie Windows 3.1 (R_MM)         */
    return 0;
}
/* faellige Zeitgeber der Task t: 1 = einer steht an (rufen: run = 1) */
static int te_due(int t, int run)
{
    WORD i;
    DWORD now = 0;
    int any = 0, got = 0;
    for (i = 0; i < NTE; i++) {
        if (!te[i].on || te[i].t != (BYTE)t)
            continue;
        if (!got) {                     /* Uhr nur bei Bedarf (FAPI)      */
            now = timeGetTime();
            got = 1;
        }
        if ((long)(now - te[i].due) < 0)
            continue;
        any = 1;
        if (!run)
            break;
        if (te[i].rep) {
            te[i].due += te[i].per;     /* ohne Drift; wer weit zurueck- */
            if ((long)(now - te[i].due) >= (long)te[i].per + 10)
                te[i].due = now + te[i].per;    /* liegt, holt nicht auf */
        } else
            te[i].on = 0;
        mm_cbcall(te[i].fn, i + 1, 0, te[i].user, 0, 0, t);
    }
    return any;
}
