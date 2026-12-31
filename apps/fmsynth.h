/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * fmsynth.h - MIDI auf dem OPL: 16 Klangfamilien nach General MIDI (Programm /
 * 8), ein kleines Schlagzeug auf Kanal 10, 9 (OPL2) oder 18 Stimmen (OPL3),
 * die aelteste wird abgeloest. Zum Einbinden, fuer PLAY (midiplay.h) und die
 * Medien-Bibliothek (medmidi.c), in der 7.x fuer kernel7/gui/midi.c; die
 * Oberflaeche der 6.x hat fuer Win16-Programme dieselben Klaenge in
 * gui/mmmidi.c.
 */
#ifndef FMSYNTH_H
#define FMSYNTH_H

#ifdef FAPI32
#define mul16(a, b)     ((unsigned long)(a) * (b))
#else
unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul dx" __parm [__ax] [__dx] __value [__dx __ax];
#endif

/* ---- OPL ------------------------------------------------------------ */
static struct fapi_fmreg fmq[128];
static unsigned fmn, opl3;

static void fm(unsigned reg, unsigned val)
{
    fmq[fmn].reg = reg;
    fmq[fmn].val = (unsigned char)val;
    if (++fmn == 128) {
        FmWrite(fmq, fmn);
        fmn = 0;
    }
}

static void fm_flush(void)
{
    if (fmn)
        FmWrite(fmq, fmn);
    fmn = 0;
}

/* F-Nummer | Block << 10 je MIDI-Note */
static const unsigned fnum[128] = {
    0x00AC, 0x00B7, 0x00C2, 0x00CD, 0x00D9, 0x00E6, 0x00F4, 0x0102,
    0x0112, 0x0122, 0x0133, 0x0146, 0x0159, 0x016D, 0x0183, 0x019A,
    0x01B3, 0x01CC, 0x01E8, 0x0205, 0x0223, 0x0244, 0x0267, 0x028B,
    0x02B2, 0x02DB, 0x0306, 0x0334, 0x0365, 0x0399, 0x03CF, 0x0605,
    0x0623, 0x0644, 0x0667, 0x068B, 0x06B2, 0x06DB, 0x0706, 0x0734,
    0x0765, 0x0799, 0x07CF, 0x0A05, 0x0A23, 0x0A44, 0x0A67, 0x0A8B,
    0x0AB2, 0x0ADB, 0x0B06, 0x0B34, 0x0B65, 0x0B99, 0x0BCF, 0x0E05,
    0x0E23, 0x0E44, 0x0E67, 0x0E8B, 0x0EB2, 0x0EDB, 0x0F06, 0x0F34,
    0x0F65, 0x0F99, 0x0FCF, 0x1205, 0x1223, 0x1244, 0x1267, 0x128B,
    0x12B2, 0x12DB, 0x1306, 0x1334, 0x1365, 0x1399, 0x13CF, 0x1605,
    0x1623, 0x1644, 0x1667, 0x168B, 0x16B2, 0x16DB, 0x1706, 0x1734,
    0x1765, 0x1799, 0x17CF, 0x1A05, 0x1A23, 0x1A44, 0x1A67, 0x1A8B,
    0x1AB2, 0x1ADB, 0x1B06, 0x1B34, 0x1B65, 0x1B99, 0x1BCF, 0x1E05,
    0x1E23, 0x1E44, 0x1E67, 0x1E8B, 0x1EB2, 0x1EDB, 0x1F06, 0x1F34,
    0x1F65, 0x1F99, 0x1FCF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF,
    0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF
};

/* eigene FM-Instrumente (2 Operatoren): Modulator/Traeger fuer 20h
   (AM/VIB/EG/KSR/MULT), 40h (KSL/TL), 60h (AR/DR), 80h (SL/RR), E0h
   (Welle), dazu C0h (Rueckkopplung << 1 | Verbindung) */
