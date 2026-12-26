#include "X11Wire.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Process.h"
#include "Serial.h"

extern uint64_t syscall1(uint64_t, uint64_t);
extern uint64_t syscall2(uint64_t, uint64_t, uint64_t);
extern uint64_t syscall3(uint64_t, uint64_t, uint64_t, uint64_t);

#define SYS_UNIX_SOCKET  220
#define SYS_UNIX_CONNECT 224
#define SYS_UNIX_SEND    225
#define SYS_UNIX_RECV    226
#define SYS_UNIX_CLOSE   229

#define X11_EAGAIN (-11)
#define X11_REPLY_TIMEOUT_MS 5000u

#define OP_ChangeWindowAttributes 2
#define OP_GetWindowAttributes    3
#define OP_CreateWindow           1
#define OP_MapWindow              8
#define OP_ConfigureWindow       12
#define OP_GetGeometry           14
#define OP_QueryTree             15
#define OP_InternAtom            16
#define OP_ChangeProperty        18
#define OP_DeleteProperty        19
#define OP_GetProperty           20
#define OP_SetSelectionOwner     22
#define OP_ConvertSelection      24
#define OP_SendEvent             25
#define OP_SetInputFocus         42
#define OP_GetInputFocus         43
#define OP_QueryExtension        98
#define OP_ChangeKeyboardMapping 100
#define OP_KillClient           113

#define XTEST_FakeInput 2
#define XFIXES_QueryVersion         0
#define XFIXES_SelectSelectionInput 2
#define XFIXES_OWNER_CHANGED        1u
#define X11_INPUT_ONLY_CLASS        2u
#define X11_CW_EVENT_MASK           (1u << 11)
#define X11_PROPERTY_CHUNK          65536u

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static uint32_t pad4(uint32_t n) { return (n + 3u) & ~3u; }

static int32_t raw_send_all(x11_conn_t *c, const uint8_t *data, uint32_t len)
{
    uint32_t waited = 0u;
    while (len > 0u && !c->broken) {
        uint32_t chunk = len > 32768u ? 32768u : len;
        int64_t n = (int64_t)syscall3(SYS_UNIX_SEND, (uint64_t)c->fd,
                                      (uint64_t)(uintptr_t)data, chunk);
        if (n > 0) {
            data += n;
            len -= (uint32_t)n;
            waited = 0u;
            continue;
        }
        if (n == X11_EAGAIN || n == 0) {

            (void)x11_pump(c);
            if (++waited > X11_REPLY_TIMEOUT_MS) {
                c->broken = true;
                return -1;
            }
            sleep_ms(1u);
            continue;
        }
        c->broken = true;
        return -1;
    }
    return c->broken ? -1 : 0;
}

static uint16_t send_request(x11_conn_t *c, uint8_t *req, uint32_t len)
{

    put16(req + 2, len / 4u);
    c->seq = (uint16_t)(c->seq + 1u);
    (void)raw_send_all(c, req, len);
    return c->seq;
}

static void queue_event(x11_conn_t *c, const uint8_t *ev)
{
    if (c->ev_count >= X11_EVQ_SIZE) {
        return;
    }
    memcpy(c->evq[c->ev_head], ev, X11_EVENT_SIZE);
    c->ev_head = (c->ev_head + 1u) % X11_EVQ_SIZE;
    ++c->ev_count;
}

static uint32_t front_message_len(const x11_conn_t *c)
{
    if (c->rlen < 32u) return 0u;
    uint8_t kind = c->rbuf[0];
    uint32_t len = 32u;
    if (kind == 1u || (kind & 0x7Fu) == 35u) {
        len += get32(c->rbuf + 4) * 4u;
    }
    return c->rlen >= len ? len : 0u;
}

static void consume_front(x11_conn_t *c, uint32_t len)
{
    memmove(c->rbuf, c->rbuf + len, c->rlen - len);
    c->rlen -= len;
}

