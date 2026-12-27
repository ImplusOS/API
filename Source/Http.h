#pragma once

#include <stdbool.h>
#include <stdint.h>

#define HTTP_URL_MAX        2048u
#define HTTP_LENGTH_UNKNOWN UINT64_MAX

typedef enum {
    HTTP_OK = 0,
    HTTP_BAD_ADDRESS,
    HTTP_NO_HOST,
    HTTP_NO_ANSWER,
    HTTP_NOT_TRUSTED,
    HTTP_NO_SECURITY,
    HTTP_BROKEN,
    HTTP_REFUSED,
    HTTP_STOPPED,
    HTTP_NO_MEMORY,
} http_result_t;

typedef bool (*http_sink_t)(void *context, const uint8_t *data, uint32_t size, uint64_t length);

bool http_url_valid(const char *url);
void http_file_name(const char *url, char *out, uint32_t capacity);
http_result_t http_get(const char *url, http_sink_t sink, void *context, int *status);
