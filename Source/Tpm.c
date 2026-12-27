#include "Tpm.h"

#include <string.h>

#include "Crypto/Crypto.h"

#define PACKET_MAX   2048u
#define HEADER_BYTES 10u
#define AUTH_BYTES   9u
#define NONCE_BYTES  16u
#define PCR_BYTES    3u

#define TAG_NO_SESSIONS 0x8001u
#define TAG_SESSIONS    0x8002u

#define COMMAND_CREATE_PRIMARY 0x131u
#define COMMAND_CREATE         0x153u
#define COMMAND_LOAD           0x157u
#define COMMAND_UNSEAL         0x15Eu
#define COMMAND_FLUSH          0x165u
#define COMMAND_START_SESSION  0x176u
#define COMMAND_PCR_READ       0x17Eu
#define COMMAND_POLICY_PCR     0x17Fu
#define COMMAND_PCR_EXTEND     0x182u

#define HANDLE_OWNER    0x40000001u
#define HANDLE_NULL     0x40000007u
#define HANDLE_PASSWORD 0x40000009u

#define ALGORITHM_AES       0x0006u
#define ALGORITHM_KEYEDHASH 0x0008u
#define ALGORITHM_SHA256    0x000Bu
#define ALGORITHM_NULL      0x0010u
#define ALGORITHM_ECC       0x0023u
#define ALGORITHM_CFB       0x0043u
#define CURVE_P256          0x0003u
#define SESSION_POLICY      0x01u

#define FIXED_TPM      0x00000002u
#define FIXED_PARENT   0x00000010u
#define OWN_DATA       0x00000020u
#define USER_WITH_AUTH 0x00000040u
#define ADMIN_POLICY   0x00000080u
#define NO_LOCKOUT     0x00000400u
#define RESTRICTED     0x00010000u
#define DECRYPT        0x00020000u

#define PARENT_ATTRIBUTES (FIXED_TPM | FIXED_PARENT | OWN_DATA | USER_WITH_AUTH | NO_LOCKOUT | \
                           RESTRICTED | DECRYPT)
#define SEALED_ATTRIBUTES (FIXED_TPM | FIXED_PARENT | ADMIN_POLICY | NO_LOCKOUT)

typedef struct {
    uint8_t  data[PACKET_MAX];
    uint32_t length;
    uint32_t at;
    bool     good;
} packet_t;

static void put(packet_t *packet, uint64_t value, uint32_t bytes)
{
    packet->good = packet->good && packet->length + bytes <= PACKET_MAX;
    for (uint32_t i = bytes; packet->good && i > 0u; --i) {
        packet->data[packet->length++] = (uint8_t)(value >> (8u * (i - 1u)));
    }
}

static void put_bytes(packet_t *packet, const void *data, uint32_t bytes)
{
    packet->good = packet->good && bytes <= PACKET_MAX - packet->length;
    if (packet->good) {
        memcpy(packet->data + packet->length, data, bytes);
        packet->length += bytes;
    }
}

static void put_sized(packet_t *packet, const void *data, uint32_t bytes)
{
    put(packet, bytes, 2u);
    put_bytes(packet, data, bytes);
}

static uint32_t take(packet_t *packet, uint32_t bytes)
{
    uint32_t value = 0u;
    packet->good = packet->good && bytes <= packet->length - packet->at;
    for (uint32_t i = 0u; packet->good && i < bytes; ++i) {
        value = value << 8 | packet->data[packet->at++];
    }
    return value;
}

static const uint8_t *take_bytes(packet_t *packet, uint32_t bytes)
{
    packet->good = packet->good && bytes <= packet->length - packet->at;
    const uint8_t *at = packet->data + packet->at;
    packet->at += packet->good ? bytes : 0u;
    return at;
}

static void begin(packet_t *packet, uint32_t tag, uint32_t command)
{
    packet->length = 0u;
    packet->at = 0u;
    packet->good = true;
    put(packet, tag, 2u);
    put(packet, 0u, 4u);
    put(packet, command, 4u);
}

