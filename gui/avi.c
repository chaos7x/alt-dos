/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: AVI-Wiedergabe fuer MCI avivideo (docs/MULTIMEDIA.md
 * Stufe 4). Eigener Code nach der RIFF-/AVI-Beschreibung (Microsoft
 * "AVI File Format", RIFF-Kapitel des Multimedia-SDK) und der
 * Formatbeschreibungen von MS Video 1 (CRAM) und Cinepak (cvid) in der
 * Wiki von multimedia.cx; nichts uebernommen.
 *
 * Mehrere AVI-Dateien nebeneinander (seit 26.12.2026, vorher eine: TZ-Video
 * Master oeffnet die naechste, bevor es die vorige schliesst): der Zustand
 * liegt je Datei in einem Segment, mci.c waehlt es mit av_use(). Ton hat
 * wie bisher nur einer (aud_sel). Beim Oeffnen liest avi.c die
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
 * Ton (PCM oder verdichtet wie waveaudio) laeuft als Besitzer 4 ueber den Strom von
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
#include "vdec.h"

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
#define TPS     (1u << TSH)             /* Segment zu 8 Byte, bis NTS     */
#define NTS     32                      /* Segmente = 131072 Bilder bzw.
                                           Tonstuecke (MP3: je Rahmen eins) */
#define KEYF    0x80000000UL
#define NONE    0xFFFFFFFFUL
#define ABUF    4096
#define RBMAX   0xFF00u                 /* Lesepuffer hoechstens          */

struct avst {
    WORD  vfh, afh;                     /* Bild und Ton je eigenes Handle */
    DWORD vseek, aseek;                 /* NK_SEEK: Stelle               */
    struct vdec v;                      /* Dekoder und Bildpuffer         */
    BYTE  nofb;                         /* kein Speicher fuer das Bild    */
    WORD  rbuf, rbsz;                   /* Lesepuffer der Bilder          */
    DWORD usf;                          /* Mikrosekunden je Bild          */
    DWORD nf, na;                       /* Bilder, Tonstuecke             */
    WORD  vt[NTS], at[NTS];             /* Tabellen                       */
    DWORD alen;                         /* Ton gesamt (Byte)              */
    WAVEFMT ax;                         /* Format des Tons samt Anhang    */
#define af ax.f
    DWORD arate, ascale;                /* arate != 0: MP3, ein Rahmen je
                                           Stueck, Stelle ueber ihre Zahl */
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
    char  title[80];
    char  path[264];
    BYTE  abuf[ABUF];
};
#define NAV     8                       /* Filme zugleich (mci.c NMCI)    */
static WORD av_tab[NAV];
static WORD av_sel;                     /* gerade gewaehlter Film         */
static WORD aud_sel;                    /* wessen Ton laeuft (Tonthread)  */
#define A ((struct avst FAR *)MKFP(av_sel, 0))

static const char __far k_cls[] = "AVIWnd";

/* Film fuer die folgenden av_*-Aufrufe. Aufrufe an Fenster koennen an ein
   anderes Programm abgeben, das seinen eigenen Film waehlt: danach av_use()
   mit der gemerkten Nummer */
