#pragma once
#include <stddef.h>
#include <string.h>

// Room passwords are stored in 16-byte fields: at most 15 printable,
// non-space ASCII bytes plus a terminating NUL.
static inline bool roomPasswordIsValid(const char* value) {
  if (!value) return false;
  size_t len = 0;
  while (len < 16 && value[len] != '\0') {
    const unsigned char c = (unsigned char)value[len];
    if (c < 0x21 || c > 0x7E) return false;
    ++len;
  }
  return len > 0 && len <= 15 && value[len] == '\0';
}

// An unset password must never authenticate an empty-password login.
static inline bool roomPasswordMatches(const char* configured, const char* supplied) {
  return configured && supplied && configured[0] != '\0' &&
         strcmp(configured, supplied) == 0;
}

static inline bool roomGuestPasswordShouldClear(const char* value) {
  return value && strcmp(value, "none") == 0;
}
