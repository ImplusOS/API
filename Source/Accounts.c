#include "Language.h"
#include "Accounts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "File.h"
#include "Session.h"

#include "Crypto/Crypto.h"

#define DB_MAX_BYTES   (256u * 1024u)
#define ETC_MAX_BYTES  (64u * 1024u)

#define REMOVED_NAME   "~"
#define REMOVED_RECORD REMOVED_NAME ":-:-"
#define TREE_DEPTH_MAX 32u

static char *read_text(const char *path, uint32_t max_bytes, uint32_t *len_out)
{
    if (len_out) *len_out = 0u;
    file_stat_t st;
    if (file_stat(path, &st) < 0 || !st.exists || st.is_dir || st.size > max_bytes)
        return NULL;
    int32_t fd = file_open(path, 0);
    if (fd < 0) return NULL;
    char *buf = malloc((size_t)st.size + 1u);
    if (!buf) {
        (void)file_close(fd);
        return NULL;
    }
    uint32_t got = 0u;
    while (got < st.size) {
        int64_t n = file_read(fd, buf + got, st.size - got);
        if (n <= 0) break;
        got += (uint32_t)n;
    }
    (void)file_close(fd);
    if (got != st.size) {
        free(buf);
        return NULL;
    }
    buf[got] = '\0';
    if (len_out) *len_out = got;
    return buf;
}

#define MODE_PRIVATE_FILE 0600u
#define MODE_PRIVATE_DIR  0700u
#define MODE_SHARED_DIR   01777u
#define SHARED_VAR_TMP    "/var/tmp"
#define SHARED_LOCKS      "/run/lock"
#define SHARED_X_SOCKETS  "/tmp/.X11-unix"

static bool write_text_as(const char *path, const char *text, size_t len, bool secret)
{
    char tmp[SESSION_PATH_MAX];
    int n = snprintf(tmp, sizeof(tmp), "%s.new", path);
    if (n <= 0 || (size_t)n >= sizeof(tmp)) return false;
    (void)file_unlink(tmp);
    if (secret) (void)file_set_owner(tmp, 0u, 0u, MODE_PRIVATE_FILE);
    int32_t fd = file_creat(tmp);
    if (fd < 0) return false;
    if (secret && file_set_owner(tmp, 0u, 0u, MODE_PRIVATE_FILE) < 0) {
        (void)file_close(fd);
        (void)file_unlink(tmp);
        return false;
    }
    int64_t written = file_write(fd, text, (uint64_t)len);
    (void)file_close(fd);
    if (written != (int64_t)len || file_rename(tmp, path) < 0) {
        (void)file_unlink(tmp);
        return false;
    }
    return true;
}

static bool write_text_atomic(const char *path, const char *text, size_t len)
{
    return write_text_as(path, text, len, false);
}

static void write_value(const char *path, const char *value)
{
    (void)write_text_atomic(path, value, strlen(value));
}

static char *db_read(void)
{
    char *text = read_text(ACCOUNTS_DB_FILE, DB_MAX_BYTES, NULL);
    if (!text) text = read_text(ACCOUNTS_DB_FILE_VOLATILE, DB_MAX_BYTES, NULL);
    return text;
}

static bool parse_record(const char *line, char *name, size_t name_sz,
                         char *salt, size_t salt_sz, char *hash, size_t hash_sz)
{
    const char *c1 = strchr(line, ':');
    if (!c1) return false;
    const char *c2 = strchr(c1 + 1, ':');
    if (!c2) return false;
    size_t nl = (size_t)(c1 - line);
    size_t sl = (size_t)(c2 - c1 - 1);
    size_t hl = strlen(c2 + 1);
    while (hl > 0u && (c2[hl] == '\r' || c2[hl] == ' ')) hl--;
    if (nl == 0u || nl >= name_sz || sl >= salt_sz || hl >= hash_sz) return false;
    memcpy(name, line, nl);
    name[nl] = '\0';
    memcpy(salt, c1 + 1, sl);
    salt[sl] = '\0';
    memcpy(hash, c2 + 1, hl);
    hash[hl] = '\0';
    return true;
}

