/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Protokollschicht der Win16-Vergleichstests R_*.EXE
 * (docs/WIN16-TEST.md, Teil B). Die Tests bewerten nichts, sie schreiben
 * Werte: eine Zeile je Fall, "Schluessel Wert". Dieselbe EXE laeuft unter
 * Windows 3.1 und unter AT-DOS, tools/w16cmp.py vergleicht die Protokolle.
 * Nur Exporte des Windows-3.1-SDK fest einbinden (build.sh prueft mit
 * tools/w16cov.py --check31).
 */
#ifndef W16LOG_H
#define W16LOG_H
#include <windows.h>

void lg_open(HINSTANCE hi, LPCSTR name);    /* NAME.LOG neben der EXE      */
void lg_close(void);
void lg_group(LPCSTR g);                    /* Vorsatz der Schluessel      */
void lg_num(LPCSTR k, long v);              /* dezimal                     */
void lg_hex(LPCSTR k, DWORD v);             /* hexadezimal                 */
void lg_yes(LPCSTR k, int c);               /* ja/nein                     */
void lg_str(LPCSTR k, LPCSTR s);            /* Zeichenkette (Steuerz. \xx) */
void lg_bytes(LPCSTR k, const BYTE FAR *b, int n);
void lg_rect(LPCSTR k, const RECT FAR *r);
void lg_env(LPCSTR k, long v);              /* Umgebung (env.*), nur gegenuebergestellt */
void lg_raw(LPCSTR k, LPCSTR v);            /* Wert unveraendert (Folgen)  */
void lg_note(LPCSTR s);                     /* Kommentarzeile "# ..."      */
void lg_dir(LPSTR buf, LPCSTR file);        /* Pfad neben der EXE          */
extern char lg_buf[256];

#endif
