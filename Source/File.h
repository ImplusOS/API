#pragma once

#include <stdint.h>

/* One directory entry, exactly as the kernel writes it (vfs_dirent_t in
 * Kernel/Source/include/kernel/interfaces/vfs_dirent.h). This used to be
 * a FAT-style {name[260], size, first_cluster, attributes} record the
 * kernel never filled: the directory flag landed in name[256], `size` was
 * right only by coincidence of offsets, and `attributes` -- which callers
 * tested for 0x10 to find directories -- was whatever the caller's stack
 * held. */
typedef struct {
    char     name[256];
    uint8_t  is_dir;
    uint8_t  reserved[3];
    uint32_t size;
} file_dirent_t;
_Static_assert(sizeof(file_dirent_t) == 264u,
               "file_dirent_t must match the kernel's vfs_dirent_t");

int32_t file_open(const char *path, uint64_t flags);
int32_t file_creat(const char *path);
int64_t file_read(int32_t fd, void *buffer, uint64_t len);
int64_t file_write(int32_t fd, const void *buffer, uint64_t len);
/* Make an open file exactly `length` bytes long (ftruncate(2)). The open
 * flags have no truncate bit, so writing a shorter buffer over a longer
 * file otherwise leaves the old tail behind -- which is how a saved file
 * used to keep the end of its previous contents. */
int32_t file_truncate(int32_t fd, uint64_t length);
int64_t file_seek(int32_t fd, int64_t offset, int32_t whence);
int32_t file_close(int32_t fd);
int32_t file_mkdir(const char *path);
int32_t file_opendir(const char *path);
int32_t file_readdir(int32_t dir_handle, file_dirent_t *out_entry);
int32_t file_closedir(int32_t dir_handle);
int32_t file_unlink(const char *path);
int32_t file_rename(const char *old_path, const char *new_path);

typedef struct {
    uint32_t size;
    uint8_t  is_dir;
    uint8_t  exists;
} file_stat_t;

int32_t file_stat(const char *path, file_stat_t *stat_out);

/* What a file browser shows beside a name (SYSCALL_FILE_GET_INFO): times
 * in seconds/nanoseconds since 1970-01-01 UTC, the permission bits, and a
 * symlink's target. Unlike file_stat() it never has a filesystem look the
 * node up as a file, which on the boot media allocates per call. */
#define FILE_INFO_WANT_WRITABLE 0x1u   /* `want`: also test WRITABLE    */
#define FILE_INFO_WANT_LINKS    0x2u   /* `want`: also test LINKS       */
#define FILE_INFO_TIMES_REAL    0x1u   /* a filesystem stored the times */
#define FILE_INFO_HAS_BTIME     0x2u   /* btime is a creation time      */
#define FILE_INFO_SYMLINK       0x4u   /* link_target is filled         */
#define FILE_INFO_WRITABLE      0x8u   /* directory takes new files     */
#define FILE_INFO_HAS_MODE      0x10u  /* mode is the stored one        */
#define FILE_INFO_LINKS         0x20u  /* directory can hold symlinks   */

typedef struct {
    int64_t  atime_sec, mtime_sec, ctime_sec, btime_sec;
    uint32_t atime_nsec, mtime_nsec, ctime_nsec, btime_nsec;
    uint32_t mode;
    uint32_t flags;         /* FILE_INFO_* */
    char     link_target[256];
} file_info_t;
_Static_assert(sizeof(file_info_t) == 312u,
               "file_info_t must match the kernel's syscall_file_info_t");

/* 0, or a negative status when nothing at `path` is known. */
int32_t file_get_info(const char *path, file_info_t *out, uint32_t want);
int32_t file_pipe(int32_t fds[2]);
int32_t file_dup(int32_t oldfd);
int32_t file_dup2(int32_t oldfd, int32_t newfd);

/* Device control for character devices (DRM render node, evdev, ...): the
 * Linux ioctl(2) request encoding, routed to the device's own handler.
 * Returns 0 or a negative status. */
int64_t file_ioctl(int32_t fd, uint64_t request, void *arg);
/* Map `length` bytes of a character device at `offset` -- for a DRM render
 * node, the offset DRM_IOCTL_VIRTGPU_MAP handed out for a GEM buffer.
 * Returns the mapping, or NULL. The mapping lives until the process exits. */
void *file_dev_mmap(int32_t fd, uint64_t offset, uint64_t length);
