#include "Luks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Crypto/AES_CBC_CTR/AES_CBC_CTR.h"
#include "Crypto/Argon2/Argon2.h"
#include "Crypto/PBKDF2/PBKDF2.h"
#include "Crypto/SHA256/SHA256.h"
#include "LuksJson.h"

#define BINARY_BYTES     4096u
#define HEADER_BYTES     16384u
#define HEADER_MAX       (4u * 1024u * 1024u)
#define AREA_BYTES       258048u
#define AREA_UNIT        512u
#define STRIPES          4000u
#define KEY_BYTES        64u
#define HASH_BYTES       32u
#define SALT_BYTES       32u
#define DIGEST_ROUNDS    100000u
#define KDF_MEMORY_MAX   (4u * 1024u * 1024u)
#define KDF_TARGET_MS    1500u
#define KDF_TRIAL_KIB    16384u
#define KDF_PASSES_MIN   4u
#define KDF_PASSES_MAX   64u
#define CIPHER           "aes-xts-plain64"

enum {
    AT_VERSION = 6, AT_HEADER_BYTES = 8, AT_SEQUENCE = 16, AT_LABEL = 24, AT_HASH = 72,
    AT_SALT = 104, AT_UUID = 168, AT_SUBSYSTEM = 208, AT_OFFSET = 256, AT_CHECKSUM = 448,
    CHECKSUM_BYTES = 64,
};

static const uint8_t MAGIC[2][6] = {
    { 'L', 'U', 'K', 'S', 0xBAu, 0xBEu },
    { 'S', 'K', 'U', 'L', 0xBAu, 0xBEu },
};

void luks_forget(void *secret, size_t bytes)
{
    volatile uint8_t *at = (volatile uint8_t *)secret;
    while (bytes-- != 0u) {
        *at++ = 0u;
    }
}

static uint64_t load_be(const uint8_t *from, uint32_t bytes)
{
    uint64_t value = 0u;
    for (uint32_t i = 0u; i < bytes; ++i) {
        value = value << 8 | from[i];
    }
    return value;
}

static void store_be(uint8_t *to, uint64_t value, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i) {
        to[i] = (uint8_t)(value >> (8u * (bytes - 1u - i)));
    }
}

static bool same_bytes(const uint8_t *a, const uint8_t *b, size_t bytes)
{
    uint8_t difference = 0u;
    for (size_t i = 0u; i < bytes; ++i) {
        difference = (uint8_t)(difference | (a[i] ^ b[i]));
    }
    return difference == 0u;
}

static void double_tweak(uint8_t tweak[16])
{
    uint8_t carry = 0u;
    for (uint32_t i = 0u; i < 16u; ++i) {
        const uint8_t next = tweak[i] >> 7;
        tweak[i] = (uint8_t)(tweak[i] << 1 | carry);
        carry = next;
    }
    if (carry != 0u) {
        tweak[0] ^= 0x87u;
    }
}

static void one_block(const uint8_t *key, uint32_t key_bytes, uint8_t block[16], bool encrypt)
{
    static const uint8_t zero[16];
    uint8_t out[16];
    if (key_bytes == 32u) {
        (void)(encrypt ? crypto_aes256_cbc_encrypt(key, zero, block, 16u, out)
                       : crypto_aes256_cbc_decrypt(key, zero, block, 16u, out));
    } else {
        (void)(encrypt ? crypto_aes128_cbc_encrypt(key, zero, block, 16u, out)
                       : crypto_aes128_cbc_decrypt(key, zero, block, 16u, out));
    }
    memcpy(block, out, sizeof(out));
}

static void crypt_area(const uint8_t *key, uint32_t key_bytes, uint8_t *data, size_t bytes,
                       bool encrypt)
{
    const uint32_t half = key_bytes / 2u;
    for (size_t at = 0u; at + AREA_UNIT <= bytes; at += AREA_UNIT) {
        uint8_t tweak[16] = { 0u };
        const uint64_t unit = at / AREA_UNIT;
        for (uint32_t i = 0u; i < 8u; ++i) {
            tweak[i] = (uint8_t)(unit >> (8u * i));
        }
        one_block(key + half, half, tweak, true);
        for (uint32_t block = 0u; block < AREA_UNIT; block += 16u) {
            uint8_t *const p = &data[at + block];
            for (uint32_t i = 0u; i < 16u; ++i) {
                p[i] ^= tweak[i];
            }
            one_block(key, half, p, encrypt);
            for (uint32_t i = 0u; i < 16u; ++i) {
                p[i] ^= tweak[i];
            }
            double_tweak(tweak);
        }
    }
}

