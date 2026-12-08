#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "helpers/RoomSequence.h"

struct __attribute__((packed)) RoomJournalHeaderCore {
  uint32_t magic;
  uint16_t version;
  uint16_t record_size;
  uint32_t generation;
  uint16_t base_count;
  uint32_t base_checksum;
  uint32_t checksum;
};

template <size_t PubKeySize, size_t MaxText>
struct __attribute__((packed)) RoomJournalRecordV1Core {
  uint32_t sequence;
  uint32_t timestamp;
  uint8_t author[PubKeySize];
  uint16_t text_len;
  char text[MaxText];
  uint32_t checksum;
};

template <size_t PubKeySize, size_t MaxText>
struct __attribute__((packed)) RoomJournalRecordCore {
  uint32_t sequence;
  uint32_t timestamp;
  uint32_t origin_timestamp;
  uint8_t author[PubKeySize];
  uint16_t text_len;
  char text[MaxText];
  uint32_t checksum;
};

static inline uint32_t roomJournalHashUpdate(uint32_t hash, const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    hash ^= data[i];
    hash *= 16777619UL;
  }
  return hash;
}

static inline uint32_t roomJournalHash(const uint8_t* data, size_t len) {
  return roomJournalHashUpdate(2166136261UL, data, len);
}

// Compare a persisted origin identifier and payload with an incoming retry.
// Returns 1 for an exact retry, -1 for a timestamp collision, and 0 otherwise.
static inline int roomJournalCompareOrigin(uint32_t stored_timestamp,
    const uint8_t* stored_author, const char* stored_text, size_t stored_text_len,
    const uint8_t* author, uint32_t origin_timestamp, const char* text,
    size_t author_size) {
  if (!stored_timestamp || stored_timestamp != origin_timestamp || !stored_author ||
      !stored_text || !author || !text || memcmp(stored_author, author, author_size) != 0) return 0;
  const size_t text_len = strlen(text);
  return stored_text_len == text_len && memcmp(stored_text, text, text_len) == 0 ? 1 : -1;
}

template <typename Record>
static inline int roomJournalFindOrigin(const Record* records, size_t count,
    const uint8_t* author, uint32_t origin_timestamp, const char* text) {
  if (!records || !author || !text || !origin_timestamp) return 0;
  for (size_t i = 0; i < count; i++) {
    const Record& record = records[i];
    int match = roomJournalCompareOrigin(record.origin_timestamp, record.author,
        record.text, record.text_len, author, origin_timestamp, text, sizeof(record.author));
    if (match) return match;
  }
  return 0;
}

template <typename Record>
static inline bool roomJournalRecordValid(const Record& record) {
  return record.text_len > 0 && record.text_len <= sizeof(record.text) &&
    record.checksum == roomJournalHash(reinterpret_cast<const uint8_t*>(&record),
                                       offsetof(Record, checksum));
}

struct RoomJournalScanResult {
  bool valid;
  bool needs_compact;
  bool has_sequence;
  uint32_t last_sequence;
  uint16_t valid_records;
};

// Select the newest valid journal and retry the other validated slot if the
// preferred slot fails its second-pass load. 0xFF means no slot was loaded.
inline uint8_t roomJournalNewestSlot(bool valid0, uint32_t generation0,
                                     bool valid1, uint32_t generation1) {
  if (!valid0) return valid1 ? 1 : 0xFF;
  if (!valid1) return 0;
  return roomSequenceIsNewer(generation1, generation0) ? 1 : 0;
}

template <typename Load>
uint8_t roomJournalLoadWithFallback(bool valid0, uint32_t generation0,
                                    bool valid1, uint32_t generation1, Load load) {
  uint8_t preferred = roomJournalNewestSlot(valid0, generation0, valid1, generation1);
  if (preferred == 0xFF) return 0xFF;
  if (load(preferred)) return preferred;
  uint8_t fallback = 1 - preferred;
  bool fallback_valid = fallback == 0 ? valid0 : valid1;
  return fallback_valid && load(fallback) ? fallback : 0xFF;
}

inline bool roomJournalCanInitializeEmpty(bool slot0_exists, bool slot1_exists) {
  return !slot0_exists && !slot1_exists;
}

// read_record must read exactly one record from the current sequential position.
// The scanner is shared by firmware and host tests; the caller owns the file.
template <typename Header, typename Record, typename ReadRecord, typename OnRecord>
RoomJournalScanResult roomJournalScan(const Header& header, uint32_t file_size,
                                      uint32_t expected_magic, uint16_t expected_version,
                                      uint16_t max_base_count, ReadRecord read_record,
                                      OnRecord on_record) {
  RoomJournalScanResult result = {false, false, false, 0, 0};
  if (header.magic != expected_magic || header.version != expected_version ||
      header.record_size != sizeof(Record) || header.base_count > max_base_count ||
      header.checksum != roomJournalHash(reinterpret_cast<const uint8_t*>(&header),
                                         offsetof(Header, checksum))) return result;

  const uint32_t base_bytes = (uint32_t)header.base_count * sizeof(Record);
  if (file_size < sizeof(Header) || file_size - sizeof(Header) < base_bytes) return result;

  uint32_t base_hash = 2166136261UL;
  RoomSequenceTracker sequences;
  for (uint16_t i = 0; i < header.base_count; i++) {
    Record record;
    if (!read_record(record) || !roomJournalRecordValid(record)) return result;
    base_hash = roomJournalHashUpdate(base_hash, reinterpret_cast<const uint8_t*>(&record), sizeof(record));
    sequences.observe(record.sequence);
    on_record(record);
    result.valid_records++;
  }
  if (base_hash != header.base_checksum) return result;

  uint32_t remaining = file_size - sizeof(Header) - base_bytes;
  while (remaining > 0) {
    if (remaining < sizeof(Record)) {
      result.needs_compact = true;
      break;
    }
    Record record;
    // With a full record still remaining in the file, a failed read is an I/O
    // failure, not evidence of an interrupted append. Reject this slot so the
    // caller can try the other generation without discarding possibly valid data.
    if (!read_record(record)) return result;
    if (!roomJournalRecordValid(record)) {
      result.needs_compact = true;
      break;
    }
    sequences.observe(record.sequence);
    on_record(record);
    result.valid_records++;
    remaining -= sizeof(Record);
  }

  result.valid = true;
  result.has_sequence = sequences.hasValue();
  result.last_sequence = sequences.value();
  return result;
}


