#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    const char *name;
    const char *label;
    const char *rule;
} timezone_entry_t;

#define TIMEZONE_DEFAULT_NAME "Asia/Tokyo"

const timezone_entry_t *timezone_entries(uint32_t *count);
const timezone_entry_t *timezone_find(const char *name);

int32_t timezone_offset(const char *rule, time_t utc);

bool timezone_local(const char *rule, time_t utc, struct tm *out);
