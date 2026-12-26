#pragma once

#include <stdint.h>

#define VOLUME_NAME_MAX  32u
#define VOLUME_LABEL_MAX 64u
#define VOLUME_TYPE_MAX  16u
#define VOLUME_LIST_MAX  64u
#define VOLUME_ROOT      "/mnt/"
#define VOLUME_SECTOR    512u

#define VOLUME_FLAG_MOUNTED       (1u << 0)
#define VOLUME_FLAG_READ_ONLY     (1u << 1)
#define VOLUME_FLAG_SYSTEM        (1u << 2)
#define VOLUME_FLAG_DISK_WRITABLE (1u << 3)
#define VOLUME_FLAG_EFI           (1u << 4)
#define VOLUME_FLAG_WHOLE_DISK    (1u << 5)
#define VOLUME_FLAG_CAN_MOUNT     (1u << 6)
#define VOLUME_FLAG_FOREIGN       (1u << 7)

typedef struct {
    uint32_t id;
    uint32_t disk;
    uint32_t partition;
    uint32_t flags;
    uint64_t first_sector;
    uint64_t sector_count;
    uint64_t total_bytes;
    uint64_t free_bytes;
    char     name[VOLUME_NAME_MAX];
    char     label[VOLUME_LABEL_MAX];
    char     fs_type[VOLUME_TYPE_MAX];
} volume_info_t;
_Static_assert(sizeof(volume_info_t) == 160u, "volume_info_t must match the kernel's");

int32_t volume_list(volume_info_t *out, uint32_t max);
int32_t volume_mount(uint32_t id);
int32_t volume_unmount(uint32_t id);
int32_t volume_format(uint32_t id, const char *fs_type, const char *label);
int32_t volume_rescan(uint32_t mount_new);