void av_use(WORD s) { av_sel = s; }
WORD av_cur(void) { return av_sel; }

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
/* Zeit -> Tonstueck (arate/ascale Stuecke je Sekunde)                    */
static DWORD ms2k(DWORD ms)
{
    return (ms / 1000) * A->arate / A->ascale + (ms % 1000) * A->arate / 1000 / A->ascale;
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
                    fmemcpy(&A->ax, sf, sfn > sizeof(A->ax) ? sizeof(A->ax) : sfn);
                    if (A->af.wFormatTag >= 0x50 && shn >= 48 && !rd32(sh + 44)) {
                        A->ascale = rd32(sh + 20);
                        A->arate = rd32(sh + 24);
                        while (A->arate > 0xFFFFUL || A->ascale > 0xFFFFUL)
                            A->arate >>= 1, A->ascale >>= 1;
                        if (!A->ascale)
                            A->arate = 0;
                    }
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

static void show(DWORD f);
/* vor dem Zeichnen: hat sich das Format geaendert? Neue Systempalette:
   Puffer und Buecher auf die naechsten Farben umschreiben; andere
   Farbtiefe: neu anlegen und ab dem Schluesselbild dekodieren */
static void vf_check(void)
{
    DWORD c = A->cur;
    if (!A->v.vf || A->v.vf == gdi_vfmt())
        return;
    if (A->v.px == 1 && (gdi_vfmt() & 7) == 1) {
        vd_remap(&A->v);
        return;
    }
    vd_free(&A->v);
    vd_devfmt(&A->v);
    A->nofb = !vd_alloc(&A->v);
    A->cur = NONE;
    if (c != NONE)
        show(c);
}

/* ein Bild dekodieren (auf das vorige) */
static void decode(DWORD i)
{
    DWORD FAR *t = ent(A->vt, i);
    DWORD off = t[0], len = t[1] & ~KEYF;
    if (!len)                           /* leeres Stueck: Bild bleibt     */
        return;
    if (A->v.codec == CO_RAW24) {         /* ueber den Lesepuffer umrechnen */
        WORD ls = (WORD)((((DWORD)A->v.w * 24 + 31) >> 5) << 2), y, k, nr = A->rbsz / ls;
        if (len < (DWORD)ls * A->v.h)
            return;
        for (y = 0; y < A->v.h; y += nr) {
            if (nr > A->v.h - y)
                nr = A->v.h - y;
            if (!rd(A->vfh, &A->vseek, off, A->rbuf, 0, nr * ls))
                return;
            for (k = 0; k < nr; k++)
                gdi_vpx(MKFP(A->rbuf, k * ls), VROW(&A->v, y + k), A->v.w);
            off += (DWORD)nr * ls;
        }
        return;
    }
    if (A->v.codec == CO_RAW8) {
        WORD k, nr;
        if (len < (DWORD)A->v.stride * A->v.h)
            return;
        for (k = 0; k < A->v.nband; k++) {
            nr = k + 1 < A->v.nband ? A->v.rpb : A->v.h - k * A->v.rpb;
            if (!rd(A->vfh, &A->vseek, off, A->v.band[k], 0, nr * A->v.stride))
                return;
            off += (DWORD)nr * A->v.stride;
        }
        return;
    }
    if (len > A->rbsz || !rd(A->vfh, &A->vseek, off, A->rbuf, 0, (WORD)len))
        return;
    vd_frame(&A->v, MKFP(A->rbuf, 0), (WORD)len);
}
static int is_key(DWORD i)
{
    return A->v.codec == CO_RAW8 || A->v.codec == CO_RAW24 || (ent(A->vt, i)[1] & KEYF);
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
        d->right = A->v.w;
        d->bottom = A->v.h;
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
    WORD DW = (WORD)d->right, DH = (WORD)d->bottom, bp = A->v.bpp >> 3;
    WORD st, nr, r0, r, x, y, acc, lb = 0, ly = 0xFFFF;
    DWORD FAR *hh = (DWORD FAR *)(A->bi + 8);
    DWORD FAR *ww = (DWORD FAR *)(A->bi + 4);
    BYTE FAR *b;
    if (DW > SC_MAXW || DH > SC_MAXH)
        return;
    st = (WORD)((((DWORD)DW * A->v.bpp + 31) >> 5) << 2);
    if (!A->sbuf && (A->sbuf = seg_new(RBMAX)) == 0)
        return;
    if (A->v.vf && (lb = seg_new(A->v.w * 3)) == 0)
        return;
    for (x = 0, y = 0, acc = 0; x < DW; x++) {     /* x -> Quellspalte y */
        xs[x] = y * bp;
        for (acc += A->v.w; acc >= DW && y + 1 < A->v.w; acc -= DW)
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
            const BYTE FAR *q = VROW(&A->v, y);
            b = (BYTE FAR *)MKFP(A->sbuf, r * st);
            if (lb) {
                if (y != ly)
                    gdi_vrgb(q, MKFP(lb, 0), A->v.w);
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
            for (acc += A->v.h; acc >= DH && y + 1 < A->v.h; acc -= DH)
                y++;
            if (acc >= DH)
                acc = DH - 1;
        }
        *hh = n;
        StretchDIBits(hd, d->left, d->top + (short)(DH - r0 - n), DW, n, 0, 0, DW, n,
                      MKFP(A->sbuf, 0), A->bi, 0, SRCCOPY);
    }
    *ww = A->v.w;
    *hh = A->v.h;
    if (lb)
        seg_del(lb);
}
static void paint(HDC hd, const RECT FAR *d)
{
    WORD op = 0, me = av_sel;
    vf_check();
    if (A->cur == NONE)
        show(A->pos);
    if (A->hpal) {                      /* wie MCIAVI: Farben des Films   */
        op = SelectPalette(hd, A->hpal, 0);
        RealizePalette(hd);
        av_sel = me;                    /* WM_PALETTECHANGED              */
    }
    if (!A->nofb && d->right > 0 && d->bottom > 0 &&
        !gdi_video(hd, d, A->v.w, A->v.h, (BYTE FAR * FAR *)MKFP(A->v.rowsel, 0), A->v.vf ? 0 : A->bi))
        paint_sc(hd, d);
    if (op)
        SelectPalette(hd, op, 0);
}
static void draw(void)
{
    HDC hd;
    RECT d;
    WORD me = av_sel;
    if (!A->owin || !IsWindow(A->owin) || !IsWindowVisible(A->owin))
        return;
    out_rect(&d);
    hd = GetDC(A->owin);
    av_sel = me;
    if (!hd)
        return;
    paint(hd, &d);
    ReleaseDC(A->owin, hd);
    gdi_flush();                        /* gleich auf die Karte (auch     */
}                                       /* waehrend MCI_WAIT)              */

static LONG wnd_msg(HWND h, WORD m, WORD wp, DWORD lp)
{
    switch (m) {
    case WM_PAINT: {
        BYTE ps[32];
        WORD me = av_sel;
        HDC hd = BeginPaint(h, ps);
        av_sel = me;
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
LONG WPROC avi_wnd_proc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD old = av_sel, k;
    LONG r;
    for (k = 0; k < NAV; k++)
        if ((av_sel = av_tab[k]) != 0 && (A->dwnd == h || A->owin == h))
            break;
    if (k == NAV)
        av_sel = 0;
    r = wnd_msg(h, m, wp, lp);
    for (k = 0; k < NAV && av_tab[k] != old; k++)
        ;
    av_sel = k < NAV ? old : 0;         /* inzwischen geschlossen?        */
    return r;
}

/* ---- Oeffnen und Schliessen ------------------------------------------ */
static void audio_stop(void);
void av_close(void)
{
    WORD k, me = av_sel;
    if (!av_sel)
        return;
    av_halt();
    if (aud_sel == av_sel)              /* Rest nach dem letzten Bild     */
        audio_stop();
    mm_lock();
    dec_drop();
    mm_unlock();
    if (A->dwnd && IsWindow(A->dwnd)) {
        DestroyWindow(A->dwnd);
        gdi_flush();                    /* Fenster weg, bevor die Palette
                                           geht (sonst kurz falsche Farben) */
        av_sel = me;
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
    vd_free(&A->v);
    if (A->hpal)
        DeleteObject(A->hpal);
    if (A->rbuf)
        seg_del(A->rbuf);
    if (A->sbuf)
        seg_del(A->sbuf);
    for (k = 0; k < NAV; k++)
        if (av_tab[k] == av_sel)
            av_tab[k] = 0;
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
    WORD me;
    LPCSTR nm;
    for (me = 0; me < NAV && av_tab[me]; me++)
        ;
    av_sel = 0;
    if (me == NAV || (av_sel = seg_new(sizeof(struct avst))) == 0)
        return MCIERR_OUT_OF_MEMORY;
    av_tab[me] = av_sel;
    me = av_sel;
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
    A->v.w = (WORD)rd32(A->bi + 4);
    A->v.h = (WORD)rd32(A->bi + 8);
    if ((A->v.codec = vd_codec(A->bi)) == 0) {
        r = MCIERR_AVI_NOCODEC;
        goto fail;
    }
    A->v.bpp = A->v.codec == CO_RAW24 || A->v.codec == CO_CRAM16 || A->v.codec == CO_CVID ? 24 : 8;
    A->v.px = 1;
    if (A->v.bpp == 24)                   /* gleich als Punktwerte          */
        vd_devfmt(&A->v);
    /* fuer StretchDIBits: unverdichtet mit der eigenen Bittiefe */
    *(WORD FAR *)(A->bi + 14) = A->v.bpp;
    *(DWORD FAR *)(A->bi + 16) = 0;
    *(DWORD FAR *)(A->bi + 20) = 0;
    if (A->v.bpp == 24)
        *(DWORD FAR *)(A->bi + 32) = 0;
    else if (!rd32(A->bi + 32) || rd32(A->bi + 32) > 256)
        *(DWORD FAR *)(A->bi + 32) = 256;
    if (A->v.codec == CO_CVID8) {         /* ohne Farbtabelle: grau         */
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
    if (as >= 0 && A->af.wFormatTag != 1)
        A->af.nAvgBytesPerSec = dec_avg(&A->ax);
    if (as >= 0 && !mm_fmtany(&A->ax) && A->af.nBlockAlign && A->af.nAvgBytesPerSec)  /* Teiler */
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
    if (A->v.w > 10000 || !vd_alloc(&A->v) || (A->v.codec != CO_RAW8 && (A->rbuf = seg_new(A->rbsz)) == 0)) {
        r = MCIERR_OUT_OF_MEMORY;
        goto fail;
    }
    if (A->v.bpp == 8 && gdi_paldev()) {  /* LOGPALETTE aus der Farbtabelle */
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
        HWND nw;
        DWORD st = use_style ? style : WS_AVIWND;
        wr.left = wr.top = 0;
        wr.right = A->v.w;
        wr.bottom = A->v.h;
        AdjustWindowRect(&wr, st, 0);
        nw = CreateWindow(k_cls, A->title, st,
                               (st & WS_CHILD) ? 0 : CW_USEDEFAULT, (st & WS_CHILD) ? 0 : CW_USEDEFAULT,
                               wr.right - wr.left, wr.bottom - wr.top,
                               use_style || parent ? parent : 0, 0, 0, 0);
        av_sel = me;
        A->dwnd = A->owin = nw;
    }
    return 0;
fail:
    if (tmp)
        seg_del(tmp);
    av_close();
    return r;
}

/* ---- Wiedergabe --------------------------------------------------------- */
/* nur ueber aud_sel: der Tonthread laeuft neben av_use()                */
int av_feed(void)                       /* Tonthread/Hauptschleife, gesperrt */
{
    struct avst FAR *P = MKFP(aud_sel, 0);
    if (!aud_sel || S->owner != 4)
        return 0;
    for (;;) {
        WORD w;
        if (P->abpos == P->ablen) {
            WORD n;
            DWORD FAR *e;
            if (!P->adleft)
                return 0;
            while (!P->aleft) {
                if (++P->ai >= P->na) {
                    P->adleft = 0;
                    return 0;
                }
                e = ent(P->at, P->ai);
                P->aleft = e[1];
                P->aseek = e[0];
                fapi_sel(NK_SEEK, aud_sel, P->afh, OFFOF(&P->aseek), 0);
            }
            n = P->aleft > ABUF ? ABUF : (WORD)P->aleft;
            if (n > P->adleft)
                n = (WORD)P->adleft;
            if (P->af.wFormatTag == 1)
                n -= n % P->af.nBlockAlign;
            if (!n) {
                P->aleft = 0;
                continue;
            }
            if (fapi_sel(NK_READ, aud_sel, P->afh, OFFOF(P->abuf), n) != n) {
                P->adleft = 0;
                return 0;
            }
            P->aleft -= n;
            P->adleft -= n;
            P->abpos = 0;
            P->ablen = n;
        }
        w = mm_stwrite(aud_sel, OFFOF(P->abuf) + P->abpos, P->ablen - P->abpos);
        if (!w)
            return 1;
        P->abpos += w;
    }
}
static void audio_stop(void)
{
    mm_lock();
    if (aud_sel == av_sel) {
        if (mm_sel && S->owner == 4)
            mm_stclose();
        aud_sel = 0;
    }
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
    if (S->owner || mm_stopen(&A->ax, 4)) {    /* waveOut/waveaudio: ohne Ton */
        mm_unlock();
        return;
    }
    if (A->arate) {                     /* so viele Rahmen davor          */
        DWORD n = ms2k(f2ms(A->from)), m = A->to >= A->nf ? NONE : ms2k(f2ms(A->to));
        for (i = 0, tb = 0; i < A->na && i < m; i++) {
            if (i < n)
                sum += ent(A->at, i)[1];
            tb += ent(A->at, i)[1];
        }
        ab = sum;
        i = n < A->na ? n : A->na;
        n = i * A->ascale;
        A->abase = (n / A->arate) * 1000 + (n % A->arate) * 1000 / A->arate;
    } else {
        ab = ms2b(f2ms(A->from));
        tb = A->to >= A->nf ? A->alen : ms2b(f2ms(A->to));
        for (i = 0; i < A->na; i++) {
            DWORD l = ent(A->at, i)[1];
            if (sum + l > ab)
                break;
            sum += l;
        }
        A->abase = b2ms(ab);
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
    A->aon = 1;
    aud_sel = av_sel;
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
        if (S->owner == 4 && aud_sel == av_sel) {
            mm_stclock();
            A->lastms = A->abase + mm_stms();
            mm_unlock();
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
void  av_size(WORD FAR *w, WORD FAR *h) { *w = av_sel ? A->v.w : 0; *h = av_sel ? A->v.h : 0; }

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
        WORD me = av_sel;
        ShowWindow(A->dwnd, SW_SHOWNORMAL);
        av_sel = me;
        UpdateWindow(A->dwnd);          /* Rahmen gleich (auch bei wait)  */
        av_sel = me;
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
static void tick1(void)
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

void av_tick(void)
{
    WORD k;
    for (k = 0; k < NAV; k++)
        if ((av_sel = av_tab[k]) != 0)
            tick1();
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
        r->right = A->v.w;
        r->bottom = A->v.h;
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
        WORD me = av_sel;
        ShowWindow(A->dwnd, SW_SHOWNORMAL);
        av_sel = me;
        UpdateWindow(A->dwnd);
        av_sel = me;
    }
    show(A->pos);
    draw();
}