static void put_password(packet_t *packet)
{
    put(packet, AUTH_BYTES, 4u);
    put(packet, HANDLE_PASSWORD, 4u);
    put(packet, 0u, 2u);
    put(packet, 0u, 1u);
    put(packet, 0u, 2u);
}

static void put_selection(packet_t *packet, uint32_t pcrs)
{
    put(packet, 1u, 4u);
    put(packet, ALGORITHM_SHA256, 2u);
    put(packet, PCR_BYTES, 1u);
    for (uint32_t i = 0u; i < PCR_BYTES; ++i) {
        put(packet, pcrs >> (8u * i) & 0xFFu, 1u);
    }
}

static bool run(const tpm_device_t *device, packet_t *packet)
{
    static packet_t answer;
    if (!packet->good) {
        return false;
    }
    const uint32_t length = packet->length;
    packet->length = 2u;
    put(packet, length, 4u);
    const int32_t got = device->exchange(device->context, packet->data, length, answer.data,
                                         PACKET_MAX);
    memset(packet, 0, sizeof(*packet));
    if (got < (int32_t)HEADER_BYTES) {
        return false;
    }
    packet->length = (uint32_t)got;
    packet->good = true;
    memcpy(packet->data, answer.data, packet->length);
    memset(&answer, 0, sizeof(answer));
    (void)take(packet, 2u);
    (void)take(packet, 4u);
    return take(packet, 4u) == 0u && packet->good;
}

static void flush(const tpm_device_t *device, uint32_t handle)
{
    packet_t packet;
    begin(&packet, TAG_NO_SESSIONS, COMMAND_FLUSH);
    put(&packet, handle, 4u);
    (void)run(device, &packet);
}

bool tpm_read_pcr(const tpm_device_t *device, uint32_t pcr, uint8_t value[TPM_DIGEST_SIZE])
{
    packet_t packet;
    begin(&packet, TAG_NO_SESSIONS, COMMAND_PCR_READ);
    put_selection(&packet, 1u << pcr);
    if (pcr >= TPM_PCRS || !run(device, &packet)) {
        return false;
    }
    (void)take(&packet, 4u);
    const uint32_t banks = take(&packet, 4u);
    for (uint32_t i = 0u; i < banks && packet.good; ++i) {
        (void)take(&packet, 2u);
        (void)take_bytes(&packet, take(&packet, 1u));
    }
    if (take(&packet, 4u) != 1u || take(&packet, 2u) != TPM_DIGEST_SIZE) {
        return false;
    }
    const uint8_t *digest = take_bytes(&packet, TPM_DIGEST_SIZE);
    if (packet.good) {
        memcpy(value, digest, TPM_DIGEST_SIZE);
    }
    return packet.good;
}

bool tpm_extend_pcr(const tpm_device_t *device, uint32_t pcr,
                    const uint8_t digest[TPM_DIGEST_SIZE])
{
    packet_t packet;
    begin(&packet, TAG_SESSIONS, COMMAND_PCR_EXTEND);
    put(&packet, pcr, 4u);
    put_password(&packet);
    put(&packet, 1u, 4u);
    put(&packet, ALGORITHM_SHA256, 2u);
    put_bytes(&packet, digest, TPM_DIGEST_SIZE);
    return run(device, &packet);
}

