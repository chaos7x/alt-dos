/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PLAY.EXE - WAV, VOC, MIDI und IMF abspielen (FAPI_AUDIO, z. B. SB16.SYS)
 *
 *   PLAY [/Q] [/FM] [/R:700] [/H] [/M] [/T] Datei...
 *
 * MIDI ueber den MPU-401, mit /FM (oder ohne MPU) ueber den OPL; IMF ist
 * AdLib-Musik aus Spielen (560 Hz, /R:700 fuer 700 Hz). Siehe midiplay.h.
 *
 * WAV: unkomprimiertes PCM, 8 Bit (ohne Vorzeichen) oder 16 Bit (mit),
 * mono oder stereo. VOC (Creative): Bloecke 1 (8 Bit, Zeitkonstante),
 * 2 (Fortsetzung) und 9 (Rate, Bits, Kanaele). Esc bricht ab, /Q
 * zeigt nichts an. MP3, M4A, FLAC, Ogg, Opus, WMA, AIFF, WAV mit
 * 24/32 Bit und was sonst angemeldet ist (6.9): Medien-Bibliothek, medlib.h. Zu hoeren ist das Programm der Vordergrund-Sitzung;
 * im Hintergrund spielt PLAY weiter, solange vorn niemand Ton hat.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

/* 32 / 16 Bit -> 16 Bit (Quotient muss passen), ohne Laufzeitbibliothek */
#ifdef FAPI32
#define div32(a, b)     ((unsigned)((a) / (b)))
#else
unsigned div32(unsigned long a, unsigned b);
#pragma aux div32 = "div bx" __parm [__dx __ax] [__bx] __value [__ax] __modify [__dx];
#endif

#ifdef FAPI32
#define SND_HINT        ""              /* der Kernel sucht sie selbst */
#else
#define SND_HINT        " (SETUP /HW sucht den Treiber)"
#endif

static char args[FAPI_ARGLEN], name[FAPI_PATHLEN], info[64];
static unsigned char buf[4096];
static struct fapi_audfmt fmt;
static int quiet, opened, o_fm, o_opt, o_time;
static volatile int stop;
static char o_cod[FAPI_PATHLEN];
static unsigned imf_rate = 560;
static unsigned h;
static unsigned long zero;

static void err(const char *a, const char *b)
{
    puts("PLAY: ");
    puts(a);
    puts(b);
    puts("\r\n");
}

static int rd(void *p, unsigned n)
{
    return DosRead(h, p, n) == n;
}

static int ext_is(const char *n, const char *e)   /* Endung, ohne Gross/klein */
{
    const char *x = 0;
    for (; *n; n++)
        if (*n == '.')
            x = n + 1;
    if (!x)
        return 0;
    while (*x && up(*x) == *e)
        x++, e++;
    return !*x && !*e;
}

