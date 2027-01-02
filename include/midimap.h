/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * midimap.h - MIDI-Mapper (docs/MULTIMEDIA.md "MIDI-Mapper"): MIDIMAP.INI
 * auswerten (MIDIMAP_READ) und Nachrichten umsetzen (MIDIMAP_OUT). Dieselbe
 * Quelle fuer die Oberflaeche (gui/midimap.c, gui/mmmidi.c) und die Medien-
 * Bibliothek (apps/medmidi.c). Die Datei steht im Windows-Verzeichnis,
 * geschrieben von CTLMIDI.EXE (Systemsteuerung):
 *
 *   [MIDI Mapper]
 *   Setup=Name                      leer oder fehlt = erstes Geraet, direkt
 *   [Setup:Name]
 *   k=Geraet,Zielkanal[,Klangtabelle]    k = 1-16, Geraet 1 = Anschluss,
 *                                   2 = FM; fehlt die Zeile, ist er stumm
 *   [Patch:Name]
 *   p=Programm,Lautstaerke%[,Tastentabelle]      p = 0-127
 *   [Keys:Name]
 *   n=Note                          n = 0-127
 *
 * Fehlende Zeilen in den Tabellen heissen "unveraendert".
 */
#ifndef MIDIMAP_H
#define MIDIMAP_H
#define MM_NAME 32
#define MM_NPM  8                       /* Klangtabellen je Einstellung  */
#define MM_NKM  8                       /* Tastentabellen je Einstellung */
struct midimap {
    unsigned char used;                  /* 1 Anschluss | 2 FM            */
    unsigned char npm, nkm;
    unsigned char dev[16], ch[16], pm[16];       /* je Quellkanal; pm FFh = keine */
    unsigned char cvol[16], cprog[16];   /* Stand des Programms           */
    unsigned char avol[16];              /* Lautstaerke des Klangs, gilt  */
    char pn[MM_NPM][MM_NAME], kn[MM_NKM][MM_NAME];
    unsigned char prog[MM_NPM][128], vol[MM_NPM][128], key[MM_NPM][128];
    unsigned char km[MM_NKM][128];
    char tmp[MM_NAME];
    char path[128];
};
#endif

#ifdef MIDIMAP_READ
#define MIDIMAP_MAX 0x8000U             /* so viel der Datei zaehlt          */
/* b = Segment mit der Datei, dahinter eine 0; *m genullt. 0 = keine
   Einstellung, dann geht alles direkt an das erste Geraet */
#ifndef MIDIMAP_STR                      /* Programme: nah                    */
#define MIDIMAP_STR __far
#endif
#ifdef FAPI32                            /* 7.x: "Segment" = lineare Adresse    */
#define MM_SEG unsigned
#else
#define MM_SEG unsigned short
#endif
#define MM_SC(b, o) (((const char __far *)MK_FP(b, 0))[o])

static char mm_up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Zahl ab *o, davor Leerzeichen und ein Komma; -1 = keine */
static short mm_num(MM_SEG b, unsigned short __far *o)
{
    unsigned short i = *o, v = 0;
    char c;
    while ((c = MM_SC(b, i)) == ' ' || c == ',' || c == '=')
        i++;
    if (c < '0' || c > '9')
        return -1;
    while ((c = MM_SC(b, i)) >= '0' && c <= '9' && v < 1000)
        v = v * 10 + (c - '0'), i++;
    *o = i;
    return (short)v;
}
static unsigned short mm_line(MM_SEG b, unsigned short o)
{
    while (MM_SC(b, o) && MM_SC(b, o) != '\n')
        o++;
    return MM_SC(b, o) ? o + 1 : o;
}
/* Abschnitt "[art:name]" -> erste Zeile dahinter, 0 = fehlt */
static unsigned short mm_sect(MM_SEG b, const char __far *art, const char __far *name)
{
    unsigned short o, i, k;
    for (o = 0; MM_SC(b, o); o = mm_line(b, o)) {
        if (MM_SC(b, o) != '[')
            continue;
        i = o + 1;
        for (k = 0; art[k] && mm_up(MM_SC(b, i)) == mm_up(art[k]); k++, i++)
            ;
        if (art[k])
            continue;
        for (k = 0; name[k] && mm_up(MM_SC(b, i)) == mm_up(name[k]); k++, i++)
            ;
        if (!name[k] && MM_SC(b, i) == ']')
            return mm_line(b, o);
    }
    return 0;
}
/* Rest der Zeile als Name */
static void mm_text(MM_SEG b, unsigned short o, char __far *d)
{
    unsigned short n = 0;
    while (MM_SC(b, o) == ' ' || MM_SC(b, o) == ',')
        o++;
    while (MM_SC(b, o) && MM_SC(b, o) != '\r' && MM_SC(b, o) != '\n' && n < MM_NAME - 1)
        d[n++] = MM_SC(b, o++);
    while (n && d[n - 1] == ' ')
        n--;
    d[n] = 0;
}
/* Name in der Liste (neu eintragen) -> Nummer, FFh = leer oder voll */
static unsigned char mm_want(char __far *list, unsigned char __far *cnt, unsigned char max, const char __far *name)
{
    unsigned char i;
    unsigned short k;
    if (!name[0])
        return 0xFF;
    for (i = 0; i < *cnt; i++) {
        char __far *p = list + i * MM_NAME;
        for (k = 0; p[k] && mm_up(p[k]) == mm_up(name[k]); k++)
            ;
        if (p[k] == name[k])
            return i;
    }
    if (i == max)
        return 0xFF;
    for (k = 0; k < MM_NAME - 1 && name[k]; k++)
        list[i * MM_NAME + k] = name[k];
    list[i * MM_NAME + k] = 0;
    return (*cnt)++;
}

