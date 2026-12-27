#include "Settings.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Broker.h"
#include "File.h"
#include "IPC.h"
#include "Session.h"
#include "TimeZone.h"
#include "Window.h"
#include "WM_Protocol.h"

#define SETTINGS_DIR       ".config/implusos"
#define SETTINGS_FILE      "/desktop.conf"
#define SETTINGS_BYTES_MAX 4096u

#define SETTINGS_MACHINE_FILE "/home/.implusos.conf"

void settings_defaults(desktop_settings_t *out)
{
    memset(out, 0, sizeof(*out));
    out->volume = 80u;
    out->keyboard = KEYMAP_US;
    out->scale = SETTINGS_SCALE_MIN;
    snprintf(out->timezone, sizeof(out->timezone), "%s", TIMEZONE_DEFAULT_NAME);
}

static bool settings_path(char *out, uint32_t cap)
{
    char dir[SESSION_PATH_MAX];
    if (!session_user_dir(SETTINGS_DIR, dir, sizeof(dir))) return false;
    const int n = snprintf(out, cap, "%s%s", dir, SETTINGS_FILE);
    return n > 0 && (uint32_t)n < cap;
}

static uint32_t number_in(const char *text, uint32_t top, uint32_t fallback)
{
    if (text[0] < '0' || text[0] > '9') return fallback;
    uint32_t value = 0u;
    for (; *text >= '0' && *text <= '9'; ++text) {
        value = value * 10u + (uint32_t)(*text - '0');
        if (value > top) return top;
    }
    return value;
}

static void apply_line(desktop_settings_t *s, const char *key, const char *value)
{
    if (strcmp(key, "volume") == 0) {
        s->volume = number_in(value, 100u, s->volume);
    } else if (strcmp(key, "muted") == 0) {
        s->muted = number_in(value, 1u, 0u) != 0u;
    } else if (strcmp(key, "keyboard") == 0) {
        s->keyboard = keymap_from_name(value);
    } else if (strcmp(key, "ime") == 0) {
        s->ime_on = number_in(value, 1u, 0u) != 0u;
    } else if (strcmp(key, "mode") == 0) {
        s->mode = strcmp(value, "dark") == 0  ? SETTINGS_MODE_DARK
                : strcmp(value, "light") == 0 ? SETTINGS_MODE_LIGHT
                                              : SETTINGS_MODE_THEME;
    } else if (strcmp(key, "timezone") == 0) {
        if (timezone_find(value) != NULL) {
            snprintf(s->timezone, sizeof(s->timezone), "%s", value);
        }
    } else if (strcmp(key, "wallpaper") == 0) {
        snprintf(s->wallpaper, sizeof(s->wallpaper), "%s", value);
    } else if (strcmp(key, "lock_after_minutes") == 0) {
        s->lock_after_minutes = number_in(value, 240u, 0u);
    } else if (strcmp(key, "display_off_minutes") == 0) {
        s->display_off_minutes = number_in(value, 240u, 0u);
    } else if (strcmp(key, "power_button") == 0) {
        s->power_button = strcmp(value, "sleep") == 0   ? SETTINGS_POWER_BUTTON_SLEEP
                        : strcmp(value, "nothing") == 0 ? SETTINGS_POWER_BUTTON_NOTHING
                                                        : SETTINGS_POWER_BUTTON_OFF;
    } else if (strcmp(key, "scale") == 0) {
        const uint32_t scale = number_in(value, SETTINGS_SCALE_MAX, SETTINGS_SCALE_MIN);
        s->scale = scale < SETTINGS_SCALE_MIN ? SETTINGS_SCALE_MIN : scale;
    } else if (strcmp(key, "language") == 0) {
        s->language = strcmp(value, "en") == 0 ? SETTINGS_LANGUAGE_ENGLISH
                                               : SETTINGS_LANGUAGE_JAPANESE;
    } else if (strcmp(key, "reduce_motion") == 0) {
        s->reduce_motion = number_in(value, 1u, 0u) != 0u;
    } else if (strcmp(key, "sticky_keys") == 0) {
        s->sticky_keys = number_in(value, 1u, 0u) != 0u;
    } else if (strcmp(key, "display") == 0) {
        snprintf(s->display, sizeof(s->display), "%s", value);
    }
}

static void apply_text(desktop_settings_t *out, char *text)
{
    for (char *line = text; line != NULL && *line != '\0';) {
        char *end = strchr(line, '\n');
        if (end != NULL) *end++ = '\0';
        char *value = strchr(line, '=');
        if (value != NULL) {
            *value++ = '\0';
            apply_line(out, line, value);
        }
        line = end;
    }
}

