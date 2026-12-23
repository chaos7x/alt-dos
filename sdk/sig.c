/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* FAPI.LIB: Signalweiche fuer DosSetSigHandler (apps/fapi.h) */
#define FAPI_LIB
#include "../apps/fapi.h"

sig_fn sig_user;
void sig_tramp(unsigned sig)
{
    sig_user(sig);
    fapi_call(FAPI_SIGRETURN, 0, 0, 0);
}
