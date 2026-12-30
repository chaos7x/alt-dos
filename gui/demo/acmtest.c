/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - ACMTEST: Pruefprogramm fuer MSACM.DLL (docs/CODEC.md "ACM").
   ACMTEST Protokoll Ziel.wav Quelle.wav [Rate Kanaele Bits [Stueck]]:
   zaehlt Treiber und Formate auf, wandelt Quelle nach PCM. Ohne Rate, Kanaele
   und Bits nimmt es, was acmFormatSuggest vorschlaegt. */
#include "../acm.h"
#include "../../codec/muldiv.h"

WORD WINAPI acmMetrics(WORD h, WORD m, DWORD FAR *v);
DWORD WINAPI acmGetVersion(void);
WORD WINAPI acmDriverEnum(FARPROC cb, DWORD inst, DWORD fl);
WORD WINAPI acmDriverDetails(WORD h, ACMDRIVERDETAILS FAR *p, DWORD fl);
WORD WINAPI acmFormatTagEnum(WORD h, ACMFORMATTAGDETAILS FAR *p, FARPROC cb, DWORD inst, DWORD fl);
WORD WINAPI acmFormatEnum(WORD h, ACMFORMATDETAILS FAR *p, FARPROC cb, DWORD inst, DWORD fl);
WORD WINAPI acmFormatSuggest(WORD h, WFX FAR *s, WFX FAR *d, DWORD cb, DWORD fl);
WORD WINAPI acmStreamOpen(WORD FAR *ph, WORD hd, WFX FAR *s, WFX FAR *d, void FAR *flt, DWORD cb, DWORD inst, DWORD fl);
WORD WINAPI acmStreamClose(WORD h, DWORD fl);
WORD WINAPI acmStreamSize(WORD h, DWORD in, DWORD FAR *out, DWORD fl);
WORD WINAPI acmStreamConvert(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl);
WORD WINAPI acmStreamPrepareHeader(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl);
WORD WINAPI acmStreamUnprepareHeader(WORD h, ACMSTREAMHEADER FAR *p, DWORD fl);

static HFILE lg, in, o;
static char line[600];
static BYTE sf[300], df[50], hd[44];
#define SF ((WFX *)sf)
#define DF ((WFX *)df)
static ACMDRIVERDETAILS dd;
static ACMFORMATTAGDETAILS td;
static ACMFORMATDETAILS fd;
static ACMSTREAMHEADER sh;
static WORD hs, nf, rc;
static DWORD v, dlen, dn, total;

