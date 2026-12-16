#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace meshcore {
namespace remote_admin {

inline bool parseOnOff(const char* value, uint8_t& result) {
  if (!value) return false;
  if (strcmp(value, "on") == 0) {
    result = 1;
    return true;
  }
  if (strcmp(value, "off") == 0) {
    result = 0;
    return true;
  }
  return false;
}

inline bool isValidPassword(const char* value, size_t capacity) {
  if (!value || capacity < 2) return false;
  size_t length = strlen(value);
  if (length == 0 || length >= capacity) return false;
  for (size_t i = 0; i < length; ++i) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    if (ch < 33 || ch > 126) return false;
  }
  return true;
}

inline bool isRemoteCommandTimestampValid(uint32_t timestamp) {
  return timestamp != 0;
}

inline bool isLocalConsoleOnlyCommand(const char* command) {
  if (!command) return false;
  static const char* const prefixes[] = {
    "tempradio ", "set radio ", "set freq ", "set prv.key ", "room.post"
  };
  for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
    if (strncmp(command, prefixes[i], strlen(prefixes[i])) == 0) return true;
  }
  return false;
}

inline const char* credentialState(const char* value) {
  return value && value[0] ? "configured" : "not set";
}

}  // namespace remote_admin
}  // namespace meshcore
