#pragma once

#include <stdint.h>

typedef struct {
    char     name[256];
    uint8_t  is_dir;
    uint8_t  reserved[7];
    uint64_t size;
} file_dirent_t;
_Static_assert(sizeof(file_dirent_t) == 272u,
               "file_dirent_t must match the kernel's vfs_dirent_t");

int32_t file_open(const char *path, uint64_t flags);
int32_t file_creat(const char *path);
int64_t file_read(int32_t fd, void *buffer, uint64_t len);
int64_t file_write(int32_t fd, const void *buffer, uint64_t len);

int32_t file_truncate(int32_t fd, uint64_t length);
int64_t file_seek(int32_t fd, int64_t offset, int32_t whence);
int32_t file_close(int32_t fd);
int32_t file_mkdir(const char *path);
int32_t file_opendir(const char *path);
int32_t file_readdir(int32_t dir_handle, file_dirent_t *out_entry);
int32_t file_closedir(int32_t dir_handle);
int32_t file_unlink(const char *path);
int32_t folder_serve(int32_t device, const char *target, const char *source);
int32_t file_rename(const char *old_path, const char *new_path);

typedef struct {
    uint64_t size;
    uint8_t  is_dir;
    uint8_t  exists;
} file_stat_t;

int32_t file_stat(const char *path, file_stat_t *stat_out);

#define FILE_INFO_WANT_WRITABLE 0x1u
#define FILE_INFO_WANT_LINKS    0x2u
#define FILE_INFO_TIMES_REAL    0x1u
#define FILE_INFO_HAS_BTIME     0x2u
#define FILE_INFO_SYMLINK       0x4u
#define FILE_INFO_WRITABLE      0x8u
#define FILE_INFO_HAS_MODE      0x10u
#define FILE_INFO_LINKS         0x20u

typedef struct {
    int64_t  atime_sec, mtime_sec, ctime_sec, btime_sec;
    uint32_t atime_nsec, mtime_nsec, ctime_nsec, btime_nsec;
    uint32_t mode;
    uint32_t flags;
    char     link_target[256];
} file_info_t;
_Static_assert(sizeof(file_info_t) == 312u,
               "file_info_t must match the kernel's syscall_file_info_t");

int32_t file_get_info(const char *path, file_info_t *out, uint32_t want);
int32_t file_set_owner(const char *path, uint32_t uid, uint32_t gid, uint32_t mode);
int32_t file_pipe(int32_t fds[2]);
int32_t file_dup(int32_t oldfd);
int32_t file_dup2(int32_t oldfd, int32_t newfd);

int64_t file_ioctl(int32_t fd, uint64_t request, void *arg);

void *file_dev_mmap(int32_t fd, uint64_t offset, uint64_t length);
