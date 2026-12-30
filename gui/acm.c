/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * acm.c - MSACM.DLL: Audio Compression Manager fuer Win16-Programme als
 * duenne Huelle ueber den Codec-Dienst (docs/CODEC.md "ACM").
 *
 * Dekodieren: jedes Format der Tabelle tags[], fuer das in der Liste des
 * Dienstes (codreg.c) ein Dekoder steht; er laeuft als 32-Bit-Block
 * (codblk.c), je Strom einer. Dazu rechnet die DLL PCM um (8/16 Bit, Mono/
 * Stereo, Abtastrate). Verdichten kann sie nicht: acmStreamOpen meldet dann
 * ACMERR_NOTPOSSIBLE wie ohne passenden Treiber. Filter gibt es keine.
 *
 * Eigene DLL statt Teil von WIN16.DLL: Geladen wird sie nur von Programmen,
 * die sie brauchen, und eine andere MSACM.DLL laesst sich danebenlegen.
 * Ordinalzahlen aus Wine (dlls/msacm.dll16), Verhalten nach der Doku.
 *
 * SS ungleich DS (-zu): keine nahen Zeiger auf lokale Variablen.
 */
#include "acm.h"
#define FAPI_NO_IMPL
#include "../apps/fapi.h"
#include "../apps/codstr.h"
#include "../codec/muldiv.h"

BOOL WINAPI IsTask(HTASK t);

#define EXP(t) t FAR PASCAL __export
typedef WORD HACMDRV;                   /* Kennung = Nummer 1..NDRV; offen:
                                           dieselbe + 100h                   */
typedef struct strm *PSTRM;

/* ---- Hilfen (util.c braucht SS = DS) ------------------------------------- */
char up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
void scopy(char *d, const char *s, unsigned n)
{
    while (n > 1 && *s)
        *d++ = *s++, n--;
    if (n)
        *d = 0;
}
void scat(char *d, const char *s, unsigned n)
{
    while (n && *d)
        d++, n--;
    scopy(d, s, n);
}
int same(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}
static void fset(void FAR *p, int c, WORD n)
{
    BYTE FAR *q = p;
    while (n--)
        *q++ = (BYTE)c;
}
void fcopy(void FAR *d, const void FAR *s, WORD n);
#pragma aux fcopy = "push ds" "mov ds,dx" "cld" "shr cx,1" "rep movsw" "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__si __di __cx];

/* p + n ueber Segmentgrenzen (gekachelte Selektoren) */
static BYTE FAR *hadd(const BYTE FAR *p, DWORD n)
{
    DWORD o = (DWORD)LOWORD((DWORD)p) + n;
    return (BYTE FAR *)MAKELONG(LOWORD(o), HIWORD((DWORD)p) + (HIWORD(o) << 3));
}
static void hcopy(BYTE FAR *d, const BYTE FAR *s, WORD n)
{
    WORD k, l;
    while (n) {
        k = n;
        l = 0 - LOWORD((DWORD)s);       /* bis zum Segmentende, 0 = 64 KB    */
        if (l && k > l)
            k = l;
        l = 0 - LOWORD((DWORD)d);
        if (l && k > l)
            k = l;
        fcopy(d, s, k);
        n -= k;
        s = hadd(s, k);
        d = hadd(d, k);
    }
}
static void copyn(char FAR *d, const char *s, WORD n)   /* Text, n inkl. 0   */
{
    while (n > 1 && *s)
        *d++ = *s++, n--;
    *d = 0;
}
#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* ---- Formate und Treiber ------------------------------------------------- */
#define NTAG 6
#define NDRV 3
static const struct {
    WORD  tag, size;                    /* groesster fmt-Teil                */
    BYTE  drv;
    BYTE  nstd;                         /* Beispielformate                   */
    char  id[5];
    char  name[20];
} tags[NTAG] = {
    { WAVE_FORMAT_PCM, 18, 1, 16, "",     "PCM" },
    { 0x02, 50, 2, 8,  "msad", "Microsoft ADPCM" },
    { 0x11, 20, 2, 8,  "imaw", "IMA ADPCM" },
    { 0x06, 18, 2, 8,  "alaw", "CCITT A-Law" },
    { 0x07, 18, 2, 8,  "ulaw", "CCITT u-Law" },
    { 0x55, 30, 3, 4,  "mp3",  "MPEG Layer-3" }
};
static const char *const dname[NDRV][2] = {
    { "PCM", "AT-DOS PCM Converter" },
    { "ADPCM", "AT-DOS ADPCM and G.711 Decoder" },
    { "MPEG", "AT-DOS MPEG Audio Decoder" }
};
static const WORD rates[4] = { 8000, 11025, 22050, 44100U };
static const short coef[14] = { 256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232 };

