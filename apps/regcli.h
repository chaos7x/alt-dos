/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Kundenbibliothek der Registrierungsdatenbank (docs/REGISTRY.md): spricht
 * den Dienst REGSRV.EXE ueber \PIPE\REGISTRY. Namen und Zeichenketten der
 * Aufrufer sind ANSI (Windows-1252, wie Win16/Win32 "A"); rc_oem(1)
 * schaltet auf die OEM-Codepage um (437/850, Textwerkzeuge wie REG.EXE).
 * Fehler wie Win32 (ERROR_*). Laeuft kein Dienst, liefern alle Aufrufe
 * ERROR_SERVICE_NOT_ACTIVE - die Programme nehmen dann ihre Vorgaben.
 *
 * Fuer Programme (nicht GUI.EXE) gibt es die Win32-Namen als Makros.
 */
#ifndef REGCLI_H
#define REGCLI_H
#include "../include/regproto.h"

#define RC_FAR __far
typedef unsigned long HKEY_T;

#define ERROR_SUCCESS               0L
#define ERROR_FILE_NOT_FOUND        2L
#define ERROR_ACCESS_DENIED         5L
#define ERROR_INVALID_HANDLE        6L
#define ERROR_OUTOFMEMORY           14L
#define ERROR_NOT_SUPPORTED         50L
#define ERROR_INVALID_PARAMETER     87L
#define ERROR_MORE_DATA             234L
#define ERROR_NO_MORE_ITEMS         259L
#define ERROR_KEY_DELETED           1018L
#define ERROR_CHILD_MUST_BE_VOLATILE 1021L
#define ERROR_SERVICE_NOT_ACTIVE    1062L
#define ERROR_CANTWRITE             1013L
#define ERROR_BADKEY                1010L
#define ERROR_ALREADY_EXISTS        183L

struct rc_info {                    /* RegQueryInfoKey                    */
    unsigned long nsub, maxsub, maxclass, nval, maxvname, maxvdata;
    unsigned long time_lo, time_hi; /* FILETIME                           */
    unsigned long flags;            /* 2 fluechtig, 4 Verweis             */
};

int  rc_avail(void);                                   /* Dienst da?      */
void rc_nostart(void);              /* nur fragen, Dienst nicht starten   */
void rc_oem(int on);
long rc_open(HKEY_T k, const char RC_FAR *sub, unsigned long opt, HKEY_T RC_FAR *res);
long rc_create(HKEY_T k, const char RC_FAR *sub, const char RC_FAR *cls,
               unsigned long opt, HKEY_T RC_FAR *res, unsigned long RC_FAR *disp);
long rc_close(HKEY_T k);
long rc_query(HKEY_T k, const char RC_FAR *name, unsigned long RC_FAR *type,
              unsigned char RC_FAR *data, unsigned long RC_FAR *len);
long rc_set(HKEY_T k, const char RC_FAR *name, unsigned long type,
            const unsigned char RC_FAR *data, unsigned long len);
long rc_delval(HKEY_T k, const char RC_FAR *name);
long rc_delkey(HKEY_T k, const char RC_FAR *sub);
long rc_rename(HKEY_T k, const char RC_FAR *sub, const char RC_FAR *nname);
extern unsigned long rc_kflags;     /* nach rc_enumkey: 2 fluechtig, 4 Verweis,
                                       100h hat Unterschluessel           */
long rc_enumkey(HKEY_T k, unsigned long i, char RC_FAR *name, unsigned long n,
                unsigned long RC_FAR *ft);    /* ft: 2 DWORD oder 0       */
long rc_enumval(HKEY_T k, unsigned long i, char RC_FAR *name, unsigned long RC_FAR *nlen,
                unsigned long RC_FAR *type, unsigned char RC_FAR *data,
                unsigned long RC_FAR *dlen);
long rc_info(HKEY_T k, struct rc_info RC_FAR *ri);
long rc_flush(void);
long rc_import(const char RC_FAR *path, unsigned long RC_FAR *nkeys);
long rc_export(HKEY_T k, const char RC_FAR *path);
/* voller Pfad "HKEY_LOCAL_MACHINE\..." bzw. HKLM\... -> Hauptschluessel
   und Rest; -1 = kein bekannter Hauptschluessel */
int  rc_root(const char RC_FAR *path, HKEY_T RC_FAR *root, const char RC_FAR * RC_FAR *rest);
unsigned long rc_get_dword(const char RC_FAR *path, const char RC_FAR *name, unsigned long def);
long rc_set_dword(const char RC_FAR *path, const char RC_FAR *name, unsigned long v);
long rc_get_str(const char RC_FAR *path, const char RC_FAR *name, char RC_FAR *buf, unsigned n);
long rc_set_str(const char RC_FAR *path, const char RC_FAR *name, const char RC_FAR *s);
/* REG_SZ eines offenen Schluessels als ANSI; n: Puffer, -> Laenge mit 0 */
long rc_get_sz(HKEY_T h, const char RC_FAR *name, char RC_FAR *buf, unsigned long RC_FAR *n);
long rc_set_sz(HKEY_T h, const char RC_FAR *name, const char RC_FAR *s, unsigned long n); /* n = -1: bis 0 */

#ifndef REGCLI_NO_WIN32
#define RegOpenKeyEx(k, s, o, sam, r)               rc_open(k, s, o, r)
#define RegCreateKeyEx(k, s, rsv, c, o, sam, sa, r, d) rc_create(k, s, c, o, r, d)
#define RegCloseKey(k)                              rc_close(k)
#define RegQueryValueEx(k, n, rsv, t, d, l)         rc_query(k, n, t, d, l)
#define RegSetValueEx(k, n, rsv, t, d, l)           rc_set(k, n, t, d, l)
#define RegDeleteValue(k, n)                        rc_delval(k, n)
#define RegDeleteKey(k, s)                          rc_delkey(k, s)
#define RegFlushKey(k)                              rc_flush()
#endif
#endif
