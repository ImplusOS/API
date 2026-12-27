#pragma once

#include "Luks.h"

typedef struct {
    uint32_t disk;
    uint64_t first_sector;
} luks_disk_t;

void     luks_disk_open(luks_disk_t *disk, const volume_info_t *volume, luks_device_t *device);
void     luks_disk_random(void *out, size_t bytes);
uint64_t luks_disk_free_memory(void);
