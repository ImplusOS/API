#include "Power.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "File.h"

#define SUPPLY_DIR      "/sys/class/power_supply"
#define SUPPLY_PATH_MAX 384u
#define SUPPLY_TEXT_MAX 32u

static bool supply_text(const char *supply, const char *name, char *out, uint32_t cap)
{
    char path[SUPPLY_PATH_MAX];
    const int n = snprintf(path, sizeof(path), SUPPLY_DIR "/%s/%s", supply, name);
    if (n <= 0 || (uint32_t)n >= sizeof(path)) return false;
    const int32_t fd = file_open(path, 0u);
    if (fd < 0) return false;
    const int64_t got = file_read(fd, out, cap - 1u);
    (void)file_close(fd);
    if (got <= 0) return false;
    out[got] = '\0';
    out[strcspn(out, "\n")] = '\0';
    return true;
}

bool power_battery_read(power_battery_t *out)
{
    memset(out, 0, sizeof(*out));
    const int32_t dir = file_opendir(SUPPLY_DIR);
    if (dir < 0) return false;
    uint32_t batteries = 0u;
    uint32_t total = 0u;
    file_dirent_t entry;
    while (file_readdir(dir, &entry) > 0) {
        char text[SUPPLY_TEXT_MAX];
        entry.name[sizeof(entry.name) - 1u] = '\0';
        if (entry.name[0] == '.' ||
            !supply_text(entry.name, "type", text, sizeof(text)) ||
            strcmp(text, "Battery") != 0 ||
            !supply_text(entry.name, "capacity", text, sizeof(text))) continue;
        const int percent = atoi(text);
        total += percent < 0 ? 0u : percent > 100 ? 100u : (uint32_t)percent;
        ++batteries;
        if (!supply_text(entry.name, "status", text, sizeof(text))) continue;
        out->discharging = out->discharging || strcmp(text, "Discharging") == 0;
        out->charging = out->charging || strcmp(text, "Charging") == 0;
    }
    (void)file_closedir(dir);
    if (batteries == 0u) return false;
    out->percent = total / batteries;
    return true;
}
