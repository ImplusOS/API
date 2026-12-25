#pragma once

#include <stdint.h>

#define LINUX_ENV_DIR "/etc/ImplusOS/linux-env"

#define LINUX_ENV_MAX 64

#define LINUX_ENV_TEXT_MAX 8192u

typedef struct {
    const char *entries[LINUX_ENV_MAX + 1u];
    uint32_t count;
    uint32_t text_used;
    int32_t accel3d;
    char text[LINUX_ENV_TEXT_MAX];
} linux_env_t;

void linux_env_init(linux_env_t *env);

int32_t linux_env_add(linux_env_t *env, const char *entry);

void linux_env_add_entries(linux_env_t *env, const char *const *entries);

const char *const *linux_env_entries(const linux_env_t *env);

int32_t linux_env_add_session(linux_env_t *env);

int32_t linux_env_load_file(linux_env_t *env, const char *path);

int32_t linux_env_load_profile(linux_env_t *env, const char *name);

int32_t linux_env_load_for_program(linux_env_t *env, const char *program_path);
