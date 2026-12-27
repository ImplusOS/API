#include "XClipboard.h"

#include "Clipboard.h"

#include <stdlib.h>
#include <string.h>

#define POLL_MS       200u
#define TARGETS_MAX   5u

static struct {
    uint32_t window;
    uint32_t clipboard, targets, utf8, mime, png, incr, property;
    uint8_t  first_event;
    bool     watching;
    uint64_t serial;
    uint64_t polled_ms;
    bool     receiving;
    bool     wants_text, wants_png;
    uint32_t asked, asked_time;
    uint8_t *part;
    uint32_t part_size;
    uint8_t *text;
    uint32_t text_size;
    uint8_t *image;
    uint32_t image_size;
} g;

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void forget_received(void)
{
    free(g.part);
    free(g.text);
    free(g.image);
    g.part = g.text = g.image = NULL;
    g.part_size = g.text_size = g.image_size = 0u;
    g.receiving = g.wants_text = g.wants_png = false;
    g.asked = 0u;
}

void xclipboard_open(x11_conn_t *c)
{
    uint8_t opcode = 0u;
    memset(&g, 0, sizeof(g));
    g.window = x11_create_hidden_window(c, X11_PropertyChangeMask);
    g.clipboard = x11_intern_atom(c, "CLIPBOARD", false);
    g.targets = x11_intern_atom(c, "TARGETS", false);
    g.utf8 = x11_intern_atom(c, "UTF8_STRING", false);
    g.mime = x11_intern_atom(c, "text/plain;charset=utf-8", false);
    g.png = x11_intern_atom(c, "image/png", false);
    g.incr = x11_intern_atom(c, "INCR", false);
    g.property = x11_intern_atom(c, "IMPLUSOS_CLIPBOARD", false);
    if (x11_find_extension(c, "XFIXES", &opcode, &g.first_event)) {
        x11_watch_selection(c, opcode, g.window, g.clipboard);
        g.watching = true;
    }
}

void xclipboard_close(void)
{
    forget_received();
    g.window = 0u;
    g.watching = false;
}

static void answer_request(x11_conn_t *c, const uint8_t *event)
{
    const uint32_t time = get_u32(event + 4);
    const uint32_t requestor = get_u32(event + 12);
    const uint32_t selection = get_u32(event + 16);
    const uint32_t target = get_u32(event + 20);
    uint32_t property = get_u32(event + 24);
    if (property == 0u) property = target;
    bool done = false;
    if (target == g.targets) {
        uint32_t list[TARGETS_MAX] = {g.targets};
        uint32_t count = 1u;
        bool text, png;
        (void)clipboard_offers(&text, &png);
        if (text) {
            list[count++] = g.utf8;
            list[count++] = g.mime;
            list[count++] = X11_ATOM_STRING;
        }
        if (png) list[count++] = g.png;
        x11_change_property32(c, requestor, property, X11_ATOM_ATOM, list, count);
        done = true;
    } else if (target == g.utf8 || target == g.mime || target == X11_ATOM_STRING ||
               target == g.png) {
        size_t length = 0u;
        void *text = target == g.png ? clipboard_get_png(&length) : clipboard_get_text(&length);
        if (text != NULL) {
            x11_set_property_bytes(c, requestor, property, target, (const uint8_t *)text,
                                   (uint32_t)length);
            done = true;
        }
        free(text);
    }
    x11_send_selection_notify(c, requestor, selection, target, done ? property : 0u, time);
}

static void keep_received(void)
{
    const clipboard_content_t content = {
        .text = g.text, .text_length = g.text_size, .png = g.image, .png_length = g.image_size,
    };
    const uint64_t serial = clipboard_set(&content);
    if (serial != 0u) g.serial = serial;
    forget_received();
}

static void ask(x11_conn_t *c, uint32_t target)
{
    g.asked = target;
    x11_convert_selection(c, g.window, g.clipboard, target, g.property, g.asked_time);
}

static void ask_next(x11_conn_t *c)
{
    if (g.wants_text) {
        g.wants_text = false;
        ask(c, g.utf8);
    } else if (g.wants_png) {
        g.wants_png = false;
        ask(c, g.png);
    } else {
        keep_received();
    }
}

static void read_targets(void)
{
    for (uint32_t at = 0u; at + 4u <= g.part_size; at += 4u) {
        const uint32_t target = get_u32(g.part + at);
        if (target == g.utf8 || target == g.mime) g.wants_text = true;
        if (target == g.png) g.wants_png = true;
    }
}

static void finish_part(x11_conn_t *c)
{
    g.receiving = false;
    if (g.asked == g.targets) {
        read_targets();
        free(g.part);
    } else if (g.asked == g.png) {
        g.image = g.part;
        g.image_size = g.part_size;
    } else {
        g.text = g.part;
        g.text_size = g.part_size;
    }
    g.part = NULL;
    g.part_size = 0u;
    ask_next(c);
}

static void take_part(x11_conn_t *c, bool first)
{
    uint32_t type = 0u;
    uint32_t size = 0u;
    uint8_t *part = x11_take_property(c, g.window, g.property, CLIPBOARD_MAX, &type, &size);
    if (part != NULL && first && type == g.incr) {
        free(part);
        g.receiving = true;
        return;
    }
    const bool fits = part != NULL && g.part_size + size <= CLIPBOARD_MAX;
    uint8_t *all = fits && size != 0u ? realloc(g.part, (size_t)g.part_size + size) : NULL;
    if (all != NULL) {
        memcpy(all + g.part_size, part, size);
        g.part = all;
        g.part_size += size;
    } else if (part == NULL || size != 0u) {
        free(g.part);
        g.part = NULL;
        g.part_size = 0u;
        size = 0u;
    }
    free(part);
    if (first || size == 0u) finish_part(c);
}

static void answer_came(x11_conn_t *c, const uint8_t *event)
{
    if (g.asked == 0u || get_u32(event + 16) != g.asked) return;
    if (get_u32(event + 20) == g.property) {
        take_part(c, true);
    } else {
        g.wants_text = g.wants_text || g.asked == g.targets;
        ask_next(c);
    }
}

bool xclipboard_event(x11_conn_t *c, const uint8_t *event)
{
    const uint8_t type = event[0] & 0x7Fu;
    if (g.window == 0u) return false;
    if (g.watching && type == g.first_event) {
        const uint32_t owner = get_u32(event + 8);
        if (get_u32(event + 12) == g.clipboard && owner != 0u && owner != g.window) {
            forget_received();
            g.asked_time = get_u32(event + 16);
            ask(c, g.targets);
        }
        return true;
    }
    if (type == X11_SelectionRequest) {
        answer_request(c, event);
        return true;
    }
    if (type == X11_SelectionNotify) {
        answer_came(c, event);
        return true;
    }
    if (type == X11_PropertyNotify && get_u32(event + 4) == g.window) {
        if (g.receiving && get_u32(event + 8) == g.property && event[16] == 0u) {
            take_part(c, false);
        }
        return true;
    }
    return type == X11_SelectionClear;
}

void xclipboard_poll(x11_conn_t *c, uint64_t now_ms)
{
    if (g.window == 0u || now_ms - g.polled_ms < POLL_MS) return;
    g.polled_ms = now_ms;
    const uint64_t serial = clipboard_serial();
    if (serial == g.serial || serial == 0u) return;
    g.serial = serial;
    x11_own_selection(c, g.window, g.clipboard);
}
