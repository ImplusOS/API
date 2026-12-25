#pragma once

#include <stddef.h>
#include <stdint.h>

void *malloc(size_t size);
void  free(void *ptr);
void *os_mmap(uint64_t length, uint64_t flags);

int64_t os_munmap(void *address, uint64_t length);
int32_t os_shared_memory_create(uint32_t size);
int32_t os_shared_memory_grant(int32_t handle, int32_t pid);
void *os_shared_memory_map(int32_t handle);
int32_t os_shared_memory_unmap(int32_t handle, void *address);
int32_t os_shared_memory_close(int32_t handle);

int32_t os_memfd_shm_handle(int32_t fd);

int32_t os_memfd_from_shm(int32_t handle);

uint32_t os_shared_memory_size(int32_t handle);
void *memcpy(void *dst, const void *src, size_t n);
int   memcmp(const void *s1, const void *s2, size_t n);
void *memset(void *ptr, int value, size_t num);

size_t os_strnlen(const char *str, size_t max_len);
int os_strcpy_s(char *dst, size_t dst_size, const char *src);
int os_strcat_s(char *dst, size_t dst_size, const char *src);
