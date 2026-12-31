/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: AVI-Wiedergabe fuer MCI avivideo (docs/MULTIMEDIA.md
 * Stufe 4). Eigener Code nach der RIFF-/AVI-Beschreibung (Microsoft
 * "AVI File Format", RIFF-Kapitel des Multimedia-SDK) und der
 * Formatbeschreibungen von MS Video 1 (CRAM) und Cinepak (cvid) in der
 * Wiki von multimedia.cx; nichts uebernommen.
 *
 * Eine AVI-Datei zur Zeit (wie waveaudio). Beim Oeffnen liest avi.c die
 * Kopfteile (hdrl: avih, strh/strf je Strom) und baut aus idx1 - ohne
 * idx1 aus einem Lauf durch movi - zwei Tabellen: Stelle und Laenge
 * jedes Bildes (Bit 31: Schluesselbild) und jedes Tonstuecks. Bilder
 * kommen als DIB in Baendern (je Segment so viele ganze Zeilen, wie
 * hineinpassen, Zeile 0 unten wie im DIB) und gehen mit gdi_video()
 * gestreckt direkt ins Schattenbild bzw. auf die Karte (6.7/5.7).
 * Dekoder: unverdichtet 8/24 Bit, RLE8, MS Video 1 mit 8 Bit (Palette)
 * und 16 Bit (RGB 555), Cinepak (YUV-Codebuecher; 8 Bit mit Palette oder
 * grau). Filme ohne Palette liegen im Puffer schon als Punktwerte des
 * Geraets (gdi_vfmt: Nummer, 16 oder 32 Bit) - umgerechnet werden nur
 * die Farben der Codebuecher und Bloecke, nicht jeder Punkt jedes Bildes.
 *
 * Ton (PCM wie waveaudio) laeuft als Besitzer 4 ueber den Strom von
 * mmsystem.c; der Tonthread holt mit av_feed() die Stuecke aus der Datei
 * (eigenes Handle). Die Uhr der Wiedergabe ist der gespielte Ton (wie
 * MCIAVI), ohne Ton (oder nach seinem Ende) DosQTicks. av_tick() aus der
 * Hauptschleife (ausserhalb der Sperre des Tonthreads) dekodiert und
 * zeichnet das faellige Bild; liegt sie zurueck, springt sie zum letzten
 * Schluesselbild davor.
 *
 * Fenster: ohne Angabe ein eigenes ("AVIWnd", Titel = Dateiname), das
 * beim Abspielen erscheint; "window handle" leitet in ein Fenster des
 * Programms um, "put destination" legt das Zielrechteck fest.
 *
 * Uebersetzt mit GXFLAGS (Modell large, Texte im Code, Daten fern).
 */
#include "mm.h"

HWND  API CreateWindow(LPCSTR cname, LPCSTR title, DWORD style, short x, short y,
                       short cx, short cy, HWND parent, HMENU menu, WORD hinst, LPVOID param);
BOOL  API DestroyWindow(HWND h);
BOOL  API IsWindow(HWND h);
BOOL  API IsWindowVisible(HWND h);
HDC   API GetDC(HWND h);
short API ReleaseDC(HWND w, HDC h);
void  API GetClientRect(HWND h, LPRECT r);
void  API GetWindowRect(HWND h, LPRECT r);
HDC   API BeginPaint(HWND h, void FAR *pv);
BOOL  API EndPaint(HWND h, void FAR *pv);
LONG  API DefWindowProc(HWND h, WORD m, WORD wp, DWORD lp);
void  API AdjustWindowRect(RECT FAR *r, DWORD style, BOOL menu);
void  API InvalidateRect(HWND h, const RECT FAR *r, BOOL e);
BOOL  API SetWindowPos(HWND h, HWND after, short x, short y, short cx, short cy, WORD f);
short API StretchDIBits(HDC hd, short x, short y, short w, short h, short xs, short ys,
                        short ws, short hs, const void FAR *bits, const void FAR *bi,
                        WORD use, DWORD rop);
BOOL  API sndPlaySound(LPCSTR name, WORD fl);
void  API UpdateWindow(HWND h);
WORD  API CreatePalette(const void FAR *lp);
WORD  API SelectPalette(HDC h, WORD hp, BOOL bg);
WORD  API RealizePalette(HDC h);
BOOL  API DeleteObject(HGDIOBJ o);

#define WS_CHILD        0x40000000UL
#define WS_VISIBLE      0x10000000UL
#define WS_AVIWND       0x00CF0000UL    /* WS_OVERLAPPEDWINDOW           */
#define CW_USEDEFAULT   ((short)0x8000)
#define WM_DESTROY      0x0002
#define WM_SIZE         0x0005
#define WM_PAINT        0x000F
#define WM_CLOSE        0x0010
#define WM_ERASEBKGND   0x0014
#define SW_HIDE         0
#define SW_SHOWNORMAL   1
#define SRCCOPY         0x00CC0020UL

#define TSH     12                      /* Tabellen: 4096 Eintraege je    */
#define TPS     (1u << TSH)             /* Segment zu 8 Byte, bis 8       */
#define NTS     8                       /* Segmente = 32768 Bilder        */
#define NBAND   16                      /* Baender des Bildpuffers        */
#define KEYF    0x80000000UL
#define NONE    0xFFFFFFFFUL
#define ABUF    4096
#define RBMAX   0xFF00u                 /* Lesepuffer hoechstens          */

/* Dekoder */
#define CO_RAW8   1
#define CO_RAW24  2
#define CO_RLE8   3
#define CO_CRAM8  4
#define CO_CRAM16 5
#define CO_CVID   6                     /* Cinepak, 24 Bit               */
#define CO_CVID8  7                     /* Cinepak, 8 Bit (Index/grau)   */
#define CV_NS     8                     /* Streifen mit eigenen Buechern  */
#define CCN       1024                  /* Farbspeicher c555               */
#define CV_ENT    (4 * A->px)           /* Eintrag: 4 Punkte             */
#define CV_BOOK   (256u * CV_ENT)       /* ein Codebuch                  */

struct avst {
    WORD  vfh, afh;                     /* Bild und Ton je eigenes Handle */
    DWORD vseek, aseek;                 /* NK_SEEK: Stelle               */
    WORD  w, h, bpp, codec;
    WORD  px;                           /* Byte je Punkt im Puffer        */
    WORD  vf;                           /* Punktwerte: gdi_vfmt, sonst 0  */
    BYTE  nofb;                         /* kein Speicher fuer das Bild    */
    BYTE  pal[256 * 3];                 /* Farben der Punktwerte (8 Bit)  */
    WORD  stride, rpb, nband;           /* Zeilen je Band                 */
    WORD  band[NBAND];
    WORD  rowsel;                       /* Zeilenzeiger (BYTE FAR *)[h]   */
    WORD  rbuf, rbsz;                   /* Lesepuffer der Bilder          */
    DWORD usf;                          /* Mikrosekunden je Bild          */
    DWORD nf, na;                       /* Bilder, Tonstuecke             */
    WORD  vt[NTS], at[NTS];             /* Tabellen                       */
    DWORD alen;                         /* Ton gesamt (Byte)              */
    PCMWAVEFORMAT af;
    BYTE  has_a, mute;
    DWORD cur;                          /* Bild im Puffer (NONE)          */
    DWORD pos;                          /* Stelle, wenn angehalten        */
    /* Wiedergabe */
    BYTE  play, loop, aon;
    DWORD from, to;
    DWORD abase;                        /* ms beim Start des Tons         */
    DWORD tbase, tacc;                  /* Uhr ohne Ton                   */
    WORD  tlast;
    WORD  tdraw;                        /* letzte Ausgabe (mm_qticks)     */
    DWORD lastms;
    /* Tonstrom (Tonthread) */
    DWORD ai, aleft, adleft;
    WORD  abpos, ablen;
    /* Fenster */
    HWND  dwnd, owin;                   /* eigenes, Ausgabe               */
    BYTE  dset;
    WORD  hpal;                         /* Palette des Films (256 Farben) */
    RECT  dst;                          /* x, y, Breite, Hoehe            */
    BYTE  bi[40 + 1024];                /* BITMAPINFO fuer StretchDIBits  */
    WORD  sbuf;                         /* vergroessertes Band (paint_sc) */
    WORD  ccs;                          /* MS Video 1: Farbspeicher (c555) */
    WORD  cvsel[CV_NS];                 /* Cinepak: (v4, v1) je Streifen  */
    char  title[80];
    char  path[264];
    BYTE  abuf[ABUF];
};
static WORD av_sel;
#define A ((struct avst FAR *)MKFP(av_sel, 0))

