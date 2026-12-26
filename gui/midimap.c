/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: Einstellung des MIDI-Mappers lesen (6.8,
 * docs/MULTIMEDIA.md "MIDI-Mapper"). Sie steht in MIDIMAP.INI im Windows-
 * Verzeichnis, geschrieben von CTLMIDI.EXE (Systemsteuerung):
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
 * Fehlende Zeilen in den Tabellen heissen "unveraendert". Gelesen wird beim
 * Oeffnen des Mappers in einem Rutsch (hoechstens 32 KB), die Tabellen
 * liegen danach fertig in einem Segment.
 */
#include "mm.h"
#include "midimap.h"

#define MMAX    0x8000U
#define SC(b, o) (((const char FAR *)MKFP(b, 0))[o])

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Zahl ab *o, davor Leerzeichen und ein Komma; -1 = keine */
static short rdnum(WORD b, WORD FAR *o)
{
    WORD i = *o, v = 0;
    char c;
    while ((c = SC(b, i)) == ' ' || c == ',' || c == '=')
        i++;
    if (c < '0' || c > '9')
        return -1;
    while ((c = SC(b, i)) >= '0' && c <= '9' && v < 1000)
        v = v * 10 + (c - '0'), i++;
    *o = i;
    return (short)v;
}
static WORD nextline(WORD b, WORD o)
{
    while (SC(b, o) && SC(b, o) != '\n')
        o++;
    return SC(b, o) ? o + 1 : o;
}
/* Abschnitt "[art:name]" -> erste Zeile dahinter, 0 = fehlt */
static WORD section(WORD b, const char FAR *art, const char FAR *name)
{
    WORD o, i, k;
    for (o = 0; SC(b, o); o = nextline(b, o)) {
        if (SC(b, o) != '[')
            continue;
        i = o + 1;
        for (k = 0; art[k] && up(SC(b, i)) == up(art[k]); k++, i++)
            ;
        if (art[k])
            continue;
        for (k = 0; name[k] && up(SC(b, i)) == up(name[k]); k++, i++)
            ;
        if (!name[k] && SC(b, i) == ']')
            return nextline(b, o);
    }
    return 0;
}
/* Rest der Zeile als Name */
static void rdname(WORD b, WORD o, char FAR *d)
{
    WORD n = 0;
    while (SC(b, o) == ' ' || SC(b, o) == ',')
        o++;
    while (SC(b, o) && SC(b, o) != '\r' && SC(b, o) != '\n' && n < MM_NAME - 1)
        d[n++] = SC(b, o++);
    while (n && d[n - 1] == ' ')
        n--;
    d[n] = 0;
}
/* Name in der Liste (neu eintragen) -> Nummer, FFh = leer oder voll */
static BYTE want(char FAR *list, BYTE FAR *cnt, BYTE max, const char FAR *name)
{
    BYTE i;
    WORD k;
    if (!name[0])
        return 0xFF;
    for (i = 0; i < *cnt; i++) {
        char FAR *p = list + i * MM_NAME;
        for (k = 0; p[k] && up(p[k]) == up(name[k]); k++)
            ;
        if (p[k] == name[k])
            return i;
    }
    if (i == max)
        return 0xFF;
    fstrncpy(list + i * MM_NAME, name, MM_NAME);
    return (*cnt)++;
}

static const char __far s_main[] = "MIDI Mapper";
static const char __far s_set[] = "Setup:";
static const char __far s_key[] = "Setup=";
static const char __far s_pat[] = "Patch:";
static const char __far s_kys[] = "Keys:";
static const char __far s_file[] = "MIDIMAP.INI";
static const char __far s_nul[] = "";

