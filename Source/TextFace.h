#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TEXT_WEIGHT_LIGHT    300u
#define TEXT_WEIGHT_REGULAR  400u
#define TEXT_WEIGHT_MEDIUM   500u
#define TEXT_WEIGHT_SEMIBOLD 600u

typedef struct text_face text_face_t;

typedef struct {
    int32_t        width, height;
    int32_t        left, top;
    int32_t        advance;
    const uint8_t *coverage;
} text_glyph_t;

text_face_t *text_face_open(void);

const text_glyph_t *text_face_glyph(text_face_t *face, uint32_t codepoint,
                                    uint32_t pixels, uint32_t weight);

int32_t text_face_baseline(const text_face_t *face, uint32_t pixels);

int32_t text_face_width(text_face_t *face, const char *text, int32_t bytes,
                        uint32_t pixels, uint32_t weight);

uint32_t text_next_codepoint(const char **cursor);
