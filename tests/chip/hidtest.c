/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Prueft drivers/chip/hid.h und bot.h auf dem Baurechner (build.sh, 7.x mit
 * ASAN und UBSAN): die Beschreibung aus HID 1.11 Anhang E.10, die von QEMU
 * und Bauarten, wie sie heutige Maeuse benutzen, dazu Zufall; Tastatur;
 * Umschlaege der Sticks.
 */
#include "../../drivers/chip/hid.h"
#include "../../drivers/chip/bot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static struct hid_work work;

static void ist(const char *was, int ok)
{
    if (!ok) {
        printf("FEHLER %s\n", was);
        bad++;
    }
}

static int bericht(struct hid_mouse *m, const char *hex, int x, int y, int w, int b)
{
    uint8_t *p;
    unsigned n = 0, v;
    int l, ok;
    p = malloc(strlen(hex) / 2 + 1);
    for (; sscanf(hex, " %2x%n", &v, &l) == 1; hex += l)
        p[n++] = (uint8_t)v;
    p = realloc(p, n ? n : 1);          /* ASAN sieht das genaue Ende */
    ok = hid_report(m, p, (uint16_t)n) && m->x == x && m->y == y && m->wheel == w &&
         m->buttons == b;
    free(p);
    return ok;
}

/* drei Tasten, X und Y zu 8 Bit (Anhang E.10) */
static const uint8_t alt[] = {
    0x05,1, 0x09,2, 0xA1,1, 0x09,1, 0xA1,0, 0x05,9, 0x19,1, 0x29,3, 0x15,0,
    0x25,1, 0x95,3, 0x75,1, 0x81,2, 0x95,1, 0x75,5, 0x81,1, 0x05,1, 0x09,0x30,
    0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,8, 0x95,2, 0x81,6, 0xC0, 0xC0 };
/* usb-tablet: Stellen 0-7FFFh und Rad */
static const uint8_t tablett[] = {
    0x05,1, 0x09,2, 0xA1,1, 0x09,1, 0xA1,0, 0x05,9, 0x19,1, 0x29,3, 0x15,0,
    0x25,1, 0x95,3, 0x75,1, 0x81,2, 0x95,1, 0x75,5, 0x81,1, 0x05,1, 0x09,0x30,
    0x09,0x31, 0x15,0, 0x26,0xFF,0x7F, 0x35,0, 0x46,0xFF,0x7F, 0x75,0x10,
    0x95,2, 0x81,2, 0x05,1, 0x09,0x38, 0x15,0x81, 0x25,0x7F, 0x35,0, 0x45,0,
    0x75,8, 0x95,1, 0x81,6, 0xC0, 0xC0 };
/* Funkempfaenger: Bericht 2 mit 16 Tasten, Wegen zu 12 Bit und Rad, danach
 * Zusatztasten als Bericht 3; davor eine Tastatur als Bericht 1 */
static const uint8_t funk[] = {
    0x05,1, 0x09,6, 0xA1,1, 0x85,1, 0x05,7, 0x19,0xE0, 0x29,0xE7, 0x15,0, 0x25,1,
    0x75,1, 0x95,8, 0x81,2, 0xC0,
    0x05,1, 0x09,2, 0xA1,1, 0x85,2, 0x09,1, 0xA1,0, 0x05,9, 0x19,1, 0x29,0x10,
    0x15,0, 0x25,1, 0x95,0x10, 0x75,1, 0x81,2, 0x05,1, 0x16,0x01,0xF8,
    0x26,0xFF,0x07, 0x75,12, 0x95,2, 0x09,0x30, 0x09,0x31, 0x81,6, 0x15,0x81,
    0x25,0x7F, 0x75,8, 0x95,1, 0x09,0x38, 0x81,6, 0x05,0x0C, 0x0A,0x38,0x02,
    0x95,1, 0x81,6, 0xC0, 0xC0,
    0x05,0x0C, 0x09,1, 0xA1,1, 0x85,3, 0x75,0x10, 0x95,2, 0x15,1, 0x26,0x8C,2,
    0x19,1, 0x2A,0x8C,2, 0x81,0, 0xC0 };