static void diffuse(uint8_t *data, uint32_t bytes)
{
    for (uint32_t at = 0u, index = 0u; at < bytes; at += HASH_BYTES, ++index) {
        uint8_t input[4u + HASH_BYTES];
        uint8_t hash[HASH_BYTES];
        const uint32_t part = bytes - at < HASH_BYTES ? bytes - at : HASH_BYTES;
        store_be(input, index, 4u);
        memcpy(&input[4], &data[at], part);
        crypto_sha256(input, 4u + part, hash);
        memcpy(&data[at], hash, part);
        luks_forget(input, sizeof(input));
    }
}

static void merge_stripes(const uint8_t *split, uint32_t key_bytes, uint32_t stripes,
                          uint8_t *key)
{
    memset(key, 0, key_bytes);
    for (uint32_t s = 0u; s < stripes; ++s) {
        for (uint32_t i = 0u; i < key_bytes; ++i) {
            key[i] ^= split[(size_t)s * key_bytes + i];
        }
        if (s + 1u < stripes) {
            diffuse(key, key_bytes);
        }
    }
}

static void split_key(const uint8_t *key, uint32_t key_bytes, uint32_t stripes, uint8_t *split,
                      luks_random_t random)
{
    uint8_t sum[VOLUME_KEY_MAX] = { 0u };
    const size_t last = (size_t)(stripes - 1u) * key_bytes;
    random(split, last);
    for (size_t at = 0u; at < last; at += key_bytes) {
        for (uint32_t i = 0u; i < key_bytes; ++i) {
            sum[i] ^= split[at + i];
        }
        diffuse(sum, key_bytes);
    }
    for (uint32_t i = 0u; i < key_bytes; ++i) {
        split[last + i] = sum[i] ^ key[i];
    }
    luks_forget(sum, sizeof(sum));
}

static luks_status_t derive(const luks_kdf_t *kdf, const luks_secret_t *secret, uint8_t *out,
                            uint32_t bytes)
{
    if (!kdf->argon2) {
        return crypto_pbkdf2_hmac_sha256((const uint8_t *)secret->secret, secret->bytes,
                                         kdf->salt, kdf->salt_bytes, kdf->iterations, out,
                                         bytes) == 0 ? LUKS_OK : LUKS_NOT_SUPPORTED;
    }
    const size_t memory_bytes = (size_t)kdf->memory_kib * 1024u;
    void *const memory = malloc(memory_bytes);
    if (memory == NULL) {
        return LUKS_NO_MEMORY;
    }
    const crypto_argon2_input_t input = {
        .type = kdf->type, .passes = kdf->passes, .memory_kib = kdf->memory_kib,
        .lanes = kdf->lanes, .password = (const uint8_t *)secret->secret,
        .password_len = secret->bytes, .salt = kdf->salt, .salt_len = kdf->salt_bytes,
    };
    const int rc = crypto_argon2(&input, memory, memory_bytes, out, bytes);
    free(memory);
    return rc == 0 ? LUKS_OK : LUKS_NOT_SUPPORTED;
}

static bool header_is_sound(uint8_t *header, uint64_t bytes)
{
    uint8_t stored[HASH_BYTES];
    uint8_t hash[HASH_BYTES];
    if (strncmp((const char *)&header[AT_HASH], "sha256", 32u) != 0) {
        return false;
    }
    memcpy(stored, &header[AT_CHECKSUM], sizeof(stored));
    memset(&header[AT_CHECKSUM], 0, CHECKSUM_BYTES);
    crypto_sha256(header, (size_t)bytes, hash);
    memcpy(&header[AT_CHECKSUM], stored, sizeof(stored));
    return same_bytes(stored, hash, sizeof(hash));
}

