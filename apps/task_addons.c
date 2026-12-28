/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ADDONS.EXE - Zusatz-Programme von der Setup-CD auswaehlen und einrichten
 * (6.8, Wunsch des Nutzers, 27.12.2026: Auswahlmenue rund um SETUP).
 *
 *   ADDONS [Ziel:]             auswaehlen und kopieren
 *   ADDONS Ziel: /PICK [/NEED=kb]   nur auswaehlen (SETUP, vor dem
 *                              Einrichten); Auswahl nach Ziel:\ADDONS.SEL,
 *                              beim naechsten Aufruf wieder angekreuzt
 *   ADDONS Ziel: /KEEP         ohne Fragen: nur vorhandenes ReelMagic
 *                              vormerken (SETUP beim Aktualisieren)
 *   ADDONS Ziel: /COPY         das dort Ausgewaehlte kopieren
 *   /CD=X:                     Laufwerk der CD (sonst gesucht)
 *
 * Liegt nur auf der CD (\ZUSATZ), nicht auf den Setup-Disketten. Was es
 * gibt, steht in \ZUSATZ\ADDONS.LST (tools/mkzusatz.py), je Zeile
 *
 *   *Gruppe deutsch|englisch
 *   NAME|KB|Dateien|Titel deutsch|Titel englisch|braucht (NAME oder leer)
 *
 * \ZUSATZ\PROG\NAME kommt nach Ziel:\ZUSATZ\NAME. RMAGIC (\ZUSATZ\RMAGIC,
 * docs/REELMAGIC.md) ist ein Sonderfall: nach \RMAGIC, der Treiber nach
 * \DOS\SYSTEM und in die CONFIG.SYS - wie rmagic/INSTALL.CMD.
 * ERRORLEVEL: 0 fertig, 1 Fehler, 2 nichts ausgewaehlt, 3 abgebrochen.
 */
#include "fapi.h"
#include "util.h"

#define A_BG    0x1F                    /* weiss auf blau, wie SETUP    */
#define A_HI    0x1E                    /* gelb auf blau                */
#define A_BAR   0x70
#define K_F3    0x3D00
#define K_UP    0x4800
#define K_DOWN  0x5000
#define K_PGUP  0x4900
#define K_PGDN  0x5100
#define K_HOME  0x4700
#define K_END   0x4F00
#define NITEM   40
#define TOP     8                       /* erste Zeile der Liste        */

struct item {
    char *name, *title, *need;          /* name == 0: Ueberschrift      */
    unsigned kb, files;
    unsigned char sel, have;
};

static char args[FAPI_ARGLEN], path[FAPI_PATHLEN], to[FAPI_PATHLEN];
static char ln[81], nb[14], lst[6144];
static unsigned char buf[16896];
static struct item it[NITEM];
static unsigned nit, rows = 25, cd = 0xFFFF, dst = 0xFFFF;
static unsigned unit_kb;                /* KB je Cluster des Ziels      */
static unsigned long need_kb, free_kb, done_b, total_b;
static unsigned srclen, tolen;          /* Laenge der Stammpfade        */
static int english, failed, in_setup;
static int in_zusatz;                   /* etwas nach \ZUSATZ kopiert     */
static struct fapi_fsinfo fi;
static struct fapi_finfo ff;

/* ---- Bildschirm (wie task_setup.c) ---- */
static void line(int r, const char *t, unsigned char a)
{
    unsigned i;
    for (i = 0; i < 80 && t[i]; i++)
        ln[i] = t[i];
    for (; i < 80; i++)
        ln[i] = ' ';
    ln[80] = 0;
    VioWrtStrAtt(r, 0, ln, a);
}

static void at(int r, int c, const char *t)
{
    VioWrtStrAtt(r, c, t, A_BG);
}

