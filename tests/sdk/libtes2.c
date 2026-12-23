/* SPDX-License-Identifier: GPL-2.0-or-later */
/* zweite C-Datei zu libtest.c: bindet dieselben Header ein */
#define FAPI_LIB
#include "../../apps/fapi.h"
#include "../../apps/fapios2.h"

unsigned zwei_env(void)
{
    char *p;
    unsigned r = DosScanEnv("PATH", &p);
    return r ? r : DosScanEnv("GIBTSNICHT", &p) == 203 ? 0 : 1;
}