static unsigned long le32(const unsigned char *p)
{
    return (p[0] | ((unsigned)p[1] << 8)) |
           ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

static void skipn(unsigned long n)
{
    unsigned k;
    while (n) {
        k = n > sizeof(buf) ? sizeof(buf) : (unsigned)n;
        if (DosRead(h, buf, k) != k)
            return;
        n -= k;
    }
}

static int open_fmt(unsigned rate, unsigned ch, unsigned bits)
{
    unsigned r;
    if (opened && fmt.rate == rate && fmt.channels == ch && fmt.bits == bits)
        return 0;
    if (opened) {
        AudDrain();
        AudClose();
        opened = 0;
    }
    fmt.rate = rate;
    fmt.channels = (unsigned char)ch;
    fmt.bits = (unsigned char)bits;
    r = AudOpen(&fmt);
    if (FAPI_FAILED(r)) {
        err(r == FAPI_ERR_INUSE ? "Audioger\x84t belegt" :
            "Format nicht m\x94glich - ", "");
        return -1;
    }
    opened = 1;
    if (!quiet) {
        puts("  ");
        put_num(rate, 0, 1);
        puts(" Hz, ");
        put_num(bits, 0, 0);
        puts(ch == 2 ? " Bit, stereo" : " Bit, mono");
        puts("\r\n");
    }
    return 0;
}

/* n Bytes aus der Datei abspielen */
static void play(unsigned long n)
{
    unsigned k;
    while (n && !stop) {
        k = n > sizeof(buf) ? sizeof(buf) : (unsigned)n;
        k = DosRead(h, buf, k);
        if (FAPI_FAILED(k) || k == 0)
            break;
        AudWrite(buf, k);
        n -= k;
        if ((KbdPeek() & 0xFF) == 0x1B) {   /* nur Esc: andere Tasten gehoeren
                                               z. B. COMMAND (DETACH PLAY) */
            KbdCharIn();
            stop = 1;
        }
    }
}

static void cod_file(void);
static void wav(void)
{
    unsigned long sz;
    unsigned ch = 0, rate = 0, bits = 0, tag = 0;
    if (!rd(buf, 12) || buf[8] != 'W' || buf[9] != 'A' || buf[10] != 'V' || buf[11] != 'E') {
        err("keine WAV-Datei - ", name);
        return;
    }
    while (!stop && rd(buf, 8)) {
        sz = le32(buf + 4);
        if (buf[0] == 'f' && buf[1] == 'm' && buf[2] == 't' && buf[3] == ' ') {
            if (sz < 16 || !rd(buf, 16))
                break;
            tag = buf[0] | (buf[1] << 8);
            ch = buf[2] | (buf[3] << 8);
            rate = le32(buf + 4) > 0xFFFFUL ? 0 : (unsigned)le32(buf + 4);
            bits = buf[14];
            skipn(sz - 16 + (sz & 1));
        } else if (buf[0] == 'd' && buf[1] == 'a' && buf[2] == 't' && buf[3] == 'a') {
            if (tag != 1 || !ch || ch > 2 || !rate || rate > 48000U ||
                (bits != 8 && bits != 16)) {    /* 24 Bit, ADPCM, MP3 ...:
                                                   Codec-Dienst              */
                DosClose(h);
                h = 0;
                cod_file();
                return;
            }
            if (open_fmt(rate, ch, bits))
                return;
            play(sz);
            return;
        } else
            skipn(sz + (sz & 1));
    }
}

static void voc(void)
{
    unsigned off, len_lo;
    unsigned long n;
    unsigned char t;
    if (!rd(buf + 20, 6))
        return;
    off = buf[20] | (buf[21] << 8);
    skipn(off > 26 ? off - 26 : 0);
    while (!stop && rd(&t, 1) && t != 0) {
        if (!rd(buf, 3))
            break;
        len_lo = buf[0] | (buf[1] << 8);
        n = len_lo | ((unsigned long)buf[2] << 16);
        if (t == 1) {                   /* Zeitkonstante, Packart        */
            if (!rd(buf, 2) || n < 2)
                break;
            if (buf[1] != 0) {
                err("gepackte VOC-Daten werden nicht unterst\x81tzt", "");
                return;
            }
            if (buf[0] > 240)           /* ueber 62500 Hz: nicht darstellbar */
                buf[0] = 240;
            if (open_fmt(div32(1000000UL, 256 - buf[0]), 1, 8))
                return;
            play(n - 2);
        } else if (t == 2 && opened) {  /* Fortsetzung                   */
            play(n);
        } else if (t == 9) {            /* Rate, Bits, Kanaele, Codec    */
            if (!rd(buf, 12) || n < 12)
                break;
            if ((buf[6] | (buf[7] << 8)) != 0 && (buf[6] | (buf[7] << 8)) != 4) {
                err("VOC-Codec wird nicht unterst\x81tzt", "");
                return;
            }
            if (open_fmt((unsigned)le32(buf), buf[5], buf[4]))
                return;
            play(n - 12);
        } else
            skipn(n);
    }
}

#include "midiplay.h"
#ifdef FAPI32                           /* 7.x: noch kein Codec-Dienst    */
static void cod_file(void)
{
    err("unbekanntes Format - ", name);
}
#else
#include "medlib.h"
#include "codplay.h"
#endif

void main(void)
{
    char *a;
    unsigned files = 0;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[0] == '/' && a[1] == '?') {
#ifdef FAPI32
            puts("Spielt WAV, VOC, MIDI und IMF ab.\r\n\r\n"
                 "PLAY [/Q] [/FM] [/R:700] Datei...\r\n\r\n"
                 "  /Q      keine Anzeige            Esc bricht ab.\r\n"
                 "  /FM     MIDI \x81" "ber die FM-Synthese statt den MPU-401\r\n"
                 "  /R:700  IMF mit 700 Hz statt 560 Hz\r\n"
                 "Lautst\x84rke mit MIXER\r\n");
#else
            puts("Spielt WAV, AIFF, VOC, MIDI, IMF, MP3, AAC, FLAC, Ogg, Opus, WMA ab.\r\n\r\n"
                 "PLAY [/Q] [/FM] [/R:700] [/H] [/M] [/T] Datei...\r\n\r\n"
                 "  /Q      keine Anzeige            Esc bricht ab.\r\n"
                 "  /FM     MIDI \x81" "ber die FM-Synthese statt den MPU-401\r\n"
                 "  /R:700  IMF mit 700 Hz statt 560 Hz\r\n"
                 "  /H      MP3 mit halber Abtastrate (langsame Rechner)\r\n"
                 "  /M      MP3 in Mono (ebenso)\r\n"
                 "  /T      MP3 usw. nur dekodieren und die Zeit messen\r\n"
                 "  /C:x    MP3 usw. mit einem anderen Dekoder (*.COD)\r\n"
                 "Lautst\x84rke mit MIXER\r\n");
#endif
            return;
        }
        if (a[0] == '/' && up(a[1]) == 'Q')
            quiet = 1;
#ifndef FAPI32
        if (a[0] == '/' && up(a[1]) == 'H')
            o_opt |= CO_HALF;
        if (a[0] == '/' && up(a[1]) == 'M')
            o_opt |= CO_MONO;
        if (a[0] == '/' && up(a[1]) == 'T')
            o_time = 1;
        if (a[0] == '/' && up(a[1]) == 'C' && a[2] == ':')
            word(a + 3, o_cod, sizeof(o_cod));
#endif
        if (a[0] == '/' && up(a[1]) == 'F' && up(a[2]) == 'M')
            o_fm = 1;
        if (a[0] == '/' && up(a[1]) == 'R' && a[2] == ':') {
            unsigned v = 0, k;
            for (k = 3; a[k] >= '0' && a[k] <= '9'; k++)
                v = v * 10 + (a[k] - '0');
            if (v >= 100)
                imf_rate = v;
        }
    }
    if (FAPI_FAILED(AudInfo(info)) && !o_time) {
        err("keine Soundkarte" SND_HINT, "");
        DosExit(1);
    }
    for (a = skip(args); *a && !stop; a = next_word(a)) {
        if (a[0] == '/')
            continue;
        word(a, name, sizeof(name));
        files++;
        h = DosOpen(name);
        if (FAPI_FAILED(h)) {
            err("Datei nicht gefunden - ", name);
            continue;
        }
        if (!quiet) {
            puts(name);
            puts(" (");
            puts(info);
            puts(")\r\n");
        }
        if (!rd(buf, 20))
            ;
        else if (buf[0] == 'R' && buf[1] == 'I' && buf[2] == 'F' && buf[3] == 'F' && buf[8] == 'W') {
            DosSeek(h, &zero);
            wav();
            if (!h)
                continue;
        } else if (buf[0] == 'C' && buf[1] == 'r' && buf[9] == 'V')
            voc();
        else if (buf[0] == 'M' && buf[1] == 'T' && buf[2] == 'h' && buf[3] == 'd')
            midi_file();
        else if (ext_is(name, "IMF") || ext_is(name, "WLF"))
            imf_file();
        else {                          /* alles andere: Codec-Dienst        */
            DosClose(h);
            cod_file();
            continue;
        }
        DosClose(h);
    }
    if (opened) {
        if (!stop)
            AudDrain();
        AudClose();
    }
    if (!files)
        err("Datei fehlt (PLAY /? zeigt die Hilfe)", "");
}
