#include "XSettings.h"

#include <stdio.h>
#include <string.h>

#define DPI_NAME          "Xft/DPI"
#define DPI_UNIT          1024u
#define HEADER_SIZE       12u
#define ENTRY_HEADER_SIZE 4u
#define TYPE_INTEGER      0u

static struct {
    uint32_t window;
    uint32_t property;
    uint32_t serial;
} g;

static void put_u16(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *out, uint32_t value)
{
    put_u16(out, value);
    put_u16(out + 2, value >> 16);
}

void xsettings_open(x11_conn_t *c)
{
    memset(&g, 0, sizeof(g));
    g.window = x11_create_hidden_window(c, 0u);
    g.property = x11_intern_atom(c, "_XSETTINGS_SETTINGS", false);
    x11_own_selection(c, g.window, x11_intern_atom(c, "_XSETTINGS_S0", false));
}

static void publish_property(x11_conn_t *c, uint32_t dpi)
{
    const uint32_t name_length = (uint32_t)sizeof(DPI_NAME) - 1u;
    const uint32_t name_space = (name_length + 3u) & ~3u;
    uint8_t data[64];
    memset(data, 0, sizeof(data));
    ++g.serial;
    put_u32(data + 4, g.serial);
    put_u32(data + 8, 1u);
    uint8_t *entry = data + HEADER_SIZE;
    entry[0] = TYPE_INTEGER;
    put_u16(entry + 2, name_length);
    memcpy(entry + ENTRY_HEADER_SIZE, DPI_NAME, name_length);
    uint8_t *value = entry + ENTRY_HEADER_SIZE + name_space;
    put_u32(value, g.serial);
    put_u32(value + 4, dpi * DPI_UNIT);
    x11_set_property_bytes(c, g.window, g.property, g.property, data,
                           (uint32_t)(value + 8 - data));
}

void xsettings_publish_dpi(x11_conn_t *c, uint32_t dpi)
{
    char text[32];
    const int n = snprintf(text, sizeof(text), "Xft.dpi:\t%u\n", (unsigned)dpi);
    x11_set_property_bytes(c, c->root, X11_ATOM_RESOURCE_MANAGER, X11_ATOM_STRING,
                           (const uint8_t *)text, (uint32_t)n);
    publish_property(c, dpi);
}
