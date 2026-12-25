#pragma once

#include <stdbool.h>
#include <stdint.h>

#define THEME_ACCENT_DEFAULT 0xFF6750A4u

#define THEME_FONT_SMALL 12.0f
#define THEME_FONT_BODY  14.0f
#define THEME_FONT_LARGE 16.0f
#define THEME_FONT_TITLE 22.0f

#define THEME_RADIUS_SMALL  4
#define THEME_RADIUS        8
#define THEME_RADIUS_LARGE 16

#define THEME_HOVER_PCT     8u
#define THEME_DISABLED_PCT 38u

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

void theme_init(theme_t *theme, uint32_t accent, bool dark);

bool theme_read_file(const char *path, uint32_t *accent, bool *dark);

void theme_get_desktop(uint32_t *accent, bool *dark);

void theme_load_desktop(theme_t *theme);

void theme_make_grey(theme_t *theme);

uint32_t theme_parse_color(const char *text, uint32_t fallback);

uint32_t color_mix(uint32_t a, uint32_t b, uint32_t percent);

uint32_t color_alpha(uint32_t argb, uint32_t percent);
