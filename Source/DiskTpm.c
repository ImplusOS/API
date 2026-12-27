#include "DiskTpm.h"

#include <string.h>

#include "Crypto/Crypto.h"
#include "File.h"
#include "LuksDisk.h"
#include "Tpm.h"

#define TPM_PATH      "/dev/tpm0"
#define UEFI_PATH     "/sys/firmware/efi/fw_platform_size"
#define TOKEN_TYPE    "implusos-tpm2"
#define READ_WRITE    2u
#define PCR_PROGRAMS  4u
#define PCR_POLICY    7u
#define PCR_FILES     9u
#define PCR_STAGE     11u
#define PCRS          (1u << PCR_PROGRAMS | 1u << PCR_POLICY | 1u << PCR_FILES | 1u << PCR_STAGE)
#define KDF_ROUNDS    1000u
#define KDF_SALT      32u

static int32_t exchange(void *context, const uint8_t *command, uint32_t length, uint8_t *answer,
                        uint32_t capacity)
{
    const int32_t file = *(const int32_t *)context;
    if (file_write(file, command, length) != (int64_t)length) {
        return -1;
    }
    return (int32_t)file_read(file, answer, capacity);
}

static bool open_tpm(tpm_device_t *tpm, int32_t *file)
{
    *file = file_open(TPM_PATH, READ_WRITE);
    tpm->context = file;
    tpm->exchange = exchange;
    return *file >= 0;
}

static bool is_there(const char *path)
{
    file_stat_t info = { 0 };
    return file_stat(path, &info) == 0 && info.exists != 0u;
}

bool disk_tpm_is_usable(void)
{
    return is_there(TPM_PATH) && is_there(UEFI_PATH);
}

static const luks_token_t *find_token(const luks_header_t *header)
{
    for (uint32_t i = 0u; i < LUKS_TOKENS; ++i) {
        if (header->tokens[i].used && strcmp(header->tokens[i].type, TOKEN_TYPE) == 0) {
            return &header->tokens[i];
        }
    }
    return NULL;
}

bool disk_tpm_is_set(const luks_header_t *header)
{
    return find_token(header) != NULL;
}

luks_status_t disk_tpm_open(const luks_device_t *device, const luks_header_t *header,
                            volume_key_t *key)
{
    const luks_token_t *token = find_token(header);
    const int32_t slot = token != NULL ? luks_find_slot(header, token->slot) : -1;
    tpm_device_t tpm;
    int32_t file = -1;
    uint8_t secret[TPM_SECRET_BYTES];
    if (slot < 0 || !open_tpm(&tpm, &file)) {
        return LUKS_NOT_SUPPORTED;
    }
    const bool good = tpm_unseal(&tpm, token->blob, token->blob_bytes, secret);
    file_close(file);
    if (!good) {
        return LUKS_WRONG_KEY;
    }
    const luks_secret_t held = { secret, sizeof(secret) };
    const luks_status_t status = luks_open_slot(device, header, (uint32_t)slot, &held, key);
    luks_forget(secret, sizeof(secret));
    return status;
}

bool disk_tpm_clear(const luks_device_t *device, luks_header_t *header)
{
    const luks_token_t *token = find_token(header);
    if (token == NULL) {
        return true;
    }
    const int32_t slot = luks_find_slot(header, token->slot);
    return slot >= 0 && luks_remove_slot(device, header, (uint32_t)slot, luks_disk_random) ==
                            LUKS_OK;
}

static luks_token_t *free_token(luks_header_t *header)
{
    for (uint32_t i = 0u; i < LUKS_TOKENS; ++i) {
        if (!header->tokens[i].used) {
            return &header->tokens[i];
        }
    }
    return NULL;
}

static bool seal(const uint8_t *secret, luks_token_t *token)
{
    tpm_device_t tpm;
    int32_t file = -1;
    if (!open_tpm(&tpm, &file)) {
        return false;
    }
    const int32_t length = tpm_seal(&tpm, PCRS, 1u << PCR_STAGE, secret, token->blob,
                                    sizeof(token->blob));
    file_close(file);
    token->blob_bytes = length > 0 ? (uint32_t)length : 0u;
    return length > 0;
}

bool disk_tpm_set(const luks_device_t *device, luks_header_t *header, const volume_key_t *key)
{
    uint8_t secret[TPM_SECRET_BYTES];
    luks_token_t made = { .type = TOKEN_TYPE };
    luks_kdf_t kdf = { .iterations = KDF_ROUNDS, .salt_bytes = KDF_SALT };
    if (!header->can_rewrite || !disk_tpm_clear(device, header)) {
        return false;
    }
    luks_token_t *token = free_token(header);
    luks_disk_random(secret, sizeof(secret));
    bool good = token != NULL && seal(secret, &made);
    if (good) {
        const luks_secret_t held = { secret, sizeof(secret) };
        const int32_t slot = luks_add_slot(device, header, key, &kdf, &held, luks_disk_random);
        good = slot >= 0;
        if (good) {
            made.used = true;
            made.slot = header->slots[slot].id;
            *token = made;
            good = luks_store(device, header, luks_disk_random) == LUKS_OK;
        }
    }
    luks_forget(secret, sizeof(secret));
    return good;
}

bool disk_tpm_end_start(void)
{
    static const char mark[] = "implusos: the system disk is open";
    uint8_t digest[TPM_DIGEST_SIZE];
    tpm_device_t tpm;
    int32_t file = -1;
    if (!open_tpm(&tpm, &file)) {
        return false;
    }
    crypto_sha256((const uint8_t *)mark, sizeof(mark) - 1u, digest);
    const bool good = tpm_extend_pcr(&tpm, PCR_STAGE, digest);
    file_close(file);
    return good;
}
