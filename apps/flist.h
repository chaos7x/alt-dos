/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Dateien zu einem Muster: erst alle Namen sammeln, dann bearbeiten. Wer
 * waehrend DosFindEntry im selben Verzeichnis anlegt oder loescht (GZIP,
 * XZ, COMPRESS), verschiebt die Zaehlung und uebergeht Dateien.
 */
#ifndef FLIST_H
#define FLIST_H

/* fn fuer jede Datei in dir, die auf pat passt; liefert die Zahl der
   Treffer. *more = 1: die Liste war voll, der Rest fehlt */
unsigned list_each(const char *dir, const char *pat,
                   void (*fn)(const char *path, struct fapi_dirent *e), int *more);

/* Datei schliessen; sync: vorher alles auf den Datentraeger (danach wird
   die Quelle geloescht). 1 = Schreibfehler */
int end_file(unsigned h, int sync);

#endif