static void screen(const char *keys)
{
    int r;
    for (r = 0; r < (int)rows; r++)
        line(r, "", A_BG);
    at(1, 1, "AT-DOS 6 Setup - Zusatz-Tools");
    for (r = 0; r < 78; r++)
        ln[r] = (char)0xCD;
    ln[78] = 0;
    at(2, 1, ln);
    line((int)rows - 1, "", A_BAR);
    VioWrtStrAtt((int)rows - 1, 1, keys, A_BAR);
    VioSetCurPos(0xFF, 0);
}

static char *ns(unsigned long v)        /* ohne 32-Bit-Division         */
{
    static const unsigned long p10[10] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, n = 0;
    char c;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= p10[i]; v -= p10[i])
            c++;
        if (c != '0' || n || i == 9)
            nb[n++] = c;
    }
    nb[n] = 0;
    return nb;
}

static unsigned part(unsigned long a, unsigned long b, unsigned m)
{
    if (a > b)
        a = b;
    while (b > 600) {
        a >>= 1;
        b >>= 1;
    }
    return b ? (unsigned)a * m / (unsigned)b : 0;
}

static unsigned key(void)
{
    unsigned k = KbdCharIn();
    if (KEY_EXT(k & 0xFF, k >> 8))
        return k & 0xFF00;
    return (unsigned char)up((char)k);
}

static void leave(unsigned rc)
{
    VioSetMode(0);
    DosExit(rc);
}

static void msg(const char *t)
{
    unsigned k;
    screen("EINGABE=Weiter");
    at(5, 4, t);
    while ((k = key()) != 13 && k != K_F3)
        ;
}

/* ---- Pfade ---- */
static void mk(char *p, unsigned d, const char *rest)
{
    p[0] = (char)('A' + d);
    p[1] = ':';
    p[2] = '\\';
    p[3] = 0;
    scat(p, rest, FAPI_PATHLEN);
}

static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static int pre(const char *s, const char *p)    /* beginnt s mit p? */
{
    while (*p)
        if (up(*s++) != up(*p++))
            return 0;
    return 1;
}

static unsigned long num(const char *p)
{
    unsigned long v = 0;
    for (; *p >= '0' && *p <= '9'; p++)
        v = (v << 3) + (v << 1) + (unsigned long)(*p - '0');
    return v;
}

/* ---- Liste ---- */
static char *field(char **pp)           /* bis | oder Zeilenende        */
{
    char *s = *pp, *p = s;
    while (*p && *p != '|' && *p != '\r' && *p != '\n')
        p++;
    if (*p == '|')
        *p++ = 0;
    *pp = p;
    return s;
}

static int is_rm(const struct item *e)
{
    return same(e->name, "RMAGIC");
}

static struct item *find(const char *name)
{
    unsigned i;
    for (i = 0; i < nit; i++)
        if (it[i].name && same(it[i].name, name))
            return &it[i];
    return 0;
}

static void dest(const struct item *e)  /* Zielverzeichnis nach to      */
{
    mk(to, dst, is_rm(e) ? "" : "ZUSATZ\\");
    scat(to, e->name, sizeof(to));
}

static int read_list(void)
{
    unsigned h, n;
    char *p, *a, *b;
    struct item *e;
    mk(path, cd, "ZUSATZ\\ADDONS.LST");
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return -1;
    n = DosRead(h, lst, sizeof(lst) - 1);
    DosClose(h);
    if (FAPI_FAILED(n) || n >= sizeof(lst) - 1)
        return -1;
    lst[n] = 0;
    for (p = lst; *p && nit < NITEM; ) {
        e = &it[nit];
        if (*p == '*') {
            p++;
            a = field(&p);
            b = field(&p);
            e->title = english ? b : a;
        } else {
            e->name = field(&p);
            e->kb = (unsigned)num(field(&p));
            e->files = (unsigned)num(field(&p));
            a = field(&p);
            b = field(&p);
            e->title = english ? b : a;
            e->need = field(&p);
        }
        while (*p == '\r' || *p == '\n')
            *p++ = 0;
        if (e->title[0])
            nit++;
    }
    return nit ? 0 : -1;
}

