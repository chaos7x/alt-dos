/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - CONFIG.SYS beim Start, dieselbe Datei wie in der 6.x
 *
 * Gilt schon: SET, PROTSHELL, RUN, COUNTRY. Was es nur fuer 16 Bit gab
 * (FILES, DOS, RMSIZE ...), faellt still weg; was die 7.x noch nicht kann,
 * nennt eine Zeile. So startet auch eine CONFIG.SYS der 6.x. F5 und F8 wie
 * dort (docs/NOTSTART.md). Texte der Datei sind CP437, die Umgebung UTF-8.
 * Dieser Code wird frei, sobald der Befehlsinterpreter laeuft (kernel.ld). */
#define MIXINI_PARSE
#include "../include/mixini.h"
#include "proc.h"
#include "fs.h"

#define LINE 256                        /* laengere Zeilen: der Rest faellt weg */
#define NRUN 9                          /* RUN1 bis RUN9 in der Umgebung */

char *boot_env;                         /* eine Seite */
uint32_t boot_env_len;

/* --- Umgebung ----------------------------------------------------------- */

static char *env_find(const char *name, uint32_t n)
{
    char *p = boot_env, *end = p + boot_env_len;
    for (; p < end; p += strlen(p) + 1)
        if (!memcmp(p, name, n) && p[n] == '=')
            return p;
    return 0;
}

/* NAME=WERT in UTF-8; ohne Wert: loeschen. 0 = kein Platz */
static int env_set(const char *e)
{
    uint32_t n = 0, len = strlen(e) + 1, k;
    char *p;
    while (e[n] != '=')
        n++;
    p = env_find(e, n);
    if (p) {
        k = strlen(p) + 1;
        memmove(p, p + k, (size_t)(boot_env + boot_env_len - p) - k);
        boot_env_len -= k;
    }
    if (!e[n + 1])
        return 1;
    if (boot_env_len + len > NK_ENVMAX - 64)    /* fuer die Verzeichnisse */
        return 0;
    memcpy(boot_env + boot_env_len, e, len);
    boot_env_len += len;
    return 1;
}

/* --- eine Zeile --------------------------------------------------------- */

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int blank(char c) { return c == ' ' || c == '\t'; }

/* Schluesselwort am Anfang? liefert, was dahinter kommt, sonst 0 */
static const char *kw(const char *l, const char *w)
{
    for (; *w; w++, l++)
        if (up(*l) != *w)
            return 0;
    return blank(*l) || *l == '=' || !*l ? l : 0;
}

/* Woerter hintereinander, je mit 0, am Ende leer */
static const char still[] =
    "FILES\0BUFFERS\0STACKS\0FCBS\0BREAK\0LASTDRIVE\0DOS\0SHELL\0INSTALL\0"
    "INSTALLHIGH\0NUMLOCK\0SWITCHES\0MENUITEM\0MENUDEFAULT\0MENUCOLOR\0"
    "SUBMENU\0INCLUDE\0DRIVPARM\0RMSIZE\0EMS_FRAME_LOCATION\0DOSSTART\0"
    "BOUND\0BOXCODE\0TASKS\0LONGNAMES\0";
static const char fehlt[] =
    "DEVICE\0DEVICEHIGH\0BASEDEV\0IFS\0CACHE\0SWAPPATH\0LOOP\0MOUNT\0"
    "CODEPAGE\0APM\0ACPI\0PNP\0";

static int in(const char *l, const char *w)     /* Platz ab 1, 0 = nein */
{
    int i;
    for (i = 1; *w; w += strlen(w) + 1, i++)
        if (kw(l, w))
            return i;
    return 0;
}

static uint32_t missing;                /* Woerter aus fehlt[] */
static uint8_t nrun;

