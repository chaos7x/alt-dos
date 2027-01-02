/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fensterbibliothek: GuiMciSend, GuiMciError
 *
 * Die Textbefehle von mciSendString fuer WAV, MIDI, Audio-CDs und AVI; nur in
 * Programmen, die sie rufen. Je Art ist eine Datei offen (in der 6.x mehrere). Zeiten in
 * Millisekunden, bei Videos auch in Bildern. Aufgenommen wird in eine Zwischendatei, die
 * "save" kopiert. "notify" und die Befehle fuer fremde Fenster fehlen. */
#include "media.h"

enum { WAVE, SEQ, CDA, AVI, NDEV };
struct dev {
    uint8_t used, own, frames;          /* own: von "play Datei" geoeffnet */
    uint8_t mode;                       /* 0 steht, 1 spielt, 2 Pause, 3 nimmt auf */
    uint32_t pos, to;                   /* ms: Stelle (mode != 1), Ziel */
    char alias[32], elem[FAPI_PATHLEN];
};
static struct dev dev[NDEV];
static const char *const types[NDEV] = { "waveaudio", "sequencer", "cdaudio", "avivideo" };

/* --- WAV ------------------------------------------------------------------------ */

static struct { struct wav f, now; struct pcm s; uint32_t base; } w = { .f.file = -1, .s.out = -1 };

static uint32_t w_bps(void) { return w.f.f.rate * w.f.f.channels * (w.f.f.bits / 8U); }
static uint32_t w_ms(uint32_t b) { uint32_t r = w_bps(); return b / r * 1000 + b % r * 1000 / r; }
static uint32_t w_at(uint32_t ms)       /* Stelle in den Werten */
{
    uint32_t r = w_bps(), b = ms / 1000 * r + ms % 1000 * r / 1000;
    b -= b % (w.f.f.channels * (w.f.f.bits / 8U));
    return ms >= w_ms(w.f.len) || b > w.f.len ? w.f.len : b;
}
static unsigned w_play(uint32_t from, uint32_t to)
{
    int k;
    pcm_stop(&w.s);
    if (w.f.dec && (from || w.f.at) && !dec_seek(&w.f, from))
        return MCIERR_INVALID_FILE;
    w.now = w.f;
    w.now.at = w.base = w_at(from);
    w.now.len = w_at(to);
    w.f.at = 1;                         /* die Leitung ist angebrochen */
    if (w.f.dec && w.now.len == w.f.len && w.now.at < w.now.len)
        w.now.len = ~0U;                /* die Laenge ist nur geschaetzt */
    if (w.now.at > w.now.len)
        w.now.at = w.now.len;
    k = pcm_open(&w.s, &w.f.f);
    if (!k)
        return pcm_start(&w.s, wav_fill, &w.now) ? 0 : MCIERR_OUT_OF_MEMORY;
    return k == NK_E_NOTFOUND ? MCIERR_DEVICE_NOT_INSTALLED
           : k == NK_E_NOMEM ? MCIERR_OUT_OF_MEMORY : MCIERR_WAVE_OUTPUTSUNSUITABLE;
}
static unsigned w_open(const char *path)
{
    unsigned h = DosOpen(path);
    if (FAPI_FAILED(h))
        return MCIERR_FILE_NOT_FOUND;
    w.f.file = (int32_t)h;
    w.f.loop = 0;
    return wav_open(&w.f, path) ? 0 : MCIERR_INVALID_FILE;
}

/* --- Aufnahme --------------------------------------------------------------------- */

static struct {
    struct pcmrec r;
    struct nk_sndfmt f;                 /* fuer die naechste */
    uint32_t max;                       /* Byte */
    uint8_t made;                       /* w.f ist die Zwischendatei */
    char name[FAPI_PATHLEN];
} rc;

