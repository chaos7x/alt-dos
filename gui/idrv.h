/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - installierbare Treiber (idrv.c) */
WORD  API OpenDriver(LPCSTR name, LPCSTR sect, DWORD lp);
LONG  API CloseDriver(WORD h, DWORD a, DWORD b);
LONG  API SendDriverMessage(WORD h, WORD m, DWORD a, DWORD b);
DWORD drv_call(void FAR *fn, DWORD id, WORD h, WORD m, DWORD a, DWORD b);
