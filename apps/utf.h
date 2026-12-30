/* SPDX-License-Identifier: GPL-2.0-or-later */
/* utf.c: UTF-8 (Kerberos, LDAP, Gruppenrichtlinien) <-> CP437 */
#ifndef UTF_H
#define UTF_H
unsigned utf_get(const unsigned char **p, const unsigned char *e);
char     uni_437(unsigned u);
void     utf_437(char *d, unsigned max, const void *v, unsigned n);
void     utf_from(const char *s, char *d, unsigned max);
#endif