static void read_socket(x11_conn_t *c)
{
    while (!c->broken && c->rlen < X11_RBUF_SIZE) {
        uint32_t room = X11_RBUF_SIZE - c->rlen;
        if (room > 32768u) room = 32768u;
        int64_t n = (int64_t)syscall3(SYS_UNIX_RECV, (uint64_t)c->fd,
                                      (uint64_t)(uintptr_t)(c->rbuf + c->rlen),
                                      room);
        if (n > 0) {
            c->rlen += (uint32_t)n;
            continue;
        }
        if (n == 0) {
            c->broken = true;
        }
        break;
    }
}

int32_t x11_pump(x11_conn_t *c)
{
    if (c == NULL || c->fd < 0) return 0;
    read_socket(c);
    for (;;) {
        uint32_t len = front_message_len(c);
        if (len == 0u) break;
        uint8_t kind = c->rbuf[0];
        if (kind == 0u) {
            c->last_error = c->rbuf[1];
            c->last_error_seq = get16(c->rbuf + 2);
            c->last_error_major = c->rbuf[10];
        } else if (kind != 1u) {
            queue_event(c, c->rbuf);
        }

        consume_front(c, len);
    }
    return c->ev_count > 0u ? 1 : 0;
}

int32_t x11_next_event(x11_conn_t *c, uint8_t out[X11_EVENT_SIZE])
{
    if (c == NULL) return 0;
    if (c->ev_count == 0u) (void)x11_pump(c);
    if (c->ev_count == 0u) return 0;
    memcpy(out, c->evq[c->ev_tail], X11_EVENT_SIZE);
    c->ev_tail = (c->ev_tail + 1u) % X11_EVQ_SIZE;
    --c->ev_count;
    return 1;
}

static int32_t wait_reply(x11_conn_t *c, uint16_t seq, uint8_t *out,
                          uint32_t cap);

bool x11_find_extension(x11_conn_t *c, const char *name, uint8_t *opcode,
                        uint8_t *first_event)
{
    uint32_t nlen = (uint32_t)strlen(name);
    uint8_t req[8 + 16];
    if (nlen > 16u) return false;
    memset(req, 0, sizeof req);
    req[0] = OP_QueryExtension;
    put16(req + 4, (uint16_t)nlen);
    memcpy(req + 8, name, nlen);
    uint16_t seq = send_request(c, req, 8u + pad4(nlen));
    uint8_t rep[32];
    if (wait_reply(c, seq, rep, sizeof rep) < 32 || rep[8] == 0u) return false;
    *opcode = rep[9];
    if (first_event != NULL) *first_event = rep[10];
    return true;
}

static uint8_t query_extension(x11_conn_t *c, const char *name)
{
    uint8_t opcode = 0u;
    return x11_find_extension(c, name, &opcode, NULL) ? opcode : 0u;
}

static int32_t wait_reply(x11_conn_t *c, uint16_t seq, uint8_t *out,
                          uint32_t cap)
{
    uint64_t deadline = get_uptime_ms() + X11_REPLY_TIMEOUT_MS;
    while (!c->broken) {
        read_socket(c);
        for (;;) {
            uint32_t len = front_message_len(c);
            if (len == 0u) break;
            uint8_t kind = c->rbuf[0];
            uint16_t mseq = get16(c->rbuf + 2);
            if (kind == 1u && mseq == seq) {
                uint32_t n = len < cap ? len : cap;
                if (out != NULL) memcpy(out, c->rbuf, n);
                consume_front(c, len);
                return (int32_t)len;
            }
            if (kind == 0u) {
                c->last_error = c->rbuf[1];
                c->last_error_seq = mseq;
                c->last_error_major = c->rbuf[10];
                consume_front(c, len);
                if (mseq == seq) return -1;
                continue;
            }
            if (kind != 1u) queue_event(c, c->rbuf);
            consume_front(c, len);
        }
        if (get_uptime_ms() > deadline) {
            c->broken = true;
            break;
        }
        sleep_ms(1u);
    }
    return -1;
}

