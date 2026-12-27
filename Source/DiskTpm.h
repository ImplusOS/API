#pragma once

#include "Luks.h"

bool          disk_tpm_is_usable(void);
bool          disk_tpm_is_set(const luks_header_t *header);
luks_status_t disk_tpm_open(const luks_device_t *device, const luks_header_t *header,
                            volume_key_t *key);
bool          disk_tpm_set(const luks_device_t *device, luks_header_t *header,
                           const volume_key_t *key);
bool          disk_tpm_clear(const luks_device_t *device, luks_header_t *header);
bool          disk_tpm_end_start(void);
