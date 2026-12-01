#pragma once

#include <stdint.h>
#include <string.h>
#include <stdlib.h>

enum UsbMenuAction : uint8_t {
  USB_MENU_NOT_HANDLED = 0,
  USB_MENU_SHOW_HOME,
  USB_MENU_SHOW_PAGE,
  USB_MENU_EXIT,
  USB_MENU_SAVE,
  USB_MENU_INVALID
};

struct UsbMenuState {
  bool active;
  uint8_t page;
  uint8_t edit_field;
  UsbMenuState() : active(false), page(0), edit_field(0) {}
};

// Fixed-size staging model for a small, safe subset of Repeater preferences.
// It deliberately excludes credentials, identity, radio parameters and Room
// settings. Those require separate review and explicit workflows.
struct UsbRepeaterConfig {
  char name[32];
  uint8_t repeat_enabled;
  uint8_t advert_interval_minutes;
  uint8_t flood_advert_interval_hours;
  uint8_t powersaving_enabled;
};

// Fixed-size staging model for independent Room Server credentials and access.
struct UsbRoomConfig {
  char admin_password[16];
  char guest_password[16];
  uint8_t allow_read_only;
};

inline bool usbRoomPasswordValid(const char* value, bool allow_empty) {
  if (!value) return false;
  size_t len = strlen(value);
  if (len == 0) return allow_empty;
  if (len > 15) return false;
  for (const char* p = value; *p; ++p) {
    if (*p < 0x21 || *p > 0x7E) return false;
  }
  return true;
}

inline bool usbRoomConfigStageMenuValue(UsbRoomConfig& config, uint8_t field,
                                        const char* value) {
  if (!value) return false;
  if (field == 1) {
    if (!usbRoomPasswordValid(value, false)) return false;
    memset(config.admin_password, 0, sizeof(config.admin_password));
    strncpy(config.admin_password, value, sizeof(config.admin_password) - 1);
    return true;
  }
  if (field == 2) {
    if (strcmp(value, "none") == 0) value = "";
    if (!usbRoomPasswordValid(value, true)) return false;
    memset(config.guest_password, 0, sizeof(config.guest_password));
    strncpy(config.guest_password, value, sizeof(config.guest_password) - 1);
    return true;
  }
  if (field == 3) {
    if (strcmp(value, "on") == 0) config.allow_read_only = 1;
    else if (strcmp(value, "off") == 0) config.allow_read_only = 0;
    else return false;
    return true;
  }
  return false;
}

enum UsbConfigEditResult : uint8_t {
  USB_CONFIG_EDIT_OK = 0,
  USB_CONFIG_EDIT_UNKNOWN,
  USB_CONFIG_EDIT_INVALID
};

inline bool usbConfigParseUnsigned(const char* text, unsigned min_value,
                                   unsigned max_value, unsigned& value) {
  if (!text || !*text) return false;
  unsigned parsed = 0;
  for (const char* p = text; *p; ++p) {
    if (*p < '0' || *p > '9') return false;
    const unsigned digit = (unsigned)(*p - '0');
    if (parsed > (max_value - digit) / 10) return false;
    parsed = parsed * 10 + digit;
  }
  if (parsed < min_value || parsed > max_value) return false;
  value = parsed;
  return true;
}

inline bool usbConfigValidName(const char* name) {
  if (!name || !*name || strlen(name) >= 32) return false;
  // Match the upstream CommonCLI name-character policy.
  for (const char* p = name; *p; ++p) {
    if (*p == '[' || *p == ']' || *p == '\\' || *p == ':' ||
        *p == ',' || *p == '?' || *p == '*') return false;
  }
  return true;
}

