#include "Http.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "Tls.h"

#define TIMEOUT_MS     30000u
#define REDIRECT_LIMIT 10u
#define LINE_LIMIT     8192u
#define HEADER_LIMIT   200u
#define HOST_LIMIT     256u
#define BUFFER_SIZE    (64u * 1024u)

typedef struct {
    bool        secure;
    char        host[HOST_LIMIT];
    char        port[6];
    const char *path;
} address_t;

typedef struct {
    int               socket;
    tls_connection_t *tls;
    uint8_t          *buffer;
    uint32_t          at, held;
    bool              ended, failed;
} stream_t;

typedef struct {
    int      status;
    bool     chunked;
    bool     has_length;
    uint64_t length;
    char     location[HTTP_URL_MAX];
} answer_t;

static bool plain_text(const char *text)
{
    for (; *text != '\0'; ++text) {
        if ((unsigned char)*text <= ' ' || (unsigned char)*text == 0x7Fu) return false;
    }
    return true;
}

static bool split(const char *url, address_t *out)
{
    memset(out, 0, sizeof(*out));
    if (strlen(url) >= HTTP_URL_MAX || !plain_text(url)) return false;
    if (strncasecmp(url, "https://", 8u) == 0) {
        out->secure = true;
        url += 8;
    } else if (strncasecmp(url, "http://", 7u) == 0) {
        url += 7;
    } else {
        return false;
    }
    const size_t whole = strcspn(url, "/?#");
    const size_t length = strcspn(url, ":/?#");
    if (length == 0u || length >= sizeof(out->host) || memchr(url, '@', whole) != NULL) return false;
    memcpy(out->host, url, length);
    for (const char *c = out->host; *c != '\0'; ++c) {
        if (!isalnum((unsigned char)*c) && *c != '-' && *c != '.' && *c != '_') return false;
    }
    snprintf(out->port, sizeof(out->port), "%s", out->secure ? "443" : "80");
    if (url[length] == ':') {
        const size_t digits = whole - length - 1u;
        if (digits == 0u || digits >= sizeof(out->port)) return false;
        memcpy(out->port, url + length + 1u, digits);
        out->port[digits] = '\0';
        const unsigned long port = strtoul(out->port, NULL, 10);
        if (strspn(out->port, "0123456789") != digits || port == 0u || port > 65535u) return false;
    }
    out->path = url + whole;
    return true;
}

bool http_url_valid(const char *url)
{
    address_t address;
    return split(url, &address);
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static uint32_t utf8_length(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    const uint32_t size = s[0] < 0x80u ? 1u
                        : s[0] >= 0xC2u && s[0] < 0xE0u ? 2u
                        : s[0] >= 0xE0u && s[0] < 0xF0u ? 3u
                        : s[0] >= 0xF0u && s[0] < 0xF5u ? 4u : 0u;
    for (uint32_t i = 1u; i < size; ++i) {
        if ((s[i] & 0xC0u) != 0x80u) return 0u;
    }
    return size;
}

void http_file_name(const char *url, char *out, uint32_t capacity)
{
    address_t address;
    char name[HTTP_URL_MAX] = "";
    uint32_t n = 0u, o = 0u;
    if (split(url, &address)) {
        const size_t end = strcspn(address.path, "?#");
        size_t start = end;
        while (start > 0u && address.path[start - 1u] != '/') --start;
        for (size_t i = start; i < end; ++i) {
            char c = address.path[i];
            if (c == '%' && i + 2u < end && hex_value(address.path[i + 1u]) >= 0 &&
                hex_value(address.path[i + 2u]) >= 0) {
                c = (char)(hex_value(address.path[i + 1u]) * 16 + hex_value(address.path[i + 2u]));
                i += 2u;
            }
            if (c != '\0') name[n++] = c;
        }
        name[n] = '\0';
    }
    for (uint32_t i = 0u; i < n;) {
        const uint32_t size = utf8_length(&name[i]);
        const bool bad = size == 0u || (size == 1u && ((unsigned char)name[i] < ' ' ||
                         name[i] == 0x7F || strchr("/\\:*?\"<>|", name[i]) != NULL));
        if (o + (bad ? 1u : size) >= capacity) break;
        if (bad) {
            out[o++] = '_';
            i += size == 0u ? 1u : size;
        } else {
            memcpy(&out[o], &name[i], size);
            o += size;
            i += size;
        }
    }
    while (o > 0u && (out[o - 1u] == '.' || out[o - 1u] == ' ')) --o;
    out[o] = '\0';
    if (out[0] == '.') out[0] = '_';
    if (o == 0u) snprintf(out, capacity, "%s", "download.html");
}

static int connect_one(const struct addrinfo *a)
{
    const int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd < 0) return -1;
    if (connect(fd, a->ai_addr, a->ai_addrlen) == 0 &&
        fcntl(fd, F_SETFL, O_NONBLOCK) == 0) {
        return fd;
    }
    (void)close(fd);
    return -1;
}

