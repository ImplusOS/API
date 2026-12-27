#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACCOUNTS_DB_FILE          "/home/.users.db"
#define ACCOUNTS_DB_FILE_VOLATILE "/var/System/users.db"

#define ACCOUNTS_MAX       32u
#define ACCOUNT_NAME_MAX   32u
#define ACCOUNT_UID_FIRST  1000u

typedef struct {
    char     name[ACCOUNT_NAME_MAX + 1u];
    uint32_t uid;
} account_t;

uint32_t accounts_load(account_t *out, uint32_t cap);

uint32_t accounts_list(account_t *out, uint32_t cap);

void accounts_protect_files(void);

void accounts_publish(void);

void accounts_end_session(const account_t *account);

void accounts_choose_session(uint32_t uid);

uint32_t accounts_signed_in(void);

void accounts_clean_shared_folders(void);

const char *accounts_check_name(const char *name,
                                const account_t *list, uint32_t count);

bool accounts_verify(const char *name, const char *password);

bool accounts_create(const char *name, const char *password);

bool accounts_set_password(const char *name, const char *password);

bool accounts_remove(const char *name);

bool accounts_remove_files(const char *name);

void accounts_begin_session(const account_t *account,
                            const account_t *list, uint32_t count);
