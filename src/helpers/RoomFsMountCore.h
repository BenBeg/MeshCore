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

// Persist a newly generated identity and activate it only after a successful
// read-back that matches the candidate. The caller retains control of storage
// paths and identity generation; this helper centralizes the safety invariant.
template <typename Identity, typename SaveIdentity, typename LoadIdentity>
bool identitySaveAndVerify(const Identity& candidate, Identity& verified,
                           SaveIdentity save_identity, LoadIdentity load_identity) {
  if (!save_identity(candidate)) return false;
  Identity readback;
  if (!load_identity(readback) || !readback.matches(candidate)) return false;
  verified = readback;
  return true;
}

// Exact production Room files created on shared filesystems (ESP32, RP2040, STM32).
// Clearing only these files preserves Repeater identity, prefs, contacts, and regions.
static const char* const kSharedRoomStorageFiles[] = {
  "/room_prefs.json",
  "/room_prefs.bak",
  "/room_prefs.tmp",
  "/room_contacts",
  "/room_contacts.0",
  "/room_contacts.1",
  "/room_posts.a",
  "/room_posts.b"
};

template <typename ExistsFn, typename RemoveFn>
bool clearSharedRoomFiles(ExistsFn exists_fn, RemoveFn remove_fn) {
  for (size_t i = 0; i < sizeof(kSharedRoomStorageFiles) / sizeof(kSharedRoomStorageFiles[0]); ++i) {
    const char* path = kSharedRoomStorageFiles[i];
    if (exists_fn(path) && !remove_fn(path)) {
      return false;
    }
  }
  return true;
}
