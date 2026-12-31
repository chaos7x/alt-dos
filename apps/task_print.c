/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PRINT.EXE - Dateien im Hintergrund drucken (wie MS-DOS):
 *
 *   PRINT [/D:Geraet] [/T] [/N:"Titel"] [[Laufwerk:][Pfad]Datei [/C] [/P] ...]
 *   PRINT /H:Geraet | /R:Geraet
 *
 * Warteschlange: \DOS\SYSTEM\PRINT.QUE auf dem Startlaufwerk, je Zeile
 * "Geraet Pfad" oder "Geraet Pfad|Titel" (printq.h, gemeinsam mit dem
 * Druck-Manager PRINTMAN.EXE). Gedruckt wird von einem Hintergrund-Task in derselben
 * Sitzung (PRINT /WORK, EXEC_BG) - unter MS-DOS war PRINT dafuer ein
 * residentes Programm, hier laeuft es einfach nebenher. Ob er laeuft,
 * zeigt PRINT.LCK: der Task haelt die Datei offen, DosCreate meldet dann
 * "in Benutzung". Vor jedem Stueck prueft er, ob seine Datei noch vorne
 * in der Schlange steht - /T und /C brechen so den laufenden Druck ab.
 * Drucker nicht bereit: alle 5 s neuer Versuch mit dem Rest (nicht von
 * vorn - schon Gedrucktes kaeme doppelt), bis /T. Angehaltene
 * Geraete (PRINT.HLD) werden uebersprungen, ein laufender Druck wartet.
 * Spooldateien der Oberflaeche (\DOS\SYSTEM\SPOOL\) werden nach dem
 * Druck geloescht.
 *
 *   /D:Geraet  PRN (Vorgabe), LPT1, LPT2, LPT3
 *   /T         Warteschlange leeren (auch den laufenden Druck)
 *   /C         folgende (und die davor genannte) Datei(en) entfernen
 *   /P         folgende Dateien einreihen (Vorgabe)
 *   /N:"Titel" Name der folgenden Datei(en) im Druck-Manager
 *   /H:Geraet  Geraet anhalten, /R:Geraet fortsetzen
 */
#include "fapi.h"
#include "util.h"
#include "printq.h"
#ifdef FAPI32                           /* 7.x: Seitendateien der Programme */
#include "../kernel7/print/render.h"
#define FROM_WINDOW pq_spooled(file)    /* die Meldung zeigt der Druck-Manager */
#else
#define FROM_WINDOW 0
#define src_open(h)       ((void)0)
#define src_read(h, b, n) DosRead(h, b, n)
#define src_done(n)       (n)
#endif

static char args[FAPI_ARGLEN];
static char head[FAPI_PATHLEN + 80], full[FAPI_PATHLEN], tmp[FAPI_PATHLEN];
static char dev[8] = "PRN", title[64];
static unsigned char buf[2048];

/* erste Zeile der Schlange nach head; 0 = leer (nicht zu lesen: 1) */
static int first(void)
{
    unsigned i;
    read_q();
    for (i = 0; q[i] && q[i] != '\r' && q[i] != '\n' && i < sizeof(head) - 1; i++)
        head[i] = q[i];
    head[i] = 0;
    return i != 0 || q_busy;
}

/* erste Zeile eines Geraets, das nicht angehalten ist, nach head;
   1 = gefunden, 0 = Schlange leer, 2 = nur angehaltene oder nicht zu lesen */
static int pick(void)
{
    static char d[8];
    unsigned i = 0, k;
    read_q();
    if (!q[0])
        return q_busy ? 2 : 0;
    while (q[i]) {
        for (k = 0; q[i + k] && q[i + k] != ' ' && q[i + k] != '\r' && q[i + k] != '\n'; k++)
            if (k < 7)
                d[k] = q[i + k];
        d[k < 7 ? k : 7] = 0;
        if (!pq_held(d)) {
            for (k = 0; q[i] && q[i] != '\r' && q[i] != '\n' && k < sizeof(head) - 1; k++)
                head[k] = q[i++];
            head[k] = 0;
            return 1;
        }
        while (q[i] && q[i] != '\n')
            i++;
        if (q[i])
            i++;
    }
    return 2;
}

/* steht die Zeile noch in der Schlange? */
static int in_queue(const char *line)
{
    unsigned i = 0, k;
    read_q();
    while (q[i]) {
        for (k = 0; line[k] && q[i + k] == line[k]; k++)
            ;
        if (!line[k] && (q[i + k] == '\r' || q[i + k] == '\n' || !q[i + k]))
            return 1;
        while (q[i] && q[i] != '\n')
            i++;
        if (q[i])
            i++;
    }
    return q_busy;                      /* im Zweifel weiterdrucken       */
}

