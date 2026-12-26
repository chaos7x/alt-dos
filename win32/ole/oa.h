/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * OLEAUT32.DLL: gemeinsam fuer oleaut.c, oavar.c und oaarr.c
 */
#ifndef OA_H
#define OA_H
enum { T_EMPTY, T_NULL, T_I2, T_I4, T_R4, T_R8, T_CY, T_DATE, T_BSTR, T_DISP, T_ERROR, T_BOOL, T_VAR, T_UNK, T_DEC,
       T_I1 = 16, T_UI1, T_UI2, T_UI4, T_INT = 22, T_UINT };
#define T_ARRAY 0x2000
#define T_BYREF 0x4000

#define TYPEMIS  0x80020005L            /* DISP_E_TYPEMISMATCH            */
#define BADTYPE  0x80020008L            /* DISP_E_BADVARTYPE              */
#define OVERFL   0x8002000AL            /* DISP_E_OVERFLOW                */
#define BADINDEX 0x8002000BL            /* DISP_E_BADINDEX                */
#define LOCKED   0x8002000DL            /* DISP_E_ARRAYISLOCKED           */

typedef struct { u16 vt, r1, r2, r3; union { u32 l[2]; void *p; double d; } u; } VAR;
typedef struct { u32 n; long lb; } SAB;
typedef struct { u16 dims, feat; u32 size, locks; void *data; SAB b[1]; } SA;

void cpy(void *d, const void *s, u32 n);
u32 vt_size(u16 vt);
HRESULT disp_value(void *disp, u32 lc, VAR *o);
WCHAR * WINAPI SysAllocStringLen(const WCHAR *s, UINT n);
void WINAPI SysFreeString(WCHAR *b);
UINT WINAPI SysStringByteLen(WCHAR *b);
WCHAR * WINAPI SysAllocStringByteLen(const char *s, UINT n);
HRESULT WINAPI VariantClear(VAR *v);
HRESULT WINAPI VariantCopy(VAR *d, const VAR *s);
HRESULT WINAPI VariantCopyInd(VAR *d, const VAR *s);
HRESULT WINAPI VariantChangeTypeEx(VAR *d, VAR *s, LCID lc, u16 fl, u16 vt);
HRESULT WINAPI SafeArrayDestroy(SA *a);
HRESULT WINAPI SafeArrayCopy(SA *a, SA **o);
#endif
