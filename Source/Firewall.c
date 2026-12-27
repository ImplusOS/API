#include "Firewall.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include "File.h"

#define FILE_BYTES_MAX (FIREWALL_RULES_MAX * 96u + 64u)
#define LINE_MAX_      96u
#define WORDS_MAX      6u
#define PORT_LAST      65535u
#define MAPPED_BITS    96u

static bool parse_ports(const char *text, firewall_rule_t *rule)
{
    if (strcmp(text, "any") == 0) {
        rule->first_port = 0u;
        rule->last_port = PORT_LAST;
        return true;
    }
    char *end = NULL;
    const unsigned long first = strtoul(text, &end, 10);
    unsigned long last = first;
    if (end == text) return false;
    if (*end == '-') {
        const char *second = end + 1;
        last = strtoul(second, &end, 10);
        if (end == second) return false;
    }
    if (*end != '\0' || first > last || last > PORT_LAST) return false;
    rule->first_port = (uint16_t)first;
    rule->last_port = (uint16_t)last;
    return true;
}

static bool parse_address(char *text, firewall_rule_t *rule)
{
    char *slash = strchr(text, '/');
    if (slash != NULL) *slash = '\0';
    const bool v6 = strchr(text, ':') != NULL;
    unsigned long bits = v6 ? 128u : 32u;
    if (slash != NULL) {
        char *end = NULL;
        const unsigned long given = strtoul(slash + 1, &end, 10);
        if (end == slash + 1 || *end != '\0' || given > bits) return false;
        bits = given;
    }
    if (v6) {
        rule->prefix = (uint8_t)bits;
        return inet_pton(AF_INET6, text, rule->address) == 1;
    }
    rule->prefix = (uint8_t)(bits + MAPPED_BITS);
    rule->address[10] = 0xFFu;
    rule->address[11] = 0xFFu;
    return inet_pton(AF_INET, text, rule->address + 12) == 1;
}

