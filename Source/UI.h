#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "Input.h"
#include "TextFace.h"
#include "Theme.h"

typedef enum {
    UI_ICON_NONE = 0,
    UI_ICON_FOLDER, UI_ICON_FILE, UI_ICON_DRIVE,
    UI_ICON_BACK, UI_ICON_FORWARD, UI_ICON_UP, UI_ICON_HOME,
    UI_ICON_REFRESH, UI_ICON_NEW, UI_ICON_OPEN, UI_ICON_SAVE,
    UI_ICON_SEARCH, UI_ICON_TRASH, UI_ICON_EDIT, UI_ICON_CHECK,
    UI_ICON_CLOSE, UI_ICON_APPS, UI_ICON_MEMORY, UI_ICON_SETTINGS,
    UI_ICON_RESTART, UI_ICON_MENU,
    UI_ICON_COPY, UI_ICON_CUT, UI_ICON_PASTE, UI_ICON_FOLDER_OPEN,
    UI_ICON_NEW_FOLDER, UI_ICON_RENAME, UI_ICON_DOWNLOAD, UI_ICON_IMAGE,
    UI_ICON_PROGRAM, UI_ICON_SORT, UI_ICON_MORE, UI_ICON_CHEVRON_RIGHT,
    UI_ICON_CHEVRON_DOWN, UI_ICON_COMPUTER, UI_ICON_OPEN_EXTERNAL,
    UI_ICON_ARCHIVE, UI_ICON_LINK, UI_ICON_TERMINAL, UI_ICON_INFO,
    UI_ICON_WARNING, UI_ICON_ERROR, UI_ICON_POWER,
    UI_ICON_SOUND, UI_ICON_KEYBOARD, UI_ICON_CLOCK, UI_ICON_PERSON,
    UI_ICON_GLOBE, UI_ICON_ACCESS, UI_ICON_LOOK,
    UI_ICON_COUNT
} ui_icon_t;

typedef struct ui_widget ui_widget_t;
typedef struct ui_canvas ui_canvas_t;

typedef struct {
    int32_t x, y;
    uint8_t buttons;
    uint8_t pressed;
    uint8_t released;
    int8_t  wheel;
    bool    inside;
} ui_pointer_t;

typedef void (*ui_paint_cb_t)(ui_widget_t *w, ui_canvas_t *c);
typedef void (*ui_pointer_cb_t)(ui_widget_t *w, const ui_pointer_t *p);

#define UI_MAX_CHILDREN 32u

struct ui_widget {
    ui_paint_cb_t   on_paint;
    ui_pointer_cb_t on_pointer;
    void           *user;

    ui_widget_t *children[UI_MAX_CHILDREN];
    uint32_t     child_count;

    int32_t  x, y, w, h;
};

typedef struct {
    uint32_t     window;
    uint32_t    *fb;
    uint32_t     fb_w, fb_h;
    ui_widget_t *root;
    theme_t      theme;

    void (*on_tick)(void);

    bool (*on_key)(const input_keyboard_event_t *ev);
    void (*on_text)(const char *text);
    void (*on_settings)(void);

    uint8_t modifiers;
} ui_app_t;

ui_app_t *ui_create(uint32_t width, uint32_t height, const char *title);
_Noreturn void ui_run(void);
void      ui_quit(void);
void      ui_redraw(void);
uint32_t  ui_scale(void);
uint64_t  ui_now_ms(void);
bool      ui_reduce_motion(void);
float     ui_ease_out_cubic(float t);
float     ui_ease_in_out_cubic(float t);
float     ui_anim_progress(uint64_t start_ms, uint32_t duration_ms);
uint32_t  ui_fade_color(uint32_t argb, float alpha);

typedef struct {
    float    pos;
    float    target;
    uint64_t last_ms;
} ui_scroll_t;

bool ui_scroll_to(ui_scroll_t *scroll, float target, float max);
void ui_scroll_clamp(ui_scroll_t *scroll, float max);
bool ui_scroll_step(ui_scroll_t *scroll, uint64_t now_ms);
void ui_scroll_snap(ui_scroll_t *scroll, float value, float max);

static inline void ui_scroll_reset(ui_scroll_t *scroll)
{
    if (!scroll) return;
    scroll->pos = 0.0f;
    scroll->target = 0.0f;
    scroll->last_ms = 0u;
}

static inline int32_t ui_scroll_offset(const ui_scroll_t *scroll)
{
    return scroll ? (int32_t)(scroll->pos + 0.5f) : 0;
}
void      ui_set_text_cursor(int32_t x, int32_t y, int32_t height);

typedef struct ui_dialog ui_dialog_t;

typedef struct {
    uint8_t      buttons_prev;
    ui_widget_t *capture, *last;
} ui_pointer_state_t;

struct ui_dialog {
    uint32_t     window;
    uint32_t    *fb;
    uint32_t     fb_w, fb_h;
    ui_widget_t *root;

    bool (*on_key)(ui_dialog_t *d, const input_keyboard_event_t *ev);

    void (*on_cancel)(ui_dialog_t *d);
    void        *user;

    bool               closed;
    bool               need_layout;
    ui_pointer_state_t pointer;
};

ui_dialog_t *ui_dialog_open(uint32_t width, uint32_t height, const char *title);

void ui_dialog_close(ui_dialog_t *d);

ui_widget_t *ui_canvas(ui_widget_t *parent, ui_paint_cb_t on_paint,
                       ui_pointer_cb_t on_pointer, void *user);

struct ui_canvas {
    int32_t w, h;

    uint32_t *px;
    int32_t   stride, ox, oy, cx0, cy0, cx1, cy1;
};

void ui_draw_fill(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                  uint32_t argb);
void ui_draw_round(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t radius, uint32_t argb);
void ui_draw_stroke(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                    int32_t radius, int32_t thickness, uint32_t argb);
void ui_draw_frame(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   uint32_t argb);
void ui_draw_line(ui_canvas_t *c, int32_t x0, int32_t y0, int32_t x1,
                  int32_t y1, int32_t thickness, uint32_t argb);

void ui_draw_text(ui_canvas_t *c, int32_t x, int32_t y, const char *text,
                  float px, uint32_t argb, int32_t clip_w);
void ui_draw_text_weight(ui_canvas_t *c, int32_t x, int32_t y, const char *text,
                         float px, uint32_t argb, int32_t clip_w, uint32_t weight);
int32_t ui_text_top(int32_t y, int32_t h, float px);
void ui_draw_label(ui_canvas_t *c, int32_t x, int32_t y, int32_t h, const char *text,
                   float px, uint32_t argb, int32_t clip_w, uint32_t weight);
void ui_draw_icon(ui_canvas_t *c, int32_t x, int32_t y, int32_t size,
                  ui_icon_t icon, uint32_t argb);
int32_t ui_text_width(const char *text, float px);
int32_t ui_text_width_weight(const char *text, float px, uint32_t weight);

typedef enum {
    UI_BUTTON_PLAIN = 0,
    UI_BUTTON_SOFT,
    UI_BUTTON_LINED,
    UI_BUTTON_FILLED,
    UI_BUTTON_DANGER,
} ui_button_style_t;

int32_t ui_button_width(const char *label, ui_icon_t icon);
void ui_draw_button(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                    const char *label, ui_icon_t icon, ui_button_style_t style,
                    bool enabled, bool pointed);
void ui_draw_field(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t radius, bool focused);
void ui_draw_popup(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h);

void ui_draw_image(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   const uint32_t *argb, int32_t stride);