/* Fortschritt fuer den Druck-Manager: "Bytes\r\nZeile", in der 7.x dahinter
   "\r\n!", solange der Drucker nichts nimmt */
#ifdef FAPI32
static char stuck;
#endif
static void status(const char *line, unsigned long done)
{
    static char sb[FAPI_PATHLEN + 96];
    unsigned h, k;
    pq_ultoa(sb, done);
    k = slen(sb);
    sb[k++] = '\r';
    sb[k++] = '\n';
    scopy(sb + k, line, sizeof(sb) - k);
#ifdef FAPI32
    if (stuck)
        scat(sb, "\r\n!", sizeof(sb));
#endif
    h = DosCreate(spath);
    if (!FAPI_FAILED(h)) {
        DosWrite(h, sb, slen(sb));
        DosClose(h);
    }
}

/* ---- Hintergrund-Task ------------------------------------------------- */
static void worker(void)
{
    static char line[FAPI_PATHLEN + 80], file[FAPI_PATHLEN];
    unsigned lock, hs, hd, n, w, off, warned = 0, chunk;
    unsigned long done;
    int abort, r;

    lock = DosCreate(lpath);
    if (FAPI_FAILED(lock))
        return;                         /* laeuft schon                  */
    for (;;) {
        r = pick();
        if (!r) {                       /* leer: aufhoeren, aber erst    */
            DosClose(lock);             /* nachsehen, ob inzwischen      */
            DosDelete(lpath);           /* etwas dazukam                 */
            DosDelete(spath);
            if (!first())
                return;
            lock = DosCreate(lpath);
            if (FAPI_FAILED(lock))
                return;
            continue;
        }
        if (r == 2) {                   /* alles angehalten: warten      */
            DosDelete(spath);
            DosSleep(1000);
            continue;
        }
        scopy(line, head, sizeof(line));
        pq_split(line, dev, file, sizeof(file), 0, 0);
        hs = DosOpen(file);
        if (FAPI_FAILED(hs)) {
            puts("\r\nPRINT: ");
            puts(file);
            puts(" nicht gefunden.\r\n");
            remove_lines(file, 0);      /* Kopf entfernen                */
            continue;
        }
#ifdef FAPI32                           /* FILE: wie in der 6.x           */
        pq_sysfile(tmp, "");
        scat(tmp, "..\\DRUCK.PRN", sizeof(tmp));
        hd = DosCreate(same(dev, "FILE") ? tmp : dev);
#else
        hd = DosCreate(dev);
#endif
        abort = 0;
        done = 0;
        chunk = 0;
        status(line, 0);
        src_open(hs);
        while (!FAPI_FAILED(hd) && (n = src_read(hs, buf, sizeof(buf))) != 0 && !FAPI_FAILED(n)) {
            off = 0;                    /* Drucker nimmt nur einen Teil  */
            while (off < n) {           /* (aus, Papier): Rest spaeter,  */
                w = FAPI_FAILED(hd) ? hd : DosWrite(hd, buf + off, n - off);   /* nicht von vorn */
                if (!FAPI_FAILED(w) && w) {
                    off += w;
                    continue;
                }
                if (!warned && !(FROM_WINDOW)) {
                    puts("\r\nPRINT: Fehler auf Drucker ");
                    puts(dev);
                    puts(" (aus, offline, kein Papier?) - neuer Versuch alle 5 s.\r\n");
                    warned = 1;
                }
#ifdef FAPI32                           /* fuer den Druck-Manager         */
                stuck = 1;
                status(line, src_done(done));
                stuck = 0;
#endif
                DosSleep(5000);
#ifdef FAPI32                           /* abgezogen: neu, sobald er da ist */
                if (w == FAPI_ERR_NOFILE || FAPI_FAILED(hd)) {
                    if (!FAPI_FAILED(hd))
                        DosClose(hd);
                    hd = DosCreate(dev);
                }
#endif
                if (!in_queue(line)) {
                    abort = 1;
                    break;
                }
            }
            if (abort)
                break;
            warned = 0;
            done += n;
            if (!(++chunk & 7))
                status(line, src_done(done));
            while (in_queue(line) && pq_held(dev))
                DosSleep(500);          /* Druck-Manager: angehalten     */
            if (!in_queue(line)) {
                abort = 1;              /* /T, /C oder Druck-Manager     */
                break;
            }
        }
#ifdef FAPI32
        if (abort && FAPI_FAILED(hd))
            hd = DosCreate("NUL");      /* der Drucker blieb weg          */
        while (abort && (n = src_abort(buf, sizeof(buf))) != 0)
            if (DosWrite(hd, buf, n) != n)
                break;                  /* der Drucker ist aus            */
#endif
        DosClose(hs);
        if (abort == 1 || FAPI_FAILED(hd)) {
            if (!FAPI_FAILED(hd)) {
                static const char msg[] = "\r\n*** Druck abgebrochen ***\r\n\f";
                if (!pq_spooled(file))  /* Spool: Daten des Treibers     */
                    DosWrite(hd, (char *)msg, sizeof(msg) - 1);
                DosClose(hd);
            }
            if (FAPI_FAILED(hd)) {      /* Geraet fehlt: Datei weg       */
                puts("\r\nPRINT: Ger\x84t ");
                puts(dev);
                puts(" nicht vorhanden.\r\n");
                remove_lines(file, 0);
            } else if (pq_spooled(file))
                DosDelete(file);        /* war beim Entfernen noch offen */
            continue;
        }
        DosClose(hd);
        while (in_queue(line) && !remove_lines(file, 0))
            DosSleep(500);              /* fertig (Spooldatei weg)       */
    }
}

