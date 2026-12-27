/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mnt.h - eingehaengte Laufwerke (MOUNT=, JOIN) beim Baumlauf erkennen.
 *
 * Fuer Programme ist ein eingehaengtes Laufwerk ein gewoehnliches
 * Verzeichnis. Wer Baeume loescht oder verschiebt, muss davor fragen,
 * sonst nimmt er den Inhalt des anderen Laufwerks mit. */
#ifndef MNT_H
#define MNT_H
#define NMNT    40              /* >= NVOL des Kernels                   */

/* Pfad ohne SUBST, "." und "..", wie ihn DosQJoin nennt */
void real_path(const char *p, char *o);
/* Haengt an path selbst ein Laufwerk (1) oder tiefer darunter (2)?
   0 = nein. path darf relativ sein. */
int  mounted(const char *path);
#endif