/* Push/Pop um das Rad mit Aufloesung (Feature), Nutzung mit 4 Byte */
static const uint8_t fein[] = {
    0x05,1, 0x09,2, 0xA1,1, 0x09,1, 0xA1,0, 0x05,9, 0x19,1, 0x29,5, 0x15,0,
    0x25,1, 0x95,5, 0x75,1, 0x81,2, 0x95,1, 0x75,3, 0x81,3, 0x05,1, 0x16,1,0x80,
    0x26,0xFF,0x7F, 0x75,0x10, 0x95,2, 0x0B,0x30,0,1,0, 0x0B,0x31,0,1,0, 0x81,6,
    0xA1,2, 0xA4, 0x09,0x48, 0x15,0, 0x25,1, 0x35,1, 0x45,4, 0x75,2, 0x95,1,
    0xB1,2, 0xB4, 0x09,0x38, 0x15,0x81, 0x25,0x7F, 0x75,8, 0x95,1, 0x81,6, 0xC0,
    0xC0, 0xC0 };
/* Joystick: hat X und Y, ist aber keine Maus */
static const uint8_t joy[] = {
    0x05,1, 0x09,4, 0xA1,1, 0x05,9, 0x19,1, 0x29,8, 0x15,0, 0x25,1, 0x95,8,
    0x75,1, 0x81,2, 0x05,1, 0x09,0x30, 0x09,0x31, 0x26,0xFF,0, 0x75,8, 0x95,2,
    0x81,2, 0xC0 };

/* Bericht hex an die Tastatur, soll = Folge der Codes */
static struct hid_kbd kb;
static void taste(const char *was, const char *hex, const char *soll, unsigned rep)
{
    uint8_t r[8];
    char ist_[80];
    unsigned i, v, c, n = 0;
    int l;
    for (i = 0; i < 8 && sscanf(hex, " %2x%n", &v, &l) == 1; hex += l)
        r[i++] = (uint8_t)v;
    ist_[0] = 0;
    if (hid_kput(&kb, r))
        while ((c = hid_knext(&kb)) != 0)
            n += (unsigned)sprintf(ist_ + n, "%s%X", n ? " " : "", c);
    ist(was, !strcmp(ist_, soll) && kb.rep == rep);
}

static void tasten(void)
{
    taste("a", "00 00 04 00 00 00 00 00", "1E", 0x1E);
    taste("a, b", "00 00 04 05 00 00 00 00", "30", 0x30);
    taste("zu viele", "00 00 01 01 01 01 01 01", "", 0x30);
    taste("a los", "00 00 05 00 00 00 00 00", "11E", 0x30);
    taste("Umschalt, b los", "02 00 00 00 00 00 00 00", "2A 130", 0);
    taste("Feststell wiederholt nicht", "00 00 39 00 00 00 00 00", "12A 3A", 0);
    taste("Pause", "00 00 48 00 00 00 00 00", "13A 200", 0);
    taste("Pause los", "00 00 00 00 00 00 00 00", "", 0);
    taste("AltGr+<", "40 00 64 00 00 00 00 00", "B8 56", 0x56);
    hid_knone(&kb);
    ist("abgezogen", hid_knext(&kb) == 0x1B8 && hid_knext(&kb) == 0x156 &&
        !hid_knext(&kb) && !kb.rep);
    ist("Wiederholung", hid_kdelay(0x20) == 500 && hid_kperiod(0) == 33 &&
        hid_kperiod(0x1F) == 500);
    ist("Lampen", hid_kleds(1) == 4 && hid_kleds(2) == 1 && hid_kleds(4) == 2);
}

