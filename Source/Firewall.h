#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FIREWALL_RULES_MAX    64u
#define FIREWALL_ADDRESS_BYTES 16u
#define FIREWALL_TCP          6u
#define FIREWALL_UDP          17u
#define FIREWALL_NAME_BYTES   16u
#define FIREWALL_FILE         "/home/.firewall.conf"

typedef struct {
    uint8_t  allow;
    uint8_t  outgoing;
    uint8_t  protocol;
    uint8_t  prefix;
    uint16_t first_port;
    uint16_t last_port;
    uint8_t  address[FIREWALL_ADDRESS_BYTES];
} firewall_rule_t;

typedef struct {
    uint32_t enabled;
    uint32_t rule_count;
    uint64_t blocked;
    firewall_rule_t rules[FIREWALL_RULES_MAX];
    char     shared[FIREWALL_NAME_BYTES];
} firewall_state_t;
_Static_assert(sizeof(firewall_state_t) == 1568u, "firewall_state_t must match the kernel's");

int32_t firewall_get(firewall_state_t *out);
int32_t firewall_set(const firewall_state_t *state);

bool firewall_load(firewall_state_t *out);
bool firewall_save(const firewall_state_t *state);
bool firewall_apply_saved(void);

bool firewall_is_plain_port(const firewall_rule_t *rule);
bool firewall_allow_port(firewall_state_t *state, uint8_t protocol, uint16_t port);
bool firewall_forget_port(firewall_state_t *state, uint8_t protocol, uint16_t port);