static uint8_t *load_copy(const luks_device_t *device, uint64_t offset, uint32_t which,
                          uint64_t *bytes_out)
{
    uint8_t start[AREA_UNIT];
    if (!device->read(device->context, offset, start, sizeof(start)) ||
        memcmp(start, MAGIC[which], sizeof(MAGIC[which])) != 0 ||
        load_be(&start[AT_VERSION], 2u) != 2u || load_be(&start[AT_OFFSET], 8u) != offset) {
        return NULL;
    }
    const uint64_t bytes = load_be(&start[AT_HEADER_BYTES], 8u);
    if (bytes < HEADER_BYTES || bytes > HEADER_MAX || bytes % BINARY_BYTES != 0u ||
        offset + bytes > device->bytes) {
        return NULL;
    }
    uint8_t *const header = (uint8_t *)malloc((size_t)bytes + 1u);
    if (header == NULL) {
        return NULL;
    }
    if (!device->read(device->context, offset, header, (size_t)bytes) ||
        !header_is_sound(header, bytes)) {
        free(header);
        return NULL;
    }
    header[bytes] = 0u;
    *bytes_out = bytes;
    return header;
}

static uint8_t *load_newest(const luks_device_t *device, uint64_t *bytes_out)
{
    uint64_t first_bytes = 0u;
    uint64_t second_bytes = 0u;
    uint8_t *const first = load_copy(device, 0u, 0u, &first_bytes);
    uint8_t *second = NULL;
    for (uint64_t at = first != NULL ? first_bytes : HEADER_BYTES;
         second == NULL && at <= HEADER_MAX; at *= 2u) {
        second = load_copy(device, at, 1u, &second_bytes);
        if (first != NULL) {
            break;
        }
    }
    const bool use_second = second != NULL &&
        (first == NULL || load_be(&second[AT_SEQUENCE], 8u) > load_be(&first[AT_SEQUENCE], 8u));
    free(use_second ? first : second);
    *bytes_out = use_second ? second_bytes : first_bytes;
    return use_second ? second : first;
}

static bool read_kdf(const char *json, luks_kdf_t *kdf)
{
    char type[LUKS_TYPE_MAX];
    if (!json_text(json_get(json, "type"), type, sizeof(type)) ||
        !json_bytes(json_get(json, "salt"), kdf->salt, sizeof(kdf->salt), &kdf->salt_bytes)) {
        return false;
    }
    if (strcmp(type, "pbkdf2") == 0) {
        char hash[16];
        return json_text(json_get(json, "hash"), hash, sizeof(hash)) &&
               strcmp(hash, "sha256") == 0 &&
               json_u32(json_get(json, "iterations"), &kdf->iterations) && kdf->iterations != 0u;
    }
    kdf->argon2 = true;
    kdf->type = strcmp(type, "argon2id") == 0 ? CRYPTO_ARGON2ID
                : strcmp(type, "argon2i") == 0 ? CRYPTO_ARGON2I : 0u;
    return kdf->type != 0u && json_u32(json_get(json, "time"), &kdf->passes) &&
           json_u32(json_get(json, "memory"), &kdf->memory_kib) &&
           json_u32(json_get(json, "cpus"), &kdf->lanes) && kdf->lanes != 0u &&
           kdf->lanes <= 64u && kdf->memory_kib <= KDF_MEMORY_MAX;
}

static bool read_slot(const char *json, luks_slot_t *slot)
{
    char text[32];
    const char *const area = json_get(json, "area");
    const char *const af = json_get(json, "af");
    return json_text(json_get(json, "type"), text, sizeof(text)) && strcmp(text, "luks2") == 0 &&
           json_u32(json_get(json, "key_size"), &slot->key_bytes) &&
           (slot->key_bytes == 32u || slot->key_bytes == 64u) &&
           json_text(json_get(af, "type"), text, sizeof(text)) && strcmp(text, "luks1") == 0 &&
           json_text(json_get(af, "hash"), text, sizeof(text)) && strcmp(text, "sha256") == 0 &&
           json_u32(json_get(af, "stripes"), &slot->stripes) && slot->stripes == STRIPES &&
           json_text(json_get(area, "type"), text, sizeof(text)) && strcmp(text, "raw") == 0 &&
           json_text(json_get(area, "encryption"), text, sizeof(text)) &&
           strcmp(text, CIPHER) == 0 &&
           json_u32(json_get(area, "key_size"), &slot->area_key_bytes) &&
           (slot->area_key_bytes == 32u || slot->area_key_bytes == 64u) &&
           json_u64(json_get(area, "offset"), &slot->area_offset) &&
           json_u64(json_get(area, "size"), &slot->area_bytes) &&
           slot->area_offset % BINARY_BYTES == 0u && slot->area_bytes <= HEADER_MAX &&
           slot->area_bytes >= (uint64_t)slot->key_bytes * slot->stripes &&
           read_kdf(json_get(json, "kdf"), &slot->kdf);
}

