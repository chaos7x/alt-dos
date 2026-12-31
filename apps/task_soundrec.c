/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SOUNDREC - Klangrecorder der Oberflaeche (docs/MULTIMEDIA.md Stufe 2)
 *
 * Eigener Entwurf nach dem Vorbild des Klangrecorders von Windows 3.1:
 * WAV-Dateien oeffnen, abspielen, aufnehmen, schneiden (vor/nach der
 * Stelle loeschen), lauter/leiser/umkehren und speichern. Oben Stelle und
 * Laenge, darunter der ganze Klang als Huellkurve mit der Stelle als
 * Strich, ein Regler und fuenf Knoepfe.
 *
 * FX-Prozess: Aufnahme und Wiedergabe gehen direkt ueber die Audio-FAPI
 * (AUD_RECOPEN/AUD_READ, AUD_OPEN/AUD_WRITE) - beide Aufrufe warten auf
 * die Karte, deshalb macht das ein eigener Thread; die Fensterseite sieht
 * nur alle 100 ms nach. Der Klang liegt in Segmenten zu 32 KB (bis 16,
 * also 512 KB: 47 s bei 11025 Hz, 8 Bit, mono - so nimmt SOUNDREC neu
 * auf, wie Windows 3.1). Neue Aufnahmen beginnen an der Stelle und
 * ersetzen, was dahinter lag.
 *
 * In der 7.x (FAPI32) macht den Thread die Fensterbibliothek (kernel7/gui/pcm.h);
 * dort gehen 32 MB, und das Menue "Aufnahme" waehlt Format und Eingang.
 */
#include <i86.h>
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "util.h"
#ifdef FAPI32
#include "pcm.h"
#endif

#define SEGSZ   32768U
#define SEGSH   15
#ifdef FAPI32
#define MAXSEG  1024
#else
#define MAXSEG  16
#endif
#define MAXLEN  ((unsigned long)MAXSEG * SEGSZ)
#define CHUNK   2048

#define ID_NEU      1
#define ID_OEFFNEN  2
#define ID_SPEICH   3
#define ID_SPUNTER  4
#define ID_ENDE     5
#define ID_DELVOR   6
#define ID_DELNACH  7
#define ID_LAUTER   8
#define ID_LEISER   9
#define ID_UMKEHR   10
#define ID_INFO     11
#define ID_FMT      12          /* bis 14: Format neuer Aufnahmen (FAPI32) */
#define ID_SRC      15          /* und 16: Eingang */
#define ID_REGLER   20
#define ID_ANFANG   21
#define ID_ENDEPOS  22
#define ID_PLAY     23
#define ID_STOP     24
#define ID_REC      25

static const char app[] = "Klangrecorder\0";
static const char FILTER[] = "Kl\xE4nge (*.WAV)|*.WAV|Alle Dateien (*.*)|*.*";

static HWND hmain, hbar, hbtn[5];
static unsigned sg[MAXSEG];             /* Segmente des Klangs           */
static unsigned nsg;
static volatile unsigned long len, pos; /* Byte                          */
static struct fapi_audfmt fmt;          /* rate, channels, bits          */
static unsigned align;                  /* Byte je Abtastwert (alle Kanaele) */
static volatile unsigned char state;    /* 0 Halt, 1 Wiedergabe, 2 Aufnahme */
static volatile unsigned char full;     /* Aufnahme: Speicher voll       */
static unsigned char dirty;
static unsigned caps;
static char file[FAPI_PATHLEN], ofile[FAPI_PATHLEN];      /* ANSI, OEM                     */
static char fbuf[CHUNK];                /* Dateien (Hauptthread)         */
static char wbuf[CHUNK];                /* Arbeitsthread                 */
#ifndef FAPI32
#define STK 1024
static unsigned stk[STK];
#endif

/* ---- Speicher ----------------------------------------------------------- */
static unsigned char __far *at(unsigned long p)
{
    return MK_FP(sg[(unsigned)(p >> SEGSH)], (unsigned)p & (SEGSZ - 1));
}
/* Platz bis p schaffen -> 0 = kein Speicher */
static int grow(unsigned long p)
{
    while (((unsigned long)nsg << SEGSH) < p) {
        unsigned s;
        if (nsg == MAXSEG)
            return 0;
        s = DosAllocSeg(SEGSZ);
        if (FAPI_FAILED(s))
            return 0;
        sg[nsg++] = s;
    }
    return 1;
}
/* n Byte ab p nach/von d (ueber Segmentgrenzen) */
static void put(unsigned long p, const char *d, unsigned n)
{
    while (n) {
        unsigned o = (unsigned)p & (SEGSZ - 1), k = SEGSZ - o, i;
        unsigned char __far *q = at(p);
        if (k > n) k = n;
        for (i = 0; i < k; i++)
            q[i] = d[i];
        d += k; p += k; n -= k;
    }
}
static void get(unsigned long p, char *d, unsigned n)
{
    while (n) {
        unsigned o = (unsigned)p & (SEGSZ - 1), k = SEGSZ - o, i;
        unsigned char __far *q = at(p);
        if (k > n) k = n;
        for (i = 0; i < k; i++)
            d[i] = q[i];
        d += k; p += k; n -= k;
    }
}

