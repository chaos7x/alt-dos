/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Programme finden, ansehen und starten (Programm-Manager und
 * Datei-Manager; braucht FAPI32) */
#include "fapi32.h"
#include "run.h"
#include "../../include/fx.h"

int memcmp(const void *a, const void *b, size_t n);

static int upper(char c) { return (uint8_t)(c >= 'a' && c <= 'z' ? c - 32 : c); }
/* was der Medienplayer spielt: Endung in list, mit Leerzeichen getrennt */
static int media_ext(const char *s)
{
    static const char list[] = " WAV MID RMI MP3 MP2 MPA M4A M4B MP4 AAC FLAC FLA OGG OGA OPUS OPU AIF "
        "AIFF AIFC WMA MPG MPEG MPE M1V AVI DIVX MOV M4V MKV WEBM QT 3GP F4V MKA FLV TS M2TS MTS WMV "
        "ASF OGV OGM VOB M2V RM RMVB RA MXF APE MPC ";
    const char *e = 0, *p;
    unsigned i;
    for (; *s; s++)
        if (*s == '.')
            e = s + 1;
        else if (*s == '\\')
            e = 0;
    for (p = list; e && *e && *p; p++)
        if (*p == ' ') {
            for (i = 0; e[i] && upper(e[i]) == p[i + 1]; i++)
                ;
            if (!e[i] && p[i + 1] == ' ')
                return 1;
        }
    return 0;
}
static int ends(const char *s, const char *e)
{
    unsigned n = ui_len(s), k = ui_len(e), i;
    for (i = 0; i < k && n >= k && upper(s[n - k + i]) == upper(e[i]); i++)
        ;
    return i == k;
}
static void complain(struct ui_win *me, const char *who, const char *a, const char *b)
{
    char t[320];
    ui_copy(t, a, sizeof t);
    ui_add(t, b, sizeof t);
    ui_message(me, who, t, UM_OK);
}

/* erstes Wort der Befehlszeile, auch in "..."; liefert, was danach kommt */
const char *run_word(const char *s, char *d, unsigned max)
{
    unsigned n = 0;
    int q = 0;
    while (*s == ' ')
        s++;
    for (; *s && (*s != ' ' || q); s++)
        if (*s == '"')
            q = !q;
        else if (n + 1 < max)
            d[n++] = *s;
    d[n] = 0;
    while (*s == ' ')
        s++;
    return s;
}
static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
static int with_ending(char *p, unsigned max)
{
    static const char *const e[] = { "", ".EXE", ".CMD" };
    unsigned i, n = ui_len(p), dot = 0;
    for (i = 0; i < n; i++)
        dot = p[i] == '.' ? 1 : p[i] == '\\' ? 0 : dot;
    for (i = dot ? 0 : 1; i < (dot ? 1U : 3U); i++) {
        ui_copy(p + n, e[i], max - n);
        if (exists(p))
            return 1;
    }
    p[n] = 0;
    return 0;
}
/* ganzer Name des Programms: Arbeitsverzeichnis, dann PATH */
int run_find(const char *cmd, const char *dir, char *p, unsigned max)
{
    char w[128], path[512], *s = path;
    unsigned i;
    run_word(cmd, w, sizeof w);
    if (!*w)
        return 0;
    for (i = 0; w[i] && w[i] != ':' && w[i] != '\\'; i++)
        ;
    if (w[i]) {
        ui_copy(p, w, max);
        return with_ending(p, max);
    }
    if (FAPI_FAILED(DosGetEnv("PATH", path, sizeof path)))
        ui_copy(path, "C:\\DOS;C:\\", sizeof path);
    for (;;) {
        ui_copy(p, dir, max);
        if (*p) {
            if (p[ui_len(p) - 1] != '\\')
                ui_add(p, "\\", max);
            ui_add(p, w, max);
            if (with_ending(p, max))
                return 1;
        }
        if (!*s)
            return 0;
        dir = s;
        while (*s && *s != ';')
            s++;
        if (*s)
            *s++ = 0;
    }
}