/* "NAME" + "WERT" der Datei als Eintrag der Umgebung */
static void set(const char *name, uint32_t n, const char *v)
{
    char *b = kmalloc(1016);
    uint32_t k = 0;
    int ok = 0;
    if (!b)
        return;
    while (n && blank(name[n - 1]))
        n--;
    for (; n && k < 200; n--)
        k += utf8_put(b + k, uni_up(cp437_uni((uint8_t)*name++)));
    b[k++] = '=';
    if (k > 1) {
        while (*v && k < 1000)
            k += utf8_put(b + k, cp437_uni((uint8_t)*v++));
        b[k] = 0;
        ok = env_set(b);
    }
    kfree(b);
    if (!ok)
        kprintf("  SET nicht ausgeführt\n");
}

static int ask(const char *l, int *step)
{
    uint16_t k;
    kprintf("%s [J,N]? ", l);
    do
        while (!cons_read(&cons_first, &k, 1))
            wait_one(cons_ready(&cons_first), WAIT_FOREVER);
    while (k != 'j' && k != 'J' && k != 'n' && k != 'N' && k != '\r' &&
           k != 27);
    if (k == 27)
        *step = 0;                      /* den Rest ohne Fragen */
    k = k != 'n' && k != 'N';
    kprintf(k ? "J\n" : "N\n");
    return k;
}

static void do_line(char *l, unsigned nr, struct bootcfg *c)
{
    const char *v;
    char num[5] = "RUN1";
    uint32_t n;
    int i;

    for (n = strlen(l); n && blank(l[n - 1]); n--)
        l[n - 1] = 0;
    while (blank(*l))
        l++;
    if (!*l || *l == ';' || *l == '[' || kw(l, "REM"))
        return;
    for (v = l; *v && *v != '='; v++)
        ;
    if (!*v++ || (c->step && !ask(l, &c->step)))
        return;
    while (blank(*v))
        v++;
    if (kw(l, "SET")) {
        for (l += 3; blank(*l); l++)
            ;
        for (n = 0; l[n] != '='; n++)
            ;
        set(l, n, v);
    } else if (kw(l, "PROTSHELL")) {
        ksnprintf(c->shell, sizeof c->shell, "%s", v);
    } else if (kw(l, "RUN")) {
        if (nrun < NRUN) {
            num[3] = (char)('1' + nrun++);
            set(num, 4, v);
        }
    } else if (kw(l, "AUTOCHECK")) {
        c->check_set = 1;
        for (c->check = 0; *v; v++)
            if (up(*v) >= 'A' && up(*v) <= 'Z')
                c->check |= 1UL << (up(*v) - 'A');
    } else if (kw(l, "COUNTRY")) {
        for (n = 0; *v >= '0' && *v <= '9'; v++)
            n = n * 10 + (uint32_t)(*v - '0');
        ksnprintf(num, sizeof num, "%03u", (unsigned)(n % 1000));
        set("COUNTRY", 7, num);
    } else if ((i = in(l, fehlt)) != 0)
        missing |= 1UL << i;
    else if (!in(l, still)) {
        kprintf("CONFIG.SYS, Zeile %u: unbekannt: %s\n", nr, l);
    }
}

/* Datei seitenweise aus dem Cache, Zeilen in einen kleinen Puffer */
static void read_config(struct bootcfg *c)
{
    static const char name[] = "C:/CONFIG.SYS";
    struct vnode *vn;
    struct cpage *p = 0;
    uint32_t pos, n = 0;
    unsigned nr = 1;
    char *l;
    int r = path_open(name, sizeof name - 1, 0, &vn);

    if (r) {
        if (r != NK_E_NOTFOUND)
            kprintf("CONFIG.SYS ist nicht lesbar (Fehler %d)\n", r);
        return;
    }
    l = kmalloc(LINE);
    for (pos = 0; l && !(vn->n.attr & NKA_DIR) && pos < vn->n.size; pos++) {
        char ch;
        if (!(pos & (PAGE_SIZE - 1))) {
            if (p)
                cache_put(p);
            p = 0;
            r = cache_get(vn, pos >> PAGE_SHIFT, &p);
            if (r) {
                kprintf("CONFIG.SYS ab Zeile %u nicht lesbar\n", nr);
                break;
            }
        }
        ch = ((const char *)hal_p2v(p->phys))[pos & (PAGE_SIZE - 1)];
        if (ch == 0x1A)                 /* Dateiende nach Art von CP/M */
            break;
        if (ch == '\n') {
            l[n] = 0;
            do_line(l, nr++, c);
            n = 0;
        } else if (ch != '\r' && ch && n < LINE - 1)
            l[n++] = ch;
    }
    if (l) {
        l[n] = 0;
        do_line(l, nr, c);
    }
    if (p)
        cache_put(p);
    kfree(l);
    file_close(vn, 0);
}

