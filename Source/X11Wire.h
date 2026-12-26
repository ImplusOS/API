#pragma once

#include <stdbool.h>
#include <stdint.h>

#define X11_EVENT_SIZE 32u

#define X11_KeyPress          2
#define X11_KeyRelease        3
#define X11_ButtonPress       4
#define X11_ButtonRelease     5
#define X11_MotionNotify      6
#define X11_FocusIn           9
#define X11_CreateNotify     16
#define X11_DestroyNotify    17
#define X11_UnmapNotify      18
#define X11_MapNotify        19
#define X11_MapRequest       20
#define X11_ConfigureNotify  22
#define X11_ConfigureRequest 23
#define X11_PropertyNotify   28
#define X11_SelectionClear   29
#define X11_SelectionRequest 30
#define X11_SelectionNotify  31
#define X11_ClientMessage    33

#define X11_StructureNotifyMask    (1u << 17)
#define X11_SubstructureNotifyMask (1u << 19)
#define X11_SubstructureRedirectMask (1u << 20)
#define X11_FocusChangeMask        (1u << 21)
#define X11_PropertyChangeMask     (1u << 22)

#define X11_CWX           (1u << 0)
#define X11_CWY           (1u << 1)
#define X11_CWWidth       (1u << 2)
#define X11_CWHeight      (1u << 3)
#define X11_CWBorderWidth (1u << 4)
#define X11_CWStackMode   (1u << 6)

#define X11_IsViewable 2u
#define X11_InputOnly  2u

#define X11_ATOM_ATOM     4u
#define X11_ATOM_CARDINAL 6u
#define X11_ATOM_RESOURCE_MANAGER 23u
#define X11_ATOM_STRING  31u
#define X11_ATOM_WINDOW  33u
#define X11_ATOM_WM_NAME 39u
#define X11_ATOM_WM_NORMAL_HINTS 40u
#define X11_ATOM_WM_TRANSIENT_FOR 68u

#define X11_RBUF_SIZE (256u * 1024u)
#define X11_EVQ_SIZE  256u

typedef struct {
    int32_t  fd;
    bool     broken;
    uint32_t root;
    uint16_t screen_w;
    uint16_t screen_h;
    uint32_t id_base;
    uint32_t id_mask;
    uint32_t id_next;
    uint16_t seq;
    uint8_t  xtest_opcode;
    uint8_t  xres_opcode;
    uint8_t  rbuf[X11_RBUF_SIZE];
    uint32_t rlen;
    uint8_t  evq[X11_EVQ_SIZE][X11_EVENT_SIZE];
    uint32_t ev_head;
    uint32_t ev_tail;
    uint32_t ev_count;

    uint8_t  last_error;
    uint8_t  last_error_major;
    uint16_t last_error_seq;
} x11_conn_t;

int32_t x11_connect(x11_conn_t *c, uint32_t display, uint32_t timeout_ms);
void    x11_disconnect(x11_conn_t *c);

int32_t x11_count_other_clients(x11_conn_t *c);

int32_t x11_pump(x11_conn_t *c);

int32_t x11_next_event(x11_conn_t *c, uint8_t out[X11_EVENT_SIZE]);

int32_t x11_sync(x11_conn_t *c);

bool x11_find_extension(x11_conn_t *c, const char *name, uint8_t *opcode,
                        uint8_t *first_event);

uint32_t x11_create_hidden_window(x11_conn_t *c, uint32_t event_mask);

void x11_watch_selection(x11_conn_t *c, uint8_t xfixes_opcode, uint32_t window,
                         uint32_t selection);
void x11_own_selection(x11_conn_t *c, uint32_t window, uint32_t selection);
void x11_convert_selection(x11_conn_t *c, uint32_t window, uint32_t selection,
                           uint32_t target, uint32_t property, uint32_t time);
void x11_send_selection_notify(x11_conn_t *c, uint32_t requestor, uint32_t selection,
                               uint32_t target, uint32_t property, uint32_t time);

uint8_t *x11_take_property(x11_conn_t *c, uint32_t window, uint32_t property,
                           uint32_t limit, uint32_t *out_type, uint32_t *out_size);
void x11_set_property_bytes(x11_conn_t *c, uint32_t window, uint32_t property,
                            uint32_t type, const uint8_t *data, uint32_t size);

uint32_t x11_intern_atom(x11_conn_t *c, const char *name, bool only_if_exists);

int32_t x11_get_property(x11_conn_t *c, uint32_t window, uint32_t property,
                         uint32_t type, void *out, uint32_t cap,
                         uint32_t *out_type, uint8_t *out_format);

int32_t x11_get_geometry(x11_conn_t *c, uint32_t window, int16_t *x, int16_t *y,
                         uint16_t *w, uint16_t *h, uint16_t *border);
int32_t x11_get_window_attributes(x11_conn_t *c, uint32_t window,
                                  bool *override_redirect, uint8_t *map_state,
                                  uint16_t *window_class);

int32_t x11_query_tree(x11_conn_t *c, uint32_t window, uint32_t *children,
                       uint32_t cap);

void x11_select_input(x11_conn_t *c, uint32_t window, uint32_t event_mask);
void x11_configure_window(x11_conn_t *c, uint32_t window, uint16_t mask,
                          const uint32_t *values, uint32_t count);
void x11_map_window(x11_conn_t *c, uint32_t window);
void x11_set_input_focus(x11_conn_t *c, uint32_t window);
void x11_kill_client(x11_conn_t *c, uint32_t resource);
void x11_change_property32(x11_conn_t *c, uint32_t window, uint32_t property,
                           uint32_t type, const uint32_t *values,
                           uint32_t count);

void x11_send_client_message(x11_conn_t *c, uint32_t window, uint32_t type,
                             const uint32_t data[5]);

void x11_send_configure_notify(x11_conn_t *c, uint32_t window, int16_t x,
                               int16_t y, uint16_t w, uint16_t h);

void x11_change_keyboard_mapping(x11_conn_t *c, uint8_t first_keycode,
                                 const uint32_t *keysyms, uint8_t per_key,
                                 uint8_t keys);
void x11_fake_input(x11_conn_t *c, uint8_t type, uint8_t detail, int16_t x,
                    int16_t y);
