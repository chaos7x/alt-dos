/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * REC.EXE - Ton oder MIDI mitschneiden (FAPI32)
 *
 *   REC datei.wav [/T:s] [/R:Hz] [/S] [/8] [/LINE | /MIC]
 *   REC datei.mid [/T:s]
 *
 * Bis Esc oder eine andere Taste, mit /T hoechstens so viele Sekunden. Eine MIDI-Datei
 * bekommt einen Schlag je halbe Sekunde und 500 Schritte je Schlag, ein Schritt ist
 * also eine Millisekunde; die Zeit laeuft ab dem ersten Ton.
 */
#include "fapi.h"
#include "util.h"
#include "lib.h"

static char args[FAPI_ARGLEN], file[FAPI_PATHLEN], w[FAPI_PATHLEN];
static uint8_t buf[16384];
static unsigned h, fill;                /* MIDI: Byte in buf */
static uint32_t size;                   /* geschrieben, ohne Kopf */
static int full;

static uint32_t now(void)               /* ms, laeuft ueber */
{
    uint64_t us;
    uint32_t lo, hi;
    nk1(NK_CLOCK, &us);
    hi = (uint32_t)(us >> 32) % 1000;
    lo = (uint32_t)us;
    __asm__("divl %2" : "+a"(lo), "+d"(hi) : "r"(1000));
    return lo;
}
static int out(const void *b, unsigned n)
{
    if (!full && DosWrite(h, b, n) != n)
        full = 1;
    if (!full)
        size += n;
    return !full;
}
static void die(const char *t)
{
    puts("REC: ");
    puts(t);
    puts("\r\n");
    DosExit(1);
}
static int over(uint32_t from, uint32_t max)    /* Taste oder Zeit um */
{
    if (KbdPeek()) {
        KbdCharIn();
        return 1;
    }
    return max && now() - from >= max;
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static void big32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* --- Ton --------------------------------------------------------------------- */

static void line(uint32_t bps, unsigned peak)   /* Zeit und Pegel */
{
    unsigned i, s = size / bps;
    puts("\r");
    put_num(s / 60, 3, 0);
    putc(':');
    putc((char)('0' + s % 60 / 10));
    putc((char)('0' + s % 10));
    puts("  ");
    for (i = 0; i < 20; i++)
        putc(i < (peak * 20 + 16384) / 32768 ? (char)0xDB : (char)0xB0);
}
static void wav(struct fapi_audfmt *f, uint32_t max)
{
    unsigned align = f->channels * (f->bits / 8u), n, i, lost, peak = 0;
    uint32_t bps = f->rate * align, want = max ? max / 1000 * bps : 0x7FFFFF00, shown = 0;
    uint8_t k[44];
    n = AudRecOpen(f);
    if (n == FAPI_ERR_INUSE)
        die("ein anderes Programm nimmt gerade auf");
    if (FAPI_FAILED(n))
        die("dieses Format kann die Karte nicht aufnehmen");
    memcpy(k, "RIFF----WAVEfmt ", 16);
    put32(k + 16, 16);
    put32(k + 20, 1 | f->channels << 16);
    put32(k + 24, f->rate);
    put32(k + 28, bps);
    put32(k + 32, align | (uint32_t)f->bits << 16);
    memcpy(k + 36, "data", 4);
    out(k, 44);
    size = 0;
    while (size < want && !full && !over(0, 0)) {
        /* kleine Stuecke, damit Pegel und Tasten mitkommen */
        n = bps / 10 & ~3u;
        n = n < sizeof buf ? n : sizeof buf;
        n = n < want - size ? n : want - size;
        n = AudRead(buf, n);
        if (FAPI_FAILED(n) || !n) {
            puts("\r\nREC: vom Eingang der Soundkarte kommt nichts\r\n");
            break;
        }
        for (i = f->bits / 8u - 1; i < n; i += f->bits / 8u) {
            int v = f->bits == 16 ? (int8_t)buf[i] : buf[i] - 128;
            v = (v < 0 ? -v : v) << 8;
            if ((unsigned)v > peak)
                peak = (unsigned)v;
        }
        out(buf, n);
        if (size - shown >= bps / 4) {
            shown = size;
            line(bps, peak);
            peak = 0;
        }
        if (n < bps / 20)
            DosSleep(40);
    }
    lost = AudRecClose();
    line(bps, 0);
    put32(k + 4, size + 36);
    put32(k + 40, size);
    i = 0;
    DosSeek(h, (unsigned long *)&i);
    if (DosWrite(h, k, 44) != 44)
        full = 1;
    puts("\r\n");
    if (lost && !FAPI_FAILED(lost)) {
        puts("REC: der Datentr\x84ger war zu langsam, verlorene Byte: ");
        put_num(lost, 0, 0);
        puts("\r\n");
    }
}

/* --- MIDI --------------------------------------------------------------------- */

static uint32_t start, last, events;
static uint8_t msg[256], status;
static unsigned have, need;             /* Byte in msg, noetig */

static void put(uint8_t b)
{
    if (fill == sizeof buf) {
        out(buf, fill);
        fill = 0;
    }
    buf[fill++] = b;
}
static void number(uint32_t v)          /* 7 Bit je Byte */
{
    int s;
    for (s = 21; s > 0; s -= 7)
        if (v >> s)
            put((uint8_t)(v >> s & 0x7F) | 0x80);
    put(v & 0x7F);
}
static void when(void)
{
    uint32_t t = now();
    if (!events++)
        start = last = t;
    number((t - last) & 0x0FFFFFFF);
    last = t;
}
/* Lange Meldungen (F0h ... F7h) duerfen in der Datei in Stuecken stehen */
static void sysex(int done)
{
    unsigned i, first = msg[0] == 0xF0;
    when();
    put(first ? 0xF0 : 0xF7);
    number(have - first);
    for (i = first; i < have; i++)
        put(msg[i]);
    have = 0;
    if (done)
        status = 0;
}
static void byte(uint8_t b)
{
    static const uint8_t more[8] = { 2, 2, 2, 2, 1, 1, 2, 0 };
    unsigned i;
    if (b >= 0xF8)                      /* Takt, Lebenszeichen */
        return;
    if (b == 0xF7 && status == 0xF0) {
        msg[have++] = b;
        sysex(1);
        return;
    }
    if (b & 0x80) {
        if (status == 0xF0 && have)     /* ohne Ende abgebrochen */
            sysex(1);
        have = 0;
        status = b < 0xF1 ? b : 0;      /* F1h bis F6h gehoeren nicht in eine Datei */
        if (b < 0xF0)
            need = more[b >> 4 & 7];
        else if (b == 0xF0)
            msg[have++] = b;
        return;
    }
    if (!status)
        return;
    msg[have++] = b;
    if (status == 0xF0) {
        if (have == sizeof msg - 1)
            sysex(0);
    } else if (have == need) {
        when();
        put(status);
        for (i = 0; i < have; i++)
            put(msg[i]);
        have = 0;
    }
}
static void mid(uint32_t max)
{
    static const uint8_t head[22] = { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 500 >> 8,
                                      500 & 255, 'M', 'T', 'r', 'k' };
    uint8_t in[256], k[4];
    uint32_t from = now(), shown = 0;
    unsigned n, i, lost;
    n = AudMidiInOpen();
    if (n == FAPI_ERR_INUSE)
        die("ein anderes Programm h\x94rt gerade auf den MIDI-Eingang");
    if (FAPI_FAILED(n))
        die("die Soundkarte hat keinen MIDI-Eingang");
    out(head, 22);
    size = 0;
    number(0);                          /* 120 Schlaege je Minute */
    put(0xFF), put(0x51), put(3), put(0x07), put(0xA1), put(0x20);
    while (!full && !over(from, max)) {
        n = AudMidiRead(in, sizeof in);
        if (FAPI_FAILED(n))
            break;
        for (i = 0; i < n; i++)
            byte(in[i]);
        if (events != shown) {
            shown = events;
            puts("\rEreignisse: ");
            put_num(events, 0, 0);
        }
        if (!n)
            DosSleep(3);
    }
    lost = AudMidiInClose();
    if (status == 0xF0 && have)
        sysex(1);
    if (events)
        when();
    else
        number(0);
    put(0xFF), put(0x2F), put(0);
    out(buf, fill);
    big32(k, size);
    i = 18;
    DosSeek(h, (unsigned long *)&i);
    if (DosWrite(h, k, 4) != 4)
        full = 1;
    puts(events ? "\r\n" : "Es kam nichts an.\r\n");
    if (lost && !FAPI_FAILED(lost))
        puts("REC: einige MIDI-Byte gingen verloren\r\n");
}

void main(void)
{
    struct fapi_audfmt f = { 0 };
    uint32_t max = 0, v;
    unsigned caps, i, n;
    int src = -1, midi;
    char *a, *p;

    f.rate = 22050;
    f.channels = 1;
    f.bits = 16;
    DosGetArgs(args);
    for (a = skip(args); *a; a = skip(a)) {
        a = word(a, w, sizeof w);
        if (w[0] != '/') {
            if (file[0])
                die("nur eine Datei angeben");
            for (i = 0; (file[i] = w[i]) != 0; i++)
                ;
            continue;
        }
        for (v = 0, p = w; *p && *p != ':'; p++)
            ;
        if (*p)
            for (*p++ = 0; *p >= '0' && *p <= '9' && v < 100000; p++)
                v = v * 10 + (uint32_t)(*p - '0');
        if (*p)
            v = 0;
        if (same(w, "/?")) {
            file[0] = 0;
            break;
        } else if (same(w, "/T") && v && v < 100000)
            max = v * 1000;
        else if (same(w, "/R") && v >= 4000 && v <= 48000)
            f.rate = (unsigned short)v;
        else if (same(w, "/S"))
            f.channels = 2;
        else if (same(w, "/8"))
            f.bits = 8;
        else if (same(w, "/LINE"))
            src = 1;
        else if (same(w, "/MIC"))
            src = 0;
        else {
            puts("REC: falsche Angabe ");
            puts(w);
            puts("\r\n");
            DosExit(1);
        }
    }
    if (!file[0]) {
        puts("Nimmt Ton oder MIDI auf, bis eine Taste gedr\x81" "ckt wird.\r\n\r\n"
             "REC Datei.WAV [/T:s] [/R:Hz] [/S] [/8] [/LINE | /MIC]\r\n"
             "REC Datei.MID [/T:s]\r\n\r\n"
             "  /T:s     h\x94" "chstens so viele Sekunden\r\n"
             "  /R:Hz    Werte je Sekunde, 4000 bis 48000 (Vorgabe 22050)\r\n"
             "  /S       stereo (Vorgabe mono)\r\n"
             "  /8       8 Bit statt 16\r\n"
             "  /LINE    vom Line-Eingang, /MIC vom Mikrofon (gilt auch danach)\r\n");
        return;
    }
    for (n = 0; file[n]; n++)
        ;
    midi = n > 4 && same(file + n - 4, ".MID");
    caps = AudCaps();
    if (!caps)
        die("keine Soundkarte");
    if (!midi && !(caps & AUDCAP_REC))
        die("diese Soundkarte kann nicht aufnehmen");
    if (midi && !(caps & AUDCAP_MIDIIN))
        die("die Soundkarte hat keinen MIDI-Eingang");
    if (src >= 0 && FAPI_FAILED(AudMixer(AUDMIX_SOURCE, (unsigned)src)))
        die("diesen Eingang hat die Karte nicht");
    h = DosCreate(file);
    if (FAPI_FAILED(h))
        die("die Datei l\x84\xE1t sich nicht anlegen");
    puts("Aufnahme l\x84uft, eine Taste beendet sie.\r\n");
    if (midi)
        mid(max);
    else
        wav(&f, max);
    if (FAPI_FAILED(DosClose(h)))
        full = 1;
    if (full)
        die("Fehler beim Schreiben, ist der Datentr\x84ger voll?");
}
