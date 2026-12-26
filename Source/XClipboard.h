#pragma once

#include "X11Wire.h"

void xclipboard_open(x11_conn_t *c);
bool xclipboard_event(x11_conn_t *c, const uint8_t *event);
void xclipboard_poll(x11_conn_t *c, uint64_t now_ms);
void xclipboard_close(void);