int32_t x11_connect(x11_conn_t *c, uint32_t display, uint32_t timeout_ms)
{
    memset(c, 0, sizeof(*c));
    c->fd = -1;
    char path[48];
    snprintf(path, sizeof path, "/tmp/.X11-unix/X%u", display);

    int64_t fd = (int64_t)syscall1(SYS_UNIX_SOCKET, 1u);
    if (fd < 0) return -1;
    c->fd = (int32_t)fd;
    uint64_t start = get_uptime_ms();
    for (;;) {
        int64_t rc = (int64_t)syscall2(SYS_UNIX_CONNECT, (uint64_t)c->fd,
                                       (uint64_t)(uintptr_t)path);
        if (rc == 0) break;
        if (get_uptime_ms() - start > timeout_ms) {
            x11_disconnect(c);
            return -1;
        }
        sleep_ms(10u);
    }

    uint8_t setup[12];
    memset(setup, 0, sizeof setup);
    setup[0] = 'l';
    put16(setup + 2, 11u);
    if (raw_send_all(c, setup, sizeof setup) < 0) {
        x11_disconnect(c);
        return -1;
    }

    uint64_t deadline = get_uptime_ms() + timeout_ms;
    for (;;) {
        read_socket(c);
        if (c->rlen >= 8u && c->rlen >= 8u + get16(c->rbuf + 6) * 4u) break;
        if (c->broken || get_uptime_ms() > deadline) {
            x11_disconnect(c);
            return -1;
        }
        sleep_ms(2u);
    }
    if (c->rbuf[0] != 1u) {
        x11_disconnect(c);
        return -1;
    }
    const uint8_t *s = c->rbuf + 8;
    uint32_t total = 8u + get16(c->rbuf + 6) * 4u;
    c->id_base = get32(s + 4);
    c->id_mask = get32(s + 8);
    uint16_t vendor_len = get16(s + 16);
    uint8_t formats = s[21];
    const uint8_t *screen = s + 32 + pad4(vendor_len) + formats * 8u;
    c->root = get32(screen + 0);
    c->screen_w = get16(screen + 20);
    c->screen_h = get16(screen + 22);
    consume_front(c, total);

    c->xtest_opcode = query_extension(c, "XTEST");
    c->xres_opcode = query_extension(c, "X-Resource");
    return c->broken ? -1 : 0;
}

int32_t x11_count_other_clients(x11_conn_t *c)
{
    if (c == NULL || c->broken || c->xres_opcode == 0u) return -1;
    uint8_t req[4];
    req[0] = c->xres_opcode;
    req[1] = 1u;
    uint16_t seq = send_request(c, req, sizeof req);

    static uint8_t rep[32 + 8 * 1024];
    int32_t len = wait_reply(c, seq, rep, sizeof rep);
    if (len < 32) return -1;
    const uint32_t total = get32(rep + 8);
    uint32_t listed = ((uint32_t)len < sizeof rep ? (uint32_t)len : sizeof rep);
    listed = (listed - 32u) / 8u;
    if (listed > total) listed = total;
    int32_t others = (int32_t)(total - listed);
    for (uint32_t i = 0; i < listed; ++i) {
        const uint32_t base = get32(rep + 32 + i * 8u);

        if (base != 0u && base != c->id_base) ++others;
    }
    return others;
}

void x11_disconnect(x11_conn_t *c)
{
    if (c == NULL) return;
    if (c->fd >= 0) {
        (void)syscall1(SYS_UNIX_CLOSE, (uint64_t)c->fd);
    }
    c->fd = -1;
    c->broken = true;
}

