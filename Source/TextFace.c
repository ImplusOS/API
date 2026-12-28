#include "TextFace.h"

#include "File.h"

#include <stdlib.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_TRUETYPE_TABLES_H

#define FONT_MAX_BYTES (64u * 1024u * 1024u)
#define GLYPH_SLOTS    4096u
#define HASH_SLOTS     8192u
#define GLYPH_MAX_SIDE 256
#define NO_GLYPH       UINT32_MAX
#define WEIGHT_AXIS    FT_MAKE_TAG('w', 'g', 'h', 't')
#define AXES_MAX       8u

static const uint32_t k_weights[] = {
    TEXT_WEIGHT_LIGHT, TEXT_WEIGHT_REGULAR, TEXT_WEIGHT_MEDIUM, TEXT_WEIGHT_SEMIBOLD,
};
#define WEIGHTS ((uint32_t)(sizeof(k_weights) / sizeof(k_weights[0])))

static const char *const k_font_paths[] = {
    "/Userland/com.ImplusOS.windowmanager/Resource/Fonts/NotoSansJP-Variable.ttf",
    "/BootManager/Resource/Fonts/NotoSansJP-Regular.ttf",
};

typedef struct {
    text_glyph_t shape;
    uint8_t     *bitmap;
    uint32_t     codepoint;
    uint32_t     look;
    uint32_t     next;
    uint32_t     newer, older;
} cached_glyph_t;

struct text_face {
    FT_Library     library;
    uint8_t       *file;
    uint32_t       file_size;
    FT_Face        weights[WEIGHTS];
    uint32_t       pixels[WEIGHTS];
    int32_t        ascent, units;
    cached_glyph_t glyphs[GLYPH_SLOTS];
    uint32_t       buckets[HASH_SLOTS];
    uint32_t       used;
    uint32_t       newest, oldest;
};

uint32_t text_next_codepoint(const char **cursor)
{
    const uint8_t *text = (const uint8_t *)*cursor;
    const uint8_t first = *text;
    if (first == 0u) return 0u;
    ++text;
    uint32_t value = first, more = 0u;
    if (first >= 0xF8u || (first >= 0x80u && first < 0xC0u)) value = '?';
    else if (first >= 0xF0u) { value = first & 0x07u; more = 3u; }
    else if (first >= 0xE0u) { value = first & 0x0Fu; more = 2u; }
    else if (first >= 0xC0u) { value = first & 0x1Fu; more = 1u; }
    for (; more != 0u; --more, ++text) {
        if ((*text & 0xC0u) != 0x80u) { value = '?'; break; }
        value = (value << 6) | (*text & 0x3Fu);
    }
    *cursor = (const char *)text;
    return value <= 0x10FFFFu ? value : '?';
}

static uint8_t *read_font(const char *path, uint32_t *size)
{
    file_stat_t info;
    if (file_stat(path, &info) < 0 || !info.exists || info.is_dir || info.size == 0u ||
        info.size > FONT_MAX_BYTES) return NULL;
    const int32_t fd = file_open(path, 0);
    if (fd < 0) return NULL;
    uint8_t *data = malloc((size_t)info.size);
    uint64_t got = 0u;
    while (data != NULL && got < info.size) {
        const int64_t part = file_read(fd, data + got, info.size - got);
        if (part <= 0) break;
        got += (uint64_t)part;
    }
    file_close(fd);
    if (data != NULL && got != info.size) {
        free(data);
        return NULL;
    }
    *size = (uint32_t)info.size;
    return data;
}

