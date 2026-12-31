/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * printq.h - Druckwarteschlange von PRINT.EXE, gemeinsam fuer PRINT und
 * den Druck-Manager PRINTMAN.EXE (docs/GUI-WIN16.md "Stufe 3b"). Wird
 * per #include in beide Programme uebernommen (statische Funktionen).
 *
 * Dateien in \DOS\SYSTEM des Startlaufwerks:
 *   PRINT.QUE  je Zeile "Geraet Pfad" oder "Geraet Pfad|Titel" - die
 *              erste Zeile eines Geraets, das nicht angehalten ist, druckt
 *   PRINT.HLD  angehaltene Geraete, durch Leerzeichen getrennt
 *   PRINT.STA  "Bytes\r\nZeile" - Fortschritt des laufenden Auftrags
 *   PRINT.LCK  offen, solange der Hintergrund-Task laeuft
 *   SPOOL\     Spooldateien der Oberflaeche: nach dem Druck (oder beim
 *              Entfernen aus der Schlange) geloescht
 */
#ifndef PRINTQ_H
#define PRINTQ_H

#define QMAX 2048

static char q[QMAX + 1];
static char qpath[FAPI_PATHLEN], lpath[FAPI_PATHLEN], hpath[FAPI_PATHLEN];
static char spath[FAPI_PATHLEN], spdir[FAPI_PATHLEN];
static char pq_cs[FAPI_PATHLEN], pq_hld[128];

static void pq_sysfile(char *out, const char *name)
{
    out[0] = 'C';
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", pq_cs, sizeof(pq_cs))) && pq_cs[1] == ':')
        out[0] = up(pq_cs[0]);
    out[1] = 0;
    scat(out, ":\\DOS\\SYSTEM\\", FAPI_PATHLEN);
    scat(out, name, FAPI_PATHLEN);
}

/* Zahl -> Text ohne 32-Bit-Division (kein Laufzeitsystem) */
static void pq_ultoa(char *d, unsigned long v)
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL
    };
    int i, st = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= pw[i]) {
            v -= pw[i];
            c++;
        }
        if (c != '0' || st || i == 9) {
            *d++ = c;
            st = 1;
        }
    }
    *d = 0;
}

static void pq_init(void)
{
    pq_sysfile(qpath, "PRINT.QUE");
    pq_sysfile(lpath, "PRINT.LCK");
    pq_sysfile(hpath, "PRINT.HLD");
    pq_sysfile(spath, "PRINT.STA");
    pq_sysfile(spdir, "SPOOL\\");
}

/* Schreibt gerade ein anderes Programm an der Datei (FAPI_ERR_INUSE), kurz
   warten: sonst saehe die Schlange leer aus, der laufende Druck braeche ab
   oder ein Auftrag ginge verloren. wr: allein oeffnen, anlegen, wenn sie
   fehlt - Lesen und Schreiben mit demselben Handle, dazwischen kommt keiner */
static unsigned pq_open(const char *path, int wr)
{
    unsigned h, i;
    for (i = 0; ; i++) {
        h = wr ? DosAppend(path) : DosOpen(path);
        if (h != FAPI_ERR_INUSE || i == 250)
            return h;
        DosSleep(20);
    }
}

/* Inhalt ersetzen, schliessen */
static void pq_store(unsigned h, const char *b, unsigned n)
{
    static unsigned long pos;
    pos = 0;
    DosSeek(h, &pos);
    if (n)
        DosWrite(h, b, n);
    pos = n;
    DosNewSize(h, &pos);
    DosClose(h);
}

static char q_busy;                     /* Schlange war nicht zu lesen    */

/* Schlange aus dem offenen Handle nach q */
static unsigned load_q(unsigned h)
{
    unsigned n = 0;
    static unsigned long pos;
    q_busy = h == FAPI_ERR_INUSE;
    if (!FAPI_FAILED(h)) {
        pos = 0;
        DosSeek(h, &pos);
        n = DosRead(h, q, QMAX);
        if (FAPI_FAILED(n))
            n = 0;
    }
    q[n] = 0;
    return n;
}

static unsigned read_q(void)
{
    unsigned h = pq_open(qpath, 0), n = load_q(h);
    if (!FAPI_FAILED(h))
        DosClose(h);
    return n;
}