/* Lautstaerken, die MIXER und die Systemsteuerung gemerkt haben */
static void read_mixer(void)
{
    static const char name[] = "C:/DOS/SYSTEM/MIXER.INI";
    uint8_t v[MIX_N];
    struct vnode *vn;
    struct cpage *p;

    if (!snd_there || path_open(name, sizeof name - 1, 0, &vn))
        return;
    memset(v, MIX_NONE, sizeof v);
    if (!(vn->n.attr & NKA_DIR) && vn->n.size && !cache_get(vn, 0, &p)) {
        mix_parse(hal_p2v(p->phys), vn->n.size < MIX_MAX ? (unsigned)vn->n.size : MIX_MAX, v);
        cache_put(p);
        snd_levels(v);
    }
    file_close(vn, 0);
}

/* Eine Sekunde fuer F5 und F8 */
static int ask_mode(void)
{
    uint64_t end = hal_clock() + hal_ms(1000), t;
    uint16_t k = 0;

    kprintf("F5: Notstart, F8: Startdateien schrittweise");
    while (k != NKK_F1 + 4 && k != NKK_F1 + 7 && (t = hal_clock()) < end)
        if (!cons_read(&cons_first, &k, 1))
            wait_one(cons_ready(&cons_first), (uint32_t)(end - t) * 1000 / HAL_CLOCK_HZ + 1);
    kprintf(k == NKK_F1 + 4 ? "\nNotstart ohne CONFIG.SYS und AUTOEXEC.CMD\n"
            : k == NKK_F1 + 7 ? " - F8\n" : "\r%43s\r", "");
    return k == NKK_F1 + 4 ? 5 : k == NKK_F1 + 7 ? 8 : 0;
}

/* Vorgaben, dann die Datei. 0: kein Speicher */
int config_sys(struct bootcfg *c)
{
    static const char *const vor[] = {
        "COMSPEC=C:\\CMD.EXE", "PATH=C:\\DOS;C:\\",
        "AUTOCHECK=-",                  /* CMD prueft nicht, das war AUTOCHK */
        "TEMP=C:\\TEMP", "TMP=C:\\TEMP",
    };
    int cd = volumes[2] && volumes[2]->dev->kind == BK_CD;
    uint32_t pg = page_alloc();
    unsigned i;
    const char *w;

    if (pg == NOPAGE)
        return 0;
    boot_env = hal_p2v(pg);
    for (i = 0; i < (cd ? 3 : sizeof vor / sizeof *vor); i++)
        env_set(vor[i]);
    memset(c, 0, sizeof *c);
    if (cd) {                           /* AUTOEXEC.CMD startet dann SETUP; */
        env_set("CDSTART=1");           /* die Platten bleiben unberuehrt   */
        c->check_set = 1;
    }
    ksnprintf(c->shell, sizeof c->shell, "CMD.EXE /P");
    i = (unsigned)ask_mode();
    c->step = i == 8;
    c->notstart = i == 5;
    if (i == 5)
        env_set("NOTSTART=1");
    else {
        read_config(c);
        read_mixer();
    }
    if (missing) {
        kprintf("CONFIG.SYS, noch ohne Wirkung:");
        for (i = 1, w = fehlt; *w; w += strlen(w) + 1, i++)
            if (missing >> i & 1)
                kprintf(" %s", w);
        kprintf("\n");
    }
    if (c->step) {                      /* CMD fragt bei AUTOEXEC.CMD weiter */
        i = strlen(c->shell);
        ksnprintf(c->shell + i, sizeof c->shell - i, " /STEP");
    }
    return 1;
}

