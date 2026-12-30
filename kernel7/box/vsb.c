/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: Sound Blaster 16, AdLib und MPU-401, das Modul der 6.x */
#define MOD_INIT vsb_init
#include "module.h"
#undef ticks
#define ticks() box_10ms()              /* Kerneltakt der 6.x: 10 ms */
unsigned box_10ms(void);
unsigned opl_in(unsigned p);
void opl_out7(unsigned p, unsigned char v);
#define inp(p)      opl_in(p)
#define outp(p, v)  opl_out7(p, v)
#define inw(p)      0xFFFF              /* nur fuer den EMU8000, den es hier nicht gibt */
#define outw(p, v)  ((void)(p))
#define cli()
#define sti()
#include "../../include/fapi_abi.h"
#include "../../drivers/vsb.c"
