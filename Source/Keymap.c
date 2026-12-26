#include "Language.h"
#include "Keymap.h"

#include <stddef.h>
#include <string.h>

#include "../../../Kernel/Source/Include/Kernel/KeyCodes.h"

#define EVDEV_YEN 124u
#define EVDEV_RO  89u

typedef struct {
    const char *name;
    const char *label;
    const char *xkb_symbols;
} keymap_entry_t;

static const keymap_entry_t k_layouts[KEYMAP_COUNT] = {
    [KEYMAP_US]  = { "us", "英語 (US)", "pc+us+inet(evdev)" },
    [KEYMAP_JIS] = { "jp", "日本語 (JIS)", "pc+jp+inet(evdev)" },
};

static const keymap_difference_t k_us[] = {
    { KEY_2, '2', '@' },          { KEY_6, '6', '^' },
    { KEY_7, '7', '&' },          { KEY_8, '8', '*' },
    { KEY_9, '9', '(' },          { KEY_0, '0', ')' },
    { KEY_MINUS, '-', '_' },      { KEY_EQUAL, '=', '+' },
    { KEY_LEFTBRACE, '[', '{' },  { KEY_RIGHTBRACE, ']', '}' },
    { KEY_SEMICOLON, ';', ':' },  { KEY_APOSTROPHE, '\'', '"' },
    { KEY_GRAVE, '`', '~' },      { KEY_BACKSLASH, '\\', '|' },
    { EVDEV_YEN, '\\', '|' },     { EVDEV_RO, '\\', '_' },
};

static const keymap_difference_t k_jis[] = {
    { KEY_2, '2', '"' },          { KEY_6, '6', '&' },
    { KEY_7, '7', '\'' },         { KEY_8, '8', '(' },
    { KEY_9, '9', ')' },          { KEY_0, '0', '\0' },
    { KEY_MINUS, '-', '=' },      { KEY_EQUAL, '^', '~' },
    { KEY_LEFTBRACE, '@', '`' },  { KEY_RIGHTBRACE, '[', '{' },
    { KEY_SEMICOLON, ';', '+' },  { KEY_APOSTROPHE, ':', '*' },
    { KEY_GRAVE, '\0', '\0' },    { KEY_BACKSLASH, ']', '}' },
    { EVDEV_YEN, '\\', '|' },     { EVDEV_RO, '\\', '_' },
};

static keymap_layout_t valid_layout(keymap_layout_t layout)
{
    return (uint32_t)layout < (uint32_t)KEYMAP_COUNT ? layout : KEYMAP_US;
}

const char *keymap_name(keymap_layout_t layout)
{
    return k_layouts[valid_layout(layout)].name;
}

const char *keymap_label(keymap_layout_t layout)
{
    return TR(k_layouts[valid_layout(layout)].label);
}

const char *keymap_xkb_symbols(keymap_layout_t layout)
{
    return k_layouts[valid_layout(layout)].xkb_symbols;
}

keymap_layout_t keymap_from_name(const char *name)
{
    for (uint32_t i = 0u; name != NULL && i < (uint32_t)KEYMAP_COUNT; ++i) {
        if (strcmp(k_layouts[i].name, name) == 0) return (keymap_layout_t)i;
    }
    return KEYMAP_US;
}

const keymap_difference_t *keymap_differences(keymap_layout_t layout,
                                              uint32_t *count)
{
    if (valid_layout(layout) == KEYMAP_JIS) {
        *count = (uint32_t)(sizeof(k_jis) / sizeof(k_jis[0]));
        return k_jis;
    }
    *count = (uint32_t)(sizeof(k_us) / sizeof(k_us[0]));
    return k_us;
}

uint32_t keymap_next_codepoint(const char **text)
{
    const unsigned char *p = (const unsigned char *)*text;
    if (p[0] == 0u) return 0u;
    uint32_t extra = p[0] >= 0xF0u ? 3u : p[0] >= 0xE0u ? 2u : p[0] >= 0xC0u ? 1u : 0u;
    uint32_t value = extra == 3u ? p[0] & 0x07u
                   : extra == 2u ? p[0] & 0x0Fu
                   : extra == 1u ? p[0] & 0x1Fu : p[0];
    ++p;
    for (; extra != 0u && (*p & 0xC0u) == 0x80u; --extra) {
        value = (value << 6) | (*p++ & 0x3Fu);
    }
    *text = (const char *)p;
    return value;
}

uint32_t keymap_keysym(uint32_t codepoint)
{
    if (codepoint == '\n') return 0xFF0Du;
    if (codepoint == '\t') return 0xFF09u;
    return codepoint < 0x100u ? codepoint : 0x01000000u | codepoint;
}

void keymap_apply(keymap_layout_t layout, input_keyboard_event_t *event)
{
    uint16_t code = event->keycode;
    if (code == KEY_YEN) {
        code = EVDEV_YEN;
    } else if (code == KEY_RO) {
        code = EVDEV_RO;
    }
    uint32_t count = 0u;
    const keymap_difference_t *table = keymap_differences(layout, &count);
    for (uint32_t i = 0u; i < count; ++i) {
        if (table[i].evdev_code == code) {
            event->ascii = (uint8_t)((event->modifiers & INPUT_KBD_MOD_SHIFT) != 0u
                                         ? table[i].shifted : table[i].plain);
            return;
        }
    }
}
