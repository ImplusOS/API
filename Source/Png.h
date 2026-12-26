#pragma once

#include "Deflate.h"

typedef struct {
    deflate_encoder_t deflate;
    int32_t  file;
    uint32_t width;
    uint32_t height;
    uint32_t row;
    uint32_t adler_a;
    uint32_t adler_b;
    uint8_t *line;
    uint8_t *above;
    bool     failed;
} png_writer_t;

bool png_begin(png_writer_t *w, const char *path, uint32_t width, uint32_t height);
bool png_add_row(png_writer_t *w, const uint32_t *pixels);
bool png_finish(png_writer_t *w);