static int r_put(int32_t h, uint32_t at, const void *p, uint32_t n)
{
    return nk5(NK_WRITE, NK_U(h), NK_U(p), n, at, 0) == (int32_t)n;
}
static int r_head(int32_t h)            /* zu w.f */
{
    const struct nk_sndfmt *f = &w.f.f;
    uint32_t b[11] = { 0x46464952, w.f.len + 36, 0x45564157, 0x20746D66, 16,
                       1 | (uint32_t)f->channels << 16, f->rate, w_bps(),
                       f->channels * (f->bits / 8U) | (uint32_t)f->bits << 16, 0x61746164, w.f.len };
    return r_put(h, 0, b, sizeof b);
}
static void r_drop(void)
{
    if (w.f.file >= 0)
        nk1(NK_CLOSE, w.f.file);
    w.f.file = -1;
    if (rc.made)
        DosDelete(rc.name);
    rc.made = 0;
}
static unsigned r_new(void)
{
    char dir[FAPI_PATHLEN];
    unsigned h, i, k, t;
    r_drop();
    if (FAPI_FAILED(DosGetEnv("TEMP", dir, sizeof dir - 14)) || !*dir)
        s_cpy(dir, "C:\\", sizeof dir);
    i = (unsigned)s_len(dir);
    if (dir[i - 1] != '\\')
        s_cpy(dir + i++, "\\", 2);
    s_cpy(dir + i, "~WR000.TMP", 14);
    for (k = 0; k < 1000; k++) {        /* der erste freie Name */
        for (h = 5, t = k; h > 2; h--, t /= 10)
            dir[i + h] = (char)('0' + t % 10);
        h = DosOpen(dir);
        if (FAPI_FAILED(h))
            break;
        DosClose(h);
    }
    h = DosCreate(dir);
    if (FAPI_FAILED(h))
        return MCIERR_FILE_NOT_SAVED;
    s_cpy(rc.name, dir, sizeof rc.name);
    rc.made = 1;
    if (!rc.f.rate)
        rc.f = (struct nk_sndfmt){ 11025, 1, 8, 0 };
    w.f = (struct wav){ .file = (int32_t)h, .from = 44, .f = rc.f };
    return r_head(w.f.file) ? 0 : MCIERR_FILE_NOT_SAVED;
}
static int r_sink(void *who, const uint8_t *b, uint32_t n)
{
    (void)who;
    n = n < rc.max - w.f.len ? n : rc.max - w.f.len;
    if (!r_put(w.f.file, 44 + w.f.len, b, n))
        return 0;                       /* voll: was da ist, bleibt */
    w.f.len += n;
    return w.f.len < rc.max;
}
static unsigned r_start(uint32_t to)    /* haengt an */
{
    unsigned r = rc.made ? 0 : r_new();
    int k;
    if (r)
        return r;
    if (!w.f.len)
        w.f.f = rc.f;
    rc.max = to / 1000 >= 0x7FFFFFFF / w_bps() ? 0x7FFFFF00 : to / 1000 * w_bps() + w_bps() / 100 * (to % 1000 / 10);
    rc.max -= rc.max % (w.f.f.channels * (w.f.f.bits / 8U));
    if (rc.max <= w.f.len)
        return MCIERR_OUTOFRANGE;
    k = rec_start(&rc.r, &w.f.f, r_sink, 0);
    return !k ? 0 : k == NK_E_NOTFOUND ? MCIERR_DEVICE_NOT_INSTALLED
           : k == NK_E_BUSY ? MCIERR_WAVE_INPUTSINUSE
           : k == NK_E_NOMEM ? MCIERR_OUT_OF_MEMORY : MCIERR_WAVE_INPUTSUNSUITABLE;
}
static void r_end(void)
{
    rec_stop(&rc.r);
    r_head(w.f.file);
}
static unsigned r_save(const char *to)
{
    uint8_t *b;
    uint32_t at = 0, n;
    unsigned h;
    int ok = 1;
    if (!rc.made)                       /* eine Datei hat ihren Platz schon */
        return MCIERR_UNSUPPORTED_FUNCTION;
    b = GuiAlloc(16384);
    if (!b)
        return MCIERR_OUT_OF_MEMORY;
    h = DosCreate(to);
    if (FAPI_FAILED(h))
        ok = 0;
    else {
        for (; ok && at < w.f.len + 44; at += n) {
            n = w.f.len + 44 - at < 16384 ? w.f.len + 44 - at : 16384;
            ok = file_at(w.f.file, at, b, n) && r_put((int32_t)h, at, b, n);
        }
        if (FAPI_FAILED(DosClose(h)))
            ok = 0;
        if (!ok)
            DosDelete(to);
    }
    GuiFree(b);
    return ok ? 0 : MCIERR_FILE_NOT_SAVED;
}

