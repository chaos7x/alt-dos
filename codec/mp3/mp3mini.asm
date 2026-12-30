; SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
%define CO_WORK   MP3_WORK
%define CO_STACK  32768
%define CO_OUT    4608
%define CO_IN     8192
%define CO_FLAGS  1                     ; CF_FPU
%define CO_CPU    386
%define CO_NAME   "MP3 (minimp3)"
%define CO_FMTS   "MP3 MP2 MP1"
%include "codstart.inc"
