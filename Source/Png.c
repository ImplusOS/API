#include "Png.h"

#include "File.h"

#include <stdlib.h>
#include <string.h>

#define CHANNELS    3u
#define ADLER_PRIME 65521u

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static bool write_all(int32_t file, const uint8_t *data, size_t size)
{
    while (size != 0u) {
        const int64_t n = file_write(file, data, size);
        if (n <= 0) return false;
        data += n;
        size -= (size_t)n;
    }
    return true;
}

static bool write_chunk(int32_t file, const char *type, const uint8_t *data, size_t size)
{
    uint8_t head[8];
    uint8_t tail[4];
    put_u32(head, (uint32_t)size);
    memcpy(&head[4], type, 4u);
    put_u32(tail, crc32_update(crc32_update(0u, type, 4u), data, size));
    return write_all(file, head, sizeof(head)) && write_all(file, data, size) &&
           write_all(file, tail, sizeof(tail));
}

static bool write_compressed(void *context, const uint8_t *data, size_t size)
{
    const png_writer_t *w = context;
    return write_chunk(w->file, "IDAT", data, size);
}

bool png_begin(png_writer_t *w, const char *path, uint32_t width, uint32_t height)
{
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    static const uint8_t zlib_head[2] = {0x78, 0x5E};
    uint8_t header[13] = {0};
    w->file = -1;
    w->width = width;
    w->height = height;
    w->row = 0u;
    w->adler_a = 1u;
    w->adler_b = 0u;
    w->failed = false;
    w->line = calloc((size_t)width * CHANNELS + 1u, 1u);
    w->above = calloc((size_t)width * CHANNELS + 1u, 1u);
    if (w->line != NULL && w->above != NULL) {
        w->file = file_creat(path);
    }
    if (w->file < 0) {
        free(w->line);
        free(w->above);
        return false;
    }
    put_u32(&header[0], width);
    put_u32(&header[4], height);
    header[8] = 8u;
    header[9] = 2u;
    deflate_begin(&w->deflate, write_compressed, w);
    w->failed = !write_all(w->file, signature, sizeof(signature)) ||
                !write_chunk(w->file, "IHDR", header, sizeof(header)) ||
                !write_chunk(w->file, "IDAT", zlib_head, sizeof(zlib_head));
    return true;
}

static void add_checksum(png_writer_t *w, const uint8_t *data, size_t size)
{
    for (size_t i = 0u; i < size; ++i) {
        w->adler_a = (w->adler_a + data[i]) % ADLER_PRIME;
        w->adler_b = (w->adler_b + w->adler_a) % ADLER_PRIME;
    }
}

bool png_add_row(png_writer_t *w, const uint32_t *pixels)
{
    if (w->failed || w->row == w->height) return false;
    const size_t size = (size_t)w->width * CHANNELS + 1u;
    w->line[0] = 2u;
    for (uint32_t x = 0u; x < w->width; ++x) {
        uint8_t *now = &w->line[1u + x * CHANNELS];
        uint8_t *old = &w->above[1u + x * CHANNELS];
        const uint8_t rgb[CHANNELS] = {
            (uint8_t)(pixels[x] >> 16), (uint8_t)(pixels[x] >> 8), (uint8_t)pixels[x],
        };
        for (uint32_t c = 0u; c < CHANNELS; ++c) {
            now[c] = (uint8_t)(rgb[c] - old[c]);
            old[c] = rgb[c];
        }
    }
    ++w->row;
    add_checksum(w, w->line, size);
    w->failed = !deflate_add(&w->deflate, w->line, size);
    return !w->failed;
}

bool png_finish(png_writer_t *w)
{
    uint8_t adler[4];
    put_u32(adler, (w->adler_b << 16) | w->adler_a);
    const bool done = !w->failed && w->row == w->height && deflate_finish(&w->deflate) &&
                      write_chunk(w->file, "IDAT", adler, sizeof(adler)) &&
                      write_chunk(w->file, "IEND", adler, 0u);
    (void)file_close(w->file);
    free(w->line);
    free(w->above);
    return done;
}