static void stick(void)
{
    static struct bot b;
    static const uint8_t rd[10] = { 0x28 }, wr[10] = { 0x2A }, iq[6] = { 0x12 };
    uint8_t w[32], s[16];
    memset(s, 0, sizeof s);
    b.lun = 1;
    bot_cbw(&b, w, rd, 10, 1, 4096);
    ist("CBW", !memcmp(w, "USBC\1\0\0\0\0\x10\0\0\x80\1\x0A\x28", 16));
    memcpy(s, "USBS\1\0\0", 8);
    ist("lesen", bot_csw(&b, s, 1, 4096, 4096) == BOT_OK);
    ist("lesen kurz", bot_csw(&b, s, 1, 4096, 512) == BOT_SHORT);
    s[4] = 9;
    ist("alte Antwort", bot_csw(&b, s, 1, 4096, 4096) == BOT_LOST);
    bot_cbw(&b, w, wr, 10, 0, 512);
    s[4] = 2;
    s[8] = 1;
    ist("schreiben mit Rest", bot_csw(&b, s, 0, 512, 512) == BOT_SHORT);
    bot_cbw(&b, w, iq, 6, 1, 36);
    s[4] = 3;
    ist("INQUIRY mit Unsinn", bot_csw(&b, s, 1, 36, 36) == BOT_OK && b.badres);
    bot_cbw(&b, w, wr, 10, 0, 512);
    s[4] = 4;
    ist("Rest zaehlt nicht mehr", bot_csw(&b, s, 0, 512, 512) == BOT_OK);
    s[12] = 1;
    ist("CHECK", bot_csw(&b, s, 0, 512, 0) == BOT_CHECK);
}

#define LIES(d) hid_parse(&m, &work, d, sizeof d)

int main(void)
{
    static const struct { const uint8_t *d; unsigned n; } q[] = {
        { alt, sizeof alt }, { tablett, sizeof tablett }, { funk, sizeof funk },
        { fein, sizeof fein }, { joy, sizeof joy } };
    struct hid_mouse m;
    unsigned i, k, n, treffer = 0;

    ist("alt", LIES(alt) && !m.at && !m.ids);
    ist("alt: Weg", bericht(&m, "05 FE 03", -2, 3, 0, 5));
    ist("alt: Boot-Rad stoert nicht", bericht(&m, "00 01 80 01", 1, -128, 0, 0));
    ist("alt: zu kurz", !bericht(&m, "00 01", 1, 0, 0, 0));
    ist("Tablett", LIES(tablett) && m.at && !m.ids);
    ist("Tablett: Stelle", bericht(&m, "01 FF 7F 00 40 FF", 0x7FFF, 0x4000, -1, 1));
    ist("Funk", LIES(funk) && !m.at && m.ids);
    ist("Funk: Weg", bericht(&m, "02 02 00 FF 1F 00 01 00", -1, 1, 1, 2));
    ist("Funk: Tasten 9-16", bericht(&m, "02 00 FF 01 F8 7F 00 00", -2047, 2047, 0, 0));
    ist("Funk: Zusatztaste", !bericht(&m, "03 E9 00 00 00", 0, 0, 0, 0));
    ist("Funk: Tastatur", !bericht(&m, "01 FF", 0, 0, 0, 0));
    ist("fein", LIES(fein) && !m.at);
    ist("fein: Weg", bericht(&m, "04 00 80 FF 7F 81", -32768, 32767, -127, 4));
    ist("Joystick", !LIES(joy));
    for (n = 0; n <= sizeof funk; n++)  /* abgeschnitten */
        hid_parse(&m, &work, funk, (uint16_t)n);

    srand(1);
    for (i = 0; i < 400000; i++) {      /* verfaelscht */
        const unsigned w = (unsigned)rand() % 5;
        uint8_t *d = malloc(q[w].n), b[HR_MAX + 8];
        memcpy(d, q[w].d, q[w].n);
        for (k = (unsigned)rand() % 6; k--; )
            d[(unsigned)rand() % q[w].n] = (uint8_t)rand();
        for (k = 0; k < sizeof b; k++)
            b[k] = (uint8_t)rand();
        if (hid_parse(&m, &work, d, (uint16_t)q[w].n)) {
            treffer++;
            if (m.ids && rand() & 1)
                b[0] = m.f[HF_X].id;
            if (hid_report(&m, b, (uint16_t)((unsigned)rand() % sizeof b)) && m.at)
                ist("Stelle im Bild", m.x >= 0 && m.y >= 0);
        }
        free(d);
    }
    ist("Zufall trifft", treffer > 1000);
    tasten();
    stick();
    printf("HID/BOT: %s\n", bad ? "FEHLER" : "gut");
    return bad != 0;
}