static bool make_policy(const tpm_device_t *device, uint32_t pcrs, uint32_t zero_pcrs,
                        uint8_t policy[TPM_DIGEST_SIZE])
{
    static uint8_t values[TPM_PCRS * TPM_DIGEST_SIZE];
    packet_t text = { .good = true };
    uint8_t digest[TPM_DIGEST_SIZE];
    uint32_t length = 0u;
    for (uint32_t pcr = 0u; pcr < TPM_PCRS; ++pcr) {
        if ((pcrs & 1u << pcr) == 0u) {
            continue;
        }
        memset(values + length, 0, TPM_DIGEST_SIZE);
        if ((zero_pcrs & 1u << pcr) == 0u && !tpm_read_pcr(device, pcr, values + length)) {
            return false;
        }
        length += TPM_DIGEST_SIZE;
    }
    crypto_sha256(values, length, digest);
    memset(policy, 0, TPM_DIGEST_SIZE);
    put_bytes(&text, policy, TPM_DIGEST_SIZE);
    put(&text, COMMAND_POLICY_PCR, 4u);
    put_selection(&text, pcrs);
    put_bytes(&text, digest, TPM_DIGEST_SIZE);
    crypto_sha256(text.data, text.length, policy);
    return text.good;
}

static bool create_parent(const tpm_device_t *device, uint32_t *handle)
{
    packet_t packet;
    packet_t public = { .good = true };
    put(&public, ALGORITHM_ECC, 2u);
    put(&public, ALGORITHM_SHA256, 2u);
    put(&public, PARENT_ATTRIBUTES, 4u);
    put(&public, 0u, 2u);
    put(&public, ALGORITHM_AES, 2u);
    put(&public, 128u, 2u);
    put(&public, ALGORITHM_CFB, 2u);
    put(&public, ALGORITHM_NULL, 2u);
    put(&public, CURVE_P256, 2u);
    put(&public, ALGORITHM_NULL, 2u);
    put(&public, 0u, 2u);
    put(&public, 0u, 2u);
    begin(&packet, TAG_SESSIONS, COMMAND_CREATE_PRIMARY);
    put(&packet, HANDLE_OWNER, 4u);
    put_password(&packet);
    put(&packet, 4u, 2u);
    put(&packet, 0u, 2u);
    put(&packet, 0u, 2u);
    put_sized(&packet, public.data, public.length);
    put(&packet, 0u, 2u);
    put(&packet, 0u, 4u);
    if (!run(device, &packet)) {
        return false;
    }
    *handle = take(&packet, 4u);
    return packet.good;
}

static int32_t create_sealed(const tpm_device_t *device, uint32_t parent, uint32_t pcrs,
                             const uint8_t *policy, const uint8_t *secret, uint8_t *sealed,
                             uint32_t capacity)
{
    packet_t packet;
    packet_t public = { .good = true };
    put(&public, ALGORITHM_KEYEDHASH, 2u);
    put(&public, ALGORITHM_SHA256, 2u);
    put(&public, SEALED_ATTRIBUTES, 4u);
    put_sized(&public, policy, TPM_DIGEST_SIZE);
    put(&public, ALGORITHM_NULL, 2u);
    put(&public, 0u, 2u);
    begin(&packet, TAG_SESSIONS, COMMAND_CREATE);
    put(&packet, parent, 4u);
    put_password(&packet);
    put(&packet, 4u + TPM_SECRET_BYTES, 2u);
    put(&packet, 0u, 2u);
    put_sized(&packet, secret, TPM_SECRET_BYTES);
    put_sized(&packet, public.data, public.length);
    put(&packet, 0u, 2u);
    put(&packet, 0u, 4u);
    if (!run(device, &packet)) {
        return -1;
    }
    (void)take(&packet, 4u);
    const uint32_t begin_at = packet.at;
    (void)take_bytes(&packet, take(&packet, 2u));
    (void)take_bytes(&packet, take(&packet, 2u));
    const uint32_t bytes = packet.at - begin_at;
    if (!packet.good || bytes + 4u > capacity) {
        return -1;
    }
    for (uint32_t i = 0u; i < 4u; ++i) {
        sealed[i] = (uint8_t)(pcrs >> (8u * (3u - i)));
    }
    memcpy(sealed + 4u, packet.data + begin_at, bytes);
    return (int32_t)(bytes + 4u);
}