/* Zeile zerlegen: Geraet (bis 7 Zeichen), Pfad, Titel (ohne Zeilenende) */
/* PRN ist LPT1: sonst haelt PRINT /H:LPT1 einen Auftrag an PRN nicht auf */
static const char *pq_dev(const char *d)
{
    return up(d[0]) == 'P' && up(d[1]) == 'R' && up(d[2]) == 'N' && (!d[3] || d[3] == ':') ? "LPT1" : d;
}
static void pq_split(const char *l, char *dev, char *file, unsigned fmax,
                     char *title, unsigned tmax)
{
    unsigned i, k;
    for (i = 0; l[i] && l[i] != ' ' && l[i] != '\r' && l[i] != '\n'; i++)
        if (i < 7)
            dev[i] = l[i];
    dev[i < 7 ? i : 7] = 0;
    if (pq_dev(dev) != dev) {
        dev[0] = 'L'; dev[1] = 'P'; dev[2] = 'T'; dev[3] = '1';
        dev[4] = 0;
    }
    if (l[i] == ' ')
        i++;
    for (k = 0; l[i] && l[i] != '|' && l[i] != '\r' && l[i] != '\n'; i++)
        if (k < fmax - 1)
            file[k++] = l[i];
    file[k] = 0;
    k = 0;
    if (l[i] == '|')
        for (i++; l[i] && l[i] != '\r' && l[i] != '\n'; i++)
            if (title && k < tmax - 1)
                title[k++] = l[i];
    if (title)
        title[k] = 0;
}

/* Spooldatei der Oberflaeche? (liegt in \DOS\SYSTEM\SPOOL\) */
static int pq_spooled(const char *file)
{
    unsigned k;
    for (k = 0; spdir[k] && up(file[k]) == spdir[k]; k++)
        ;
    return !spdir[k];
}

/* Geraet angehalten? */
static int pq_held(const char *dev)
{
    unsigned h = pq_open(hpath, 0), n = 0, i, k;
    dev = pq_dev(dev);
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, pq_hld, sizeof(pq_hld) - 1);
        if (FAPI_FAILED(n))
            n = 0;
        DosClose(h);
    }
    pq_hld[n] = 0;
    for (i = 0; pq_hld[i]; ) {
        while (pq_hld[i] == ' ' || pq_hld[i] == '\r' || pq_hld[i] == '\n')
            i++;
        for (k = 0; dev[k] && up(pq_hld[i + k]) == up(dev[k]); k++)
            ;
        if (!dev[k] && (!pq_hld[i + k] || pq_hld[i + k] == ' ' || pq_hld[i + k] == '\r'))
            return 1;
        while (pq_hld[i] && pq_hld[i] != ' ' && pq_hld[i] != '\r' && pq_hld[i] != '\n')
            i++;
    }
    return 0;
}

/* Geraet anhalten (on = 1) oder fortsetzen (0) */
static void pq_hold(const char *dev, int on)
{
    unsigned h, i, o = 0, s, k;
    static char nb[128];
    dev = pq_dev(dev);
    pq_held(dev);                       /* liest pq_hld                  */
    for (i = 0; pq_hld[i]; ) {          /* alle anderen behalten         */
        while (pq_hld[i] == ' ' || pq_hld[i] == '\r' || pq_hld[i] == '\n')
            i++;
        s = i;
        while (pq_hld[i] && pq_hld[i] != ' ' && pq_hld[i] != '\r' && pq_hld[i] != '\n')
            i++;
        if (i == s)
            break;
        for (k = 0; dev[k] && s + k < i && up(pq_hld[s + k]) == up(dev[k]); k++)
            ;
        if (!dev[k] && s + k == i)
            continue;
        if (o + (i - s) + 2 >= sizeof(nb))
            break;
        while (s < i)
            nb[o++] = pq_hld[s++];
        nb[o++] = ' ';
    }
    if (on)
        for (k = 0; dev[k] && o < sizeof(nb) - 2; k++)
            nb[o++] = up(dev[k]);
    nb[o] = 0;
    h = pq_open(hpath, 1);
    if (!FAPI_FAILED(h))
        pq_store(h, nb, o);
}

/* Zeilen mit diesem Pfad (gross geschrieben) entfernen, all: alle;
   Spooldateien werden geloescht (laeuft der Druck noch, loescht sie
   der Hintergrund-Task nach dem Abbruch). -> Anzahl */
static unsigned remove_lines(const char *path, int all)
{
    static char dv[8], fl[FAPI_PATHLEN];
    unsigned i = 0, o = 0, s, n = 0, k, h = pq_open(qpath, 1);
    char *l;
    load_q(h);
    if (FAPI_FAILED(h))
        return 0;
    while (q[i]) {
        s = i;
        while (q[i] && q[i] != '\n')
            i++;
        if (q[i])
            i++;
        l = q + s;
        while (*l && *l != ' ' && l < q + i)
            l++;
        if (*l == ' ')
            l++;
        for (k = 0; path && path[k] && l + k < q + i && up(l[k]) == path[k]; k++)
            ;
        if (all || (path && !path[k] &&
                    (l[k] == '\r' || l[k] == '\n' || l[k] == '|' || !l[k]))) {
            pq_split(q + s, dv, fl, sizeof(fl), 0, 0);
            if (pq_spooled(fl))
                DosDelete(fl);
            n++;
            continue;                   /* weglassen                     */
        }
        while (s < i)
            q[o++] = q[s++];
    }
    q[o] = 0;
    pq_store(h, q, o);
    return n;
}

#endif
