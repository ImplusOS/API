#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CLIPBOARD_MAX      (4u * 1024u * 1024u)

uint64_t clipboard_serial(void);
uint64_t clipboard_set_text(const char *text, size_t length);
char *clipboard_get_text(size_t *length);
bool clipboard_get_line(char *out, size_t capacity);