/* ---- Aufruf ----------------------------------------------------------- */
static void show_queue(void)
{
    static char d[8], t[64];
    unsigned i = 0, k = 0;
    int r = pick();                     /* head: was gerade druckt       */
    if (!r) {
        puts("Die Druckwarteschlange ist leer.\r\n");
        return;
    }
    read_q();
    while (q[i]) {
        unsigned s = i;
        pq_split(q + i, d, full, sizeof(full), t, sizeof(t));
        while (q[i] && q[i] != '\r' && q[i] != '\n')
            i++;
        puts("    ");
        puts(full);
        if (t[0]) {
            puts(" (");
            puts(t);
            puts(")");
        }
        for (k = 0; head[k] && q[s + k] == head[k]; k++)
            ;
        puts(pq_held(d) ? " - Drucker angehalten\r\n" :
             r == 1 && !head[k] && s + k == i ? " wird gerade gedruckt\r\n" :
             " ist in der Warteschlange\r\n");
        while (q[i] == '\r' || q[i] == '\n')
            i++;
    }
}

/* -> 1, wenn der Hintergrund-Task nicht gestartet werden konnte */
static int start_worker(void)
{
    static char cmd[FAPI_PATHLEN];
    unsigned h = DosCreate(lpath);
    if (h == FAPI_ERR_INUSE)
        return 0;                       /* laeuft schon                  */
    if (!FAPI_FAILED(h)) {
        DosClose(h);
        DosDelete(lpath);
    }
    cmd[0] = lpath[0];
    cmd[1] = 0;
    scat(cmd, ":\\DOS\\" CMD_SUB "PRINT.EXE /WORK", sizeof(cmd));
    return DosExecPgm(cmd, EXEC_DETACH) ? 1 : 0;
}

static void enqueue(const char *path)
{
    unsigned n, h = DosOpen((char *)path);
    if (FAPI_FAILED(h)) {
        puts(path);
        puts(": Datei nicht gefunden.\r\n");
        return;
    }
    DosClose(h);
    h = pq_open(qpath, 1);              /* allein, bis der Auftrag steht  */
    n = load_q(h);
    if (FAPI_FAILED(h) || n + slen(path) + slen(title) + 10 > QMAX) {
        if (!FAPI_FAILED(h))
            DosClose(h);
        puts(FAPI_FAILED(h) ? "Die Druckwarteschlange l\x84\xE1t sich nicht schreiben.\r\n"
                            : "Die Druckwarteschlange ist voll.\r\n");
        return;
    }
    scopy(q + n, dev, QMAX + 1 - n);
    scat(q + n, " ", QMAX + 1 - n);
    scat(q + n, path, QMAX + 1 - n);
    if (title[0]) {
        scat(q + n, "|", QMAX + 1 - n);
        scat(q + n, title, QMAX + 1 - n);
    }
    scat(q + n, "\r\n", QMAX + 1 - n);
    pq_store(h, q, slen(q));
}

/* eine Angabe (auch * und ?) einreihen oder entfernen */
static void each(char *spec, int cancel)
{
    static struct fapi_dirent e;
    static char dir[FAPI_PATHLEN];
    char *pat;
    unsigned n, dl;

    if (abs_path(spec, full)) {
        puts("Ung\x81ltiger Pfad.\r\n");
        return;
    }
    for (n = 0; full[n]; n++)
        full[n] = up(full[n]);
    if (!has_wild(full)) {
        if (cancel) {
            if (!remove_lines(full, 0)) {
                puts(full);
                puts(" ist nicht in der Warteschlange.\r\n");
            }
        } else
            enqueue(full);
        return;
    }
    pat = base_name(full);
    dl = (unsigned)(pat - full);
    for (n = 0; n < dl; n++)
        dir[n] = full[n];
    dir[dl] = 0;
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dir)); n++) {
        if ((e.attr & 0x18) || !match(e.name, pat))
            continue;
        join(tmp, dir, e.name, sizeof(tmp));
        if (cancel)
            remove_lines(tmp, 0);
        else
            enqueue(tmp);
    }
}

