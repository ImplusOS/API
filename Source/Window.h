#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "Input.h"

typedef uint32_t window_id_t;

window_id_t window_create(uint32_t width, uint32_t height, const char *title);
window_id_t window_create_ex(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                             uint32_t bg_color, const char *title);
void window_destroy(window_id_t wid);
void window_set_rect(window_id_t wid, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void window_show(window_id_t wid);
void window_raise(window_id_t wid);
void window_set_focus(window_id_t wid);
int32_t window_get_rect(window_id_t wid, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);

int32_t window_get_content_rect(window_id_t wid, uint32_t *x, uint32_t *y,
                                uint32_t *w, uint32_t *h);
int32_t window_subscribe_keyboard(window_id_t wid);
int32_t window_subscribe_mouse(window_id_t wid);

void window_set_system(window_id_t wid, bool is_system);

int32_t window_set_title(window_id_t wid, const char *title);
int32_t window_set_surface_opaque(window_id_t wid, bool opaque);
int32_t window_get_wm_pid(void);

#define DESKTOP_NONE (-1)

int32_t desktop_show(int32_t pid);
int32_t desktop_shown(void);
void display_release_framebuffer(void);
int32_t window_register_service(void);

int32_t window_input_keyboard_poll(input_keyboard_event_t *out);
int32_t window_input_mouse_poll(input_mouse_event_t *out);
int32_t window_input_keyboard_poll_from(input_keyboard_event_t *out,
                                        window_id_t *out_wid);
int32_t window_input_text_poll(char *out, uint32_t capacity,
                               window_id_t *out_wid);

bool window_settings_changed(void);

void window_set_text_cursor(window_id_t wid, int32_t x, int32_t y,
                            uint32_t height);
int32_t window_input_mouse_poll_from(input_mouse_event_t *out,
                                     window_id_t *out_wid);

uint32_t *window_get_backing_store(window_id_t wid, uint32_t *out_w, uint32_t *out_h);
void window_damage(window_id_t wid, uint32_t x, uint32_t y, uint32_t w, uint32_t h);

int32_t window_poll_resize(window_id_t wid, uint32_t *out_w, uint32_t *out_h);

#define WINDOW_PARENT_MODAL      0x1u
#define WINDOW_PARENT_FIXED_SIZE 0x2u
int32_t window_set_parent(window_id_t wid, window_id_t parent, uint32_t flags);

int32_t window_set_close_policy(window_id_t wid, bool owner_handles);

int32_t window_poll_close(window_id_t *out_wid);

void window_show_notification(const char *title, const char *message);
