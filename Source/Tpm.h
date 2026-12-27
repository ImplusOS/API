#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TPM_SECRET_BYTES 32u
#define TPM_DIGEST_SIZE  32u
#define TPM_SEALED_MAX   1024u
#define TPM_PCRS         24u

typedef struct {
    void    *context;
    int32_t (*exchange)(void *context, const uint8_t *command, uint32_t length, uint8_t *answer,
                        uint32_t capacity);
} tpm_device_t;

bool    tpm_read_pcr(const tpm_device_t *device, uint32_t pcr, uint8_t value[TPM_DIGEST_SIZE]);
bool    tpm_extend_pcr(const tpm_device_t *device, uint32_t pcr,
                       const uint8_t digest[TPM_DIGEST_SIZE]);
int32_t tpm_seal(const tpm_device_t *device, uint32_t pcrs, uint32_t zero_pcrs,
                 const uint8_t secret[TPM_SECRET_BYTES], uint8_t *sealed, uint32_t capacity);
bool    tpm_unseal(const tpm_device_t *device, const uint8_t *sealed, uint32_t length,
                   uint8_t secret[TPM_SECRET_BYTES]);
