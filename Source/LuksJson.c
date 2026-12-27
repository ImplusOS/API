#include "LuksJson.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DEPTH_MAX 16u

static const char DIGITS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static const char *skip_space(const char *at)
{
    while (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t') {
        at++;
    }
    return at;
}

static const char *skip_string(const char *at)
{
    if (*at != '"') {
        return NULL;
    }
    for (at++; *at != '"'; at++) {
        if (*at == '\\') {
            at++;
        }
        if (*at == '\0') {
            return NULL;
        }
    }
    return at + 1;
}

static const char *skip_value(const char *at, uint32_t depth);

static const char *skip_group(const char *at, uint32_t depth)
{
    const bool object = *at == '{';
    const char end = object ? '}' : ']';
    at = skip_space(at + 1);
    if (*at == end) {
        return at + 1;
    }
    while (depth < DEPTH_MAX) {
        if (object) {
            at = skip_string(skip_space(at));
            at = at != NULL ? skip_space(at) : NULL;
            if (at == NULL || *at != ':') {
                return NULL;
            }
            at++;
        }
        at = skip_value(at, depth + 1u);
        if (at == NULL) {
            return NULL;
        }
        at = skip_space(at);
        if (*at == end) {
            return at + 1;
        }
        if (*at != ',') {
            return NULL;
        }
        at++;
    }
    return NULL;
}

static const char *skip_value(const char *at, uint32_t depth)
{
    at = skip_space(at);
    if (*at == '{' || *at == '[') {
        return skip_group(at, depth);
    }
    if (*at == '"') {
        return skip_string(at);
    }
    const char *const start = at;
    while ((*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'z') || *at == '-' || *at == '+' ||
           *at == '.' || *at == 'E') {
        at++;
    }
    return at != start ? at : NULL;
}

bool json_check(const char *json)
{
    return *skip_space(json) == '{' && skip_value(json, 0u) != NULL;
}

static bool read_member(json_member_t *member)
{
    const char *at = skip_space(member->at);
    if (*at != '"') {
        return false;
    }
    member->at = at;
    member->number = 0u;
    for (const char *digit = at + 1; *digit >= '0' && *digit <= '9'; ++digit) {
        member->number = member->number * 10u + (uint32_t)(*digit - '0');
    }
    at = skip_string(at);
    if (at == NULL || *(at = skip_space(at)) != ':') {
        return false;
    }
    member->value = skip_space(at + 1);
    return true;
}

bool json_first(const char *object, json_member_t *member)
{
    if (object == NULL || *object != '{') {
        return false;
    }
    member->at = object + 1;
    return read_member(member);
}

bool json_next(json_member_t *member)
{
    const char *at = skip_value(member->value, 0u);
    if (at == NULL || *(at = skip_space(at)) != ',') {
        return false;
    }
    member->at = at + 1;
    return read_member(member);
}

const char *json_get(const char *object, const char *name)
{
    json_member_t member;
    const size_t length = strlen(name);
    for (bool more = json_first(object, &member); more; more = json_next(&member)) {
        if (strncmp(member.at + 1, name, length) == 0 && member.at[length + 1u] == '"') {
            return member.value;
        }
    }
    return NULL;
}

bool json_text(const char *value, char *out, size_t capacity)
{
    if (value == NULL || *value != '"') {
        return false;
    }
    size_t length = 0u;
    for (value++; *value != '"'; value++) {
        if (*value == '\\' || *value == '\0' || length + 1u >= capacity) {
            return false;
        }
        out[length++] = *value;
    }
    out[length] = '\0';
    return true;
}

bool json_u64(const char *value, uint64_t *out)
{
    if (value == NULL) {
        return false;
    }
    const bool quoted = *value == '"';
    value += quoted ? 1 : 0;
    const char *const start = value;
    uint64_t number = 0u;
    for (; *value >= '0' && *value <= '9'; ++value) {
        const uint64_t digit = (uint64_t)(*value - '0');
        if (number > (UINT64_MAX - digit) / 10u) {
            return false;
        }
        number = number * 10u + digit;
    }
    if (value == start || (quoted && *value != '"')) {
        return false;
    }
    *out = number;
    return true;
}

bool json_u32(const char *value, uint32_t *out)
{
    uint64_t number = 0u;
    if (!json_u64(value, &number) || number > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)number;
    return true;
}

bool json_first_number(const char *array, uint32_t *out)
{
    return array != NULL && *array == '[' && json_u32(skip_space(array + 1), out);
}

bool json_bytes(const char *value, uint8_t *out, uint32_t capacity, uint32_t *bytes_out)
{
    if (value == NULL || *value != '"') {
        return false;
    }
    uint32_t held = 0u;
    uint32_t bits = 0u;
    uint32_t bytes = 0u;
    for (value++; *value != '"' && *value != '='; value++) {
        if (*value == '\\' && value[1] == '/') {
            value++;
        }
        const char *const digit = *value != '\0' ? strchr(DIGITS, *value) : NULL;
        if (digit == NULL) {
            return false;
        }
        held = held << 6 | (uint32_t)(digit - DIGITS);
        bits += 6u;
        if (bits >= 8u) {
            bits -= 8u;
            if (bytes == capacity) {
                return false;
            }
            out[bytes++] = (uint8_t)(held >> bits);
        }
    }
    *bytes_out = bytes;
    return true;
}

void json_put(json_writer_t *out, const char *format, ...)
{
    if (out->used >= out->capacity) {
        return;
    }
    va_list list;
    va_start(list, format);
    const int length = vsnprintf(out->text + out->used, out->capacity - out->used, format, list);
    va_end(list);
    out->used += length > 0 ? (size_t)length : 0u;
}

void json_put_bytes(json_writer_t *out, const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; i += 3u) {
        const uint32_t left = bytes - i;
        const uint32_t group = (uint32_t)data[i] << 16 |
                               (left > 1u ? (uint32_t)data[i + 1u] << 8 : 0u) |
                               (left > 2u ? (uint32_t)data[i + 2u] : 0u);
        json_put(out, "%c%c%c%c", DIGITS[group >> 18], DIGITS[group >> 12 & 63u],
                 left > 1u ? DIGITS[group >> 6 & 63u] : '=', left > 2u ? DIGITS[group & 63u] : '=');
    }
}
