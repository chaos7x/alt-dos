/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Dialoge "Datei waehlen" und "Speichern unter" (braucht FAPI32) */
#include "fapi32.h"
#include "ui.h"
#include "uifile.h"

#define MAXF    400
#define NAME    40                      /* laengere Namen passen nicht herein */
static char file[MAXF][NAME], dirs[128][NAME], where[FAPI_PATHLEN + 4], name[FAPI_PATHLEN + 4];
static unsigned nf, nd;
static const char *ends;                /* ".EXE.CMD" oder "" */

static int upper(char a) { return (uint8_t)(a >= 'a' && a <= 'z' ? a - 32 : a); }
static int same(char a, char b) { return upper(a) == upper(b); }
static int fits(const char *s)          /* Endung in ends */
{
    unsigned n = ui_len(s), i, k;
    for (i = 0; ends[i]; i = k) {
        for (k = i + 1; ends[k] && ends[k] != '.'; k++)
            ;
        if (n > k - i) {
            unsigned j = 0;
            while (j < k - i && same(s[n - (k - i) + j], ends[i + j]))
                j++;
            if (j == k - i)
                return 1;
        }
    }
    return !*ends;
}
static void insert(char (*t)[NAME], unsigned *n, unsigned max, const char *s)
{
    unsigned i, k;
    if (*n == max || ui_len(s) >= NAME)
        return;
    for (i = *n; i; i--) {              /* der Reihe nach */
        for (k = 0; t[i - 1][k] && same(t[i - 1][k], s[k]); k++)
            ;
        if (upper(t[i - 1][k]) <= upper(s[k]))
            break;
        ui_copy(t[i], t[i - 1], NAME);
    }
    ui_copy(t[i], s, NAME);
    ++*n;
}
static void read_dir(void)
{
    struct fapi_dirent e;
    struct fapi_fsinfo f;
    unsigned i, r = 0, first;
    nf = nd = 0;
    if (where[3])
        ui_copy(dirs[nd++], "..", NAME);
    first = nd;
    for (i = 0; !(r = DosFindEntry(&e, i, where)); i++) {
        if (e.attr & 8 || (e.name[0] == '.' && (!e.name[1] || e.name[1] == '.')))
            continue;
        if (e.attr & 0x10) {
            unsigned n = nd - first;
            insert(dirs + first, &n, 100 - first, e.name);
            nd = first + n;
        } else if (fits(e.name))
            insert(file, &nf, MAXF, e.name);
    }
    for (i = 0; i < 26 && nd < 128; i++)
        if (i > 1 && !DosQFSInfo(i, &f)) {      /* Disketten nur von Hand */
            ui_copy(dirs[nd], "[-C-]", NAME);
            dirs[nd++][2] = (char)('A' + i);
        }
}
static const char *file_row(unsigned i) { return file[i]; }
static const char *dir_row(unsigned i) { return dirs[i]; }

enum { NAMED = 10, FILES, DIRS, PATH };
static struct ui_ctl c[] = {
    { .type = UT_LABEL, .x = 12, .y = 12, .w = 80, .h = 16, .text = "Datei&name:" },
    { .type = UT_EDIT, .id = NAMED, .x = 12, .y = 30, .w = 190, .h = 23, .text = name,
      .n = sizeof name },
    { .type = UT_LIST, .id = FILES, .x = 12, .y = 60, .w = 190, .h = 164, .row = file_row },
    { .type = UT_LABEL, .x = 214, .y = 12, .w = 170, .h = 16, .text = "&Verzeichnisse:" },
    { .type = UT_LIST, .id = DIRS, .x = 214, .y = 60, .w = 170, .h = 164, .row = dir_row },
    { .type = UT_LABEL, .id = PATH, .x = 214, .y = 34, .w = 170, .h = 16, .text = where },
    { .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END, .id = UI_OK, .x = 396, .y = 12,
      .w = 86, .h = 26, .text = "OK" },
    { .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL, .x = 396, .y = 44, .w = 86,
      .h = 26, .text = "Abbrechen" },
};
static void show(void)
{
    read_dir();
    c[2].n = nf;
    c[4].n = nd;
    c[2].value = c[4].value = -1;
    c[2].top = c[4].top = 0;
}
static void go(const char *s)
{
    unsigned n = ui_len(where);
    if (s[0] == '[' && s[1] == '-') {
        where[0] = s[2];
        where[3] = 0;
    } else if (s[0] == '.' && s[1] == '.') {
        while (n > 3 && where[n - 1] != '\\')
            n--;
        where[n > 3 ? n - 1 : 3] = 0;
    } else {
        if (n > 3)
            ui_add(where, "\\", sizeof where);
        ui_add(where, s, sizeof where);
    }
    show();
    ui_refresh(&c[2]);
    ui_refresh(&c[4]);
    ui_refresh(&c[5]);
}
static int hook(struct ui_ctl *w, unsigned what)
{
    if (w->id == FILES && w->value >= 0) {
        ui_copy(name, file[w->value], sizeof name);
        ui_refresh(&c[1]);
        return what & UI_CHANGED ? 0 : UI_OK;
    }
    if (w->id == DIRS && !(what & UI_CHANGED) && w->value >= 0) {
        go(dirs[w->value]);
        return 0;
    }
    if (w->id == UI_OK && !*name) {
        if (c[4].value >= 0)
            go(dirs[c[4].value]);
        return -1;
    }
    return 0;
}

static int choose(struct ui_win *owner, const char *title, char *path, unsigned max)
{
    unsigned i;
    if (!*where)
        ui_copy(where, "C:\\", sizeof where);
    show();
    if (ui_dialog(owner, title, 494, 238, c, sizeof c / sizeof *c, hook) != UI_OK)
        return 0;
    *path = 0;
    for (i = 0; name[i] && name[i] != ':' && name[i] != '\\'; i++)
        ;
    if (!name[i]) {                     /* ohne Pfad: aus dem Verzeichnis */
        ui_copy(path, where, max);
        if (where[3])
            ui_add(path, "\\", max);
    }
    ui_add(path, name, max);
    return 1;
}
int ui_file(struct ui_win *owner, const char *title, const char *endings, char *path,
            unsigned max)
{
    ends = endings;
    *name = 0;
    if (!*where)
        ui_copy(where, *endings ? "C:\\DOS" : "C:\\", sizeof where);
    return choose(owner, title, path, max);
}
int ui_file_save(struct ui_win *owner, char *path, unsigned max)
{
    unsigned i, at = 0, h;
    char t[FAPI_PATHLEN + 64];
    ends = "";
    for (i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == ':')
            at = i + 1;
    ui_copy(name, path + at, sizeof name);
    if (at > 2 && path[1] == ':') {     /* im selben Verzeichnis anfangen */
        ui_copy(where, path, at < sizeof where ? at : sizeof where);
        if (at == 3)
            ui_copy(where + 2, "\\", 2);
    }
    for (;;) {
        if (!choose(owner, "Speichern unter", path, max))
            return 0;
        h = DosOpen(path);
        if (FAPI_FAILED(h))
            return 1;
        DosClose(h);
        ui_copy(t, "Diese Datei gibt es schon:\n", sizeof t);
        ui_add(t, path, sizeof t);
        ui_add(t, "\n\nErsetzen?", sizeof t);
        if (ui_message(owner, "Speichern unter", t, UM_YESNO) == UI_YES)
            return 1;
    }
}