/* Was schon da ist, kennzeichnen. Nur der ReelMagic-Treiber ist dann auch
   vorgewaehlt: er muss zum Kernel passen. Programme nicht - Spielstaende
   und geaenderte Einstellungen wuerden ueberschrieben */
static void look_target(void)
{
    static unsigned long g[4];
    unsigned i;
    unit_kb = 1;
    if (!DosFreeSpaceGeo(dst, g)) {
        free_kb = g[1];
        i = (unsigned)g[3];             /* Sektoren je Cluster          */
        if (i > 2)
            unit_kb = i >> 1;
    }
    for (i = 0; i < nit; i++)
        if (it[i].name) {
            dest(&it[i]);
            it[i].have = (unsigned char)(is_dir(to) != 0);
            it[i].sel = (unsigned char)(it[i].have && is_rm(&it[i]));
        }
}

/* Platz auf dem Ziel: je Datei im Mittel ein halber Cluster Verschnitt */
static unsigned long size_of(const struct item *e)
{
    unsigned long v = e->files;
    unsigned c;
    for (c = unit_kb; c > 1; c >>= 1)
        v <<= 1;
    return e->kb + (v >> 1) + 1;
}

static unsigned long sum(unsigned *cnt)
{
    unsigned long s = 0;
    unsigned i, n = 0;
    for (i = 0; i < nit; i++)
        if (it[i].name && it[i].sel) {
            s += size_of(&it[i]);
            n++;
        }
    *cnt = n;
    return s;
}

/* LYNX und LINKS brauchen den Packet-Treiber: Voraussetzungen mitnehmen,
   beim Abwaehlen eines Programms alles, was darauf aufbaut */
static void mark(unsigned i, int on)
{
    struct item *e;
    unsigned k;
    it[i].sel = (unsigned char)on;
    if (on) {
        if (it[i].need[0] && (e = find(it[i].need)) != 0)
            e->sel = 1;
        return;
    }
    for (k = 0; k < nit; k++)
        if (it[k].name && same(it[k].need, it[i].name))
            it[k].sel = 0;
}

static void toggle(unsigned i)          /* Ueberschrift: ganze Gruppe   */
{
    unsigned k;
    int on = 0;
    if (it[i].name) {
        mark(i, !it[i].sel);
        return;
    }
    for (k = i + 1; k < nit && it[k].name; k++)
        if (!it[k].sel)
            on = 1;
    for (k = i + 1; k < nit && it[k].name; k++)
        mark(k, on);
}

static void draw_item(int r, unsigned i, int cur)
{
    static char t[81];
    struct item *e = &it[i];
    unsigned k, n;
    for (k = 0; k < 74; k++)
        t[k] = ' ';
    t[74] = 0;
    if (!e->name) {
        for (k = 0; e->title[k] && k < 70; k++)
            t[k + 1] = e->title[k];
    } else {
        t[3] = '[';
        t[4] = e->sel ? 'X' : ' ';
        t[5] = ']';
        for (k = 0; e->title[k] && k < 50; k++)
            t[k + 7] = e->title[k];
        if (e->have)
            t[58] = 0xFB;               /* Haken: schon auf der Platte  */
        ns(e->kb);
        n = slen(nb);
        for (k = 0; k < n; k++)
            t[70 - n + k] = nb[k];
        t[71] = 'K';
        t[72] = 'B';
    }
    VioWrtStrAtt(r, 3, t, (unsigned char)(cur ? A_BAR : e->name ? A_BG : A_HI));
}

