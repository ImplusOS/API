#pragma once

#include <stdint.h>
#include <stdbool.h>

bool udp_send(uint32_t dst_ipv4_addr,
              uint16_t src_port,
              uint16_t dst_port,
              const void *payload,
              uint16_t payload_len);

int32_t udp_bind_port(uint16_t port);
int32_t udp_unbind_port(uint16_t port);
int32_t udp_recv(uint16_t port, void *buf, uint32_t buf_len);

/* udp_send() with the source address named: 0 (0.0.0.0, only towards the
 * limited broadcast 255.255.255.255 -- a DHCP client without a lease) or the
 * configured address. */
bool udp_send_from(uint32_t src_ipv4_addr,
                   uint32_t dst_ipv4_addr,
                   uint16_t src_port,
                   uint16_t dst_port,
                   const void *payload,
                   uint16_t payload_len);

/* The active NIC (Kernel/Source/Network/network_main.h's
 * network_link_info_t). Addresses in host byte order. */
typedef struct {
    uint32_t generation; /* bumped on every link-up transition */
    uint8_t  up;         /* the NIC has link (Wi-Fi: associated, keys in) */
    uint8_t  mac[6];
    uint8_t  reserved;
    uint32_t ipv4;
    uint32_t netmask;
    uint32_t gateway;
} net_link_info_t;
_Static_assert(sizeof(net_link_info_t) == 24u,
               "net_link_info_t must match the kernel's network_link_info_t");

/* 0, or a negative status when there is no network stack. */
int32_t net_get_link(net_link_info_t *out);
/* Set the IPv4 address, netmask and gateway (host byte order). 0 or < 0. */
int32_t net_set_ipv4(uint32_t address, uint32_t netmask, uint32_t gateway);

/* The DHCP lease com.ImplusOS.dhcpclient holds, as it records it in
 * NET_DHCP_LEASE_PATH (one "key=a.b.c.d" per line: address, netmask,
 * gateway, dns, server). */
#define NET_DHCP_LEASE_PATH "/run/dhcp/lease"

#define TCP_STATE_LISTEN        1
#define TCP_STATE_SYN_SENT      2
#define TCP_STATE_SYN_RECEIVED  3
#define TCP_STATE_ESTABLISHED   4
#define TCP_STATE_FIN_WAIT_1    5
#define TCP_STATE_FIN_WAIT_2    6
#define TCP_STATE_CLOSE_WAIT    7
#define TCP_STATE_CLOSING       8
#define TCP_STATE_LAST_ACK      9
#define TCP_STATE_TIME_WAIT     10

int32_t tcp_connect(uint32_t remote_ip, uint16_t remote_port, uint16_t local_port);
int32_t tcp_listen(uint16_t port);
int32_t tcp_accept(int32_t listen_conn_id);
int32_t tcp_send(int32_t conn_id, const void *data, uint16_t len);
int32_t tcp_recv(int32_t conn_id, void *buf, uint16_t buf_len);
int32_t tcp_close(int32_t conn_id);
int32_t tcp_get_state(int32_t conn_id);