/* Dekoder fuer Zeile i -> Nummer in cs_mods + 1, 0 = keiner */
static int decoder(int i)
{
    unsigned k;
    cs_list();
    for (k = 0; k < cs_nmod; k++)
        if (cs_mods[k].kind == 'D' && cs_has(cs_mods[k].what, tags[i].id))
            return k + 1;
    return 0;
}
static int tagrow(DWORD tag)
{
    int i;
    for (i = 0; i < NTAG; i++)
        if (tags[i].tag == tag)
            return i;
    return -1;
}
/* Kennung oder offener Treiber -> 1..NDRV, 0 = alle, -1 = falsch */
static int drvno(WORD h)
{
    if (!h)
        return 0;
    h &= 0xFF;
    return h <= NDRV ? h : -1;
}
/* kann Treiber d (0 = irgendeiner) mit Zeile i umgehen? PCM kann jeder */
static int has_tag(int d, int i)
{
    if (i && !decoder(i))
        return 0;
    return !d || !i || tags[i].drv == d;
}
static int drv_there(int d)
{
    int i;
    for (i = 0; i < NTAG; i++)
        if (tags[i].drv == d && has_tag(d, i))
            return 1;
    return 0;
}
static DWORD drvsup(int d) { return d == 1 ? ACMDRIVERDETAILS_SUPPORTF_CONVERTER : ACMDRIVERDETAILS_SUPPORTF_CODEC; }

static BYTE wbuf[64];                   /* WAVEFORMATEX samt Anhang          */
#define WB ((WFX *)wbuf)
static WORD wsize(const WFX FAR *f)
{
    WORD n = f->wFormatTag == WAVE_FORMAT_PCM ? 16 : 18 + f->cbSize;
    return n;
}
static void pcmfmt(WFX *w, DWORD rate, WORD ch, WORD bits)
{
    w->wFormatTag = WAVE_FORMAT_PCM;
    w->nChannels = ch;
    w->nSamplesPerSec = rate;
    w->wBitsPerSample = bits;
    w->nBlockAlign = ch * (bits >> 3);
    w->nAvgBytesPerSec = muldiv(rate, w->nBlockAlign, 1);
    w->cbSize = 0;
}
/* Beispielformat n der Zeile i nach wbuf */
static void stdfmt(int i, WORD n)
{
    WORD ch = (n & 1) + 1, k;
    WORD *x = (WORD *)(wbuf + 18);
    fset(wbuf, 0, sizeof(wbuf));
    if (!i) {
        pcmfmt(WB, rates[n >> 2], ch, n & 2 ? 16 : 8);
        return;
    }
    if (i == 5)
        n += 4;                         /* MP3: nur 22 und 44 kHz            */
    pcmfmt(WB, rates[n >> 1], ch, 8);
    WB->wFormatTag = tags[i].tag;
    if (i == 1 || i == 2) {
        k = (n >> 1) == 3 ? 1024 : (n >> 1) == 2 ? 512 : 256;
        WB->nBlockAlign = k * ch;
        WB->wBitsPerSample = 4;
        x[0] = i == 1 ? (k - 7) * 2 + 2 : (k - 4) * 2 + 1;
        WB->nAvgBytesPerSec = muldiv(WB->nSamplesPerSec, WB->nBlockAlign, x[0]);
        WB->cbSize = i == 1 ? 32 : 2;
        if (i == 1) {
            x[1] = 7;
            for (k = 0; k < 14; k++)
                x[2 + k] = coef[k];
        }
    } else if (i == 5) {
        WB->nAvgBytesPerSec = (n >> 1) == 3 ? 8000 * ch : 4000 * ch;
        WB->nBlockAlign = 1;
        WB->wBitsPerSample = 0;
        WB->cbSize = 12;
        x[0] = 1;                       /* MPEGLAYER3_ID_MPEG                */
        x[1] = 2;                       /* ohne Auffuellen                   */
        x[3] = (WORD)muldiv(WB->nAvgBytesPerSec, (n >> 1) == 3 ? 1152 : 576, WB->nSamplesPerSec);
        x[4] = 1;
        x[5] = 1393;
    }
}
static int pcm_ok(const WFX FAR *f)
{
    return f->wFormatTag == WAVE_FORMAT_PCM && (f->nChannels == 1 || f->nChannels == 2) &&
           (f->wBitsPerSample == 8 || f->wBitsPerSample == 16) &&
           f->nBlockAlign == f->nChannels * (f->wBitsPerSample >> 3) &&
           f->nSamplesPerSec >= 1000 && f->nSamplesPerSec <= 192000L;
}
/* geht s -> d? Zeile von s, sonst -1 */
static int canconv(int drv, const WFX FAR *s, const WFX FAR *d)
{
    int i = tagrow(s->wFormatTag);
    if (i < 0 || !pcm_ok(d))
        return -1;
    if (!i)
        return pcm_ok(s) && (!drv || drv == 1) ? 0 : -1;
    if (s->nChannels != d->nChannels || s->nSamplesPerSec != d->nSamplesPerSec || !s->nBlockAlign)
        return -1;
    return has_tag(drv, i) ? i : -1;
}
static const char *num(DWORD v, char *e)        /* Zahl rueckwaerts vor e    */
{
    *e = 0;
    do {
        DWORD q = muldiv(v, 1, 10);
        *--e = (char)('0' + (WORD)(v - muldiv(q, 10, 1)));
        v = q;
    } while (v);
    return e;
}
static void fmtname(const WFX FAR *f, char FAR *out)
{
    static char t[64], n[12];
    WORD r = (WORD)muldiv(f->nSamplesPerSec, 1, 1000);
    scopy(t, num(r, n + 11), sizeof(t));
    scat(t, ".", sizeof(t));
    num(f->nSamplesPerSec - muldiv(r, 1000, 1) + 1000, n + 11);
    scat(t, n + 8, sizeof(t));          /* drei Stellen mit Nullen           */
    scat(t, " kHz; ", sizeof(t));
    if (f->wBitsPerSample) {
        scat(t, num(f->wBitsPerSample, n + 11), sizeof(t));
        scat(t, " Bit; ", sizeof(t));
    } else {
        scat(t, num(muldiv(f->nAvgBytesPerSec, 8, 1000), n + 11), sizeof(t));
        scat(t, " kBit/s; ", sizeof(t));
    }
    scat(t, f->nChannels == 1 ? "Mono" : "Stereo", sizeof(t));
    copyn(out, t, 128);
}