struct patch {
    unsigned char m20, c20, m40, c40, m60, c60, m80, c80, me0, ce0, c0;
};
static const struct patch fam[16] = {
    { 0x01, 0x01, 0x1C, 0x00, 0xF3, 0xF2, 0x34, 0x45, 0, 0, 0x0A },   /* Klavier    */
    { 0x07, 0x01, 0x22, 0x00, 0xF5, 0xF5, 0x25, 0x35, 0, 0, 0x06 },   /* Glocken    */
    { 0x21, 0x21, 0x14, 0x00, 0xF0, 0xF0, 0x06, 0x06, 0, 0, 0x01 },   /* Orgel      */
    { 0x01, 0x01, 0x1A, 0x00, 0xF4, 0xF3, 0x55, 0x46, 1, 0, 0x0C },   /* Gitarre    */
    { 0x01, 0x01, 0x14, 0x00, 0xF5, 0xF4, 0x45, 0x65, 0, 0, 0x0A },   /* Bass       */
    { 0x21, 0x21, 0x1E, 0x00, 0x71, 0x61, 0x14, 0x15, 0, 0, 0x0E },   /* Streicher  */
    { 0x22, 0x21, 0x1C, 0x00, 0x61, 0x52, 0x14, 0x16, 0, 0, 0x0C },   /* Ensemble   */
    { 0x21, 0x21, 0x16, 0x00, 0x91, 0x81, 0x13, 0x16, 0, 0, 0x0C },   /* Blech      */
    { 0x22, 0x21, 0x18, 0x00, 0x82, 0x71, 0x15, 0x16, 1, 0, 0x0E },   /* Rohrblatt  */
    { 0x22, 0x21, 0x2A, 0x00, 0x82, 0x71, 0x08, 0x07, 0, 0, 0x0E },   /* Floete     */
    { 0x21, 0x21, 0x10, 0x00, 0xF1, 0xF1, 0x05, 0x07, 2, 0, 0x0E },   /* Synth-Lead */
    { 0x21, 0x22, 0x1C, 0x00, 0x41, 0x31, 0x23, 0x24, 0, 0, 0x0C },   /* Synth-Pad  */
    { 0x23, 0x21, 0x1A, 0x00, 0x51, 0x41, 0x25, 0x26, 1, 1, 0x0E },   /* Effekte    */
    { 0x01, 0x03, 0x18, 0x00, 0xF4, 0xF3, 0x45, 0x56, 1, 0, 0x0C },   /* Ethno      */
    { 0x00, 0x01, 0x10, 0x00, 0xF6, 0xF5, 0x58, 0x47, 0, 0, 0x08 },   /* Pauke usw. */
    { 0x0E, 0x01, 0x10, 0x00, 0xF4, 0xF4, 0x36, 0x47, 3, 0, 0x0E }    /* Geraeusche */
};
static const struct patch drum[5] = {
    { 0x00, 0x00, 0x0B, 0x00, 0xF8, 0xF6, 0x67, 0x67, 0, 0, 0x08 },   /* Bassdrum   */
    { 0x0F, 0x01, 0x00, 0x00, 0xF8, 0xF8, 0x87, 0x78, 0, 0, 0x0E },   /* Snare      */
    { 0x0F, 0x0F, 0x00, 0x08, 0xFA, 0xFA, 0xA9, 0xAA, 0, 0, 0x0E },   /* Hi-Hat     */
    { 0x01, 0x01, 0x0E, 0x00, 0xF8, 0xF6, 0x56, 0x56, 0, 0, 0x08 },   /* Tom        */
    { 0x0E, 0x0F, 0x00, 0x04, 0xF2, 0xF2, 0x63, 0x64, 0, 0, 0x0E }    /* Becken     */
};

static const unsigned char opoff[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };

static struct voice {
    unsigned char on, ch, note;
    unsigned age;
} vc[18];
static unsigned nvc, age_ctr;
static unsigned char prog[16], vol[16];

static void voice_off(unsigned v)
{
    unsigned b = v >= 9 ? 0x100 : 0, c = v % 9;
    unsigned f = fnum[vc[v].note];
    fm(b | (0xB0 + c), (f >> 8) & 0x1F);    /* Taste los, Tonhoehe bleibt */
    vc[v].on = 0;
}

