/* SPDX-License-Identifier: GPL-2.0-or-later */
/* acm.h - Strukturen und Werte des Audio Compression Manager fuer Win16
   (MSACM.DLL, gui/acm.c, docs/CODEC.md "ACM"). Aus der Beschreibung des
   Multimedia-SDK; Anordnung wie bei 2 Byte Ausrichtung. */
#ifndef ACM_H
#define ACM_H
#include <windows.h>
#include <mmsystem.h>

#pragma pack(push, 2)
typedef struct {                        /* WAVEFORMATEX                      */
    WORD  wFormatTag, nChannels;
    DWORD nSamplesPerSec, nAvgBytesPerSec;
    WORD  nBlockAlign, wBitsPerSample, cbSize;
} WFX;
typedef struct {
    DWORD cbStruct, fccType, fccComp;
    WORD  wMid, wPid;
    DWORD vdwACM, vdwDriver, fdwSupport, cFormatTags, cFilterTags;
    HICON hicon;
    char  szShortName[32], szLongName[128], szCopyright[80], szLicensing[128],
          szFeatures[512];
} ACMDRIVERDETAILS;
typedef struct {
    DWORD cbStruct, dwFormatTagIndex, dwFormatTag, cbFormatSize, fdwSupport,
          cStandardFormats;
    char  szFormatTag[48];
} ACMFORMATTAGDETAILS;
typedef struct {
    DWORD cbStruct, dwFormatIndex, dwFormatTag, fdwSupport;
    WFX FAR *pwfx;
    DWORD cbwfx;
    char  szFormat[128];
} ACMFORMATDETAILS;
typedef struct {
    DWORD cbStruct, fdwStatus, dwUser;
    BYTE FAR *pbSrc;
    DWORD cbSrcLength, cbSrcLengthUsed, dwSrcUser;
    BYTE FAR *pbDst;
    DWORD cbDstLength, cbDstLengthUsed, dwDstUser, dwReservedDriver[10];
} ACMSTREAMHEADER;
#pragma pack(pop)

#define ACMERR_NOTPOSSIBLE  512
#define ACMERR_BUSY         513
#define ACMERR_UNPREPARED   514
#define ACMERR_CANCELED     515

#define ACMDRIVERDETAILS_SUPPORTF_CODEC      1L
#define ACMDRIVERDETAILS_SUPPORTF_CONVERTER  2L

#define ACM_FORMATENUMF_WFORMATTAG      0x00010000L     /* auch FORMATSUGGESTF */
#define ACM_FORMATENUMF_NCHANNELS       0x00020000L
#define ACM_FORMATENUMF_NSAMPLESPERSEC  0x00040000L
#define ACM_FORMATENUMF_WBITSPERSAMPLE  0x00080000L
#define ACM_FORMATENUMF_CONVERT         0x00100000L
#define ACM_FORMATENUMF_SUGGEST         0x00200000L

#define ACM_STREAMOPENF_QUERY           1L
#define ACM_STREAMOPENF_ASYNC           2L
#define ACM_STREAMCONVERTF_START        0x10L
#define ACM_STREAMCONVERTF_END          0x20L
#define ACMSTREAMHEADER_STATUSF_DONE     0x00010000L
#define ACMSTREAMHEADER_STATUSF_PREPARED 0x00020000L
#endif