static http_result_t stream_open(stream_t *s, const address_t *to)
{
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = NULL;
    s->socket = -1;
    s->buffer = malloc(BUFFER_SIZE);
    if (s->buffer == NULL) return HTTP_NO_MEMORY;
    if (getaddrinfo(to->host, to->port, &hints, &found) != 0 || found == NULL) return HTTP_NO_HOST;
    for (const struct addrinfo *a = found; a != NULL && s->socket < 0; a = a->ai_next) {
        s->socket = connect_one(a);
    }
    freeaddrinfo(found);
    if (s->socket < 0) return HTTP_NO_ANSWER;
    if (!to->secure) return HTTP_OK;
    tls_result_t why;
    s->tls = tls_open(s->socket, to->host, TIMEOUT_MS, &why);
    return why == TLS_OK ? HTTP_OK
         : why == TLS_NOT_TRUSTED ? HTTP_NOT_TRUSTED
         : why == TLS_TIMED_OUT ? HTTP_NO_ANSWER
         : why == TLS_NO_MEMORY ? HTTP_NO_MEMORY : HTTP_NO_SECURITY;
}

static void stream_close(stream_t *s)
{
    tls_close(s->tls);
    if (s->socket >= 0) (void)close(s->socket);
    free(s->buffer);
}

static bool ready(const stream_t *s, short events)
{
    struct pollfd p = {.fd = s->socket, .events = events, .revents = 0};
    return poll(&p, 1u, (int)TIMEOUT_MS) > 0;
}

static bool send_all(stream_t *s, const char *data, size_t size)
{
    while (size != 0u) {
        const ssize_t sent = s->tls != NULL ? tls_write(s->tls, data, (uint32_t)size)
                                            : send(s->socket, data, size, 0);
        if (sent > 0) {
            data += sent;
            size -= (size_t)sent;
        } else if (s->tls != NULL || (errno != EAGAIN && errno != EINTR) || !ready(s, POLLOUT)) {
            return false;
        }
    }
    return true;
}

static bool refill(stream_t *s)
{
    while (!s->ended && !s->failed) {
        const ssize_t got = s->tls != NULL ? tls_read(s->tls, s->buffer, BUFFER_SIZE)
                                           : recv(s->socket, s->buffer, BUFFER_SIZE, 0);
        if (got > 0) {
            s->at = 0u;
            s->held = (uint32_t)got;
            return true;
        }
        if (got == 0) s->ended = true;
        else if (s->tls != NULL || (errno != EAGAIN && errno != EINTR) || !ready(s, POLLIN)) s->failed = true;
    }
    return false;
}

static bool read_line(stream_t *s, char *line)
{
    uint32_t n = 0u;
    for (;;) {
        if (s->at == s->held && !refill(s)) return false;
        const char c = (char)s->buffer[s->at++];
        if (c == '\n') break;
        if (c == '\0' || n + 1u >= LINE_LIMIT) return false;
        line[n++] = c;
    }
    if (n != 0u && line[n - 1u] == '\r') --n;
    line[n] = '\0';
    return true;
}

static bool read_number(const char *text, uint32_t base, uint64_t *out)
{
    uint64_t value = 0u;
    uint32_t digits = 0u;
    for (; hex_value(*text) >= 0 && (uint32_t)hex_value(*text) < base; ++text, ++digits) {
        if (value > (UINT64_MAX - 15u) / base) return false;
        value = value * base + (uint32_t)hex_value(*text);
    }
    while (*text == ' ' || *text == '\t') ++text;
    *out = value;
    return digits != 0u && (*text == '\0' || (base == 16u && *text == ';'));
}

static bool take_header(char *line, answer_t *answer)
{
    char *value = strchr(line, ':');
    if (value == NULL) return false;
    *value++ = '\0';
    while (*value == ' ' || *value == '\t') ++value;
    for (size_t n = strlen(value); n != 0u && (value[n - 1u] == ' ' || value[n - 1u] == '\t');) {
        value[--n] = '\0';
    }
    if (strcasecmp(line, "Content-Length") == 0) {
        uint64_t length;
        if (!read_number(value, 10u, &length) || (answer->has_length && length != answer->length)) return false;
        answer->has_length = true;
        answer->length = length;
    } else if (strcasecmp(line, "Transfer-Encoding") == 0) {
        if (strcasecmp(value, "chunked") != 0) return false;
        answer->chunked = true;
    } else if (strcasecmp(line, "Content-Encoding") == 0) {
        return strcasecmp(value, "identity") == 0;
    } else if (strcasecmp(line, "Location") == 0) {
        if (strlen(value) >= sizeof(answer->location)) return false;
        snprintf(answer->location, sizeof(answer->location), "%s", value);
    }
    return true;
}

static bool read_answer(stream_t *s, char *line, answer_t *answer)
{
    do {
        memset(answer, 0, sizeof(*answer));
        if (!read_line(s, line) || strncmp(line, "HTTP/1.", 7u) != 0 || strlen(line) < 12u ||
            line[8] != ' ' || strspn(line + 9, "0123456789") != 3u) {
            return false;
        }
        answer->status = atoi(line + 9);
        uint32_t count = 0u;
        for (;;) {
            if (!read_line(s, line) || ++count > HEADER_LIMIT) return false;
            if (line[0] == '\0') break;
            if (!take_header(line, answer)) return false;
        }
    } while (answer->status >= 100 && answer->status < 200);
    return true;
}

