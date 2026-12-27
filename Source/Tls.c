#include "Tls.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "mbedtls/platform.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#define ROOTS_LIMIT (4u * 1024u * 1024u)

struct tls_connection {
    int                 socket;
    uint32_t            timeout_ms;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config  config;
    mbedtls_x509_crt    roots;
};

int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags, size_t *estimate_bits,
                                 unsigned char *output, size_t output_size)
{
    size_t done = 0u;
    if (flags != 0) return PSA_ERROR_NOT_SUPPORTED;
    while (done < output_size) {
        const ssize_t got = getrandom(output + done, output_size - done, 0u);
        if (got <= 0) return PSA_ERROR_INSUFFICIENT_ENTROPY;
        done += (size_t)got;
    }
    *estimate_bits = output_size * 8u;
    return 0;
}

mbedtls_ms_time_t mbedtls_ms_time(void)
{
    struct timespec now = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (mbedtls_ms_time_t)now.tv_sec * 1000 + (mbedtls_ms_time_t)(now.tv_nsec / 1000000);
}

struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *when, struct tm *out)
{
    return gmtime_r(when, out);
}

static int wait_for(const tls_connection_t *c, short events)
{
    struct pollfd p = {.fd = c->socket, .events = events, .revents = 0};
    const int ready = poll(&p, 1u, (int)c->timeout_ms);
    if (ready == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
    return ready > 0 ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int put(void *context, const unsigned char *data, size_t size)
{
    const tls_connection_t *c = context;
    for (;;) {
        const ssize_t sent = send(c->socket, data, size, 0);
        if (sent > 0) return (int)sent;
        if (sent < 0 && errno != EAGAIN && errno != EINTR) return MBEDTLS_ERR_SSL_CONN_EOF;
        const int waited = wait_for(c, POLLOUT);
        if (waited != 0) return waited;
    }
}

static int get(void *context, unsigned char *data, size_t size)
{
    const tls_connection_t *c = context;
    for (;;) {
        const ssize_t got = recv(c->socket, data, size, 0);
        if (got >= 0) return (int)got;
        if (errno != EAGAIN && errno != EINTR) return MBEDTLS_ERR_SSL_CONN_EOF;
        const int waited = wait_for(c, POLLIN);
        if (waited != 0) return waited;
    }
}

static bool load_roots(mbedtls_x509_crt *roots)
{
    const int fd = open(TLS_ROOTS_PATH, O_RDONLY);
    if (fd < 0) return false;
    const off_t size = lseek(fd, 0, SEEK_END);
    unsigned char *text = NULL;
    size_t done = 0u;
    if (size > 0 && size <= (off_t)ROOTS_LIMIT && lseek(fd, 0, SEEK_SET) == 0) {
        text = malloc((size_t)size + 1u);
    }
    while (text != NULL && done < (size_t)size) {
        const ssize_t got = read(fd, text + done, (size_t)size - done);
        if (got <= 0) break;
        done += (size_t)got;
    }
    (void)close(fd);
    bool good = text != NULL && done == (size_t)size;
    if (good) {
        text[done] = '\0';
        good = mbedtls_x509_crt_parse(roots, text, done + 1u) >= 0 && roots->raw.p != NULL;
    }
    free(text);
    return good;
}

static tls_result_t handshake(tls_connection_t *c)
{
    int rc;
    do {
        rc = mbedtls_ssl_handshake(&c->ssl);
    } while (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE);
    if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) return TLS_NOT_TRUSTED;
    if (rc == MBEDTLS_ERR_SSL_TIMEOUT) return TLS_TIMED_OUT;
    if (rc != 0) return TLS_FAILED;
    return mbedtls_ssl_get_verify_result(&c->ssl) == 0u ? TLS_OK : TLS_NOT_TRUSTED;
}

tls_connection_t *tls_open(int socket, const char *host, uint32_t timeout_ms, tls_result_t *result)
{
    tls_connection_t *c = calloc(1u, sizeof(*c));
    *result = TLS_NO_MEMORY;
    if (c == NULL) return NULL;
    c->socket = socket;
    c->timeout_ms = timeout_ms;
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_config_init(&c->config);
    mbedtls_x509_crt_init(&c->roots);
    if (psa_crypto_init() != PSA_SUCCESS) {
        *result = TLS_FAILED;
    } else if (!load_roots(&c->roots)) {
        *result = TLS_NO_ROOTS;
    } else if (mbedtls_ssl_config_defaults(&c->config, MBEDTLS_SSL_IS_CLIENT,
                                           MBEDTLS_SSL_TRANSPORT_STREAM,
                                           MBEDTLS_SSL_PRESET_DEFAULT) == 0) {
        mbedtls_ssl_conf_authmode(&c->config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&c->config, &c->roots, NULL);
        if (mbedtls_ssl_setup(&c->ssl, &c->config) == 0 &&
            mbedtls_ssl_set_hostname(&c->ssl, host) == 0) {
            mbedtls_ssl_set_bio(&c->ssl, c, put, get, NULL);
            *result = handshake(c);
        }
    }
    if (*result == TLS_OK) return c;
    c->socket = -1;
    tls_close(c);
    return NULL;
}

int32_t tls_read(tls_connection_t *c, void *buffer, uint32_t size)
{
    for (;;) {
        const int got = mbedtls_ssl_read(&c->ssl, buffer, size);
        if (got == MBEDTLS_ERR_SSL_WANT_READ || got == MBEDTLS_ERR_SSL_WANT_WRITE ||
            got == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
            continue;
        }
        if (got == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
        return got > 0 ? got : -1;
    }
}

int32_t tls_write(tls_connection_t *c, const void *data, uint32_t size)
{
    for (;;) {
        const int sent = mbedtls_ssl_write(&c->ssl, data, size);
        if (sent == MBEDTLS_ERR_SSL_WANT_READ || sent == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        return sent > 0 ? sent : -1;
    }
}

void tls_close(tls_connection_t *c)
{
    if (c == NULL) return;
    if (c->socket >= 0) (void)mbedtls_ssl_close_notify(&c->ssl);
    mbedtls_ssl_free(&c->ssl);
    mbedtls_ssl_config_free(&c->config);
    mbedtls_x509_crt_free(&c->roots);
    free(c);
}
