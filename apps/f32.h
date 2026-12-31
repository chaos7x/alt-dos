/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Native API der 7.x, soweit FAPI32S.EXE sie kennt (docs/FAPI32S.md). Nummern
 * und Strukturen aus kernel7/include/nkapi.h (Zweig 7.x, a71e9c00), auf 16
 * Bit abgeschrieben. Aendert sich dort eine davon, laufen alte Programme
 * hier nicht mehr - sie gelten deshalb als festgeschrieben.
 */
#ifndef F32_H
#define F32_H

typedef unsigned long  u32;
typedef unsigned short u16;
typedef unsigned char  u8;

#define NK_INT         0xC0

#define NK_EXIT          0
#define NK_WRITE         1
#define NK_CLOSE         2
#define NK_CREATE        3
#define NK_SIGNAL        4
#define NK_RESET         5
#define NK_WAIT          6
#define NK_PROC_START    7
#define NK_PROC_KILL     8
#define NK_PROC_INFO     9
#define NK_THREAD_START 10
#define NK_THREAD_EXIT  11
#define NK_YIELD        12
#define NK_MEM_ALLOC    13
#define NK_MEM_FREE     14
#define NK_MEM_PROTECT  15
#define NK_CLOCK        16
#define NK_FILTER       17
#define NK_SYSINFO      18
#define NK_OPEN         19
#define NK_READ         20
#define NK_READDIR      21
#define NK_FILEINFO     22
#define NK_VOLINFO      23
#define NK_REMOVE       24
#define NK_RENAME       25
#define NK_SETINFO      26
#define NK_SYNC         27
#define NK_PIPE         28
#define NK_DUP          29
#define NK_SETTIME      30
#define NK_SHUTDOWN     31
#define NK_CON_INFO     32
#define NK_CON_SET      33
#define NK_CON_DRAW     34
#define NK_PROC_NEXT    35
#define NK_PROC_OPEN    37
#define NK_VOLSET       38
#define NK_DISKINFO     39
#define NK_CONNECT      54
#define NK_KEYRATE      57
#define NK_CON_READ     62

#define NKO_EVENT        0
#define NKO_EVENT_AUTO   1
#define NKO_SEM          2
#define NKO_MUTEX        3
#define NKO_BREAK        4
#define NKO_CONSOLE      5
#define NKO_NULL         6

#define NKF_WRITE        0x01
#define NKF_CREATE       0x02
#define NKF_EXCL         0x04
#define NKF_TRUNC        0x08
#define NKF_DIR          0x10
#define NKF_APPEND       0x20
#define NKF_VOLUME       0x40

#define NKP_W            2
#define NK_POS           0xFFFFFFFFUL
#define NK_COLOR         0xFFFFFFFDUL
#define NK_FOREVER       0xFFFFFFFFUL
#define NK_PATHMAX       1024
#define NK_ARGMAX        512
#define NK_ENVMAX        3072

#define NKI_SIZE         1
#define NKI_ATTR         2
#define NKI_TIME         4
#define NKI_POS          8

#define NKH_FILE         0
#define NKH_CONSOLE      1
#define NKH_PIPE         2
#define NKH_NULL         3

#define NKB_TIED         1
#define NKB_CONSOLE      2
#define NKB_NOCONSOLE    4

#define NKS_RUN          0
#define NKS_EXIT         1
#define NKS_KILLED       2

#define NKC_FULL         1
#define NKC_HIDDEN       2
#define NKC_FRONT        4
#define NKC_SET_CURSOR   1
#define NKC_SET_FULL     2
#define NKC_SET_TITLE    4

#define NKV_DIRTY        1
#define NKV_RAW          4
#define NKV_NOMEDIA     16
#define NKV_FLOPPY      32
#define NKV_CD          64
#define NKV_SERVED     128
#define NKV_FSRO       512
#define NKV_GPT       1024

#define NKQ_SELF         1
#define NKQ_FIXED        2
#define NKQ_READY        8

#define NK_E_NOCALL     (-1)
#define NK_E_ARG        (-2)
#define NK_E_PTR        (-3)
#define NK_E_HANDLE     (-4)
#define NK_E_NOMEM      (-5)
#define NK_E_TIMEOUT    (-6)
#define NK_E_NOTFOUND   (-7)
#define NK_E_FORMAT     (-8)
#define NK_E_DENIED     (-9)
#define NK_E_INTR       (-10)
#define NK_E_IO         (-11)
#define NK_E_EXISTS     (-12)
#define NK_E_FULL       (-13)
#define NK_E_BUSY       (-14)
#define NK_E_NOTEMPTY   (-15)
#define NK_E_VOLUME     (-16)
#define NK_E_PIPE       (-17)
#define NK_E_NOMEDIA    (-18)
#define NK_E_NONET      (-19)
#define NK_E_RESET      (-20)

#pragma pack(push, 1)
struct nk_fileinfo {
    u32 size_lo, size_hi, attr, mtime, kind, pos_lo, pos_hi;
};
struct nk_volinfo {
    u32 total_kb, free_kb;
    char fs[8], label[36];
    u32 serial, flags, start_lo, start_hi, sectors_lo, sectors_hi;
    u8  type, spt;
    u16 heads;
    u32 disk;
};
struct nk_diskinfo {
    u32 sectors_lo, sectors_hi;
    char name[12];
    u32 flags, volumes;
    u16 cyls, heads, spt, sector;
};
struct nk_start {
    u32 name, name_len, args, args_len;
    long std[3];
    u32 filter_lo, filter_hi, env, env_len, flags;
    long con;
    u32 prio;
};
struct nk_procinfo {
    u32 state;
    long rc;
    u32 fault, fault_addr, fault_ip;
};
struct nk_sysinfo {
    u32 free_pages, threads, procs, switches, cache_pages, total_pages,
        dirty_pages, time, idle_pages, cache_hits, cache_misses, kernel_pages,
        object_pages, stack_pages, table_pages, space_pages, low_kb, lost;
};
struct nk_procstat {
    u32 id, parent, threads, handles, code_pages, data_pages, stack_pages,
        alloc_pages, file, volume, session, flags, cpu_lo, cpu_hi, age_lo, age_hi;
    char name[16], args[64];
};
struct nk_coninfo {
    u32 cols, rows, row, col, flags, mods;
    char title[32];
};
#pragma pack(pop)
#endif
