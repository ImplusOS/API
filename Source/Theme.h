#pragma once

#include <stdbool.h>
#include <stdint.h>

#define THEME_FONT_SMALL 12.0f
#define THEME_FONT_BODY  14.0f
#define THEME_FONT_LARGE 16.0f
#define THEME_FONT_TITLE 22.0f

#define THEME_RADIUS_SMALL  4
#define THEME_RADIUS        8
#define THEME_RADIUS_LARGE 16

#define THEME_SPACE_XS  4
#define THEME_SPACE_S   8
#define THEME_SPACE_M  12
#define THEME_SPACE_L  16
#define THEME_SPACE_XL 24

#define THEME_HOVER_PCT     8u
#define THEME_PRESSED_PCT  14u
#define THEME_DISABLED_PCT 38u

#define THEME_SHADOW 0x38000000u

#define THEME_CONTENT_FOLDER  0xFFE8B23Fu
#define THEME_CONTENT_IMAGE   0xFF3FA66Bu
#define THEME_CONTENT_PROGRAM 0xFF2F7DD1u
#define THEME_CONTENT_SCRIPT  0xFF5B6B7Cu
#define THEME_CONTENT_APP     0xFF7A5BC7u
#define THEME_CONTENT_ARCHIVE 0xFFC98A1Au

typedef struct {
    bool     dark;
    uint32_t accent;
    uint32_t on_accent;
    uint32_t accent_soft;
    uint32_t bg;
    uint32_t surface;
    uint32_t surface_alt;
    uint32_t border;
    uint32_t text;
    uint32_t text_dim;
    uint32_t danger;
    uint32_t on_danger;
} theme_t;

void theme_init(theme_t *theme, bool dark);

bool theme_read_file(const char *path, bool *dark);

bool theme_desktop_is_dark(void);

void theme_load_desktop(theme_t *theme);

uint32_t theme_state_color(const theme_t *theme, uint32_t base, bool hover, bool pressed);

uint32_t color_mix(uint32_t a, uint32_t b, uint32_t percent);

uint32_t color_alpha(uint32_t argb, uint32_t percent);