/* --- Audio-CD: Stellen in Rahmen zu 1/75 s ---------------------------------------- */

static struct { int drive, ok; struct nk_cdtoc t; } cd;
#define F2MS(f) ((f) / 3 * 40 + (f) % 3 * 40 / 3)

static uint32_t ms2fr(uint32_t ms) { return ms / 40 * 3 + (ms % 40 * 3 + 39) / 40; }
static int c_toc(void) { return cd.ok = nk3(NK_CD, cd.drive, NKCD_TOC, &cd.t) == 0; }
static uint32_t c_end(int i)            /* i: Spur ab 0 */
{
    return i < cd.t.last - cd.t.first ? cd.t.start[i + 1] : cd.t.end;
}
static int c_track(uint32_t f)
{
    int i = cd.t.last - cd.t.first;
    while (i > 0 && cd.t.start[i] > f)
        i--;
    return i;
}
/* Andere Programme koennen sie auch steuern: immer das Laufwerk fragen */
static void c_state(void)
{
    struct dev *d = &dev[CDA];
    struct nk_cdstate s;
    if (nk3(NK_CD, cd.drive, NKCD_STATE, &s)) {
        cd.ok = d->mode = 0;
        return;
    }
    if (s.state == NKCD_PLAYING || s.state == NKCD_PAUSED)
        d->pos = F2MS(s.pos);
    else if (s.state == NKCD_DONE && d->mode)
        d->pos = d->to;
    d->mode = s.state == NKCD_PLAYING ? 1 : s.state == NKCD_PAUSED ? 2 : 0;
}
static unsigned c_play(uint32_t from, uint32_t to)
{
    uint32_t f = ms2fr(from), e = to >= F2MS(cd.t.end) ? cd.t.end : ms2fr(to);
    int i;
    if (!cd.ok && !c_toc())
        return MCIERR_DEVICE_NOT_READY;
    for (i = c_track(f); cd.t.data[i]; f = cd.t.start[i])       /* Daten ueberspringen */
        if (++i > cd.t.last - cd.t.first)
            return MCIERR_UNSUPPORTED_FUNCTION;
    if (f >= e)
        return MCIERR_OUTOFRANGE;
    return nk4(NK_CD, cd.drive, NKCD_PLAY, f, e) ? MCIERR_HARDWARE : 0;
}
/* el: "X:" oder leer = das erste Laufwerk, am liebsten eins mit CD */
static unsigned c_open(const char *el)
{
    int c = el[0] && el[1] == ':' ? upc(el[0]) : 0, k;
    int32_t r;
    cd.drive = 0;
    for (k = c ? c : 'A'; k <= (c ? c : 'Z'); k++) {
        r = nk3(NK_CD, k, NKCD_TOC, &cd.t);
        if (!r || (!cd.drive && r == NK_E_NOMEDIA))
            cd.drive = k;
        if (!r)
            break;
    }
    return !cd.drive ? MCIERR_DEVICE_NOT_INSTALLED : c_toc() ? 0 : MCIERR_DEVICE_NOT_READY;
}

/* --- alle ------------------------------------------------------------------------- */

