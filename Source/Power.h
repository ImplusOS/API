#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t percent;
    bool     discharging;
    bool     charging;
} power_battery_t;

bool power_battery_read(power_battery_t *out);

int32_t system_sleep(void);
int32_t display_set_power(bool on);
