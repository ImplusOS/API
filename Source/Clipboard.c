#include "Clipboard.h"

#include "File.h"
#include "Process.h"
#include "Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CLIPBOARD_MAGIC 0x50494C43u
#define CLIPBOARD_NAME  "clipboard"

typedef struct {
    uint32_t magic;
    uint32_t length;
    uint64_t serial;
} clipboard_header_t;

static int32_t open_clipboard(clipboard_header_t *header)
{
    char path[SESSION_PATH_MAX];
    if (!session_runtime_path(CLIPBOARD_NAME, path, sizeof(path))) return -1;
    const int32_t fd = file_open(path, 0u);
    if (fd < 0) return -1;
    if (file_read(fd, header, sizeof(*header)) != (int64_t)sizeof(*header) ||
        header->magic != CLIPBOARD_MAGIC || header->length > CLIPBOARD_MAX) {
        (void)file_close(fd);
        return -1;
    }
    return fd;
}

uint64_t clipboard_serial(void)
{
    clipboard_header_t header;
    const int32_t fd = open_clipboard(&header);
    if (fd < 0) return 0u;
    (void)file_close(fd);
    return header.serial;
}

static bool write_all(int32_t fd, const void *data, size_t size)
{
    const uint8_t *p = data;
    while (size != 0u) {
        const int64_t n = file_write(fd, p, size);
        if (n <= 0) return false;
        p += n;
        size -= (size_t)n;
    }
    return true;
}

uint64_t clipboard_set_text(const char *text, size_t length)
{
    if (length == 0u || length > CLIPBOARD_MAX) return 0u;
    const int32_t self = process_get_current_pid();
    char path[SESSION_PATH_MAX], next[SESSION_PATH_MAX + 16u];
    if (!session_runtime_path(CLIPBOARD_NAME, path, sizeof(path))) return 0u;
    snprintf(next, sizeof(next), "%s.%d", path, (int)self);
    const clipboard_header_t header = {
        .magic = CLIPBOARD_MAGIC,
        .length = (uint32_t)length,
        .serial = (get_uptime_ms() << 16) | ((uint64_t)self & 0xFFFFu),
    };
    const int32_t fd = file_creat(next);
    if (fd < 0) return 0u;
    const bool written = write_all(fd, &header, sizeof(header)) && write_all(fd, text, length);
    (void)file_close(fd);
    if (!written || file_rename(next, path) < 0) {
        (void)file_unlink(next);
        return 0u;
    }
    return header.serial;
}

char *clipboard_get_text(size_t *length)
{
    clipboard_header_t header;
    const int32_t fd = open_clipboard(&header);
    if (fd < 0) return NULL;
    char *text = malloc((size_t)header.length + 1u);
    size_t got = 0u;
    while (text != NULL && got < header.length) {
        const int64_t n = file_read(fd, text + got, header.length - got);
        if (n <= 0) break;
        got += (size_t)n;
    }
    (void)file_close(fd);
    if (text == NULL) return NULL;
    text[got] = '\0';
    if (length != NULL) *length = got;
    return text;
}

bool clipboard_get_line(char *out, size_t capacity)
{
    size_t length = 0u;
    char *text = clipboard_get_text(&length);
    size_t used = 0u;
    for (size_t i = 0u; text != NULL && i < length;) {
        const unsigned char c = (unsigned char)text[i];
        if (c == '\n' || c == '\r') break;
        const size_t size = c < 0x80u ? 1u : c < 0xE0u ? 2u : c < 0xF0u ? 3u : 4u;
        if (i + size > length || used + size >= capacity) break;
        if (c >= 0x20u && c != 0x7Fu) {
            memcpy(out + used, text + i, size);
            used += size;
        }
        i += size;
    }
    free(text);
    out[used] = '\0';
    return used != 0u;
}