/* Auswahlseite; -> Anzahl, 0 = nichts (auch ESC) */
static unsigned pick(void)
{
    unsigned cur = 1, top = 0, vis, i, k, n;
    unsigned long s;
    int all;
    screen("LEERTASTE=Ausw\x84hlen  A=Alle  EINGABE=Weiter  ESC=Ohne  F3=Beenden");
    at(4, 4, "Welche Zusatz-Tools sollen auf die Festplatte?");
    at(5, 4, "Sie sind frei und laufen in der DOS-Box. \xFB = schon eingerichtet.");
    at(6, 4, "Sp\x84ter nachholen: \\ZUSATZ\\ADDONS auf der Setup-CD aufrufen.");
    vis = rows - TOP - 4;
    for (;;) {
        if (cur < top)
            top = cur;
        if (cur == 1)
            top = 0;                    /* erste Ueberschrift zeigen    */
        if (cur >= top + vis)
            top = cur - vis + 1;
        for (i = 0; i < vis; i++) {
            if (top + i < nit)
                draw_item(TOP + (int)i, top + i, top + i == cur);
            else
                line(TOP + (int)i, "", A_BG);
        }
        VioWrtStrAtt(TOP, 78, top ? "\x18" : " ", A_HI);
        VioWrtStrAtt(TOP + (int)vis - 1, 78, top + vis < nit ? "\x19" : " ", A_HI);
        s = sum(&n);
        line((int)rows - 3, "", A_BG);
        at((int)rows - 3, 4, "Ausgew\x84hlt:");
        at((int)rows - 3, 16, ns(n));
        at((int)rows - 3, 20, "Ben\x94tigt (KB):");
        at((int)rows - 3, 35, ns(s));
        at((int)rows - 3, 46, "Frei (KB):");
        at((int)rows - 3, 57, ns(free_kb > need_kb ? free_kb - need_kb : 0));
        k = key();
        line((int)rows - 2, "", A_BG);
        switch (k) {
        case K_UP:
            if (cur)
                cur--;
            break;
        case K_DOWN:
            if (cur + 1 < nit)
                cur++;
            break;
        case K_PGUP:
            cur = cur > vis ? cur - vis : 0;
            break;
        case K_PGDN:
            cur = cur + vis < nit ? cur + vis : nit - 1;
            break;
        case K_HOME:
            cur = 0;
            break;
        case K_END:
            cur = nit - 1;
            break;
        case ' ':
            toggle(cur);
            if (it[cur].name && cur + 1 < nit)
                cur++;
            break;
        case 'A':                       /* alle, noch einmal: keine     */
            all = 1;
            for (i = 0; i < nit; i++)
                if (it[i].name && !it[i].sel)
                    all = 0;
            for (i = 0; i < nit; i++)
                if (it[i].name)
                    it[i].sel = (unsigned char)!all;
            break;
        case 27:
            return 0;
        case K_F3:
            leave(3);
        case 13:
            if (!n || s + need_kb <= free_kb)
                return n;
            VioWrtStrAtt((int)rows - 2, 4,
                         "So viel Platz ist nicht frei - bitte weniger ausw\x84hlen.", A_HI);
            break;
        }
    }
}

/* ---- Kopieren ---- */
static void progress(const char *file)
{
    unsigned i, w;
    line(12, "", A_BG);
    at(12, 4, "Kopiere ");
    at(12, 12, file);
    w = part(done_b, total_b, 60);
    for (i = 0; i < 60; i++)
        ln[i] = (char)(i < w ? 0xDB : 0xB0);
    ln[60] = 0;
    at(15, 10, ln);
    ns(part(done_b, total_b, 100));
    scat(nb, " %  ", sizeof(nb));
    at(15, 72, nb);
}

static void copy_screen(void)
{
    screen("F3=Beenden");
    at(5, 4, "Die Zusatz-Tools werden kopiert.");
}

