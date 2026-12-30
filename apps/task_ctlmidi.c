/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CTLMIDI - Bereich "MIDI-Mapper" der Systemsteuerung (6.8, 26.12.2026,
 * docs/MULTIMEDIA.md "MIDI-Mapper"), Aufteilung wie bei Windows 3.1:
 * Einstellungen (je Quellkanal Geraet, Zielkanal, Klangtabelle), Klang-
 * tabellen (Programm, Lautstaerke, Tastentabelle) und Tastentabellen.
 *
 * Alles steht in MIDIMAP.INI im Windows-Verzeichnis (Aufbau in
 * gui/midimap.c, das sie beim Oeffnen des Mappers liest). Hier liegt die
 * Datei ganz im Speicher; geaendert wird immer ein ganzer Abschnitt. Fehlt
 * sie, legt das Programm die mitgelieferten Einstellungen an.
 */
#include "fapi.h"
#include "atgui.h"
#include "../include/athelp.h"

static char line[300], tmp[300];
static BYTE tpl[2200];

#define CTL_SMALL
#include "ctl_util.c"
static short lb_cur(HWND h, short id)
{
    return (short)GuiSendDlgItemMessage(h, id, LB_GETCURSEL, 0, 0);
}
#define RB(x, y, w, id, st, t) DlgItem(&d, x, y, w, 11, id, BS_AUTORADIOBUTTON | (st), "BUTTON", t)

#define NNAME   32
#define FMAX    24000
#define NLIST   40                      /* Eintraege je Art               */
static char fb[FMAX + 2], sb[7200];     /* Datei, neuer Abschnitt         */
static WORD fl;
static char path[100];
static char names[3][NLIST][NNAME];
static short nn[3];
static char cur[NNAME];                 /* gewaehlte Einstellung          */
static short art;                       /* 0 Einstellung, 1 Klang, 2 Tasten */
static const char *const sec[3] = { "[Setup:", "[Patch:", "[Keys:" };
static const char *const what[3] = { "Einstellung", "Klangtabelle", "Tastentabelle" };
static const char title[] = "MIDI-Mapper";

