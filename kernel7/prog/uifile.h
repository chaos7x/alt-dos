/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Dialog "Datei waehlen" */
#ifndef UIFILE_H
#define UIFILE_H
#include "ui.h"
/* endings: ".EXE.CMD", "" = alle. 1 = path ist gewaehlt */
int ui_file(struct ui_win *owner, const char *title, const char *endings, char *path,
            unsigned max);
#endif