inline UsbConfigEditResult usbConfigStageEdit(UsbRepeaterConfig& config,
                                               const char* line) {
  if (!line) return USB_CONFIG_EDIT_INVALID;
  if (strncmp(line, "edit name ", 10) == 0) {
    const char* value = line + 10;
    if (!usbConfigValidName(value)) return USB_CONFIG_EDIT_INVALID;
    strncpy(config.name, value, sizeof(config.name) - 1);
    config.name[sizeof(config.name) - 1] = 0;
    return USB_CONFIG_EDIT_OK;
  }
  if (strncmp(line, "edit repeat ", 12) == 0) {
    const char* value = line + 12;
    if (strcmp(value, "on") == 0) config.repeat_enabled = 1;
    else if (strcmp(value, "off") == 0) config.repeat_enabled = 0;
    else return USB_CONFIG_EDIT_INVALID;
    return USB_CONFIG_EDIT_OK;
  }
  if (strncmp(line, "edit powersaving ", 17) == 0) {
    const char* value = line + 17;
    if (strcmp(value, "on") == 0) config.powersaving_enabled = 1;
    else if (strcmp(value, "off") == 0) config.powersaving_enabled = 0;
    else return USB_CONFIG_EDIT_INVALID;
    return USB_CONFIG_EDIT_OK;
  }
  if (strncmp(line, "edit advert.interval ", 21) == 0) {
    unsigned value = 0;
    if (!usbConfigParseUnsigned(line + 21, 0, 240, value) ||
        (value != 0 && (value < 2 || (value & 1)))) return USB_CONFIG_EDIT_INVALID;
    config.advert_interval_minutes = (uint8_t)value;
    return USB_CONFIG_EDIT_OK;
  }
  if (strncmp(line, "edit flood.advert.interval ", 27) == 0) {
    unsigned value = 0;
    if (!usbConfigParseUnsigned(line + 27, 0, 168, value) ||
        (value != 0 && value < 3)) return USB_CONFIG_EDIT_INVALID;
    config.flood_advert_interval_hours = (uint8_t)value;
    return USB_CONFIG_EDIT_OK;
  }
  return strncmp(line, "edit ", 5) == 0 ? USB_CONFIG_EDIT_UNKNOWN : USB_CONFIG_EDIT_INVALID;
}


inline UsbConfigEditResult usbConfigStageMenuValue(UsbRepeaterConfig& config,
                                                    uint8_t field,
                                                    const char* value) {
  if (!value) return USB_CONFIG_EDIT_INVALID;
  if (field == 1) {
    if (!usbConfigValidName(value)) return USB_CONFIG_EDIT_INVALID;
    strncpy(config.name, value, sizeof(config.name) - 1);
    config.name[sizeof(config.name) - 1] = 0;
    return USB_CONFIG_EDIT_OK;
  }
  if (field == 2 || field == 5) {
    uint8_t enabled;
    if (strcmp(value, "on") == 0) enabled = 1;
    else if (strcmp(value, "off") == 0) enabled = 0;
    else return USB_CONFIG_EDIT_INVALID;
    if (field == 2) config.repeat_enabled = enabled;
    else config.powersaving_enabled = enabled;
    return USB_CONFIG_EDIT_OK;
  }
  if (field == 3) {
    unsigned parsed = 0;
    if (!usbConfigParseUnsigned(value, 0, 240, parsed) ||
        (parsed != 0 && (parsed < 2 || (parsed & 1)))) return USB_CONFIG_EDIT_INVALID;
    config.advert_interval_minutes = (uint8_t)parsed;
    return USB_CONFIG_EDIT_OK;
  }
  if (field == 4) {
    unsigned parsed = 0;
    if (!usbConfigParseUnsigned(value, 0, 168, parsed) ||
        (parsed != 0 && parsed < 3)) return USB_CONFIG_EDIT_INVALID;
    config.flood_advert_interval_hours = (uint8_t)parsed;
    return USB_CONFIG_EDIT_OK;
  }
  return USB_CONFIG_EDIT_UNKNOWN;
}

// Called only by the physical USB serial line handler. Diagnostic commands
// deliberately pass through to their existing USB-only dispatcher.
inline bool usbMenuHandleLine(UsbMenuState& state, const char* line,
                              UsbMenuAction& action, uint8_t& page) {
  action = USB_MENU_NOT_HANDLED;
  page = state.page;
  if (!line) return false;

  if (!state.active) {
    if (strcmp(line, "menu") != 0) return false;
    state.active = true;
    state.page = 0;
    page = 0;
    action = USB_MENU_SHOW_HOME;
    return true;
  }

  if (strncmp(line, "diag", 4) == 0 && (line[4] == 0 || line[4] == ' ')) {
    return false;
  }

  if (strcmp(line, "exit") == 0 || strcmp(line, "quit") == 0) {
    state.active = false;
    state.page = 0;
    page = 0;
    action = USB_MENU_EXIT;
    return true;
  }

  if (strcmp(line, "menu") == 0 || strcmp(line, "help") == 0 ||
      strcmp(line, "?") == 0 || strcmp(line, "0") == 0 ||
      strcmp(line, "back") == 0) {
    state.page = 0;
    page = 0;
    action = USB_MENU_SHOW_HOME;
    return true;
  }

  if (state.page == 9 && strcmp(line, "save") == 0) {
    action = USB_MENU_SAVE;
    return true;
  }

  if (line[0] >= '1' && line[0] <= '9' && line[1] == 0) {
    state.page = (uint8_t)(line[0] - '0');
    page = state.page;
    action = USB_MENU_SHOW_PAGE;
    return true;
  }

  action = USB_MENU_INVALID;
  return true;
}
