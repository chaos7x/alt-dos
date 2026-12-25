/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - DDEML (USER32 Dde...) ueber gui/ddeml.c (docs/WIN32S.md).
 * HCONV, HSZ und HDDEDATA sind auf beiden Seiten dieselben 32-Bit-Werte;
 * umzusetzen sind Texte, Daten, CONVINFO und der Rueckruf (P_DDE).
 */
#include "w32.h"

DWORD API DdeCreateDataHandle(DWORD id, const BYTE FAR *src, DWORD n, DWORD off, DWORD item, WORD fmt, WORD fl);
DWORD API DdeAddData(DWORD hd, const BYTE FAR *src, DWORD n, DWORD off);
DWORD API DdeGetData(DWORD hd, BYTE FAR *dst, DWORD max, DWORD off);
BYTE FAR *API DdeAccessData(DWORD hd, DWORD FAR *size);
BOOL  API DdeFreeDataHandle(DWORD hd);
DWORD API DdeCreateStringHandle(DWORD id, LPCSTR s, short cp);
BOOL  API DdeFreeStringHandle(DWORD id, DWORD hsz);
BOOL  API DdeKeepStringHandle(DWORD id, DWORD hsz);
DWORD API DdeQueryString(DWORD id, DWORD hsz, LPSTR buf, DWORD n, short cp);
short API DdeCmpStringHandles(DWORD a, DWORD b);
WORD  API DdeInitialize(DWORD FAR *id, void FAR *cb, DWORD af, DWORD res);
BOOL  API DdeUninitialize(DWORD id);
WORD  API DdeGetLastError(DWORD id);
DWORD API DdeNameService(DWORD id, DWORD hsz1, DWORD hsz2, WORD cmd);
BOOL  API DdeEnableCallback(DWORD id, DWORD hc, WORD cmd);
DWORD API DdeConnect(DWORD id, DWORD svc, DWORD topic, void FAR *ctx);
DWORD API DdeConnectList(DWORD id, DWORD svc, DWORD topic, DWORD prev, void FAR *ctx);
DWORD API DdeQueryNextServer(DWORD l, DWORD prev);
BOOL  API DdeDisconnect(DWORD hc);
BOOL  API DdeDisconnectList(DWORD l);
DWORD API DdeReconnect(DWORD hc);
BOOL  API DdeSetUserHandle(DWORD hc, DWORD xid, DWORD user);
WORD  API DdeQueryConvInfo(DWORD hc, DWORD xid, BYTE FAR *ci);
DWORD API DdeClientTransaction(const BYTE FAR *data, DWORD n, DWORD hc, DWORD item, WORD fmt, WORD type,
                               DWORD tmo, DWORD FAR *res);
BOOL  API DdeAbandonTransaction(DWORD id, DWORD hc, DWORD xid);
BOOL  API DdePostAdvise(DWORD id, DWORD topic, DWORD item);