static void out(void) { _lwrite(lg, line, lstrlen(line)); }
BOOL CALLBACK __export dcb(WORD id, DWORD inst, DWORD sup)
{
    dd.cbStruct = sizeof(dd);
    rc = acmDriverDetails(id, &dd, 0);
    wsprintf(line, "Treiber %u sup %lx rc %u %s (%s) %lu\r\n", id, sup, rc, (LPSTR)dd.szLongName,
             (LPSTR)dd.szShortName, dd.cFormatTags + inst);
    out();
    return 1;
}
BOOL CALLBACK __export tcb(WORD id, ACMFORMATTAGDETAILS FAR *p, DWORD inst, DWORD sup)
{
    (void)inst;
    wsprintf(line, "Art %u: %lx %s Groesse %lu Formate %lu sup %lx\r\n", id, p->dwFormatTag,
             (LPSTR)p->szFormatTag, p->cbFormatSize, p->cStandardFormats, sup);
    out();
    return 1;
}
BOOL CALLBACK __export fcb(WORD id, ACMFORMATDETAILS FAR *p, DWORD inst, DWORD sup)
{
    (void)id; (void)sup;
    nf++;
    if (inst) {
        wsprintf(line, "  %lx %s Block %u Byte/s %lu\r\n", p->dwFormatTag, (LPSTR)p->szFormat,
                 p->pwfx->nBlockAlign, p->pwfx->nAvgBytesPerSec);
        out();
    }
    return 1;
}
static BYTE FAR *at(BYTE FAR *p, DWORD n)
{
    return (BYTE FAR *)MAKELONG(LOWORD(n), HIWORD((DWORD)p) + (HIWORD(n) << 3));
}
static DWORD num(LPSTR FAR *p)
{
    DWORD n = 0;
    while (**p == ' ') (*p)++;
    while (**p >= '0' && **p <= '9') n = muldiv(n, 10, 1) + (*(*p)++ - '0');
    return n;
}
static LPSTR word(LPSTR p, char *w)
{
    while (*p == ' ') p++;
    while (*p && *p != ' ') *w++ = *p++;
    *w = 0;
    return p;
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR a, int show)
{
    static char n[3][100];
    static BYTE k[8];
    HGLOBAL g1, g2;
    BYTE FAR *b1, FAR *b2;
    DWORD chunk = 0, left, have = 0, lim, r;
    (void)prev; (void)show;
    a = word(word(word(a, n[0]), n[1]), n[2]);
    lg = _lcreat(n[0], 0);
    wsprintf(line, "Version %lx\r\n", acmGetVersion());
    out();
    for (rc = 1; rc < 4; rc++) {
        acmMetrics(0, rc, &v);
        wsprintf(line, "Zahl %u: %lu\r\n", rc, v);
        out();
    }
    acmDriverEnum(MakeProcInstance((FARPROC)dcb, hi), 0, 0);
    td.cbStruct = sizeof(td);
    acmFormatTagEnum(0, &td, MakeProcInstance((FARPROC)tcb, hi), 0, 0);
    fd.cbStruct = sizeof(fd);
    fd.pwfx = DF;
    fd.cbwfx = sizeof(df);
    rc = acmFormatEnum(0, &fd, MakeProcInstance((FARPROC)fcb, hi), 1, 0);
    wsprintf(line, "Formate %u rc %u\r\n", nf, rc);
    out();
    in = _lopen(n[2], 0);
    if (in == HFILE_ERROR || _lread(in, hd, 12) != 12)
        return 1;
    while (_lread(in, k, 8) == 8 && *(DWORD *)k != 0x61746164UL) {
        dlen = *(DWORD *)(k + 4);
        if (*(DWORD *)k == 0x20746D66UL)
            _lread(in, sf, (WORD)dlen), _llseek(in, dlen & 1, 1);
        else
            _llseek(in, dlen + (dlen & 1), 1);
    }
    dlen = *(DWORD *)(k + 4);
    nf = 0;
    if (SF->wFormatTag == 1)
        SF->cbSize = 0;
    r = num(&a);
    if (r) {
        DF->wFormatTag = 1;
        DF->nSamplesPerSec = r;
        DF->nChannels = (WORD)num(&a);
        DF->wBitsPerSample = (WORD)num(&a);
        DF->nBlockAlign = DF->nChannels * DF->wBitsPerSample / 8;
        DF->nAvgBytesPerSec = muldiv(r, DF->nBlockAlign, 1);
        chunk = num(&a);
        rc = 0;
    } else
        rc = acmFormatSuggest(0, SF, DF, sizeof(df), 0);
    wsprintf(line, "Quelle %x %lu Hz %u Kan Block %u; Ziel rc %u: %lu Hz %u Kan %u Bit\r\n", SF->wFormatTag,
             SF->nSamplesPerSec, SF->nChannels, SF->nBlockAlign, rc, DF->nSamplesPerSec,
             DF->nChannels, DF->wBitsPerSample);
    out();
    rc = acmStreamOpen(0, 0, DF, SF, 0, 0, 0, 1);
    wsprintf(line, "Verdichten: %u; Abfrage: %u\r\n", rc, acmStreamOpen(0, 0, SF, DF, 0, 0, 0, 1));
    out();
    rc = acmStreamOpen(&hs, 0, SF, DF, 0, 0, 0, 0);
    if (rc) {
        wsprintf(line, "Oeffnen: %u\r\n", rc);
        out();
        return 1;
    }
    if (!chunk)
        chunk = 100000UL;               /* ueber ein Segment hinaus          */
    chunk = muldiv(muldiv(chunk, 1, SF->nBlockAlign), SF->nBlockAlign, 1);
    rc = acmStreamSize(hs, chunk, &v, 0);
    acmStreamSize(hs, v, &r, 1);
    wsprintf(line, "Groesse %u: %lu -> %lu, zurueck %lu\r\n", rc, chunk, v, r);
    out();
    lim = v;
    g1 = GlobalAlloc(GMEM_MOVEABLE, chunk + 2);
    g2 = GlobalAlloc(GMEM_MOVEABLE, v + 2);
    b1 = GlobalLock(g1);
    b2 = GlobalLock(g2);
    if (!b1 || !b2)
        return 1;
    o = _lcreat(n[1], 0);
    _lwrite(o, hd, 44);
    left = dlen;
    dn = GetTickCount();
    for (;;) {
        r = chunk - have;
        if (r > left) r = left;
        if (r && (DWORD)_hread(in, at(b1, have), r) != r)
            break;
        have += r;
        left -= r;
        sh.cbStruct = sizeof(sh);
        sh.pbSrc = b1;
        sh.cbSrcLength = have;
        sh.pbDst = b2;
        sh.cbDstLength = lim;
        rc = acmStreamPrepareHeader(hs, &sh, 0);
        if (!rc)
            rc = acmStreamConvert(hs, &sh, (nf ? 0 : 0x10L) | (left ? 4 : 0x20L));
        acmStreamUnprepareHeader(hs, &sh, 0);
        nf = 1;
        _hwrite(o, (const char __huge *)b2, sh.cbDstLengthUsed);
        total += sh.cbDstLengthUsed;
        v = sh.cbSrcLengthUsed;
        for (r = v; r < have; r++)      /* Rest nach vorn                    */
            *at(b1, r - v) = *at(b1, r);
        have -= v;
        if (rc || (!v && !sh.cbDstLengthUsed))
            break;
        if (!left && !have && sh.cbDstLengthUsed < lim)
            break;
    }
    wsprintf(line, "Ende %u: %lu Byte, Rest %lu, %lu ms\r\n", rc, total, left + have, GetTickCount() - dn);
    out();
    wsprintf(line, "Schliessen %u, nochmal %u\r\n", acmStreamClose(hs, 0), acmStreamClose(hs, 0));
    out();
    *(DWORD *)hd = 0x46464952UL;
    *(DWORD *)(hd + 4) = 36 + total;
    *(DWORD *)(hd + 8) = 0x45564157UL;
    *(DWORD *)(hd + 12) = 0x20746D66UL;
    *(DWORD *)(hd + 16) = 16;
    for (nf = 0; nf < 16; nf++)
        hd[20 + nf] = df[nf];
    *(DWORD *)(hd + 36) = 0x61746164UL;
    *(DWORD *)(hd + 40) = total;
    _llseek(o, 0, 0);
    _lwrite(o, hd, 44);
    _lclose(o);
    _lclose(lg);
    return 0;
}
