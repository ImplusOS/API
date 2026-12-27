#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CLIPBOARD_MAX        (32u * 1024u * 1024u)
#define CLIPBOARD_FILES_NAME "files.clipboard"

typedef struct {
    const void *text;
    size_t      text_length;
    const void *png;
    size_t      png_length;
} clipboard_content_t;

uint64_t clipboard_serial(void);
uint64_t clipboard_offers(bool *text, bool *png);
uint64_t clipboard_set(const clipboard_content_t *content);
uint64_t clipboard_set_text(const char *text, size_t length);
char *clipboard_get_text(size_t *length);
void *clipboard_get_png(size_t *length);
bool clipboard_get_line(char *out, size_t capacity);
void clipboard_clear(void);