static uint32_t length(int t)
{
    return t == WAVE ? w_ms(w.f.len) : t == SEQ ? sq_length()
           : t == CDA ? cd.ok ? F2MS(cd.t.end) : 0 : av_length();
}
static uint32_t live(int t)
{
    return t == WAVE ? w_ms(w.base + pcm_heard(&w.s)) : t == SEQ ? sq_where() : av_where();
}
static void quiet(int t)
{
    if (t == WAVE && dev[t].mode == 3) {
        r_end();
        dev[t].pos = w_ms(w.f.len);
    } else if (t == WAVE) {
        pcm_stop(&w.s);
        dec_rest(&w.f);
    } else if (t == SEQ)
        sq_halt();
    else if (t == AVI)
        av_halt();
    else
        nk2(NK_CD, cd.drive, NKCD_STOP);
}
/* Stelle und Zustand holen; ist es inzwischen zu Ende? */
static struct dev *look_at(int t)
{
    struct dev *d = &dev[t];
    if (t == CDA)
        c_state();
    else if (d->mode == 1) {
        int on = t == WAVE ? w.s.busy : t == SEQ ? sq_playing() : av_playing();
        d->pos = live(t);
        if (!on) {
            quiet(t);
            d->mode = 0;
        }
    } else if (d->mode == 3) {
        d->pos = w_ms(w.f.len);
        if (!rc.r.busy) {
            quiet(t);
            d->mode = 0;
        }
    }
    return d;
}
static unsigned start(int t, uint32_t from, uint32_t to)
{
    unsigned r = t == WAVE ? w_play(from, to) : t == SEQ ? sq_play(from, to)
                 : t == CDA ? c_play(from, to) : av_play(from, to);
    dev[t].mode = !r;
    dev[t].pos = from;
    dev[t].to = to;
    return r;
}
static void halt(int t)
{
    if (look_at(t)->mode)
        quiet(t);
    dev[t].mode = 0;
}
static void shut(int t)
{
    if (t != CDA)                       /* die CD spielt weiter, wie bei Windows */
        halt(t);
    if (t == WAVE)
        r_drop();
    else if (t == SEQ)
        sq_close();
    else if (t == AVI)
        av_close();
    memset(&dev[t], 0, sizeof dev[t]);
}

/* --- Befehle ---------------------------------------------------------------------- */

#define NTOK    16
static char *tok[NTOK + 1];
static int ntok;