static bool read_settings(const char *path, desktop_settings_t *out)
{
    const int32_t fd = file_open(path, 0u);
    if (fd < 0) return false;
    char text[SETTINGS_BYTES_MAX];
    const int64_t got = file_read(fd, text, sizeof(text) - 1u);
    (void)file_close(fd);
    if (got <= 0) return false;
    text[got] = '\0';
    apply_text(out, text);
    return true;
}

static bool write_settings(const char *path, const char *text, int length)
{
    char next[SESSION_PATH_MAX + 24u];
    snprintf(next, sizeof(next), "%s.new", path);
    const int32_t fd = file_creat(next);
    if (fd < 0) return false;
    const bool written = file_write(fd, text, (uint64_t)length) == length;
    (void)file_close(fd);
    return written && file_rename(next, path) >= 0;
}

bool settings_load_machine(desktop_settings_t *out)
{
    settings_defaults(out);
    return read_settings(SETTINGS_MACHINE_FILE, out);
}

bool settings_load(desktop_settings_t *out)
{
    (void)settings_load_machine(out);
    char path[SESSION_PATH_MAX + 16u];
    return settings_path(path, sizeof(path)) && read_settings(path, out);
}

static int describe_machine(const desktop_settings_t *s, char *text, size_t size)
{
    const int n = snprintf(text, size, "keyboard=%s\ntimezone=%s\ndisplay=%s\nscale=%u\n"
                           "language=%s\n",
                           keymap_name(s->keyboard), s->timezone, s->display,
                           (unsigned)s->scale,
                           s->language == SETTINGS_LANGUAGE_ENGLISH ? "en" : "ja");
    return n > 0 && (size_t)n < size ? n : 0;
}

static bool write_machine(const desktop_settings_t *s)
{
    char text[BROKER_TEXT_MAX];
    const int size = describe_machine(s, text, sizeof(text));
    return size != 0 && write_settings(SETTINGS_MACHINE_FILE, text, size);
}

bool settings_store_machine_text(char *text)
{
    desktop_settings_t s;
    (void)settings_load_machine(&s);
    apply_text(&s, text);
    return write_machine(&s);
}

bool settings_save_machine(const desktop_settings_t *s)
{
    desktop_settings_t stored;
    char now[BROKER_TEXT_MAX], wanted[BROKER_TEXT_MAX];
    const bool exists = settings_load_machine(&stored);
    if (describe_machine(s, wanted, sizeof(wanted)) == 0) return false;
    if (exists && describe_machine(&stored, now, sizeof(now)) != 0 &&
        strcmp(now, wanted) == 0) return true;
    const broker_result_t result = broker_save_machine(wanted);
    return result == BROKER_UNREACHABLE ? write_machine(s) : result == BROKER_DONE;
}

bool settings_save(const desktop_settings_t *s)
{
    char path[SESSION_PATH_MAX + 16u];
    if (!settings_path(path, sizeof(path))) return false;
    char text[SETTINGS_BYTES_MAX];
    const int shared = describe_machine(s, text, sizeof(text));
    if (shared == 0) return false;
    (void)settings_save_machine(s);
    const int own = snprintf(text + shared, sizeof(text) - (size_t)shared,
        "mode=%s\nvolume=%u\nmuted=%u\nime=%u\nwallpaper=%s\nlock_after_minutes=%u\n"
        "reduce_motion=%u\nsticky_keys=%u\ndisplay_off_minutes=%u\npower_button=%s\n",
        s->mode == SETTINGS_MODE_DARK ? "dark" : s->mode == SETTINGS_MODE_LIGHT ? "light" : "theme",
        (unsigned)s->volume, s->muted ? 1u : 0u, s->ime_on ? 1u : 0u,
        s->wallpaper, (unsigned)s->lock_after_minutes, s->reduce_motion ? 1u : 0u,
        s->sticky_keys ? 1u : 0u, (unsigned)s->display_off_minutes,
        s->power_button == SETTINGS_POWER_BUTTON_SLEEP     ? "sleep"
        : s->power_button == SETTINGS_POWER_BUTTON_NOTHING ? "nothing" : "off");
    if (own <= 0 || (uint32_t)(shared + own) >= sizeof(text)) return false;
    return write_settings(path, text, shared + own);
}

void settings_announce(void)
{
    const int32_t pid = window_get_wm_pid();
    if (pid <= 0) return;
    wm_msg_header_t header;
    memset(&header, 0, sizeof(header));
    header.type = WM_SETTINGS_CHANGED;
    (void)ipc_send_message(pid, &header, sizeof(header));
}

const char *settings_timezone_rule(const desktop_settings_t *s)
{
    const timezone_entry_t *zone = timezone_find(s->timezone);
    if (zone == NULL) zone = timezone_find(TIMEZONE_DEFAULT_NAME);
    return zone->rule;
}
