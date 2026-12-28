#include "Theme.h"
#include "Settings.h"

#include "File.h"

#include <stdlib.h>
#include <string.h>

static const char *const k_theme_paths[] = {
    "/Userland/com.ImplusOS.windowmanager/Resource/Themes/Default.theme",
    "/var/System/shell.theme",
};

uint32_t color_mix(uint32_t a, uint32_t b, uint32_t percent)
{
    if (percent > 100u) percent = 100u;
    uint32_t out = 0xFF000000u;
    for (uint32_t shift = 0u; shift <= 16u; shift += 8u) {
        uint32_t ca = (a >> shift) & 0xFFu, cb = (b >> shift) & 0xFFu;
        out |= ((ca * (100u - percent) + cb * percent + 50u) / 100u) << shift;
    }
    return out;
}

uint32_t color_alpha(uint32_t argb, uint32_t percent)
{
    if (percent > 100u) percent = 100u;
    return (argb & 0x00FFFFFFu) | (((255u * percent + 50u) / 100u) << 24);
}

static const theme_t k_light = {
    .dark        = false,
    .accent      = 0xFF3C3C3Cu,
    .on_accent   = 0xFFFFFFFFu,
    .accent_soft = 0xFFE1E1E1u,
    .bg          = 0xFFF4F4F4u,
    .surface     = 0xFFFFFFFFu,
    .surface_alt = 0xFFEBEBEBu,
    .border      = 0xFFD4D4D4u,
    .text        = 0xFF1C1C1Cu,
    .text_dim    = 0xFF5E5E5Eu,
    .danger      = 0xFFC8371Bu,
    .on_danger   = 0xFFFFFFFFu,
};

static const theme_t k_dark = {
    .dark        = true,
    .accent      = 0xFFD0D0D0u,
    .on_accent   = 0xFF141414u,
    .accent_soft = 0xFF4A4A4Au,
    .bg          = 0xFF171717u,
    .surface     = 0xFF212121u,
    .surface_alt = 0xFF2C2C2Cu,
    .border      = 0xFF404040u,
    .text        = 0xFFECECECu,
    .text_dim    = 0xFFA6A6A6u,
    .danger      = 0xFFF0795Cu,
    .on_danger   = 0xFF2A0B04u,
};

void theme_init(theme_t *t, bool dark)
{
    if (t) *t = dark ? k_dark : k_light;
}

uint32_t theme_state_color(const theme_t *t, uint32_t base, bool hover, bool pressed)
{
    if (!hover && !pressed) return base;
    return color_mix(base, base == t->accent ? t->on_accent : t->text,
                     pressed ? THEME_PRESSED_PCT : THEME_HOVER_PCT);
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') ++s;
    size_t n = strlen(s);
    while (n > 0u && (s[n - 1u] == ' ' || s[n - 1u] == '\t' || s[n - 1u] == '\r'))
        s[--n] = '\0';
    return s;
}

bool theme_read_file(const char *path, bool *dark)
{
    file_stat_t st;
    if (!path || file_stat(path, &st) < 0 || !st.exists || st.is_dir ||
        st.size == 0u || st.size > 65536u)
        return false;
    int32_t fd = file_open(path, 0);
    if (fd < 0) return false;
    char *buf = (char *)malloc((size_t)st.size + 1u);
    if (!buf) { file_close(fd); return false; }
    int64_t got = file_read(fd, buf, st.size);
    file_close(fd);
    if (got <= 0) { free(buf); return false; }
    buf[(size_t)got] = '\0';

    for (char *line = buf; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = '\0';
        char *eq = strchr(line, '=');
        if (eq && *line != ';' && *line != '#' && *line != '[') {
            *eq = '\0';
            const char *key = trim(line), *value = trim(eq + 1);
            if (strcmp(key, "mode") == 0 && dark)
                *dark = strcmp(value, "dark") == 0;
        }
        line = next;
    }
    free(buf);
    return true;
}

bool theme_desktop_is_dark(void)
{
    bool dark = false;
    for (uint32_t i = 0u; i < sizeof(k_theme_paths) / sizeof(k_theme_paths[0]); ++i)
        (void)theme_read_file(k_theme_paths[i], &dark);
    desktop_settings_t settings;
    (void)settings_load(&settings);
    if (settings.mode != SETTINGS_MODE_THEME) dark = settings.mode == SETTINGS_MODE_DARK;
    return dark;
}

void theme_load_desktop(theme_t *theme)
{
    theme_init(theme, theme_desktop_is_dark());
}