/* ---- Allgemeines und Treiber --------------------------------------------- */
int CALLBACK LibMain(HINSTANCE h, WORD ds, WORD heap, LPSTR cmd)
{
    (void)h; (void)ds; (void)heap; (void)cmd;
    return 1;
}
EXP(DWORD) acmGetVersion(void) { return 0x02010000UL; }

EXP(WORD) acmMetrics(WORD h, WORD m, DWORD FAR *v)
{
    int i, n = 0;
    if (!v)
        return MMSYSERR_INVALPARAM;
    *v = 0;
    switch (m) {
    case 1: case 2: case 3:             /* COUNT_DRIVERS, _CODECS, _CONVERTERS */
        for (i = 1; i <= NDRV; i++)
            if (drv_there(i) && (m == 1 || (m == 3) == (i == 1)))
                n++;
        *v = n;
        return 0;
    case 4: case 5: case 6: case 20: case 21: case 22: case 23: case 24:
        return 0;                       /* Filter, abgeschaltet, Hardware, eigene */
    case 50:                            /* MAX_SIZE_FORMAT                   */
        *v = 50;
        return 0;
    case 51:                            /* MAX_SIZE_FILTER                   */
        return 0;
    case 100:                           /* DRIVER_SUPPORT                    */
        if (drvno(h) < 1)
            return MMSYSERR_INVALHANDLE;
        *v = drvsup(drvno(h));
        return 0;
    case 101:                           /* DRIVER_PRIORITY                   */
        if (drvno(h) < 1)
            return MMSYSERR_INVALHANDLE;
        *v = drvno(h);
        return 0;
    }
    return MMSYSERR_NOTSUPPORTED;
}
typedef BOOL (FAR PASCAL *DRVCB)(WORD id, DWORD inst, DWORD sup);
EXP(WORD) acmDriverEnum(DRVCB cb, DWORD inst, DWORD fl)
{
    int i;
    (void)fl;
    if (!cb)
        return MMSYSERR_INVALPARAM;
    for (i = 1; i <= NDRV; i++)
        if (drv_there(i) && !cb(i, inst, drvsup(i)))
            break;
    return 0;
}
EXP(WORD) acmDriverDetails(WORD h, ACMDRIVERDETAILS FAR *p, DWORD fl)
{
    static ACMDRIVERDETAILS d;
    int k = drvno(h), i;
    if (k < 1)
        return MMSYSERR_INVALHANDLE;
    if (!p || p->cbStruct < 4)
        return MMSYSERR_INVALPARAM;
    if (fl)
        return MMSYSERR_INVALFLAG;
    fset(&d, 0, sizeof(d));
    d.cbStruct = MIN(p->cbStruct, sizeof(d));
    d.fccType = mmioFOURCC('a','u','d','c');
    d.wMid = 0xFFFF;                    /* kein bei Microsoft gemeldeter Hersteller */
    d.wPid = k;
    d.vdwACM = 0x02010000UL;
    d.vdwDriver = 0x01000000UL;
    d.fdwSupport = drvsup(k);
    for (i = 0; i < NTAG; i++)
        if (has_tag(k, i))
            d.cFormatTags++;
    scopy(d.szShortName, dname[k - 1][0], sizeof(d.szShortName));
    scopy(d.szLongName, dname[k - 1][1], sizeof(d.szLongName));
    scopy(d.szCopyright, "AT-DOS", sizeof(d.szCopyright));
    scopy(d.szLicensing, "GPL-2.0-or-later", sizeof(d.szLicensing));
    fcopy(p, &d, (WORD)d.cbStruct);
    return 0;
}
EXP(WORD) acmDriverAdd(WORD FAR *id, WORD mod, DWORD l, DWORD p, DWORD fl)
{
    (void)id; (void)mod; (void)l; (void)p; (void)fl;
    return MMSYSERR_NOTSUPPORTED;       /* anmelden: CODECS.EXE              */
}
EXP(WORD) acmDriverRemove(WORD id, DWORD fl) { (void)id; (void)fl; return MMSYSERR_NOTSUPPORTED; }
EXP(WORD) acmDriverOpen(WORD FAR *ph, WORD id, DWORD fl)
{
    if (!ph)
        return MMSYSERR_INVALPARAM;
    *ph = 0;
    if (fl)
        return MMSYSERR_INVALFLAG;
    if (!id || id > NDRV)
        return MMSYSERR_INVALHANDLE;
    *ph = id | 0x100;
    return 0;
}
EXP(WORD) acmDriverClose(WORD h, DWORD fl)
{
    (void)fl;
    return h > 0x100 && h <= 0x100 + NDRV ? 0 : MMSYSERR_INVALHANDLE;
}
EXP(DWORD) acmDriverMessage(WORD h, WORD m, DWORD a, DWORD b)
{
    (void)h; (void)m; (void)a; (void)b;
    return MMSYSERR_NOTSUPPORTED;       /* keine Einstellungen               */
}
EXP(WORD) acmDriverPriority(WORD id, DWORD p, DWORD fl) { (void)id; (void)p; (void)fl; return MMSYSERR_NOTSUPPORTED; }

