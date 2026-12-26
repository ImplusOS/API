#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DEFLATE_WINDOW      32768u
#define DEFLATE_BLOCK       32768u
#define DEFLATE_HASH_SIZE   32768u
#define DEFLATE_LITERALS    286u
#define DEFLATE_DISTANCES   30u

typedef bool (*deflate_write_t)(void *context, const uint8_t *data, size_t size);
typedef int64_t (*deflate_read_t)(void *context, uint8_t *data, size_t size);

typedef struct {
    deflate_write_t write;
    void    *context;
    uint8_t  history[DEFLATE_WINDOW + DEFLATE_BLOCK];
    uint32_t history_size;
    uint32_t block_size;
    int32_t  head[DEFLATE_HASH_SIZE];
    int32_t  previous[DEFLATE_WINDOW + DEFLATE_BLOCK];
    uint32_t tokens[DEFLATE_BLOCK];
    uint32_t token_count;
    uint32_t literal_uses[DEFLATE_LITERALS];
    uint32_t distance_uses[DEFLATE_DISTANCES];
    uint8_t  out[4096];
    uint32_t out_size;
    uint32_t bits;
    uint32_t bit_count;
    bool     failed;
} deflate_encoder_t;

typedef struct {
    deflate_read_t  read;
    deflate_write_t write;
    void    *context;
    uint64_t limit;
    uint8_t  in[4096];
    uint32_t in_at;
    uint32_t in_size;
    uint8_t  window[DEFLATE_WINDOW];
    uint32_t window_at;
    uint32_t window_sent;
    uint64_t produced;
    uint32_t bits;
    uint32_t bit_count;
    bool     failed;
} deflate_decoder_t;

uint32_t crc32_update(uint32_t crc, const void *data, size_t size);

void deflate_begin(deflate_encoder_t *e, deflate_write_t write, void *context);
bool deflate_add(deflate_encoder_t *e, const void *data, size_t size);
bool deflate_finish(deflate_encoder_t *e);

bool deflate_decode(deflate_decoder_t *d, deflate_read_t read, deflate_write_t write,
                    void *context, uint64_t limit);
