#include "UI.h"

#include "File.h"
#include "Graphics.h"
#include "Process.h"
#include "Serial.h"
#include "Language.h"
#include "Settings.h"
#include "TextFace.h"
#include "Window.h"
#include "WM_Protocol.h"

#include "../../../Kernel/Source/Include/Kernel/KeyCodes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *ui_realloc(void *p, size_t old_size, size_t new_size)
{
    if (new_size == 0) { free(p); return NULL; }
    void *q = malloc(new_size);
    if (q && p) memcpy(q, p, old_size < new_size ? old_size : new_size);
    if (q) free(p);
    return q;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wshadow"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#define STBI_MALLOC(z)              malloc(z)
#define STBI_REALLOC(p, z)          ui_realloc(p, 0, z)
#define STBI_REALLOC_SIZED(p, o, z) ui_realloc(p, o, z)
#define STBI_FREE(p)                free(p)
#include "Header/stb_image.h"
#pragma GCC diagnostic pop

static ui_app_t *g_ui;
static bool      g_dirty = true;
static bool      g_layout = true;
static bool      g_running = true;

#define UI_SCALE_ONE     100
#define UI_MAX_DIALOGS   4
static ui_dialog_t       *g_dialogs[UI_MAX_DIALOGS];
static ui_pointer_state_t g_app_pointer;
static int32_t            g_scale = UI_SCALE_ONE;
static bool               g_reduce_motion;

static int32_t to_pixels(int32_t v)
{
    const int32_t scaled = v * g_scale;
    return scaled >= 0 ? scaled / UI_SCALE_ONE : -((UI_SCALE_ONE - 1 - scaled) / UI_SCALE_ONE);
}

static int32_t to_units(int32_t v) { return v * UI_SCALE_ONE / g_scale; }

static float font_pixels(float px) { return px * (float)g_scale / (float)UI_SCALE_ONE; }

static int32_t at_least_one(int32_t v) { return v > 0 ? v : 1; }

static ui_canvas_t on_device(const ui_canvas_t *c)
{
    ui_canvas_t d = *c;
    d.cx0 = to_pixels(c->cx0);
    d.cy0 = to_pixels(c->cy0);
    d.cx1 = to_pixels(c->cx1);
    d.cy1 = to_pixels(c->cy1);
    return d;
}

static uint8_t *read_file(const char *path, uint32_t max, uint32_t *out_size)
{
    file_stat_t st;
    if (file_stat(path, &st) < 0 || !st.exists || st.is_dir ||
        st.size == 0 || st.size > max)
        return NULL;
    int32_t fd = file_open(path, 0);
    if (fd < 0) return NULL;
    uint8_t *buf = malloc(st.size);
    uint32_t got = 0;
    while (buf && got < st.size) {
        int64_t n = file_read(fd, buf + got, st.size - got);
        if (n <= 0) break;
        got += (uint32_t)n;
    }
    file_close(fd);
    if (buf && got != st.size) { free(buf); buf = NULL; }
    if (buf) *out_size = got;
    return buf;
}

static text_face_t *g_face;

static inline uint32_t blend(uint32_t s, uint32_t d)
{
    uint32_t a = s >> 24;
    if (a == 0xFF) return s;
    if (a == 0) return d;
    uint32_t r = (((s >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * (255 - a)) / 255;
    uint32_t g = (((s >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * (255 - a)) / 255;
    uint32_t b = ((s & 0xFF) * a + (d & 0xFF) * (255 - a)) / 255;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static inline void put(ui_canvas_t *c, int x, int y, uint32_t col)
{
    if (x < c->cx0 || y < c->cy0 || x >= c->cx1 || y >= c->cy1) return;
    uint32_t *p = &c->px[y * c->stride + x];
    *p = blend(col, *p);
}

static void fill(ui_canvas_t *c, int x, int y, int w, int h, uint32_t col)
{
    if (x < c->cx0) { w -= c->cx0 - x; x = c->cx0; }
    if (y < c->cy0) { h -= c->cy0 - y; y = c->cy0; }
    if (x + w > c->cx1) w = c->cx1 - x;
    if (y + h > c->cy1) h = c->cy1 - y;
    for (int j = 0; j < h; ++j) {
        uint32_t *row = &c->px[(y + j) * c->stride + x];
        for (int i = 0; i < w; ++i) row[i] = blend(col, row[i]);
    }
}

static float corner_coverage(int col, int row, int w, int h, float r)
{
    const float px = (float)col + 0.5f, py = (float)row + 0.5f;
    const float cx = px < r ? r : px > (float)w - r ? (float)w - r : px;
    const float cy = py < r ? r : py > (float)h - r ? (float)h - r : py;
    const float dx = px - cx, dy = py - cy;
    if (dx == 0.0f || dy == 0.0f) return 1.0f;
    const float inside = r + 0.5f - sqrtf(dx * dx + dy * dy);
    return inside <= 0.0f ? 0.0f : inside >= 1.0f ? 1.0f : inside;
}

static uint32_t faded(uint32_t col, float coverage)
{
    const uint32_t a = (uint32_t)((float)(col >> 24) * coverage + 0.5f);
    return (a << 24) | (col & 0x00FFFFFFu);
}

static int corner_radius(int w, int h, int r)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    return r > 0 ? r : 0;
}

static void round_rect(ui_canvas_t *c, int x, int y, int w, int h, int r, uint32_t col)
{
    if (w <= 0 || h <= 0) return;
    r = corner_radius(w, h, r);
    fill(c, x, y + r, w, h - 2 * r, col);
    for (int j = 0; j < r; ++j) {
        const int bottom = h - 1 - j;
        fill(c, x + r, y + j, w - 2 * r, 1, col);
        fill(c, x + r, y + bottom, w - 2 * r, 1, col);
        for (int i = 0; i < r; ++i) {
            const uint32_t part = faded(col, corner_coverage(i, j, w, h, (float)r));
            put(c, x + i, y + j, part);
            put(c, x + w - 1 - i, y + j, part);
            put(c, x + i, y + bottom, part);
            put(c, x + w - 1 - i, y + bottom, part);
        }
    }
}

static void round_stroke(ui_canvas_t *c, int x, int y, int w, int h, int r, int th, uint32_t col)
{
    if (w <= 2 * th || h <= 2 * th) { round_rect(c, x, y, w, h, r, col); return; }
    r = corner_radius(w, h, r);
    const int edge = r > th ? r : th;
    fill(c, x + edge, y, w - 2 * edge, th, col);
    fill(c, x + edge, y + h - th, w - 2 * edge, th, col);
    fill(c, x, y + edge, th, h - 2 * edge, col);
    fill(c, x + w - th, y + edge, th, h - 2 * edge, col);
    const float hole = r > th ? (float)(r - th) : 0.0f;
    for (int j = 0; j < edge; ++j) {
        for (int i = 0; i < edge; ++i) {
            float cover = corner_coverage(i, j, w, h, (float)r);
            if (i >= th && j >= th)
                cover -= corner_coverage(i - th, j - th, w - 2 * th, h - 2 * th, hole);
            if (cover <= 0.0f) continue;
            const uint32_t part = faded(col, cover);
            put(c, x + i, y + j, part);
            put(c, x + w - 1 - i, y + j, part);
            put(c, x + i, y + h - 1 - j, part);
            put(c, x + w - 1 - i, y + h - 1 - j, part);
        }
    }
}

static void frame(ui_canvas_t *c, int x, int y, int w, int h, uint32_t col)
{
    fill(c, x, y, w, 1, col);
    fill(c, x, y + h - 1, w, 1, col);
    fill(c, x, y, 1, h, col);
    fill(c, x + w - 1, y, 1, h, col);
}

static void line(ui_canvas_t *c, int x0, int y0, int x1, int y1, int th, uint32_t col)
{
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) steps = 1;
    for (int i = 0; i <= steps; ++i) {
        int x = x0 + dx * i / steps, y = y0 + dy * i / steps;
        for (int oy = -th / 2; oy <= th / 2; ++oy)
            for (int ox = -th / 2; ox <= th / 2; ++ox)
                put(c, x + ox, y + oy, col);
    }
}

static uint32_t whole_pixels(float px) { return px > 0.0f ? (uint32_t)(px + 0.5f) : 0u; }

static void glyph(ui_canvas_t *c, int x, int y, const text_glyph_t *g, uint32_t col)
{
    const uint32_t rgb = col & 0x00FFFFFFu, ca = col >> 24;
    for (int j = 0; j < g->height; ++j) {
        for (int i = 0; i < g->width; ++i) {
            const uint32_t a = g->coverage[j * g->width + i] * ca / 255u;
            if (a) put(c, x + i, y + j, (a << 24) | rgb);
        }
    }
}

static void text(ui_canvas_t *c, int x, int top, const char *s, float px,
                 uint32_t col, int clip_w, uint32_t weight)
{
    if (!g_face || !s) return;
    const uint32_t pixels = whole_pixels(px);
    const int baseline = top + text_face_baseline(g_face, pixels);
    int pen = x;
    while (*s && pen < c->cx1) {
        const text_glyph_t *g = text_face_glyph(g_face, text_next_codepoint(&s), pixels, weight);
        if (!g) continue;
        if (clip_w > 0 && pen + g->advance > x + clip_w) break;
        if (g->coverage) glyph(c, pen + g->left, baseline + g->top, g, col);
        pen += g->advance;
    }
}

#define ICON_DIR "/Userland/com.ImplusOS.windowmanager/Resource/Icons/md/"

static const char *const k_icon_file[UI_ICON_COUNT] = {
    [UI_ICON_FOLDER]   = "folder",       [UI_ICON_FILE]     = "description",
    [UI_ICON_DRIVE]    = "storage",      [UI_ICON_BACK]     = "arrow_back",
    [UI_ICON_FORWARD]  = "arrow_forward",[UI_ICON_UP]       = "arrow_upward",
    [UI_ICON_HOME]     = "home",         [UI_ICON_REFRESH]  = "refresh",
    [UI_ICON_NEW]      = "note_add",     [UI_ICON_OPEN]     = "file_open",
    [UI_ICON_SAVE]     = "save",         [UI_ICON_SEARCH]   = "search",
    [UI_ICON_TRASH]    = "delete",       [UI_ICON_EDIT]     = "edit",
    [UI_ICON_CHECK]    = "check",        [UI_ICON_CLOSE]    = "close",
    [UI_ICON_APPS]     = "apps",         [UI_ICON_MEMORY]   = "memory",
    [UI_ICON_SETTINGS] = "settings",     [UI_ICON_RESTART]  = "restart_alt",
    [UI_ICON_MENU]     = "menu",
    [UI_ICON_COPY]     = "content_copy", [UI_ICON_CUT]      = "content_cut",
    [UI_ICON_PASTE]    = "content_paste",[UI_ICON_FOLDER_OPEN] = "folder_open",
    [UI_ICON_NEW_FOLDER] = "create_new_folder",
    [UI_ICON_RENAME]   = "drive_file_rename_outline",
    [UI_ICON_DOWNLOAD] = "download",     [UI_ICON_IMAGE]    = "image",
    [UI_ICON_PROGRAM]  = "desktop_windows", [UI_ICON_SORT]  = "sort",
    [UI_ICON_MORE]     = "more_horiz",   [UI_ICON_CHEVRON_RIGHT] = "chevron_right",
    [UI_ICON_CHEVRON_DOWN] = "expand_more", [UI_ICON_COMPUTER] = "computer",
    [UI_ICON_OPEN_EXTERNAL] = "open_in_new", [UI_ICON_ARCHIVE] = "folder_zip",
    [UI_ICON_LINK]     = "link",         [UI_ICON_TERMINAL] = "terminal",
    [UI_ICON_INFO]     = "info",         [UI_ICON_WARNING]  = "warning",
    [UI_ICON_ERROR]    = "error",        [UI_ICON_POWER]    = "power_settings_new",
    [UI_ICON_SOUND]    = "volume_up",    [UI_ICON_KEYBOARD] = "keyboard",
    [UI_ICON_CLOCK]    = "schedule",     [UI_ICON_PERSON]   = "person",
    [UI_ICON_GLOBE]    = "public",       [UI_ICON_ACCESS]   = "accessibility_new",
    [UI_ICON_LOOK]     = "palette",
};

static struct { uint8_t *alpha; int w, h; bool tried; } g_icons[UI_ICON_COUNT];

static void icon(ui_canvas_t *c, int x, int y, int sz, ui_icon_t k, uint32_t col)
{
    if ((int)k <= 0 || k >= UI_ICON_COUNT || !k_icon_file[k] || sz <= 0) return;
    if (!g_icons[k].tried) {
        g_icons[k].tried = true;
        char path[160];
        snprintf(path, sizeof(path), "%s%s.png", ICON_DIR, k_icon_file[k]);
        uint32_t size = 0;
        uint8_t *enc = read_file(path, 4u * 1024u * 1024u, &size);
        int w = 0, h = 0, n = 0;
        uint8_t *rgba = enc ? stbi_load_from_memory(enc, (int)size, &w, &h, &n, 4) : NULL;
        free(enc);
        if (rgba) {
            g_icons[k].alpha = malloc((size_t)(w * h));
            if (g_icons[k].alpha) {
                for (int i = 0; i < w * h; ++i) g_icons[k].alpha[i] = rgba[i * 4 + 3];
                g_icons[k].w = w;
                g_icons[k].h = h;
            }
            stbi_image_free(rgba);
        }
    }
    const uint8_t *a = g_icons[k].alpha;
    int iw = g_icons[k].w, ih = g_icons[k].h;
    if (!a) return;
    uint32_t rgb = col & 0x00FFFFFFu, ca = col >> 24;
    int dn = sz > 1 ? sz - 1 : 1;
    for (int j = 0; j < sz; ++j) {
        uint32_t fy = (uint32_t)((int64_t)j * (ih - 1) * 65536 / dn);
        int y0 = (int)(fy >> 16), y1 = y0 + 1 < ih ? y0 + 1 : y0;
        uint32_t wy = (fy >> 8) & 0xFF;
        for (int i = 0; i < sz; ++i) {
            uint32_t fx = (uint32_t)((int64_t)i * (iw - 1) * 65536 / dn);
            int x0 = (int)(fx >> 16), x1 = x0 + 1 < iw ? x0 + 1 : x0;
            uint32_t wx = (fx >> 8) & 0xFF;
            uint32_t top = a[y0 * iw + x0] * (256 - wx) + a[y0 * iw + x1] * wx;
            uint32_t bot = a[y1 * iw + x0] * (256 - wx) + a[y1 * iw + x1] * wx;
            uint32_t v = ((top * (256 - wy) + bot * wy) >> 16) * ca / 255u;
            if (v) put(c, x + i, y + j, (v << 24) | rgb);
        }
    }
}

typedef struct { int x, y, w, h; } device_rect_t;

static device_rect_t device_rect(const ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h)
{
    device_rect_t r;
    r.x = to_pixels(c->ox + x);
    r.y = to_pixels(c->oy + y);
    r.w = at_least_one(to_pixels(c->ox + x + w) - r.x);
    r.h = at_least_one(to_pixels(c->oy + y + h) - r.y);
    return r;
}

void ui_draw_fill(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col)
{
    if (!c || w <= 0 || h <= 0) return;
    ui_canvas_t d = on_device(c);
    const device_rect_t r = device_rect(c, x, y, w, h);
    fill(&d, r.x, r.y, r.w, r.h, col);
}

void ui_draw_round(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t radius, uint32_t col)
{
    if (!c || w <= 0 || h <= 0) return;
    ui_canvas_t d = on_device(c);
    const device_rect_t r = device_rect(c, x, y, w, h);
    round_rect(&d, r.x, r.y, r.w, r.h, to_pixels(radius), col);
}

void ui_draw_stroke(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                    int32_t radius, int32_t thickness, uint32_t col)
{
    if (!c || w <= 0 || h <= 0) return;
    ui_canvas_t d = on_device(c);
    const device_rect_t r = device_rect(c, x, y, w, h);
    round_stroke(&d, r.x, r.y, r.w, r.h, to_pixels(radius),
                 at_least_one(to_pixels(thickness)), col);
}

void ui_draw_frame(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col)
{
    if (!c || w <= 0 || h <= 0) return;
    ui_canvas_t d = on_device(c);
    const device_rect_t r = device_rect(c, x, y, w, h);
    frame(&d, r.x, r.y, r.w, r.h, col);
}

void ui_draw_line(ui_canvas_t *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                  int32_t th, uint32_t col)
{
    if (!c) return;
    ui_canvas_t d = on_device(c);
    line(&d, to_pixels(c->ox + x0), to_pixels(c->oy + y0), to_pixels(c->ox + x1),
         to_pixels(c->oy + y1), at_least_one(to_pixels(th)), col);
}

void ui_draw_text_weight(ui_canvas_t *c, int32_t x, int32_t y, const char *s, float px,
                         uint32_t col, int32_t clip_w, uint32_t weight)
{
    if (!c) return;
    ui_canvas_t d = on_device(c);
    text(&d, to_pixels(c->ox + x), to_pixels(c->oy + y), s, font_pixels(px), col,
         to_pixels(clip_w), weight);
}

void ui_draw_text(ui_canvas_t *c, int32_t x, int32_t y, const char *s, float px,
                  uint32_t col, int32_t clip_w)
{
    ui_draw_text_weight(c, x, y, s, px, col, clip_w, TEXT_WEIGHT_REGULAR);
}

int32_t ui_text_top(int32_t y, int32_t h, float px)
{
    return y + (h - (int32_t)(px + 0.5f)) / 2;
}

void ui_draw_label(ui_canvas_t *c, int32_t x, int32_t y, int32_t h, const char *s,
                   float px, uint32_t col, int32_t clip_w, uint32_t weight)
{
    ui_draw_text_weight(c, x, ui_text_top(y, h, px), s, px, col, clip_w, weight);
}

#define BUTTON_PAD  16
#define BUTTON_ICON 18
#define BUTTON_GAP  8

int32_t ui_button_width(const char *label, ui_icon_t k)
{
    return ui_text_width_weight(label, THEME_FONT_BODY, TEXT_WEIGHT_MEDIUM) + BUTTON_PAD * 2 +
           (k != UI_ICON_NONE ? BUTTON_ICON + BUTTON_GAP : 0);
}

void ui_draw_button(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                    const char *label, ui_icon_t k, ui_button_style_t style,
                    bool enabled, bool pointed)
{
    const theme_t *t = &g_ui->theme;
    uint32_t back = 0u, ink = t->text;
    switch (style) {
    case UI_BUTTON_SOFT:   back = t->accent_soft; break;
    case UI_BUTTON_FILLED: back = t->accent; ink = t->on_accent; break;
    case UI_BUTTON_DANGER: back = t->danger; ink = t->on_danger; break;
    default:               break;
    }
    if (!enabled) {
        if (back != 0u) back = color_alpha(t->text, THEME_HOVER_PCT);
        ink = color_alpha(t->text, THEME_DISABLED_PCT);
    }
    if (back != 0u) ui_draw_round(c, x, y, w, h, THEME_RADIUS, back);
    if (enabled && pointed)
        ui_draw_round(c, x, y, w, h, THEME_RADIUS, color_alpha(ink, THEME_HOVER_PCT));
    if (style == UI_BUTTON_LINED) ui_draw_stroke(c, x, y, w, h, THEME_RADIUS, 1, t->border);
    const int32_t content = ui_button_width(label, k) - BUTTON_PAD * 2;
    int32_t at = x + (w - content) / 2;
    if (k != UI_ICON_NONE) {
        ui_draw_icon(c, at, y + (h - BUTTON_ICON) / 2, BUTTON_ICON, k, ink);
        at += BUTTON_ICON + BUTTON_GAP;
    }
    ui_draw_label(c, at, y, h, label, THEME_FONT_BODY, ink, x + w - at, TEXT_WEIGHT_MEDIUM);
}

void ui_draw_field(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t radius, bool focused)
{
    const theme_t *t = &g_ui->theme;
    ui_draw_round(c, x, y, w, h, radius, focused ? t->surface : t->surface_alt);
    ui_draw_stroke(c, x, y, w, h, radius, focused ? 2 : 1, focused ? t->accent : t->border);
}

void ui_draw_popup(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h)
{
    const theme_t *t = &g_ui->theme;
    for (int32_t spread = 6; spread > 0; spread -= 2) {
        ui_draw_round(c, x - spread, y - spread + 4, w + spread * 2, h + spread * 2,
                      THEME_RADIUS + spread, color_alpha(THEME_SHADOW | 0xFF000000u, 4u));
    }
    ui_draw_round(c, x, y, w, h, THEME_RADIUS, t->surface);
    ui_draw_stroke(c, x, y, w, h, THEME_RADIUS, 1, t->border);
}

void ui_draw_icon(ui_canvas_t *c, int32_t x, int32_t y, int32_t size, ui_icon_t k,
                  uint32_t col)
{
    if (!c) return;
    ui_canvas_t d = on_device(c);
    icon(&d, to_pixels(c->ox + x), to_pixels(c->oy + y), to_pixels(size), k, col);
}

int32_t ui_text_width_weight(const char *s, float px, uint32_t weight)
{
    const int32_t pixels = text_face_width(g_face, s, -1, whole_pixels(font_pixels(px)), weight);
    return (pixels * UI_SCALE_ONE + g_scale - 1) / g_scale;
}

int32_t ui_text_width(const char *s, float px)
{
    return ui_text_width_weight(s, px, TEXT_WEIGHT_REGULAR);
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t weight)
{
    uint32_t out = 0u;
    for (uint32_t shift = 0u; shift < 32u; shift += 8u) {
        const uint32_t x = (a >> shift) & 0xFFu;
        const uint32_t y = (b >> shift) & 0xFFu;
        out |= ((x * (256u - weight) + y * weight) >> 8) << shift;
    }
    return out;
}

static uint32_t sample(const uint32_t *argb, int32_t stride, int32_t w, int32_t h,
                       int64_t fx, int64_t fy)
{
    const int32_t x0 = (int32_t)(fx >> 8), y0 = (int32_t)(fy >> 8);
    const int32_t x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    const uint32_t wx = (uint32_t)(fx & 0xFF), wy = (uint32_t)(fy & 0xFF);
    const uint32_t *top = argb + (int64_t)y0 * stride, *bottom = argb + (int64_t)y1 * stride;
    return mix(mix(top[x0], top[x1], wx), mix(bottom[x0], bottom[x1], wx), wy);
}

void ui_draw_image(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   const uint32_t *argb, int32_t stride)
{
    if (!c || !argb || w <= 0 || h <= 0) return;
    const ui_canvas_t d = on_device(c);
    const device_rect_t r = device_rect(c, x, y, w, h);
    const int i0 = r.x < d.cx0 ? d.cx0 - r.x : 0, j0 = r.y < d.cy0 ? d.cy0 - r.y : 0;
    const int i1 = r.x + r.w > d.cx1 ? d.cx1 - r.x : r.w;
    const int j1 = r.y + r.h > d.cy1 ? d.cy1 - r.y : r.h;
    const bool same = r.w == w && r.h == h;
    for (int j = j0; j < j1; ++j) {
        uint32_t *dst = &d.px[(r.y + j) * d.stride + r.x];
        const int64_t fy = r.h > 1 ? (int64_t)j * (h - 1) * 256 / (r.h - 1) : 0;
        for (int i = i0; i < i1; ++i) {
            const int64_t fx = r.w > 1 ? (int64_t)i * (w - 1) * 256 / (r.w - 1) : 0;
            const uint32_t s = same ? argb[(int64_t)j * stride + i]
                                    : sample(argb, stride, w, h, fx, fy);
            if ((s >> 24) == 0xFFu) dst[i] = s;
            else if (s >> 24) dst[i] = blend(s, dst[i]);
        }
    }
}

static ui_widget_t *add(ui_widget_t *parent)
{
    ui_widget_t *w = calloc(1, sizeof(*w));
    if (!w) {
        process_exit(1);
    }
    if (parent && parent->child_count < UI_MAX_CHILDREN) {
        parent->children[parent->child_count++] = w;
    }
    return w;
}

ui_widget_t *ui_canvas(ui_widget_t *p, ui_paint_cb_t on_paint,
                       ui_pointer_cb_t on_pointer, void *user)
{
    ui_widget_t *w = add(p);
    w->on_paint = on_paint; w->on_pointer = on_pointer; w->user = user;
    return w;
}

static void layout(ui_widget_t *root, int w, int h)
{
    root->x = root->y = 0;
    root->w = w; root->h = h;
    const int n = (int)root->child_count;
    for (int i = 0; i < n; ++i) {
        ui_widget_t *c = root->children[i];
        c->x = 0; c->w = w;
        c->y = h * i / n;
        c->h = h * (i + 1) / n - c->y;
    }
}

static void paint(ui_canvas_t *c, ui_widget_t *root)
{
    for (uint32_t i = 0; i < root->child_count; ++i) {
        ui_widget_t *w = root->children[i];
        if (!w->on_paint || w->w <= 0 || w->h <= 0) continue;
        ui_canvas_t sub = *c;
        sub.ox = w->x; sub.oy = w->y; sub.w = w->w; sub.h = w->h;
        if (w->x > sub.cx0) sub.cx0 = w->x;
        if (w->y > sub.cy0) sub.cy0 = w->y;
        if (w->x + w->w < sub.cx1) sub.cx1 = w->x + w->w;
        if (w->y + w->h < sub.cy1) sub.cy1 = w->y + w->h;
        if (sub.cx0 < sub.cx1 && sub.cy0 < sub.cy1) w->on_paint(w, &sub);
    }
}

static ui_widget_t *hit(ui_widget_t *root, int x, int y)
{
    for (uint32_t i = root->child_count; i-- > 0u;) {
        ui_widget_t *w = root->children[i];
        if (x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h) return w;
    }
    return NULL;
}

static void read_look(void)
{
    desktop_settings_t settings;
    (void)settings_load(&settings);
    g_scale = (int32_t)settings.scale;
    g_reduce_motion = settings.reduce_motion;
    language_set(settings.language);
}

uint32_t ui_scale(void) { return (uint32_t)g_scale; }

uint64_t ui_now_ms(void) { return get_uptime_ms(); }

bool ui_reduce_motion(void) { return g_reduce_motion; }

static float clamp_unit(float t)
{
    if (t < 0.0f) return 0.0f;
    if (t > 1.0f) return 1.0f;
    return t;
}

float ui_ease_out_cubic(float t)
{
    const float inv = 1.0f - clamp_unit(t);
    return 1.0f - inv * inv * inv;
}

float ui_ease_in_out_cubic(float t)
{
    const float x = clamp_unit(t);
    if (x < 0.5f) return 4.0f * x * x * x;
    const float inv = -2.0f * x + 2.0f;
    return 1.0f - inv * inv * inv / 2.0f;
}

float ui_anim_progress(uint64_t start_ms, uint32_t duration_ms)
{
    if (g_reduce_motion || duration_ms == 0u) return 1.0f;
    const uint64_t now = get_uptime_ms();
    if (now <= start_ms) return 0.0f;
    const uint64_t elapsed = now - start_ms;
    if (elapsed >= duration_ms) return 1.0f;
    return (float)elapsed / (float)duration_ms;
}

uint32_t ui_fade_color(uint32_t argb, float alpha)
{
    const float a = clamp_unit(alpha);
    const uint32_t out = (uint32_t)((float)(argb >> 24) * a + 0.5f);
    return (argb & 0x00FFFFFFu) | (out << 24);
}

#define UI_SCROLL_TAU_MS        50.0f
#define UI_SCROLL_FIRST_STEP_MS 16u

static float clamp_scroll_value(float value, float max)
{
    if (max < 0.0f) max = 0.0f;
    if (value > max) value = max;
    if (value < 0.0f) value = 0.0f;
    return value;
}

bool ui_scroll_to(ui_scroll_t *scroll, float target, float max)
{
    if (!scroll) return false;
    target = clamp_scroll_value(target, max);
    if (target == scroll->target) return false;
    scroll->target = target;
    return true;
}

void ui_scroll_clamp(ui_scroll_t *scroll, float max)
{
    if (!scroll) return;
    scroll->target = clamp_scroll_value(scroll->target, max);
    scroll->pos = clamp_scroll_value(scroll->pos, max);
}

void ui_scroll_snap(ui_scroll_t *scroll, float value, float max)
{
    if (!scroll) return;
    scroll->pos = clamp_scroll_value(value, max);
    scroll->target = scroll->pos;
    scroll->last_ms = 0u;
}

bool ui_scroll_step(ui_scroll_t *scroll, uint64_t now_ms)
{
    if (!scroll) return false;
    float diff = scroll->target - scroll->pos;
    if (g_reduce_motion) {
        if (diff == 0.0f) { scroll->last_ms = 0u; return false; }
        scroll->pos = scroll->target;
        scroll->last_ms = 0u;
        return true;
    }
    if (diff > -0.5f && diff < 0.5f) {
        if (diff == 0.0f) { scroll->last_ms = 0u; return false; }
        scroll->pos = scroll->target;
        scroll->last_ms = 0u;
        return true;
    }
    uint64_t dt = scroll->last_ms != 0u && now_ms > scroll->last_ms ?
        now_ms - scroll->last_ms : 0u;
    if (scroll->last_ms == 0u) dt = UI_SCROLL_FIRST_STEP_MS;
    if (dt == 0u) return true;
    if (dt > 100u) dt = 100u;
    scroll->last_ms = now_ms;
    const float k = (float)dt / ((float)dt + UI_SCROLL_TAU_MS);
    scroll->pos += diff * k;
    return true;
}

void ui_set_text_cursor(int32_t x, int32_t y, int32_t height)
{
    if (g_ui)
        window_set_text_cursor(g_ui->window, to_pixels(x), to_pixels(y),
                               (uint32_t)to_pixels(height));
}

static void window_pixels(uint32_t *width, uint32_t *height)
{
    display_topology_t screen;
    *width = (uint32_t)to_pixels((int32_t)*width);
    *height = (uint32_t)to_pixels((int32_t)*height);
    if (g_scale == UI_SCALE_ONE || display_get_topology(&screen) < 0) return;
    const uint32_t most_w = screen.width * 19u / 20u;
    const uint32_t most_h = screen.height * 17u / 20u;
    if (most_w != 0u && *width > most_w) *width = most_w;
    if (most_h != 0u && *height > most_h) *height = most_h;
}

static void change_scale(void)
{
    const int32_t before = g_scale;
    uint32_t x, y, w, h;
    read_look();
    if (g_scale == before) return;
    for (uint32_t i = 0; i <= UI_MAX_DIALOGS; ++i) {
        ui_dialog_t *d = i < UI_MAX_DIALOGS ? g_dialogs[i] : NULL;
        if (i < UI_MAX_DIALOGS && (!d || d->closed)) continue;
        const uint32_t window = d ? d->window : g_ui->window;
        if (window_get_content_rect(window, &x, &y, &w, &h) < 0) continue;
        w = w * UI_SCALE_ONE / (uint32_t)before;
        h = h * UI_SCALE_ONE / (uint32_t)before;
        window_pixels(&w, &h);
        window_set_rect(window, x, y, w, h);
        if (d) d->need_layout = true;
    }
    g_layout = true;
}

ui_app_t *ui_create(uint32_t width, uint32_t height, const char *title)
{
    if (g_ui) return g_ui;
    g_face = text_face_open();
    read_look();
    window_pixels(&width, &height);
    ui_app_t *app = calloc(1, sizeof(*app));
    if (!app) return NULL;
    app->window = window_create(width, height, title ? title : "App");
    if (!app->window) { free(app); return NULL; }
    app->fb = window_get_backing_store(app->window, &app->fb_w, &app->fb_h);
    window_subscribe_keyboard(app->window);
    window_subscribe_mouse(app->window);
    app->root = add(NULL);
    theme_load_desktop(&app->theme);
    g_ui = app;
    return app;
}

void ui_quit(void) { g_running = false; }
void ui_redraw(void) { g_dirty = true; }

static void route_mouse(ui_widget_t *root, ui_pointer_state_t *ps,
                        const input_mouse_event_t *me)
{
    int mx = to_units(me->x), my = to_units(me->y);
    uint8_t buttons = me->buttons & (INPUT_MOUSE_BTN_LEFT | INPUT_MOUSE_BTN_RIGHT |
                                     INPUT_MOUSE_BTN_MIDDLE);
    uint8_t down = (uint8_t)(buttons & ~ps->buttons_prev);
    uint8_t up = (uint8_t)(ps->buttons_prev & ~buttons);
    ui_widget_t *under = hit(root, mx, my);
    if (!ps->capture && down && under) ps->capture = under;
    ui_widget_t *target = ps->capture ? ps->capture : under;
    ui_widget_t *last = ps->last;
    if (last && last != target && last->on_pointer) {
        ui_pointer_t left = { mx - last->x, my - last->y, buttons, 0, 0, 0, false };
        last->on_pointer(last, &left);
    }
    ps->last = target;
    if (target && target->on_pointer) {
        ui_pointer_t p = { mx - target->x, my - target->y, buttons, down, up,
                           me->wheel, target == under };
        target->on_pointer(target, &p);
    }
    if (!buttons) ps->capture = NULL;
    ps->buttons_prev = buttons;
}

static void paint_window(uint32_t window, uint32_t *fb, uint32_t fb_w, uint32_t fb_h,
                         ui_widget_t *root)
{
    ui_canvas_t whole = { (int32_t)fb_w, (int32_t)fb_h, fb, (int32_t)fb_w, 0, 0, 0, 0,
                          (int32_t)fb_w, (int32_t)fb_h };
    fill(&whole, 0, 0, whole.w, whole.h, g_ui->theme.bg);
    ui_canvas_t c = whole;
    c.w = c.cx1 = to_units(whole.w);
    c.h = c.cy1 = to_units(whole.h);
    paint(&c, root);
    window_damage(window, 0, 0, fb_w, fb_h);
}

ui_dialog_t *ui_dialog_open(uint32_t width, uint32_t height, const char *title)
{
    ui_app_t *app = g_ui;
    if (!app || width == 0u || height == 0u) return NULL;
    uint32_t slot = UI_MAX_DIALOGS;
    for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i) {
        if (!g_dialogs[i]) { slot = i; break; }
    }
    if (slot == UI_MAX_DIALOGS) return NULL;
    ui_dialog_t *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    window_pixels(&width, &height);

    d->window = window_create_ex(100, 100, width, height, app->theme.bg,
                                 title ? title : "");
    if (!d->window) { free(d); return NULL; }
    (void)window_set_parent(d->window, app->window,
                            WINDOW_PARENT_MODAL | WINDOW_PARENT_FIXED_SIZE);

    (void)window_set_close_policy(d->window, true);
    (void)window_subscribe_keyboard(d->window);
    (void)window_subscribe_mouse(d->window);
    d->fb = window_get_backing_store(d->window, &d->fb_w, &d->fb_h);
    if (!d->fb) {
        window_destroy(d->window);
        free(d);
        return NULL;
    }
    d->root = add(NULL);
    d->need_layout = true;
    g_dialogs[slot] = d;
    g_dirty = true;
    return d;
}

void ui_dialog_close(ui_dialog_t *d)
{
    if (!d || d->closed) return;
    d->closed = true;
    window_destroy(d->window);
    d->fb = NULL;
    g_dirty = true;
}

static ui_dialog_t *dialog_of_window(uint32_t window)
{
    if (window == 0u) return NULL;
    for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i)
        if (g_dialogs[i] && g_dialogs[i]->window == window) return g_dialogs[i];
    return NULL;
}

static void dialog_cancel(ui_dialog_t *d)
{
    if (d->closed) return;
    if (d->on_cancel) d->on_cancel(d);
    else ui_dialog_close(d);
}

static void dialog_key(ui_dialog_t *d, const input_keyboard_event_t *ke)
{
    if (d->closed) return;
    if (d->on_key && d->on_key(d, ke)) return;
    if (ke->keycode == KEY_ESC) dialog_cancel(d);
}

static void free_tree(ui_widget_t *w)
{
    if (!w) return;
    for (uint32_t i = 0; i < w->child_count; ++i) free_tree(w->children[i]);
    free(w);
}

static void reap_dialogs(void)
{
    for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i) {
        ui_dialog_t *d = g_dialogs[i];
        if (!d || !d->closed) continue;
        free_tree(d->root);
        free(d);
        g_dialogs[i] = NULL;
    }
}

_Noreturn void ui_run(void)
{
    ui_app_t *app = g_ui;
    if (!app || !app->fb) process_exit(1);

    while (g_running) {
        reap_dialogs();
        if (app->on_tick) app->on_tick();

        uint32_t rx, ry, rw, rh;
        if (window_get_rect(app->window, &rx, &ry, &rw, &rh) < 0) break;
        if ((rw && rw != app->fb_w) || (rh && rh != app->fb_h)) {
            uint32_t bw = 0, bh = 0;
            uint32_t *fb = window_get_backing_store(app->window, &bw, &bh);
            if (fb) { app->fb = fb; app->fb_w = bw; app->fb_h = bh; }
            g_layout = true;
        }

        for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i) {
            ui_dialog_t *d = g_dialogs[i];
            uint32_t nw = 0, nh = 0;
            if (!d || d->closed || window_poll_resize(d->window, &nw, &nh) <= 0) continue;
            uint32_t bw = 0, bh = 0;
            uint32_t *fb = window_get_backing_store(d->window, &bw, &bh);
            if (fb) { d->fb = fb; d->fb_w = bw; d->fb_h = bh; }
            d->need_layout = true;
        }

        uint32_t closing = 0;
        while (window_poll_close(&closing) > 0) {
            ui_dialog_t *d = dialog_of_window(closing);
            if (d) dialog_cancel(d);
            g_dirty = true;
        }

        input_mouse_event_t me;
        uint32_t from = 0;
        while (window_input_mouse_poll_from(&me, &from) > 0) {
            ui_dialog_t *d = dialog_of_window(from);
            if (d) {
                if (!d->closed) route_mouse(d->root, &d->pointer, &me);
            } else if (from == 0u || from == app->window) {
                route_mouse(app->root, &g_app_pointer, &me);
            }
            g_dirty = true;
        }

        input_keyboard_event_t ke;
        while (window_input_keyboard_poll_from(&ke, &from) > 0) {
            app->modifiers = ke.modifiers;
            if (!ke.pressed) continue;
            g_dirty = true;
            ui_dialog_t *d = dialog_of_window(from);
            if (d) { dialog_key(d, &ke); continue; }
            if (from != 0u && from != app->window) continue;
            if (app->on_key) (void)app->on_key(&ke);
        }

        char typed[WM_TEXT_INPUT_MAX + 1u];
        while (window_input_text_poll(typed, sizeof(typed), &from) > 0) {
            g_dirty = true;
            if (from == app->window && app->on_text) app->on_text(typed);
        }
        if (window_settings_changed()) {
            g_dirty = true;
            theme_load_desktop(&app->theme);
            change_scale();
            if (app->on_settings) app->on_settings();
        }

        if (g_layout) {
            layout(app->root, to_units((int32_t)app->fb_w), to_units((int32_t)app->fb_h));
            g_layout = false;
            g_dirty = true;
        }
        for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i) {
            ui_dialog_t *d = g_dialogs[i];
            if (!d || d->closed || !d->need_layout) continue;
            layout(d->root, to_units((int32_t)d->fb_w), to_units((int32_t)d->fb_h));
            d->need_layout = false;
            g_dirty = true;
        }
        if (g_dirty) {
            g_dirty = false;
            paint_window(app->window, app->fb, app->fb_w, app->fb_h, app->root);
            for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i) {
                ui_dialog_t *d = g_dialogs[i];
                if (d && !d->closed && d->fb)
                    paint_window(d->window, d->fb, d->fb_w, d->fb_h, d->root);
            }
        }
        sleep_ms(16);
    }

    for (uint32_t i = 0; i < UI_MAX_DIALOGS; ++i)
        if (g_dialogs[i] && !g_dialogs[i]->closed) window_destroy(g_dialogs[i]->window);
    window_destroy(app->window);
    process_exit(0);
    for (;;) {}
}
