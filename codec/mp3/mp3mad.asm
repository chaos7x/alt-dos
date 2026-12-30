; SPDX-License-Identifier: GPL-2.0-or-later
%define CO_WORK   MP3_WORK
%define CO_STACK  16384
%define CO_OUT    4608
%define CO_IN     8192
%define CO_FLAGS  4 | 8                 ; CF_HALF, CF_MONO
%define CO_CPU    386
%define CO_NAME   "MP3 (libmad)"
%define CO_FMTS   "MP3 MP2 MP1"
%include "codstart.inc"