/* ---- Formatarten und Formate --------------------------------------------- */
static void tagdet(int i, int d, WORD ix, ACMFORMATTAGDETAILS FAR *p)
{
    p->dwFormatTagIndex = ix;
    p->dwFormatTag = tags[i].tag;
    p->cbFormatSize = tags[i].size;
    p->fdwSupport = drvsup(d ? d : tags[i].drv);
    p->cStandardFormats = tags[i].nstd;
    if (p->cbStruct >= sizeof(*p))
        copyn(p->szFormatTag, tags[i].name, 48);
}
EXP(WORD) acmFormatTagDetails(WORD h, ACMFORMATTAGDETAILS FAR *p, DWORD fl)
{
    int d = drvno(h), i, ix = 0, best = -1, bx = 0;
    if (d < 0)
        return MMSYSERR_INVALHANDLE;
    if (!p || p->cbStruct < 24)
        return MMSYSERR_INVALPARAM;
    if (fl > 2 || (!fl && !d))
        return fl > 2 ? MMSYSERR_INVALFLAG : MMSYSERR_INVALHANDLE;
    for (i = 0; i < NTAG; i++) {
        if (!has_tag(d, i))
            continue;
        if (fl == 0 ? p->dwFormatTagIndex == ix : fl == 1 ? p->dwFormatTag == tags[i].tag :
            (!p->dwFormatTag || p->dwFormatTag == tags[i].tag) &&
            (best < 0 || tags[i].size > tags[best].size)) {
            best = i;
            bx = ix;
        }
        ix++;
    }
    if (best < 0)
        return ACMERR_NOTPOSSIBLE;
    tagdet(best, d, bx, p);
    return 0;
}
typedef BOOL (FAR PASCAL *ENUMCB)(WORD id, void FAR *p, DWORD inst, DWORD sup);
EXP(WORD) acmFormatTagEnum(WORD h, ACMFORMATTAGDETAILS FAR *p, ENUMCB cb, DWORD inst, DWORD fl)
{
    int d = drvno(h), i, ix = 0;
    if (d < 0)
        return MMSYSERR_INVALHANDLE;
    if (!p || !cb || p->cbStruct < 24)
        return MMSYSERR_INVALPARAM;
    if (fl)
        return MMSYSERR_INVALFLAG;
    for (i = 0; i < NTAG; i++) {
        if (!has_tag(d, i))
            continue;
        tagdet(i, d, ix++, p);
        if (!cb(d ? d : tags[i].drv, p, inst, p->fdwSupport))
            break;
    }
    return 0;
}
/* wbuf -> p; Puffer zu klein: 0 */
static int fdet(int i, int d, WORD ix, ACMFORMATDETAILS FAR *p)
{
    WORD n = i ? 18 + WB->cbSize : 18;
    if (n > p->cbwfx)
        n = !i && p->cbwfx >= 16 ? 16 : 0;
    if (!n || !p->pwfx)
        return 0;
    fcopy(p->pwfx, wbuf, n);
    p->dwFormatIndex = ix;
    p->dwFormatTag = tags[i].tag;
    p->fdwSupport = drvsup(d ? d : tags[i].drv);
    if (p->cbStruct >= sizeof(*p))
        fmtname(WB, p->szFormat);
    return 1;
}
EXP(WORD) acmFormatDetails(WORD h, ACMFORMATDETAILS FAR *p, DWORD fl)
{
    int d = drvno(h), i;
    if (d < 0)
        return MMSYSERR_INVALHANDLE;
    if (!p || p->cbStruct < 24 || !p->pwfx)
        return MMSYSERR_INVALPARAM;
    if (fl > 1)
        return MMSYSERR_INVALFLAG;
    i = tagrow(fl ? p->pwfx->wFormatTag : p->dwFormatTag);
    if (i < 0 || !has_tag(d, i))
        return ACMERR_NOTPOSSIBLE;
    if (!fl) {
        if (p->dwFormatIndex >= tags[i].nstd)
            return MMSYSERR_INVALPARAM;
        stdfmt(i, (WORD)p->dwFormatIndex);
        return fdet(i, d, (WORD)p->dwFormatIndex, p) ? 0 : MMSYSERR_INVALPARAM;
    }
    if (!i && !pcm_ok(p->pwfx))
        return ACMERR_NOTPOSSIBLE;
    p->dwFormatTag = tags[i].tag;
    p->fdwSupport = drvsup(d ? d : tags[i].drv);
    if (p->cbStruct >= sizeof(*p))
        fmtname(p->pwfx, p->szFormat);
    return 0;
}
EXP(WORD) acmFormatEnum(WORD h, ACMFORMATDETAILS FAR *p, ENUMCB cb, DWORD inst, DWORD fl)
{
    static WFX want;
    int d = drvno(h), i;
    WORD n;
    if (d < 0)
        return MMSYSERR_INVALHANDLE;
    if (!p || !cb || p->cbStruct < 24 || !p->pwfx || p->cbwfx < 16)
        return MMSYSERR_INVALPARAM;
    fcopy(&want, p->pwfx, 16);
    for (i = 0; i < NTAG; i++) {
        if (!has_tag(d, i) || ((fl & ACM_FORMATENUMF_WFORMATTAG) && want.wFormatTag != tags[i].tag))
            continue;
        for (n = 0; n < tags[i].nstd; n++) {
            stdfmt(i, n);
            if (((fl & ACM_FORMATENUMF_NCHANNELS) && WB->nChannels != want.nChannels) ||
                ((fl & ACM_FORMATENUMF_NSAMPLESPERSEC) && WB->nSamplesPerSec != want.nSamplesPerSec) ||
                ((fl & ACM_FORMATENUMF_WBITSPERSAMPLE) && WB->wBitsPerSample != want.wBitsPerSample))
                continue;
            if ((fl & (ACM_FORMATENUMF_CONVERT | ACM_FORMATENUMF_SUGGEST)) && canconv(d, &want, WB) < 0)
                continue;
            if (!fdet(i, d, n, p))
                return MMSYSERR_INVALPARAM;
            if (!cb(d ? d : tags[i].drv, p, inst, p->fdwSupport))
                return 0;
        }
    }
    return 0;
}
EXP(WORD) acmFormatSuggest(WORD h, WFX FAR *s, WFX FAR *d, DWORD cb, DWORD fl)
{
    int k = drvno(h), i;
    if (k < 0)
        return MMSYSERR_INVALHANDLE;
    if (!s || !d || cb < 16)
        return MMSYSERR_INVALPARAM;
    if (fl & ~0x000F0000UL)
        return MMSYSERR_INVALFLAG;
    i = tagrow(s->wFormatTag);
    if (i < 0 || !has_tag(k, i) || ((fl & ACM_FORMATENUMF_WFORMATTAG) && d->wFormatTag != WAVE_FORMAT_PCM))
        return ACMERR_NOTPOSSIBLE;
    pcmfmt(WB, fl & ACM_FORMATENUMF_NSAMPLESPERSEC ? d->nSamplesPerSec : s->nSamplesPerSec,
           fl & ACM_FORMATENUMF_NCHANNELS ? d->nChannels : s->nChannels,
           fl & ACM_FORMATENUMF_WBITSPERSAMPLE ? d->wBitsPerSample : i ? 16 : s->wBitsPerSample);
    if (canconv(k, s, WB) < 0)
        return ACMERR_NOTPOSSIBLE;
    fcopy(d, wbuf, cb >= 18 ? 18 : 16);
    return 0;
}
EXP(WORD) acmFormatChoose(void FAR *p) { (void)p; return MMSYSERR_NOTSUPPORTED; }
EXP(WORD) acmFilterTagDetails(WORD h, void FAR *p, DWORD fl) { (void)h; (void)p; (void)fl; return ACMERR_NOTPOSSIBLE; }
EXP(WORD) acmFilterTagEnum(WORD h, void FAR *p, ENUMCB cb, DWORD i, DWORD fl) { (void)h; (void)p; (void)cb; (void)i; (void)fl; return 0; }
EXP(WORD) acmFilterChoose(void FAR *p) { (void)p; return MMSYSERR_NOTSUPPORTED; }
EXP(WORD) acmFilterDetails(WORD h, void FAR *p, DWORD fl) { (void)h; (void)p; (void)fl; return ACMERR_NOTPOSSIBLE; }
EXP(WORD) acmFilterEnum(WORD h, void FAR *p, ENUMCB cb, DWORD i, DWORD fl) { (void)h; (void)p; (void)cb; (void)i; (void)fl; return 0; }