static void read_slots(const char *json, luks_header_t *header)
{
    json_member_t member;
    uint32_t count = 0u;
    for (bool more = json_first(json, &member); more; more = json_next(&member)) {
        if (count == LUKS_SLOTS) {
            header->can_rewrite = false;
            return;
        }
        luks_slot_t *const slot = &header->slots[count++];
        slot->used = true;
        slot->id = member.number;
        slot->supported = read_slot(member.value, slot);
        header->can_rewrite = header->can_rewrite && slot->supported;
    }
}

static void read_tokens(const char *json, luks_header_t *header)
{
    json_member_t member;
    uint32_t count = 0u;
    for (bool more = json_first(json, &member); more; more = json_next(&member)) {
        luks_token_t *const token = &header->tokens[count];
        if (count == LUKS_TOKENS ||
            !json_text(json_get(member.value, "type"), token->type, sizeof(token->type)) ||
            strncmp(token->type, "implusos-", 9u) != 0 ||
            !json_bytes(json_get(member.value, "blob"), token->blob, sizeof(token->blob),
                        &token->blob_bytes) ||
            !json_first_number(json_get(member.value, "keyslots"), &token->slot)) {
            header->can_rewrite = false;
            memset(&header->tokens[count % LUKS_TOKENS], 0, sizeof(*token));
            return;
        }
        token->used = true;
        count++;
    }
}

static bool read_segment(const char *json, luks_header_t *header)
{
    json_member_t member;
    char text[32];
    if (!json_first(json, &member)) {
        return false;
    }
    const char *const segment = member.value;
    uint64_t tweak = 0u;
    if (json_next(&member) || !json_text(json_get(segment, "type"), text, sizeof(text)) ||
        strcmp(text, "crypt") != 0 || json_get(segment, "integrity") != NULL ||
        !json_text(json_get(segment, "encryption"), text, sizeof(text)) ||
        strcmp(text, CIPHER) != 0 || !json_u64(json_get(segment, "iv_tweak"), &tweak) ||
        tweak != 0u || !json_u64(json_get(segment, "offset"), &header->data_offset) ||
        !json_u32(json_get(segment, "sector_size"), &header->sector_bytes) ||
        !json_text(json_get(segment, "size"), text, sizeof(text))) {
        return false;
    }
    return strcmp(text, "dynamic") == 0 ||
           json_u64(json_get(segment, "size"), &header->data_bytes);
}

static bool read_digest(const char *json, luks_header_t *header)
{
    json_member_t member;
    char text[32];
    if (!json_first(json, &member)) {
        return false;
    }
    const char *const digest = member.value;
    header->can_rewrite = !json_next(&member);
    return json_text(json_get(digest, "type"), text, sizeof(text)) &&
           strcmp(text, "pbkdf2") == 0 &&
           json_text(json_get(digest, "hash"), text, sizeof(text)) &&
           strcmp(text, "sha256") == 0 &&
           json_u32(json_get(digest, "iterations"), &header->digest_iterations) &&
           header->digest_iterations != 0u &&
           json_bytes(json_get(digest, "salt"), header->digest_salt, LUKS_SALT_MAX,
                      &header->digest_salt_bytes) &&
           json_bytes(json_get(digest, "digest"), header->digest, LUKS_DIGEST_MAX,
                      &header->digest_bytes) &&
           header->digest_bytes >= 16u;
}

luks_status_t luks_read(const luks_device_t *device, luks_header_t *header)
{
    memset(header, 0, sizeof(*header));
    uint8_t *const raw = load_newest(device, &header->header_bytes);
    if (raw == NULL) {
        return LUKS_NOT_LUKS;
    }
    header->sequence = load_be(&raw[AT_SEQUENCE], 8u);
    memcpy(header->uuid, &raw[AT_UUID], sizeof(header->uuid) - 1u);
    memcpy(header->label, &raw[AT_LABEL], sizeof(header->label) - 1u);

    const char *const json = (const char *)&raw[BINARY_BYTES];
    const char *const config = json_get(json, "config");
    json_member_t member;
    const bool known = json_check(json) && !json_first(json_get(config, "requirements"), &member) &&
                       json_u64(json_get(config, "keyslots_size"), &header->slots_bytes) &&
                       read_digest(json_get(json, "digests"), header) &&
                       read_segment(json_get(json, "segments"), header);
    if (known) {
        header->can_rewrite = header->can_rewrite && json_get(config, "flags") == NULL &&
                              raw[AT_SUBSYSTEM] == 0u;
        read_slots(json_get(json, "keyslots"), header);
        read_tokens(json_get(json, "tokens"), header);
    }
    free(raw);
    return known ? LUKS_OK : LUKS_NOT_SUPPORTED;
}

