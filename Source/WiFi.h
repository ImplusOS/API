#pragma once

#include <stdbool.h>
#include <stdint.h>

#define WIFI_SSID_MAX 32u

#define WIFI_DETAIL_MAX 63u

typedef enum {
    WIFI_SECURITY_UNKNOWN = 0,
    WIFI_SECURITY_OPEN,
    WIFI_SECURITY_WPA_PSK,
} wifi_security_t;

typedef struct __attribute__((packed)) {
    char ssid[WIFI_SSID_MAX + 1u];
    uint8_t bssid[6];
    int8_t  rssi_dbm;
    uint32_t security;
} wifi_scan_result_t;

typedef enum {
    WIFI_STATE_NO_ADAPTER = 0,
    WIFI_STATE_ADAPTER_ATTACHED,
    WIFI_STATE_FIRMWARE_LOADING,
    WIFI_STATE_FIRMWARE_FAILED,
    WIFI_STATE_READY,
    WIFI_STATE_SCANNING,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_ASSOCIATED,
    WIFI_STATE_CONNECT_FAILED,
} wifi_state_t;

typedef struct __attribute__((packed)) {
    uint32_t state;
    char ssid[WIFI_SSID_MAX + 1u];
    uint8_t mac[6];
    char detail[WIFI_DETAIL_MAX + 1u];
} wifi_status_t;

#define WIFI_MAX_SCAN_RESULTS 24u

bool wifi_scan_start(void);

uint32_t wifi_get_scan_results(wifi_scan_result_t *out, uint32_t max_count);

bool wifi_connect(const char *ssid, const char *psk);
void wifi_disconnect(void);
void wifi_get_status(wifi_status_t *out_status);

uint32_t net_get_dhcp_dns_server(void);