static const char __far k_cls[] = "AVIWnd";

/* ---- Tabellen -------------------------------------------------------- */
static DWORD FAR *ent(WORD FAR *t, DWORD i)
{
    return (DWORD FAR *)MKFP(t[(WORD)(i >> TSH)], ((WORD)i & (TPS - 1)) << 3);
}
static int tab_add(WORD FAR *t, DWORD FAR *n, DWORD off, DWORD len)
{
    DWORD FAR *e;
    WORD s = (WORD)(*n >> TSH);
    if (s >= NTS)
        return 0;
    if (!t[s] && (t[s] = seg_new(TPS * 8)) == 0)
        return 0;
    e = ent(t, *n);
    e[0] = off;
    e[1] = len;
    (*n)++;
    return 1;
}

/* ---- Zeit -------------------------------------------------------------- */
static DWORD f2ms(DWORD f)              /* gerundet: 90 Bilder zu 66666 us */
{                                       /* = 6000 ms (wie MCIAVI)          */
    return (f / 1000) * A->usf + ((f % 1000) * A->usf + 500) / 1000;
}
static DWORD ms2f(DWORD ms)
{
    return (ms / A->usf) * 1000 + (ms % A->usf) * 1000 / A->usf;
}
static DWORD a_bps(void) { return A->af.nAvgBytesPerSec; }
static DWORD b2ms(DWORD b)
{
    DWORD r = a_bps();
    return (b / r) * 1000 + (b % r) * 1000 / r;
}
static DWORD ms2b(DWORD ms)
{
    DWORD r = a_bps(), b = (ms / 1000) * r + (ms % 1000) * r / 1000;
    return b - b % A->af.nBlockAlign;
}

/* ---- Datei ------------------------------------------------------------- */
static int rd(WORD fh, DWORD FAR *sk, DWORD at, WORD sel, WORD off, WORD n)
{
    *sk = at;
    if (NK_FAILED(fapi_sel(NK_SEEK, av_sel, fh, OFFOF(sk), 0)))
        return 0;
    return fapi_sel(NK_READ, sel, fh, off, n) == n;
}
#define FCC(a, b, c, d) ((DWORD)(a) | ((DWORD)(b) << 8) | ((DWORD)(c) << 16) | ((DWORD)(d) << 24))
static DWORD rd32(const BYTE FAR *p) { return *(const DWORD FAR *)p; }

