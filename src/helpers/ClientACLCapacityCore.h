#pragma once
#include <stddef.h>
#include <stdint.h>

// Select the least-active non-administrator for contact-table eviction.
// Return -1 when every existing entry is an administrator.
template <typename ClientArray>
static inline int clientACLFindEvictionCandidate(const ClientArray& clients,
    size_t count, uint8_t role_mask, uint8_t admin_role) {
  int oldest = -1;
  uint32_t oldest_activity = UINT32_MAX;
  for (size_t i = 0; i < count; i++) {
    if ((clients[i].permissions & role_mask) == admin_role) continue;
    if (oldest < 0 || clients[i].last_activity < oldest_activity) {
      oldest = (int)i;
      oldest_activity = clients[i].last_activity;
    }
  }
  return oldest;
}