int32_t tpm_seal(const tpm_device_t *device, uint32_t pcrs, uint32_t zero_pcrs,
                 const uint8_t secret[TPM_SECRET_BYTES], uint8_t *sealed, uint32_t capacity)
{
    uint8_t policy[TPM_DIGEST_SIZE];
    uint32_t parent = 0u;
    if (!make_policy(device, pcrs, zero_pcrs, policy) || !create_parent(device, &parent)) {
        return -1;
    }
    const int32_t length = create_sealed(device, parent, pcrs, policy, secret, sealed, capacity);
    flush(device, parent);
    return length;
}

static bool load(const tpm_device_t *device, uint32_t parent, const uint8_t *object,
                 uint32_t length, uint32_t *handle)
{
    packet_t packet;
    begin(&packet, TAG_SESSIONS, COMMAND_LOAD);
    put(&packet, parent, 4u);
    put_password(&packet);
    put_bytes(&packet, object, length);
    if (!run(device, &packet)) {
        return false;
    }
    *handle = take(&packet, 4u);
    return packet.good;
}

static bool start_session(const tpm_device_t *device, uint32_t *session)
{
    static const uint8_t nonce[NONCE_BYTES];
    packet_t packet;
    begin(&packet, TAG_NO_SESSIONS, COMMAND_START_SESSION);
    put(&packet, HANDLE_NULL, 4u);
    put(&packet, HANDLE_NULL, 4u);
    put_sized(&packet, nonce, NONCE_BYTES);
    put(&packet, 0u, 2u);
    put(&packet, SESSION_POLICY, 1u);
    put(&packet, ALGORITHM_NULL, 2u);
    put(&packet, ALGORITHM_SHA256, 2u);
    if (!run(device, &packet)) {
        return false;
    }
    *session = take(&packet, 4u);
    return packet.good;
}

static bool read_sealed(const tpm_device_t *device, uint32_t object, uint32_t session,
                        uint32_t pcrs, uint8_t *secret)
{
    packet_t packet;
    begin(&packet, TAG_NO_SESSIONS, COMMAND_POLICY_PCR);
    put(&packet, session, 4u);
    put(&packet, 0u, 2u);
    put_selection(&packet, pcrs);
    if (!run(device, &packet)) {
        return false;
    }
    begin(&packet, TAG_SESSIONS, COMMAND_UNSEAL);
    put(&packet, object, 4u);
    put(&packet, AUTH_BYTES, 4u);
    put(&packet, session, 4u);
    put(&packet, 0u, 2u);
    put(&packet, 1u, 1u);
    put(&packet, 0u, 2u);
    bool good = run(device, &packet);
    (void)take(&packet, 4u);
    good = good && take(&packet, 2u) == TPM_SECRET_BYTES;
    const uint8_t *data = take_bytes(&packet, TPM_SECRET_BYTES);
    good = good && packet.good;
    if (good) {
        memcpy(secret, data, TPM_SECRET_BYTES);
    }
    memset(&packet, 0, sizeof(packet));
    __asm__ volatile("" : : "r"(&packet) : "memory");
    return good;
}

bool tpm_unseal(const tpm_device_t *device, const uint8_t *sealed, uint32_t length,
                uint8_t secret[TPM_SECRET_BYTES])
{
    uint32_t parent = 0u;
    uint32_t object = 0u;
    uint32_t session = 0u;
    if (length <= 4u || length > TPM_SEALED_MAX || !create_parent(device, &parent)) {
        return false;
    }
    const uint32_t pcrs = (uint32_t)sealed[0] << 24 | (uint32_t)sealed[1] << 16 |
                          (uint32_t)sealed[2] << 8 | sealed[3];
    const bool loaded = load(device, parent, sealed + 4u, length - 4u, &object);
    flush(device, parent);
    if (!loaded) {
        return false;
    }
    bool good = start_session(device, &session);
    if (good) {
        good = read_sealed(device, object, session, pcrs, secret);
        flush(device, session);
    }
    flush(device, object);
    return good;
}