/* n Byte aus dem Fenster als Segment; 0 */
static WORD fetch(DWORD off, DWORD n)
{
    WORD s;
    if (n > 0xFFE0UL || !(s = seg_new((WORD)n + 1)))
        return 0;
    if (n)
        GET(off, MKFP(s, 0), (WORD)n);
    return s;
}
static DWORD __far __cdecl e_Initialize(DWORD pid, DWORD cb, DWORD af, DWORD res)
{
    DWORD id;
    WORD r;
    GET(pid, &id, 4);
    r = DdeInitialize(&id, (void FAR *)w32_mkproc(cb, P_DDE), af, res);
    PUT(pid, &id, 4);
    return r;
}
static DWORD __far __cdecl e_CreateStringHandle(DWORD id, DWORD s, DWORD cp)
{
    char b[256];
    return DdeCreateStringHandle(id, w32_text(s, b, sizeof(b)), LOWORD(cp) == 1200 ? 1004 : LOWORD(cp));
}
static DWORD __far __cdecl e_QueryString(DWORD id, DWORD h, DWORD p, DWORD n, DWORD cp)
{
    char b[256];
    DWORD r = DdeQueryString(id, h, b, sizeof(b), LOWORD(cp));
    if (p && n) {
        if (r >= n)
            r = n - 1;
        b[(WORD)r] = 0;
        PUT(p, b, (WORD)r + 1);
    }
    return r;
}
static DWORD __far __cdecl e_CreateDataHandle(DWORD id, DWORD p, DWORD n, DWORD off, DWORD item, DWORD fmt, DWORD fl)
{
    WORD s = p ? fetch(p + off, n) : 0;
    DWORD r = 0;
    if (!p || s)
        r = DdeCreateDataHandle(id, s ? (BYTE FAR *)MKFP(s, 0) : 0, n, 0, item, LOWORD(fmt), LOWORD(fl));
    if (s)
        seg_del(s);
    return r;
}
static DWORD __far __cdecl e_AddData(DWORD hd, DWORD p, DWORD n, DWORD off)
{
    WORD s = fetch(p, n);
    DWORD r;
    if (!s)
        return 0;
    r = DdeAddData(hd, (BYTE FAR *)MKFP(s, 0), n, off);
    seg_del(s);
    return r;
}
static DWORD __far __cdecl e_GetData(DWORD hd, DWORD p, DWORD max, DWORD off)
{
    DWORD all = 0, n;
    BYTE FAR *q = DdeAccessData(hd, &all);
    if (!q || off > all)
        return 0;
    n = all - off;
    if (!p)
        return n;
    if (n > max)
        n = max;
    if (n)
        PUT(p, q + (WORD)off, (WORD)n);
    return n;
}
/* Zugriff: eine Kopie in der Halde des Programms, bis Unaccess */
#define NACC 8
static struct { DWORD hd, h; WORD task; } __far acc[NACC];
static DWORD __far __cdecl e_UnaccessData(DWORD hd)
{
    WORD i;
    for (i = 0; i < NACC; i++)
        if (acc[i].h && acc[i].hd == hd && acc[i].task == ENV->dsel) {
            w32_gunlock(acc[i].h);
            w32_gfree(acc[i].h);
            acc[i].h = 0;
        }
    return 1;
}
static DWORD __far __cdecl e_AccessData(DWORD hd, DWORD pn)
{
    DWORD n = 0, p;
    WORD i;
    BYTE FAR *q = DdeAccessData(hd, &n);
    if (!q)
        return 0;
    if (pn)
        PUT(pn, &n, 4);
    e_UnaccessData(hd);
    for (i = 0; i < NACC && acc[i].h && acc[i].task == ENV->dsel; i++)
        ;                               /* fremde Reste: Programm vorbei  */
    if (i == NACC || !(acc[i].h = w32_galloc(0x42, n + 1)))
        return 0;
    acc[i].hd = hd;
    acc[i].task = ENV->dsel;
    p = w32_glock(acc[i].h);
    if (p && n)
        PUT(p, (void FAR *)DdeAccessData(hd, 0), (WORD)n);
    return p;
}
static DWORD __far __cdecl e_FreeDataHandle(DWORD hd)
{
    e_UnaccessData(hd);
    return DdeFreeDataHandle(hd);
}
static DWORD __far __cdecl e_CmpStringHandles(DWORD a, DWORD b) { return (long)DdeCmpStringHandles(a, b); }
static DWORD __far __cdecl e_FreeStringHandle(DWORD id, DWORD h) { return DdeFreeStringHandle(id, h); }
static DWORD __far __cdecl e_KeepStringHandle(DWORD id, DWORD h) { return DdeKeepStringHandle(id, h); }
static DWORD __far __cdecl e_Uninitialize(DWORD id) { return DdeUninitialize(id); }
static DWORD __far __cdecl e_GetLastError(DWORD id) { return DdeGetLastError(id); }
static DWORD __far __cdecl e_NameService(DWORD id, DWORD a, DWORD b, DWORD c) { return DdeNameService(id, a, b, LOWORD(c)); }
static DWORD __far __cdecl e_EnableCallback(DWORD id, DWORD h, DWORD c) { return DdeEnableCallback(id, h, LOWORD(c)); }
static DWORD __far __cdecl e_Connect(DWORD id, DWORD s, DWORD t, DWORD c) { (void)c; return DdeConnect(id, s, t, 0); }
static DWORD __far __cdecl e_ConnectList(DWORD id, DWORD s, DWORD t, DWORD prev, DWORD c)
{
    (void)c;
    return DdeConnectList(id, s, t, prev, 0);
}
static DWORD __far __cdecl e_QueryNextServer(DWORD l, DWORD p) { return DdeQueryNextServer(l, p); }
static DWORD __far __cdecl e_Disconnect(DWORD h) { return DdeDisconnect(h); }
static DWORD __far __cdecl e_DisconnectList(DWORD h) { return DdeDisconnectList(h); }
static DWORD __far __cdecl e_Reconnect(DWORD h) { return DdeReconnect(h); }
static DWORD __far __cdecl e_SetUserHandle(DWORD h, DWORD x, DWORD u) { return DdeSetUserHandle(h, x, u); }
static DWORD __far __cdecl e_AbandonTransaction(DWORD id, DWORD h, DWORD x) { return DdeAbandonTransaction(id, h, x); }
static DWORD __far __cdecl e_PostAdvise(DWORD id, DWORD t, DWORD i) { return DdePostAdvise(id, t, i); }
static DWORD __far __cdecl e_QueryConvInfo(DWORD h, DWORD x, DWORD p)
{
    BYTE b[44];
    DWORD a[24], n;
    WORD i;
    *(DWORD FAR *)b = 42;
    if (!DdeQueryConvInfo(h, x, b))
        return 0;
    fmemset(a, 0, sizeof(a));
    GET(p, &n, 4);
    if (n > sizeof(a))
        n = sizeof(a);
    fmemcpy(a, (void FAR *)b, 28);
    for (i = 0; i < 5; i++)             /* wFmt ... wLastError            */
        a[7 + i] = *(WORD FAR *)(b + 28 + 2 * i);
    a[12] = *(DWORD FAR *)(b + 38);
    a[0] = n;
    PUT(p, a, (WORD)n);
    return n;
}
static DWORD __far __cdecl e_ClientTransaction(DWORD p, DWORD n, DWORD h, DWORD item, DWORD fmt, DWORD type,
                                               DWORD tmo, DWORD pr)
{
    WORD s = 0;
    DWORD r, res = 0;
    if (p && n != 0xFFFFFFFFUL && !(s = fetch(p, n)))
        return 0;
    r = DdeClientTransaction(s ? (BYTE FAR *)MKFP(s, 0) : (BYTE FAR *)p, n, h, item, LOWORD(fmt), LOWORD(type), tmo, &res);
    if (s)
        seg_del(s);
    if (pr)
        PUT(pr, &res, 4);
    return r;
}

