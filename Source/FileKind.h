#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FILE_KIND_FOLDER = 0,
    FILE_KIND_FILE,
    FILE_KIND_TEXT,
    FILE_KIND_IMAGE,
    FILE_KIND_WIN_EXE,
    FILE_KIND_WIN_MSI,
    FILE_KIND_WIN_BATCH,
    FILE_KIND_NATIVE_APP,
    FILE_KIND_ARCHIVE,
    FILE_KIND_AUDIO,
    FILE_KIND_VIDEO,
    FILE_KIND_DESKTOP,
    FILE_KIND_DOCUMENT,
    FILE_KIND_COUNT
} file_kind_t;

file_kind_t file_kind_of(const char *name, bool is_dir);

const char *file_kind_name(const char *name);

uint32_t file_kind_color(file_kind_t kind, uint32_t other);
