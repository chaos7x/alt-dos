/* SPDX-License-Identifier: GPL-2.0-or-later */
/* acq.h - Auftragsliste fuer die 2D-Einheit (acq.c, gdi.c) */
extern BYTE acq_on, acq_buf[];
extern WORD acq_n;
extern void acq_send(void);             /* gdi.c                          */
extern void acq_fill(short x, short y, short w, short h, DWORD c, BYTE rop);
extern void acq_line(const struct ddi_lline FAR *l);
extern BYTE *acq_bits(short x, short y, short w, short h, WORD st);
extern BYTE *acq_mono(short x, short y, short w, short h, DWORD fg, DWORD bg, BYTE fl);
extern void acq_copy(short sx, short sy, short dx, short dy, short w, short h, BYTE r);
extern BYTE acq_o;
extern void acq_open(short x0, short y0, short x1, short y1, const RECT FAR *c, DWORD fg);
extern void acq_put(short x, short y, const BYTE FAR *s, short w, short h, WORD pitch);
struct ttg;
extern WORD acq_str(const struct ttg FAR *tab, LPCSTR s, WORD n, const short FAR *dx,
                    short FAR *px, short base);
extern BYTE acq_close(void);
