#pragma once
#include <stdint.h>
#include <stddef.h>

// A failed filesystem mount may be formatted only when every byte in its
// dedicated flash region is confirmed erased. A read error or any programmed
// byte fails closed and preserves the region for recovery.
template <typename ReadChunk>
bool roomFlashRegionIsErased(uint32_t region_size, uint8_t* buffer,
                             size_t buffer_size, ReadChunk read_chunk) {
  if (!buffer || buffer_size == 0) return false;
  uint32_t offset = 0;
  while (offset < region_size) {
    uint32_t chunk = region_size - offset;
    if (chunk > buffer_size) chunk = (uint32_t)buffer_size;
    if (read_chunk(buffer, offset, chunk) <= 0) return false;
    for (uint32_t i = 0; i < chunk; i++) {
      if (buffer[i] != 0xFF) return false;
    }
    offset += chunk;
  }
  return true;
}

// An unreadable identity file must never be treated as a first-boot absence.
inline bool identityMayBeProvisioned(bool identity_loaded, bool identity_file_exists) {
  return !identity_loaded && !identity_file_exists;
}