static const char *const gm_name[128] = {
    "Acoustic Grand Piano", "Bright Acoustic Piano", "Electric Grand Piano",
    "Honky-tonk Piano", "Electric Piano 1", "Electric Piano 2",
    "Harpsichord", "Clavi", "Celesta",
    "Glockenspiel", "Music Box", "Vibraphone",
    "Marimba", "Xylophone", "Tubular Bells",
    "Dulcimer", "Drawbar Organ", "Percussive Organ",
    "Rock Organ", "Church Organ", "Reed Organ",
    "Accordion", "Harmonica", "Tango Accordion",
    "Nylon Guitar", "Steel Guitar", "Jazz Guitar",
    "Clean Guitar", "Muted Guitar", "Overdriven Guitar",
    "Distortion Guitar", "Guitar Harmonics", "Acoustic Bass",
    "Finger Bass", "Pick Bass", "Fretless Bass",
    "Slap Bass 1", "Slap Bass 2", "Synth Bass 1",
    "Synth Bass 2", "Violin", "Viola",
    "Cello", "Contrabass", "Tremolo Strings",
    "Pizzicato Strings", "Orchestral Harp", "Timpani",
    "Strings 1", "Strings 2", "Synth Strings 1",
    "Synth Strings 2", "Choir Aahs", "Voice Oohs",
    "Synth Voice", "Orchestra Hit", "Trumpet",
    "Trombone", "Tuba", "Muted Trumpet",
    "French Horn", "Brass Section", "Synth Brass 1",
    "Synth Brass 2", "Soprano Sax", "Alto Sax",
    "Tenor Sax", "Baritone Sax", "Oboe",
    "English Horn", "Bassoon", "Clarinet",
    "Piccolo", "Flute", "Recorder",
    "Pan Flute", "Blown Bottle", "Shakuhachi",
    "Whistle", "Ocarina", "Lead 1 (square)",
    "Lead 2 (sawtooth)", "Lead 3 (calliope)", "Lead 4 (chiff)",
    "Lead 5 (charang)", "Lead 6 (voice)", "Lead 7 (fifths)",
    "Lead 8 (bass+lead)", "Pad 1 (new age)", "Pad 2 (warm)",
    "Pad 3 (polysynth)", "Pad 4 (choir)", "Pad 5 (bowed)",
    "Pad 6 (metallic)", "Pad 7 (halo)", "Pad 8 (sweep)",
    "FX 1 (rain)", "FX 2 (soundtrack)", "FX 3 (crystal)",
    "FX 4 (atmosphere)", "FX 5 (brightness)", "FX 6 (goblins)",
    "FX 7 (echoes)", "FX 8 (sci-fi)", "Sitar",
    "Banjo", "Shamisen", "Koto",
    "Kalimba", "Bag Pipe", "Fiddle",
    "Shanai", "Tinkle Bell", "Agogo",
    "Steel Drums", "Woodblock", "Taiko Drum",
    "Melodic Tom", "Synth Drum", "Reverse Cymbal",
    "Guitar Fret Noise", "Breath Noise", "Seashore",
    "Bird Tweet", "Telephone Ring", "Helicopter",
    "Applause", "Gunshot",
};
static const char *const gm_drum[47] = {
    "Acoustic Bass Drum", "Bass Drum 1", "Side Stick",
    "Acoustic Snare", "Hand Clap", "Electric Snare",
    "Low Floor Tom", "Closed Hi-Hat", "High Floor Tom",
    "Pedal Hi-Hat", "Low Tom", "Open Hi-Hat",
    "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal 1",
    "High Tom", "Ride Cymbal 1", "Chinese Cymbal",
    "Ride Bell", "Tambourine", "Splash Cymbal",
    "Cowbell", "Crash Cymbal 2", "Vibraslap",
    "Ride Cymbal 2", "Hi Bongo", "Low Bongo",
    "Mute Hi Conga", "Open Hi Conga", "Low Conga",
    "High Timbale", "Low Timbale", "High Agogo",
    "Low Agogo", "Cabasa", "Maracas",
    "Short Whistle", "Long Whistle", "Short Guiro",
    "Long Guiro", "Claves", "Hi Wood Block",
    "Low Wood Block", "Mute Cuica", "Open Cuica",
    "Mute Triangle", "Open Triangle",
};
/* General MIDI -> Klaenge des Roland MT-32 (Klang 0-127), eigene Zuordnung */
static const BYTE mt32[128] = {
    0, 1, 2, 7, 3, 4, 16, 19, 22, 101, 101, 97, 104, 103, 102, 105,
    8, 9, 10, 12, 14, 15, 87, 15, 59, 60, 61, 62, 62, 62, 62, 62,
    64, 66, 67, 70, 68, 69, 28, 29, 52, 53, 54, 56, 50, 51, 57, 112,
    48, 49, 49, 50, 34, 34, 39, 122, 88, 90, 94, 89, 92, 95, 24, 25,
    78, 79, 80, 81, 84, 85, 86, 82, 74, 72, 76, 77, 110, 107, 108, 109,
    47, 44, 77, 111, 62, 34, 24, 28, 32, 38, 24, 34, 35, 33, 36, 36,
    41, 36, 35, 37, 32, 39, 43, 45, 63, 105, 105, 105, 104, 106, 52, 106,
    100, 101, 99, 120, 117, 113, 115, 119, 62, 111, 111, 124, 123, 126, 127, 114,
};

