#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *at;
    const char *value;
    uint32_t    number;
} json_member_t;

typedef struct {
    char  *text;
    size_t capacity;
    size_t used;
} json_writer_t;

bool        json_check(const char *json);
const char *json_get(const char *object, const char *name);
bool        json_first(const char *object, json_member_t *member);
bool        json_next(json_member_t *member);
bool        json_text(const char *value, char *out, size_t capacity);
bool        json_u64(const char *value, uint64_t *out);
bool        json_u32(const char *value, uint32_t *out);
bool        json_first_number(const char *array, uint32_t *out);
bool        json_bytes(const char *value, uint8_t *out, uint32_t capacity, uint32_t *bytes_out);

void json_put(json_writer_t *out, const char *format, ...) __attribute__((format(printf, 2, 3)));
void json_put_bytes(json_writer_t *out, const uint8_t *data, uint32_t bytes);