static bool key_matches(const luks_header_t *header, const uint8_t *key, uint32_t key_bytes)
{
    uint8_t digest[LUKS_DIGEST_MAX];
    return crypto_pbkdf2_hmac_sha256(key, key_bytes, header->digest_salt,
                                     header->digest_salt_bytes, header->digest_iterations,
                                     digest, header->digest_bytes) == 0 &&
           same_bytes(digest, header->digest, header->digest_bytes);
}

luks_status_t luks_open_slot(const luks_device_t *device, const luks_header_t *header,
                             uint32_t index, const luks_secret_t *secret, volume_key_t *key)
{
    const luks_slot_t *const slot = &header->slots[index];
    if (!slot->used || !slot->supported) {
        return LUKS_NOT_SUPPORTED;
    }
    uint8_t area_key[VOLUME_KEY_MAX];
    luks_status_t status = derive(&slot->kdf, secret, area_key, slot->area_key_bytes);
    uint8_t *const split = (uint8_t *)malloc((size_t)slot->area_bytes);
    if (status == LUKS_OK && split == NULL) {
        status = LUKS_NO_MEMORY;
    }
    if (status == LUKS_OK &&
        !device->read(device->context, slot->area_offset, split, (size_t)slot->area_bytes)) {
        status = LUKS_IO_ERROR;
    }
    if (status == LUKS_OK) {
        crypt_area(area_key, slot->area_key_bytes, split, (size_t)slot->area_bytes, false);
        memset(key, 0, sizeof(*key));
        merge_stripes(split, slot->key_bytes, slot->stripes, key->key);
        key->key_bytes = slot->key_bytes;
        key->unit_bytes = header->sector_bytes;
        key->offset_bytes = header->data_offset;
        key->length_bytes = header->data_bytes;
        status = key_matches(header, key->key, key->key_bytes) ? LUKS_OK : LUKS_WRONG_KEY;
        if (status != LUKS_OK) {
            luks_forget(key, sizeof(*key));
        }
    }
    if (split != NULL) {
        luks_forget(split, (size_t)slot->area_bytes);
        free(split);
    }
    luks_forget(area_key, sizeof(area_key));
    return status;
}

static bool slot_has_token(const luks_header_t *header, const luks_slot_t *slot)
{
    for (uint32_t i = 0u; i < LUKS_TOKENS; ++i) {
        if (header->tokens[i].used && header->tokens[i].slot == slot->id) {
            return true;
        }
    }
    return false;
}

luks_status_t luks_open(const luks_device_t *device, const luks_header_t *header,
                        const luks_secret_t *secret, volume_key_t *key, int32_t *slot_out)
{
    luks_status_t result = LUKS_NOT_SUPPORTED;
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        const luks_slot_t *const slot = &header->slots[i];
        if (!slot->used || !slot->supported || slot_has_token(header, slot)) {
            continue;
        }
        const luks_status_t status = luks_open_slot(device, header, i, secret, key);
        if (status == LUKS_OK) {
            if (slot_out != NULL) {
                *slot_out = (int32_t)i;
            }
            return LUKS_OK;
        }
        if (result != LUKS_NO_MEMORY) {
            result = status;
        }
    }
    return result;
}