static int lc4(BYTE c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int fcc_is(DWORD f, const char __far *s)    /* ohne Gross/klein */
{
    WORD i;
    for (i = 0; i < 4; i++, f >>= 8)
        if (lc4((BYTE)f) != lc4((BYTE)s[i]))
            return 0;
    return 1;
}

/* hdrl auswerten: erster Bild- und Tonstrom */
static WORD hdr_parse(const BYTE FAR *b, WORD n, int FAR *vs, int FAR *as)
{
    WORD p = 4, q, e;                   /* hinter "hdrl"                  */
    int sn = 0;
    DWORD avih_us = 0;
    *vs = *as = -1;
    while (p + 8 <= n) {
        DWORD id = rd32(b + p), sz = rd32(b + p + 4);
        if (sz > n - p - 8)
            sz = n - p - 8;
        if (id == FCC('a','v','i','h') && sz >= 4)
            avih_us = rd32(b + p + 8);
        else if (id == FCC('L','I','S','T') && sz >= 4 && rd32(b + p + 8) == FCC('s','t','r','l')) {
            const BYTE FAR *sh = 0, FAR *sf = 0;
            WORD shn = 0, sfn = 0;
            e = p + 8 + (WORD)sz;
            for (q = p + 12; q + 8 <= e; ) {
                DWORD cid = rd32(b + q), csz = rd32(b + q + 4);
                if (csz > (DWORD)(e - q - 8))
                    csz = e - q - 8;
                if (cid == FCC('s','t','r','h')) sh = b + q + 8, shn = (WORD)csz;
                else if (cid == FCC('s','t','r','f')) sf = b + q + 8, sfn = (WORD)csz;
                q += 8 + (WORD)csz + ((WORD)csz & 1);
            }
            if (sh && shn >= 36 && sf) {
                DWORD ty = rd32(sh);
                if (ty == FCC('v','i','d','s') && *vs < 0 && sfn >= 40) {
                    DWORD sc = rd32(sh + 20), rt = rd32(sh + 24);
                    *vs = sn;
                    fmemcpy(A->bi, sf, sfn > sizeof(A->bi) ? sizeof(A->bi) : sfn);
                    *(DWORD FAR *)A->bi = 40;
                    if (rt && sc && sc <= 4294)
                        A->usf = sc * 1000000UL / rt;
                } else if (ty == FCC('a','u','d','s') && *as < 0 && sfn >= 16) {
                    *as = sn;
                    fmemcpy(&A->af, sf, 16);
                }
            }
            sn++;
        }
        p += 8 + (WORD)sz + ((WORD)sz & 1);
    }
    if (!A->usf)
        A->usf = avih_us;
    if (!A->usf)
        A->usf = 66667;                 /* 15 Bilder/s                    */
    return *vs >= 0;
}

/* Dekoder aus BITMAPINFOHEADER und fccHandler */
static const char __far k_cram[] = "cram";
static const char __far k_msvc[] = "msvc";
static const char __far k_wham[] = "wham";
static const char __far k_mrle[] = "mrle";
static const char __far k_cvid[] = "cvid";
static WORD pick_codec(void)
{
    const BYTE FAR *b = A->bi;
    DWORD comp = rd32(b + 16);
    WORD bpp = *(const WORD FAR *)(b + 14);
    if (comp == 0 && bpp == 8) return CO_RAW8;
    if (comp == 0 && bpp == 24) return CO_RAW24;
    if ((comp == 1 || fcc_is(comp, k_mrle)) && bpp == 8) return CO_RLE8;
    if (fcc_is(comp, k_cram) || fcc_is(comp, k_msvc) || fcc_is(comp, k_wham))
        return bpp == 8 ? CO_CRAM8 : bpp == 16 ? CO_CRAM16 : 0;
    if (fcc_is(comp, k_cvid))
        return bpp == 8 ? CO_CVID8 : bpp == 24 || bpp == 32 || bpp == 16 ? CO_CVID : 0;
    return 0;
}

/* Index: idx1 (Stellen relativ zu "movi" oder zum Dateianfang) */
static int ck_strm(DWORD id, int s)     /* "00dc" -> 0                   */
{
    BYTE a = (BYTE)id, b = (BYTE)(id >> 8);
    if (a < '0' || a > '9' || b < '0' || b > '9')
        return 0;
    return (a - '0') * 10 + (b - '0') == s;
}
static WORD idx_read(DWORD ip, DWORD isz, DWORD movi, int vs, int as, WORD tmp)
{
    DWORD k = 0, n = isz >> 4, base = NONE;
    while (k < n) {
        WORD m = n - k > 256 ? 256 : (WORD)(n - k), j;
        const BYTE FAR *e = MKFP(tmp, 0);
        if (!rd(A->vfh, &A->vseek, ip + k * 16, tmp, 0, m * 16))
            return 0;
        for (j = 0; j < m; j++, e += 16) {
            DWORD id = rd32(e), fl = rd32(e + 4), off = rd32(e + 8), len = rd32(e + 12);
            WORD ty = (WORD)(id >> 16);
            /* ab "movi" oder ab Dateianfang: dort nachsehen, wo die Kennung
               steht (nach einem Fuellstueck liegt auch die erste relative
               Stelle hinter movi) */
            if (base == NONE) {
                base = off < movi ? movi : 0;
                if (!base && rd(A->vfh, &A->vseek, movi + off, av_sel, OFFOF(A->abuf), 4) &&
                    rd32(A->abuf) == id &&
                    !(rd(A->vfh, &A->vseek, off, av_sel, OFFOF(A->abuf), 4) &&
                      rd32(A->abuf) == id))
                    base = movi;
            }
            off += base + 8;
            if (ck_strm(id, vs) && (ty == 0x6364 || ty == 0x6264)) {     /* dc, db */
                if (!tab_add(A->vt, &A->nf, off, (len & 0x7FFFFFFFUL) | ((fl & 0x10) ? KEYF : 0)))
                    return 1;
            } else if (ck_strm(id, as) && ty == 0x6277) {                /* wb     */
                if (!tab_add(A->at, &A->na, off, len))
                    return 1;
                A->alen += len;
            }
        }
        k += m;
    }
    return 1;
}
/* ohne idx1: movi durchlaufen (auch LIST rec) */
static WORD movi_scan(DWORD p, DWORD end, int vs, int as, WORD tmp)
{
    BYTE FAR *h = MKFP(tmp, 0);
    while (p + 8 <= end) {
        DWORD id, sz;
        WORD ty;
        if (!rd(A->vfh, &A->vseek, p, tmp, 0, 12))
            return A->nf != 0;
        id = rd32(h);
        sz = rd32(h + 4);
        if (id == FCC('L','I','S','T')) {
            p += 12;
            continue;
        }
        ty = (WORD)(id >> 16);
        if (ck_strm(id, vs) && (ty == 0x6364 || ty == 0x6264)) {
            if (!tab_add(A->vt, &A->nf, p + 8, sz | (A->nf == 0 ? KEYF : 0)))
                break;
        } else if (ck_strm(id, as) && ty == 0x6277) {
            if (!tab_add(A->at, &A->na, p + 8, sz))
                break;
            A->alen += sz;
        }
        if (sz > end - p - 8)           /* Laenge unsinnig: Schluss       */
            break;
        p += 8 + sz + (sz & 1);
    }
    return 1;
}

/* ---- Bildpuffer -------------------------------------------------------- */
#define ROW(y) (((BYTE FAR * FAR *)MKFP(A->rowsel, 0))[y])
static int fb_alloc(void)
{
    WORD k, y, n;
    if (!A->w || (DWORD)A->w * A->px > 0x7FFFUL || !A->h || A->h > 4096)
        return 0;
    A->stride = (A->w * A->px + 3) & ~3;
    A->rpb = RBMAX / A->stride;
    A->nband = (A->h + A->rpb - 1) / A->rpb;
    if (A->nband > NBAND || (A->rowsel = seg_new(A->h * 4)) == 0)
        return 0;
    for (k = 0; k < A->nband; k++) {
        n = k + 1 < A->nband ? A->rpb : A->h - k * A->rpb;
        if ((A->band[k] = seg_new(n * A->stride)) == 0)
            return 0;
        fmemset(MKFP(A->band[k], 0), 0, n * A->stride);
    }
    for (y = 0; y < A->h; y++)
        ROW(y) = (BYTE FAR *)MKFP(A->band[y / A->rpb], (y % A->rpb) * A->stride);
    return 1;
}

static void fb_free(void)
{
    WORD k;
    for (k = 0; k < NBAND; k++)
        if (A->band[k]) {
            seg_del(A->band[k]);
            A->band[k] = 0;
        }
    if (A->rowsel)
        seg_del(A->rowsel);
    A->rowsel = 0;
    for (k = 0; k < CV_NS; k++)
        if (A->cvsel[k]) {
            seg_del(A->cvsel[k]);
            A->cvsel[k] = 0;
        }
}
/* Punktwerte gelten nur fuer das Format, mit dem sie gerechnet wurden */
static void vf_set(void)
{
    BYTE id[4];
    WORD i;
    A->vf = gdi_vfmt();
    if (A->ccs)
        fmemset(MKFP(A->ccs, 0), 0, CCN * 2);
    A->px = A->vf & 7;
    if (A->px == 1)
        for (i = 0; i < 256; i++) {
            id[0] = (BYTE)i;
            gdi_vrgb(id, A->pal + i * 3, 1);
        }
}
static void remap(WORD sel, WORD n, const BYTE FAR *m)
{
    BYTE FAR *p = MKFP(sel, 0);
    while (n--) {
        *p = m[*p];
        p++;
    }
}
static void show(DWORD f);
/* vor dem Zeichnen: hat sich das Format geaendert? Neue Systempalette:
   Puffer und Buecher auf die naechsten Farben umschreiben; andere
   Farbtiefe: neu anlegen und ab dem Schluesselbild dekodieren */
static void vf_check(void)
{
    static BYTE __far m[256];
    DWORD c = A->cur;
    WORD k;
    if (!A->vf || A->vf == gdi_vfmt())
        return;
    if (A->px == 1 && (gdi_vfmt() & 7) == 1) {
        gdi_vpx(A->pal, m, 256);
        for (k = 0; k < A->nband; k++)
            remap(A->band[k], (k + 1 < A->nband ? A->rpb : A->h - k * A->rpb) * A->stride, m);
        for (k = 0; k < CV_NS; k++)
            if (A->cvsel[k])
                remap(A->cvsel[k], 2 * CV_BOOK, m);
        vf_set();
        return;
    }
    fb_free();
    vf_set();
    A->nofb = !fb_alloc();
    A->cur = NONE;
    if (c != NONE)
        show(c);
}

/* RLE8 (BI_RLE8): Laeufe, Zeilenende, Ende, Sprung, unverdichtete Folgen */
static void d_rle8(const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    WORD x = 0, y = 0, w = A->w, k;
    BYTE FAR *r = ROW(0);
    while (s + 2 <= e) {
        BYTE c = *s++, v = *s++;
        if (c) {
            for (k = 0; k < c && x < w; k++)
                r[x++] = v;
            x += c - k;
        } else if (v == 0) {
            x = 0;
            if (++y >= A->h)
                return;
            r = ROW(y);
        } else if (v == 1)
            return;
        else if (v == 2) {
            if (s + 2 > e)
                return;
            x += *s++;
            y += *s++;
            if (y >= A->h)
                return;
            r = ROW(y);
        } else {
            if (s + v > e)
                return;
            for (k = 0; k < v; k++, x++)
                if (x < w)
                    r[x] = s[k];
            s += v + (v & 1);
        }
    }
}

/* MS Video 1: Bloecke 4x4 von unten links, Zeile fuer Zeile nach oben;
   Bits der Maske ab Bit 0, Punkte links nach rechts, Blockzeilen von
   unten; gesetztes Bit = erste Farbe. 84h..87h im zweiten Byte:
   Bloecke uebernehmen (Rest aus dem letzten Bild). */
static void d_cram8(const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    WORD bw = A->w >> 2, bh = A->h >> 2, bx, by, skip = 0, px, py, fl;
    BYTE c[8];
    for (by = 0; by < bh; by++) {
        BYTE FAR *r[4];
        for (py = 0; py < 4; py++)
            r[py] = ROW(by * 4 + py);
        for (bx = 0; bx < bw; bx++) {
            BYTE a, b;
            WORD x = bx * 4;
            if (skip) {
                skip--;
                continue;
            }
            if (s + 2 > e)
                return;
            a = s[0];
            b = s[1];
            s += 2;
            if ((b & 0xFC) == 0x84) {
                skip = ((WORD)(b - 0x84) << 8) + a - 1;
                continue;
            }
            if (b < 0x80) {             /* zwei Farben                    */
                if (s + 2 > e)
                    return;
                c[0] = s[0];
                c[1] = s[1];
                s += 2;
                fl = ((WORD)b << 8) | a;
                for (py = 0; py < 4; py++)
                    for (px = 0; px < 4; px++, fl >>= 1)
                        r[py][x + px] = (fl & 1) ? c[0] : c[1];
            } else if (b >= 0x90) {     /* acht Farben, je Viertel zwei   */
                if (s + 8 > e)
                    return;
                fmemcpy(c, s, 8);
                s += 8;
                fl = ((WORD)b << 8) | a;
                for (py = 0; py < 4; py++)
                    for (px = 0; px < 4; px++, fl >>= 1) {
                        WORD q = ((py & 2) << 1) + (px & 2);
                        r[py][x + px] = (fl & 1) ? c[q] : c[q + 1];
                    }
            } else                      /* eine Farbe                     */
                for (py = 0; py < 4; py++)
                    fmemset(r[py] + x, a, 4);
        }
    }
}
/* 16 Bit: Farben RGB 555; erste Farbe mit Bit 15 = acht Farben */
static void rgb555(BYTE FAR *d, WORD c)
{
    BYTE r = (BYTE)((c >> 10) & 31), g = (BYTE)((c >> 5) & 31), b = (BYTE)(c & 31);
    d[0] = (BYTE)((b << 3) | (b >> 2));
    d[1] = (BYTE)((g << 3) | (g >> 2));
    d[2] = (BYTE)((r << 3) | (r >> 2));
}
/* Farbe c (RGB 555) als Punktwert nach o (schreibt 4 Byte): die zuletzt
   gebrauchten Farben liegen in A->ccs (1024 Kennungen c + 1, dann die
   Werte) - ein Block hat bis acht, und die Suche in der Palette kostet
   auf dem 386 mehr als das Schreiben des Blocks */
static void c555(BYTE FAR *o, WORD c)
{
    WORD FAR *t = MKFP(A->ccs, 0);
    WORD h = (c ^ (c >> 8)) & (CCN - 1);
    DWORD FAR *v = (DWORD FAR *)(t + CCN) + h;
    if (t[h] != c + 1) {
        BYTE b[3];
        rgb555(b, c);
        gdi_vpx(b, (BYTE FAR *)v, 1);
        t[h] = c + 1;
    }
    *(DWORD FAR *)o = *v;
}
static void d_cram16(const BYTE FAR *s, WORD n)
{
    static const WORD __far m2[4] = { 0, 0x00FF, 0xFF00, 0xFFFF };
    const BYTE FAR *e = s + n;
    WORD bw = A->w >> 2, bh = A->h >> 2, bx, by, skip = 0, i, py, fl, k, px = A->px;
    WORD b0 = 0, b1 = 0, x0 = 0, x1 = 0;
    BYTE v[8 * 4 + 4];                  /* Farben des Blocks              */
    for (by = 0; by < bh; by++) {
        BYTE FAR *r[4];
        for (py = 0; py < 4; py++)
            r[py] = ROW(by * 4 + py);
        for (bx = 0; bx < bw; bx++) {
            BYTE a, b;
            WORD x = bx * 4 * px;
            if (skip) {
                skip--;
                continue;
            }
            if (s + 2 > e)
                return;
            a = s[0];
            b = s[1];
            s += 2;
            if ((b & 0xFC) == 0x84) {
                skip = ((WORD)(b - 0x84) << 8) + a - 1;
                continue;
            }
            k = 1;
            if (b < 0x80) {
                if (s + 4 > e)
                    return;
                k = (s[1] & 0x80) ? 8 : 2;
                if (k == 8 && s + 16 > e)
                    return;
                for (i = 0; i < k; i++, s += 2)
                    c555(v + i * px, *(const WORD FAR *)s & 0x7FFF);
                fl = ((WORD)b << 8) | a;
            } else {
                c555(v, (((WORD)b << 8) | a) & 0x7FFF);
                fl = 0xFFFF;
            }
            /* Farbe je Punkt: Paar des Viertels (acht Farben), Bit = erste */
            for (py = 0; py < 4; py++) {
                BYTE FAR *d = r[py] + x;
                WORD q0 = k == 8 ? (py & 2) << 1 : 0, q1 = k == 8 ? q0 + 2 : q0;
                if (px == 1) {          /* je zwei Punkte ueber eine Maske */
                    if (!py || (py == 2 && k == 8)) {
                        b1 = b0 = v[q0 + 1] | ((WORD)v[q0 + 1] << 8);
                        x1 = x0 = (v[q0] | ((WORD)v[q0] << 8)) ^ b0;
                        if (k == 8) {
                            b1 = v[q1 + 1] | ((WORD)v[q1 + 1] << 8);
                            x1 = (v[q1] | ((WORD)v[q1] << 8)) ^ b1;
                        }
                    }
                    ((WORD FAR *)d)[0] = b0 ^ (x0 & m2[(WORD)fl & 3]);
                    ((WORD FAR *)d)[1] = b1 ^ (x1 & m2[((WORD)fl >> 2) & 3]);
                } else if (px == 2) {
                    WORD FAR *o = (WORD FAR *)d;
                    const WORD FAR *f = (const WORD FAR *)v;
                    o[0] = f[(fl & 1) ? q0 : q0 + 1];
                    o[1] = f[(fl & 2) ? q0 : q0 + 1];
                    o[2] = f[(fl & 4) ? q1 : q1 + 1];
                    o[3] = f[(fl & 8) ? q1 : q1 + 1];
                } else {
                    DWORD FAR *o = (DWORD FAR *)d;
                    const DWORD FAR *f = (const DWORD FAR *)v;
                    o[0] = f[(fl & 1) ? q0 : q0 + 1];
                    o[1] = f[(fl & 2) ? q0 : q0 + 1];
                    o[2] = f[(fl & 4) ? q1 : q1 + 1];
                    o[3] = f[(fl & 8) ? q1 : q1 + 1];
                }
                fl >>= 4;
            }
        }
    }
}

/* Cinepak (cvid). Bild: Kopf 10 Byte (Flags, Laenge 24 Bit, Breite,
   Hoehe, Streifen; alles big-endian), dann Streifen mit 12 Byte Kopf
   (Art, Laenge 24 Bit, y1, x1, y2, x2; y1 = 0: y2 ist die Hoehe ab dem
   vorigen Streifen). Im Streifen Stuecke (Art, Laenge 24 Bit): 20h-27h
   Codebuecher (v4 bzw. v1; Bit 2: nur 4 Y, Bit 0: nur Eintraege mit
   gesetztem Bit in 32-Bit-Masken), 30h-32h Bloecke 4x4 von oben links
   (30h: Maske v1/v4, 31h: erst Maske ueberspringen/neu, 32h: nur v1).
   v1 = ein Eintrag, jeder Punkt 2x2 vergroessert; v4 = vier Eintraege
   je 2x2. Farbe: r = y + 2v, g = y - u/2 - v, b = y + 2u. Codebuecher
   bleiben je Streifen ueber die Bilder erhalten; Flags Bit 0 = 0:
   Streifen i beginnt mit den Buechern von Streifen i-1. */
static WORD rb16(const BYTE FAR *p) { return ((WORD)p[0] << 8) | p[1]; }
static DWORD rb24(const BYTE FAR *p) { return ((DWORD)p[0] << 16) | ((WORD)p[1] << 8) | p[2]; }
static BYTE clip8(int v) { return (BYTE)(v < 0 ? 0 : v > 255 ? 255 : v); }
static BYTE FAR *cv_book(WORD st, int v1)       /* 0 = kein Speicher       */
{
    if (st >= CV_NS)
        st = CV_NS - 1;
    if (!A->cvsel[st]) {
        if ((A->cvsel[st] = seg_new(2 * CV_BOOK)) == 0)
            return 0;
        fmemset(MKFP(A->cvsel[st], 0), 0, 2 * CV_BOOK);
    }
    return (BYTE FAR *)MKFP(A->cvsel[st], v1 * CV_BOOK);
}
static void cv_books(BYTE FAR *cb, BYTE id, const BYTE FAR *s, const BYTE FAR *e)
{
    WORD i, k, n = (id & 4) ? 4 : 6, ent = CV_ENT;
    DWORD fl = 0, m = 0;
    BYTE c[12];
    int u, v;
    for (i = 0; i < 256; i++, cb += ent) {
        if ((id & 1) && !(m >>= 1)) {
            if (s + 4 > e)
                return;
            fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
            s += 4;
            m = 0x80000000UL;
        }
        if ((id & 1) && !(fl & m))
            continue;
        if (s + n > e)
            return;
        if (A->codec == CO_CVID8)
            fmemcpy(cb, s, 4);          /* Indizes bzw. Grauwerte         */
        else {
            u = n == 6 ? (signed char)s[4] : 0;
            v = n == 6 ? (signed char)s[5] : 0;
            for (k = 0; k < 4; k++) {
                int y = s[k];
                c[k * 3 + 2] = clip8(y + 2 * v);
                c[k * 3 + 1] = clip8(y - u / 2 - v);
                c[k * 3]     = clip8(y + 2 * u);
            }
            gdi_vpx(c, cb, 4);
        }
        s += n;
    }
}
/* 4x4-Block an x der Zeilen r[0..3] (oben zuerst). v1: jeder der vier
   Punkte von c 2x2 gross; v4: vier Eintraege c[0..3] je 2x2 */
static void cv_v1(BYTE FAR * FAR *r, WORD x, const BYTE FAR *c, WORD px)
{
    WORD k;
    for (k = 0; k < 4; k += 2, c += 2 * px)
        if (px == 1) {
            WORD a = c[0] | ((WORD)c[0] << 8), b = c[1] | ((WORD)c[1] << 8);
            WORD FAR *d = (WORD FAR *)(r[k] + x);
            d[0] = a; d[1] = b;
            d = (WORD FAR *)(r[k + 1] + x);
            d[0] = a; d[1] = b;
        } else if (px == 2) {
            WORD a = ((const WORD FAR *)c)[0], b = ((const WORD FAR *)c)[1];
            WORD FAR *d = (WORD FAR *)(r[k] + x * 2);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
            d = (WORD FAR *)(r[k + 1] + x * 2);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
        } else {
            DWORD a = ((const DWORD FAR *)c)[0], b = ((const DWORD FAR *)c)[1];
            DWORD FAR *d = (DWORD FAR *)(r[k] + x * 4);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
            d = (DWORD FAR *)(r[k + 1] + x * 4);
            d[0] = a; d[1] = a; d[2] = b; d[3] = b;
        }
}
static void cv_v4(BYTE FAR * FAR *r, WORD x, const BYTE FAR * FAR *c, WORD px)
{
    WORD k;
    x *= px;
    for (k = 0; k < 4; k++) {
        const BYTE FAR *s = c[k];
        BYTE FAR *d = r[k & 2] + x + (k & 1) * 2 * px, FAR *f = r[(k & 2) + 1] + x + (k & 1) * 2 * px;
        if (px == 1) {
            *(WORD FAR *)d = *(const WORD FAR *)s;
            *(WORD FAR *)f = *(const WORD FAR *)(s + 2);
        } else if (px == 2) {
            *(DWORD FAR *)d = *(const DWORD FAR *)s;
            *(DWORD FAR *)f = *(const DWORD FAR *)(s + 4);
        } else {
            ((DWORD FAR *)d)[0] = ((const DWORD FAR *)s)[0];
            ((DWORD FAR *)d)[1] = ((const DWORD FAR *)s)[1];
            ((DWORD FAR *)f)[0] = ((const DWORD FAR *)s)[2];
            ((DWORD FAR *)f)[1] = ((const DWORD FAR *)s)[3];
        }
    }
}
static void cv_blocks(WORD st, BYTE id, const BYTE FAR *s, const BYTE FAR *e,
                      WORD x1, WORD y1, WORD x2, WORD y2)
{
    BYTE FAR *b1 = cv_book(st, 1), FAR *b4 = cv_book(st, 0);
    WORD x, y, k, px = A->px, ent = CV_ENT;
    DWORD fl = 0, m = 0;
    BYTE FAR *r[4], FAR *rr[4];         /* rr: Rand ueber einen Block     */
    BYTE t[4 * 16];
    const BYTE FAR *q[4];
    BYTE rand;
    if (!b1)
        return;
    for (k = 0; k < 4; k++)
        rr[k] = t + k * 16;
    for (y = y1; y < y2; y += 4) {
        rand = 0;
        for (k = 0; k < 4; k++)         /* Zeilen dieses Blockstreifens   */
            if ((r[k] = y + k < A->h ? ROW(A->h - 1 - (y + k)) : 0) == 0)
                rand = 1;
        for (x = x1; x < x2; x += 4) {
            BYTE am;
            if ((id & 1) && !(m >>= 1)) {
                if (s + 4 > e)
                    return;
                fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
                s += 4;
                m = 0x80000000UL;
            }
            if ((id & 1) && !(fl & m))
                continue;               /* Block bleibt                   */
            if (!(id & 2) && !(m >>= 1)) {
                if (s + 4 > e)
                    return;
                fl = ((DWORD)rb16(s) << 16) | rb16(s + 2);
                s += 4;
                m = 0x80000000UL;
            }
            am = (BYTE)(rand || x + 4 > A->w);
            if ((id & 2) || !(fl & m)) {        /* v1: Punkt je 2x2       */
                if (s + 1 > e)
                    return;
                cv_v1(am ? rr : r, am ? 0 : x, b1 + *s++ * ent, px);
            } else {                            /* v4: Eintrag je 2x2     */
                if (s + 4 > e)
                    return;
                for (k = 0; k < 4; k++)
                    q[k] = b4 + *s++ * ent;
                cv_v4(am ? rr : r, am ? 0 : x, q, px);
            }
            if (am)                     /* nur, was im Bild liegt         */
                for (k = 0; k < 4; k++)
                    if (r[k])
                        fmemcpy(r[k] + x * px, rr[k], (A->w - x < 4 ? A->w - x : 4) * px);
        }
    }
}
static void d_cvid(const BYTE FAR *s, WORD n)
{
    const BYTE FAR *e = s + n;
    BYTE fl;
    WORD ns, i, y0 = 0, x1, y1, x2, y2;
    if (n < 10)
        return;
    fl = s[0];
    ns = rb16(s + 8);
    s += 10;
    for (i = 0; i < ns && s + 12 <= e; i++) {
        const BYTE FAR *se, *c;
        DWORD sl = rb24(s + 1);
        if (sl < 12 || sl > (DWORD)(e - s))
            sl = e - s;
        se = s + (WORD)sl;
        y1 = rb16(s + 4);
        x1 = rb16(s + 6);
        y2 = rb16(s + 8);
        x2 = rb16(s + 10);
        if (!y1) {
            y1 = y0;
            y2 += y0;
        }
        if (x2 > A->w) x2 = A->w;
        if (y2 > A->h + 3) y2 = A->h + 3;
        if (!cv_book(i, 0))
            return;
        if (i > 0 && i < CV_NS && !(fl & 1))
            fmemcpy(cv_book(i, 0), cv_book(i - 1, 0), 2 * CV_BOOK);
        for (c = s + 12; c + 4 <= se; ) {
            BYTE id = c[0];
            DWORD cl = rb24(c + 1);
            const BYTE FAR *ce;
            if (cl < 4 || cl > (DWORD)(se - c))
                cl = se - c;
            ce = c + (WORD)cl;
            if (id >= 0x20 && id <= 0x27)
                cv_books(cv_book(i, (id & 2) != 0), id, c + 4, ce);
            else if (id >= 0x30 && id <= 0x32) {
                cv_blocks(i, id, c + 4, ce, x1, y1, x2, y2);
                break;
            }
            c = ce;
        }
        y0 = y2;
        s = se;
    }
}

/* ein Bild dekodieren (auf das vorige) */
static void decode(DWORD i)
{
    DWORD FAR *t = ent(A->vt, i);
    DWORD off = t[0], len = t[1] & ~KEYF;
    if (!len)                           /* leeres Stueck: Bild bleibt     */
        return;
    if (A->codec == CO_RAW24) {         /* ueber den Lesepuffer umrechnen */
        WORD ls = (WORD)((((DWORD)A->w * 24 + 31) >> 5) << 2), y, k, nr = A->rbsz / ls;
        if (len < (DWORD)ls * A->h)
            return;
        for (y = 0; y < A->h; y += nr) {
            if (nr > A->h - y)
                nr = A->h - y;
            if (!rd(A->vfh, &A->vseek, off, A->rbuf, 0, nr * ls))
                return;
            for (k = 0; k < nr; k++)
                gdi_vpx(MKFP(A->rbuf, k * ls), ROW(y + k), A->w);
            off += (DWORD)nr * ls;
        }
        return;
    }
    if (A->codec == CO_RAW8) {
        WORD k, nr;
        if (len < (DWORD)A->stride * A->h)
            return;
        for (k = 0; k < A->nband; k++) {
            nr = k + 1 < A->nband ? A->rpb : A->h - k * A->rpb;
            if (!rd(A->vfh, &A->vseek, off, A->band[k], 0, nr * A->stride))
                return;
            off += (DWORD)nr * A->stride;
        }
        return;
    }
    if (len > A->rbsz || !rd(A->vfh, &A->vseek, off, A->rbuf, 0, (WORD)len))
        return;
    if (A->codec == CO_RLE8)
        d_rle8(MKFP(A->rbuf, 0), (WORD)len);
    else if (A->codec == CO_CRAM8)
        d_cram8(MKFP(A->rbuf, 0), (WORD)len);
    else if (A->codec == CO_CVID || A->codec == CO_CVID8)
        d_cvid(MKFP(A->rbuf, 0), (WORD)len);
    else
        d_cram16(MKFP(A->rbuf, 0), (WORD)len);
}
static int is_key(DWORD i)
{
    return A->codec == CO_RAW8 || A->codec == CO_RAW24 || (ent(A->vt, i)[1] & KEYF);
}
/* Bild f in den Puffer: weiter ab dem aktuellen oder ab dem letzten
   Schluesselbild davor */
static void show(DWORD f)
{
    DWORD k, i;
    if (!A->nf || A->nofb)
        return;
    if (f >= A->nf)
        f = A->nf - 1;
    if (f == A->cur)
        return;
    for (k = f; k > 0 && !is_key(k); k--)
        ;
    if (A->cur != NONE && A->cur < f && k <= A->cur)
        k = A->cur + 1;
    for (i = k; i <= f; i++)
        decode(i);
    A->cur = f;
}

/* ---- Zeichnen ----------------------------------------------------------- */
static void out_rect(RECT FAR *d)       /* Ziel: x, y, Breite, Hoehe      */
{
    RECT c;
    if (A->dset) {
        *d = A->dst;
        return;
    }
    d->left = d->top = 0;
    if (A->owin && IsWindow(A->owin)) {
        GetClientRect(A->owin, &c);
        d->right = c.right;
        d->bottom = c.bottom;
    } else {
        d->right = A->w;
        d->bottom = A->h;
    }
}
/* Ziel ohne den schnellen Weg (Drucker, einfarbige oder fremde Bitmap aus
   MCI_UPDATE): selbst strecken (naechster Punkt) und in Baendern als DIB
   ausgeben, Punktwerte dafuer zurueck nach B-G-R */
#define SC_MAXW 1600
#define SC_MAXH 1200
static void paint_sc(HDC hd, const RECT FAR *d)
{
    static WORD __far xs[SC_MAXW];      /* Quellbyte je Zielpunkt         */
    WORD DW = (WORD)d->right, DH = (WORD)d->bottom, bp = A->bpp >> 3;
    WORD st, nr, r0, r, x, y, acc, lb = 0, ly = 0xFFFF;
    DWORD FAR *hh = (DWORD FAR *)(A->bi + 8);
    DWORD FAR *ww = (DWORD FAR *)(A->bi + 4);
    BYTE FAR *b;
    if (DW > SC_MAXW || DH > SC_MAXH)
        return;
    st = (WORD)((((DWORD)DW * A->bpp + 31) >> 5) << 2);
    if (!A->sbuf && (A->sbuf = seg_new(RBMAX)) == 0)
        return;
    if (A->vf && (lb = seg_new(A->w * 3)) == 0)
        return;
    for (x = 0, y = 0, acc = 0; x < DW; x++) {     /* x -> Quellspalte y */
        xs[x] = y * bp;
        for (acc += A->w; acc >= DW && y + 1 < A->w; acc -= DW)
            y++;
        if (acc >= DW)
            acc = DW - 1;
    }
    nr = RBMAX / st;
    *ww = DW;
    y = 0;                              /* Quellzeile (von unten)         */
    acc = 0;
    for (r0 = 0; r0 < DH; r0 += nr) {
        WORD n = DH - r0 < nr ? DH - r0 : nr;
        for (r = 0; r < n; r++) {
            const BYTE FAR *q = ROW(y);
            b = (BYTE FAR *)MKFP(A->sbuf, r * st);
            if (lb) {
                if (y != ly)
                    gdi_vrgb(q, MKFP(lb, 0), A->w);
                ly = y;
                q = MKFP(lb, 0);
            }
            if (bp == 1)
                for (x = 0; x < DW; x++)
                    b[x] = q[xs[x]];
            else
                for (x = 0; x < DW; x++, b += 3) {
                    const BYTE FAR *p = q + xs[x];
                    b[0] = p[0]; b[1] = p[1]; b[2] = p[2];
                }
            for (acc += A->h; acc >= DH && y + 1 < A->h; acc -= DH)
                y++;
            if (acc >= DH)
                acc = DH - 1;
        }
        *hh = n;
        StretchDIBits(hd, d->left, d->top + (short)(DH - r0 - n), DW, n, 0, 0, DW, n,
                      MKFP(A->sbuf, 0), A->bi, 0, SRCCOPY);
    }
    *ww = A->w;
    *hh = A->h;
    if (lb)
        seg_del(lb);
}
static void paint(HDC hd, const RECT FAR *d)
{
    WORD op = 0;
    vf_check();
    if (A->cur == NONE)
        show(A->pos);
    if (A->hpal) {                      /* wie MCIAVI: Farben des Films   */
        op = SelectPalette(hd, A->hpal, 0);
        RealizePalette(hd);
    }
    if (!A->nofb && d->right > 0 && d->bottom > 0 &&
        !gdi_video(hd, d, A->w, A->h, (BYTE FAR * FAR *)MKFP(A->rowsel, 0), A->vf ? 0 : A->bi))
        paint_sc(hd, d);
    if (op)
        SelectPalette(hd, op, 0);
}
static void draw(void)
{
    HDC hd;
    RECT d;
    if (!A->owin || !IsWindow(A->owin) || !IsWindowVisible(A->owin))
        return;
    out_rect(&d);
    hd = GetDC(A->owin);
    if (!hd)
        return;
    paint(hd, &d);
    ReleaseDC(A->owin, hd);
    gdi_flush();                        /* gleich auf die Karte (auch     */
}                                       /* waehrend MCI_WAIT)              */

LONG WPROC avi_wnd_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_PAINT: {
        BYTE ps[32];
        HDC hd = BeginPaint(h, ps);
        if (av_sel && h == A->owin && A->nf) {
            RECT d;
            out_rect(&d);
            paint(hd, &d);
        }
        EndPaint(h, ps);
        return 0;
    }
    case WM_ERASEBKGND:
        if (av_sel && h == A->owin && A->nf && !A->dset)
            return 1;
        break;
    case WM_SIZE:
        InvalidateRect(h, 0, 0);
        break;
    case WM_CLOSE:                      /* wie MCIAVI: anhalten, verbergen */
        if (av_sel && h == A->dwnd) {
            av_halt();
            ShowWindow(h, SW_HIDE);
            return 0;
        }
        break;
    case WM_DESTROY:
        if (av_sel) {
            if (h == A->dwnd)
                A->dwnd = 0;
            if (h == A->owin)
                A->owin = A->dwnd;
        }
        break;
    }
    return DefWindowProc(h, m, wp, lp);
}