/* ---- MIDIMAP.INI im Speicher -------------------------------------------- */
static WORD nextl(WORD o)
{
    while (o < fl && fb[o] != '\n')
        o++;
    return o < fl ? o + 1 : fl;
}
static short head(WORD o, const char *a, const char *n)     /* Zeile = [a n]? */
{
    while (*a && o < fl && upc(fb[o]) == upc(*a))
        a++, o++;
    if (*a)
        return 0;
    if (!n)
        return 1;
    while (*n && o < fl && upc(fb[o]) == upc(*n))
        n++, o++;
    return !*n && o < fl && fb[o] == ']';
}
/* Abschnitt suchen: *s Kopfzeile, *e dahinter -> 1 */
static short find(short a, const char *n, WORD *s, WORD *e)
{
    WORD o;
    for (o = 0; o < fl; o = nextl(o))
        if (fb[o] == '[' && head(o, sec[a], n)) {
            *s = o;
            for (o = nextl(o); o < fl && fb[o] != '['; o = nextl(o))
                ;
            *e = o;
            return 1;
        }
    return 0;
}
static void cut(WORD s, WORD e)
{
    WORD k;
    for (k = 0; e + k < fl; k++)
        fb[s + k] = fb[e + k];
    fl = s + k;
}
static short add(const char *s)         /* anhaengen, 0 = voll            */
{
    while (*s) {
        if (fl >= FMAX)
            return 0;
        fb[fl++] = *s++;
    }
    return 1;
}
static void lists(void)
{
    WORD o, i, a;
    nn[0] = nn[1] = nn[2] = 0;
    for (o = 0; o < fl; o = nextl(o))
        for (a = 0; a < 3 && fb[o] == '['; a++)
            if (head(o, sec[a], 0) && nn[a] < NLIST) {
                char *d = names[a][nn[a]];
                WORD p = o + slen(sec[a]);
                for (i = 0; i < NNAME - 1 && p < fl && fb[p] != ']' && fb[p] != '\r'; i++)
                    d[i] = fb[p++];
                d[i] = 0;
                if (i)
                    nn[a]++;
            }
}
static short idx(short a, const char *n)
{
    short i;
    for (i = 0; i < nn[a]; i++)
        if (s_eq(names[a][i], n))
            return i;
    return -1;
}
/* Wert von "key=" im Abschnitt s..e nach out */
static short val(WORD s, WORD e, const char *key, char *out, short n)
{
    WORD o, k;
    out[0] = 0;
    for (o = s; o < e; o = nextl(o)) {
        for (k = 0; key[k] && o + k < e && upc(fb[o + k]) == upc(key[k]); k++)
            ;
        if (key[k] || fb[o + k] != '=')
            continue;
        for (o += k + 1; o < e && fb[o] != '\r' && fb[o] != '\n' && --n > 0; )
            *out++ = fb[o++];
        *out = 0;
        return 1;
    }
    return 0;
}
static void save(HWND h)
{
    WORD f, s, e, o, k;
    static const char *const kopf = "[MIDI Mapper]";
    for (o = 0; o < fl; o = nextl(o))           /* Hauptabschnitt neu, vorn */
        if (fb[o] == '[' && head(o, kopf, 0)) {
            s = o;
            for (o = nextl(o); o < fl && fb[o] != '['; o = nextl(o))
                ;
            e = o;
            cut(s, e);
            break;
        }
    scpy(line, kopf, sizeof(line));
    scat(line, "\r\nSetup=");
    scat(line, cur);
    scat(line, "\r\n");
    k = slen(line);
    GuiAnsiToOem(path, tmp);
    f = DosCreate(tmp);
    if (!FAPI_FAILED(f)) {
        o = DosWrite(f, line, k);
        s = DosWrite(f, fb, fl);
        if (!FAPI_FAILED(DosClose(f)) && o == k && s == fl)
            return;
    }
    GuiMessageBox(h, "MIDIMAP.INI l\xE4\xDFt sich nicht schreiben.", title,
                  MB_OK | MB_ICONEXCLAMATION);
}
/* Abschnitt a/n durch sb (Zeilen) ersetzen */
static short put(HWND h, short a, const char *n)
{
    WORD s, e, old = 0;
    if (find(a, n, &s, &e))
        old = e - s;
    if (fl - old + slen(sb) + 60 > FMAX || (!old && nn[a] == NLIST)) {
        GuiMessageBox(h, "MIDIMAP.INI ist voll.", title, MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    if (old)
        cut(s, e);
    if (fl && fb[fl - 1] != '\n')
        add("\r\n");
    add(sec[a]);
    add(n);
    add("]\r\n");
    add(sb);
    lists();
    save(h);
    return 1;
}
static char *sp;                        /* Zeilen in sb bauen             */
static void ps(const char *s) { while (*s) *sp++ = *s++; *sp = 0; }
static void pn(WORD v) { sp = num(sp, v); }

/* ---- mitgelieferte Einstellungen ----------------------------------------- */
static void preset(const char *n, const char *text, WORD port, WORD fm, short mt)
{
    WORD k;
    sp = sb;
    ps("Text="); ps(text); ps("\r\n");
    for (k = 0; k < 16; k++) {
        if (!((port | fm) & (1u << k)))
            continue;
        pn(k + 1);
        ps((port & (1u << k)) ? "=1," : "=2,");
        if (mt && !k)
            pn(9);                              /* Kanal 1 hoert er nicht */
        else if (fm != 0xFFFF && (fm & (1u << k)) && k == 15)
            pn(10);                             /* Schlagzeug auf 16      */
        else
            pn(k + 1);
        if (mt && k != 9)
            ps(",MT-32");
        ps("\r\n");
    }
    add(sec[0]); add(n); add("]\r\n"); add(sb);
}
static void defaults(void)
{
    WORD k;
    fl = 0;
    preset("Nur Anschlu\xDF", "Alle Kan\xE4le an den MIDI-Anschlu\xDF", 0xFFFF, 0, 0);
    preset("Nur FM-Synthese", "Alle Kan\xE4le an die FM-Synthese", 0, 0xFFFF, 0);
    preset("Erweitert", "Kanal 1 bis 10 an den MIDI-Anschlu\xDF", 0x03FF, 0, 0);
    preset("Basis", "Kanal 13 bis 16 an die FM-Synthese", 0, 0xF000, 0);
    preset("Beide", "1 bis 10 an den Anschlu\xDF, 13 bis 16 an FM", 0x03FF, 0xF000, 0);
    preset("MT-32", "Roland MT-32 am MIDI-Anschlu\xDF", 0x02FF, 0, 1);
    sp = sb;
    ps("Text=General MIDI -> Roland MT-32\r\n");
    for (k = 0; k < 128; k++) {
        pn(k); ps("="); pn(mt32[k]); ps(",100\r\n");
    }
    add(sec[1]); add("MT-32]\r\n"); add(sb);
}
static void load(void)
{
    WORD f, n, o;
    GuiGetWindowsDirectory(path, 80);
    n = slen(path);
    if (n && path[n - 1] != '\\')
        path[n++] = '\\';
    scpy(path + n, "MIDIMAP.INI", 16);
    GuiAnsiToOem(path, tmp);
    f = DosOpen(tmp);
    fl = 0;
    if (!FAPI_FAILED(f)) {
        n = DosRead(f, fb, FMAX);
        if (!FAPI_FAILED(n))
            fl = n;
        DosClose(f);
    }
    if (!fl)
        defaults();
    for (o = 0; o < fl; o = nextl(o))
        if (fb[o] == '[' && head(o, "[MIDI Mapper]", 0)) {
            for (n = nextl(o); n < fl && fb[n] != '['; n = nextl(n))
                ;
            val(nextl(o), n, "Setup", cur, sizeof(cur));
        }
    lists();
    if (idx(0, cur) < 0)
        cur[0] = 0;
}

/* ---- Bearbeiten ---------------------------------------------------------- */
static BYTE e_a[128], e_b[128], e_c[128];   /* Einstellung: Geraet, Kanal, Klang-
                                           tabelle + 1; Klang: Programm, Laut-
                                           staerke, Tastentabelle + 1; Tasten: Note */
static char e_name[NNAME], e_text[80];
static short e_i, e_lock;
static const char *const dev_t[3] = { "(aus)", "MIDI-Anschlu\xDF", "FM-Synthese" };
static const char *const note_t[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#",
                                        "A", "A#", "B" };

static short rd(const char **p)         /* Zahl, -1 = keine               */
{
    short v = 0;
    const char *s = *p;
    while (*s == ' ' || *s == ',')
        s++;
    if (*s < '0' || *s > '9')
        return -1;
    while (*s >= '0' && *s <= '9' && v < 1000)
        v = v * 10 + (*s++ - '0');
    *p = s;
    return v;
}
static void e_load(void)
{
    WORD s = 0, e = 0, i;
    short a, b, c;
    const char *p;
    static char v[80];
    for (i = 0; i < 128; i++) {
        e_a[i] = (BYTE)(art ? i : 0);
        e_b[i] = (BYTE)(art ? 100 : (i & 15) + 1);
        e_c[i] = 0;
    }
    e_text[0] = 0;
    if (!find(art, e_name, &s, &e))
        return;
    s = nextl(s);
    val(s, e, "Text", e_text, sizeof(e_text));
    for (; s < e; s = nextl(s)) {               /* "n=a,b,Name"           */
        for (i = 0; i < 79 && s + i < e && fb[s + i] != '\r' && fb[s + i] != '\n'; i++)
            v[i] = fb[s + i] == '=' ? ',' : fb[s + i];
        v[i] = 0;
        p = v;
        if ((a = rd(&p)) < 0 || (b = rd(&p)) < 0)
            continue;
        if (!art)
            a--;
        if (a < 0 || a > (art ? 127 : 15) || b > (art ? 127 : 2))
            continue;
        e_a[a] = (BYTE)b;
        if (art == 2)
            continue;
        c = rd(&p);
        if (c >= 0 && (art ? c <= 200 : c >= 1 && c <= 16))
            e_b[a] = (BYTE)c;
        while (*p == ',' || *p == ' ')
            p++;
        if (*p)
            e_c[a] = (BYTE)(idx(art + 1, p) + 1);
    }
}
static short e_save(HWND h)
{
    WORD i;
    sp = sb;
    ps("Text="); ps(e_text); ps("\r\n");
    for (i = 0; i < (WORD)(art ? 128 : 16); i++) {
        if (art ? e_a[i] == i && (art == 2 || (e_b[i] == 100 && !e_c[i])) : !e_a[i])
            continue;
        pn(art ? i : i + 1);
        ps("=");
        pn(e_a[i]);
        if (art < 2) {
            ps(",");
            pn(e_b[i]);
            if (e_c[i]) {
                ps(",");
                ps(names[art + 1][e_c[i] - 1]);
            }
        }
        ps("\r\n");
        if (sp > sb + sizeof(sb) - 60)
            break;
    }
    return put(h, art, e_name);
}
static char *e_row(short i)             /* Zeile der Liste                */
{
    char *p = line;
    p = num(p, art ? i : i + 1);
    *p++ = '\t';
    *p = 0;
    if (!art) {
        if (e_a[i]) {
            p = num(p, e_b[i]);
            *p++ = '\t';
            *p = 0;
            scat(line, dev_t[e_a[i]]);
            scat(line, "\t");
            if (e_c[i])
                scat(line, names[1][e_c[i] - 1]);
        } else {
            scat(line, "-\t");
            scat(line, dev_t[0]);
        }
    } else if (art == 1) {
        scat(line, gm_name[i]);
        scat(line, "\t");
        num(line + slen(line), e_a[i]);
        scat(line, "\t");
        num(line + slen(line), e_b[i]);
        scat(line, " %\t");
        if (e_c[i])
            scat(line, names[2][e_c[i] - 1]);
    } else {
        scat(line, note_t[i % 12]);
        num(line + slen(line), i / 12);
        scat(line, "\t");
        if (i >= 35 && i <= 81)
            scat(line, gm_drum[i - 35]);
        scat(line, "\t");
        num(line + slen(line), e_a[i]);
    }
    return line;
}
static void e_upd(HWND h)               /* Zeile e_i neu                  */
{
    HWND l = GuiGetDlgItem(h, 11);
    WORD top = (WORD)GuiSendMessage(l, LB_GETTOPINDEX, 0, 0);
    e_lock = 1;
    GuiSendMessage(l, LB_DELETESTRING, e_i, 0);
    GuiSendMessageStr(l, LB_INSERTSTRING, e_i, e_row(e_i));
    GuiSendMessage(l, LB_SETTOPINDEX, top, 0);
    GuiSendMessage(l, LB_SETCURSEL, e_i, 0);
    e_lock = 0;
}
static void e_en(HWND h)
{
    if (!art) {
        GuiEnableWindow(GuiGetDlgItem(h, 13), e_a[e_i] != 0);
        GuiEnableWindow(GuiGetDlgItem(h, 14), e_a[e_i] != 0);
    }
}
static void e_show(HWND h)              /* Felder zur gewaehlten Zeile    */
{
    e_lock = 1;
    if (!art) {
        cb_set(h, 12, e_a[e_i]);
        cb_set(h, 13, e_b[e_i] - 1);
    } else {
        num(tmp, e_a[e_i]);
        GuiSetDlgItemText(h, 12, tmp);
        if (art == 1) {
            num(tmp, e_b[e_i]);
            GuiSetDlgItemText(h, 13, tmp);
        }
    }
    if (art < 2)
        cb_set(h, 14, e_c[e_i]);
    e_en(h);
    e_lock = 0;
}
static WORD e_num(HWND h, short id, WORD max)
{
    WORD v;
    GuiGetDlgItemText(h, id, tmp, 8);
    v = atou(tmp);
    return v > max ? max : v;
}
static long d_edit(HWND h, WORD m, WORD wp, DWORD lp)
{
    static const int tabs[3][3] = { { 24, 52, 130 }, { 20, 120, 146 }, { 20, 48, 150 } };
    short i;
    BYTE v;
    if (m == WM_INITDIALOG) {
        HWND l = GuiGetDlgItem(h, 11);
        center(h);
        GuiSendMessageBuf(l, LB_SETTABSTOPS, 3, (void *)tabs[art], sizeof(tabs[art]), 0);
        for (i = 0; i < (art ? 128 : 16); i++)
            GuiSendMessageStr(l, LB_ADDSTRING, 0, e_row(i));
        GuiSetDlgItemText(h, 10, e_text);
        if (!art) {
            for (i = 0; i < 3; i++)
                cb_add(h, 12, dev_t[i]);
            for (i = 1; i <= 16; i++) {
                num(tmp, i);
                cb_add(h, 13, tmp);
            }
        }
        if (art < 2) {
            cb_add(h, 14, "(keine)");
            for (i = 0; i < nn[art + 1]; i++)
                cb_add(h, 14, names[art + 1][i]);
        }
        e_i = art == 2 ? 35 : 0;
        if (art == 2)
            GuiSendMessage(l, LB_SETTOPINDEX, 35, 0);
        GuiSendMessage(l, LB_SETCURSEL, e_i, 0);
        e_show(h);
        return 1;
    }
    if (m != WM_COMMAND || e_lock)
        return 0;
    switch (wp) {
    case 11:
        if (HIWORD(lp) == LBN_SELCHANGE && (i = lb_cur(h, 11)) >= 0) {
            e_i = i;
            e_show(h);
        }
        return 1;
    case 12:
        if (!art) {
            if (HIWORD(lp) != CBN_SELCHANGE)
                return 1;
            v = (BYTE)cb_cur(h, 12);
        } else {
            if (HIWORD(lp) != EN_CHANGE)
                return 1;
            v = (BYTE)e_num(h, 12, 127);
        }
        if (v != e_a[e_i]) {
            e_a[e_i] = v;
            e_upd(h);
            e_en(h);
        }
        return 1;
    case 13:
        if (HIWORD(lp) != (art ? EN_CHANGE : CBN_SELCHANGE))
            return 1;
        v = (BYTE)(art ? e_num(h, 13, 200) : (WORD)cb_cur(h, 13) + 1);
        if (v != e_b[e_i]) {
            e_b[e_i] = v;
            e_upd(h);
        }
        return 1;
    case 14:
        if (HIWORD(lp) == CBN_SELCHANGE) {
            e_c[e_i] = (BYTE)cb_cur(h, 14);
            e_upd(h);
        }
        return 1;
    case IDOK:
        GuiGetDlgItemText(h, 10, e_text, sizeof(e_text));
        if (!e_save(h))
            return 1;
        /* weiter */
    case IDCANCEL:
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
static short edit(HWND own)
{
    struct dlgb d;
    e_load();
    scpy(tmp, what[art], 40);
    scat(tmp, " - ");
    scat(tmp, e_name);
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 20, 10, 250, 190, tmp);
    LBL(8, 8, 52, "&Beschreibung:");
    DlgItem(&d, 62, 6, 180, 12, 10, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
    LBL(8, 24, 26, !art ? "Kanal" : "Nr.");
    if (!art) {
        LBL(34, 24, 26, "nach");
        LBL(62, 24, 60, "Ger\xE4t");
        LBL(140, 24, 80, "Klangtabelle");
    } else if (art == 1) {
        LBL(30, 24, 90, "Klang (General MIDI)");
        LBL(130, 24, 24, "nach");
        LBL(156, 24, 30, "Lautst.");
        LBL(188, 24, 54, "Tastentabelle");
    } else {
        LBL(30, 24, 26, "Note");
        LBL(58, 24, 90, "Schlagzeug");
        LBL(160, 24, 60, "nach Taste");
    }
    DlgItem(&d, 8, 35, 234, 100, 11, LBS_NOTIFY | LBS_USETABSTOPS | WS_BORDER | WS_VSCROLL |
            WS_TABSTOP, "LISTBOX", "");
    if (!art) {
        LBL(8, 142, 28, "&Ger\xE4t:");
        DlgItem(&d, 36, 140, 72, 60, 12, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                "COMBOBOX", "");
        LBL(113, 142, 20, "&nach:");
        DlgItem(&d, 134, 140, 28, 70, 13, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                "COMBOBOX", "");
        LBL(166, 142, 22, "&Klang:");
    } else {
        LBL(8, 142, 46, art == 1 ? "&nach Klang:" : "&nach Taste:");
        DlgItem(&d, 54, 140, 24, 12, 12, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", "");
        if (art == 1) {
            LBL(84, 142, 46, "&Lautst. in %:");
            DlgItem(&d, 130, 140, 24, 12, 13, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP,
                    "EDIT", "");
            LBL(160, 142, 26, "&Tasten:");
        }
    }
    if (art < 2)
        DlgItem(&d, 188, 140, 54, 60, 14, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                "COMBOBOX", "");
    okcancel(&d, 168, 250);
    return GuiDialogBox(tpl, d.n, own, d_edit, 0) == IDOK;
}

/* ---- Hauptdialog --------------------------------------------------------- */
static void m_text(HWND h)
{
    short i = cb_cur(h, 10);
    WORD s, e;
    line[0] = 0;
    if (!art)
        i--;
    if (i >= 0 && find(art, names[art][i], &s, &e))
        val(nextl(s), e, "Text", line, 80);
    else if (!art)
        scpy(line, "Alles an das erste vorhandene Ger\xE4t, unver\xE4ndert", 80);
    GuiSetDlgItemText(h, 11, line);
    GuiEnableWindow(GuiGetDlgItem(h, 12), i >= 0);
    GuiEnableWindow(GuiGetDlgItem(h, 14), i >= 0);
}
static void m_fill(HWND h, const char *n)
{
    short i, k = 0;
    GuiSendDlgItemMessage(h, 10, CB_RESETCONTENT, 0, 0);
    if (!art)
        cb_add(h, 10, "(automatisch)");
    for (i = 0; i < nn[art]; i++) {
        cb_add(h, 10, names[art][i]);
        if (n && s_eq(n, names[art][i]))
            k = i + !art;
    }
    cb_set(h, 10, k);
    m_text(h);
}
static short used(const char *n)        /* benutzt eine andere Tabelle sie? */
{
    WORD o, k;
    short l = slen(n);
    for (o = 0; o < fl; o = nextl(o)) {
        if (fb[o] < '0' || fb[o] > '9')
            continue;
        for (k = o; k < fl && fb[k] != '\r' && fb[k] != '\n'; k++)
            ;
        if (k - o > (WORD)l && fb[k - l - 1] == ',') {
            short i;
            for (i = 0; i < l && upc(fb[k - l + i]) == upc(n[i]); i++)
                ;
            if (i == l)
                return 1;
        }
    }
    return 0;
}
static long d_main(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    WORD s, e;
    static char nm[NNAME];
    if (m == WM_INITDIALOG) {
        center(h);
        GuiCheckDlgButton(h, 20, 1);
        m_fill(h, cur);
        return 1;
    }
    if (m != WM_COMMAND)
        return 0;
    i = cb_cur(h, 10) - !art;
    switch (wp) {
    case 20: case 21: case 22:
        if (art != (short)wp - 20) {
            art = (short)wp - 20;
            m_fill(h, art ? 0 : cur);
        }
        return 1;
    case 10:
        if (HIWORD(lp) == CBN_SELCHANGE) {
            if (!art) {                         /* gilt gleich            */
                scpy(cur, i >= 0 ? names[0][i] : "", NNAME);
                save(h);
            }
            m_text(h);
        }
        return 1;
    case 12:
        if (i >= 0) {
            scpy(e_name, names[art][i], NNAME);
            if (edit(h))
                m_fill(h, e_name);
        }
        return 1;
    case 13:
        nm[0] = 0;
        if (!GuiInputBox(h, "Neu", "&Name:", nm, NNAME) || !nm[0])
            return 1;
        for (i = 0; nm[i]; i++)
            if (nm[i] == ']' || nm[i] == '[' || nm[i] == ',' || nm[i] == '=')
                nm[i] = '-';
        if (nm[0] >= '0' && nm[0] <= '9') {     /* "3=1,2,5": keine Zahl  */
            GuiMessageBox(h, "Der Name darf nicht mit einer Ziffer beginnen.", title,
                          MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        if (idx(art, nm) >= 0) {
            GuiMessageBox(h, "Den Namen gibt es schon.", title, MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        scpy(e_name, nm, NNAME);
        if (edit(h)) {
            if (!art) {
                scpy(cur, e_name, NNAME);
                save(h);
            }
            m_fill(h, e_name);
        }
        return 1;
    case 14:
        if (i < 0)
            return 1;
        scpy(nm, names[art][i], NNAME);
        if (art && used(nm)) {
            GuiMessageBox(h, "Diese Tabelle wird noch benutzt.", title,
                          MB_OK | MB_ICONEXCLAMATION);
            return 1;
        }
        scpy(line, nm, NNAME);
        scat(line, " l\xF6schen?");
        if (GuiMessageBox(h, line, title, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return 1;
        if (find(art, nm, &s, &e))
            cut(s, e);
        lists();
        if (!art)
            cur[0] = 0;
        save(h);
        m_fill(h, 0);
        return 1;
    case IDOK:
    case IDCANCEL:
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}

void main(void)
{
    struct dlgb d;
    if (!GuiInit("CTLMIDI")) {
        puts("CTLMIDI l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    load();
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU, 30, 30, 270, 106, title);
    RB(8, 8, 68, 20, WS_GROUP | WS_TABSTOP, "&Einstellungen");
    RB(80, 8, 68, 21, 0, "&Klangtabellen");
    RB(152, 8, 74, 22, 0, "&Tastentabellen");
    DlgItem(&d, 8, 30, 50, 10, 0xFFFF, SS_LEFT | WS_GROUP, "STATIC", "&Name:");
    DlgItem(&d, 60, 28, 202, 80, 10, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, "COMBOBOX", "");
    LBL(8, 50, 50, "Beschreibung:");
    DlgItem(&d, 60, 50, 202, 20, 11, SS_LEFT, "STATIC", "");
    DlgItem(&d, 8, 82, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    DlgItem(&d, 62, 82, 54, 14, 12, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Bearbeiten...");
    DlgItem(&d, 120, 82, 50, 14, 13, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Anlegen...");
    DlgItem(&d, 174, 82, 50, 14, 14, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&L\xF6schen");
    DlgItem(&d, 228, 82, 34, 14, GUI_IDHELP, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Hilfe");
    GuiHelpKey(HLP_CTLMIDI);
    GuiDialogBox(tpl, d.n, 0, d_main, 0);
    GuiTerm();
    DosExit(0);
}