/* ---- Stroeme --------------------------------------------------------------- */
#define NSTRM 8
struct strm {
    WORD  used, drv;
    HTASK task;
    int   row;                          /* Zeile in tags, 0 = PCM umrechnen  */
    WFX   s, d;
    WORD  spb;                          /* Werte je Block (ADPCM)            */
    DWORD acc;                          /* PCM: Rest der Abtastrate          */
    WORD  po, pl;                       /* Dekoder: Ton, der noch fehlt      */
    struct cb_ctx c;
};
static struct strm st[NSTRM];
static BYTE ib[2048], ob[2048];

static PSTRM strm(WORD h)
{
    return h >= 0x201 && h <= 0x200 + NSTRM && st[h - 0x201].used ? &st[h - 0x201] : 0;
}
static void s_free(PSTRM t)
{
    if (t->row) {
        cb_set(&t->c);
        cb_close();
    }
    t->used = 0;
}
EXP(WORD) acmStreamOpen(WORD FAR *ph, WORD hd, WFX FAR *s, WFX FAR *d, void FAR *flt,
                        DWORD cb, DWORD inst, DWORD fl)
{
    int k, i, m;
    WORD n;
    PSTRM t;
    (void)cb; (void)inst;
    if (ph)
        *ph = 0;
    k = drvno(hd);
    if (k < 0)
        return MMSYSERR_INVALHANDLE;
    if (!s || !d || (!ph && !(fl & ACM_STREAMOPENF_QUERY)))
        return MMSYSERR_INVALPARAM;
    if (flt || (fl & ACM_STREAMOPENF_ASYNC))
        return ACMERR_NOTPOSSIBLE;
    i = canconv(k, s, d);
    if (i < 0)
        return ACMERR_NOTPOSSIBLE;
    if (fl & ACM_STREAMOPENF_QUERY)
        return 0;
    for (t = 0, k = 0; k < NSTRM; k++) {
        if (st[k].used && !IsTask(st[k].task))
            s_free(&st[k]);             /* Programm ist weg                  */
        if (!st[k].used)
            t = &st[k];
    }
    if (!t)
        return MMSYSERR_NOMEM;
    fset(t, 0, sizeof(*t));
    fcopy(&t->s, s, i ? 18 : 16);
    fcopy(&t->d, d, 16);
    t->row = i;
    if (i) {
        m = decoder(i);
        cs_path(cs_mod_path, cs_mods[m - 1].file);
        cb_set(0);
        if ((k = cb_load(cs_mod_path)) != 0)
            return k == CB_NOMEM ? MMSYSERR_NOMEM : MMSYSERR_NODRIVER;
        n = wsize(s);
        if (n > 256)
            n = 256;
        fcopy((void FAR *)MAKELONG(0, cb_insel), s, n);
        if (cb_start(0, (DWORD)tags[i].id[0] | (DWORD)tags[i].id[1] << 8 |
                     (DWORD)tags[i].id[2] << 16 | (DWORD)(tags[i].id[3] ? tags[i].id[3] : ' ') << 24,
                     s->nSamplesPerSec, s->nChannels, 0, n))
            return ACMERR_NOTPOSSIBLE;
        cb_get(&t->c);
        if (i == 1 || i == 2) {
            if (n >= 20)
                t->spb = ((WORD FAR *)s)[9];
            if (!t->spb)
                t->spb = i == 1 ? (WORD)muldiv(s->nBlockAlign - 7 * s->nChannels, 2, s->nChannels) + 2
                                : (WORD)muldiv(s->nBlockAlign - 4 * s->nChannels, 2, s->nChannels) + 1;
        }
    }
    t->task = GetCurrentTask();
    t->used = 1;
    *ph = 0x201 + (WORD)(t - st);
    return 0;
}
EXP(WORD) acmStreamClose(WORD h, DWORD fl)
{
    PSTRM t = strm(h);
    (void)fl;
    if (!t)
        return MMSYSERR_INVALHANDLE;
    s_free(t);
    return 0;
}
EXP(WORD) acmDriverID(WORD h, WORD FAR *id, DWORD fl)
{
    PSTRM t = strm(h);
    (void)fl;
    if (!id)
        return MMSYSERR_INVALPARAM;
    if (t)
        *id = tags[t->row].drv;
    else if (h > 0x100 && h <= 0x100 + NDRV)
        *id = h & 0xFF;
    else
        return MMSYSERR_INVALHANDLE;
    return 0;
}
EXP(WORD) acmStreamSize(WORD h, DWORD in, DWORD FAR *out, DWORD fl)
{
    PSTRM t = strm(h);
    DWORD v;
    WORD sa, da;
    if (!t)
        return MMSYSERR_INVALHANDLE;
    if (!out)
        return MMSYSERR_INVALPARAM;
    *out = 0;
    if ((fl & 15) > 1)
        return MMSYSERR_INVALFLAG;
    sa = t->s.nBlockAlign;
    da = t->d.nBlockAlign;
    if (!(fl & 15)) {                   /* Quelle -> so gross wird das Ziel  */
        if (!in)
            return MMSYSERR_INVALPARAM;
        if (!t->row)
            v = muldiv(muldiv(muldiv(in, 1, sa) + 1, t->d.nSamplesPerSec, t->s.nSamplesPerSec) + 1, da, 1);
        else if (t->spb)
            v = muldiv(muldiv(in - 1, 1, sa) + 1, muldiv(t->spb, da, 1), 1);
        else if (t->row == 5)
            v = muldiv(muldiv(muldiv(in, t->s.nSamplesPerSec,
                              t->s.nAvgBytesPerSec ? t->s.nAvgBytesPerSec : 1), 1, 1152) + 2, 1152 * da, 1);
        else
            v = muldiv(muldiv(in, 1, t->s.nChannels), da, 1);
    } else {                            /* Ziel -> so viel Quelle passt hinein */
        if (!t->row)
            v = muldiv(muldiv(muldiv(in, 1, da), t->s.nSamplesPerSec, t->d.nSamplesPerSec), sa, 1);
        else if (t->spb)
            v = muldiv(muldiv(in, 1, muldiv(t->spb, da, 1)), sa, 1);
        else if (t->row == 5)
            v = muldiv(muldiv(in, 1, da), t->s.nAvgBytesPerSec, t->s.nSamplesPerSec);
        else
            v = muldiv(muldiv(in, 1, da), t->s.nChannels, 1);
    }
    if (!v || v == 0xFFFFFFFFUL)
        return ACMERR_NOTPOSSIBLE;
    *out = v;
    return 0;
}