int32_t x11_sync(x11_conn_t *c)
{
    uint8_t req[4] = { OP_GetInputFocus, 0, 0, 0 };
    uint16_t first = (uint16_t)(c->seq + 1u);
    uint8_t before = c->last_error;
    uint16_t before_seq = c->last_error_seq;
    uint16_t seq = send_request(c, req, sizeof req);
    if (wait_reply(c, seq, NULL, 0u) < 0) return -1;
    (void)first;

    if (c->last_error != before || c->last_error_seq != before_seq) {
        return -1;
    }
    return 0;
}

uint32_t x11_intern_atom(x11_conn_t *c, const char *name, bool only_if_exists)
{
    uint32_t nlen = (uint32_t)strlen(name);
    if (nlen > 200u) return 0u;
    uint8_t req[8 + 204];
    memset(req, 0, sizeof req);
    req[0] = OP_InternAtom;
    req[1] = only_if_exists ? 1u : 0u;
    put16(req + 4, nlen);
    memcpy(req + 8, name, nlen);
    uint16_t seq = send_request(c, req, 8u + pad4(nlen));
    uint8_t rep[32];
    if (wait_reply(c, seq, rep, sizeof rep) < 32) return 0u;
    return get32(rep + 8);
}

int32_t x11_get_property(x11_conn_t *c, uint32_t window, uint32_t property,
                         uint32_t type, void *out, uint32_t cap,
                         uint32_t *out_type, uint8_t *out_format)
{
    uint8_t req[24];
    memset(req, 0, sizeof req);
    req[0] = OP_GetProperty;
    put32(req + 4, window);
    put32(req + 8, property);
    put32(req + 12, type);
    put32(req + 16, 0u);
    put32(req + 20, (cap + 3u) / 4u);
    uint16_t seq = send_request(c, req, sizeof req);
    static uint8_t rep[32 + 4096];
    int32_t len = wait_reply(c, seq, rep, sizeof rep);
    if (len < 32) return -1;
    uint8_t format = rep[1];
    uint32_t value_type = get32(rep + 8);
    uint32_t items = get32(rep + 16);
    uint32_t bytes = items * (format / 8u);
    if (out_type) *out_type = value_type;
    if (out_format) *out_format = format;
    if (value_type == 0u) return 0;
    if (bytes > cap) bytes = cap;
    if (bytes > (uint32_t)len - 32u) bytes = (uint32_t)len - 32u;
    if (bytes > sizeof rep - 32u) bytes = sizeof rep - 32u;
    memcpy(out, rep + 32, bytes);
    return (int32_t)bytes;
}

int32_t x11_get_geometry(x11_conn_t *c, uint32_t window, int16_t *x, int16_t *y,
                         uint16_t *w, uint16_t *h, uint16_t *border)
{
    uint8_t req[8];
    memset(req, 0, sizeof req);
    req[0] = OP_GetGeometry;
    put32(req + 4, window);
    uint16_t seq = send_request(c, req, sizeof req);
    uint8_t rep[32];
    if (wait_reply(c, seq, rep, sizeof rep) < 32) return -1;
    if (x) *x = (int16_t)get16(rep + 12);
    if (y) *y = (int16_t)get16(rep + 14);
    if (w) *w = get16(rep + 16);
    if (h) *h = get16(rep + 18);
    if (border) *border = get16(rep + 20);
    return 0;
}

int32_t x11_get_window_attributes(x11_conn_t *c, uint32_t window,
                                  bool *override_redirect, uint8_t *map_state,
                                  uint16_t *window_class)
{
    uint8_t req[8];
    memset(req, 0, sizeof req);
    req[0] = OP_GetWindowAttributes;
    put32(req + 4, window);
    uint16_t seq = send_request(c, req, sizeof req);
    uint8_t rep[44];
    if (wait_reply(c, seq, rep, sizeof rep) < 44) return -1;
    if (window_class) *window_class = get16(rep + 12);
    if (map_state) *map_state = rep[26];
    if (override_redirect) *override_redirect = rep[27] != 0u;
    return 0;
}