const char *config_run(unsigned i)      /* RUN-Zeile i (ab 0) oder 0 */
{
    char num[5] = "RUN1";
    const char *p;
    if (i >= NRUN)
        return 0;
    num[3] = (char)('1' + i);
    p = env_find(num, 4);
    return p ? p + 5 : 0;
}

/* --- Startpruefung ------------------------------------------------------ */

/* Datei ganz in Seiten am Stueck; NOPAGE und *r bei Fehlern */
static uint32_t load_whole(const char *name, uint32_t *size, int32_t *r)
{
    struct vnode *vn;
    struct cpage *p;
    uint32_t mem = NOPAGE, i, n;

    *r = path_open(name, strlen(name), 0, &vn);
    if (*r)
        return NOPAGE;
    *size = vn->n.size;
    n = (*size + PAGE_SIZE - 1) >> PAGE_SHIFT;
    if (vn->n.attr & NKA_DIR || !n || n > 192)
        *r = NK_E_FORMAT;
    else if ((mem = page_alloc_run(n)) == NOPAGE)
        *r = NK_E_NOMEM;
    for (i = 0; !*r && i < n; i++) {
        *r = cache_get(vn, i, &p);
        if (*r)
            break;
        memcpy(hal_p2v(mem + (i << PAGE_SHIFT)), hal_p2v(p->phys), PAGE_SIZE);
        cache_put(p);
    }
    if (*r && mem != NOPAGE) {
        for (i = 0; i < n; i++)
            page_free(mem + (i << PAGE_SHIFT));
        mem = NOPAGE;
    }
    file_close(vn, 0);
    return mem;
}

static int checkable(const char *t)     /* von AUTOCHK: FAT, HPFS, EXT2 bis EXT4 */
{
    return *t == 'F' || *t == 'H' || (t[3] >= '2' && t[3] <= '4');
}

/* Nicht sauber abgemeldete Laufwerke und die aus C:\AUTOCHK.LST pruefen,
 * solange noch niemand etwas offen hat. Meist ist nichts zu tun, dann kostet
 * es einen Blick ins Stammverzeichnis. */
/* prog aus C:\DOS\SYSTEM ganz in den Speicher laden und laufen lassen */
static void run_whole(const char *prog, const char *args)
{
    char path[32] = "C:/DOS/SYSTEM/";
    uint32_t mem, size, i;
    int32_t r;
    memcpy(path + 14, prog, strlen(prog));
    memcpy(path + 14 + strlen(prog), ".EXE", 5);
    mem = load_whole(path, &size, &r);
    if (mem != NOPAGE) {
        r = run_image(prog, args, hal_p2v(mem), size);
        for (i = 0; i < size; i += PAGE_SIZE)
            page_free(mem + i);
    }
    if (r < 0)
        kprintf("%s.EXE startet nicht (Fehler %d)\n", prog, (int)r);
}

static int there(const char *name)
{
    struct vnode *vn;
    if (path_open(name, strlen(name), 0, &vn))
        return 0;
    file_close(vn, 0);
    return 1;
}

void config_check(const struct bootcfg *c)
{
    char todo[27];
    uint32_t i, n = 0;
    int chk, conv;

    for (i = 0; i < 26; i++)
        /* Sticks nur, wenn von ihnen gestartet wurde */
        if (volumes[i] && volumes[i]->dirty_mount && checkable(volumes[i]->type) &&
            (i == 2 || !volumes[i]->dev->release) &&
            (!c->check_set || c->check >> i & 1))
            todo[n++] = (char)('A' + i);
    todo[n] = 0;
    chk = there("C:/AUTOCHK.LST") || n;
    conv = there("C:/AUTOCONV.LST");    /* von CONVERT; endet mit einem Neustart */
    if (c->notstart && (chk || conv)) {
        kprintf("Laufwerke zu prüfen oder umzuwandeln%s%s, im Notstart unterbleibt das\n",
                n ? ": " : "", todo);
        return;
    }
    if (chk)
        run_whole("AUTOCHK", todo);
    if (conv)
        run_whole("AUTOCONV", "");
}
