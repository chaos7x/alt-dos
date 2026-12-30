/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Fensterbibliothek: MIDI-Mapper
 *
 * Liest MIDIMAP.INI aus dem Windows-Verzeichnis (geschrieben von CTLMIDI, Aufbau wie in
 * der 6.x, gui/midimap.c dort) und setzt jede Nachricht um: Geraet, Kanal, Klang,
 * Lautstaerke und Taste. Die Tabellen liegen nur im Speicher, solange gespielt wird. */
#define MM_N    8                       /* Klang- und Tastentabellen je Einstellung */
#define MM_NAME 32
struct midimap {
    uint8_t used, npm, nkm;             /* used: 1 Anschluss, 2 FM */
    uint8_t dev[16], ch[16], pm[16];    /* pm und key: FFh = keine Tabelle */
    uint8_t cvol[16], cprog[16], avol[16];      /* Stand je Kanal; avol: geltende Prozente */
    char pn[MM_N][MM_NAME], kn[MM_N][MM_NAME];
    uint8_t prog[MM_N][128], vol[MM_N][128], key[MM_N][128], km[MM_N][128];
};
#define MMAX    0x8000

static char mm_up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int mm_num(const char **p)       /* Zahl hinter Leerzeichen, "," und "="; -1 = keine */
{
    const char *s = *p;
    int v = 0;
    while (*s == ' ' || *s == ',' || *s == '=')
        s++;
    if (*s < '0' || *s > '9')
        return -1;
    while (*s >= '0' && *s <= '9' && v < 1000)
        v = v * 10 + *s++ - '0';
    *p = s;
    return v;
}
static const char *mm_next(const char *s)
{
    while (*s && *s++ != '\n')
        ;
    return s;
}
static const char *mm_same(const char *s, const char *t)    /* t am Anfang von s -> dahinter */
{
    while (*t && mm_up(*s) == mm_up(*t))
        s++, t++;
    return *t ? 0 : s;
}
static const char *mm_section(const char *s, const char *kind, const char *name)
{
    const char *p;
    for (; *s; s = mm_next(s))
        if (*s == '[' && (p = mm_same(s + 1, kind)) != 0 && (p = mm_same(p, name)) != 0 &&
            *p == ']')
            return mm_next(s);
    return "";
}
static void mm_rest(const char *s, char *d)     /* Rest der Zeile als Name */
{
    unsigned n = 0;
    while (*s == ' ' || *s == ',')
        s++;
    while ((uint8_t)*s >= ' ' && n < MM_NAME - 1)
        d[n++] = *s++;
    while (n && d[n - 1] == ' ')
        n--;
    d[n] = 0;
}
static uint8_t mm_want(char (*list)[MM_NAME], uint8_t *n, const char *name)
{
    const char *p;
    unsigned i;
    if (!*name)
        return 0xFF;
    for (i = 0; i < *n; i++)
        if ((p = mm_same(list[i], name)) != 0 && !*p)
            return (uint8_t)i;
    if (i == MM_N)
        return 0xFF;
    memcpy(list[i], name, MM_NAME);
    return (*n)++;
}
/* -> 0, wenn nichts eingestellt ist */
static int mm_build(struct midimap *m, const char *b)
{
    char name[MM_NAME] = "";
    const char *s, *p;
    int k, v, w, x, n;
    for (s = mm_section(b, "MIDI Mapper", ""); *s && *s != '['; s = mm_next(s))
        if ((p = mm_same(s, "Setup=")) != 0)
            mm_rest(p, name);
    if (!name[0])
        return 0;
    memset(m->pm, 0xFF, 16);
    memset(m->cvol, 100, 16);
    memset(m->avol, 100, 16);
    for (s = mm_section(b, "Setup:", name); *s && *s != '['; s = mm_next(s)) {
        p = s;
        if ((v = mm_num(&p)) < 1 || v > 16 || (w = mm_num(&p)) < 1 || w > 2 ||
            (x = mm_num(&p)) < 1 || x > 16)
            continue;
        m->dev[--v] = (uint8_t)w;
        m->ch[v] = (uint8_t)(x - 1);
        m->used |= (uint8_t)w;
        mm_rest(p, name);
        m->pm[v] = mm_want(m->pn, &m->npm, name);
    }
    for (n = 0; n < m->npm; n++) {
        for (k = 0; k < 128; k++)
            m->prog[n][k] = (uint8_t)k;
        memset(m->vol[n], 100, 128);
        memset(m->key[n], 0xFF, 128);
        for (s = mm_section(b, "Patch:", m->pn[n]); *s && *s != '['; s = mm_next(s)) {
            p = s;
            if ((v = mm_num(&p)) < 0 || v > 127 || (w = mm_num(&p)) < 0 || w > 127)
                continue;
            m->prog[n][v] = (uint8_t)w;
            if ((w = mm_num(&p)) >= 0)
                m->vol[n][v] = (uint8_t)(w > 200 ? 200 : w);
            mm_rest(p, name);
            m->key[n][v] = mm_want(m->kn, &m->nkm, name);
        }
    }
    for (n = 0; n < m->nkm; n++) {
        for (k = 0; k < 128; k++)
            m->km[n][k] = (uint8_t)k;
        for (s = mm_section(b, "Keys:", m->kn[n]); *s && *s != '['; s = mm_next(s)) {
            p = s;
            if ((v = mm_num(&p)) >= 0 && v < 128 && (w = mm_num(&p)) >= 0 && w < 128)
                m->km[n][v] = (uint8_t)w;
        }
    }
    return m->used;
}
static struct midimap *mm_load(void)
{
    static const char file[] = "\\MIDIMAP.INI";
    struct midimap *m = 0;
    char path[96], *b;
    unsigned n = GuiGetWindowsDirectory(path, 80), h;
    if (n && path[n - 1] == '\\')
        n--;
    memcpy(path + n, file, sizeof file);
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return 0;
    if ((b = GuiAlloc(MMAX + 1)) != 0 && (m = GuiAlloc(sizeof *m)) != 0) {
        n = DosRead(h, b, MMAX);
        b[FAPI_FAILED(n) ? 0 : n] = 0;
        memset(m, 0, sizeof *m);
        if (!mm_build(m, b)) {
            GuiFree(m);
            m = 0;
        }
    }
    DosClose(h);
    GuiFree(b);
    return m;
}
