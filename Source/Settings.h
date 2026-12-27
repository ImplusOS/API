#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "Keymap.h"

#define SETTINGS_NAME_MAX 64u
#define SETTINGS_PATH_MAX 256u
#define SETTINGS_DISPLAY_MAX 24u
#define SETTINGS_SCALE_MIN 100u
#define SETTINGS_SCALE_MAX 300u

typedef enum {
    SETTINGS_MODE_THEME = 0,
    SETTINGS_MODE_LIGHT,
    SETTINGS_MODE_DARK,
} settings_mode_t;

typedef enum {
    SETTINGS_LANGUAGE_JAPANESE = 0,
    SETTINGS_LANGUAGE_ENGLISH,
} settings_language_t;

typedef enum {
    SETTINGS_POWER_BUTTON_OFF = 0,
    SETTINGS_POWER_BUTTON_SLEEP,
    SETTINGS_POWER_BUTTON_NOTHING,
} settings_power_button_t;

typedef struct {
    uint32_t volume;
    bool     muted;
    keymap_layout_t keyboard;
    bool     ime_on;
    settings_mode_t mode;
    char     timezone[SETTINGS_NAME_MAX];
    char     wallpaper[SETTINGS_PATH_MAX];
    uint32_t lock_after_minutes;
    char     display[SETTINGS_DISPLAY_MAX];
    uint32_t scale;
    settings_language_t language;
    bool     reduce_motion;
    bool     sticky_keys;
    uint32_t display_off_minutes;
    settings_power_button_t power_button;
} desktop_settings_t;

void settings_defaults(desktop_settings_t *out);

bool settings_load(desktop_settings_t *out);
bool settings_load_machine(desktop_settings_t *out);
bool settings_save(const desktop_settings_t *settings);
bool settings_save_machine(const desktop_settings_t *settings);
bool settings_store_machine_text(char *text);

void settings_announce(void);

const char *settings_timezone_rule(const desktop_settings_t *settings);
