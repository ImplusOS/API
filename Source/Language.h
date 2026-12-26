#pragma once

#include "Settings.h"

#define TR(text) language_text(text)

void language_set(settings_language_t language);

const char *language_text(const char *japanese) __attribute__((format_arg(1)));