static void use_weight(text_face_t *face, FT_Face made, uint32_t weight)
{
    FT_MM_Var *axes = NULL;
    FT_Fixed at[AXES_MAX];
    if (!FT_HAS_MULTIPLE_MASTERS(made) || FT_Get_MM_Var(made, &axes) != 0) return;
    if (axes->num_axis <= AXES_MAX) {
        for (FT_UInt i = 0u; i < axes->num_axis; ++i) {
            const FT_Var_Axis *axis = &axes->axis[i];
            at[i] = axis->def;
            if (axis->tag != WEIGHT_AXIS) continue;
            at[i] = (FT_Fixed)weight * 65536;
            if (at[i] < axis->minimum) at[i] = axis->minimum;
            if (at[i] > axis->maximum) at[i] = axis->maximum;
        }
        (void)FT_Set_Var_Design_Coordinates(made, axes->num_axis, at);
    }
    (void)FT_Done_MM_Var(face->library, axes);
}

static uint32_t weight_index(uint32_t weight)
{
    uint32_t best = 0u;
    for (uint32_t i = 1u; i < WEIGHTS; ++i) {
        if (k_weights[i] <= weight) best = i;
    }
    return best;
}

static FT_Face face_of_weight(text_face_t *face, uint32_t index)
{
    if (face->weights[index] != NULL) return face->weights[index];
    FT_Face made = NULL;
    if (FT_New_Memory_Face(face->library, face->file, (FT_Long)face->file_size, 0, &made) != 0)
        return NULL;
    use_weight(face, made, k_weights[index]);
    face->weights[index] = made;
    return made;
}

static void read_metrics(text_face_t *face, FT_Face made)
{
    face->units = made->units_per_EM != 0u ? made->units_per_EM : 1000;
    face->ascent = face->units * 88 / 100;
    const TT_OS2 *os2 = FT_Get_Sfnt_Table(made, FT_SFNT_OS2);
    if (os2 != NULL && os2->sTypoAscender > 0 && os2->sTypoAscender <= face->units)
        face->ascent = os2->sTypoAscender;
}

static bool use_file(text_face_t *face, const char *path)
{
    face->file = read_font(path, &face->file_size);
    if (face->file == NULL) return false;
    FT_Face regular = face_of_weight(face, weight_index(TEXT_WEIGHT_REGULAR));
    if (regular != NULL) {
        read_metrics(face, regular);
        return true;
    }
    free(face->file);
    face->file = NULL;
    return false;
}

text_face_t *text_face_open(void)
{
    text_face_t *face = calloc(1u, sizeof(*face));
    if (face == NULL) return NULL;
    if (FT_Init_FreeType(&face->library) != 0) {
        free(face);
        return NULL;
    }
    face->newest = face->oldest = NO_GLYPH;
    for (uint32_t i = 0u; i < HASH_SLOTS; ++i) face->buckets[i] = NO_GLYPH;
    for (uint32_t i = 0u; i < sizeof(k_font_paths) / sizeof(k_font_paths[0]); ++i) {
        if (use_file(face, k_font_paths[i])) return face;
    }
    (void)FT_Done_FreeType(face->library);
    free(face);
    return NULL;
}

static uint32_t bucket_of(uint32_t codepoint, uint32_t look)
{
    return ((codepoint * 2654435761u) ^ (look * 2246822519u)) % HASH_SLOTS;
}

static void unlink_age(text_face_t *face, uint32_t index)
{
    const cached_glyph_t *glyph = &face->glyphs[index];
    if (glyph->newer != NO_GLYPH) face->glyphs[glyph->newer].older = glyph->older;
    else face->newest = glyph->older;
    if (glyph->older != NO_GLYPH) face->glyphs[glyph->older].newer = glyph->newer;
    else face->oldest = glyph->newer;
}

static void make_newest(text_face_t *face, uint32_t index)
{
    cached_glyph_t *glyph = &face->glyphs[index];
    glyph->newer = NO_GLYPH;
    glyph->older = face->newest;
    if (face->newest != NO_GLYPH) face->glyphs[face->newest].newer = index;
    else face->oldest = index;
    face->newest = index;
}

