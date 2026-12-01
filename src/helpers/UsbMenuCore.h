#pragma once

#include <stdint.h>
#include <string.h>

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
  UsbMenuState() : active(false), page(0) {}
};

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
      strcmp(line, "?") == 0 || strcmp(line, "0") == 0) {
    state.page = 0;
    page = 0;
    action = USB_MENU_SHOW_HOME;
    return true;
  }

  if (strcmp(line, "back") == 0) {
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
