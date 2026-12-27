#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TLS_ROOTS_PATH "/etc/ssl/certs/ca-certificates.crt"

typedef enum {
    TLS_OK = 0,
    TLS_NO_MEMORY,
    TLS_NO_ROOTS,
    TLS_NOT_TRUSTED,
    TLS_FAILED,
    TLS_TIMED_OUT,
} tls_result_t;

typedef struct tls_connection tls_connection_t;

tls_connection_t *tls_open(int socket, const char *host, uint32_t timeout_ms, tls_result_t *result);
int32_t tls_read(tls_connection_t *c, void *buffer, uint32_t size);
int32_t tls_write(tls_connection_t *c, const void *data, uint32_t size);
void tls_close(tls_connection_t *c);