static uint32_t split(char *line, char *words[WORDS_MAX])
{
    uint32_t count = 0u;
    char *p = line;
    while (count < WORDS_MAX) {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0' || *p == '#') break;
        words[count++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') ++p;
        if (*p != '\0') *p++ = '\0';
    }
    return count;
}

static bool parse_rule(char *words[WORDS_MAX], uint32_t count, firewall_rule_t *rule)
{
    memset(rule, 0, sizeof(*rule));
    if (count != 4u && count != 6u) return false;
    rule->allow = strcmp(words[0], "allow") == 0 ? 1u : 0u;
    rule->outgoing = strcmp(words[1], "out") == 0 ? 1u : 0u;
    rule->protocol = strcmp(words[2], "tcp") == 0 ? FIREWALL_TCP
                     : strcmp(words[2], "udp") == 0 ? FIREWALL_UDP : 0u;
    if ((rule->allow == 0u && strcmp(words[0], "deny") != 0) ||
        (rule->outgoing == 0u && strcmp(words[1], "in") != 0) ||
        (rule->protocol == 0u && strcmp(words[2], "any") != 0) ||
        !parse_ports(words[3], rule)) return false;
    if (count == 4u) return true;
    return strcmp(words[4], rule->outgoing != 0u ? "to" : "from") == 0 &&
           parse_address(words[5], rule);
}

bool firewall_load(firewall_state_t *out)
{
    memset(out, 0, sizeof(*out));
    out->enabled = 1u;
    const int32_t fd = file_open(FIREWALL_FILE, 0u);
    if (fd < 0) return true;
    char *text = malloc(FILE_BYTES_MAX);
    const int64_t size = text != NULL ? file_read(fd, text, FILE_BYTES_MAX - 1u) : -1;
    file_close(fd);
    bool good = size >= 0;
    if (good) text[size] = '\0';
    for (char *line = text; good && line != NULL && *line != '\0';) {
        char *end = strchr(line, '\n');
        if (end != NULL) *end = '\0';
        char *words[WORDS_MAX];
        const uint32_t count = split(line, words);
        if (count == 2u && strcmp(words[0], "enabled") == 0) {
            out->enabled = strcmp(words[1], "no") != 0 ? 1u : 0u;
        } else if (count == 2u && strcmp(words[0], "share") == 0) {
            good = strlen(words[1]) < sizeof(out->shared);
            if (good) strcpy(out->shared, words[1]);
        } else if (count != 0u) {
            good = out->rule_count < FIREWALL_RULES_MAX &&
                   parse_rule(words, count, &out->rules[out->rule_count]);
            if (good) ++out->rule_count;
        }
        line = end != NULL ? end + 1 : NULL;
    }
    free(text);
    return good;
}

static int describe_rule(const firewall_rule_t *rule, char *out, size_t cap)
{
    char ports[16];
    char address[INET6_ADDRSTRLEN] = "";
    char where[INET6_ADDRSTRLEN + 16u] = "";
    if (rule->first_port == 0u && rule->last_port == PORT_LAST) {
        snprintf(ports, sizeof(ports), "any");
    } else if (rule->first_port == rule->last_port) {
        snprintf(ports, sizeof(ports), "%u", (unsigned)rule->first_port);
    } else {
        snprintf(ports, sizeof(ports), "%u-%u", (unsigned)rule->first_port,
                 (unsigned)rule->last_port);
    }
    const bool v4 = rule->prefix >= MAPPED_BITS && rule->address[10] == 0xFFu;
    if (rule->prefix != 0u &&
        inet_ntop(v4 ? AF_INET : AF_INET6, v4 ? rule->address + 12 : rule->address, address,
                  sizeof(address)) != NULL) {
        snprintf(where, sizeof(where), " %s %s/%u", rule->outgoing != 0u ? "to" : "from", address,
                 (unsigned)rule->prefix - (v4 ? MAPPED_BITS : 0u));
    }
    return snprintf(out, cap, "%s %s %s %s%s\n", rule->allow != 0u ? "allow" : "deny",
                    rule->outgoing != 0u ? "out" : "in",
                    rule->protocol == FIREWALL_TCP ? "tcp"
                    : rule->protocol == FIREWALL_UDP ? "udp" : "any", ports, where);
}

bool firewall_save(const firewall_state_t *state)
{
    char *text = malloc(FILE_BYTES_MAX);
    if (text == NULL) return false;
    int used = snprintf(text, FILE_BYTES_MAX, "enabled %s\n", state->enabled != 0u ? "yes" : "no");
    if (state->shared[0] != '\0') {
        used += snprintf(text + used, FILE_BYTES_MAX - (size_t)used, "share %s\n", state->shared);
    }
    for (uint32_t i = 0u; i < state->rule_count && i < FIREWALL_RULES_MAX; ++i) {
        used += describe_rule(&state->rules[i], text + used, FILE_BYTES_MAX - (size_t)used);
    }
    const char *fresh = FIREWALL_FILE ".new";
    (void)file_unlink(fresh);
    const int32_t fd = file_creat(fresh);
    bool good = fd >= 0 && file_write(fd, text, (uint64_t)used) == used;
    if (fd >= 0) file_close(fd);
    free(text);
    good = good && file_set_owner(fresh, 0u, 0u, 0600u) >= 0 &&
           file_rename(fresh, FIREWALL_FILE) >= 0;
    if (!good) (void)file_unlink(fresh);
    return good;
}

bool firewall_apply_saved(void)
{
    firewall_state_t state;
    const bool good = firewall_load(&state);
    return firewall_set(&state) >= 0 && good;
}

bool firewall_is_plain_port(const firewall_rule_t *rule)
{
    return rule->allow != 0u && rule->outgoing == 0u && rule->protocol != 0u &&
           rule->prefix == 0u && rule->first_port == rule->last_port;
}

bool firewall_forget_port(firewall_state_t *state, uint8_t protocol, uint16_t port)
{
    for (uint32_t i = 0u; i < state->rule_count; ++i) {
        const firewall_rule_t *rule = &state->rules[i];
        if (!firewall_is_plain_port(rule) || rule->protocol != protocol ||
            rule->first_port != port) continue;
        --state->rule_count;
        memmove(&state->rules[i], &state->rules[i + 1u],
                (state->rule_count - i) * sizeof(state->rules[0]));
        return true;
    }
    return false;
}

bool firewall_allow_port(firewall_state_t *state, uint8_t protocol, uint16_t port)
{
    (void)firewall_forget_port(state, protocol, port);
    if (port == 0u || (protocol != FIREWALL_TCP && protocol != FIREWALL_UDP) ||
        state->rule_count >= FIREWALL_RULES_MAX) return false;
    state->rules[state->rule_count++] = (firewall_rule_t){
        .allow = 1u, .protocol = protocol, .first_port = port, .last_port = port,
    };
    return true;
}