void main(void)
{
    static char w[FAPI_PATHLEN];
    char *a, *last = 0;
    int cancel = 0, any = 0, k, n;

    pq_init();
    DosGetArgs(args);
    a = skip(args);
    if (a[0] == '/' && up(a[1]) == 'W') {
        worker();
        return;
    }
    if (a[0] == '/' && a[1] == '?') {
        puts("Druckt Textdateien im Hintergrund.\r\n\r\n"
             "PRINT [/D:Ger\x84t] [/T] [/N:\"Titel\"] [[Laufwerk:][Pfad]Datei [/C] [/P] ...]\r\n"
             "PRINT /H:Ger\x84t | /R:Ger\x84t\r\n\r\n"
             "  /D:Ger\x84t  PRN (Vorgabe), LPT1, LPT2, LPT3\r\n"
             "  /T        leert die Warteschlange\r\n"
             "  /C        entfernt Dateien aus der Warteschlange\r\n"
             "  /P        reiht Dateien ein (Vorgabe)\r\n"
             "  /N:\"Titel\" Name der folgenden Dateien (Druck-Manager)\r\n"
             "  /H:Ger\x84t  h\x84lt ein Ger\x84t an, /R:Ger\x84t setzt es fort\r\n\r\n"
             "PRINT ohne Parameter zeigt die Warteschlange.\r\n");
        return;
    }
    for (; *a; a = next_word(a)) {
        if (a[0] == '/') {
            switch (up(a[1])) {
            case 'D':
                for (k = 0; a[3 + k] && a[3 + k] != ' ' && a[3 + k] != ':' && k < 7; k++)
                    dev[k] = up(a[3 + k]);
                dev[k] = 0;
                break;
            case 'N':                   /* /N:"Titel mit Leerzeichen"     */
                if (last) {             /* vorige Datei mit altem Titel  */
                    word(last, w, sizeof(w));
                    each(w, cancel);
                }
                k = 0;
                if (a[2] == ':') {      /* word: "..." mit Leerzeichen   */
                    word(a + 3, tmp, sizeof(tmp));
                    for (n = 0; tmp[n]; n++)
                        if (tmp[n] != '|' && k < (int)sizeof(title) - 1)
                            title[k++] = tmp[n];
                }
                title[k] = 0;
                break;
            case 'H':
            case 'R':
                for (k = 0; a[3 + k] && a[3 + k] != ' ' && a[3 + k] != ':' && k < 7; k++)
                    w[k] = up(a[3 + k]);
                w[k] = 0;
                if (a[2] != ':' || !k) {
                    puts("PRINT: /H:Ger\x84t bzw. /R:Ger\x84t\r\n");
                    DosExit(1);
                }
                pq_hold(w, up(a[1]) == 'H');
                any = 1;
                break;
            case 'T':
                remove_lines(0, 1);
                puts("Alle Dateien wurden aus der Druckwarteschlange gel\x94scht.\r\n");
                any = 1;
                break;
            case 'C':
                cancel = 1;
                if (last) {
                    word(last, w, sizeof(w));
                    each(w, 1);
                }
                break;
            case 'P':
                cancel = 0;
                if (last) {
                    word(last, w, sizeof(w));
                    each(w, 0);
                }
                break;
            default:
                puts("Ung\x81ltiger Parameter - ");
                puts(a);
                puts("\r\n");
                DosExit(1);
            }
            last = 0;
            continue;
        }
        if (last) {                     /* vorige Datei ohne Schalter    */
            word(last, w, sizeof(w));
            each(w, cancel);
        }
        last = a;
        any = 1;
    }
    if (last) {
        word(last, w, sizeof(w));
        each(w, cancel);
    }
    /* Hintergrund-Task startet nicht (wenig Speicher, z. B. Word auf
       4 MB): dann druckt dieser Aufruf selbst - die Oberflaeche startet
       PRINT ohnehin losgeloest, an der Eingabe dauert es eben */
    if (first() && start_worker()) {
        puts("PRINT: Hintergrunddruck kann nicht gestartet werden - "
             "drucke im Vordergrund.\r\n");
        worker();
    }
#ifdef FAPI32
    if (last && !cancel && pq_spooled(full))
        return;                         /* aus einem Fenster: der Druck-Manager zeigt sie */
#endif
    show_queue();
    (void)any;
}