static void note_on(unsigned ch, unsigned note, unsigned vel)
{
    const struct patch *p;
    unsigned v, best = 0, b, c, o, att, f, n = note;

    if (ch == 9) {                      /* Schlagzeug: fester Klang       */
        if (note == 35 || note == 36)       p = &drum[0], n = 36;
        else if (note >= 37 && note <= 40)  p = &drum[1], n = 60;
        else if (note == 42 || note == 44 || note == 46) p = &drum[2], n = 84;
        else if (note == 49 || note == 51 || note == 52 || note == 53 ||
                 note == 55 || note == 57 || note == 59) p = &drum[4], n = 90;
        else                                 p = &drum[3];
    } else
        p = &fam[prog[ch] >> 3];
    for (v = 0; v < nvc; v++)           /* frei, sonst die aelteste       */
        if (!vc[v].on)
            break;
    if (v == nvc) {
        for (v = 1; v < nvc; v++)
            if ((unsigned)(age_ctr - vc[v].age) > (unsigned)(age_ctr - vc[best].age))
                best = v;
        v = best;
        voice_off(v);
    }
    b = v >= 9 ? 0x100 : 0;
    c = v % 9;
    o = opoff[c];
    /* Lautstaerke: Anschlag * Kanal -> Daempfung des Traegers */
    att = (127 - (unsigned)(mul16(vel, vol[ch]) >> 7)) >> 2;
    fm(b | (0x20 + o), p->m20);
    fm(b | (0x23 + o), p->c20);
    fm(b | (0x40 + o), (p->c0 & 1) ? ((p->m40 & 0x3F) + att > 63 ? 63 : p->m40 + att) : p->m40);
    fm(b | (0x43 + o), (p->c40 & 0x3F) + att > 63 ? 63 | (p->c40 & 0xC0) : p->c40 + att);
    fm(b | (0x60 + o), p->m60);
    fm(b | (0x63 + o), p->c60);
    fm(b | (0x80 + o), p->m80);
    fm(b | (0x83 + o), p->c80);
    fm(b | (0xE0 + o), p->me0);
    fm(b | (0xE3 + o), p->ce0);
    fm(b | (0xC0 + c), p->c0 | (opl3 ? 0x30 : 0));
    f = fnum[n & 127];
    fm(b | (0xA0 + c), f & 0xFF);
    fm(b | (0xB0 + c), 0x20 | ((f >> 8) & 0x1F));
    vc[v].on = 1;
    vc[v].ch = (unsigned char)ch;
    vc[v].note = (unsigned char)n;
    vc[v].age = ++age_ctr;
}

static void note_off(unsigned ch, unsigned note)
{
    unsigned v;
    if (ch == 9)
        return;                         /* Schlagzeug klingt aus          */
    for (v = 0; v < nvc; v++)
        if (vc[v].on && vc[v].ch == ch && vc[v].note == note) {
            voice_off(v);
            return;
        }
}

static void all_off(unsigned ch)
{
    unsigned v;
    for (v = 0; v < nvc; v++)
        if (vc[v].on && (ch == 0xFF || vc[v].ch == ch))
            voice_off(v);
}

/* MIDI-Nachricht an die FM-Stimmen (kernel7/gui/midi.c verteilt selbst) */
#ifndef FM_NO_MSG
static void fm_msg(unsigned char st, unsigned char d1, unsigned char d2)
{
    unsigned ch = st & 15;
    d1 &= 127;
    d2 &= 127;
    switch (st & 0xF0) {
    case 0x90:
        if (d2) {
            note_on(ch, d1, d2);
            break;
        }
        /* Anschlag 0 = loslassen */
    case 0x80:
        note_off(ch, d1);
        break;
    case 0xB0:
        if (d1 == 7)
            vol[ch] = d2;
        else if (d1 == 121)
            vol[ch] = 100;
        else if (d1 >= 120)
            all_off(ch);
        break;
    case 0xC0:
        prog[ch] = d1;
        break;
    }
}
#endif

/* nach FmOpen. use3: OPL3-Betrieb einschalten (MIDI, 18 Stimmen). IMF-Musik ist
   fuer den OPL2 geschrieben: im OPL3-Betrieb waeren ihre Kanaele stumm, weil
   sie in C0h die Ausgaenge links/rechts (Bits 4-5) nicht setzt - dafuer
   bleibt ein OPL3 im OPL2-Betrieb */
static void fm_setup(int use3)
{
    unsigned k;
    opl3 = use3 && (AudCaps() & AUDCAP_OPL3) != 0;
    nvc = opl3 ? 18 : 9;
    if (opl3)
        fm(0x105, 1);                   /* OPL3-Betrieb: 18 Stimmen       */
    fm(0x01, 0x20);                     /* Wellenformen erlaubt (OPL2)    */
    for (k = 0; k < 18; k++)
        vc[k].on = 0;
    for (k = 0; k < 16; k++) {
        prog[k] = 0;
        vol[k] = 100;
    }
}
#endif
