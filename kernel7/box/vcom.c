/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: COM und LPT samt INT 14h und 17h, das Modul der 6.x */
#define MOD_INIT vcom_init
#include "module.h"
#include "../../drivers/vcom.c"
