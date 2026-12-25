#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "Input.h"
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
    UI_ICON_WARNING, UI_ICON_ERROR,
    UI_ICON_COUNT
} ui_icon_t;

typedef enum {
    UI_ROW = 0, UI_COL,
    UI_LABEL,
    UI_BUTTON,
    UI_SPACER,
    UI_TEXTBOX,
    UI_TEXTAREA,
    UI_LIST,
    UI_CANVAS,
} ui_kind_t;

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

typedef void (*ui_cb_t)(ui_widget_t *w);
typedef void (*ui_paint_cb_t)(ui_widget_t *w, ui_canvas_t *c);
typedef void (*ui_pointer_cb_t)(ui_widget_t *w, const ui_pointer_t *p);

typedef struct {
    ui_icon_t icon;
    char text[128];
    char subtext[96];
} ui_row_t;

struct ui_widget {
    ui_kind_t kind;

    int32_t  pad, gap;
    uint32_t grow;
    uint32_t min_w, min_h;
    bool     bar;

    char      text[192];
    ui_icon_t icon;
    float     font;

    bool      dim;
    bool      primary;

    ui_row_t *rows;
    uint32_t  row_count, row_cap;
    int32_t   sel;
    uint32_t  scroll;
    bool      single_click;

    char     *buf;
    uint32_t  len, cap, caret;
    bool      editable;

    ui_cb_t         on_action;
    ui_cb_t         on_change;
    ui_paint_cb_t   on_paint;
    ui_pointer_cb_t on_pointer;
    void           *user;

    ui_widget_t *parent;
    ui_widget_t *children[32];
    uint32_t     child_count;

    int32_t  x, y, w, h;
    bool     hover, pressed;
    uint32_t top_line, vis_lines, painted_caret;
    uint64_t click_ms;
    int32_t  click_row;
};

typedef struct {
    uint32_t     window;
    uint32_t    *fb;
    uint32_t     fb_w, fb_h;
    ui_widget_t *root;
    ui_widget_t *focus;
    theme_t      theme;

    void (*on_tick)(void);

    bool (*on_key)(const input_keyboard_event_t *ev);

    uint8_t modifiers;
} ui_app_t;

ui_app_t *ui_create(uint32_t width, uint32_t height, const char *title);
_Noreturn void ui_run(void);
void      ui_quit(void);
void      ui_redraw(void);

typedef struct ui_dialog ui_dialog_t;

typedef struct {
    bool         btn_prev;
    uint8_t      buttons_prev;
    ui_widget_t *capture, *last;
} ui_pointer_state_t;

struct ui_dialog {
    uint32_t     window;
    uint32_t    *fb;
    uint32_t     fb_w, fb_h;
    ui_widget_t *root;
    ui_widget_t *focus;

    bool (*on_key)(ui_dialog_t *d, const input_keyboard_event_t *ev);

    void (*on_cancel)(ui_dialog_t *d);
    void        *user;

    bool               closed;
    bool               need_layout;
    ui_pointer_state_t pointer;
};

ui_dialog_t *ui_dialog_open(uint32_t width, uint32_t height, const char *title);

void ui_dialog_close(ui_dialog_t *d);

ui_widget_t *ui_row(ui_widget_t *parent, int32_t pad, int32_t gap);
ui_widget_t *ui_col(ui_widget_t *parent, int32_t pad, int32_t gap);
ui_widget_t *ui_bar(ui_widget_t *parent, uint32_t height);
ui_widget_t *ui_label(ui_widget_t *parent, const char *text);
ui_widget_t *ui_title(ui_widget_t *parent, const char *text);
ui_widget_t *ui_caption(ui_widget_t *parent, const char *text);
ui_widget_t *ui_button(ui_widget_t *parent, const char *text, ui_icon_t icon,
                       ui_cb_t on_action, void *user);
ui_widget_t *ui_spacer(ui_widget_t *parent);
ui_widget_t *ui_textbox(ui_widget_t *parent, const char *text);
ui_widget_t *ui_textarea(ui_widget_t *parent);
ui_widget_t *ui_list(ui_widget_t *parent);
ui_widget_t *ui_canvas(ui_widget_t *parent, ui_paint_cb_t on_paint,
                       ui_pointer_cb_t on_pointer, void *user);

void        ui_set_text(ui_widget_t *w, const char *text);
const char *ui_get_text(const ui_widget_t *w);
void        ui_focus(ui_widget_t *w);

void ui_list_clear(ui_widget_t *list);
void ui_list_add(ui_widget_t *list, ui_icon_t icon, const char *text,
                 const char *subtext);

struct ui_canvas {
    int32_t w, h;

    uint32_t *px;
    int32_t   stride, ox, oy, cx0, cy0, cx1, cy1;
};

void ui_draw_fill(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                  uint32_t argb);
void ui_draw_round(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t radius, uint32_t argb);
void ui_draw_frame(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   uint32_t argb);
void ui_draw_line(ui_canvas_t *c, int32_t x0, int32_t y0, int32_t x1,
                  int32_t y1, int32_t thickness, uint32_t argb);

void ui_draw_text(ui_canvas_t *c, int32_t x, int32_t y, const char *text,
                  float px, uint32_t argb, int32_t clip_w);
void ui_draw_icon(ui_canvas_t *c, int32_t x, int32_t y, int32_t size,
                  ui_icon_t icon, uint32_t argb);
int32_t ui_text_width(const char *text, float px);

void ui_draw_image(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   const uint32_t *argb, int32_t stride);
