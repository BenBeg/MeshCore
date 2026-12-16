#pragma once
#include <stdint.h>
#include <stddef.h>

// Shared atomic-slot transaction used by firmware and host fault-injection tests.
// The inactive slot is never made authoritative here; callers switch generation
// and active-slot metadata only after this helper reports verified success.
template <typename Storage, typename Header, typename Record, typename GetRecord, typename Verify>
bool atomicSlotWriteVerified(Storage& storage, const char* path,
    const Header& header, uint16_t count, GetRecord get_record, Verify verify) {
  if (storage.exists(path) && !storage.remove(path)) return false;
  if (!storage.openWrite(path)) return false;

  bool success = storage.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) == sizeof(header);
  Record record;
  for (uint16_t i = 0; success && i < count; i++) {
    success = get_record(i, record) &&
      storage.write(reinterpret_cast<const uint8_t*>(&record), sizeof(record)) == sizeof(record);
  }

  bool flushed = storage.flush();
  bool closed = storage.close();
  if (!success || !flushed || !closed) return false;
  return verify(path, header, count);
}


// Commit an empty generation before retiring old ACL snapshots. If the
// empty generation commits but cleanup fails, it remains authoritative.
template <typename Storage, typename CommitEmpty, typename ClearMemory>
bool atomicSlotClearVerified(Storage& storage, const char* stale_path,
    const char* legacy_path, CommitEmpty commit_empty, ClearMemory clear_memory) {
  if (!commit_empty()) return false;
  clear_memory();
  bool success = true;
  if (storage.exists(stale_path) && !storage.remove(stale_path)) success = false;
  if (storage.exists(legacy_path) && !storage.remove(legacy_path)) success = false;
  return success;
}


static inline uint32_t atomicSlotHashUpdate(uint32_t hash, const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    hash ^= data[i];
    hash *= 16777619UL;
  }
  return hash;
}

// Read and validate a fixed-size payload before the caller publishes staged
// records. read_record fills the scratch buffer; validate_record rejects
// malformed records; stage_record may populate caller-owned temporary state.
// A false return means the caller must discard all staged state.
template <typename ReadRecord, typename ValidateRecord, typename StageRecord>
bool atomicSlotReadPayload(uint16_t count, size_t record_size,
    uint32_t expected_hash, uint8_t* scratch, ReadRecord read_record,
    ValidateRecord validate_record, StageRecord stage_record) {
  if (!record_size || !scratch) return false;
  uint32_t hash = 2166136261UL;
  for (uint16_t i = 0; i < count; i++) {
    if (!read_record(scratch, record_size) ||
        !validate_record(scratch, record_size)) return false;
    hash = atomicSlotHashUpdate(hash, scratch, record_size);
    if (!stage_record(scratch, record_size)) return false;
  }
  return hash == expected_hash;
}

// Validate a complete fixed-record file, including its header, payload hash,
// record semantics and exact EOF. The caller's header is published only after
// the entire file has passed; a failed read leaves it unchanged.
template <typename File, typename Header, typename ValidateHeader,
          typename GetCount, typename GetHash, typename ValidateRecord>
bool atomicSlotReadValidatedFile(File& file, Header* header_out, size_t record_size,
    uint8_t* scratch, ValidateHeader validate_header, GetCount get_count,
    GetHash get_hash, ValidateRecord validate_record) {
  Header header;
  if (file.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) != sizeof(header)) return false;
  if (!validate_header(header)) return false;
  bool ok = atomicSlotReadPayload(get_count(header), record_size, get_hash(header),
    scratch,
    [&file](uint8_t* out, size_t length) {
      return file.read(out, length) == length;
    },
    validate_record,
    [](const uint8_t*, size_t) { return true; });
  if (!ok || file.available() != 0) return false;
  if (header_out) *header_out = header;
  return true;
}

// Return the newer valid slot using wrap-safe serial-number ordering.
// Equal generations deterministically prefer slot 0.
inline uint8_t atomicSlotNewest(bool valid0, uint32_t generation0,
                                bool valid1, uint32_t generation1) {
  if (!valid0) return valid1 ? 1 : 0;
  if (!valid1) return 0;
  // Serial-number arithmetic avoids implementation-defined unsigned-to-signed
  // conversion and remains correct across uint32_t generation rollover.
  uint32_t delta = generation1 - generation0;
  return (delta != 0 && delta < 0x80000000UL) ? 1 : 0;
}

// Try the preferred validated slot, then the other validated slot if the
// second-pass read fails. The callback must stage data and publish only when
// it returns true, so a failed attempt cannot leak partial state.
template <typename Load>
bool atomicSlotLoadWithFallback(bool valid0, bool valid1, uint8_t preferred, Load load) {
  if (preferred > 1) return false;
  if (preferred == 0) {
    if (valid0 && load(0)) return true;
    return valid1 && load(1);
  }
  if (valid1 && load(1)) return true;
  return valid0 && load(0);
}



inline bool atomicSlotLegacyRecordCount(uint32_t file_size, uint16_t record_size,
                                        uint16_t max_records, uint16_t* count) {
  if (!record_size || !count || file_size % record_size != 0) return false;
  uint32_t records = file_size / record_size;
  if (records > max_records) return false;
  *count = (uint16_t)records;
  return true;
}

// One-time legacy migration transaction. The legacy snapshot remains intact
// until the replacement atomic slot has been fully written and verified.
// Cleanup is best-effort after commit: a leftover legacy file is harmless
// because future boots select the atomic slot and never fall back to legacy.
template <typename Storage, typename LoadLegacy, typename HasLegacyData,
          typename SaveAtomic, typename DiscardFailedAtomic>
bool atomicSlotMigrateLegacy(Storage& storage, const char* legacy_path,
    LoadLegacy load_legacy, HasLegacyData has_legacy_data, SaveAtomic save_atomic,
    DiscardFailedAtomic discard_failed_atomic) {
  if (!load_legacy()) return false;
  if (!has_legacy_data()) return true;
  if (!save_atomic()) {
    // Initial migration starts with no atomic slots. Remove a partial target
    // so the intact legacy source can be retried on the next boot.
    discard_failed_atomic();
    return false;
  }
  if (storage.exists(legacy_path)) storage.remove(legacy_path);
  return true;
}

// Legacy migration is permitted only when neither atomic slot validates and
// neither atomic-slot path exists. Existing invalid slot files are evidence
// of prior state and must fail closed rather than resurrecting stale legacy data.
inline bool atomicSlotShouldMigrateLegacy(bool valid0, bool valid1,
                                          bool slot0_exists, bool slot1_exists) {
  return !valid0 && !valid1 && !slot0_exists && !slot1_exists;
}