static void split(char *p)
{
    ntok = 0;
    for (;;) {
        char q = ' ';
        while (*p == ' ')
            p++;
        if (!*p || ntok == NTOK)
            break;
        if (*p == '"')
            q = *p++;
        tok[ntok++] = p;
        while (*p && *p != q)
            p++;
        if (*p)
            *p++ = 0;
    }
    tok[ntok] = 0;
}
/* Wort oder zwei Worte ("time format") -> Stelle dahinter, 0 = nicht da */
static int word(const char *a, const char *b)
{
    int i;
    for (i = 2; i < ntok; i++)
        if (!s_icmp(tok[i], a) && (!b || (i + 1 < ntok && !s_icmp(tok[i + 1], b))))
            return i + (b ? 2 : 1);
    return 0;
}
static int number(const char *s, uint32_t *v)
{
    if (!s || !*s)
        return 0;
    for (*v = 0; *s; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        *v = *v * 10 + (uint32_t)(*s - '0');
    }
    return 1;
}
static void say_num(char *p, uint32_t v)
{
    char b[12];
    int i = 11;
    b[11] = 0;
    do
        b[--i] = (char)('0' + v % 10);
    while ((v /= 10) != 0);
    s_cpy(p, b + i, 12);
}
static uint32_t in(int t, uint32_t v)
{
    return dev[t].frames ? v / 1000 * av_us() + (v % 1000 * av_us() + 500) / 1000 : v;
}
static uint32_t out(int t, uint32_t ms)
{
    return dev[t].frames ? (ms / av_us() * 1000) + ms % av_us() * 1000 / av_us() : ms;
}
/* Art einer Datei nach der Endung */
static int kind(const char *f)
{
    const char *e = 0;
    for (; *f; f++)
        if (*f == '.')
            e = f + 1;
        else if (*f == '\\')
            e = 0;
    return !e ? -1 : !s_icmp(e, "wav") ? WAVE : !s_icmp(e, "mid") || !s_icmp(e, "rmi") ? SEQ
           : !s_icmp(e, "avi") ? AVI : -1;
}
static const char *base(const char *f)   /* ohne Verzeichnis */
{
    const char *e = f;
    for (; *f; f++)
        if (*f == '\\' || *f == ':')
            e = f + 1;
    return e;
}
static int find(const char *name)
{
    int t;
    for (t = 0; t < NDEV; t++)
        if (dev[t].used && !s_icmp(name, dev[t].alias[0] ? dev[t].alias : dev[t].elem))
            return t;
    return -1;
}
static unsigned open(const char *el, int own_)
{
    int t, i = word("type", 0), k;
    const char *f = el, *al = 0;
    unsigned r;
    for (t = 0; t < NDEV && s_icmp(el, types[t]); t++)
        ;
    if (t < NDEV)
        f = "";
    else if (i && !own_) {
        for (t = 0; t < NDEV && (i >= ntok || s_icmp(tok[i], types[t])); t++)
            ;
        if (t == NDEV)
            return MCIERR_INVALID_DEVICE_NAME;
    } else if ((t = kind(el)) < 0)
        return MCIERR_EXTENSION_NOT_FOUND;
    if (!own_ && (k = word("alias", 0)) != 0) {
        if (k >= ntok)
            return MCIERR_MISSING_PARAMETER;
        al = tok[k];
        if (find(al) >= 0)
            return MCIERR_DUPLICATE_ALIAS;
    }
    if (dev[t].used && dev[t].own)
        shut(t);
    if (dev[t].used)
        return MCIERR_DEVICE_OPEN;
    if (!*f && t != CDA)
        return MCIERR_UNSUPPORTED_FUNCTION;
    memset(&dev[t], 0, sizeof dev[t]);
    {
        char path[FAPI_PATHLEN];
        s_cpy(path, plain(f), sizeof path);
        rc.f.rate = 0;                  /* Vorgabe */
        r = t == WAVE ? !s_icmp(f, "new") ? r_new() : w_open(path) : t == SEQ ? sq_open(path) : t == CDA ? c_open(path)
            : av_open(path, base(f));
    }
    if (r) {
        shut(t);
        return r;
    }
    dev[t].used = 1;
    dev[t].own = (uint8_t)own_;
    s_cpy(dev[t].elem, el, sizeof dev[t].elem);
    if (al)
        s_cpy(dev[t].alias, al, sizeof dev[t].alias);
    return 0;
}
static unsigned cmd_play(int t)
{
    struct dev *d = look_at(t);
    int f = word("from", 0), e = word("to", 0);
    uint32_t from = d->pos, to = length(t);
    unsigned r;
    if ((f && !number(tok[f], &from)) || (e && !number(tok[e], &to)))
        return MCIERR_BAD_INTEGER;
    from = f ? in(t, from) : from;
    to = e ? in(t, to) : to;
    if (from > to || to > length(t))
        return MCIERR_OUTOFRANGE;
    if (d->mode == 1 && !f && !e)
        return 0;
    r = start(t, from, to);
    while (!r && word("wait", 0) && look_at(t)->mode == 1) {
        av_tick();
        GuiLeave();
        nk_sleep(20);
        GuiEnter();
    }
    return r;
}
static unsigned cmd_record(int t)
{
    int e = word("to", 0);
    uint32_t to = ~0U;
    unsigned r;
    if (t != WAVE)
        return MCIERR_UNSUPPORTED_FUNCTION;
    if (e && !number(tok[e], &to))
        return MCIERR_BAD_INTEGER;
    if (look_at(t)->mode == 3)
        return 0;
    halt(t);
    r = r_start(to);
    dev[t].mode = r ? 0 : 3;
    while (!r && word("wait", 0) && look_at(t)->mode == 3) {
        GuiLeave();
        nk_sleep(20);
        GuiEnter();
    }
    return !r && rc.r.bad ? MCIERR_HARDWARE : r;
}
/* channels, samplespersec, bitspersample: 0 = keins davon */
static int fmt_word(void)
{
    static const char *const n[] = { "channels", "samplespersec", "bitspersample" };
    int i;
    for (i = 0; i < 3; i++)
        if (word(n[i], 0))
            return i + 1;
    return 0;
}
static unsigned cmd_seek(int t)
{
    int e = word("to", 0);
    uint32_t to = 0;
    if (!e || e >= ntok)
        return MCIERR_MISSING_PARAMETER;
    if (!s_icmp(tok[e], "end"))
        to = length(t);
    else if (s_icmp(tok[e], "start")) {
        if (!number(tok[e], &to))
            return MCIERR_BAD_INTEGER;
        to = in(t, to);
        if (to > length(t))
            return MCIERR_OUTOFRANGE;
    }
    halt(t);
    dev[t].pos = to;
    if (t == AVI)
        av_show(to);
    return 0;
}
static unsigned cmd_status(int t, char *a)
{
    static const char *const modes[] = { "stopped", "playing", "paused", "recording" };
    struct dev *d = look_at(t);
    int k = word("track", 0), i = -1;
    uint32_t v;
    if (t == CDA && !cd.ok)
        c_toc();
    if (k) {
        if (t != CDA)
            return MCIERR_UNSUPPORTED_FUNCTION;
        if (!number(tok[k], &v) || !cd.ok || v < cd.t.first || v > cd.t.last)
            return MCIERR_OUTOFRANGE;
        i = (int)v - cd.t.first;
    }
    if (word("mode", 0))
        s_cpy(a, t == CDA && !cd.ok ? "open" : modes[d->mode], 16);
    else if (word("ready", 0) || word("media", "present"))
        s_cpy(a, t != CDA || cd.ok ? "true" : "false", 16);
    else if (word("time", "format"))
        s_cpy(a, d->frames ? "frames" : "milliseconds", 16);
    else if (t == CDA && !cd.ok)
        return MCIERR_DEVICE_NOT_READY;
    else if (word("length", 0))
        say_num(a, i < 0 ? out(t, length(t)) : F2MS(c_end(i) - cd.t.start[i]));
    else if (word("start", "position"))
        say_num(a, 0);
    else if (word("position", 0))
        say_num(a, i < 0 ? out(t, d->pos) : F2MS(cd.t.start[i]));
    else if (word("number", "of"))
        say_num(a, t == CDA ? cd.t.last - cd.t.first + 1U : 1);
    else if (word("current", "track"))
        say_num(a, t == CDA ? (uint32_t)(cd.t.first + c_track(ms2fr(d->pos))) : 1);
    else if (t == CDA && word("type", 0) && i >= 0)
        s_cpy(a, cd.t.data[i] ? "other" : "audio", 16);
    else if (t == WAVE && fmt_word())
        say_num(a, fmt_word() == 1 ? w.f.f.channels : fmt_word() == 2 ? w.f.f.rate : w.f.f.bits);
    else if (t == AVI && word("window", "handle"))
        say_num(a, (uint32_t)av_window());
    else
        return ntok < 3 ? MCIERR_MISSING_PARAMETER : MCIERR_UNSUPPORTED_FUNCTION;
    return 0;
}
static unsigned cmd_set(int t)
{
    int f = word("time", "format");
    if (f) {
        if (f >= ntok)
            return MCIERR_MISSING_PARAMETER;
        if (!s_icmp(tok[f], "milliseconds") || !s_icmp(tok[f], "ms"))
            dev[t].frames = 0;
        else if (!s_icmp(tok[f], "frames") && t == AVI)
            dev[t].frames = 1;
        else
            return MCIERR_BAD_TIME_FORMAT;
        return 0;
    }
    if (t == WAVE && (word("format", "tag") || fmt_word())) {
        static const char *const n[] = { "channels", "samplespersec", "bitspersample" };
        struct nk_sndfmt x = rc.f.rate ? rc.f : (struct nk_sndfmt){ 11025, 1, 8, 0 };
        uint32_t v[3] = { x.channels, x.rate, x.bits };
        int i;
        for (i = 0; i < 3; i++)
            if ((f = word(n[i], 0)) != 0 && !number(tok[f], &v[i]))
                return MCIERR_BAD_INTEGER;
        if (v[0] - 1 > 1 || v[1] < 4000 || v[1] > 48000 || (v[2] != 8 && v[2] != 16))
            return MCIERR_WAVE_INPUTSUNSUITABLE;
        rc.f = (struct nk_sndfmt){ v[1], (uint8_t)v[0], (uint8_t)v[2], 0 };
        if (rc.made && !w.f.len)
            w.f.f = rc.f;
        return 0;
    }
    if (t != CDA || !(f = word("door", 0)) || f >= ntok)
        return MCIERR_UNSUPPORTED_FUNCTION;
    if (!s_icmp(tok[f], "open")) {
        halt(t);
        dev[t].pos = 0;
        cd.ok = 0;
        return nk2(NK_CD, cd.drive, NKCD_EJECT) ? MCIERR_HARDWARE : 0;
    }
    cd.ok = 0;
    return nk2(NK_CD, cd.drive, NKCD_LOAD) ? MCIERR_HARDWARE : 0;
}
static unsigned cmd_caps(int t, char *a)
{
    if (word("device", "type"))
        s_cpy(a, types[t], 16);
    else
        s_cpy(a, word("can", "play") || word("has", "audio") || (word("can", "eject") && t == CDA) ||
                 (word("has", "video") && t == AVI) || (word("uses", "files") && t != CDA) ||
                 (word("compound", "device") && t != CDA) ||
                 ((word("can", "save") || (word("can", "record") && AudCaps() & NKSC_REC)) && t == WAVE) ? "true" : "false", 16);
    return 0;
}

