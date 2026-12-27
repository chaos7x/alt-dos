/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Daten einer TrueType-Schrift fuer Win16-Programme (6.8):
 * GetOutlineTextMetrics, GetKerningPairs, GetGlyphOutline, GetFontData.
 * Tabellen nach der TrueType-Spezifikation (oeffentlich), Rundung und
 * Reihenfolge nach dem Vergleich mit Windows 3.11 (R_GAP "GDI.TT.*").
 * Die Umrisse selbst kommen aus dem Rasterer (tt_umriss in ttf.c).
 *
 * Modell large mit -zc -zt0 wie g16x.c: nichts in DGROUP.
 */
#include "gui.h"
#include "ttf.h"

int   dc_tt(HDC h);                             /* gdi.c                 */
short dc_log(HDC h, short v, int senkrecht);
BOOL  API GetTextMetrics(HDC h, void FAR *tm);
DWORD API _llseek(WORD h, DWORD pos, short how);
WORD  API _lread(WORD h, LPVOID p, WORD n);
DWORD API _hread(WORD h, void FAR *p, DWORD n);
WORD  API GetProfileInt(LPCSTR sec, LPCSTR key, short def);

#define TAG(a, b, c, d) ((DWORD)(a) | (DWORD)(b) << 8 | (DWORD)(c) << 16 | (DWORD)(d) << 24)
#define FEHLER 0xFFFFFFFFUL

static WORD be(const BYTE FAR *p) { return (WORD)p[0] << 8 | p[1]; }
/* n Bytes ab o der Tabelle tag, was fehlt, ist 0 -> Laenge der Tabelle */
static DWORD tab_rd(WORD fh, DWORD tag, DWORD o, BYTE FAR *b, WORD n)
{
    DWORD l = 0, a = tt_table(tag, &l);
    fmemset(b, 0, n);
    if (!a || o >= l)
        return a ? l : 0;
    if (n > l - o)
        n = (WORD)(l - o);
    if (_llseek(fh, a + o, 0) == a + o)
        _lread(fh, b, n);
    return l;
}

/* ---- GetFontData --------------------------------------------------------- */
/* tab 0 = ganze Datei; b 0 = nur die Laenge ab off */
DWORD API GetFontData(HDC h, DWORD tab, DWORD off, void FAR *b, DWORD n)
{
    int t = dc_tt(h);
    WORD fh = t < 0 ? 0xFFFF : tt_file(t);
    DWORD a = 0, l;
    if (fh == 0xFFFF)
        return FEHLER;
    if (tab) {
        if (!(a = tt_table(tab, &l)))
            return FEHLER;
    } else
        l = _llseek(fh, 0, 2);
    if (off > l)
        return FEHLER;
    l -= off;
    if (!b || !n)
        return l;
    if (n > l)
        n = l;
    if (_llseek(fh, a + off, 0) != a + off)
        return FEHLER;
    return _hread(fh, b, n);
}

/* ---- GetGlyphOutline ----------------------------------------------------- */
DWORD API GetGlyphOutline(HDC h, WORD c, WORD fmt, void FAR *gm, DWORD n,
                          void FAR *buf, const void FAR *mat)
{
    int t = dc_tt(h);
    return t < 0 || !gm ? FEHLER : tt_umriss(t, (BYTE)c, fmt, gm, n, buf, mat);
}

/* ---- GetKerningPairs ----------------------------------------------------- */
/* Paare der Tabelle kern in ihrer Reihenfolge, soweit beide Zeichen in ANSI
   vorkommen (das letzte Zeichen mit der Glyphe: das Leerzeichen ist A0h).
   kp { erstes, zweites, Betrag } oder 0 = zaehlen */
static WORD kc[256];                            /* Zeichen -> Glyphe     */
static BYTE kch(WORD g)
{
    WORD i;
    for (i = 255; i >= 32; i--)
        if (kc[i] == g)
            return (BYTE)i;
    return 0;
}
short API GetKerningPairs(HDC h, short n, WORD FAR *kp)
{
    static BYTE b[240];
    int t = dc_tt(h);
    WORD fh, i, k, np, upem, z = 0;
    DWORD o = 4;
    if (t < 0 || (fh = tt_file(t)) == 0xFFFF)
        return 0;
    for (i = 32; i < 256; i++)
        kc[i] = tt_gid(t, (BYTE)i);
    tab_rd(fh, TAG('h','e','a','d'), 18, b, 2);
    upem = be(b);
    tab_rd(fh, TAG('k','e','r','n'), 0, b, 18);
    if (!upem || be(b) || !be(b + 2) || (be(b + 8) & 0xFF07) != 1)
        return 0;                               /* waagerecht, Format 0  */
    np = be(b + 10);
    for (o = 18; np; np -= k) {
        k = np < sizeof(b) / 6 ? np : sizeof(b) / 6;
        tab_rd(fh, TAG('k','e','r','n'), o, b, k * 6);
        o += k * 6;
        for (i = 0; i < k; i++) {
            BYTE c1 = kch(be(b + i * 6)), c2 = c1 ? kch(be(b + i * 6 + 2)) : 0;
            long v;
            if (!c2)
                continue;
            if (kp) {
                if ((short)z >= n)
                    return z;
                v = (long)(short)be(b + i * 6 + 4) * tt_ppem(t) * 2 + upem;
                /* zur naechsten ganzen Zahl, auch unter 0 */
                v = v >= 0 ? v / (long)(2UL * upem) : -((-v + 2L * upem - 1) / (long)(2UL * upem));
                kp[0] = c1;
                kp[1] = c2;
                kp[2] = (WORD)dc_log(h, (short)v, 0);
                kp += 3;
            }
            z++;
        }
    }
    return z;
}