static void copy_one(const char *from)  /* nach to; fragt bei Fehlern   */
{
    unsigned k;
    for (;;) {
        ff.mask = 1;                    /* altes schreibgeschuetztes Ziel */
        ff.attr = 0;
        DosSetFInfo(to, &ff);
        if (copy_file(from, to) == 0)
            return;
        screen("EINGABE=Wiederholen  ESC=\x9A" "berspringen  F3=Beenden");
        at(5, 4, "Fehler beim Kopieren von");
        at(6, 6, from);
        at(8, 4, "Ist die CD noch im Laufwerk und das Ziel nicht voll?");
        while ((k = key()) != 13 && k != 27)
            if (k == K_F3)
                leave(1);
        copy_screen();
        if (k == 27) {
            failed = 1;
            return;
        }
    }
}

static int visit(char *p, struct fapi_dirent *e, int what, int depth)
{
    unsigned k;
    if (what == WT_LEAVE)
        return 0;
    if (depth == 0 && same(e->name, "INSTALL.CMD"))
        return 0;                       /* ReelMagic: macht dieses Programm */
    if (what == WT_FILE && same(e->name, "VRMAGIC.SYS")) {
        done_b += e->size;
        return 0;                       /* eigener Weg (rmagic)         */
    }
    to[tolen] = 0;
    scat(to, p + srclen, sizeof(to));
    if (what == WT_DIR) {
        if (!is_dir(to))
            DosMkDir(to);
        return WT_DESCEND;
    }
    progress(p + srclen + 1);
    copy_one(p);
    ff.mask = 3;                        /* von CD: nie schreibgeschuetzt */
    ff.attr = 0;
    ff.date = e->date;
    ff.time = e->time;
    DosSetFInfo(to, &ff);
    done_b += e->size;
    while (KbdPeek())
        if ((k = key()) == K_F3)
            leave(1);
    return 0;
}

/* VRMAGIC.SYS nach \DOS\SYSTEM und in die CONFIG.SYS (alte Fassung
   CONFIG.RM), wie rmagic/INSTALL.CMD. 0 = ok */
static int rmagic(void)
{
    static const char dev[] = "DEVICE=VRMAGIC.SYS\r\n";
    const char *rem;
    unsigned h, n, i;
    int r;
    mk(path, cd, "ZUSATZ\\RMAGIC\\VRMAGIC.SYS");
    mk(to, dst, "DOS\\SYSTEM\\VRMAGIC.SYS");
    copy_one(path);
    if (!exists(to))
        return -1;
    mk(path, dst, "CONFIG.SYS");
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return -1;
    n = DosRead(h, buf, sizeof(buf) - 1);
    DosClose(h);
    if (FAPI_FAILED(n) || n > 16384 - 128)
        return -1;                      /* der Kernel liest 16 KB       */
    buf[n] = 0;
    for (i = 0; i < n; i++) {           /* steht die Zeile schon da?    */
        if (pre((char *)buf + i, "DEVICE=VRMAGIC.SYS"))
            return 0;
        while (i < n && buf[i] != '\n')
            i++;
    }
    while (n && (buf[n - 1] == 0x1A || buf[n - 1] == '\r' || buf[n - 1] == '\n'))
        n--;
    mk(to, dst, "CONFIG.RM");
    if (copy_file(path, to))
        return -1;
    h = DosCreate(path);
    if (FAPI_FAILED(h))
        return -1;
    rem = "\r\n\r\nREM ReelMagic (MPEG-Karte) in den DOS-Boxen, Zusatzpaket \\RMAGIC\r\n";
    i = slen(rem);
    r = DosWrite(h, buf, n) != n || DosWrite(h, rem, i) != i ||
        DosWrite(h, dev, sizeof(dev) - 1) != sizeof(dev) - 1;
    DosClose(h);
    if (r)
        copy_file(to, path);            /* voll: alte Fassung zurueck   */
    return r;
}