DWORD GuiMciSend(const char *cmd, char *ret, WORD n)
{
    static char line[FAPI_PATHLEN + 128];
    char a[FAPI_PATHLEN];
    const char *v;
    unsigned r = 0;
    int t;
    a[0] = 0;
    if (ret && n)
        *ret = 0;
    s_cpy(line, cmd, sizeof line);
    split(line);
    if (!ntok)
        return MCIERR_UNRECOGNIZED_COMMAND;
    v = tok[0];
    if (ntok < 2)
        return MCIERR_MISSING_DEVICE_NAME;
    if (!s_icmp(v, "open")) {
        r = open(tok[1], 0);
        if (!r)
            s_cpy(a, "1", sizeof a);
    } else if (!s_icmp(v, "close") && !s_icmp(tok[1], "all")) {
        for (t = 0; t < NDEV; t++)
            if (dev[t].used)
                shut(t);
    } else {
        t = find(tok[1]);
        if (t < 0 && !s_icmp(v, "play") && kind(tok[1]) >= 0) {
            r = open(tok[1], 1);        /* "play Datei" ohne open */
            t = find(tok[1]);
        }
        if (t < 0 && !s_icmp(v, "capability")) {      /* geht auch ohne open */
            for (t = 0; t < NDEV && s_icmp(tok[1], types[t]); t++)
                ;
            t = t < NDEV ? t : -1;
        }
        if (r || t < 0)
            return r ? r : MCIERR_INVALID_DEVICE_NAME;
        if (!s_icmp(v, "play"))
            r = cmd_play(t);
        else if (!s_icmp(v, "record"))
            r = cmd_record(t);
        else if (!s_icmp(v, "save")) {
            halt(t);
            r = ntok < 3 ? MCIERR_MISSING_PARAMETER : t != WAVE ? MCIERR_UNSUPPORTED_FUNCTION
                : r_save(plain(tok[2]));
        } else if (!s_icmp(v, "stop"))
            halt(t);
        else if (!s_icmp(v, "pause")) {
            if (look_at(t)->mode == 1) {
                if (t == CDA)
                    r = nk2(NK_CD, cd.drive, NKCD_PAUSE) ? MCIERR_HARDWARE : 0;
                else
                    halt(t);
                dev[t].mode = 2;
            }
        } else if (!s_icmp(v, "resume")) {
            if (look_at(t)->mode == 2)
                r = t != CDA ? start(t, dev[t].pos, dev[t].to)
                    : nk2(NK_CD, cd.drive, NKCD_RESUME) ? MCIERR_HARDWARE : 0;
        } else if (!s_icmp(v, "seek"))
            r = cmd_seek(t);
        else if (!s_icmp(v, "status"))
            r = cmd_status(t, a);
        else if (!s_icmp(v, "set"))
            r = cmd_set(t);
        else if (!s_icmp(v, "capability"))
            r = cmd_caps(t, a);
        else if (!s_icmp(v, "info") && word("file", 0))
            s_cpy(a, dev[t].elem, sizeof a);
        else if (!s_icmp(v, "close"))
            shut(t);
        else
            r = MCIERR_UNRECOGNIZED_COMMAND;
    }
    if (!r && ret && n)
        s_cpy(ret, a, n);
    return r;
}