/* ---- Oeffnen und Schliessen ------------------------------------------ */
void av_close(void)
{
    WORD k;
    if (!av_sel)
        return;
    av_halt();
    if (A->dwnd && IsWindow(A->dwnd)) {
        DestroyWindow(A->dwnd);
        gdi_flush();                    /* Fenster weg, bevor die Palette
                                           geht (sonst kurz falsche Farben) */
    }
    A->dwnd = A->owin = 0;
    if (A->vfh)
        DosClose(A->vfh);
    if (A->afh)
        DosClose(A->afh);
    A->vfh = A->afh = 0;
    for (k = 0; k < NTS; k++) {
        if (A->vt[k]) seg_del(A->vt[k]);
        if (A->at[k]) seg_del(A->at[k]);
    }
    fb_free();
    if (A->ccs)
        seg_del(A->ccs);
    if (A->hpal)
        DeleteObject(A->hpal);
    if (A->rbuf)
        seg_del(A->rbuf);
    if (A->sbuf)
        seg_del(A->sbuf);
    seg_del(av_sel);
    av_sel = 0;
}

/* style/parent: MCI_DGV_OPEN_WS/_PARENT (sonst Vorgabe), -> MCIERR */
WORD av_open(LPCSTR path, DWORD style, int use_style, HWND parent)
{
    static BYTE hd[12];
    WORD tmp = 0, r = MCIERR_INVALID_FILE;
    DWORD p, end, movi = 0, mend = 0, ip = 0, isz = 0, hp = 0, hsz = 0, maxv = 0, i;
    int vs, as;
    LPCSTR nm;
    av_close();
    if ((av_sel = seg_new(sizeof(struct avst))) == 0)
        return MCIERR_OUT_OF_MEMORY;
    fmemset(A, 0, sizeof(struct avst));
    A->cur = NONE;
    fstrncpy(A->path, path, sizeof(A->path));
    A->vfh = fapi_sel(NK_OPEN, av_sel, OFFOF(A->path), 0, 0);
    A->afh = fapi_sel(NK_OPEN, av_sel, OFFOF(A->path), 0, 0);
    if (NK_FAILED(A->vfh) || NK_FAILED(A->afh)) {
        if (!NK_FAILED(A->vfh)) DosClose(A->vfh);
        if (!NK_FAILED(A->afh)) DosClose(A->afh);
        A->vfh = A->afh = 0;
        av_close();
        return MCIERR_FILE_NOT_FOUND;
    }
    if (!rd(A->vfh, &A->vseek, 0, SELOF((void FAR *)hd), OFFOF((void FAR *)hd), 12) ||
        rd32(hd) != FCC('R','I','F','F') || rd32(hd + 8) != FCC('A','V','I',' '))
        goto fail;
    end = rd32(hd + 4) + 8;
    /* oberste Ebene: LIST hdrl, LIST movi, idx1 */
    for (p = 12; p + 12 <= end; ) {
        DWORD id, sz;
        if (!rd(A->vfh, &A->vseek, p, SELOF((void FAR *)hd), OFFOF((void FAR *)hd), 12))
            break;
        id = rd32(hd);
        sz = rd32(hd + 4);
        if (id == FCC('L','I','S','T') && rd32(hd + 8) == FCC('h','d','r','l'))
            hp = p + 8, hsz = sz;
        else if (id == FCC('L','I','S','T') && rd32(hd + 8) == FCC('m','o','v','i'))
            movi = p + 8, mend = sz > end - p - 8 ? end : p + 8 + sz;
        else if (id == FCC('i','d','x','1'))
            ip = p + 8, isz = sz;
        if (sz > end - p - 8)           /* abgeschnitten oder beschaedigt: */
            break;                      /* p liefe sonst ueber oder ewig  */
        p += 8 + sz + (sz & 1);
    }
    if (!hp || !movi || hsz > RBMAX || hsz < 4)
        goto fail;
    if ((tmp = seg_new(hsz > 4096 ? (WORD)hsz : 4096)) == 0) {
        r = MCIERR_OUT_OF_MEMORY;
        goto fail;
    }
    if (!rd(A->vfh, &A->vseek, hp, tmp, 0, (WORD)hsz) || !hdr_parse(MKFP(tmp, 0), (WORD)hsz, &vs, &as))
        goto fail;
    A->w = (WORD)rd32(A->bi + 4);
    A->h = (WORD)rd32(A->bi + 8);
    if ((A->codec = pick_codec()) == 0) {
        r = MCIERR_AVI_NOCODEC;
        goto fail;
    }
    A->bpp = A->codec == CO_RAW24 || A->codec == CO_CRAM16 || A->codec == CO_CVID ? 24 : 8;
    A->px = 1;
    if (A->bpp == 24)                   /* gleich als Punktwerte          */
        vf_set();
    /* fuer StretchDIBits: unverdichtet mit der eigenen Bittiefe */
    *(WORD FAR *)(A->bi + 14) = A->bpp;
    *(DWORD FAR *)(A->bi + 16) = 0;
    *(DWORD FAR *)(A->bi + 20) = 0;
    if (A->bpp == 24)
        *(DWORD FAR *)(A->bi + 32) = 0;
    else if (!rd32(A->bi + 32) || rd32(A->bi + 32) > 256)
        *(DWORD FAR *)(A->bi + 32) = 256;
    if (A->codec == CO_CVID8) {         /* ohne Farbtabelle: grau         */
        BYTE FAR *ct = A->bi + 40;
        for (i = 0; i < 1024 && !ct[i]; i++)
            ;
        if (i == 1024)
            for (i = 0; i < 256; i++) {
                ct[i * 4] = ct[i * 4 + 1] = ct[i * 4 + 2] = (BYTE)i;
                ct[i * 4 + 3] = 0;
            }
        *(DWORD FAR *)(A->bi + 32) = 256;
    }
    if (as >= 0 && !mm_fmtchk(&A->af) && A->af.nBlockAlign && A->af.nAvgBytesPerSec)  /* Teiler */
        A->has_a = 1;
    if (ip && isz >= 16)
        idx_read(ip, isz, movi, vs, as, tmp);
    if (!A->nf) {                       /* kein oder leerer Index        */
        A->na = A->alen = 0;
        movi_scan(movi + 4, mend, vs, as, tmp);
    }
    if (!A->nf)
        goto fail;
    if (!A->has_a)
        A->na = 0;
    for (i = 0; i < A->nf; i++)
        if ((ent(A->vt, i)[1] & ~KEYF) > maxv)
            maxv = ent(A->vt, i)[1] & ~KEYF;
    A->rbsz = maxv > RBMAX ? RBMAX : maxv < 16 ? 16 : (WORD)maxv;
    if (A->w > 10000 || !fb_alloc() || (A->codec != CO_RAW8 && (A->rbuf = seg_new(A->rbsz)) == 0) ||
        (A->codec == CO_CRAM16 && (A->ccs = seg_new(CCN * 6)) == 0)) {
        r = MCIERR_OUT_OF_MEMORY;
        goto fail;
    }
    if (A->ccs)
        fmemset(MKFP(A->ccs, 0), 0, CCN * 2);
    if (A->bpp == 8 && gdi_paldev()) {  /* LOGPALETTE aus der Farbtabelle */
        BYTE FAR *lp = MKFP(tmp, 0);
        const BYTE FAR *ct = A->bi + 40;
        WORD n = (WORD)rd32(A->bi + 32);
        *(WORD FAR *)lp = 0x300;
        *(WORD FAR *)(lp + 2) = n;
        for (i = 0; i < n; i++) {
            lp[4 + i * 4] = ct[i * 4 + 2];
            lp[5 + i * 4] = ct[i * 4 + 1];
            lp[6 + i * 4] = ct[i * 4];
            lp[7 + i * 4] = 0;
        }
        A->hpal = CreatePalette(lp);
    }
    seg_del(tmp);
    /* eigenes Fenster (verborgen bis PLAY), Titel = Dateiname */
    for (nm = path; *path; path++)
        if (*path == '\\' || *path == ':')
            nm = path + 1;
    fstrncpy(A->title, nm, sizeof(A->title));
    {
        RECT wr;
        DWORD st = use_style ? style : WS_AVIWND;
        wr.left = wr.top = 0;
        wr.right = A->w;
        wr.bottom = A->h;
        AdjustWindowRect(&wr, st, 0);
        A->dwnd = CreateWindow(k_cls, A->title, st,
                               (st & WS_CHILD) ? 0 : CW_USEDEFAULT, (st & WS_CHILD) ? 0 : CW_USEDEFAULT,
                               wr.right - wr.left, wr.bottom - wr.top,
                               use_style || parent ? parent : 0, 0, 0, 0);
        A->owin = A->dwnd;
    }
    return 0;
fail:
    if (tmp)
        seg_del(tmp);
    av_close();
    return r;
}

