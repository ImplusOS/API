#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "Volume.h"

#define LUKS_SLOTS       8u
#define LUKS_TOKENS      4u
#define LUKS_SALT_MAX    64u
#define LUKS_BLOB_MAX    1024u
#define LUKS_UUID_MAX    40u
#define LUKS_LABEL_MAX   48u
#define LUKS_TYPE_MAX    24u
#define LUKS_DIGEST_MAX  64u
#define LUKS_DATA_OFFSET (16u * 1024u * 1024u)

typedef enum {
    LUKS_OK = 0,
    LUKS_NOT_LUKS = -1,
    LUKS_NOT_SUPPORTED = -2,
    LUKS_WRONG_KEY = -3,
    LUKS_NO_MEMORY = -4,
    LUKS_IO_ERROR = -5,
    LUKS_FULL = -6,
} luks_status_t;

typedef struct {
    void    *context;
    uint64_t bytes;
    bool   (*read)(void *context, uint64_t offset, void *data, size_t bytes);
    bool   (*write)(void *context, uint64_t offset, const void *data, size_t bytes);
} luks_device_t;

typedef struct {
    bool     argon2;
    uint32_t type;
    uint32_t passes;
    uint32_t memory_kib;
    uint32_t lanes;
    uint32_t iterations;
    uint32_t salt_bytes;
    uint8_t  salt[LUKS_SALT_MAX];
} luks_kdf_t;

typedef struct {
    bool       used;
    bool       supported;
    uint32_t   id;
    uint32_t   key_bytes;
    uint32_t   area_key_bytes;
    uint32_t   stripes;
    uint64_t   area_offset;
    uint64_t   area_bytes;
    luks_kdf_t kdf;
} luks_slot_t;

typedef struct {
    bool     used;
    uint32_t slot;
    char     type[LUKS_TYPE_MAX];
    uint32_t blob_bytes;
    uint8_t  blob[LUKS_BLOB_MAX];
} luks_token_t;

typedef struct {
    uint64_t     header_bytes;
    uint64_t     sequence;
    uint64_t     slots_bytes;
    uint64_t     data_offset;
    uint64_t     data_bytes;
    uint32_t     sector_bytes;
    uint32_t     digest_iterations;
    uint32_t     digest_salt_bytes;
    uint32_t     digest_bytes;
    uint8_t      digest_salt[LUKS_SALT_MAX];
    uint8_t      digest[LUKS_DIGEST_MAX];
    char         uuid[LUKS_UUID_MAX];
    char         label[LUKS_LABEL_MAX];
    bool         can_rewrite;
    luks_slot_t  slots[LUKS_SLOTS];
    luks_token_t tokens[LUKS_TOKENS];
} luks_header_t;

typedef struct {
    const void *secret;
    size_t      bytes;
} luks_secret_t;

typedef void (*luks_random_t)(void *out, size_t bytes);

luks_status_t luks_read(const luks_device_t *device, luks_header_t *header);
luks_status_t luks_open(const luks_device_t *device, const luks_header_t *header,
                        const luks_secret_t *secret, volume_key_t *key, int32_t *slot_out);
luks_status_t luks_open_slot(const luks_device_t *device, const luks_header_t *header,
                             uint32_t slot, const luks_secret_t *secret, volume_key_t *key);
void          luks_choose_kdf(luks_kdf_t *kdf, uint64_t free_memory, uint64_t (*now_ms)(void));
luks_status_t luks_create(const luks_device_t *device, luks_header_t *header, const char *label,
                          const luks_kdf_t *kdf, const luks_secret_t *secret,
                          luks_random_t random, volume_key_t *key);
int32_t       luks_find_slot(const luks_header_t *header, uint32_t id);
int32_t       luks_add_slot(const luks_device_t *device, luks_header_t *header,
                            const volume_key_t *key, const luks_kdf_t *kdf,
                            const luks_secret_t *secret, luks_random_t random);
luks_status_t luks_remove_slot(const luks_device_t *device, luks_header_t *header, uint32_t slot,
                               luks_random_t random);
luks_status_t luks_store(const luks_device_t *device, luks_header_t *header, luks_random_t random);
void          luks_forget(void *secret, size_t bytes);