int32_t x11_query_tree(x11_conn_t *c, uint32_t window, uint32_t *children,
                       uint32_t cap)
{
    uint8_t req[8];
    memset(req, 0, sizeof req);
    req[0] = OP_QueryTree;
    put32(req + 4, window);
    uint16_t seq = send_request(c, req, sizeof req);
    static uint8_t rep[32 + 4 * 512];
    int32_t len = wait_reply(c, seq, rep, sizeof rep);
    if (len < 32) return -1;
    uint32_t n = get16(rep + 16);
    if (n > cap) n = cap;
    if (n > (sizeof rep - 32u) / 4u) n = (sizeof rep - 32u) / 4u;
    for (uint32_t i = 0; i < n; ++i) children[i] = get32(rep + 32 + i * 4u);
    return (int32_t)n;
}

void x11_select_input(x11_conn_t *c, uint32_t window, uint32_t event_mask)
{
    uint8_t req[16];
    memset(req, 0, sizeof req);
    req[0] = OP_ChangeWindowAttributes;
    put32(req + 4, window);
    put32(req + 8, 1u << 11);
    put32(req + 12, event_mask);
    (void)send_request(c, req, sizeof req);
}

void x11_configure_window(x11_conn_t *c, uint32_t window, uint16_t mask,
                          const uint32_t *values, uint32_t count)
{
    uint8_t req[12 + 7 * 4];
    if (count > 7u) count = 7u;
    memset(req, 0, sizeof req);
    req[0] = OP_ConfigureWindow;
    put32(req + 4, window);
    put16(req + 8, mask);
    for (uint32_t i = 0; i < count; ++i) put32(req + 12 + i * 4u, values[i]);
    (void)send_request(c, req, 12u + count * 4u);
}

void x11_map_window(x11_conn_t *c, uint32_t window)
{
    uint8_t req[8];
    memset(req, 0, sizeof req);
    req[0] = OP_MapWindow;
    put32(req + 4, window);
    (void)send_request(c, req, sizeof req);
}

void x11_set_input_focus(x11_conn_t *c, uint32_t window)
{
    uint8_t req[12];
    memset(req, 0, sizeof req);
    req[0] = OP_SetInputFocus;
    req[1] = 1u;
    put32(req + 4, window);
    put32(req + 8, 0u);
    (void)send_request(c, req, sizeof req);
}

void x11_kill_client(x11_conn_t *c, uint32_t resource)
{
    uint8_t req[8];
    memset(req, 0, sizeof req);
    req[0] = OP_KillClient;
    put32(req + 4, resource);
    (void)send_request(c, req, sizeof req);
}

void x11_change_property32(x11_conn_t *c, uint32_t window, uint32_t property,
                           uint32_t type, const uint32_t *values,
                           uint32_t count)
{
    uint8_t req[24 + 16 * 4];
    if (count > 16u) count = 16u;
    memset(req, 0, sizeof req);
    req[0] = OP_ChangeProperty;
    req[1] = 0u;
    put32(req + 4, window);
    put32(req + 8, property);
    put32(req + 12, type);
    req[16] = 32u;
    put32(req + 20, count);
    for (uint32_t i = 0; i < count; ++i) put32(req + 24 + i * 4u, values[i]);
    (void)send_request(c, req, 24u + count * 4u);
}

static void send_event(x11_conn_t *c, uint32_t window, uint32_t mask,
                       const uint8_t ev[32])
{
    uint8_t req[44];
    memset(req, 0, sizeof req);
    req[0] = OP_SendEvent;
    req[1] = 0u;
    put32(req + 4, window);
    put32(req + 8, mask);
    memcpy(req + 12, ev, 32u);
    (void)send_request(c, req, sizeof req);
}

void x11_send_client_message(x11_conn_t *c, uint32_t window, uint32_t type,
                             const uint32_t data[5])
{
    uint8_t ev[32];
    memset(ev, 0, sizeof ev);
    ev[0] = X11_ClientMessage;
    ev[1] = 32u;
    put32(ev + 4, window);
    put32(ev + 8, type);
    for (uint32_t i = 0; i < 5u; ++i) put32(ev + 12 + i * 4u, data[i]);
    send_event(c, window, 0u, ev);
}