static DWORD us, ud;                    /* verbraucht, geschrieben           */

/* PCM -> PCM: naechster Wert statt Filter; mischt Kanaele */
static void c_pcm(PSTRM t, ACMSTREAMHEADER FAR *p, int end)
{
    WORD sa = t->s.nBlockAlign, da = t->d.nBlockAlign, n, i, o;
    DWORD left, room, sr = t->s.nSamplesPerSec, dr = t->d.nSamplesPerSec;
    int l, r;
    for (;;) {
        left = p->cbSrcLength - us;
        n = left > sizeof(ib) ? sizeof(ib) : (WORD)left;
        n -= n % sa;
        room = p->cbDstLength - ud;
        hcopy(ib, hadd(p->pbSrc, us), n);
        for (i = o = 0;;) {
            while (t->acc >= dr && i < n) {     /* weiter in der Quelle      */
                t->acc -= dr;
                i += sa;
            }
            if (i >= n || t->acc >= dr || o + da > sizeof(ob) || (DWORD)o + da > room)
                break;
            if (t->s.wBitsPerSample == 16) {
                l = *(short *)(ib + i);
                r = t->s.nChannels == 2 ? *(short *)(ib + i + 2) : l;
            } else {
                l = (ib[i] - 128) << 8;
                r = t->s.nChannels == 2 ? (ib[i + 1] - 128) << 8 : l;
            }
            if (t->d.nChannels == 1 && t->s.nChannels == 2)
                l = (l >> 1) + (r >> 1);
            if (t->d.wBitsPerSample == 16) {
                *(short *)(ob + o) = l;
                if (t->d.nChannels == 2)
                    *(short *)(ob + o + 2) = r;
            } else {
                ob[o] = (BYTE)((l >> 8) + 128);
                if (t->d.nChannels == 2)
                    ob[o + 1] = (BYTE)((r >> 8) + 128);
            }
            o += da;
            t->acc += sr;
        }
        hcopy(hadd(p->pbDst, ud), ob, o);
        ud += o;
        us += i;
        if (!i && !o)
            break;
    }
    if (end && p->cbSrcLength - us < sa)
        us = p->cbSrcLength;
}

