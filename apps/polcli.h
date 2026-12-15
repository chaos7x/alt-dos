/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Richtlinien lesen (Gruppenrichtlinie, docs/REGISTRY.md): ein Wert aus
 * HKLM/HKCU ueber \PIPE\REGISTRY, ohne REGSRV zu starten und ohne die
 * ganze Kundenbibliothek regcli (fuer CMD und andere knappe Programme).
 * Laeuft kein Dienst, gibt es keine Richtlinie: Vorgabe zurueck.
 */
#ifndef POLCLI_H
#define POLCLI_H

/* Pfad mit Hauptschluessel ("HKCU\\Software\\Policies\\..."), Wertname */
unsigned long pol_dword(const char *path, const char *name, unsigned long def);
/* REG_SZ/REG_EXPAND_SZ als ANSI (Zeichen ueber 255 -> '?'), 0 = gelesen */
int pol_str(const char *path, const char *name, char *buf, unsigned n);

#endif
