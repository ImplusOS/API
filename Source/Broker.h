#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BROKER_SOCKET     "/run/session.broker"
#define REMOTE_LOGIN_FLAG "/home/.remote-login"
#define FILE_SHARE_FOLDER "/home/.file-share"
#define FILE_SHARE_USERS  FILE_SHARE_FOLDER "/users"
#define BROKER_NAME_MAX   33u
#define BROKER_SECRET_MAX 128u
#define BROKER_TEXT_MAX   512u
#define BROKER_MAGIC      0x324B5242u
#define BROKER_TYPE_MAX   16u
#define BROKER_LABEL_MAX  64u

typedef enum {
    BROKER_VERIFY = 1,
    BROKER_SET_PASSWORD,
    BROKER_ADD_ACCOUNT,
    BROKER_REMOVE_ACCOUNT,
    BROKER_REMOVE_ACCOUNT_AND_FILES,
    BROKER_SAVE_MACHINE,
    BROKER_SET_CLOCK,
    BROKER_VOLUME_MOUNT,
    BROKER_VOLUME_EJECT,
    BROKER_VOLUME_FORMAT,
    BROKER_DISK_ERASE,
    BROKER_PARTITION_ADD,
    BROKER_PARTITION_REMOVE,
    BROKER_FIREWALL_SWITCH,
    BROKER_FIREWALL_ALLOW,
    BROKER_FIREWALL_FORGET,
    BROKER_VOLUME_CHECK,
    BROKER_REMOTE_LOGIN,
    BROKER_VOLUME_UNLOCK,
    BROKER_NETWORK_SHARE,
    BROKER_SWITCH_USER,
    BROKER_VOLUME_CHANGE_KEY,
    BROKER_VOLUME_AUTO_STATE,
    BROKER_VOLUME_AUTO_ON,
    BROKER_VOLUME_AUTO_OFF,
    BROKER_SNAPSHOT_ADD,
    BROKER_SNAPSHOT_REMOVE,
    BROKER_SNAPSHOT_RESTORE,
    BROKER_FILE_SHARE,
} broker_operation_t;

typedef enum {
    BROKER_DONE = 0,
    BROKER_WRONG_PASSWORD,
    BROKER_TRY_LATER,
    BROKER_FAILED,
    BROKER_FILES_LEFT,
    BROKER_BUSY,
    BROKER_REPAIRED,
    BROKER_WRONG_KEY,
    BROKER_UNSUPPORTED,
    BROKER_NO_ROOM,
    BROKER_NOT_SET,
    BROKER_WORKING,
    BROKER_UNREACHABLE,
} broker_result_t;

typedef struct {
    uint32_t magic;
    uint32_t operation;
    char     name[BROKER_NAME_MAX];
    char     own_password[BROKER_SECRET_MAX];
    char     new_password[BROKER_SECRET_MAX];
    char     text[BROKER_TEXT_MAX];
    uint32_t target;
    uint32_t reserved;
    uint64_t megabytes;
    char     fs_type[BROKER_TYPE_MAX];
    char     label[BROKER_LABEL_MAX];
} broker_request_t;

broker_result_t broker_verify(const char *own_password);
broker_result_t broker_switch_user(void);
broker_result_t broker_set_password(const char *own_password, const char *new_password);
broker_result_t broker_add_account(const char *name, const char *password);
broker_result_t broker_remove_account(const char *own_password, const char *name, bool with_files);
broker_result_t broker_save_machine(const char *text);
broker_result_t broker_set_clock(int64_t unix_seconds);

typedef struct {
    broker_operation_t operation;
    uint32_t           target;
    uint64_t           megabytes;
    const char        *fs_type;
    const char        *label;
    const char        *passphrase;
    const char        *old_passphrase;
} broker_storage_t;

broker_result_t broker_switch_firewall(const char *own_password, bool on);
broker_result_t broker_switch_sharing(const char *own_password, bool on);
broker_result_t broker_switch_remote_login(const char *own_password, bool on);
broker_result_t broker_switch_file_share(const char *own_password, const char *share_password);
broker_result_t broker_change_port(const char *own_password, uint8_t protocol, uint16_t port,
                                   bool allow);
broker_result_t broker_mount_volume(uint32_t id);
broker_result_t broker_eject_volume(uint32_t id);
broker_result_t broker_volume_opens_itself(uint32_t id);
int32_t broker_begin_storage(const char *own_password, const broker_storage_t *change);
broker_result_t broker_poll_storage(int32_t *request);
