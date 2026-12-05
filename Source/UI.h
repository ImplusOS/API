#pragma once

/*
 * UI -- a small widget toolkit for ImplusOS applications.
 *
 *     static void on_save(ui_widget_t *w) { ... }
 *
 *     ui_app_t *app = ui_create(640, 480, "Notes");
 *     ui_widget_t *bar = ui_bar(app->root, 56);
 *     ui_button(bar, "Save", UI_ICON_SAVE, on_save, NULL)->primary = true;
 *     ui_widget_t *text = ui_textarea(app->root);
 *     ui_run();
 *
 * One main window per process: ui_create() opens it, ui_run() is the event
 * loop and exits the process when the window is closed or ui_quit() is
 * called. Dialogs are windows of their own on top of it (ui_dialog_open(),
 * below). Everything is drawn client-side into the windows' backing stores
 * with the desktop theme (app->theme, see Theme.h).
 *
 * Layout. A ROW or COL lays its children along its main axis: a child with
 * grow > 0 takes a share of the space left over (in proportion to grow), any
 * other child its natural size or min_w / min_h, whichever is larger. Every
 * child fills the cross axis. Containers made by ui_row() / ui_col() grow.
 *
 * Widget fields are public: set grow, min_w, min_h, pad, gap, primary, user,
 * editable, single_click ... directly after creating the widget.
 */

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
    UI_ROW = 0, UI_COL,     /* containers                                   */
    UI_LABEL,               /* text                                          */
    UI_BUTTON,              /* text and/or icon; on_action when clicked      */
    UI_SPACER,              /* flexible gap                                  */
    UI_TEXTBOX,             /* one editable line; on_action on Enter         */
    UI_TEXTAREA,            /* multi-line editor                             */
    UI_LIST,                /* rows of {icon, text, subtext}; on_action      */
    UI_CANVAS,              /* drawn by the app (on_paint / on_pointer)      */
} ui_kind_t;

typedef struct ui_widget ui_widget_t;
typedef struct ui_canvas ui_canvas_t;

/* A pointer event as a canvas sees it, in canvas coordinates. The canvas a
 * button went down on keeps getting events until every button is up (so a
 * drag may leave it); the canvas the pointer just left gets one event with
 * `inside` false. */
typedef struct {
    int32_t x, y;
    uint8_t buttons;        /* INPUT_MOUSE_BTN_* held now            */
    uint8_t pressed;        /* ... of those, the ones just pressed   */
    uint8_t released;       /* INPUT_MOUSE_BTN_* just released       */
    int8_t  wheel;          /* > 0 up, < 0 down                      */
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

    /* layout */
    int32_t  pad, gap;          /* containers                              */
    uint32_t grow;              /* share of the parent's spare main axis   */
    uint32_t min_w, min_h;
    bool     bar;               /* container drawn as a toolbar strip      */

    /* content */
    char      text[192];        /* label / button text                     */
    ui_icon_t icon;
    float     font;             /* label / textbox text size in px;
                                   0 = THEME_FONT_BODY                     */
    bool      dim;              /* label in text_dim                       */
    bool      primary;          /* button drawn in the accent colour       */

    /* list */
    ui_row_t *rows;
    uint32_t  row_count, row_cap;
    int32_t   sel;              /* selected row, -1 for none               */
    uint32_t  scroll;           /* first visible row                       */
    bool      single_click;     /* activate on one click, not two          */

    /* textbox / textarea */
    char     *buf;
    uint32_t  len, cap, caret;
    bool      editable;         /* false: read-only (caret still moves)    */

    /* callbacks */
    ui_cb_t         on_action;  /* button click, list activate, Enter      */
    ui_cb_t         on_change;  /* textbox / textarea contents changed     */
    ui_paint_cb_t   on_paint;   /* canvas                                  */
    ui_pointer_cb_t on_pointer; /* canvas                                  */
    void           *user;

    /* tree */
    ui_widget_t *parent;
    ui_widget_t *children[32];
    uint32_t     child_count;

    /* toolkit-private */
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
    ui_widget_t *root;          /* a COL with no padding                   */
    ui_widget_t *focus;
    theme_t      theme;
    /* Called every loop iteration (~60 Hz) before painting -- for polling
     * whatever the toolkit does not know about. */
    void (*on_tick)(void);
    /* Sees every key press before the focused widget; return true to
     * consume it (app-wide shortcuts). */
    bool (*on_key)(const input_keyboard_event_t *ev);
    /* INPUT_KBD_MOD_* held right now (kept from presses and releases
     * alike), for a pointer handler that needs Ctrl- / Shift-click. */
    uint8_t modifiers;
} ui_app_t;