/* ---- Wiedergabe --------------------------------------------------------- */
int av_feed(void)                       /* Tonthread/Hauptschleife, gesperrt */
{
    if (!av_sel || S->owner != 4)
        return 0;
    for (;;) {
        WORD w;
        if (A->abpos == A->ablen) {
            WORD n;
            DWORD FAR *e;
            if (!A->adleft)
                return 0;
            while (!A->aleft) {
                if (++A->ai >= A->na) {
                    A->adleft = 0;
                    return 0;
                }
                e = ent(A->at, A->ai);
                A->aleft = e[1];
                A->aseek = e[0];
                fapi_sel(NK_SEEK, av_sel, A->afh, OFFOF(&A->aseek), 0);
            }
            n = A->aleft > ABUF ? ABUF : (WORD)A->aleft;
            if (n > A->adleft)
                n = (WORD)A->adleft;
            n -= n % A->af.nBlockAlign;
            if (!n) {
                A->aleft = 0;
                continue;
            }
            if (fapi_sel(NK_READ, av_sel, A->afh, OFFOF(A->abuf), n) != n) {
                A->adleft = 0;
                return 0;
            }
            A->aleft -= n;
            A->adleft -= n;
            A->abpos = 0;
            A->ablen = n;
        }
        w = mm_stwrite(av_sel, OFFOF(A->abuf) + A->abpos, A->ablen - A->abpos);
        if (!w)
            return 1;
        A->abpos += w;
    }
}
static void audio_stop(void)
{
    mm_lock();
    if (mm_sel && S->owner == 4)
        mm_stclose();
    mm_unlock();
    A->aon = 0;
}
static void audio_start(void)
{
    DWORD ab, tb, sum = 0, i;
    A->aon = 0;
    if (!A->has_a || A->mute || !A->na || !mm_init())
        return;
    mm_lock();
    if (S->owner == 2)
        sndPlaySound(0, 0);
    if (S->owner || mm_stopen(&A->af, 4)) {    /* waveOut/waveaudio: ohne Ton */
        mm_unlock();
        return;
    }
    ab = ms2b(f2ms(A->from));
    tb = A->to >= A->nf ? A->alen : ms2b(f2ms(A->to));
    for (i = 0; i < A->na; i++) {
        DWORD l = ent(A->at, i)[1];
        if (sum + l > ab)
            break;
        sum += l;
    }
    A->ai = i;
    A->aleft = 0;
    A->adleft = tb > ab ? tb - ab : 0;
    A->abpos = A->ablen = 0;
    if (i < A->na) {
        DWORD FAR *e = ent(A->at, i);
        A->aleft = e[1] - (ab - sum);
        A->aseek = e[0] + (ab - sum);
        fapi_sel(NK_SEEK, av_sel, A->afh, OFFOF(&A->aseek), 0);
    } else
        A->adleft = 0;
    A->abase = b2ms(ab);
    A->aon = 1;
    av_feed();
    mm_unlock();
}
static void timer_from(DWORD ms)
{
    A->tbase = ms;
    A->tacc = 0;
    A->tlast = mm_qticks();
}
static DWORD av_clock(void)
{
    WORD now;
    if (A->aon) {
        mm_lock();
        if (S->owner == 4) {
            DWORD p;
            mm_stclock();
            p = S->written - S->backlog;
            mm_unlock();
            A->lastms = A->abase + b2ms(p);
            return A->lastms;
        }
        mm_unlock();
        A->aon = 0;                     /* Ton zu Ende: mit der Uhr weiter */
        timer_from(A->lastms);
    }
    now = mm_qticks();
    A->tacc += (DWORD)(WORD)(now - A->tlast) * 10;
    A->tlast = now;
    return A->tbase + A->tacc;
}

