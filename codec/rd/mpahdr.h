/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/* mpahdr.h - Kopf eines MPEG-Tonrahmens, fuer MPEG.RDR und TS.RDR */
/* Tonrahmen mit Kopf p: Bitrate / 1000, 0 = kein Kopf */
static unsigned audkbit(const u8 RD_FAR *p)
{
    unsigned v = p[1] >> 3 & 3, l = p[1] >> 1 & 3, r = p[2] >> 4;
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0 || v == 1 || !l || (p[2] >> 2 & 3) == 3 ||
        r == 15 || !r)
        return 0;
    if (v != 3)
        return l == 3 ? r == 1 ? 32 : r < 5 ? r + 4 << 3 : r < 13 ? r << 4 : r - 6 << 5 :
               r < 9 ? r << 3 : r - 4 << 4;
    if (l == 3)
        return r << 5;
    if (l == 2)
        return r == 1 ? 32 : r < 5 ? r + 4 << 3 : r < 9 ? r << 4 : r < 13 ? r - 4 << 5 : r - 8 << 6;
    return r < 6 ? r + 3 << 3 : r < 10 ? r - 1 << 4 : r < 14 ? r - 5 << 5 : 320;
}
