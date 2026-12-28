/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Vorgaben fuer WIN.INI [sounds]: gelten, solange ein Eintrag fehlt
 * (Beschreibung in ANSI, nur fuer die Systemsteuerung) */
#ifndef SOUNDS_H
#define SOUNDS_H
#ifndef SND_ASYNC                       /* PROGMAN: ohne atgui.h */
#define SND_SYNC        0
#define SND_ASYNC       1
#define SND_NODEFAULT   2
unsigned GuiPlaySound(const char *name, unsigned fl);
#else
static const struct { const char *key, *file, *desc; } snd_def[] = {
    { "SystemDefault",     "BELL.WAV",     "Standard" },
    { "SystemExclamation", "NOTICE.WAV",   "Hinweis" },
    { "SystemStart",       "ATSTART.WAV",  "Oberfl\xE4" "che starten" },
    { "SystemExit",        "ATEND.WAV",    "Oberfl\xE4" "che beenden" },
    { "SystemHand",        "STOP.WAV",     "Kritischer Abbruch" },
    { "SystemQuestion",    "QUESTION.WAV", "Frage" },
    { "SystemAsterisk",    "STAR.WAV",     "Sternchen" },
};
#define NSNDDEF ((int)(sizeof snd_def / sizeof *snd_def))
#endif
#endif