// Storage adapter contract: openRead/openAppend, read, write, seek, size,
// flush, close, exists and remove. Firmware and host fake filesystems use these
// exact transaction functions, so tests exercise production operation order.
template <typename Storage, typename Header, typename Record, typename OnRecord>
RoomJournalScanResult roomJournalVerifySlot(Storage& storage, const char* path,
    uint32_t expected_magic, uint16_t expected_version, uint16_t max_base_count,
    OnRecord on_record, Header* verified_header = nullptr, uint32_t* verified_size = nullptr) {
  RoomJournalScanResult invalid = {false, false, false, 0, 0};
  if (!storage.openRead(path)) return invalid;
  Header header = {};
  if (storage.read(reinterpret_cast<uint8_t*>(&header), sizeof(header)) != sizeof(header)) {
    storage.close();
    return invalid;
  }
  const uint32_t file_size = storage.size();
  RoomJournalScanResult result = roomJournalScan<Header, Record>(
      header, file_size, expected_magic, expected_version, max_base_count,
      [&storage](Record& record) {
        return storage.read(reinterpret_cast<uint8_t*>(&record), sizeof(record)) == sizeof(record);
      }, on_record);
  storage.close();
  if (result.valid) {
    if (verified_header) *verified_header = header;
    if (verified_size) *verified_size = file_size;
  }
  return result;
}

template <typename Storage, typename Record>
bool roomJournalAppendVerified(Storage& storage, const char* path, const Record& record) {
  if (!storage.openAppend(path)) return false;
  bool written = storage.write(reinterpret_cast<const uint8_t*>(&record), sizeof(record)) == sizeof(record);
  bool flushed = storage.flush();
  bool closed = storage.close();
  if (!written || !flushed || !closed) return false;
  if (!storage.openRead(path)) return false;

  // Verify byte-for-byte without allocating a second full Record on the stack.
  // Small reads preserve the exact read-back check while bounding scratch RAM.
  const uint32_t file_size = storage.size();
  const uint8_t* expected = reinterpret_cast<const uint8_t*>(&record);
  uint8_t verify_buffer[32];
  bool verified = file_size >= sizeof(Record) &&
      storage.seek(file_size - sizeof(Record)) &&
      roomJournalRecordValid(record);
  for (size_t offset = 0; verified && offset < sizeof(Record);) {
    const size_t remaining = sizeof(Record) - offset;
    const size_t chunk = remaining < sizeof(verify_buffer) ? remaining : sizeof(verify_buffer);
    verified = storage.read(verify_buffer, chunk) == chunk &&
        memcmp(verify_buffer, expected + offset, chunk) == 0;
    offset += chunk;
  }
  bool verify_closed = storage.close();
  return verified && verify_closed;
}

template <typename Storage, typename Header, typename Record, typename GetRecord>
bool roomJournalCompactVerified(Storage& storage, const char* path,
    uint32_t magic, uint16_t version, uint32_t generation, uint16_t base_count,
    uint16_t max_base_count, GetRecord get_record, uint32_t* resulting_size = nullptr) {
  if (base_count > max_base_count) return false;
  if (storage.exists(path) && !storage.remove(path)) return false;
  Header header = {};
  header.magic = magic;
  header.version = version;
  header.record_size = sizeof(Record);
  header.generation = generation;
  header.base_count = base_count;
  header.base_checksum = 2166136261UL;
  if (!storage.openAppend(path)) return false;
  bool success = storage.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) == sizeof(header);
  for (uint16_t i = 0; success && i < base_count; i++) {
    Record record = {};
    if (!get_record(i, record) || !roomJournalRecordValid(record)) {
      success = false;
      break;
    }
    header.base_checksum = roomJournalHashUpdate(header.base_checksum,
        reinterpret_cast<const uint8_t*>(&record), sizeof(record));
    success = storage.write(reinterpret_cast<const uint8_t*>(&record), sizeof(record)) == sizeof(record);
  }
  if (success) {
    header.checksum = roomJournalHash(reinterpret_cast<const uint8_t*>(&header), offsetof(Header, checksum));
    success = storage.seek(0) &&
        storage.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) == sizeof(header);
  }
  bool flushed = storage.flush();
  bool closed = storage.close();
  if (!success || !flushed || !closed) return false;
  Header verified = {};
  uint32_t verified_size = 0;
  RoomJournalScanResult scan = roomJournalVerifySlot<Storage, Header, Record>(
      storage, path, magic, version, max_base_count, [](const Record&) {},
      &verified, &verified_size);
  if (!scan.valid || scan.needs_compact || scan.valid_records != base_count ||
      verified.generation != generation) return false;
  if (resulting_size) *resulting_size = verified_size;
  return true;
}