void x11_send_configure_notify(x11_conn_t *c, uint32_t window, int16_t x,
                               int16_t y, uint16_t w, uint16_t h)
{
    uint8_t ev[32];
    memset(ev, 0, sizeof ev);
    ev[0] = X11_ConfigureNotify;
    put32(ev + 4, window);
    put32(ev + 8, window);
    put32(ev + 12, 0u);
    put16(ev + 16, (uint16_t)x);
    put16(ev + 18, (uint16_t)y);
    put16(ev + 20, w);
    put16(ev + 22, h);
    send_event(c, window, X11_StructureNotifyMask, ev);
}

void x11_change_keyboard_mapping(x11_conn_t *c, uint8_t first_keycode,
                                 const uint32_t *keysyms, uint8_t per_key,
                                 uint8_t keys)
{
    uint8_t req[8 + 16 * 4];
    const uint32_t count = (uint32_t)per_key * keys;
    if (count == 0u || count > 16u) return;
    memset(req, 0, sizeof req);
    req[0] = OP_ChangeKeyboardMapping;
    req[1] = keys;
    req[4] = first_keycode;
    req[5] = per_key;
    for (uint32_t i = 0; i < count; ++i) put32(req + 8 + i * 4u, keysyms[i]);
    (void)send_request(c, req, 8u + count * 4u);
}

void x11_fake_input(x11_conn_t *c, uint8_t type, uint8_t detail, int16_t x,
                    int16_t y)
{
    if (c->xtest_opcode == 0u) return;
    uint8_t req[36];
    memset(req, 0, sizeof req);
    req[0] = c->xtest_opcode;
    req[1] = XTEST_FakeInput;
    req[4] = type;
    req[5] = detail;
    put32(req + 8, 0u);
    put32(req + 12, type == X11_MotionNotify ? c->root : 0u);
    put16(req + 24, (uint16_t)x);
    put16(req + 26, (uint16_t)y);
    req[35] = 0u;
    (void)send_request(c, req, sizeof req);
}

uint32_t x11_create_hidden_window(x11_conn_t *c, uint32_t event_mask)
{
    uint8_t req[36];
    const uint32_t id = c->id_base | (++c->id_next & c->id_mask);
    memset(req, 0, sizeof req);
    req[0] = OP_CreateWindow;
    put32(req + 4, id);
    put32(req + 8, c->root);
    put16(req + 16, 1u);
    put16(req + 18, 1u);
    put16(req + 22, X11_INPUT_ONLY_CLASS);
    put32(req + 28, X11_CW_EVENT_MASK);
    put32(req + 32, event_mask);
    (void)send_request(c, req, sizeof req);
    return id;
}

void x11_watch_selection(x11_conn_t *c, uint8_t xfixes_opcode, uint32_t window,
                         uint32_t selection)
{
    uint8_t version[12];
    memset(version, 0, sizeof version);
    version[0] = xfixes_opcode;
    version[1] = XFIXES_QueryVersion;
    put32(version + 4, 1u);
    const uint16_t seq = send_request(c, version, sizeof version);
    if (wait_reply(c, seq, NULL, 0u) < 32) return;

    uint8_t req[16];
    memset(req, 0, sizeof req);
    req[0] = xfixes_opcode;
    req[1] = XFIXES_SelectSelectionInput;
    put32(req + 4, window);
    put32(req + 8, selection);
    put32(req + 12, XFIXES_OWNER_CHANGED);
    (void)send_request(c, req, sizeof req);
}

void x11_own_selection(x11_conn_t *c, uint32_t window, uint32_t selection)
{
    uint8_t req[16];
    memset(req, 0, sizeof req);
    req[0] = OP_SetSelectionOwner;
    put32(req + 4, window);
    put32(req + 8, selection);
    (void)send_request(c, req, sizeof req);
}