typedef bool (*record_fn)(void *ctx, uint32_t index, const char *name,
                          const char *salt, const char *hash);

static void db_each(record_fn fn, void *ctx)
{
    char *text = db_read();
    if (!text) return;
    uint32_t index = 0u;
    char *line = text;
    while (*line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char name[64], salt[96], hash[96];
        if (line[0] && line[0] != '#' &&
            parse_record(line, name, sizeof(name), salt, sizeof(salt),
                         hash, sizeof(hash))) {
            if (fn(ctx, index, name, salt, hash)) break;
            ++index;
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(text);
}

typedef struct {
    account_t *out;
    uint32_t   cap;
    uint32_t   count;
} load_ctx_t;

static bool load_one(void *ctx, uint32_t index, const char *name,
                     const char *salt, const char *hash)
{
    (void)salt;
    (void)hash;
    load_ctx_t *c = ctx;
    if (c->count >= c->cap) return true;
    if (strlen(name) > ACCOUNT_NAME_MAX || strcmp(name, REMOVED_NAME) == 0) return false;
    account_t *a = &c->out[c->count++];
    memset(a, 0, sizeof(*a));
    strcpy(a->name, name);
    a->uid = ACCOUNT_UID_FIRST + index;
    return false;
}

uint32_t accounts_load(account_t *out, uint32_t cap)
{
    load_ctx_t ctx = { out, cap, 0u };
    if (out && cap) db_each(load_one, &ctx);
    return ctx.count;
}

static char lower_ascii(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static bool same_name(const char *a, const char *b)
{
    while (*a && *b) {
        if (lower_ascii(*a) != lower_ascii(*b)) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

static bool is_system_account(const char *name)
{
    static const char *const fixed[] = {
        "root", "daemon", "bin", "sys", "sync", "nobody", "nogroup",
        "messagebus", "systemd", "home", "tmp",
    };
    for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); ++i)
        if (same_name(name, fixed[i])) return true;

    char *text = read_text("/etc/passwd", ETC_MAX_BYTES, NULL);
    if (!text) return false;
    bool found = false;
    size_t nlen = strlen(name);
    for (char *line = text; *line && !found;) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        const char *colon = strchr(line, ':');
        if (colon && (size_t)(colon - line) == nlen &&
            strncmp(line, name, nlen) == 0) {

            const char *p = strchr(colon + 1, ':');
            uint32_t uid = p ? (uint32_t)strtoul(p + 1, NULL, 10) : 0u;
            found = uid < ACCOUNT_UID_FIRST || uid >= 60000u;
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(text);
    return found;
}

const char *accounts_check_name(const char *name,
                                const account_t *list, uint32_t count)
{
    size_t len = name ? strlen(name) : 0u;
    if (len == 0u) return TR("ユーザー名を入力してください。");
    if (len > ACCOUNT_NAME_MAX) return TR("ユーザー名は 32 文字までです。");
    if (!((name[0] >= 'a' && name[0] <= 'z') || name[0] == '_'))
        return TR("ユーザー名は英小文字か _ で始めてください。");
    for (size_t i = 0; i < len; ++i) {
        char c = name[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-';
        if (!ok) return TR("使える文字は英小文字・数字・_・- だけです。");
    }
    for (uint32_t i = 0; i < count; ++i)
        if (same_name(name, list[i].name)) return TR("そのユーザーはすでにあります。");
    if (is_system_account(name)) return TR("その名前はシステムが使っています。");
    if (count >= ACCOUNTS_MAX) return TR("これ以上ユーザーを作成できません。");
    return NULL;
}

static bool hash_eq_ct(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    if (la != lb) return false;
    uint8_t d = 0u;
    for (size_t i = 0; i < la; ++i) d |= (uint8_t)(a[i] ^ b[i]);
    return d == 0u;
}

typedef struct {
    const char *name;
    char        salt[96];
    char        hash[96];
    bool        found;
} lookup_ctx_t;

static bool lookup_one(void *ctx, uint32_t index, const char *name,
                       const char *salt, const char *hash)
{
    (void)index;
    lookup_ctx_t *c = ctx;
    if (strcmp(name, c->name) != 0) return false;
    strcpy(c->salt, salt);
    strcpy(c->hash, hash);
    c->found = true;
    return true;
}

bool accounts_verify(const char *name, const char *password)
{
    if (!name || !password) return false;
    lookup_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.name = name;
    db_each(lookup_one, &ctx);
    if (!ctx.found) return false;
    char calc[96];
    bool ok = crypto_hash_password_hex(password, ctx.salt, calc) == 0 &&
              hash_eq_ct(ctx.hash, calc);
    if (!ok && crypto_hash_password_hex_legacy(password, ctx.salt, calc) == 0 &&
        hash_eq_ct(ctx.hash, calc))
        ok = true;
    memset(calc, 0, sizeof(calc));
    return ok;
}

static bool db_append(const char *line)
{
    uint32_t old_len = 0u;
    char *old = read_text(ACCOUNTS_DB_FILE, DB_MAX_BYTES, &old_len);
    if (!old) old = read_text(ACCOUNTS_DB_FILE_VOLATILE, DB_MAX_BYTES, &old_len);
    size_t add = strlen(line);
    bool need_nl = old_len > 0u && old[old_len - 1u] != '\n';
    size_t total = old_len + (need_nl ? 1u : 0u) + add;
    char *text = malloc(total + 1u);
    if (!text) {
        free(old);
        return false;
    }
    size_t at = 0u;
    if (old_len) {
        memcpy(text, old, old_len);
        at = old_len;
    }
    if (need_nl) text[at++] = '\n';
    memcpy(text + at, line, add);
    text[total] = '\0';
    free(old);

    bool ok = session_make_dirs(SESSION_HOME_ROOT) &&
              write_text_as(ACCOUNTS_DB_FILE, text, total, true);
    if (!ok) {
        (void)session_make_dirs("/var/System");
        ok = write_text_as(ACCOUNTS_DB_FILE_VOLATILE, text, total, true);
    }
    free(text);
    return ok;
}

static bool db_replace(const char *name, const char *record)
{
    const char *path = ACCOUNTS_DB_FILE;
    uint32_t old_len = 0u;
    char *old = read_text(path, DB_MAX_BYTES, &old_len);
    if (!old) {
        path = ACCOUNTS_DB_FILE_VOLATILE;
        old = read_text(path, DB_MAX_BYTES, &old_len);
    }
    if (!old) return false;
    const size_t name_len = strlen(name);
    const size_t record_len = strlen(record);
    char *text = malloc((size_t)old_len + record_len + 2u);
    size_t at = 0u;
    bool found = false;
    for (const char *line = old; text && *line;) {
        const char *nl = strchr(line, '\n');
        const size_t len = nl ? (size_t)(nl - line) : strlen(line);
        const bool mine = !found && len > name_len && line[name_len] == ':' &&
                          strncmp(line, name, name_len) == 0;
        memcpy(text + at, mine ? record : line, mine ? record_len : len);
        at += mine ? record_len : len;
        text[at++] = '\n';
        found = found || mine;
        if (!nl) break;
        line = nl + 1;
    }
    const bool ok = found && write_text_as(path, text, at, true);
    free(text);
    free(old);
    return ok;
}

static bool make_record(const char *name, const char *password, char *out, size_t cap)
{
    uint8_t salt_bytes[16];
    char salt_hex[33], hash_hex[65];
    crypto_generate_salt_bytes(salt_bytes, sizeof(salt_bytes));
    crypto_hex_encode(salt_bytes, sizeof(salt_bytes), salt_hex);
    if (crypto_hash_password_hex(password, salt_hex, hash_hex) < 0) return false;
    int n = snprintf(out, cap, "%s:%s:%s", name, salt_hex, hash_hex);
    return n > 0 && (size_t)n < cap;
}

bool accounts_create(const char *name, const char *password)
{
    char record[192], line[194];
    if (!make_record(name, password, record, sizeof(record))) return false;
    snprintf(line, sizeof(line), "%s\n", record);
    return db_append(line);
}

bool accounts_set_password(const char *name, const char *password)
{
    char record[192];
    return name && name[0] && password && password[0] &&
           make_record(name, password, record, sizeof(record)) &&
           db_replace(name, record);
}

bool accounts_remove(const char *name)
{
    return name && name[0] && strcmp(name, REMOVED_NAME) != 0 &&
           db_replace(name, REMOVED_RECORD);
}

static const char *const k_shared_folders[] = {
    "/tmp", "/dev/shm", SHARED_VAR_TMP, SHARED_LOCKS, SHARED_X_SOCKETS,
};

static bool is_shared_folder(const char *path)
{
    for (size_t i = 0; i < sizeof(k_shared_folders) / sizeof(k_shared_folders[0]); ++i)
        if (strcmp(path, k_shared_folders[i]) == 0) return true;
    return false;
}

static bool remove_contents(char *path, size_t cap, uint32_t depth);

static bool remove_tree(char *path, size_t cap, uint32_t depth)
{
    file_info_t info;
    memset(&info, 0, sizeof(info));
    const bool link = file_get_info(path, &info, 0u) == 0 &&
                      (info.flags & FILE_INFO_SYMLINK) != 0u;
    file_stat_t st;
    memset(&st, 0, sizeof(st));
    if (link || file_stat(path, &st) < 0 || !st.is_dir) return file_unlink(path) == 0;
    if (depth >= TREE_DEPTH_MAX) return false;
    const bool ok = remove_contents(path, cap, depth);
    return file_unlink(path) == 0 && ok;
}

static bool remove_contents(char *path, size_t cap, uint32_t depth)
{
    const size_t len = strlen(path);
    bool ok = true;
    bool removed = true;
    while (removed) {
        removed = false;
        const int32_t dir = file_opendir(path);
        if (dir < 0) return false;
        file_dirent_t entry;
        while (!removed && file_readdir(dir, &entry) > 0) {
            if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) continue;
            const int n = snprintf(path + len, cap - len, "/%s", entry.name);
            if (n <= 0 || (size_t)n >= cap - len) {
                ok = false;
                continue;
            }
            if (is_shared_folder(path)) continue;
            removed = remove_tree(path, cap, depth + 1u);
            ok = ok && removed;
        }
        path[len] = '\0';
        (void)file_closedir(dir);
    }
    return ok;
}

bool accounts_remove_files(const char *name)
{
    if (!name || !name[0] || name[0] == '.' || strchr(name, '/')) return false;
    char path[SESSION_PATH_MAX * 4u];
    snprintf(path, sizeof(path), "%s/%s", SESSION_HOME_ROOT, name);
    file_stat_t st;
    memset(&st, 0, sizeof(st));
    if (file_stat(path, &st) < 0 || !st.exists) return true;
    return remove_tree(path, sizeof(path), 0u);
}

static const char *const k_home_dirs[] = {
    "Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos",
    ".config", ".cache", ".local/share", ".local/state",
};

static const char k_user_dirs[] =
    "# Written by com.ImplusOS.loginui when this folder was made.\n"
    "XDG_DESKTOP_DIR=\"$HOME/Desktop\"\n"
    "XDG_DOCUMENTS_DIR=\"$HOME/Documents\"\n"
    "XDG_DOWNLOAD_DIR=\"$HOME/Downloads\"\n"
    "XDG_MUSIC_DIR=\"$HOME/Music\"\n"
    "XDG_PICTURES_DIR=\"$HOME/Pictures\"\n"
    "XDG_VIDEOS_DIR=\"$HOME/Videos\"\n"
    "XDG_TEMPLATES_DIR=\"$HOME\"\n"
    "XDG_PUBLICSHARE_DIR=\"$HOME\"\n";

static bool make_home(const char *home, uint32_t uid)
{
    if (!session_make_dirs(home) ||
        file_set_owner(home, uid, uid, MODE_PRIVATE_DIR) < 0) return false;
    char path[SESSION_PATH_MAX];
    for (size_t i = 0; i < sizeof(k_home_dirs) / sizeof(k_home_dirs[0]); ++i) {
        int n = snprintf(path, sizeof(path), "%s/%s", home, k_home_dirs[i]);
        if (n <= 0 || (size_t)n >= sizeof(path) || !session_make_dirs(path)) continue;
        for (char *end = path + strlen(path); end > path + strlen(home); end = strrchr(path, '/')) {
            *end = '\0';
            (void)file_set_owner(path, uid, uid, 0u);
        }
    }
    int n = snprintf(path, sizeof(path), "%s/.config/user-dirs.dirs", home);
    file_stat_t st;
    if (n > 0 && (size_t)n < sizeof(path) &&
        !(file_stat(path, &st) == 0 && st.exists) &&
        write_text_atomic(path, k_user_dirs, sizeof(k_user_dirs) - 1u))
        (void)file_set_owner(path, uid, uid, 0u);
    return true;
}

#define TTY_GROUP "tty:"

static uint32_t line_id(const char *line)
{
    const char *p = strchr(line, ':');
    if (p) p = strchr(p + 1, ':');
    return p ? (uint32_t)strtoul(p + 1, NULL, 10) : 0u;
}

static void write_etc(const char *path, bool passwd,
                      const account_t *list, uint32_t count)
{
    char *old = read_text(path, ETC_MAX_BYTES, NULL);
    size_t cap = (old ? strlen(old) : 0u) + 16u + (size_t)count * 160u;
    char *text = malloc(cap);
    if (!text) {
        free(old);
        return;
    }
    text[0] = '\0';
    size_t at = 0u;
    for (char *line = old; line && *line;) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        uint32_t id = line_id(line);
        if (line[0] && (id < ACCOUNT_UID_FIRST || id >= 60000u)) {
            int n = snprintf(text + at, cap - at, "%s\n", line);
            if (n > 0 && (size_t)n < cap - at) at += (size_t)n;
        }
        if (!nl) break;
        line = nl + 1;
    }
    if (!passwd && strncmp(text, TTY_GROUP, 4u) != 0 &&
        (at == 0u || strstr(text, "\n" TTY_GROUP) == NULL) && at + sizeof(TTY_GROUP) + 5u < cap) {
        at += (size_t)snprintf(text + at, cap - at, TTY_GROUP "x:5:\n");
    }
    for (uint32_t i = 0; i < count; ++i) {
        int n = passwd
            ? snprintf(text + at, cap - at, "%s:x:%u:%u:%s:%s/%s:/bin/sh\n",
                       list[i].name, list[i].uid, list[i].uid, list[i].name,
                       SESSION_HOME_ROOT, list[i].name)
            : snprintf(text + at, cap - at, "%s:x:%u:\n",
                       list[i].name, list[i].uid);
        if (n > 0 && (size_t)n < cap - at) at += (size_t)n;
    }
    (void)write_text_atomic(path, text, at);
    free(text);
    free(old);
}

void accounts_choose_session(uint32_t uid)
{
    char text[16];
    snprintf(text, sizeof(text), "%u", (unsigned)uid);
    write_value(SESSION_CURRENT_FILE, text);
}

uint32_t accounts_signed_in(void)
{
    account_t list[ACCOUNTS_MAX];
    const uint32_t count = accounts_list(list, ACCOUNTS_MAX);
    uint32_t found = 0u;
    for (uint32_t i = 0u; i < count; ++i) found += session_exists(list[i].uid) ? 1u : 0u;
    return found;
}

void accounts_begin_session(const account_t *account,
                            const account_t *list, uint32_t count)
{
    char home[SESSION_PATH_MAX];
    int n = snprintf(home, sizeof(home), "%s/%s", SESSION_HOME_ROOT, account->name);
    if (n <= 0 || (size_t)n >= sizeof(home) || !make_home(home, account->uid))
        strcpy(home, "/tmp");

    write_etc("/etc/passwd", true, list, count);
    write_etc("/etc/group", false, list, count);

    (void)session_make_dirs("/run");
    char path[SESSION_PATH_MAX];
    session_file(account->uid, "user", path, sizeof(path));
    write_value(path, account->name);
    session_file(account->uid, "home", path, sizeof(path));
    write_value(path, home);
    accounts_choose_session(account->uid);

    char runtime[SESSION_PATH_MAX];
    n = snprintf(runtime, sizeof(runtime), "%s/%u", SESSION_RUNTIME_ROOT, account->uid);
    if (n > 0 && (size_t)n < sizeof(runtime) && session_make_dirs(runtime))
        (void)file_set_owner(runtime, account->uid, account->uid, MODE_PRIVATE_DIR);
}

static void open_shared_folders(void)
{
    static const char *const shared[] = {SHARED_VAR_TMP, SHARED_LOCKS, SHARED_X_SOCKETS};
    for (size_t i = 0; i < sizeof(shared) / sizeof(shared[0]); ++i)
        if (session_make_dirs(shared[i]))
            (void)file_set_owner(shared[i], 0u, 0u, MODE_SHARED_DIR);
}

void accounts_end_session(const account_t *account)
{
    char path[SESSION_PATH_MAX * 4u];
    session_file(account->uid, "user", path, sizeof(path));
    (void)file_unlink(path);
    session_file(account->uid, "home", path, sizeof(path));
    (void)file_unlink(path);
    if (accounts_signed_in() == 0u) (void)file_unlink(SESSION_CURRENT_FILE);
    snprintf(path, sizeof(path), "%s/%u", SESSION_RUNTIME_ROOT, account->uid);
    (void)remove_tree(path, sizeof(path), 0u);
}

void accounts_clean_shared_folders(void)
{
    char path[SESSION_PATH_MAX * 4u];
    for (size_t i = 0; i < sizeof(k_shared_folders) / sizeof(k_shared_folders[0]); ++i) {
        snprintf(path, sizeof(path), "%s", k_shared_folders[i]);
        (void)remove_contents(path, sizeof(path), 0u);
    }
}

void accounts_protect_files(void)
{
    static const char *const secrets[] = {
        ACCOUNTS_DB_FILE, ACCOUNTS_DB_FILE ".new", ACCOUNTS_DB_FILE_VOLATILE,
    };
    for (size_t i = 0; i < sizeof(secrets) / sizeof(secrets[0]); ++i)
        (void)file_set_owner(secrets[i], 0u, 0u, MODE_PRIVATE_FILE);

    open_shared_folders();

    account_t list[ACCOUNTS_MAX];
    const uint32_t count = accounts_load(list, ACCOUNTS_MAX);
    const int32_t dir = file_opendir(SESSION_HOME_ROOT);
    file_dirent_t entry;
    while (dir >= 0 && file_readdir(dir, &entry) > 0) {
        if (entry.name[0] == '.') continue;
        uint32_t uid = 0u;
        for (uint32_t i = 0; i < count; ++i)
            if (same_name(entry.name, list[i].name)) uid = list[i].uid;
        char path[SESSION_PATH_MAX * 2u];
        snprintf(path, sizeof(path), "%s/%s", SESSION_HOME_ROOT, entry.name);
        (void)file_set_owner(path, uid, uid, MODE_PRIVATE_DIR);
    }
    if (dir >= 0) (void)file_closedir(dir);
}

void accounts_publish(void)
{
    account_t list[ACCOUNTS_MAX];
    const uint32_t count = accounts_load(list, ACCOUNTS_MAX);
    write_etc("/etc/passwd", true, list, count);
    write_etc("/etc/group", false, list, count);
    accounts_protect_files();
}

uint32_t accounts_list(account_t *out, uint32_t cap)
{
    char *text = read_text("/etc/passwd", ETC_MAX_BYTES, NULL);
    uint32_t count = 0u;
    for (char *line = text; line && *line && count < cap;) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        const uint32_t uid = line_id(line);
        const size_t length = (size_t)(strchr(line, ':') ? strchr(line, ':') - line : 0);
        if (uid >= ACCOUNT_UID_FIRST && uid < 60000u && length != 0u && length <= ACCOUNT_NAME_MAX) {
            memset(&out[count], 0, sizeof(out[count]));
            memcpy(out[count].name, line, length);
            out[count++].uid = uid;
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(text);
    return count;
}
