#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SESSION_CURRENT_FILE "/run/session.current"
#define SESSION_FILE_PREFIX  "/run/session."

#define SESSION_HOME_ROOT "/home"

#define SESSION_RUNTIME_ROOT "/run/user"

#define SESSION_NAME_MAX 64u
#define SESSION_PATH_MAX 256u

typedef struct {
    char     user[SESSION_NAME_MAX];
    char     home[SESSION_PATH_MAX];
    uint32_t uid;
    uint32_t gid;
} session_t;

bool session_get(session_t *out);

bool session_exists(uint32_t uid);

void session_file(uint32_t uid, const char *what, char *out, uint32_t cap);

bool session_make_dirs(const char *path);

bool session_user_dir(const char *sub, char *out, uint32_t cap);

bool session_dir_takes_links(const char *dir);

const char *const *session_profile_env(void);

const char *const *session_tmp_env(void);

const char *session_tmp_home(void);

uint32_t session_uid(void);

bool session_runtime_path(const char *name, char *out, uint32_t cap);

bool session_become_user(void);