/* verdichtet -> PCM ueber den Dekoderblock */
static WORD c_dec(PSTRM t, ACMSTREAMHEADER FAR *p, int end)
{
    DWORD room;
    WORD n, i, k, io = 0, il = 0, bits = t->d.wBitsPerSample;
    int rc, last = 0, stuck = 0;
    cb_set(&t->c);
    for (;;) {
        while (t->pl) {                 /* fertigen Ton abliefern            */
            room = p->cbDstLength - ud;
            if (bits == 8) {
                n = MIN(t->pl, sizeof(ob));
                n = room < (n >> 1) ? (WORD)room * 2 : n;
                n -= n % (2 * t->d.nChannels);
                if (!n)
                    return 0;
                fcopy(ob, (void FAR *)MAKELONG(t->po, cb_pcmsel), n);
                for (i = k = 0; i < n; i += 2)
                    ob[k++] = ob[i + 1] + 128;
                hcopy(hadd(p->pbDst, ud), ob, k);
                ud += k;
            } else {
                n = room < t->pl ? (WORD)room : t->pl;
                n -= n % t->d.nBlockAlign;
                if (!n)
                    return 0;
                hcopy(hadd(p->pbDst, ud), (BYTE FAR *)MAKELONG(t->po, cb_pcmsel), n);
                ud += n;
            }
            t->po += n;
            t->pl -= n;
        }
        if (!il || rc == CR_MORE) {     /* Eingabe ab us neu vorlegen        */
            room = p->cbSrcLength - us;
            n = room > cb_inlen ? cb_inlen : (WORD)room;
            if (il && n <= il)
                return 0;               /* mehr gibt es nicht                */
            last = end && n == room;
            if (!n && !last)
                return 0;
            hcopy((BYTE FAR *)MAKELONG(0, cb_insel), hadd(p->pbSrc, us), n);
            fset((void FAR *)MAKELONG(n, cb_insel), 0, CODEC_PAD);
            io = 0;
            il = n;
        }
        cb_req->in = cb_in + io;
        cb_req->inlen = il;
        cb_req->out = cb_pcm;
        cb_req->opt = last ? CD_LAST : 0;
        rc = cb_run(CX_DECODE);
        if (rc == CR_END || rc == CR_BAD)
            return rc == CR_BAD ? MMSYSERR_ERROR : 0;
        n = (WORD)cb_req->used;
        io += n;
        il -= n;
        us += n;
        t->po = 0;
        t->pl = (WORD)cb_req->made;
        if (t->pl && (cb_req->chans != t->d.nChannels || cb_req->rate != t->d.nSamplesPerSec))
            t->pl = 0;                  /* passt nicht zum gemeldeten Format */
        stuck = n || t->pl || rc == CR_MORE ? 0 : stuck + 1;
        if (stuck > 4)
            return MMSYSERR_ERROR;
        if (!il && last && !n && !t->pl)
            return 0;
    }
}
EXP(WORD) acmStreamConvert(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl)
{
    PSTRM t = strm(h);
    WORD rc = 0;
    if (!t)
        return MMSYSERR_INVALHANDLE;
    if (!p || p->cbStruct < 48)
        return MMSYSERR_INVALPARAM;
    if (!(p->fdwStatus & ACMSTREAMHEADER_STATUSF_PREPARED))
        return ACMERR_UNPREPARED;
    if (fl & ACM_STREAMCONVERTF_START) {
        t->acc = 0;
        t->pl = 0;
        if (t->row) {
            cb_set(&t->c);
            cb_run(CX_FLUSH);
        }
    }
    us = ud = 0;
    if (t->row)
        rc = c_dec(t, p, (fl & ACM_STREAMCONVERTF_END) != 0);
    else
        c_pcm(t, p, (fl & ACM_STREAMCONVERTF_END) != 0);
    p->cbSrcLengthUsed = us;
    p->cbDstLengthUsed = ud;
    p->fdwStatus |= ACMSTREAMHEADER_STATUSF_DONE;
    return rc;
}
EXP(WORD) acmStreamReset(WORD h, DWORD fl)
{
    (void)fl;
    return strm(h) ? 0 : MMSYSERR_INVALHANDLE;  /* wandelt nie nebenher      */
}
EXP(WORD) acmStreamPrepareHeader(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl)
{
    (void)fl;
    if (!strm(h))
        return MMSYSERR_INVALHANDLE;
    if (!p || p->cbStruct < sizeof(*p) || !p->pbSrc || !p->pbDst)
        return MMSYSERR_INVALPARAM;
    p->fdwStatus = ACMSTREAMHEADER_STATUSF_PREPARED;
    p->cbSrcLengthUsed = p->cbDstLengthUsed = 0;
    return 0;
}
EXP(WORD) acmStreamUnprepareHeader(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl)
{
    (void)fl;
    if (!strm(h))
        return MMSYSERR_INVALHANDLE;
    if (!p)
        return MMSYSERR_INVALPARAM;
    if (!(p->fdwStatus & ACMSTREAMHEADER_STATUSF_PREPARED))
        return ACMERR_UNPREPARED;
    p->fdwStatus &= ~ACMSTREAMHEADER_STATUSF_PREPARED;
    return 0;
}