BOOL GuiMciError(DWORD e, char *buf, WORD n)
{
    static const struct { uint16_t e; const char *t; } tab[] = {
        { MCIERR_UNRECOGNIZED_COMMAND, "Unbekannter Befehl." },
        { MCIERR_HARDWARE, "Fehler im Gerät oder Treiber." },
        { MCIERR_INVALID_DEVICE_NAME, "Ungültiger Gerätename." },
        { MCIERR_OUT_OF_MEMORY, "Nicht genügend Arbeitsspeicher." },
        { MCIERR_DEVICE_OPEN, "Das Gerät ist bereits geöffnet." },
        { MCIERR_BAD_INTEGER, "Eine Zahl wurde erwartet." },
        { MCIERR_MISSING_PARAMETER, "Es fehlt ein Wert." },
        { MCIERR_UNSUPPORTED_FUNCTION, "Die Funktion wird nicht unterstützt." },
        { MCIERR_FILE_NOT_FOUND, "Die Datei wurde nicht gefunden." },
        { MCIERR_DEVICE_NOT_READY, "Im Laufwerk liegt keine CD." },
        { MCIERR_EXTENSION_NOT_FOUND, "Dateien mit dieser Endung lassen sich nicht abspielen." },
        { MCIERR_OUTOFRANGE, "Der Wert liegt außerhalb des Bereichs." },
        { MCIERR_DUPLICATE_ALIAS, "Der Alias wird schon benutzt." },
        { MCIERR_MISSING_DEVICE_NAME, "Der Gerätename fehlt." },
        { MCIERR_BAD_TIME_FORMAT, "Ungültiges Zeitformat." },
        { MCIERR_INVALID_FILE, "Ungültige oder beschädigte Datei." },
        { MCIERR_DEVICE_NOT_INSTALLED, "Das Gerät fehlt in diesem Rechner." },
        { MCIERR_FILE_NOT_SAVED, "Die Datei läßt sich nicht schreiben." },
        { MCIERR_WAVE_INPUTSINUSE, "Ein anderes Programm nimmt gerade auf." },
        { MCIERR_WAVE_INPUTSUNSUITABLE, "Dieses Format kann die Soundkarte nicht aufnehmen." },
        { MCIERR_WAVE_OUTPUTSUNSUITABLE, "Diese Abtastrate kann die Soundkarte nicht spielen." },
        { MCIERR_SEQ_PORT_INUSE, "Der MIDI-Ausgang wird schon benutzt." },
        { MCIERR_SEQ_PORT_NONEXISTENT, "Die Soundkarte kann keine MIDI-Musik spielen." },
        { MCIERR_AVI_NOCODEC, "Dieses Videoformat ist nicht bekannt." },
    };
    unsigned i;
    for (i = 0; i < sizeof tab / sizeof *tab; i++)
        if (tab[i].e == e) {
            s_cpy(buf, own(tab[i].t), n);
            return 1;
        }
    return 0;
}
