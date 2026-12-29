/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - das Wenige aus UEFI, das der Startlader braucht
 *
 * Nach der UEFI-Spezifikation 2.10 geschrieben. Ungenutzte Eintraege der
 * Tabellen stehen als void *, damit die Lagen stimmen. */
#ifndef EFI_H
#define EFI_H

#include <stdint.h>

typedef uint64_t efi_status;
#define EFI_ERR(n)              (0x8000000000000000ULL | (n))
#define EFI_INVALID_PARAMETER   EFI_ERR(2)
#define EFI_LOAD_ERROR          EFI_ERR(1)
#define EFI_BUFFER_TOO_SMALL    EFI_ERR(5)

typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } efi_guid;
typedef struct { uint64_t sig; uint32_t rev, size, crc, res; } efi_hdr;

typedef struct efi_out {
    void *reset;
    efi_status (*print)(struct efi_out *, const uint16_t *);
    void *test, *query, *set_mode, *attr;
    efi_status (*clear)(struct efi_out *);
} efi_out;

/* Arten der Speicherkarte */
enum { EFI_RESERVED, EFI_LOADER_CODE, EFI_LOADER_DATA, EFI_BOOT_CODE,
       EFI_BOOT_DATA, EFI_RT_CODE, EFI_RT_DATA, EFI_FREE, EFI_UNUSABLE,
       EFI_ACPI, EFI_ACPI_NVS };
typedef struct {
    uint32_t type, pad;
    uint64_t phys, virt, pages, attr;
} efi_mem;

enum { EFI_ANY_PAGES, EFI_MAX_ADDRESS, EFI_ADDRESS };
enum { EFI_ALL_HANDLES, EFI_BY_REGISTER, EFI_BY_PROTOCOL };

typedef struct {
    efi_hdr hdr;
    void *raise_tpl, *restore_tpl;
    efi_status (*alloc_pages)(uint32_t how, uint32_t type, uint64_t pages,
                              uint64_t *phys);
    efi_status (*free_pages)(uint64_t phys, uint64_t pages);
    efi_status (*memory_map)(uint64_t *size, void *map, uint64_t *key,
                             uint64_t *entry, uint32_t *version);
    efi_status (*alloc_pool)(uint32_t type, uint64_t size, void **p);
    void *free_pool;
    void *create_event, *set_timer;
    efi_status (*wait_event)(uint64_t n, void **ev, uint64_t *which);
    void *signal_event, *close_event, *check_event;
    void *install, *reinstall, *uninstall;
    efi_status (*protocol)(void *handle, const efi_guid *g, void **itf);
    void *res, *notify, *locate_handle, *locate_path, *install_table;
    void *load_image, *start_image, *exit, *unload_image;
    efi_status (*exit_boot)(void *image, uint64_t key);
    void *monotonic;
    efi_status (*stall)(uint64_t us);
    void *watchdog;
    efi_status (*connect)(void *handle, void *driver, void *path, uint8_t all);
    void *disconnect, *open, *close, *open_info;
    void *per_handle;
    efi_status (*handles)(uint32_t how, const efi_guid *g, void *key,
                          uint64_t *n, void ***h);
    efi_status (*locate)(const efi_guid *g, void *reg, void **itf);
} efi_boot;

typedef struct {
    efi_hdr hdr;
    uint16_t *vendor;
    uint32_t rev;
    void *in_h, *in, *out_h;
    efi_out *out;
    void *err_h, *err, *runtime;
    efi_boot *boot;
    uint64_t ntables;
    struct { efi_guid g; void *p; } *tables;
} efi_system;

typedef struct {
    uint32_t rev;
    void *parent;
    efi_system *st;
    void *device;                       /* von hier kam der Lader */
} efi_image;

typedef struct efi_file {
    uint64_t rev;
    efi_status (*open)(struct efi_file *, struct efi_file **,
                       const uint16_t *name, uint64_t mode, uint64_t attr);
    efi_status (*close)(struct efi_file *);
    void *del;
    efi_status (*read)(struct efi_file *, uint64_t *n, void *buf);
    void *write, *get_pos;
    efi_status (*seek)(struct efi_file *, uint64_t pos);
} efi_file;

typedef struct efi_fs {
    uint64_t rev;
    efi_status (*root)(struct efi_fs *, efi_file **);
} efi_fs;

typedef struct {
    uint32_t id;
    uint8_t removable, present, logical, ro, cache;
    uint32_t block;
} efi_media;
typedef struct efi_blockio {
    uint64_t rev;
    efi_media *media;
    void *reset;
    efi_status (*read)(struct efi_blockio *, uint32_t id, uint64_t lba,
                       uint64_t size, void *buf);
} efi_blockio;

enum { GOP_RGBX, GOP_BGRX, GOP_MASK, GOP_BLT };
typedef struct {
    uint32_t version, width, height, format;
    uint32_t red, green, blue, res;     /* nur bei GOP_MASK */
    uint32_t line;                      /* Punkte je Zeile */
} efi_gop_info;
typedef struct {
    uint32_t max, mode;
    efi_gop_info *info;
    uint64_t info_size, fb, fb_size;
} efi_gop_mode;
typedef struct {
    void *query, *set, *blt;
    efi_gop_mode *mode;
} efi_gop;

#define GUID_IMAGE { 0x5B1B31A1, 0x9562, 0x11D2, \
    { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }
#define GUID_FS    { 0x964E5B22, 0x6459, 0x11D2, \
    { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }
#define GUID_PATH  { 0x09576E91, 0x6D3F, 0x11D2, { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }
#define GUID_BLOCK { 0x964E5B21, 0x6459, 0x11D2, \
    { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }
#define GUID_GOP   { 0x9042A9DE, 0x23DC, 0x4A38, \
    { 0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A } }
#define GUID_ACPI2 { 0x8868E871, 0xE4F1, 0x11D3, \
    { 0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 } }
#define GUID_ACPI1 { 0xEB9D2D30, 0x2D88, 0x11D3, \
    { 0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D } }

#endif
