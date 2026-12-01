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

// Serial-number arithmetic is wrap-safe as long as generations never differ
// by half the uint32_t range. Equal/ambiguous generations prefer slot zero.
inline uint8_t nodePrefsSlotNewest(bool valid0, uint32_t generation0,
                                   bool valid1, uint32_t generation1) {
  if (!valid0) return valid1 ? 1 : 0;
  if (!valid1) return 0;
  uint32_t delta = generation1 - generation0;
  return (delta != 0 && delta < 0x80000000UL) ? 1 : 0;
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