struct elf {
    uint8_t id[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct section { uint32_t name, type, flags, addr, off, size, link, info, align, entsize; };

static int read_at(unsigned h, uint32_t at, void *b, unsigned n)
{
    unsigned long p = at;
    return !DosSeek(h, &p) && DosRead(h, b, n) == n;
}
/* dasselbe fuer ein Programm der 5.x oder 6.x (include/fx.h): dessen Symbole sind
 * .ICO-Dateien, genommen wird das Bild mit 32 x 32 Punkten und 16 Farben */
static int fx_about(unsigned h, unsigned nr, struct symbol *s, uint32_t *flags)
{
    struct fx_header x;
    struct fx_res r;
    struct fx_res_ent e;
    struct { uint16_t rsv, type, n; } d;
    struct { uint8_t w, h, col, rsv; uint16_t planes, bits; uint32_t len, off; } im;
    uint32_t at, o, i, k;
    int n = 0;
    if (!read_at(h, 60, &at, 4) || !read_at(h, at, &x, sizeof x) || x.sig[0] != FX_SIG0 ||
        x.sig[1] != FX_SIG1 || x.version != FX_VERSION2 || x.flags & FX_FLAG_DRIVER)
        return -1;
    *flags = x.flags & FX_FLAG_GUI ? DA_WINDOW : 0;
    if (!(x.flags & FX_FLAG_RES) || !read_at(h, x.res_off, &r, sizeof r) || r.sig != FX_RES_SIG)
        return 0;
    for (i = 0; i < r.count; i++) {
        if (!read_at(h, x.res_off + sizeof r + i * sizeof e, &e, sizeof e))
            break;
        if (e.type != FXR_ICON || (unsigned)n++ != nr || !s)
            continue;
        o = x.res_off + e.off;
        for (k = 0; k < 16 && read_at(h, o + 6 + k * 16, &im, sizeof im); k++)
            if (im.w == 32 && im.h == 32 && im.len == 744)      /* Kopf, Palette, Bild, Maske */
                break;
        if (!read_at(h, o, &d, sizeof d) || k >= 16 || k >= d.n)
            return 0;
        o += im.off + 40 + 64;
        for (k = 0; k < 32; k++)
            if (!read_at(h, o + k * 16, s->px + (31 - k) * 16, 16) ||
                !read_at(h, o + 512 + k * 4, s->mask + (31 - k) * 4, 4))
                return 0;
    }
    return n;
}
/* Abschnitt .atdos: Anzahl der Symbole oder -1; Symbol nr nach s */
int run_about(const char *path, unsigned nr, struct symbol *s, uint32_t *flags)
{
    unsigned h = DosOpen(path), i;
    struct elf e;
    struct section names, k;
    char n[8];
    int r = -1;
    *flags = 0;
    if (FAPI_FAILED(h))
        return -1;
    if (read_at(h, 0, &e, sizeof e) && e.id[0] == 127 && e.id[1] == 'E' &&
        e.shentsize == sizeof k && e.shnum < 64 &&
        read_at(h, e.shoff + e.shstrndx * sizeof k, &names, sizeof names))
        for (i = 1; i < e.shnum && r < 0; i++) {
            struct { char magic[4]; uint32_t flags; } a;
            if (!read_at(h, e.shoff + i * sizeof k, &k, sizeof k) ||
                !read_at(h, names.off + k.name, n, 7) || memcmp(n, DA_SECTION, 7) ||
                !read_at(h, k.off, &a, sizeof a) || memcmp(a.magic, "ATS1", 4))
                continue;
            *flags = a.flags;
            r = (int)((k.size - sizeof a) / sizeof *s);
            if (s && nr < (unsigned)r &&
                !read_at(h, k.off + sizeof a + nr * sizeof *s, s, sizeof *s))
                r = 0;
        }
    if (e.id[0] == 'M' && e.id[1] == 'Z')
        r = fx_about(h, nr, s, flags);
    DosClose(h);
    return r;
}

static int dos_ext(const char *path)
{
    return ends(path, ".COM") || ends(path, ".BAT") || ends(path, ".PIF");
}

static int foreign(const char *path)    /* Windows, OS/2; DOS geht in der Box */
{
    unsigned h, r = 0;
    unsigned long at = 0;
    char m[64];
    if (!ends(path, ".EXE") && !ends(path, ".SCR"))
        return 0;
    h = DosOpen(path);
    if (FAPI_FAILED(h))
        return 0;
    if (DosRead(h, m, 64) == 64 && m[0] == 'M' && m[1] == 'Z') {
        memcpy(&at, m + 60, 4);
        if (*(unsigned short *)(void *)(m + 24) >= 0x40 && !DosSeek(h, &at) && DosRead(h, m, 2) == 2)
            r = (m[0] == 'N' || m[0] == 'P' || m[0] == 'L') && (m[1] == 'E' || m[1] == 'X');
    }
    DosClose(h);
    return (int)r;
}

/* Programme mit Fenster laufen selbst, andere in einem Textfenster */
int run_start(struct ui_win *me, const char *who, const char *title, const char *cmd,
              const char *dir, int small)
{
    char p[260], w[128], line[FAPI_ARGLEN], was[FAPI_PATHLEN + 4];
    const char *args = run_word(cmd, w, sizeof w);
    uint32_t flags = 0;
    int text = 0;
    unsigned r, disk = DosQCurDisk();
    if (!run_find(cmd, dir, p, sizeof p)) {
        complain(me, who, "Nicht gefunden: ", w);
        return 0;
    }
    if (foreign(p)) {
        complain(me, who, "Dieses Programm ist f\x81r Windows oder OS/2. Das l\x84uft in der 7.x "
                 "noch nicht:\n", p);
        return 0;
    }
    if (ends(p, ".EXE") || ends(p, ".CMD") || ends(p, ".SCR") || dos_ext(p))
        ;
    else {                              /* sein Programm, sonst im Editor ansehen */
        static const char *const own[][2] = {
            { ".WRI", "WRITE" }, { ".TRM", "TERMINAL" }, { ".CAL", "CALENDAR" },
            { ".HLP", "WINHELP" }, { ".BMP", "PBRUSH" }, { ".CRD", "CARDFILE" }, { "", "NOTEPAD" }
        };
        unsigned i;
        for (i = 0; *own[i][0] && !ends(p, own[i][0]); i++)
            ;
        ui_copy(line, "C:\\DOS\\", sizeof line);
        ui_add(line, media_ext(p) ? "PLAYER" : own[i][1], sizeof line);
        ui_add(line, ".EXE \"", sizeof line);
        ui_add(line, p, sizeof line);
        ui_add(line, "\"", sizeof line);
        text = 1;
    }
    if (!ends(p, ".CMD") && !dos_ext(p) && !text)
        run_about(p, 0, 0, &flags);
    if (!text)
        *line = 0;
    if (!text && !(flags & DA_WINDOW)) {
        ui_copy(line, "C:\\DOS\\TERM.EXE /T\"", sizeof line);
        ui_add(line, title, sizeof line);
        ui_add(line, "\" ", sizeof line);
    }
    if (!text && (flags & DA_WINDOW || !ends(p, "\\CMD.EXE") || *args)) {
        const char *q = p;
        while (*q && *q != ' ')
            q++;
        q = *q ? "\"" : "";              /* sonst sucht CMD danach */
        ui_add(line, q, sizeof line);
        ui_add(line, p, sizeof line);
        ui_add(line, q, sizeof line);
        if (*args) {
            ui_add(line, " ", sizeof line);
            ui_add(line, args, sizeof line);
        }
    }
    if (*dir) {
        if (dir[1] == ':')
            DosSelectDisk((unsigned)(upper(*dir) - 'A'));
        DosQCurDir(was);
        if (DosChDir(dir)) {
            DosSelectDisk(disk);
            complain(me, who, "Das Arbeitsverzeichnis gibt es nicht: ", dir);
            return 0;
        }
    }
    if (small) {
        dsp_state(me->id, DS_NEXT);
        dsp_flush();
    }
    r = DosExecPgm(line, EXEC_DETACH);
    if (*dir) {
        DosChDir(was);
        DosSelectDisk(disk);
    }
    if (FAPI_FAILED(r)) {
        complain(me, who, "Startet nicht: ", p);
        return 0;
    }
    return 1;
}