void x11_convert_selection(x11_conn_t *c, uint32_t window, uint32_t selection,
                           uint32_t target, uint32_t property, uint32_t time)
{
    uint8_t req[24];
    memset(req, 0, sizeof req);
    req[0] = OP_ConvertSelection;
    put32(req + 4, window);
    put32(req + 8, selection);
    put32(req + 12, target);
    put32(req + 16, property);
    put32(req + 20, time);
    (void)send_request(c, req, sizeof req);
}

void x11_send_selection_notify(x11_conn_t *c, uint32_t requestor, uint32_t selection,
                               uint32_t target, uint32_t property, uint32_t time)
{
    uint8_t ev[32];
    memset(ev, 0, sizeof ev);
    ev[0] = X11_SelectionNotify;
    put32(ev + 4, time);
    put32(ev + 8, requestor);
    put32(ev + 12, selection);
    put32(ev + 16, target);
    put32(ev + 20, property);
    send_event(c, requestor, 0u, ev);
}

static void delete_property(x11_conn_t *c, uint32_t window, uint32_t property)
{
    uint8_t req[12];
    memset(req, 0, sizeof req);
    req[0] = OP_DeleteProperty;
    put32(req + 4, window);
    put32(req + 8, property);
    (void)send_request(c, req, sizeof req);
}

uint8_t *x11_take_property(x11_conn_t *c, uint32_t window, uint32_t property,
                           uint32_t limit, uint32_t *out_type, uint32_t *out_size)
{
    uint8_t *data = NULL;
    uint8_t *reply = malloc(32u + X11_PROPERTY_CHUNK);
    uint32_t size = 0u;
    uint32_t left = 0u;
    bool good = reply != NULL;
    do {
        uint8_t req[24];
        memset(req, 0, sizeof req);
        req[0] = OP_GetProperty;
        put32(req + 4, window);
        put32(req + 8, property);
        put32(req + 16, size / 4u);
        put32(req + 20, X11_PROPERTY_CHUNK / 4u);
        const uint16_t seq = good ? send_request(c, req, sizeof req) : 0u;
        if (!good || wait_reply(c, seq, reply, 32u + X11_PROPERTY_CHUNK) < 32) {
            good = false;
            break;
        }
        const uint32_t bytes = get32(reply + 16) * (reply[1] / 8u);
        left = get32(reply + 12);
        *out_type = get32(reply + 8);
        uint8_t *more = size + bytes <= limit && bytes <= X11_PROPERTY_CHUNK
                            ? realloc(data, (size_t)size + bytes + 1u) : NULL;
        if (more == NULL) {
            good = false;
            break;
        }
        data = more;
        memcpy(data + size, reply + 32, bytes);
        size += bytes;
        if (bytes == 0u) break;
    } while (left != 0u);
    free(reply);
    delete_property(c, window, property);
    if (!good) {
        free(data);
        return NULL;
    }
    data[size] = 0u;
    *out_size = size;
    return data;
}

void x11_set_property_bytes(x11_conn_t *c, uint32_t window, uint32_t property,
                            uint32_t type, const uint8_t *data, uint32_t size)
{
    uint8_t *req = malloc(24u + X11_PROPERTY_CHUNK);
    if (req == NULL) return;
    uint32_t at = 0u;
    do {
        const uint32_t part = size - at < X11_PROPERTY_CHUNK ? size - at : X11_PROPERTY_CHUNK;
        memset(req, 0, 24u);
        req[0] = OP_ChangeProperty;
        req[1] = at == 0u ? 0u : 2u;
        put32(req + 4, window);
        put32(req + 8, property);
        put32(req + 12, type);
        req[16] = 8u;
        put32(req + 20, part);
        memcpy(req + 24, data + at, part);
        memset(req + 24 + part, 0, pad4(part) - part);
        (void)send_request(c, req, 24u + pad4(part));
        at += part;
    } while (at < size);
    free(req);
}