static void copy_all(void)
{
    unsigned i;
    total_b = done_b = 0;
    for (i = 0; i < nit; i++)
        if (it[i].name && it[i].sel)
            total_b += (unsigned long)it[i].kb << 10;
    copy_screen();
    for (i = 0; i < nit; i++) {
        if (!it[i].name || !it[i].sel)
            continue;
        line(7, "", A_BG);
        at(7, 4, it[i].title);
        mk(path, cd, is_rm(&it[i]) ? "ZUSATZ\\" : "ZUSATZ\\PROG\\");
        scat(path, it[i].name, sizeof(path));
        srclen = slen(path);
        if (!is_rm(&it[i]) && !in_zusatz) {
            in_zusatz = 1;
            mk(to, dst, "ZUSATZ");
            if (!is_dir(to))
                DosMkDir(to);
        }
        dest(&it[i]);
        tolen = slen(to);
        if (!is_dir(to))
            DosMkDir(to);
        walk_tree(path, visit);
        if (is_rm(&it[i]) && rmagic()) {
            failed = 1;
            msg("VRMAGIC.SYS konnte nicht in die CONFIG.SYS eingetragen werden.");
            copy_screen();
        }
    }
    if (in_zusatz) {                    /* Beschreibung dazu            */
        mk(path, cd, english ? "ZUSATZ\\README.TXT" : "ZUSATZ\\LIESMICH.TXT");
        mk(to, dst, english ? "ZUSATZ\\README.TXT" : "ZUSATZ\\LIESMICH.TXT");
        copy_one(path);
    }
}

/* ---- Auswahl zwischen den beiden Aufrufen von SETUP ---- */
static int save_sel(void)
{
    unsigned h, i, n;
    int r = 0;
    mk(path, dst, "ADDONS.SEL");
    h = DosCreate(path);
    if (FAPI_FAILED(h))
        return -1;
    for (i = 0; i < nit; i++)
        if (it[i].name && it[i].sel) {
            n = slen(it[i].name);
            r |= DosWrite(h, it[i].name, n) != n || DosWrite(h, "\r\n", 2) != 2;
        }
    DosClose(h);
    return r;
}

static void load_sel(void)
{
    static char w[16];
    unsigned h, n, i, k;
    struct item *e;
    for (i = 0; i < nit; i++)
        it[i].sel = 0;
    mk(path, dst, "ADDONS.SEL");
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, buf, sizeof(buf) - 1);
    DosClose(h);
    DosDelete(path);
    if (FAPI_FAILED(n))
        return;
    for (i = k = 0; i < n; i++) {
        if (buf[i] > ' ' && k < sizeof(w) - 1)
            w[k++] = buf[i];
        if (buf[i] == '\n') {
            w[k] = 0;
            k = 0;
            if ((e = find(w)) != 0)
                e->sel = 1;
        }
    }
}

/* ---- Laufwerke ---- */
static int has_atdos(unsigned d)
{
    if (DosQFSInfo(d, &fi) || fi.bsize != 512 ||
        (fi.flags & (FSI_REMOVABLE | FSI_READONLY | FSI_REMOTE | FSI_NOMEDIA)))
        return 0;
    mk(path, d, "ATDOS.SYS");
    if (!exists(path))
        return 0;
    mk(path, d, "DOS\\SYSTEM");
    return is_dir(path);
}

static void find_cd(void)
{
    unsigned d;
    for (d = 2; d < 26 && cd == 0xFFFF; d++) {
        if (DosQFSInfo(d, &fi) || fi.bsize != 2048 || (fi.flags & FSI_NOMEDIA))
            continue;
        mk(path, d, "ZUSATZ\\ADDONS.LST");
        if (exists(path))
            cd = d;
    }
}

/* Laufwerke mit AT-DOS: eines -> nehmen, mehrere -> fragen (Vorgabe: das
   gestartete System) */