static int build(struct midimap FAR *m, WORD b)
{
    WORD o, k, i;
    short v, w, x;
    BYTE n;
    if ((o = section(b, s_main, s_nul)) == 0)
        return 0;
    for (; SC(b, o) && SC(b, o) != '['; o = nextline(b, o)) {
        for (k = 0; s_key[k] && up(SC(b, o + k)) == up(s_key[k]); k++)
            ;
        if (!s_key[k]) {
            rdname(b, o + k, m->tmp);
            break;
        }
    }
    if (!m->tmp[0] || (o = section(b, s_set, m->tmp)) == 0)
        return 0;
    for (k = 0; k < 16; k++) {
        m->pm[k] = 0xFF;
        m->cvol[k] = m->avol[k] = 100;
    }
    for (; SC(b, o) && SC(b, o) != '['; o = nextline(b, o)) {
        i = o;
        if ((v = rdnum(b, &i)) < 1 || v > 16 || (w = rdnum(b, &i)) < 1 || w > 2 ||
            (x = rdnum(b, &i)) < 1 || x > 16)
            continue;
        v--;
        m->dev[v] = (BYTE)w;
        m->ch[v] = (BYTE)(x - 1);
        m->used |= (BYTE)w;
        rdname(b, i, m->tmp);
        m->pm[v] = want(m->pn[0], &m->npm, MM_NPM, m->tmp);
    }
    for (n = 0; n < m->npm; n++) {
        for (k = 0; k < 128; k++) {
            m->prog[n][k] = (BYTE)k;
            m->vol[n][k] = 100;
            m->key[n][k] = 0xFF;
        }
        if ((o = section(b, s_pat, m->pn[n])) == 0)
            continue;
        for (; SC(b, o) && SC(b, o) != '['; o = nextline(b, o)) {
            i = o;
            if ((v = rdnum(b, &i)) < 0 || v > 127 || (w = rdnum(b, &i)) < 0 || w > 127)
                continue;
            m->prog[n][v] = (BYTE)w;
            if ((w = rdnum(b, &i)) >= 0)
                m->vol[n][v] = (BYTE)(w > 200 ? 200 : w);
            rdname(b, i, m->tmp);
            m->key[n][v] = want(m->kn[0], &m->nkm, MM_NKM, m->tmp);
        }
    }
    for (n = 0; n < m->nkm; n++) {
        for (k = 0; k < 128; k++)
            m->km[n][k] = (BYTE)k;
        if ((o = section(b, s_kys, m->kn[n])) == 0)
            continue;
        for (; SC(b, o) && SC(b, o) != '['; o = nextline(b, o)) {
            i = o;
            if ((v = rdnum(b, &i)) >= 0 && v < 128 && (w = rdnum(b, &i)) >= 0 && w < 128)
                m->km[n][v] = (BYTE)w;
        }
    }
    return m->used != 0;
}

/* -> Segment mit struct midimap, 0 = keine Einstellung (direkt) */
WORD mm_mapload(void)
{
    WORD ms, b, h, n = 0, r;
    struct midimap FAR *m;
    if ((ms = seg_new(sizeof(struct midimap))) == 0)
        return 0;
    m = (struct midimap FAR *)MKFP(ms, 0);
    fmemset(m, 0, sizeof(*m));
    r = GetWindowsDirectory(m->path, 100);
    if (r && m->path[r - 1] != '\\')
        m->path[r++] = '\\';
    fstrncpy(m->path + r, s_file, 16);
    h = fapi_sel(NK_OPEN, ms, OFFOF(m->path), 0, 0);
    if (NK_FAILED(h)) {
        seg_del(ms);
        return 0;
    }
    if ((b = seg_new(MMAX + 1)) != 0) {
        while (n < MMAX) {
            r = fapi_sel(NK_READ, b, h, n, MMAX - n > 0x4000 ? 0x4000 : MMAX - n);
            if (NK_FAILED(r) || !r)
                break;
            n += r;
        }
        *(char FAR *)MKFP(b, n) = 0;
    }
    DosClose(h);
    r = b && build(m, b);
    if (b)
        seg_del(b);
    if (!r) {
        seg_del(ms);
        ms = 0;
    }
    return ms;
}
