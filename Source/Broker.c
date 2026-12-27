#include "Broker.h"

#include <stdio.h>
#include <string.h>

#include "Process.h"
#include "Socket.h"

#define NOTHING_YET (-11)

static bool send_all(int32_t fd, const void *data, uint32_t size)
{
    const uint8_t *p = data;
    while (size != 0u) {
        const int32_t n = unix_socket_send(fd, p, size);
        if (n == NOTHING_YET) {
            sleep_ms(1);
            continue;
        }
        if (n <= 0) return false;
        p += n;
        size -= (uint32_t)n;
    }
    return true;
}

static int32_t begin(broker_request_t *request)
{
    int32_t fd = unix_socket_open();
    request->magic = BROKER_MAGIC;
    if (fd >= 0 && (unix_socket_connect(fd, BROKER_SOCKET) != 0 ||
                    !send_all(fd, request, sizeof(*request)))) {
        (void)unix_socket_close(fd);
        fd = -1;
    }
    memset(request, 0, sizeof(*request));
    return fd;
}

broker_result_t broker_poll_storage(int32_t *request)
{
    uint32_t answer = BROKER_FAILED;
    if (*request < 0) return BROKER_UNREACHABLE;
    const int32_t n = unix_socket_recv(*request, &answer, sizeof(answer));
    if (n == NOTHING_YET) return BROKER_WORKING;
    (void)unix_socket_close(*request);
    *request = -1;
    return n == (int32_t)sizeof(answer) && answer < BROKER_WORKING ? (broker_result_t)answer
                                                                   : BROKER_FAILED;
}

static broker_result_t ask(broker_request_t *request)
{
    int32_t fd = begin(request);
    broker_result_t answer = broker_poll_storage(&fd);
    while (answer == BROKER_WORKING) {
        sleep_ms(5);
        answer = broker_poll_storage(&fd);
    }
    return answer;
}

static bool put(char *out, size_t capacity, const char *value)
{
    const size_t length = strlen(value);
    if (length >= capacity) return false;
    memcpy(out, value, length + 1u);
    return true;
}

broker_result_t broker_verify(const char *own_password)
{
    broker_request_t request = {.operation = BROKER_VERIFY};
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    return ask(&request);
}

broker_result_t broker_switch_user(void)
{
    broker_request_t request = {.operation = BROKER_SWITCH_USER};
    return ask(&request);
}

broker_result_t broker_set_password(const char *own_password, const char *new_password)
{
    broker_request_t request = {.operation = BROKER_SET_PASSWORD};
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    if (!put(request.new_password, sizeof(request.new_password), new_password)) {
        return BROKER_FAILED;
    }
    return ask(&request);
}

broker_result_t broker_add_account(const char *name, const char *password)
{
    broker_request_t request = {.operation = BROKER_ADD_ACCOUNT};
    if (!put(request.name, sizeof(request.name), name) ||
        !put(request.new_password, sizeof(request.new_password), password)) {
        return BROKER_FAILED;
    }
    return ask(&request);
}

broker_result_t broker_remove_account(const char *own_password, const char *name, bool with_files)
{
    broker_request_t request = {
        .operation = with_files ? BROKER_REMOVE_ACCOUNT_AND_FILES : BROKER_REMOVE_ACCOUNT,
    };
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    if (!put(request.name, sizeof(request.name), name)) return BROKER_FAILED;
    return ask(&request);
}

broker_result_t broker_save_machine(const char *text)
{
    broker_request_t request = {.operation = BROKER_SAVE_MACHINE};
    if (!put(request.text, sizeof(request.text), text)) return BROKER_FAILED;
    return ask(&request);
}

broker_result_t broker_set_clock(int64_t unix_seconds)
{
    broker_request_t request = {.operation = BROKER_SET_CLOCK};
    snprintf(request.text, sizeof(request.text), "%lld", (long long)unix_seconds);
    return ask(&request);
}

static broker_result_t ask_switch(broker_operation_t operation, const char *own_password, bool on)
{
    broker_request_t request = {.operation = operation, .target = on ? 1u : 0u};
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    return ask(&request);
}

broker_result_t broker_switch_firewall(const char *own_password, bool on)
{
    return ask_switch(BROKER_FIREWALL_SWITCH, own_password, on);
}

broker_result_t broker_switch_sharing(const char *own_password, bool on)
{
    return ask_switch(BROKER_NETWORK_SHARE, own_password, on);
}

broker_result_t broker_switch_remote_login(const char *own_password, bool on)
{
    return ask_switch(BROKER_REMOTE_LOGIN, own_password, on);
}

broker_result_t broker_switch_file_share(const char *own_password, const char *share_password)
{
    broker_request_t request = {.operation = BROKER_FILE_SHARE};
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    if (!put(request.new_password, sizeof(request.new_password), share_password)) {
        memset(&request, 0, sizeof(request));
        return BROKER_FAILED;
    }
    return ask(&request);
}

broker_result_t broker_change_port(const char *own_password, uint8_t protocol, uint16_t port,
                                   bool allow)
{
    broker_request_t request = {
        .operation = allow ? BROKER_FIREWALL_ALLOW : BROKER_FIREWALL_FORGET,
        .target = ((uint32_t)protocol << 16) | port,
    };
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return BROKER_WRONG_PASSWORD;
    }
    return ask(&request);
}

broker_result_t broker_mount_volume(uint32_t id)
{
    broker_request_t request = {.operation = BROKER_VOLUME_MOUNT, .target = id};
    return ask(&request);
}

broker_result_t broker_eject_volume(uint32_t id)
{
    broker_request_t request = {.operation = BROKER_VOLUME_EJECT, .target = id};
    return ask(&request);
}

broker_result_t broker_volume_opens_itself(uint32_t id)
{
    broker_request_t request = {.operation = BROKER_VOLUME_AUTO_STATE, .target = id};
    return ask(&request);
}

int32_t broker_begin_storage(const char *own_password, const broker_storage_t *change)
{
    broker_request_t request = {
        .operation = change->operation, .target = change->target,
        .megabytes = change->megabytes,
    };
    if (!put(request.own_password, sizeof(request.own_password), own_password)) {
        return -1;
    }
    if (!put(request.fs_type, sizeof(request.fs_type), change->fs_type) ||
        !put(request.label, sizeof(request.label), change->label) ||
        (change->passphrase != NULL &&
         !put(request.new_password, sizeof(request.new_password), change->passphrase)) ||
        (change->old_passphrase != NULL &&
         !put(request.text, sizeof(request.text), change->old_passphrase))) {
        memset(&request, 0, sizeof(request));
        return -1;
    }
    return begin(&request);
}