static uint32_t take_slot(text_face_t *face)
{
    if (face->used < GLYPH_SLOTS) return face->used++;
    const uint32_t index = face->oldest;
    cached_glyph_t *glyph = &face->glyphs[index];
    uint32_t *link = &face->buckets[bucket_of(glyph->codepoint, glyph->look)];
    while (*link != index) link = &face->glyphs[*link].next;
    *link = glyph->next;
    unlink_age(face, index);
    free(glyph->bitmap);
    return index;
}

static void copy_bitmap(cached_glyph_t *glyph, const FT_Bitmap *bitmap)
{
    if (bitmap->width == 0u || bitmap->rows == 0u || bitmap->pitch <= 0 ||
        bitmap->width > GLYPH_MAX_SIDE || bitmap->rows > GLYPH_MAX_SIDE) return;
    glyph->bitmap = malloc((size_t)bitmap->width * bitmap->rows);
    if (glyph->bitmap == NULL) return;
    for (uint32_t row = 0u; row < bitmap->rows; ++row) {
        memcpy(glyph->bitmap + (size_t)row * bitmap->width,
               bitmap->buffer + (size_t)row * (size_t)bitmap->pitch, bitmap->width);
    }
    glyph->shape.width = (int32_t)bitmap->width;
    glyph->shape.height = (int32_t)bitmap->rows;
    glyph->shape.coverage = glyph->bitmap;
}

static void render(text_face_t *face, cached_glyph_t *glyph, uint32_t pixels, uint32_t index)
{
    FT_Face made = face_of_weight(face, index);
    if (made == NULL) return;
    if (face->pixels[index] != pixels) {
        if (FT_Set_Pixel_Sizes(made, 0u, pixels) != 0) return;
        face->pixels[index] = pixels;
    }
    if (FT_Load_Char(made, glyph->codepoint, FT_LOAD_RENDER) != 0) return;
    const FT_GlyphSlot slot = made->glyph;
    glyph->shape.left = slot->bitmap_left;
    glyph->shape.top = -slot->bitmap_top;
    glyph->shape.advance = (int32_t)((slot->advance.x + 32) >> 6);
    copy_bitmap(glyph, &slot->bitmap);
}

const text_glyph_t *text_face_glyph(text_face_t *face, uint32_t codepoint,
                                    uint32_t pixels, uint32_t weight)
{
    if (face == NULL || pixels == 0u) return NULL;
    const uint32_t index = weight_index(weight);
    const uint32_t look = pixels * WEIGHTS + index;
    const uint32_t bucket = bucket_of(codepoint, look);
    for (uint32_t at = face->buckets[bucket]; at != NO_GLYPH; at = face->glyphs[at].next) {
        const cached_glyph_t *glyph = &face->glyphs[at];
        if (glyph->codepoint != codepoint || glyph->look != look) continue;
        if (face->newest != at) {
            unlink_age(face, at);
            make_newest(face, at);
        }
        return &glyph->shape;
    }
    const uint32_t slot = take_slot(face);
    cached_glyph_t *glyph = &face->glyphs[slot];
    memset(glyph, 0, sizeof(*glyph));
    glyph->codepoint = codepoint;
    glyph->look = look;
    render(face, glyph, pixels, index);
    glyph->next = face->buckets[bucket];
    face->buckets[bucket] = slot;
    make_newest(face, slot);
    return &glyph->shape;
}

int32_t text_face_baseline(const text_face_t *face, uint32_t pixels)
{
    if (face == NULL) return 0;
    return ((int32_t)pixels * face->ascent + face->units / 2) / face->units;
}

int32_t text_face_width(text_face_t *face, const char *text, int32_t bytes,
                        uint32_t pixels, uint32_t weight)
{
    if (face == NULL || text == NULL) return 0;
    const char *end = bytes < 0 ? NULL : text + bytes;
    int32_t width = 0;
    while (*text != '\0' && (end == NULL || text < end)) {
        const uint32_t codepoint = text_next_codepoint(&text);
        const text_glyph_t *glyph = text_face_glyph(face, codepoint, pixels, weight);
        if (glyph != NULL) width += glyph->advance;
    }
    return width;
}