static http_result_t pass_on(stream_t *s, uint64_t size, uint64_t length,
                             http_sink_t sink, void *context)
{
    while (size != 0u) {
        if (s->at == s->held && !refill(s)) {
            return size == HTTP_LENGTH_UNKNOWN && s->ended ? HTTP_OK : HTTP_BROKEN;
        }
        uint32_t piece = s->held - s->at;
        if (piece > size) piece = (uint32_t)size;
        if (!sink(context, s->buffer + s->at, piece, length)) return HTTP_STOPPED;
        s->at += piece;
        if (size != HTTP_LENGTH_UNKNOWN) size -= piece;
    }
    return HTTP_OK;
}

static http_result_t read_chunks(stream_t *s, char *line, http_sink_t sink, void *context)
{
    for (;;) {
        uint64_t size;
        if (!read_line(s, line) || !read_number(line, 16u, &size)) return HTTP_BROKEN;
        if (size == 0u) return HTTP_OK;
        const http_result_t result = pass_on(s, size, HTTP_LENGTH_UNKNOWN, sink, context);
        if (result != HTTP_OK) return result;
        if (!read_line(s, line) || line[0] != '\0') return HTTP_BROKEN;
    }
}

static http_result_t ask(stream_t *s, const address_t *to, char *line, answer_t *answer)
{
    const http_result_t opened = stream_open(s, to);
    if (opened != HTTP_OK) return opened;
    const bool usual = strcmp(to->port, to->secure ? "443" : "80") == 0;
    const int n = snprintf(line, LINE_LIMIT,
                           "GET %s%.*s HTTP/1.1\r\nHost: %s%s%s\r\nUser-Agent: ImplusOS\r\n"
                           "Accept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
                           to->path[0] == '/' ? "" : "/", (int)strcspn(to->path, "#"), to->path,
                           to->host, usual ? "" : ":", usual ? "" : to->port);
    if (n <= 0 || (uint32_t)n >= LINE_LIMIT) return HTTP_BAD_ADDRESS;
    return send_all(s, line, (size_t)n) && read_answer(s, line, answer) ? HTTP_OK : HTTP_BROKEN;
}

static bool follow(const address_t *from, const char *location, char *url)
{
    char next[HTTP_URL_MAX];
    const char *scheme = from->secure ? "https" : "http";
    int n;
    if (strstr(location, "://") != NULL && strcspn(location, ":") < strcspn(location, "/?#")) {
        n = snprintf(next, sizeof(next), "%s", location);
    } else if (strncmp(location, "//", 2u) == 0) {
        n = snprintf(next, sizeof(next), "%s:%s", scheme, location);
    } else {
        size_t keep = 0u;
        if (location[0] != '/') {
            keep = strcspn(from->path, "?#");
            while (location[0] != '?' && keep > 0u && from->path[keep - 1u] != '/') --keep;
        }
        n = snprintf(next, sizeof(next), "%s://%s:%s%.*s%s%s", scheme, from->host, from->port,
                     (int)keep, from->path,
                     keep == 0u && location[0] != '/' ? "/" : "", location);
    }
    address_t to;
    if (location[0] == '\0' || n <= 0 || (size_t)n >= sizeof(next) || !split(next, &to) ||
        (from->secure && !to.secure)) {
        return false;
    }
    memcpy(url, next, (size_t)n + 1u);
    return true;
}

http_result_t http_get(const char *url, http_sink_t sink, void *context, int *status)
{
    char *here = malloc(HTTP_URL_MAX);
    char *line = malloc(LINE_LIMIT);
    answer_t *answer = malloc(sizeof(*answer));
    http_result_t result = HTTP_NO_MEMORY;
    *status = 0;
    if (here != NULL && line != NULL && answer != NULL) {
        result = http_url_valid(url) ? HTTP_OK : HTTP_BAD_ADDRESS;
        if (result == HTTP_OK) snprintf(here, HTTP_URL_MAX, "%s", url);
    }
    for (uint32_t turn = 0u; result == HTTP_OK; ++turn) {
        address_t to;
        stream_t s = {.socket = -1};
        (void)split(here, &to);
        result = ask(&s, &to, line, answer);
        bool again = false;
        if (result == HTTP_OK) {
            *status = answer->status;
            const bool moved = answer->status == 301 || answer->status == 302 ||
                               answer->status == 303 || answer->status == 307 || answer->status == 308;
            if (moved) {
                again = turn < REDIRECT_LIMIT && follow(&to, answer->location, here);
                if (!again) result = HTTP_REFUSED;
            } else if (answer->status != 200) {
                result = HTTP_REFUSED;
            } else if (answer->chunked) {
                result = read_chunks(&s, line, sink, context);
            } else {
                const uint64_t size = answer->has_length ? answer->length : HTTP_LENGTH_UNKNOWN;
                result = pass_on(&s, size, size, sink, context);
            }
        }
        stream_close(&s);
        if (!again) break;
    }
    free(here);
    free(line);
    free(answer);
    return result;
}
