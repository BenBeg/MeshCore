#pragma once

#include <stdint.h>
#include <stddef.h>

// On-disk envelope for the Repeater's existing NodePrefs JSON serializer.
// The JSON payload remains byte-for-byte compatible with the phone/CLI model;
// this header only adds transaction metadata around it.
static const uint32_t NODE_PREFS_SLOT_MAGIC = 0x4E505332UL; // "NPS2"
static const uint16_t NODE_PREFS_SLOT_VERSION = 1;
static const uint32_t NODE_PREFS_SLOT_MAX_PAYLOAD = 4096;

struct NodePrefsSlotHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t header_size;
  uint32_t generation;
  uint32_t payload_size;
  uint32_t payload_hash;
  uint32_t header_hash;
};
static_assert(sizeof(NodePrefsSlotHeader) == 24, "NodePrefs slot header layout changed");

inline uint32_t nodePrefsSlotHashUpdate(uint32_t hash, const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    hash ^= data[i];
    hash *= 16777619UL;
  }
  return hash;
}

inline uint32_t nodePrefsSlotHash(const uint8_t* data, size_t len) {
  return nodePrefsSlotHashUpdate(2166136261UL, data, len);
}

// Require a JSON object root without changing ConfigSerializer's public parser.
// The parser treats EOF before its first token as an empty success; this guard
// prevents an interrupted empty legacy file from being migrated as defaults.
// The stream is rewound so the normal parser/checksum pass sees every byte.
template <typename Seek, typename Read>
inline bool nodePrefsSeekJsonObject(Seek seek, Read read, uint32_t offset) {
  if (!seek(offset)) return false;
  int value;
  do {
    value = read();
  } while (value >= 0 &&
           (value == ' ' || value == '\t' || value == '\r' || value == '\n'));
  return value == '{' && seek(offset);
}

// Read a complete fixed-size field even when the underlying filesystem returns
// short positive reads. A zero/negative read before completion is a hard error.
template <typename Read>
inline bool nodePrefsReadExact(Read read, uint8_t* dest, size_t len) {
  size_t offset = 0;
  while (offset < len) {
    int got = read(dest + offset, len - offset);
    if (got <= 0 || (size_t)got > len - offset) return false;
    offset += (size_t)got;
  }
  return true;
}

inline void nodePrefsSlotSealHeader(NodePrefsSlotHeader& header) {
  header.magic = NODE_PREFS_SLOT_MAGIC;
  header.version = NODE_PREFS_SLOT_VERSION;
  header.header_size = (uint16_t)sizeof(NodePrefsSlotHeader);
  header.header_hash = nodePrefsSlotHash(
    reinterpret_cast<const uint8_t*>(&header), offsetof(NodePrefsSlotHeader, header_hash));
}

inline bool nodePrefsSlotHeaderValid(const NodePrefsSlotHeader& header, uint32_t file_size) {
  if (header.magic != NODE_PREFS_SLOT_MAGIC ||
      header.version != NODE_PREFS_SLOT_VERSION ||
      header.header_size != sizeof(NodePrefsSlotHeader) ||
      header.payload_size == 0 ||
      header.payload_size > NODE_PREFS_SLOT_MAX_PAYLOAD ||
      file_size != (uint32_t)sizeof(NodePrefsSlotHeader) + header.payload_size) {
    return false;
  }
  return header.header_hash == nodePrefsSlotHash(
    reinterpret_cast<const uint8_t*>(&header), offsetof(NodePrefsSlotHeader, header_hash));
}

inline bool nodePrefsSlotHeaderEqual(const NodePrefsSlotHeader& a,
                                     const NodePrefsSlotHeader& b) {
  return a.magic == b.magic &&
         a.version == b.version &&
         a.header_size == b.header_size &&
         a.generation == b.generation &&
         a.payload_size == b.payload_size &&
         a.payload_hash == b.payload_hash &&
         a.header_hash == b.header_hash;
}

// Serial-number arithmetic is wrap-safe as long as generations never differ
// by half the uint32_t range. Equal/ambiguous generations prefer slot zero.
inline uint8_t nodePrefsSlotNewest(bool valid0, uint32_t generation0,
                                   bool valid1, uint32_t generation1) {
  if (!valid0) return valid1 ? 1 : 0;
  if (!valid1) return 0;
  uint32_t delta = generation1 - generation0;
  return (delta != 0 && delta < 0x80000000UL) ? 1 : 0;
}

template <typename LoadSlot>
inline bool nodePrefsSlotLoadNewest(bool valid0, uint32_t generation0,
                                    bool valid1, uint32_t generation1,
                                    LoadSlot load_slot, uint8_t* loaded_slot) {
  const uint8_t preferred = nodePrefsSlotNewest(valid0, generation0, valid1, generation1);
  const bool preferred_valid = preferred == 0 ? valid0 : valid1;
  if (preferred_valid && load_slot(preferred)) {
    if (loaded_slot) *loaded_slot = preferred;
    return true;
  }
  const uint8_t fallback = (uint8_t)(1 - preferred);
  const bool fallback_valid = fallback == 0 ? valid0 : valid1;
  if (fallback_valid && load_slot(fallback)) {
    if (loaded_slot) *loaded_slot = fallback;
    return true;
  }
  return false;
}

template <typename RemoveInactive, typename WritePayload,
          typename FinalizeHeader, typename VerifyReadback>
bool nodePrefsSlotCommitInactive(RemoveInactive remove_inactive,
                                 WritePayload write_payload,
                                 FinalizeHeader finalize_header,
                                 VerifyReadback verify_readback) {
  // Keep the transaction order explicit and injectable for native tests.
  // The caller supplies only the inactive slot; the active slot is never
  // touched by this sequence.
  if (!remove_inactive()) return false;
  if (!write_payload()) return false;
  if (!finalize_header()) return false;
  return verify_readback();
}
