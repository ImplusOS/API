#include "XClipboard.h"

#include "Clipboard.h"

#include <stdlib.h>
#include <string.h>

#define POLL_MS       200u
#define TARGET_COUNT  4u

static struct {
    uint32_t window;
    uint32_t clipboard, targets, utf8, mime, incr, property;
    uint8_t  first_event;
    bool     watching;
    uint64_t serial;
    uint64_t polled_ms;
    bool     receiving;
    uint8_t *text;
    uint32_t size;
} g;

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void forget_received(void)
{
    free(g.text);
    g.text = NULL;
    g.size = 0u;
    g.receiving = false;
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
        const uint32_t list[TARGET_COUNT] = {g.targets, g.utf8, g.mime, X11_ATOM_STRING};
        x11_change_property32(c, requestor, property, X11_ATOM_ATOM, list, TARGET_COUNT);
        done = true;
    } else if (target == g.utf8 || target == g.mime || target == X11_ATOM_STRING) {
        size_t length = 0u;
        char *text = clipboard_get_text(&length);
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
    if (g.size != 0u) {
        const uint64_t serial = clipboard_set_text((const char *)g.text, g.size);
        if (serial != 0u) g.serial = serial;
    }
    forget_received();
}

static void take_part(x11_conn_t *c, bool first)
{
    uint32_t type = 0u;
    uint32_t size = 0u;
    uint8_t *part = x11_take_property(c, g.window, g.property, CLIPBOARD_MAX, &type, &size);
    if (part == NULL) {
        forget_received();
        return;
    }
    if (first && type == g.incr) {
        free(part);
        g.receiving = true;
        return;
    }
    uint8_t *all = size != 0u && g.size + size <= CLIPBOARD_MAX
                       ? realloc(g.text, (size_t)g.size + size) : NULL;
    if (all != NULL) {
        memcpy(all + g.size, part, size);
        g.text = all;
        g.size += size;
    }
    free(part);
    if (first || size == 0u) keep_received();
}

bool xclipboard_event(x11_conn_t *c, const uint8_t *event)
{
    const uint8_t type = event[0] & 0x7Fu;
    if (g.window == 0u) return false;
    if (g.watching && type == g.first_event) {
        const uint32_t owner = get_u32(event + 8);
        if (get_u32(event + 12) == g.clipboard && owner != 0u && owner != g.window) {
            forget_received();
            x11_convert_selection(c, g.window, g.clipboard, g.utf8, g.property,
                                  get_u32(event + 16));
        }
        return true;
    }
    if (type == X11_SelectionRequest) {
        answer_request(c, event);
        return true;
    }
    if (type == X11_SelectionNotify) {
        if (get_u32(event + 20) == g.property) take_part(c, true);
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
