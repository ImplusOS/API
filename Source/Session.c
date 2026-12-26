#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "Session.h"
#include "File.h"
#include "Process.h"

static bool session_read_value(const char *path, char *out, uint32_t cap)
{
    out[0] = '\0';
    int32_t fd = file_open(path, 0);
    if (fd < 0) {
        return false;
    }
    int64_t n = file_read(fd, out, cap - 1u);
    (void)file_close(fd);
    if (n <= 0) {
        out[0] = '\0';
        return false;
    }
    uint32_t len = (uint32_t)n;
    out[len] = '\0';
    for (uint32_t i = 0; i < len; ++i) {
        if (out[i] == '\n' || out[i] == '\r') {
            out[i] = '\0';
            len = i;
            break;
        }
    }
    while (len > 0u && (out[len - 1u] == ' ' || out[len - 1u] == '\t')) {
        out[--len] = '\0';
    }
    return len > 0u;
}

bool session_get(session_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    char uid_text[16];
    if (!session_read_value(SESSION_USER_FILE, out->user, sizeof(out->user)) ||
        !session_read_value(SESSION_HOME_FILE, out->home, sizeof(out->home)) ||
        out->home[0] != '/') {
        memset(out, 0, sizeof(*out));
        return false;
    }
    uint32_t uid = 0u;
    bool digits = session_read_value(SESSION_UID_FILE, uid_text, sizeof(uid_text));
    for (uint32_t i = 0; digits && uid_text[i] != '\0'; ++i) {
        if (uid_text[i] < '0' || uid_text[i] > '9' || uid > 100000000u) {
            digits = false;
            break;
        }
        uid = uid * 10u + (uint32_t)(uid_text[i] - '0');
    }

    out->uid = digits ? uid : 1000u;
    out->gid = out->uid;
    return true;
}

static bool session_is_dir(const char *path)
{
    file_stat_t st;
    memset(&st, 0, sizeof(st));
    return file_stat(path, &st) == 0 && st.exists != 0u && st.is_dir != 0u;
}

bool session_make_dirs(const char *path)
{
    if (path == NULL || path[0] != '/') {
        return false;
    }
    char buf[SESSION_PATH_MAX];
    size_t len = strlen(path);
    if (len >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, path, len + 1u);
    while (len > 1u && buf[len - 1u] == '/') {
        buf[--len] = '\0';
    }

    for (size_t i = 1u; i <= len; ++i) {
        if (buf[i] != '/' && buf[i] != '\0') {
            continue;
        }
        char saved = buf[i];
        buf[i] = '\0';
        if (!session_is_dir(buf)) {
            (void)file_mkdir(buf);
            if (!session_is_dir(buf)) {
                return false;
            }
        }
        buf[i] = saved;
    }
    return true;
}

bool session_user_dir(const char *sub, char *out, uint32_t cap)
{
    if (out == NULL || cap == 0u) {
        return false;
    }
    out[0] = '\0';
    session_t s;
    if (!session_get(&s)) {
        return false;
    }
    size_t hl = strlen(s.home);
    size_t sl = (sub != NULL) ? strlen(sub) : 0u;
    while (sl > 0u && sub[0] == '/') {
        ++sub;
        --sl;
    }
    if (hl + 1u + sl + 1u > cap) {
        return false;
    }
    memcpy(out, s.home, hl);
    if (sl > 0u) {
        out[hl] = '/';
        memcpy(out + hl + 1u, sub, sl);
        out[hl + 1u + sl] = '\0';
    } else {
        out[hl] = '\0';
    }
    if (!session_make_dirs(out)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool session_dir_takes_links(const char *dir)
{
    file_info_t info;
    memset(&info, 0, sizeof(info));
    if (file_get_info(dir, &info, FILE_INFO_WANT_LINKS) < 0) {
        return false;
    }
    return (info.flags & FILE_INFO_LINKS) != 0u;
}

const char *const *session_tmp_env(void)
{

    static const char *const tmp_env_nobody[] = {
        "HOME=/tmp",
        "USER=implus",
        "LOGNAME=implus",
        "XDG_CACHE_HOME=/tmp/.cache",
        "XDG_CONFIG_HOME=/tmp/.config",
        "XDG_DATA_HOME=/tmp/.local/share",
        "XDG_STATE_HOME=/tmp/.local/state",
        NULL,
    };

    static const char *const tmp_env_user[] = {
        "HOME=/tmp",
        "XDG_CACHE_HOME=/tmp/.cache",
        "XDG_CONFIG_HOME=/tmp/.config",
        "XDG_DATA_HOME=/tmp/.local/share",
        "XDG_STATE_HOME=/tmp/.local/state",
        NULL,
    };
    session_t s;
    return session_get(&s) ? tmp_env_user : tmp_env_nobody;
}

const char *const *session_profile_env(void)
{
    session_t s;
    if (!session_get(&s)) {
        return session_tmp_env();
    }
    char dir[SESSION_PATH_MAX];
    if (session_dir_takes_links(s.home) &&
        session_user_dir(".config", dir, sizeof(dir)) &&
        session_user_dir(".cache", dir, sizeof(dir)) &&
        session_user_dir(".local/share", dir, sizeof(dir)) &&
        session_user_dir(".local/state", dir, sizeof(dir))) {
        return NULL;
    }
    return session_tmp_env();
}

uint32_t session_uid(void)
{
    session_t s;
    return session_get(&s) ? s.uid : 1000u;
}

bool session_runtime_path(const char *name, char *out, uint32_t cap)
{
    const int n = snprintf(out, cap, "%s/%u/%s", SESSION_RUNTIME_ROOT, (unsigned)session_uid(), name);
    return n > 0 && (uint32_t)n < cap;
}

bool session_become_user(void)
{
    session_t s;
    return session_get(&s) && s.uid != 0u && process_set_credentials(s.uid, s.gid) == 0;
}