DWORD av_frames(void) { return av_sel ? A->nf : 0; }
DWORD av_usf(void) { return av_sel ? A->usf : 66667UL; }
int   av_playing(void) { return av_sel && A->play; }
DWORD av_where(void) { return av_sel ? A->pos : 0; }
HWND  av_hwnd(void) { return av_sel ? A->owin : 0; }
WORD  av_hpal(void) { return av_sel ? A->hpal : 0; }
void  av_size(WORD FAR *w, WORD FAR *h) { *w = av_sel ? A->w : 0; *h = av_sel ? A->h : 0; }

WORD av_play(DWORD from, DWORD to, int loop)
{
    if (!av_sel || !A->nf)
        return MCIERR_FILENAME_REQUIRED;
    av_halt();
    if (to > A->nf)
        to = A->nf;
    if (from >= to)
        from = to ? to - 1 : 0;
    A->from = from;
    A->to = to;
    A->loop = (BYTE)loop;
    A->pos = from;
    if (A->owin == A->dwnd && A->dwnd && !IsWindowVisible(A->dwnd)) {
        ShowWindow(A->dwnd, SW_SHOWNORMAL);
        UpdateWindow(A->dwnd);          /* Rahmen gleich (auch bei wait)  */
    }
    show(from);
    draw();
    A->play = 1;
    timer_from(f2ms(from));
    A->lastms = f2ms(from);
    audio_start();
    return 0;
}
void av_halt(void)
{
    if (!av_sel || !A->play)
        return;
    A->play = 0;
    audio_stop();
}
void av_seek(DWORD f)
{
    if (!av_sel)
        return;
    av_halt();
    A->pos = f > A->nf ? A->nf : f;
    show(A->pos);
    draw();
}
/* Hauptschleife: faelliges Bild zeigen, Ende erkennen */
void av_tick(void)
{
    DWORD f, k;
    WORD now;
    if (!av_sel || !A->play)
        return;
    f = ms2f(av_clock());
    if (f >= A->to) {
        if (A->loop) {
            audio_stop();
            A->pos = A->from;
            show(A->from);
            draw();
            timer_from(f2ms(A->from));
            A->lastms = f2ms(A->from);
            audio_start();
            return;
        }
        show(A->to - 1);
        draw();
        A->pos = A->to;
        av_halt();
        return;
    }
    A->pos = f;
    if (f == A->cur)
        return;
    /* Je Aufruf nur ein Bild dekodieren, damit die Hauptschleife dazwischen
       Eingaben und die anderen Programme bedient (Fund des Nutzers: neben
       einem Video war die Oberflaeche zaeh, das Videofenster liess sich
       nicht schliessen - show() dekodierte bis zu einer Sekunde am Stueck).
       Liegt der naechste Schluessel naeher am Ziel, dort weiter; gezeigt
       wird, sobald das Ziel erreicht ist, sonst alle 250 ms. */
    for (k = f; k > 0 && !is_key(k); k--)
        ;
    if (A->cur == NONE || A->cur > f || k > A->cur + 1)
        A->cur = k;
    else
        A->cur++;
    decode(A->cur);
    now = mm_qticks();
    if (A->cur == f || (WORD)(now - A->tdraw) >= 25) {
        draw();
        A->tdraw = now;
    }
}

