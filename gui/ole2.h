/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - gemeinsame Definitionen von OLE 2 (gui/ole2.c: COMPOBJ und
 * OLE2, gui/stg.c: STORAGE und Speicherstroeme). Fehlercodes wie im
 * 16-Bit-SDK; Namen sind ANSI (char), nicht Unicode wie unter Win32.
 */
#ifndef OLE2_H
#define OLE2_H

WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalReAlloc(WORD h, DWORD size, WORD flags);
WORD  API GlobalFree(WORD h);
DWORD API GlobalSize(WORD h);
DWORD API GlobalLock(WORD h);
void  API hmemcpy(void FAR *d, const void FAR *s, DWORD n);
long __cdecl call16c(void FAR *fn, WORD ds, WORD nw, WORD FAR *w);

typedef DWORD HRES;
#define S_OK                  0x00000000UL
#define S_FALSE               0x00000001UL
#define E_NOTIMPL             0x80000001UL
#define E_OUTOFMEMORY         0x80000002UL
#define E_INVALIDARG          0x80000003UL
#define E_NOINTERFACE         0x80000004UL
#define E_FAIL                0x80000008UL
#define CO_E_CLASSSTRING      0x800401F3UL
#define REGDB_E_CLASSNOTREG   0x80040154UL
#define REGDB_E_READREGDB     0x80040150UL
#define CLIPBRD_E_CANT_OPEN   0x800401D0UL
#define DRAGDROP_S_CANCEL     0x00040101UL
#define OLE_E_NOTRUNNING      0x80040005UL
#define STG_E_INVALIDFUNCTION 0x80030001UL
#define STG_E_FILENOTFOUND    0x80030002UL
#define STG_E_ACCESSDENIED    0x80030005UL
#define STG_E_INSUFFICIENTMEMORY 0x80030008UL
#define STG_E_INVALIDPOINTER  0x80030009UL
#define STG_E_NOMOREFILES     0x80030012UL
#define STG_E_WRITEFAULT      0x8003001DUL
#define STG_E_READFAULT       0x8003001EUL
#define STG_E_SHAREVIOLATION  0x80030020UL
#define STG_E_LOCKVIOLATION   0x80030021UL
#define STG_E_FILEALREADYEXISTS 0x80030050UL
#define STG_E_INVALIDPARAMETER 0x80030057UL
#define STG_E_MEDIUMFULL      0x80030070UL
#define STG_E_INVALIDHEADER   0x800300FBUL
#define STG_E_INVALIDNAME     0x800300FCUL
#define STG_E_INVALIDFLAG     0x800300FFUL
#define STG_E_REVERTED        0x80030102UL

typedef struct { DWORD d1; WORD d2, d3; BYTE d4[8]; } GUID16;
typedef void FAR *PUNK;                         /* Zeiger auf Objekt (vtbl zuerst) */

/* Methode k eines (fremden oder eigenen) Objekts, cdecl: w[0..1] setzt
   ole_meth auf das Objekt, w[2..nw-1] sind die Argumente in Worten */
DWORD ole_meth(PUNK o, WORD k, WORD nw, WORD FAR *w);
short ole_gcmp(const void FAR *a, const void FAR *b);   /* 0: gleich */
int   ole_isiid(const GUID16 FAR *r, WORD n);   /* {0000nnnn-0000-0000-C000-000000000046} */
void FAR *ole_malloc(DWORD n);                  /* ueber IMalloc der Task */
void  ole_mfree(void FAR *p);
void  ole_log(const char __far *s);
WORD  ole_gstr(const GUID16 FAR *g, char FAR *s); /* {...}, 38 Zeichen + 0 */
HRES API CLSIDFromString(LPCSTR s, GUID16 FAR *id);
PUNK  ole_xwrap(PUNK o, int t, const GUID16 FAR *iid); /* olerpc.c */
void  ole_xtask_end(int t);
void  ole_clip_task_end(int t);                  /* oleclip.c */
void  ole_mon_task_end(int t);                   /* olemon.c */
void  ole_stg_task_end(int t);                   /* stg.c */
void  ole_drag_task_end(int t);                  /* oleclip.c */
void  ole_ip_task_end(int t);                    /* oleip.c */
HRES  ole_enum_adv(const WORD FAR *r, WORD n, PUNK FAR *pp);   /* oleadv.c: IEnumSTATDATA */
DWORD ole_tcall(int t, PUNK o, WORD k, WORD nw, const WORD FAR *a);
HRES  ole_xqi(PUNK o, int t, const GUID16 FAR *iid, void FAR * FAR *pv);
HRES API CoFileTimeNow(DWORD FAR *ft);
HRES API CoCreateInstance(const GUID16 FAR *id, PUNK outer, DWORD ctx, const GUID16 FAR *iid,
                          void FAR * FAR *pv);

/* odisp.c: Aufruf einer Methode wie DispInvoke (auch fuer gui/otlb.c) */
typedef struct { char FAR *nm; WORD vt; } OD_PD;
typedef struct { char FAR *nm; OD_PD FAR *pd; long id; WORD im, cc, na, fl, vr; } OD_MD;
HRES od_call(void FAR *inst, OD_MD FAR *m, WORD fl, void FAR *dp, void FAR *res, WORD FAR *perr);

#define IID_IUNKNOWN      0x0000
#define IID_ILOCKBYTES    0x000A
#define IID_ISTORAGE      0x000B
#define IID_ISTREAM       0x000C
#define IID_IENUMSTATSTG  0x000D
#define IID_IPERSISTSTG   0x010A

#endif
