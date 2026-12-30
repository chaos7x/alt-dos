/* SPDX-License-Identifier: GPL-2.0-or-later */
/* was die Programme aus osfree/ von der C-Bibliothek brauchen (win.c) */
#ifndef CLIB_H
#define CLIB_H
#include <stddef.h>
#undef NULL
#define NULL 0
void *malloc(size_t n);
void  free(void *p);
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int   memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
char *strcpy(char *d, const char *s);
int   strcmp(const char *a, const char *b);
char *strrchr(const char *s, int c);
char *strstr(const char *s, const char *w);
int   sprintf(char *d, const char *f, ...);
int   sscanf(const char *s, const char *f, void *p);    /* nur ein %d oder %lx */
int   atoi(const char *s);
int   abs(int v);
int   rand(void);
void  srand(unsigned v);
int   toupper(int c);
#define _fmemcpy memcpy
#define _fmemset memset
#endif