static void find_dst(void)
{
    static unsigned char dr[24];
    static char t[4];
    unsigned d, n = 0, sel = 0, i, k;
    path[0] = 0;
    DosGetEnv("COMSPEC", path, sizeof(path));
    k = path[1] == ':' ? (unsigned)(up(path[0]) - 'A') : 0xFFFF;
    for (d = 2; d < 26; d++)
        if (has_atdos(d)) {
            if (d == k)
                sel = n;
            dr[n++] = (unsigned char)d;
        }
    if (!n)
        return;
    if (n > 1) {
        screen("EINGABE=Weiter  F3=Beenden");
        at(5, 4, "Auf welches Laufwerk sollen die Zusatz-Tools?");
        do {
            for (i = 0; i < n && i < rows - 10; i++) {
                t[0] = (char)('A' + dr[i]);
                t[1] = ':';
                t[2] = 0;
                VioWrtStrAtt(7 + (int)i, 6, t, (unsigned char)(i == sel ? A_BAR : A_BG));
            }
            k = key();
            if (k == K_F3)
                leave(3);
            if (k == K_UP && sel)
                sel--;
            if (k == K_DOWN && sel + 1 < i)
                sel++;
        } while (k != 13);
    }
    dst = dr[sel];
}

void main(void)
{
    char *a;
    unsigned k;
    int mode = 0;                       /* 1 = /PICK, 2 = /COPY, 3 = /KEEP */
    struct item *e;

    DosGetArgs(args);
    for (a = skip(args); *a; a = skip(next_word(a))) {
        if (a[0] == '/' && a[1] == '?') {
            puts("Richtet Zusatz-Tools von der Setup-CD ein (Auswahlmen\x81).\r\n\r\n"
                 "ADDONS [Ziel:]\r\n\r\n"
                 "  Ziel  Laufwerk mit AT-DOS (Vorgabe: wird gesucht)\r\n");
            return;
        }
        if (pre(a, "/PICK"))
            mode = 1;
        else if (pre(a, "/COPY"))
            mode = 2;
        else if (pre(a, "/KEEP"))
            mode = 3;
        else if (pre(a, "/NEED="))
            need_kb = num(a + 6);
        else if (pre(a, "/CD="))
            cd = (unsigned)(up(a[4]) - 'A');
        else if (a[1] == ':')
            dst = (unsigned)(up(a[0]) - 'A');
    }
    in_setup = mode;
    path[0] = 0;
    DosGetEnv("LANG", path, sizeof(path));
    english = same(path, "EN");
    if (cd == 0xFFFF)
        find_cd();
    k = VioSetMode(1);
    if (!FAPI_FAILED(k) && k >= 25)
        rows = k;
    if (cd >= 26 || read_list()) {
        msg("Auf der CD sind keine Zusatz-Tools (\\ZUSATZ\\ADDONS.LST fehlt).");
        leave(1);
    }
    if (dst == 0xFFFF)
        find_dst();
    if (dst >= 26 || (!in_setup && !has_atdos(dst))) {
        msg("Kein eingerichtetes AT-DOS gefunden - bitte erst AT-DOS einrichten.");
        leave(1);
    }
    look_target();
    mk(path, dst, "ADDONS.SEL");
    if (mode == 2 || (mode == 1 && exists(path)))
        load_sel();
    if (mode == 3) {
        sum(&k);
        if (!k)
            leave(2);
    } else if (mode != 2 && !pick())
        leave(2);
    if (mode & 1) {
        if (save_sel()) {
            msg("Die Auswahl konnte nicht gespeichert werden.");
            leave(1);
        }
        leave(0);
    }
    copy_all();
    if (!in_setup) {
        screen("EINGABE=Weiter");
        at(5, 4, failed ? "Fertig, aber nicht alles lie\xE1 sich einrichten."
                        : "Die Zusatz-Tools sind eingerichtet.");
        if (in_zusatz)
            at(7, 4, "Sie liegen in \\ZUSATZ; was wozu da ist, steht dort in LIESMICH.TXT.");
        e = find("RMAGIC");
        if (e && e->sel)
            at(in_zusatz ? 9 : 7, 4, "Die ReelMagic-Karte (\\RMAGIC) ist nach dem n\x84" "chsten Neustart da.");
        while ((k = key()) != 13 && k != K_F3)
            ;
    }
    leave(failed);
}