void luks_choose_kdf(luks_kdf_t *kdf, uint64_t free_memory, uint64_t (*now_ms)(void))
{
    static const uint8_t salt[SALT_BYTES];
    memset(kdf, 0, sizeof(*kdf));
    kdf->argon2 = true;
    kdf->type = CRYPTO_ARGON2ID;
    kdf->lanes = 1u;
    kdf->passes = KDF_PASSES_MIN;
    kdf->memory_kib = KDF_TRIAL_KIB;
    kdf->salt_bytes = SALT_BYTES;
    memcpy(kdf->salt, salt, sizeof(salt));

    uint8_t out[KEY_BYTES];
    const luks_secret_t trial = { salt, sizeof(salt) };
    const uint64_t start = now_ms();
    if (derive(kdf, &trial, out, sizeof(out)) != LUKS_OK) {
        return;
    }
    const uint64_t taken = now_ms() - start + 1u;
    const uint64_t limit = free_memory / 4096u;
    uint64_t memory = KDF_TRIAL_KIB * (uint64_t)KDF_TARGET_MS / taken;
    memory = memory > 1048576u ? 1048576u : memory;
    memory = memory > limit ? limit : memory;
    memory = memory < KDF_TRIAL_KIB ? KDF_TRIAL_KIB : memory & ~1023ull;
    const uint64_t passes = KDF_PASSES_MIN * (uint64_t)KDF_TARGET_MS * KDF_TRIAL_KIB /
                            (taken * memory);
    kdf->memory_kib = (uint32_t)memory;
    kdf->passes = passes < KDF_PASSES_MIN   ? KDF_PASSES_MIN
                  : passes > KDF_PASSES_MAX ? KDF_PASSES_MAX
                                            : (uint32_t)passes;
}

static void write_slot(json_writer_t *out, const luks_slot_t *slot)
{
    json_put(out, "\"%u\":{\"type\":\"luks2\",\"key_size\":%u,\"af\":{\"type\":\"luks1\","
                  "\"stripes\":%u,\"hash\":\"sha256\"},\"area\":{\"type\":\"raw\",\"offset\":"
                  "\"%llu\",\"size\":\"%llu\",\"encryption\":\"" CIPHER "\",\"key_size\":%u},"
                  "\"kdf\":{", slot->id, slot->key_bytes, slot->stripes,
             (unsigned long long)slot->area_offset, (unsigned long long)slot->area_bytes,
             slot->area_key_bytes);
    if (slot->kdf.argon2) {
        json_put(out, "\"type\":\"%s\",\"time\":%u,\"memory\":%u,\"cpus\":%u",
                 slot->kdf.type == CRYPTO_ARGON2ID ? "argon2id" : "argon2i", slot->kdf.passes,
                 slot->kdf.memory_kib, slot->kdf.lanes);
    } else {
        json_put(out, "\"type\":\"pbkdf2\",\"hash\":\"sha256\",\"iterations\":%u",
                 slot->kdf.iterations);
    }
    json_put(out, ",\"salt\":\"");
    json_put_bytes(out, slot->kdf.salt, slot->kdf.salt_bytes);
    json_put(out, "\"}}");
}

static void write_json(json_writer_t *out, const luks_header_t *header)
{
    const char *comma = "";
    json_put(out, "{\"keyslots\":{");
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        if (header->slots[i].used) {
            json_put(out, "%s", comma);
            write_slot(out, &header->slots[i]);
            comma = ",";
        }
    }
    json_put(out, "},\"tokens\":{");
    comma = "";
    for (uint32_t i = 0u; i < LUKS_TOKENS; ++i) {
        const luks_token_t *const token = &header->tokens[i];
        if (token->used) {
            json_put(out, "%s\"%u\":{\"type\":\"%s\",\"keyslots\":[\"%u\"],\"blob\":\"", comma, i,
                     token->type, token->slot);
            json_put_bytes(out, token->blob, token->blob_bytes);
            json_put(out, "\"}");
            comma = ",";
        }
    }
    json_put(out, "},\"segments\":{\"0\":{\"type\":\"crypt\",\"offset\":\"%llu\",\"size\":",
             (unsigned long long)header->data_offset);
    if (header->data_bytes == 0u) {
        json_put(out, "\"dynamic\"");
    } else {
        json_put(out, "\"%llu\"", (unsigned long long)header->data_bytes);
    }
    json_put(out, ",\"iv_tweak\":\"0\",\"encryption\":\"" CIPHER "\",\"sector_size\":%u}},"
                  "\"digests\":{\"0\":{\"type\":\"pbkdf2\",\"keyslots\":[", header->sector_bytes);
    comma = "";
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        if (header->slots[i].used) {
            json_put(out, "%s\"%u\"", comma, header->slots[i].id);
            comma = ",";
        }
    }
    json_put(out, "],\"segments\":[\"0\"],\"hash\":\"sha256\",\"iterations\":%u,\"salt\":\"",
             header->digest_iterations);
    json_put_bytes(out, header->digest_salt, header->digest_salt_bytes);
    json_put(out, "\",\"digest\":\"");
    json_put_bytes(out, header->digest, header->digest_bytes);
    json_put(out, "\"}},\"config\":{\"json_size\":\"%llu\",\"keyslots_size\":\"%llu\"}}",
             (unsigned long long)(header->header_bytes - BINARY_BYTES),
             (unsigned long long)header->slots_bytes);
}