/* ---- Fenster und Ziel ---------------------------------------------------- */
void av_window(HWND h)                  /* 0 = eigenes Fenster            */
{
    if (!av_sel)
        return;
    A->owin = h && IsWindow(h) ? h : A->dwnd;
    if (A->owin)
        InvalidateRect(A->owin, 0, 1);
}
void av_state(short cmd)
{
    if (av_sel && A->owin)
        ShowWindow(A->owin, cmd);
}
void av_text(LPCSTR t)
{
    if (av_sel && A->dwnd)
        SetWindowText(A->dwnd, t);
}
void av_mute(int on)
{
    if (!av_sel)
        return;
    A->mute = (BYTE)on;
    if (on && A->aon) {
        DWORD ms = av_clock();
        audio_stop();
        timer_from(ms);
    }
}
/* what: 1 Quelle, 2 Ziel, 3 Fenster; r = 0: Vorgabe */
void av_put(WORD what, const RECT FAR *r)
{
    if (!av_sel)
        return;
    if (what == 2) {
        A->dset = r != 0;
        if (r)
            A->dst = *r;
        if (A->owin)
            InvalidateRect(A->owin, 0, 1);
    } else if (what == 3 && A->owin && r) {
        RECT wr;
        DWORD st = 0;
        wr.left = wr.top = 0;
        wr.right = r->right;
        wr.bottom = r->bottom;
        if (A->owin == A->dwnd)
            st = WS_AVIWND;
        AdjustWindowRect(&wr, st, 0);
        SetWindowPos(A->owin, 0, r->left, r->top, wr.right - wr.left, wr.bottom - wr.top, 0x14);
    }
}
void av_rect(WORD what, RECT FAR *r)
{
    r->left = r->top = 0;
    r->right = r->bottom = 0;
    if (!av_sel)
        return;
    if (what == 1) {
        r->right = A->w;
        r->bottom = A->h;
    } else if (what == 2)
        out_rect(r);
    else if (A->owin) {
        GetWindowRect(A->owin, r);
        r->right -= r->left;
        r->bottom -= r->top;
    }
}
void av_update(HDC hd, const RECT FAR *r)
{
    RECT d;
    if (!av_sel || !hd || !A->nf)
        return;
    if (r)
        d = *r;
    else
        out_rect(&d);
    paint(hd, &d);
}
void av_step(long n)
{
    long p;
    if (!av_sel || !A->nf)
        return;
    av_halt();
    p = (long)A->pos + n;
    if (p < 0)
        p = 0;
    if (p >= (long)A->nf)
        p = A->nf - 1;
    A->pos = (DWORD)p;
    if (A->owin == A->dwnd && A->dwnd && !IsWindowVisible(A->dwnd)) {
        ShowWindow(A->dwnd, SW_SHOWNORMAL);
        UpdateWindow(A->dwnd);
    }
    show(A->pos);
    draw();
}
