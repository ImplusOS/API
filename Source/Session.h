#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Session -- who is signed in, and where their files are.
 *
 * The login screen (com.ImplusOS.loginui) records the session in /run once a
 * user has signed in, one value per file:
 *
 *     /run/session.user   the account name        ("alice")
 *     /run/session.uid    its uid, decimal         ("1000")
 *     /run/session.home   its home folder          ("/home/alice")
 *
 * Everything that keeps files for the user asks here rather than naming a
 * directory of its own: the file manager, and the launchers of Linux
 * programs, whose HOME and XDG base directories come from
 * linux_env_add_session() (LinuxEnv.h). Before anyone has signed in -- and
 * on an image without the login screen -- there is no session, and callers
 * fall back to what they did before (/tmp).
 */

#define SESSION_USER_FILE "/run/session.user"
#define SESSION_UID_FILE  "/run/session.uid"
#define SESSION_HOME_FILE "/run/session.home"

/* Where the users' folders are made: one per account, named after it. */
#define SESSION_HOME_ROOT "/home"

/* The signed-in user's runtime folder, /run/user/<uid>: made at sign-in,
 * gone at shutdown (/run is tmpfs), as systemd-logind makes it on Linux.
 * Programs find it by their uid rather than by $XDG_RUNTIME_DIR, which is
 * not set (GTK would then look for a Wayland socket in it). Wine does: its
 * Debian build puts wineserver's socket directory in /run/user/<uid>/wine
 * when that folder exists, and otherwise in a /tmp/wine-XXXXXX whose name it
 * keeps in $WINEPREFIX/wineserver and trusts only while that file's mode is
 * 0400 -- a mode FAT32, where the user's prefix is, cannot keep. */
#define SESSION_RUNTIME_ROOT "/run/user"

#define SESSION_NAME_MAX 64u
#define SESSION_PATH_MAX 256u

typedef struct {
    char     user[SESSION_NAME_MAX];
    char     home[SESSION_PATH_MAX];
    uint32_t uid;
    uint32_t gid;               /* each account has a group of its own */
} session_t;

/* The signed-in user. false, with *out emptied, when there is none. */
bool session_get(session_t *out);

/* Create `path` and every missing directory above it (mkdir -p). true when
 * it is a directory afterwards. */
bool session_make_dirs(const char *path);

/* The folder `sub` (relative, e.g. ".config/chromium" or "Downloads") of the
 * signed-in user's home, created when missing, into `out` (`cap` bytes).
 * An empty `sub` is the home itself. false when there is no session, the
 * path does not fit, or the folder cannot be made. */
bool session_user_dir(const char *sub, char *out, uint32_t cap);

/* Whether symbolic links can be made in `dir`. A Linux program that keeps
 * its profile in a folder (Chromium's profile lock is three links, a Wine
 * prefix's drive letters are links) needs it. */
bool session_dir_takes_links(const char *dir);

/* The environment a launcher hands a Linux program whose profile is made
 * partly of symbolic links -- a browser's profile lock is three, a Wine
 * prefix's drive letters are links:
 *   NULL      the signed-in user's home can hold it. Its XDG folders have
 *             been made, and xsession_run_env() gives the program the
 *             session's HOME and XDG directories (linux_env_add_session()).
 *   otherwise nobody is signed in, or the home is on a filesystem without
 *             links: a NULL-terminated "NAME=VALUE" array that keeps the
 *             program in /tmp for this boot, to pass as extra_envp. */
const char *const *session_profile_env(void);

/* That /tmp array on its own, for a launcher that finds out later that the
 * home will not do (its profile folder cannot be made). */
const char *const *session_tmp_env(void);

/* The uid (and gid) the session's Linux programs run as: the signed-in
 * user's, or 1000 -- the first account -- without a session. */
uint32_t session_uid(void);