/* lifecycle */
ui_app_t *ui_create(uint32_t width, uint32_t height, const char *title);
_Noreturn void ui_run(void);
void      ui_quit(void);
void      ui_redraw(void);              /* repaint every window on the next
                                           iteration                       */

/* ---------------------------------------------------------------- dialogs
 *
 * A dialog is a window of its own that belongs to the app's window and is
 * modal to it: the window manager centres it over the app's window, keeps
 * it above that window, leaves it off the taskbar and, while it is open,
 * sends that window's clicks and focus to it. Build its content under
 * `root` as for the main window; ui_run() lays it out, paints it and
 * routes its input.
 *
 *     static void on_ok(ui_widget_t *w) { ui_dialog_close(w->user); }
 *
 *     ui_dialog_t *d = ui_dialog_open(420, 160, "About");
 *     ui_label(d->root, "Notes 1.0");
 *     ui_button(d->root, "OK", UI_ICON_NONE, on_ok, d)->primary = true;
 *
 * Esc and the title bar's close button call on_cancel, which by default
 * closes the dialog.
 */
typedef struct ui_dialog ui_dialog_t;

/* toolkit-private: where the pointer and its buttons were, per window */
typedef struct {
    bool         btn_prev;
    uint8_t      buttons_prev;
    ui_widget_t *capture, *last;
} ui_pointer_state_t;

struct ui_dialog {
    uint32_t     window;
    uint32_t    *fb;
    uint32_t     fb_w, fb_h;
    ui_widget_t *root;          /* a COL with no padding                   */
    ui_widget_t *focus;
    /* Sees every key press before the focused widget; return true to
     * consume it. */
    bool (*on_key)(ui_dialog_t *d, const input_keyboard_event_t *ev);
    /* The user dismissed it: Esc or the close button. NULL: just close. */
    void (*on_cancel)(ui_dialog_t *d);
    void        *user;

    /* toolkit-private */
    bool               closed;
    bool               need_layout;
    ui_pointer_state_t pointer;
};

/* Open a dialog with a width x height content area and `title` in its
 * title bar. NULL when there is no app window, or too many dialogs. */
ui_dialog_t *ui_dialog_open(uint32_t width, uint32_t height, const char *title);
/* Take it off the screen. It stays allocated until the event loop's next
 * turn, so a dialog may close itself from its own callbacks; do not touch
 * it after that. */
void ui_dialog_close(ui_dialog_t *d);

/* widgets */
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

/* Text of a label, button, textbox or textarea. Setting a textarea moves
 * its caret to the start. */
void        ui_set_text(ui_widget_t *w, const char *text);
const char *ui_get_text(const ui_widget_t *w);
void        ui_focus(ui_widget_t *w);

void ui_list_clear(ui_widget_t *list);
void ui_list_add(ui_widget_t *list, ui_icon_t icon, const char *text,
                 const char *subtext);

/* ---------------------------------------------------------------- canvas
 * Coordinates are relative to the canvas and clipped to it. Colours blend
 * by their alpha. */
struct ui_canvas {
    int32_t w, h;               /* size of the canvas                      */
    /* toolkit-private */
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
/* Text with its visual top at y; clip_w > 0 stops at that width. */
void ui_draw_text(ui_canvas_t *c, int32_t x, int32_t y, const char *text,
                  float px, uint32_t argb, int32_t clip_w);
void ui_draw_icon(ui_canvas_t *c, int32_t x, int32_t y, int32_t size,
                  ui_icon_t icon, uint32_t argb);
int32_t ui_text_width(const char *text, float px);
/* Copy a w x h block of ARGB pixels (rows `stride` pixels apart) to (x, y),
 * blended by each pixel's alpha. */
void ui_draw_image(ui_canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h,
                   const uint32_t *argb, int32_t stride);