#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_ddetab[] = {      /* USER32: DDEML          */
    F("DdeInitializeA", e_Initialize, 4),
    F("DdeUninitialize", e_Uninitialize, 1),
    F("DdeGetLastError", e_GetLastError, 1),
    F("DdeCreateStringHandleA", e_CreateStringHandle, 3),
    F("DdeFreeStringHandle", e_FreeStringHandle, 2),
    F("DdeKeepStringHandle", e_KeepStringHandle, 2),
    F("DdeQueryStringA", e_QueryString, 5),
    F("DdeCmpStringHandles", e_CmpStringHandles, 2),
    F("DdeCreateDataHandle", e_CreateDataHandle, 7),
    F("DdeAddData", e_AddData, 4),
    F("DdeGetData", e_GetData, 4),
    F("DdeAccessData", e_AccessData, 2),
    F("DdeUnaccessData", e_UnaccessData, 1),
    F("DdeFreeDataHandle", e_FreeDataHandle, 1),
    F("DdeNameService", e_NameService, 4),
    F("DdeEnableCallback", e_EnableCallback, 3),
    F("DdeConnect", e_Connect, 4),
    F("DdeConnectList", e_ConnectList, 5),
    F("DdeQueryNextServer", e_QueryNextServer, 2),
    F("DdeDisconnect", e_Disconnect, 1),
    F("DdeDisconnectList", e_DisconnectList, 1),
    F("DdeReconnect", e_Reconnect, 1),
    F("DdeSetUserHandle", e_SetUserHandle, 3),
    F("DdeQueryConvInfo", e_QueryConvInfo, 3),
    F("DdeClientTransaction", e_ClientTransaction, 8),
    F("DdeAbandonTransaction", e_AbandonTransaction, 3),
    F("DdePostAdvise", e_PostAdvise, 3),
    { 0, 0, 0 }
};
