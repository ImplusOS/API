#include "LuksDisk.h"

#include <sys/random.h>

#include "SystemInfo.h"
#include "Time.h"

#define PART_SECTORS 1024u

static bool transfer(const luks_disk_t *disk, uint64_t offset, uint8_t *data, size_t bytes,
                     bool write)
{
    if ((offset | bytes) % VOLUME_SECTOR != 0u) {
        return false;
    }
    uint64_t sector = disk->first_sector + offset / VOLUME_SECTOR;
    uint64_t left = bytes / VOLUME_SECTOR;
    while (left != 0u) {
        const uint32_t part = left < PART_SECTORS ? (uint32_t)left : PART_SECTORS;
        const int64_t rc = write ? os_raw_block_write(disk->disk, sector, data, part)
                                 : os_raw_block_read(disk->disk, sector, data, part);
        if (rc < 0) {
            return false;
        }
        sector += part;
        left -= part;
        data += (size_t)part * VOLUME_SECTOR;
    }
    return true;
}

static bool read_part(void *context, uint64_t offset, void *data, size_t bytes)
{
    return transfer((const luks_disk_t *)context, offset, (uint8_t *)data, bytes, false);
}

static bool write_part(void *context, uint64_t offset, const void *data, size_t bytes)
{
    return transfer((const luks_disk_t *)context, offset, (uint8_t *)(uintptr_t)data, bytes, true);
}

void luks_disk_open(luks_disk_t *disk, const volume_info_t *volume, luks_device_t *device)
{
    disk->disk = volume->disk;
    disk->first_sector = volume->first_sector;
    device->context = disk;
    device->bytes = volume->sector_count * VOLUME_SECTOR;
    device->read = read_part;
    device->write = write_part;
}

void luks_disk_random(void *out, size_t bytes)
{
    uint8_t *at = (uint8_t *)out;
    while (bytes != 0u) {
        const ssize_t got = getrandom(at, bytes, 0u);
        if (got > 0) {
            at += got;
            bytes -= (size_t)got;
        }
    }
}

uint64_t luks_disk_free_memory(void)
{
    system_memory_info_t info;
    return os_get_memory_info(&info) == 0 ? info.free_bytes : 0u;
}
