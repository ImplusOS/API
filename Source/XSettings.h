#pragma once

#include <stdint.h>

#include "X11Wire.h"

void xsettings_open(x11_conn_t *c);
void xsettings_publish_dpi(x11_conn_t *c, uint32_t dpi);