luks_status_t luks_store(const luks_device_t *device, luks_header_t *header, luks_random_t random)
{
    const size_t bytes = (size_t)header->header_bytes;
    uint8_t *const raw = (uint8_t *)calloc(1u, bytes);
    if (raw == NULL) {
        return LUKS_NO_MEMORY;
    }
    json_writer_t out = { (char *)&raw[BINARY_BYTES], bytes - BINARY_BYTES, 0u };
    write_json(&out, header);
    luks_status_t status = out.used < out.capacity ? LUKS_OK : LUKS_FULL;
    header->sequence++;
    store_be(&raw[AT_VERSION], 2u, 2u);
    store_be(&raw[AT_HEADER_BYTES], bytes, 8u);
    store_be(&raw[AT_SEQUENCE], header->sequence, 8u);
    memcpy(&raw[AT_LABEL], header->label, sizeof(header->label));
    memcpy(&raw[AT_HASH], "sha256", 6u);
    memcpy(&raw[AT_UUID], header->uuid, sizeof(header->uuid));
    for (uint32_t which = 2u; which-- != 0u && status == LUKS_OK;) {
        memcpy(raw, MAGIC[which], sizeof(MAGIC[which]));
        random(&raw[AT_SALT], 64u);
        store_be(&raw[AT_OFFSET], which * (uint64_t)bytes, 8u);
        memset(&raw[AT_CHECKSUM], 0, CHECKSUM_BYTES);
        uint8_t hash[HASH_BYTES];
        crypto_sha256(raw, bytes, hash);
        memcpy(&raw[AT_CHECKSUM], hash, sizeof(hash));
        if (!device->write(device->context, which * (uint64_t)bytes, raw, bytes)) {
            status = LUKS_IO_ERROR;
        }
    }
    free(raw);
    return status;
}

static uint32_t free_slot_id(const luks_header_t *header)
{
    uint32_t id = 0u;
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        if (header->slots[i].used && header->slots[i].id == id) {
            id++;
            i = UINT32_MAX;
        }
    }
    return id;
}

static uint64_t free_area(const luks_header_t *header)
{
    const uint64_t first = 2u * header->header_bytes;
    uint64_t at = first;
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        const luks_slot_t *const slot = &header->slots[i];
        if (slot->used && at < slot->area_offset + slot->area_bytes &&
            slot->area_offset < at + AREA_BYTES) {
            at = slot->area_offset + slot->area_bytes;
            i = UINT32_MAX;
        }
    }
    return at + AREA_BYTES <= first + header->slots_bytes ? at : 0u;
}

static luks_status_t fill_area(const luks_device_t *device, const luks_slot_t *slot,
                               const uint8_t *key, const luks_secret_t *secret,
                               luks_random_t random)
{
    uint8_t area_key[VOLUME_KEY_MAX];
    luks_status_t status = derive(&slot->kdf, secret, area_key, slot->area_key_bytes);
    uint8_t *const split = (uint8_t *)calloc(1u, AREA_BYTES);
    if (status == LUKS_OK && split == NULL) {
        status = LUKS_NO_MEMORY;
    }
    if (status == LUKS_OK) {
        split_key(key, slot->key_bytes, slot->stripes, split, random);
        crypt_area(area_key, slot->area_key_bytes, split, AREA_BYTES, true);
        status = device->write(device->context, slot->area_offset, split, AREA_BYTES)
                     ? LUKS_OK : LUKS_IO_ERROR;
    }
    free(split);
    luks_forget(area_key, sizeof(area_key));
    return status;
}

int32_t luks_find_slot(const luks_header_t *header, uint32_t id)
{
    for (uint32_t i = 0u; i < LUKS_SLOTS; ++i) {
        if (header->slots[i].used && header->slots[i].id == id) {
            return (int32_t)i;
        }
    }
    return -1;
}