static const char MIDIMAP_STR mm_s_main[] = "MIDI Mapper";
static const char MIDIMAP_STR mm_s_set[] = "Setup:";
static const char MIDIMAP_STR mm_s_key[] = "Setup=";
static const char MIDIMAP_STR mm_s_pat[] = "Patch:";
static const char MIDIMAP_STR mm_s_kys[] = "Keys:";
static const char MIDIMAP_STR mm_s_nul[] = "";

static int mm_build(struct midimap __far *m, MM_SEG b)
{
    unsigned short o, k, i;
    short v, w, x;
    unsigned char n;
    if ((o = mm_sect(b, mm_s_main, mm_s_nul)) == 0)
        return 0;
    for (; MM_SC(b, o) && MM_SC(b, o) != '['; o = mm_line(b, o)) {
        for (k = 0; mm_s_key[k] && mm_up(MM_SC(b, o + k)) == mm_up(mm_s_key[k]); k++)
            ;
        if (!mm_s_key[k]) {
            mm_text(b, o + k, m->tmp);
            break;
        }
    }
    if (!m->tmp[0] || (o = mm_sect(b, mm_s_set, m->tmp)) == 0)
        return 0;
    for (k = 0; k < 16; k++) {
        m->pm[k] = 0xFF;
        m->cvol[k] = m->avol[k] = 100;
    }
    for (; MM_SC(b, o) && MM_SC(b, o) != '['; o = mm_line(b, o)) {
        i = o;
        if ((v = mm_num(b, &i)) < 1 || v > 16 || (w = mm_num(b, &i)) < 1 || w > 2 ||
            (x = mm_num(b, &i)) < 1 || x > 16)
            continue;
        v--;
        m->dev[v] = (unsigned char)w;
        m->ch[v] = (unsigned char)(x - 1);
        m->used |= (unsigned char)w;
        mm_text(b, i, m->tmp);
        m->pm[v] = mm_want(m->pn[0], &m->npm, MM_NPM, m->tmp);
    }
    for (n = 0; n < m->npm; n++) {
        for (k = 0; k < 128; k++) {
            m->prog[n][k] = (unsigned char)k;
            m->vol[n][k] = 100;
            m->key[n][k] = 0xFF;
        }
        if ((o = mm_sect(b, mm_s_pat, m->pn[n])) == 0)
            continue;
        for (; MM_SC(b, o) && MM_SC(b, o) != '['; o = mm_line(b, o)) {
            i = o;
            if ((v = mm_num(b, &i)) < 0 || v > 127 || (w = mm_num(b, &i)) < 0 || w > 127)
                continue;
            m->prog[n][v] = (unsigned char)w;
            if ((w = mm_num(b, &i)) >= 0)
                m->vol[n][v] = (unsigned char)(w > 200 ? 200 : w);
            mm_text(b, i, m->tmp);
            m->key[n][v] = mm_want(m->kn[0], &m->nkm, MM_NKM, m->tmp);
        }
    }
    for (n = 0; n < m->nkm; n++) {
        for (k = 0; k < 128; k++)
            m->km[n][k] = (unsigned char)k;
        if ((o = mm_sect(b, mm_s_kys, m->kn[n])) == 0)
            continue;
        for (; MM_SC(b, o) && MM_SC(b, o) != '['; o = mm_line(b, o)) {
            i = o;
            if ((v = mm_num(b, &i)) >= 0 && v < 128 && (w = mm_num(b, &i)) >= 0 && w < 128)
                m->km[n][v] = (unsigned char)w;
        }
    }
    return m->used != 0;
}
#endif

#ifdef MIDIMAP_OUT                      /* (Geraet, Status, d1, d2); dazu
                                           MIDIMAP_HAVE = Geraete, 1 | 2     */
static unsigned char mm_scale(unsigned char v, unsigned char pct)
{
    unsigned short w = (unsigned short)v * pct / 100;
    return (unsigned char)(w > 127 ? 127 : w);
}
static void mm_play(struct midimap __far *m, unsigned char st, unsigned char d1, unsigned char d2)
{
    unsigned char c = st & 15, k = m->dev[c], pm = m->pm[c], to, p, km;
    if (!(k & MIDIMAP_HAVE))            /* Kanal aus, Geraet fehlt       */
        return;
    to = m->ch[c];
    d1 &= 127;
    st &= 0xF0;
    if (pm != 0xFF) {
        p = m->cprog[c];
        if (st == 0xC0) {
            km = m->key[pm][p];
            m->cprog[c] = p = d1;
            if (km != m->key[pm][p])   /* andere Tasten: nichts haengt  */
                MIDIMAP_OUT(k, (unsigned char)(0xB0 | to), 123, 0);
            MIDIMAP_OUT(k, (unsigned char)(0xC0 | to), m->prog[pm][p], 0);
            if (m->vol[pm][p] != m->avol[c]) {
                m->avol[c] = m->vol[pm][p];
                MIDIMAP_OUT(k, (unsigned char)(0xB0 | to), 7, mm_scale(m->cvol[c], m->avol[c]));
            }
            return;
        }
        if (st == 0xB0 && d1 == 7) {
            m->cvol[c] = d2;
            d2 = mm_scale(d2, m->vol[pm][p]);
        } else if (st <= 0xA0 && (km = m->key[pm][p]) != 0xFF)
            d1 = m->km[km][d1];
    }
    MIDIMAP_OUT(k, (unsigned char)(st | to), d1, d2);
}
#endif
