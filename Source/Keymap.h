#pragma once

#include <stdint.h>

#include "Input.h"

typedef enum {
    KEYMAP_US = 0,
    KEYMAP_JIS,
    KEYMAP_COUNT
} keymap_layout_t;

typedef struct {
    uint8_t evdev_code;
    char    plain;
    char    shifted;
} keymap_difference_t;

const char *keymap_name(keymap_layout_t layout);
const char *keymap_label(keymap_layout_t layout);
keymap_layout_t keymap_from_name(const char *name);

const char *keymap_xkb_symbols(keymap_layout_t layout);

const keymap_difference_t *keymap_differences(keymap_layout_t layout,
                                              uint32_t *count);

uint32_t keymap_next_codepoint(const char **text);
uint32_t keymap_keysym(uint32_t codepoint);

void keymap_apply(keymap_layout_t layout, input_keyboard_event_t *event);