/* ---- GetOutlineTextMetrics ----------------------------------------------- */
/* Name id nach out (ANSI, hoechstens n), Sprache lang (0 = irgendeine) */
static int name_get(WORD fh, WORD id, WORD lang, char FAR *out, WORD n)
{
    static BYTE r[12], b[128];
    WORD c, so, i, k, l;
    tab_rd(fh, TAG('n','a','m','e'), 0, r, 6);
    c = be(r + 2);
    so = be(r + 4);
    for (i = 0; i < c && i < 200; i++) {
        tab_rd(fh, TAG('n','a','m','e'), 6 + (DWORD)i * 12, r, 12);
        if (be(r) != 3 || be(r + 6) != id || (lang && be(r + 4) != lang))
            continue;
        l = be(r + 8);
        if (l > sizeof(b))
            l = sizeof(b);
        tab_rd(fh, TAG('n','a','m','e'), (DWORD)so + be(r + 10), b, l);
        for (k = 0; k * 2 + 1 < l && k + 1 < n; k++)
            out[k] = b[k * 2] ? '?' : b[k * 2 + 1];
        out[k] = 0;
        return 1;
    }
    out[0] = 0;
    return 0;
}
static WORD ot_upem, ot_ppem;
static HDC ot_dc;
static short sk(WORD v)                         /* wie Windows: + 1/2, dann abgeschnitten */
{
    return (short)(((long)(short)v * ot_ppem + ot_upem / 2) / (long)ot_upem);
}
#define SY(v) dc_log(ot_dc, sk(v), 1)
#define SX(v) dc_log(ot_dc, sk(v), 0)
WORD API GetOutlineTextMetrics(HDC h, WORD n, void FAR *p)
{
    static struct { short tm[16]; short v[41]; char s[320]; } o;   /* 114 Byte + Namen */
    static BYTE os[78], hh[36], po[16], he[54];
    static const WORD ids[4] = { 1, 4, 2, 3 };
    BYTE FAR *b = (BYTE FAR *)&o;
    int t = dc_tt(h);
    WORD fh, i, k, lang;
    if (t < 0 || (fh = tt_file(t)) == 0xFFFF)
        return 0;
    fmemset(b, 0, sizeof(o));
    tab_rd(fh, TAG('h','e','a','d'), 0, he, sizeof(he));
    if (!(ot_upem = be(he + 18)))
        return 0;
    ot_ppem = tt_ppem(t);
    ot_dc = h;
    tab_rd(fh, TAG('h','h','e','a'), 0, hh, sizeof(hh));
    tab_rd(fh, TAG('p','o','s','t'), 0, po, sizeof(po));
    tab_rd(fh, TAG('O','S','/','2'), 0, os, sizeof(os));
    /* Namen: Familie, Gesicht, Schnitt, voller Name; der Schnitt in der
       Sprache von Windows (deutsch), sonst englisch */
    lang = GetProfileInt("intl", "iCountry", 49) == 49 ? 0x0407 : 0x0409;
    for (i = 0, k = 114; i < 4; i++) {
        char FAR *q = (char FAR *)b + k;
        if (!name_get(fh, ids[i], lang, q, 80) && !name_get(fh, ids[i], 0x0409, q, 80))
            name_get(fh, ids[i], 0, q, 80);
        *(WORD FAR *)(b + 106 + i * 2) = k;
        k += fstrlen(q) + 1;
    }
    if (!p || !n)
        return k;
    *(WORD FAR *)b = k;
    GetTextMetrics(h, b + 2);
    fmemcpy(b + 34, os + 32, 10);               /* panose                */
#define W(x) (*(WORD FAR *)(b + (x)))
    W(44) = be(os + 62);
    W(46) = be(os + 8);
    W(48) = be(hh + 18); W(50) = be(hh + 20);   /* Neigung der Marke     */
    W(52) = (WORD)((long)((DWORD)be(po + 4) << 16 | be(po + 6)) * 10 / 65536L);    /* 1/10 Grad */
    W(54) = ot_upem;
    W(56) = SY(be(os + 68)); W(58) = SY(be(os + 70)); W(60) = SY(be(os + 72));
    W(62) = dc_log(h, (ot_ppem + 1) / 2, 1);
    W(64) = dc_log(h, ot_ppem / 4, 1);
    W(66) = SX(be(he + 36)); W(68) = SY(be(he + 42));           /* l o r u */
    W(70) = SX(be(he + 40)); W(72) = SY(be(he + 38));
    W(74) = SY(be(hh + 4)); W(76) = SY(be(hh + 6)); W(78) = SY(be(hh + 8));
    W(82) = SX(be(os + 10)); W(84) = SY(be(os + 12));           /* tief   */
    W(86) = SX(be(os + 14)); W(88) = SY(be(os + 16));
    W(90) = SX(be(os + 18)); W(92) = SY(be(os + 20));           /* hoch   */
    W(94) = SX(be(os + 22)); W(96) = SY(be(os + 24));
    W(98) = SY(be(os + 26)); W(100) = SY(be(os + 28));
    W(102) = SY(be(po + 8)); W(104) = SY(be(po + 10));
#undef W
    fmemcpy(p, b, k < n ? k : n);
    return 1;
}