/* ---- Rechnen ohne Laufzeit (__U4D/__U4M) --------------------------------- */
static unsigned long udiv(unsigned long v, unsigned d)
{
    unsigned long q = 0, r = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((v >> i) & 1);
        if (r >= d) {
            r -= d;
            q |= 1UL << i;
        }
    }
    return q;
}
static unsigned long umul(unsigned long a, unsigned b)
{
    unsigned long r = 0;
    while (b) {
        if (b & 1)
            r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}
static unsigned ashift(void) { return align == 4 ? 2 : align == 2 ? 1 : 0; }
/* Byte -> Hundertstelsekunden */
static unsigned long centi(unsigned long b)
{
    return fmt.rate ? udiv(umul(b >> ashift(), 100), fmt.rate) : 0;
}
static unsigned long bps(void) { return (unsigned long)fmt.rate << ashift(); }

static void set_fmt(unsigned rate, unsigned ch, unsigned bits)
{
    fmt.rate = rate;
    fmt.channels = (unsigned char)ch;
    fmt.bits = (unsigned char)bits;
    align = ch * (bits >> 3);
}

#ifdef FAPI32
/* ---- Karte: Threads der Fensterbibliothek ---------------------------------- */
static const struct { unsigned rate; unsigned char ch, bits; } kinds[3] = {
    { 11025, 1, 8 }, { 22050, 1, 16 }, { 44100, 2, 16 } };
static struct pcm out;
static struct pcmrec in;
static unsigned long first, given;      /* Wiedergabe: Beginn, naechstes  */
static unsigned kind, source;
static HMENU mrec;

static uint32_t feed(void *who, uint8_t *b, uint32_t n)
{
    (void)who;
    if (n > len - given)
        n = len - given;
    get(given, (char *)b, n);
    given += n;
    return n;
}
static int keep(void *who, const uint8_t *b, uint32_t n)
{
    (void)who;
    if (!grow(pos + n)) {
        full = 1;
        return 0;
    }
    put(pos, (const char *)b, n);
    len = pos + n;
    pos = len;
    return 1;
}
/* Stelle holen; von selbst zu Ende? */
static void look(void)
{
    if (state == 1) {
        pos = first + pcm_heard(&out);
        if (pos > len)
            pos = len;
        if (!out.busy) {
            pcm_stop(&out);
            state = 0;
        }
    } else if (state == 2 && !in.busy) {
        rec_stop(&in);
        state = 0;
    }
}
static void stop(void)
{
    if (state == 1) {
        look();
        pcm_stop(&out);
    } else if (state == 2)
        rec_stop(&in);
    state = 0;
}
static void format(struct nk_sndfmt *f)
{
    f->rate = fmt.rate;
    f->channels = fmt.channels;
    f->bits = fmt.bits;
    f->buffer = 0;
}
static void play(void)
{
    struct nk_sndfmt f;
    if (state || !len || !(caps & AUDCAP_PCM))
        return;
    if (pos >= len)
        pos = 0;
    first = given = pos;
    format(&f);
    if (pcm_open(&out, &f) || !pcm_start(&out, feed, 0)) {
        GuiMessageBox(hmain, "Der Klang l\xE4\xDFt sich nicht abspielen.", app,
                      MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    state = 1;
}
static void record(void)
{
    struct nk_sndfmt f;
    unsigned long was = len;
    if (state || !(caps & AUDCAP_REC))
        return;
    if (!len)
        set_fmt(kinds[kind].rate, kinds[kind].ch, kinds[kind].bits);
    format(&f);
    full = 0;
    if (rec_start(&in, &f, keep, 0)) {
        GuiMessageBox(hmain, "Die Aufnahme l\xE4\xDFt sich nicht starten. Vielleicht nimmt "
                      "gerade ein anderes Programm auf.", app, MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (len == was)                     /* noch nichts da: ab hier neu    */
        len = pos;
    dirty = 1;
    state = 2;
}
static void marks(void)
{
    int i;
    for (i = 0; i < 3; i++)
        GuiCheckMenuItem(mrec, ID_FMT + i, i == (int)kind ? MF_CHECKED : MF_UNCHECKED);
    for (i = 0; i < 2; i++)
        GuiCheckMenuItem(mrec, ID_SRC + i, i == (int)source ? MF_CHECKED : MF_UNCHECKED);
}
#else
/* ---- Arbeitsthread: Karte lesen bzw. fuettern ---------------------------- */
static void worker(void)
{
    unsigned n, want;
    for (;;) {
        if (state == 2) {
            want = (unsigned)(bps() >> 4);              /* ~60 ms        */
            if (want > CHUNK) want = CHUNK;
            want -= want % align;
            n = fapi_call(FAPI_AUDIO, AUD_READ, (unsigned short)wbuf, want);
            if (FAPI_FAILED(n) || !n) {
                if (state == 2)
                    DosSleep(20);
                continue;
            }
            n -= n % align;
            if (!grow(pos + n)) {                       /* voll          */
                full = 1;
                state = 0;
                fapi_call(FAPI_AUDIO, AUD_RECCLOSE, 0, 0);
                continue;
            }
            put(pos, wbuf, n);
            pos += n;
            len = pos;
        } else if (state == 1) {
            unsigned long left = len - pos;
            want = (unsigned)(bps() >> 4);
            if (want > CHUNK) want = CHUNK;
            want -= want % align;
            if (left < want)
                want = (unsigned)left;
            if (!want) {
                AudDrain();
                AudClose();
                if (state == 1)
                    state = 0;
                continue;
            }
            get(pos, wbuf, want);
            AudWrite(wbuf, want);
            if (state == 1)
                pos += want;
        } else
            DosSleep(50);
    }
}

static void stop(void)
{
    unsigned char s = state;
    state = 0;
    if (s == 1)
        AudClose();                     /* verstummt sofort              */
    else if (s == 2)
        fapi_call(FAPI_AUDIO, AUD_RECCLOSE, 0, 0);
}
static void play(void)
{
    if (state || !len || !(caps & AUDCAP_PCM))
        return;
    if (pos >= len)
        pos = 0;
    fmt.bits &= 0x3F;
    if (FAPI_FAILED(AudOpen(&fmt))) {
        GuiMessageBox(hmain, "Die Klangkarte ist belegt oder kann dieses Format nicht.",
                      app, MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    state = 1;
}
static void record(void)
{
    static struct fapi_audfmt rf;
    if (state || !(caps & AUDCAP_REC))
        return;
    if (!len)
        set_fmt(11025, 1, 8);
    rf.rate = fmt.rate;
    rf.channels = fmt.channels;
    rf.bits = (unsigned char)(fmt.bits | AUD_SMALL);
    if (FAPI_FAILED(fapi_call(FAPI_AUDIO, AUD_RECOPEN, (unsigned short)&rf, 0))) {
        GuiMessageBox(hmain, "Die Aufnahme l\xE4\xDFt sich nicht starten (Karte belegt "
                      "oder Format nicht m\xF6glich).", app, MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    len = pos;                          /* ab hier neu                    */
    full = 0;
    dirty = 1;
    state = 2;
}
#endif

/* ---- Anzeige ------------------------------------------------------------- */
static void fmt_time(char *d, unsigned long c)  /* "12,34 s"           */
{
    char t[12];
    int n = 0, k = 0;
    unsigned long s = udiv(c, 100);
    unsigned h = (unsigned)(c - umul(s, 100));
    do {
        t[n++] = (char)('0' + (unsigned)(s - umul(udiv(s, 10), 10)));
        s = udiv(s, 10);
    } while (s);
    while (n)
        d[k++] = t[--n];
    d[k++] = ',';
    d[k++] = (char)('0' + h / 10);
    d[k++] = (char)('0' + h % 10);
    d[k++] = ' ';
    d[k++] = 's';
    d[k] = 0;
}
static char *cat(char *d, const char *s)
{
    while (*s) *d++ = *s++;
    *d = 0;
    return d;
}
static char *catn(char *d, unsigned v)
{
    char t[6];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}

/* Wert eines Abtastwerts (erster Kanal) als -128..127 */
static int sample(unsigned long p)
{
    if (fmt.bits == 16)
        return (signed char)at(p + 1)[0];
    return (int)at(p)[0] - 128;
}

#define WX 8
#define WY 28
#define WW 400
#define WH 80
static HBITMAP wbm;
static unsigned char wneed = 1;          /* Huellkurve neu zeichnen */

/* Huellkurve des ganzen Klangs in das Bild (r) */
static void wave(HDC md, RECT *r, unsigned long l)
{
    HPEN pen, op;
    short x, mid = WH / 2;
    unsigned long p, step;
    GuiFillRect(md, r, GuiGetStockObject(BLACK_BRUSH));
    pen = GuiCreatePen(PS_SOLID, 1, RGB(0, 192, 192));
    op = GuiSelectObject(md, pen);
    if (l >= align && align) {
        step = udiv(l, WW);                     /* Byte je Spalte       */
        step &= ~(unsigned long)(align - 1);
        if (!step)
            step = align;
        for (x = 0; x < WW; x++) {
            int lo = 0, hi = 0, k, v;
            unsigned long d = step >> 3;        /* bis 8 Proben je Spalte */
            p = umul(step, x);
            if (p >= l)
                break;
            d &= ~(unsigned long)(align - 1);
            if (!d)
                d = align;
            for (k = 0; k < 8 && p < l; k++, p += d) {
                v = sample(p);
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            if (lo == hi)                       /* Stille: nur die Linie */
                continue;
            lo = lo * (WH / 2 - 2) / 128;
            hi = hi * (WH / 2 - 2) / 128;
            GuiMoveTo(md, r->left + x, r->top + mid - hi);
            GuiLineTo(md, r->left + x, r->top + mid - lo + 1);
        }
    }
    GuiSelectObject(md, op);
    GuiDeleteObject(pen);
    pen = GuiCreatePen(PS_SOLID, 1, RGB(0, 96, 0));     /* Nulllinie      */
    op = GuiSelectObject(md, pen);
    GuiMoveTo(md, r->left, r->top + mid);
    GuiLineTo(md, r->left + WW, r->top + mid);
    GuiSelectObject(md, op);
    GuiDeleteObject(pen);
}

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps), md;
    HBITMAP ob = 0;
    RECT r;
    char t[64], *e;
    short x;
    unsigned long l = len, cp = pos;
    HPEN pen, op;

    GuiGetClientRect(h, &r);
    r.bottom = WY - 2;
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    GuiSetBkMode(dc, TRANSPARENT);
    e = cat(t, "Stelle: ");
    fmt_time(e, centi(cp));
    GuiTextOut(dc, WX, 8, t, -1);
    e = cat(t, "L\xE4nge: \0");
    fmt_time(e, centi(l));
    GuiTextOut(dc, WX + WW / 2 - 20, 8, t, -1);
    GuiGetClientRect(h, &r);                    /* Format unten          */
    r.top = WY + WH + 60;
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    e = cat(t, "Format: ");
    e = catn(e, fmt.rate);
    e = cat(e, " Hz, ");
    e = catn(e, fmt.bits & 0x3F);
    e = cat(e, fmt.channels == 2 ? " Bit, stereo" : " Bit, mono");
    GuiTextOut(dc, WX, WY + WH + 62, t, -1);

    md = GuiCreateCompatibleDC(dc);
    if (!wbm) {
        wbm = GuiCreateCompatibleBitmap(dc, WW, WH);
        wneed = 1;
    }
    if (wbm)
        ob = GuiSelectObject(md, wbm);
    else {
        GuiDeleteDC(md);
        md = dc;
        wneed = 1;
    }
    if (wneed) {                                /* Huellkurve neu       */
        wneed = 0;
        r.left = 0; r.top = 0; r.right = WW; r.bottom = WH;
        if (md == dc) {
            r.left = WX; r.top = WY; r.right = WX + WW; r.bottom = WY + WH;
        }
        wave(md, &r, l);
    }
    if (md != dc) {
        GuiBitBlt(dc, WX, WY, WW, WH, md, 0, 0, SRCCOPY);
        GuiSelectObject(md, ob);
        GuiDeleteDC(md);
    }
    if (l) {                                    /* Stelle               */
        x = (short)udiv(umul(udiv(cp, 64), WW - 1), (unsigned)(udiv(l, 64) ? udiv(l, 64) : 1));
        pen = GuiCreatePen(PS_SOLID, 1, state == 2 ? RGB(255, 0, 0) : RGB(255, 255, 0));
        op = GuiSelectObject(dc, pen);
        GuiMoveTo(dc, WX + x, WY);
        GuiLineTo(dc, WX + x, WY + WH);
        GuiSelectObject(dc, op);
        GuiDeleteObject(pen);
    }
    GuiEndPaint(h, &ps);
}

static void enable(void)
{
    GuiEnableWindow(hbtn[2], state == 0 && len && (caps & AUDCAP_PCM));
    GuiEnableWindow(hbtn[3], state != 0);
    GuiEnableWindow(hbtn[4], state == 0 && (caps & AUDCAP_REC));
}
static void show(void)
{
    static RECT r = { 0, 0, WX + WW + 8, WY + WH };
    unsigned v = len ? (unsigned)udiv(umul(udiv(pos, 64), 1000),
                                      (unsigned)(udiv(len, 64) ? udiv(len, 64) : 1)) : 0;
    GuiSetScrollPos(hbar, SB_CTL, v > 1000 ? 1000 : v, 1);
    GuiInvalidateRect(hmain, &r, 0);
    enable();
}
static void title(void)
{
    static char t[FAPI_PATHLEN + 40];
    char *e = cat(t, app);
    const char *s = file, *b = file;
    e = cat(e, " - ");
    for (; *s; s++)
        if (*s == '\\' || *s == ':')
            b = s + 1;
    cat(e, file[0] ? b : "(Unbenannt)");
    GuiSetWindowText(hmain, t);
}

/* ---- Dateien ------------------------------------------------------------- */
static unsigned long rd32(const char *p) { return *(const unsigned long *)p; }

static int load(const char *ansi)
{
    unsigned h, n, k;
    unsigned long p = 12, sz, end, ds = 0, dl = 0;
    unsigned rate = 0, ch = 0, bits = 0, al = 1;    /* gilt erst mit dem Klang */
    int have = 0;
    scopy(ofile, ansi, sizeof(ofile));
    GuiAnsiToOem(ofile, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h))
        goto bad;
    if (DosRead(h, fbuf, 12) != 12 || rd32(fbuf) != 0x46464952UL || rd32(fbuf + 8) != 0x45564157UL)
        goto bad_c;
    end = rd32(fbuf + 4) + 8;
    while (p + 8 <= end) {
        DosSeek(h, &p);
        if (DosRead(h, fbuf, 8) != 8)
            break;
        sz = rd32(fbuf + 4);
        if (rd32(fbuf) == 0x20746D66UL) {               /* fmt           */
            if (DosRead(h, fbuf + 8, 16) != 16 || *(unsigned short *)(fbuf + 8) != 1)
                goto bad_c;
            if (*(unsigned short *)(fbuf + 10) < 1 || *(unsigned short *)(fbuf + 10) > 2 ||
                (*(unsigned short *)(fbuf + 22) != 8 && *(unsigned short *)(fbuf + 22) != 16))
                goto bad_c;
            rate = (unsigned)rd32(fbuf + 12);
            ch = *(unsigned short *)(fbuf + 10);
            bits = *(unsigned short *)(fbuf + 22);
            al = ch * (bits >> 3);
            have = 1;
        } else if (rd32(fbuf) == 0x61746164UL) {        /* data          */
            ds = p + 8;
            dl = sz;
            break;
        }
        p += 8 + sz + (sz & 1);
    }
    if (!have || !ds)
        goto bad_c;
    if (dl > MAXLEN) {
        DosClose(h);
#ifdef FAPI32
        GuiMessageBox(hmain, "Der Klang ist zu lang (h\xF6" "chstens 32 MB).", app,
                      MB_OK | MB_ICONEXCLAMATION);
#else
        GuiMessageBox(hmain, "Der Klang ist zu lang (h\xF6" "chstens 512 KB).", app,
                      MB_OK | MB_ICONEXCLAMATION);
#endif
        return 0;
    }
    dl &= ~(unsigned long)(al - 1);
    if (!grow(dl)) {
        DosClose(h);
        GuiMessageBox(hmain, "Nicht gen\xFCgend Arbeitsspeicher.", app, MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    set_fmt(rate, ch, bits);
    n = 0;
    DosSeek(h, &ds);
    for (p = 0; p < dl; p += n) {
        k = dl - p > CHUNK ? CHUNK : (unsigned)(dl - p);
        n = DosRead(h, fbuf, k);
        if (FAPI_FAILED(n) || !n)
            break;
        put(p, fbuf, n);
    }
    DosClose(h);
    len = FAPI_FAILED(n) ? 0 : p & ~(unsigned long)(align - 1);
    pos = 0;
    wneed = 1;
    dirty = 0;
    scopy(file, FAPI_FAILED(n) ? "" : ansi, sizeof(file));
    title();
    if (FAPI_FAILED(n)) {               /* sonst ginge der Rest beim Speichern verloren */
        GuiMessageBox(hmain, "Fehler beim Lesen der Datei.", app, MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    return 1;
bad_c:
    DosClose(h);
bad:
    GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen oder ist keine "
                  "WAV-Datei (PCM, 8 oder 16 Bit).", app, MB_OK | MB_ICONEXCLAMATION);
    return 0;
}

static int save_to(const char *ansi)
{
    unsigned h, k;
    unsigned long p, l = len;
    char *b = fbuf;
    scopy(ofile, ansi, sizeof(ofile));
    GuiAnsiToOem(ofile, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        GuiMessageBox(hmain, "Die Datei l\xE4\xDFt sich nicht anlegen.", app,
                      MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    *(unsigned long *)b = 0x46464952UL;
    *(unsigned long *)(b + 4) = 36 + l;
    *(unsigned long *)(b + 8) = 0x45564157UL;
    *(unsigned long *)(b + 12) = 0x20746D66UL;
    *(unsigned long *)(b + 16) = 16;
    *(unsigned short *)(b + 20) = 1;
    *(unsigned short *)(b + 22) = fmt.channels;
    *(unsigned long *)(b + 24) = fmt.rate;
    *(unsigned long *)(b + 28) = bps();
    *(unsigned short *)(b + 32) = align;
    *(unsigned short *)(b + 34) = fmt.bits & 0x3F;
    *(unsigned long *)(b + 36) = 0x61746164UL;
    *(unsigned long *)(b + 40) = l;
    if (DosWrite(h, b, 44) != 44)
        goto bad;
    for (p = 0; p < l; p += k) {
        k = l - p > CHUNK ? CHUNK : (unsigned)(l - p);
        get(p, fbuf, k);
        if (DosWrite(h, fbuf, k) != k)
            goto bad;
    }
    if (FAPI_FAILED(DosClose(h)))
        goto bad_w;
    scopy(file, ansi, sizeof(file));
    dirty = 0;
    title();
    return 1;
bad:
    DosClose(h);
bad_w:
    GuiMessageBox(hmain, "Fehler beim Schreiben (Datentr\xE4ger voll?).", app,
                  MB_OK | MB_ICONEXCLAMATION);
    return 0;
}
static int save_as(void)
{
    static char line[FAPI_PATHLEN];
    scopy(line, file, sizeof(line));
    if (!GuiFileDialog(hmain, 1, "Speichern unter", FILTER, line, sizeof(file)) || !line[0])
        return 0;
    return save_to(line);
}
static int save(void)
{
    return file[0] ? save_to(file) : save_as();
}
/* Aenderungen sichern? -> 0 = abbrechen */
static int ask_save(void)
{
    short r;
    if (!dirty || !len)
        return 1;
    r = GuiMessageBox(hmain, "Der Klang wurde ge\xE4ndert. Speichern?", app,
                      MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL)
        return 0;
    return r == IDNO || save();
}

/* ---- Bearbeiten und Effekte ---------------------------------------------- */
static void del_before(void)
{
    unsigned long p, n = pos;
    unsigned k;
    if (!n)
        return;
    for (p = n; p < len; p += k) {
        k = len - p > CHUNK ? CHUNK : (unsigned)(len - p);
        get(p, fbuf, k);
        put(p - n, fbuf, k);
    }
    len -= n;
    pos = 0;
    dirty = 1;
    wneed = 1;
}
static void effect(int what)            /* 0 lauter, 1 leiser, 2 umkehren */
{
    unsigned long p;
    if (what == 2) {
        unsigned long a = 0, b = len;
        char t[4];
        while (b >= a + 2 * align) {
            b -= align;
            get(a, t, align);
            get(b, fbuf, align);
            put(a, fbuf, align);
            put(b, t, align);
            a += align;
        }
    } else if (fmt.bits == 16) {
        for (p = 0; p + 1 < len; p += 2) {
            short __far *s = (short __far *)at(p);
            long v = *s;
            v = what ? v - (v >> 2) : v + (v >> 2);
            if (v > 32767) v = 32767;
            if (v < -32768L) v = -32768L;
            *s = (short)v;
        }
    } else {
        for (p = 0; p < len; p++) {
            unsigned char __far *s = at(p);
            int v = (int)*s - 128;
            v = what ? v - v / 4 : v + v / 4;
            if (v > 127) v = 127;
            if (v < -128) v = -128;
            *s = (unsigned char)(v + 128);
        }
    }
    dirty = 1;
    wneed = 1;
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const char *lab[5] = { "|<<", ">>|", "Wiedergabe", "Stopp", "Aufnahme" };
    short i;
    switch (m) {
    case WM_CREATE:
        hbar = GuiCreateWindow(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | SBS_HORZ,
                               WX, WY + WH + 6, WW, 16, h, ID_REGLER, 0);
        GuiSetScrollRange(hbar, SB_CTL, 0, 1000, 0);
        for (i = 0; i < 5; i++)
            hbtn[i] = GuiCreateWindow(0, "BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      i < 2 ? WX + i * 52 : WX + 104 + (i - 2) * 98,
                                      WY + WH + 28, i < 2 ? 46 : 92, 26, h, ID_ANFANG + i, 0);
        GuiSetTimer(h, 1, 100);
        enable();
        return 0;
    case WM_TIMER: {
        static unsigned char last = 0xFF, n;
#ifdef FAPI32
        unsigned char was = state;
        look();
        if (was == 2 && !state && in.bad)
            GuiMessageBox(h, "Vom Eingang der Soundkarte kommt nichts.", app,
                          MB_OK | MB_ICONEXCLAMATION);
#endif
        if ((state == 2 && ++n % 5 == 0) || (last == 2 && state != 2))
            wneed = 1;                  /* Aufnahme: alle 0,5 s neu      */
        if (state || last) {
            show();
            if (full) {
                full = 0;
#ifdef FAPI32
                GuiMessageBox(h, "Der Speicher f\xFCr die Aufnahme ist voll.",
                              app, MB_OK | MB_ICONINFORMATION);
#else
                GuiMessageBox(h, "Der Speicher f\xFCr die Aufnahme ist voll (512 KB).",
                              app, MB_OK | MB_ICONINFORMATION);
#endif
            }
        }
        last = state;
        return 0;
    }
    case WM_HSCROLL:
        if (state == 0 && len) {
            short v = GuiGetScrollPos(hbar, SB_CTL);
            switch (wp) {
            case SB_LINEUP: v -= 10; break;
            case SB_LINEDOWN: v += 10; break;
            case SB_PAGEUP: v -= 100; break;
            case SB_PAGEDOWN: v += 100; break;
            case SB_THUMBPOSITION: case SB_THUMBTRACK: v = (short)LOWORD(lp); break;
            case SB_LEFT: v = 0; break;
            case SB_RIGHT: v = 1000; break;
            default: return 0;
            }
            if (v < 0) v = 0;
            if (v > 1000) v = 1000;
            pos = umul(udiv(len >> ashift(), 1000), v) << ashift();
            if (v == 1000)
                pos = len;
            show();
        }
        return 0;
    case WM_KEYDOWN:                            /* Tasten wie die Knoepfe */
        if (wp == VK_HOME) wp = ID_ANFANG;
        else if (wp == VK_END) wp = ID_ENDEPOS;
        else if (wp == ' ') wp = state ? ID_STOP : ID_PLAY;
        else if (wp == 'W') wp = ID_PLAY;
        else if (wp == 'S') wp = ID_STOP;
        else if (wp == 'A') wp = ID_REC;
        else if ((wp == VK_LEFT || wp == VK_LEFT + 2) && !state && len) {
            unsigned long d = bps() >> 1;       /* eine halbe Sekunde    */
            if (wp == VK_LEFT)
                pos = pos > d ? pos - d : 0;
            else
                pos = len - pos > d ? pos + d : len;
            show();
            return 0;
        } else
            return 0;
        /* weiter wie ein Knopf */
    case WM_COMMAND:
        if (wp >= ID_ANFANG && wp <= ID_REC)
            GuiSetFocus(h);                     /* Tasten wieder zum Fenster */
        switch (wp) {
        case ID_ANFANG: stop(); pos = 0; show(); break;
        case ID_ENDEPOS: stop(); pos = len; show(); break;
        case ID_PLAY: play(); show(); break;
        case ID_STOP: stop(); show(); break;
        case ID_REC: record(); show(); break;
        case ID_NEU:
            stop();
            if (ask_save()) {
                len = pos = 0;
#ifdef FAPI32
                set_fmt(kinds[kind].rate, kinds[kind].ch, kinds[kind].bits);
#else
                set_fmt(11025, 1, 8);
#endif
                file[0] = 0;
                dirty = 0;
                wneed = 1;
                title();
                show();
            }
            break;
        case ID_OEFFNEN: {
            static char line[FAPI_PATHLEN];
            stop();
            if (ask_save()) {
                line[0] = 0;
                if (GuiFileDialog(h, 0, "\xD6" "ffnen", FILTER, line, sizeof(file)) && line[0])
                    load(line);
                show();
            }
            break;
        }
        case ID_SPEICH: stop(); save(); break;
        case ID_SPUNTER: stop(); save_as(); break;
        case ID_ENDE: GuiSendMessage(h, WM_CLOSE, 0, 0); break;
        case ID_DELVOR: stop(); del_before(); show(); break;
        case ID_DELNACH: stop(); if (pos < len) { len = pos; dirty = 1; wneed = 1; } show(); break;
        case ID_LAUTER: stop(); effect(0); show(); break;
        case ID_LEISER: stop(); effect(1); show(); break;
        case ID_UMKEHR: stop(); effect(2); show(); break;
#ifdef FAPI32
        case ID_FMT: case ID_FMT + 1: case ID_FMT + 2:
            kind = wp - ID_FMT;
            if (!len)
                set_fmt(kinds[kind].rate, kinds[kind].ch, kinds[kind].bits);
            else if (kinds[kind].rate != fmt.rate || kinds[kind].ch != fmt.channels ||
                     kinds[kind].bits != fmt.bits)
                GuiMessageBox(h, "Das Format gilt f\xFCr den n\xE4" "chsten neuen Klang "
                              "(Datei, Neu).", app, MB_OK | MB_ICONINFORMATION);
            marks();
            GuiInvalidateRect(h, 0, 1);
            break;
        case ID_SRC: case ID_SRC + 1:
            if (FAPI_FAILED(AudMixer(AUDMIX_SOURCE, wp - ID_SRC)))
                GuiMessageBox(h, "Diesen Eingang hat die Soundkarte nicht.", app,
                              MB_OK | MB_ICONINFORMATION);
            else
                source = wp - ID_SRC;
            marks();
            break;
#endif
        case ID_INFO:
#ifdef FAPI32
            GuiMessageBox(h, "Klangrecorder der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Nimmt vom Mikrofon oder Line-Eingang auf und \xF6" "ffnet\n"
                          "WAV-Dateien mit 8 oder 16 Bit bis 32 MB.\n"
                          "Eine Aufnahme beginnt an der Stelle und ersetzt\n"
                          "den Rest dahinter.\n\n"
                          "Tasten: Leertaste Wiedergabe/Stopp, A Aufnahme,\n"
                          "W Wiedergabe, S Stopp, Pos1/Ende, Pfeile \xB1 0,5 s.",
                          app, MB_OK | MB_ICONINFORMATION);
#else
            GuiMessageBox(h, "Klangrecorder der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Nimmt mit 11025 Hz, 8 Bit, mono auf (wie Windows 3.1),\n"
                          "\xF6" "ffnet WAV-Dateien mit 8 oder 16 Bit bis 512 KB.\n"
                          "Eine Aufnahme beginnt an der Stelle und ersetzt\n"
                          "den Rest dahinter.\n\n"
                          "Tasten: Leertaste Wiedergabe/Stopp, A Aufnahme,\n"
                          "W Wiedergabe, S Stopp, Pos1/Ende, Pfeile \xB1 0,5 s.",
                          app, MB_OK | MB_ICONINFORMATION);
#endif
            break;
        }
        return 0;
    case WM_CLOSE:
        stop();
        if (ask_save())
            GuiDestroyWindow(h);
        return 0;
    case WM_QUERYENDSESSION:                    /* System herunterfahren  */
        stop();
        return ask_save();
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        stop();
        if (wbm)
            GuiDeleteObject(wbm);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    static char args[FAPI_ARGLEN];
#ifndef FAPI32
    static struct fapi_thread t;
#endif
    HMENU mb, m1, m2, m3, m4;
    char *a;
    if (!GuiInit("SOUNDREC")) {
        puts("SOUNDREC l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    caps = AudCaps();
    if (FAPI_FAILED(caps))
        caps = 0;
    set_fmt(11025, 1, 8);
#ifdef FAPI32
    source = AudMixer(AUDMIX_SOURCE, 0xFFFF);
#else
    t.ip = (unsigned)worker;
    t.cs = 0;
    t.sp = (unsigned)&stk[STK];
    t.ss = 0;
    t.ds = 0;
    a = (char *)DosCreateThread(&t);
    if (FAPI_FAILED((unsigned)a))
        caps = 0;
    else {
        static struct fapi_prty pr;     /* zeitkritisch wie der Tonthread */
        pr.scope = PRTYS_THREAD;
        pr.cls = PRTYC_TIMECRITICAL;
        pr.delta = 0;
        pr.id = (unsigned)a;
        fapi_call(FAPI_PRTY, PRTY_SET, (unsigned short)&pr, 0);
    }
#endif
    GuiRegisterClass("SoundRec", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_NEU, "&Neu");
    GuiAppendMenu(m1, MF_STRING, ID_OEFFNEN, "\xD6&" "ffnen...");
    GuiAppendMenu(m1, MF_STRING, ID_SPEICH, "&Speichern");
    GuiAppendMenu(m1, MF_STRING, ID_SPUNTER, "Speichern &unter...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING, ID_DELVOR, "&Vor der Stelle l\xF6schen");
    GuiAppendMenu(m2, MF_STRING, ID_DELNACH, "&Nach der Stelle l\xF6schen");
    m3 = GuiCreatePopupMenu();
    GuiAppendMenu(m3, MF_STRING, ID_LAUTER, "&Lauter (+25 %)");
    GuiAppendMenu(m3, MF_STRING, ID_LEISER, "Lei&ser (-25 %)");
    GuiAppendMenu(m3, MF_STRING, ID_UMKEHR, "&Umkehren");
    m4 = GuiCreatePopupMenu();
    GuiHelpMenu(m4, HLP_SOUNDREC, 1);
    GuiAppendMenu(m4, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m4, MF_STRING, ID_INFO, "I&nfo...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Datei");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Effekte");
#ifdef FAPI32
    mrec = GuiCreatePopupMenu();
    GuiAppendMenu(mrec, MF_STRING, ID_FMT, "&Sprache (11025 Hz, 8 Bit, mono)");
    GuiAppendMenu(mrec, MF_STRING, ID_FMT + 1, "&Gut (22050 Hz, 16 Bit, mono)");
    GuiAppendMenu(mrec, MF_STRING, ID_FMT + 2, "&Wie CD (44100 Hz, 16 Bit, stereo)");
    if (caps & AUDCAP_REC) {
        GuiAppendMenu(mrec, MF_SEPARATOR, 0, 0);
        GuiAppendMenu(mrec, MF_STRING, ID_SRC, "&Mikrofon");
        GuiAppendMenu(mrec, MF_STRING, ID_SRC + 1, "&Line-Eingang");
    }
    marks();
    GuiAppendMenu(mb, MF_POPUP, mrec, "&Aufnahme");
#endif
    GuiAppendMenu(mb, MF_POPUP, m4, "&Hilfe");
    hmain = GuiCreateWindow(0, "SoundRec", app, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 60, 60, WX + WW + 16, 240, 0, mb, 0);
    title();
    DosGetArgs(args);
    for (a = args; *a == ' '; a++)
        ;
    if (*a == '"')                      /* "C:\Lange Datei.TXT"          */
        word(a, a, FAPI_ARGLEN);
    if (*a) {
        static char line[FAPI_PATHLEN];
        GuiOemToAnsi(a, line);
        load(line);
    }
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    if (!(caps & AUDCAP_PCM))
#ifdef FAPI32
        GuiMessageBox(hmain, "Keine Soundkarte gefunden.", app, MB_OK | MB_ICONINFORMATION);
#else
        GuiMessageBox(hmain, "Keine Klangkarte gefunden (SETUP /HW sucht den Treiber).",
                      app, MB_OK | MB_ICONINFORMATION);
#endif
    GuiRun();
    GuiTerm();
    DosExit(0);
}