int32_t luks_add_slot(const luks_device_t *device, luks_header_t *header, const volume_key_t *key,
                      const luks_kdf_t *kdf, const luks_secret_t *secret, luks_random_t random)
{
    uint32_t index = 0u;
    while (index < LUKS_SLOTS && header->slots[index].used) {
        index++;
    }
    const uint64_t area = free_area(header);
    if (!header->can_rewrite) {
        return LUKS_NOT_SUPPORTED;
    }
    if (index == LUKS_SLOTS || area == 0u) {
        return LUKS_FULL;
    }
    luks_slot_t slot = {
        .used = true, .supported = true, .id = free_slot_id(header), .key_bytes = key->key_bytes,
        .area_key_bytes = KEY_BYTES, .stripes = STRIPES, .area_offset = area,
        .area_bytes = AREA_BYTES, .kdf = *kdf,
    };
    slot.kdf.salt_bytes = SALT_BYTES;
    random(slot.kdf.salt, SALT_BYTES);
    luks_status_t status = fill_area(device, &slot, key->key, secret, random);
    if (status == LUKS_OK) {
        header->slots[index] = slot;
        status = luks_store(device, header, random);
    }
    if (status != LUKS_OK) {
        memset(&header->slots[index], 0, sizeof(slot));
        return status;
    }
    return (int32_t)index;
}

luks_status_t luks_remove_slot(const luks_device_t *device, luks_header_t *header, uint32_t index,
                               luks_random_t random)
{
    const luks_slot_t old = header->slots[index];
    if (!header->can_rewrite || !old.used) {
        return LUKS_NOT_SUPPORTED;
    }
    memset(&header->slots[index], 0, sizeof(old));
    for (uint32_t i = 0u; i < LUKS_TOKENS; ++i) {
        if (header->tokens[i].used && header->tokens[i].slot == old.id) {
            memset(&header->tokens[i], 0, sizeof(header->tokens[i]));
        }
    }
    const luks_status_t status = luks_store(device, header, random);
    uint8_t *const noise = (uint8_t *)malloc((size_t)old.area_bytes);
    if (status != LUKS_OK || noise == NULL) {
        free(noise);
        return status != LUKS_OK ? status : LUKS_NO_MEMORY;
    }
    random(noise, (size_t)old.area_bytes);
    const bool wiped = device->write(device->context, old.area_offset, noise,
                                     (size_t)old.area_bytes);
    free(noise);
    return wiped ? LUKS_OK : LUKS_IO_ERROR;
}

static void make_uuid(char out[LUKS_UUID_MAX], luks_random_t random)
{
    uint8_t b[16];
    random(b, sizeof(b));
    b[6] = (uint8_t)((b[6] & 0x0Fu) | 0x40u);
    b[8] = (uint8_t)((b[8] & 0x3Fu) | 0x80u);
    (void)snprintf(out, LUKS_UUID_MAX,
                   "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0],
                   b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12],
                   b[13], b[14], b[15]);
}

luks_status_t luks_create(const luks_device_t *device, luks_header_t *header, const char *label,
                          const luks_kdf_t *kdf, const luks_secret_t *secret,
                          luks_random_t random, volume_key_t *key)
{
    memset(header, 0, sizeof(*header));
    if (device->bytes < 2ull * LUKS_DATA_OFFSET) {
        return LUKS_FULL;
    }
    header->header_bytes = HEADER_BYTES;
    header->slots_bytes = LUKS_DATA_OFFSET - 2u * HEADER_BYTES;
    header->data_offset = LUKS_DATA_OFFSET;
    header->sector_bytes = 512u;
    header->can_rewrite = true;
    make_uuid(header->uuid, random);
    (void)snprintf(header->label, sizeof(header->label), "%s", label);

    memset(key, 0, sizeof(*key));
    key->offset_bytes = header->data_offset;
    key->unit_bytes = header->sector_bytes;
    key->key_bytes = KEY_BYTES;
    random(key->key, KEY_BYTES);

    header->digest_iterations = DIGEST_ROUNDS;
    header->digest_salt_bytes = SALT_BYTES;
    header->digest_bytes = HASH_BYTES;
    random(header->digest_salt, SALT_BYTES);
    if (crypto_pbkdf2_hmac_sha256(key->key, KEY_BYTES, header->digest_salt, SALT_BYTES,
                                  DIGEST_ROUNDS, header->digest, HASH_BYTES) != 0) {
        return LUKS_NOT_SUPPORTED;
    }
    const int32_t slot = luks_add_slot(device, header, key, kdf, secret, random);
    return slot >= 0 ? LUKS_OK : (luks_status_t)slot;
}
