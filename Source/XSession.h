#pragma once

#include <stdint.h>

#include "Window.h"

typedef struct {
    int32_t  xorg_pid;
    uint32_t display;
    uint32_t width;
    uint32_t height;
    int      ready;

    uint32_t windowless_max_ms;
} xsession_t;

int32_t xsession_open(xsession_t *session, const char *title,
                      uint32_t width, uint32_t height);

int32_t xsession_run_env(xsession_t *session, const char *path, const char *args,
                         const char *const *extra_envp);

int32_t xsession_run(xsession_t *session, const char *path, const char *args);

void xsession_close(xsession_t *session);
