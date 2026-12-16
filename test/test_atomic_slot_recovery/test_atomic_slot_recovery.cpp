#include <gtest/gtest.h>
#include <cstring>
#include <vector>
#include <chrono>
#include <iostream>
#include <cstdlib>
#include <fstream>
#include "../../src/helpers/AtomicSlotCore.h"
#include "../../src/helpers/RoomFsMountCore.h"

struct FakeACLSlotHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t count;
  uint32_t generation;
  uint32_t payload_hash;
  uint32_t header_hash;
};

class FakeACLSlotReadFile {
public:
  std::vector<uint8_t> bytes;
  size_t position = 0;
  size_t fail_after = (size_t)-1;

  size_t read(uint8_t* out, size_t length) {
    if (position >= fail_after || position >= bytes.size()) return 0;
    size_t count = bytes.size() - position;
    if (count > length) count = length;
    if (count > fail_after - position) count = fail_after - position;
    if (count) memcpy(out, bytes.data() + position, count);
    position += count;
    return count;
  }

  int available() const {
    return position < bytes.size() ? (int)(bytes.size() - position) : 0;
  }
};

class FakeACLSlotReadView {
  const uint8_t* bytes;
  size_t length;
  size_t position = 0;
public:
  FakeACLSlotReadView(const uint8_t* data, size_t size) : bytes(data), length(size) {}
  size_t read(uint8_t* out, size_t requested) {
    if (position >= length) return 0;
    size_t count = length - position;
    if (count > requested) count = requested;
    memcpy(out, bytes + position, count);
    position += count;
    return count;
  }
  int available() const { return position < length ? (int)(length - position) : 0; }
};

static bool fakeACLHeaderValid(const FakeACLSlotHeader& header) {
  return header.magic == 0x41434C32UL && header.version == 1 &&
         header.count <= 32 &&
         header.header_hash == atomicSlotHashUpdate(
           2166136261UL, reinterpret_cast<const uint8_t*>(&header),
           offsetof(FakeACLSlotHeader, header_hash));
}

static FakeACLSlotReadFile makeFakeACLSlotFile() {
  FakeACLSlotReadFile file;
  const uint8_t records[2][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}};
  FakeACLSlotHeader header = {};
  header.magic = 0x41434C32UL;
  header.version = 1;
  header.count = 2;
  header.payload_hash = atomicSlotHashUpdate(
    atomicSlotHashUpdate(2166136261UL, records[0], sizeof(records[0])),
    records[1], sizeof(records[1]));
  header.header_hash = atomicSlotHashUpdate(
    2166136261UL, reinterpret_cast<const uint8_t*>(&header),
    offsetof(FakeACLSlotHeader, header_hash));
  file.bytes.resize(sizeof(header) + sizeof(records));
  memcpy(file.bytes.data(), &header, sizeof(header));
  memcpy(file.bytes.data() + sizeof(header), records, sizeof(records));
  return file;
}

static bool readFakeACLSlot(FakeACLSlotReadFile& file, FakeACLSlotHeader* output) {
  uint8_t scratch[4];
  return atomicSlotReadValidatedFile<FakeACLSlotReadFile, FakeACLSlotHeader>(
    file, output, sizeof(scratch), scratch, fakeACLHeaderValid,
    [](const FakeACLSlotHeader& header) { return header.count; },
    [](const FakeACLSlotHeader& header) { return header.payload_hash; },
    [](const uint8_t* record, size_t) { return record[0] != 0; });
}




TEST(AtomicSlotRecovery, WholeACLSlotReaderPublishesHeaderOnlyAfterCompleteValidation) {
  FakeACLSlotReadFile file = makeFakeACLSlotFile();
  FakeACLSlotHeader output = {};
  output.magic = 0xDEADBEEFUL;
  ASSERT_TRUE(readFakeACLSlot(file, &output));
  EXPECT_EQ(0x41434C32UL, output.magic);
  EXPECT_EQ(2, output.count);
  EXPECT_EQ(0, file.available());
}

TEST(AtomicSlotRecovery, WholeACLSlotReaderRejectsShortHeaderAndInvalidHeaderFields) {
  FakeACLSlotReadFile short_header = makeFakeACLSlotFile();
  short_header.fail_after = 5;
  FakeACLSlotHeader output = {};
  output.magic = 0xDEADBEEFUL;
  EXPECT_FALSE(readFakeACLSlot(short_header, &output));
  EXPECT_EQ(0xDEADBEEFUL, output.magic); // output is not published on failure

  FakeACLSlotReadFile bad_magic = makeFakeACLSlotFile();
  FakeACLSlotHeader header;
  memcpy(&header, bad_magic.bytes.data(), sizeof(header));
  header.magic = 0;
  header.header_hash = atomicSlotHashUpdate(
    2166136261UL, reinterpret_cast<const uint8_t*>(&header),
    offsetof(FakeACLSlotHeader, header_hash));
  memcpy(bad_magic.bytes.data(), &header, sizeof(header));
  EXPECT_FALSE(readFakeACLSlot(bad_magic, nullptr));

  FakeACLSlotReadFile bad_version = makeFakeACLSlotFile();
  memcpy(&header, bad_version.bytes.data(), sizeof(header));
  header.version++;
  header.header_hash = atomicSlotHashUpdate(
    2166136261UL, reinterpret_cast<const uint8_t*>(&header),
    offsetof(FakeACLSlotHeader, header_hash));
  memcpy(bad_version.bytes.data(), &header, sizeof(header));
  EXPECT_FALSE(readFakeACLSlot(bad_version, nullptr));

  FakeACLSlotReadFile bad_count = makeFakeACLSlotFile();
  memcpy(&header, bad_count.bytes.data(), sizeof(header));
  header.count = 33;
  header.header_hash = atomicSlotHashUpdate(
    2166136261UL, reinterpret_cast<const uint8_t*>(&header),
    offsetof(FakeACLSlotHeader, header_hash));
  memcpy(bad_count.bytes.data(), &header, sizeof(header));
  EXPECT_FALSE(readFakeACLSlot(bad_count, nullptr));

  FakeACLSlotReadFile bad_header_hash = makeFakeACLSlotFile();
  bad_header_hash.bytes[offsetof(FakeACLSlotHeader, header_hash)] ^= 0x01;
  EXPECT_FALSE(readFakeACLSlot(bad_header_hash, nullptr));
}

TEST(AtomicSlotRecovery, WholeACLSlotReaderRejectsPayloadReadFailureAtEveryRecordBoundary) {
  for (size_t fail_at = 0; fail_at < 2; fail_at++) {
    FakeACLSlotReadFile file = makeFakeACLSlotFile();
    file.fail_after = sizeof(FakeACLSlotHeader) + fail_at * 4 + 2;
    EXPECT_FALSE(readFakeACLSlot(file, nullptr)) << "record " << fail_at;
  }
}

TEST(AtomicSlotRecovery, WholeACLSlotReaderRejectsBadRecordsChecksumAndTrailingBytes) {
  FakeACLSlotReadFile bad_record = makeFakeACLSlotFile();
  bad_record.bytes[sizeof(FakeACLSlotHeader)] = 0;
  EXPECT_FALSE(readFakeACLSlot(bad_record, nullptr));

  FakeACLSlotReadFile bad_payload_hash = makeFakeACLSlotFile();
  bad_payload_hash.bytes[sizeof(FakeACLSlotHeader) + 1] ^= 0x40;
  EXPECT_FALSE(readFakeACLSlot(bad_payload_hash, nullptr));

  FakeACLSlotReadFile trailing = makeFakeACLSlotFile();
  trailing.bytes.push_back(0xA5);
  EXPECT_FALSE(readFakeACLSlot(trailing, nullptr));
}

TEST(AtomicSlotRecovery, PayloadReaderAcceptsCompleteChecksummedPayload) {
  const uint8_t records[2][3] = {{1, 2, 3}, {4, 5, 6}};
  uint32_t hash = atomicSlotHashUpdate(2166136261UL, records[0], 3);
  hash = atomicSlotHashUpdate(hash, records[1], 3);
  size_t index = 0;
  uint8_t scratch[3] = {};
  std::vector<uint8_t> staged;
  bool ok = atomicSlotReadPayload(2, sizeof(scratch), hash, scratch,
    [&](uint8_t* out, size_t length) {
      memcpy(out, records[index++], length);
      return true;
    },
    [](const uint8_t*, size_t) { return true; },
    [&](const uint8_t* data, size_t length) {
      staged.insert(staged.end(), data, data + length);
      return true;
    });
  EXPECT_TRUE(ok);
  EXPECT_EQ(6u, staged.size());
  EXPECT_EQ(1, staged[0]);
  EXPECT_EQ(6, staged[5]);
}

TEST(AtomicSlotRecovery, PayloadReaderRejectsReadFailureAtEveryRecordBoundary) {
  const uint8_t records[3][2] = {{1, 2}, {3, 4}, {5, 6}};
  const uint32_t hash = atomicSlotHashUpdate(
    atomicSlotHashUpdate(atomicSlotHashUpdate(2166136261UL, records[0], 2), records[1], 2),
    records[2], 2);
  for (size_t fail_at = 0; fail_at < 3; fail_at++) {
    size_t index = 0;
    uint8_t scratch[2] = {};
    bool ok = atomicSlotReadPayload(3, sizeof(scratch), hash, scratch,
      [&](uint8_t* out, size_t length) {
        if (index == fail_at) { index++; return false; }
        memcpy(out, records[index++], length);
        return true;
      },
      [](const uint8_t*, size_t) { return true; },
      [](const uint8_t*, size_t) { return true; });
    EXPECT_FALSE(ok) << "failed record index " << fail_at;
  }
}

TEST(AtomicSlotRecovery, PayloadReaderRejectsInvalidRecordAndHashMismatch) {
  const uint8_t records[2][2] = {{1, 2}, {3, 4}};
  const uint32_t hash = atomicSlotHashUpdate(
    atomicSlotHashUpdate(2166136261UL, records[0], 2), records[1], 2);
  uint8_t scratch[2] = {};
  size_t index = 0;
  bool invalid_record = atomicSlotReadPayload(2, sizeof(scratch), hash, scratch,
    [&](uint8_t* out, size_t length) {
      memcpy(out, records[index++], length);
      return true;
    },
    [](const uint8_t* data, size_t) { return data[0] != 3; },
    [](const uint8_t*, size_t) { return true; });
  EXPECT_FALSE(invalid_record);

  index = 0;
  bool wrong_hash = atomicSlotReadPayload(2, sizeof(scratch), hash ^ 1U, scratch,
    [&](uint8_t* out, size_t length) {
      memcpy(out, records[index++], length);
      return true;
    },
    [](const uint8_t*, size_t) { return true; },
    [](const uint8_t*, size_t) { return true; });
  EXPECT_FALSE(wrong_hash);
}

TEST(AtomicSlotRecovery, PayloadReaderRejectsInvalidScratchAndZeroRecordSize) {
  EXPECT_FALSE(atomicSlotReadPayload(0, 0, 2166136261UL, nullptr,
    [](uint8_t*, size_t) { return true; },
    [](const uint8_t*, size_t) { return true; },
    [](const uint8_t*, size_t) { return true; }));
  uint8_t scratch[1] = {};
  EXPECT_FALSE(atomicSlotReadPayload(0, 1, 0, scratch,
    [](uint8_t*, size_t) { return true; },
    [](const uint8_t*, size_t) { return true; },
    [](const uint8_t*, size_t) { return true; }));
}


TEST(AtomicSlotBenchmark, ACLWholeFileValidationAcrossContactLoads) {
  static const size_t kRecordSize = 136;
  static const uint16_t kMaxContacts = 32;
  static const uint16_t kScenarios[] = {0, 1, 16, 32};
  static const unsigned kIterations = 5000;
  std::vector<uint8_t> payload(kRecordSize * kMaxContacts);
  for (size_t i = 0; i < payload.size(); i++) payload[i] = (uint8_t)(i * 37U + 11U);
  for (uint16_t i = 0; i < kMaxContacts; i++) payload[(size_t)i * kRecordSize + 39] = 0xFF;

  uint8_t scratch[kRecordSize];
  volatile uint32_t completed = 0;
  for (uint16_t contacts : kScenarios) {
    const size_t payload_size = (size_t)contacts * kRecordSize;
    uint32_t payload_hash = 2166136261UL;
    for (uint16_t i = 0; i < contacts; i++) {
      payload_hash = atomicSlotHashUpdate(payload_hash,
        payload.data() + (size_t)i * kRecordSize, kRecordSize);
    }
    FakeACLSlotHeader header = {};
    header.magic = 0x41434C32UL;
    header.version = 1;
    header.count = contacts;
    header.generation = 1;
    header.payload_hash = payload_hash;
    header.header_hash = atomicSlotHashUpdate(
      2166136261UL, reinterpret_cast<const uint8_t*>(&header),
      offsetof(FakeACLSlotHeader, header_hash));

    std::vector<uint8_t> file_bytes(sizeof(header) + payload_size);
    memcpy(file_bytes.data(), &header, sizeof(header));
    if (payload_size) memcpy(file_bytes.data() + sizeof(header), payload.data(), payload_size);

    auto run_pass = [&]() {
      FakeACLSlotReadView file(file_bytes.data(), file_bytes.size());
      FakeACLSlotHeader verified = {};
      bool ok = atomicSlotReadValidatedFile<FakeACLSlotReadView, FakeACLSlotHeader>(
        file, &verified, kRecordSize, scratch, fakeACLHeaderValid,
        [](const FakeACLSlotHeader& value) { return value.count; },
        [](const FakeACLSlotHeader& value) { return value.payload_hash; },
        [](const uint8_t* data, size_t) { return data[39] == 0xFF; });
      if (ok) completed++;
      return ok;
    };

    const auto start_time = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < kIterations; i++) {
      ASSERT_TRUE(run_pass());
      ASSERT_TRUE(run_pass()); // production validates a slot, then re-reads to load it
    }
    const double total_ms = std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now() - start_time).count();
    const double two_pass_us = total_ms * 1000.0 / kIterations;
    if (const char* output_path = std::getenv("MESHCORE_BENCH_OUTPUT")) {
      std::ofstream output(output_path, std::ios::app);
      if (output) output << "[ACL_HOST_BENCH] contacts=" << contacts
                         << " iterations=" << kIterations
                         << " bytes_per_pass=" << sizeof(header) + payload_size
                         << " validation_pass_us=" << two_pass_us / 2.0
                         << " two_pass_us=" << two_pass_us << "\n";
    }
  }
  EXPECT_EQ(2U * kIterations * (sizeof(kScenarios) / sizeof(kScenarios[0])), completed);
}

TEST(AtomicSlotRecovery, SelectsOnlyValidSlot) {
  EXPECT_EQ(0, atomicSlotNewest(true, 4, false, 9));
  EXPECT_EQ(1, atomicSlotNewest(false, 4, true, 9));
  EXPECT_EQ(0, atomicSlotNewest(false, 4, false, 9));
}

TEST(AtomicSlotRecovery, NewestGenerationAndEqualTie) {
  EXPECT_EQ(1, atomicSlotNewest(true, 4, true, 5));
  EXPECT_EQ(0, atomicSlotNewest(true, 5, true, 5));
  EXPECT_EQ(0, atomicSlotNewest(true, 5, true, 4));
  // An exact half-range difference is ambiguous; deterministic tie policy is slot 0.
  EXPECT_EQ(0, atomicSlotNewest(true, 0, true, 0x80000000UL));
}

TEST(AtomicSlotRecovery, GenerationWraparound) {
  EXPECT_EQ(1, atomicSlotNewest(true, 0xFFFFFFFEUL, true, 1));
  EXPECT_EQ(0, atomicSlotNewest(true, 1, true, 0xFFFFFFFEUL));
}

TEST(AtomicSlotRecovery, FallsBackWhenNewestSecondReadFails) {
  uint8_t attempts[2] = {0, 0};
  bool ok = atomicSlotLoadWithFallback(true, true, 1, [&](uint8_t slot) {
    attempts[slot]++;
    return slot == 0;
  });
  EXPECT_TRUE(ok);
  EXPECT_EQ(1, attempts[1]);
  EXPECT_EQ(1, attempts[0]);
}

TEST(AtomicSlotRecovery, DoesNotAttemptInvalidFallback) {
  uint8_t attempts = 0;
  bool ok = atomicSlotLoadWithFallback(true, false, 0, [&](uint8_t) {
    attempts++;
    return false;
  });
  EXPECT_FALSE(ok);
  EXPECT_EQ(1, attempts);
}

TEST(AtomicSlotRecovery, BothSlotsInvalid) {
  uint8_t attempts = 0;
  bool ok = atomicSlotLoadWithFallback(false, false, 0, [&](uint8_t) {
    attempts++;
    return true;
  });
  EXPECT_FALSE(ok);
  EXPECT_EQ(0, attempts);
}


TEST(AtomicSlotRecovery, LegacyMigrationOnlyWhenBothAtomicSlotsAreAbsent) {
  EXPECT_TRUE(atomicSlotShouldMigrateLegacy(false, false, false, false));
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(true, false, false, false));
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(false, true, false, false));
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(true, true, true, true));
  // Even an invalid/corrupt atomic file blocks legacy fallback. Otherwise an
  // older legacy snapshot could resurrect contacts revoked by a newer save.
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(false, false, true, false));
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(false, false, false, true));
  EXPECT_FALSE(atomicSlotShouldMigrateLegacy(false, false, true, true));
}


TEST(RoomFsMountSafety, FormatsOnlyACompletelyErasedRegion) {
  uint8_t buffer[4] = {};
  std::vector<uint8_t> flash(11, 0xFF);
  auto read = [&flash](uint8_t* out, uint32_t offset, uint32_t length) -> int {
    if (offset + length > flash.size()) return -1;
    memcpy(out, flash.data() + offset, length);
    return (int)length;
  };
  EXPECT_TRUE(roomFlashRegionIsErased((uint32_t)flash.size(), buffer, sizeof(buffer), read));

  flash[9] = 0x00;  // programmed data in the final partial chunk
  EXPECT_FALSE(roomFlashRegionIsErased((uint32_t)flash.size(), buffer, sizeof(buffer), read));

  auto read_error = [](uint8_t*, uint32_t, uint32_t) -> int { return -1; };
  EXPECT_FALSE(roomFlashRegionIsErased(8, buffer, sizeof(buffer), read_error));
  EXPECT_FALSE(roomFlashRegionIsErased(8, buffer, 0, read));
  EXPECT_FALSE(roomFlashRegionIsErased(8, nullptr, sizeof(buffer), read));
}

TEST(IdentityProvisioning, ExistingUnreadableIdentityIsNeverReplaced) {
  EXPECT_TRUE(identityMayBeProvisioned(false, false));  // first boot
  EXPECT_FALSE(identityMayBeProvisioned(true, false));  // already loaded
  EXPECT_FALSE(identityMayBeProvisioned(false, true)); // file exists but failed validation
  EXPECT_FALSE(identityMayBeProvisioned(true, true));
}


struct FakeIdentityForProvisioning {
  uint32_t value = 0;
  bool matches(const FakeIdentityForProvisioning& other) const { return value == other.value; }
};

TEST(IdentityProvisioning, ActivatesOnlyAfterVerifiedSaveAndReadBack) {
  FakeIdentityForProvisioning candidate{0x12345678};
  FakeIdentityForProvisioning verified;
  FakeIdentityForProvisioning stored;
  bool saved = false;
  bool ok = identitySaveAndVerify(candidate, verified,
    [&](const FakeIdentityForProvisioning& value) {
      stored = value;
      saved = true;
      return true;
    },
    [&](FakeIdentityForProvisioning& value) {
      value = stored;
      return true;
    });
  EXPECT_TRUE(ok);
  EXPECT_TRUE(saved);
  EXPECT_TRUE(verified.matches(candidate));
}

TEST(IdentityProvisioning, FailedSaveDoesNotAttemptReadBack) {
  FakeIdentityForProvisioning candidate{7}, verified;
  bool loaded = false;
  bool ok = identitySaveAndVerify(candidate, verified,
    [](const FakeIdentityForProvisioning&) { return false; },
    [&](FakeIdentityForProvisioning&) { loaded = true; return true; });
  EXPECT_FALSE(ok);
  EXPECT_FALSE(loaded);
}

TEST(IdentityProvisioning, FailedOrMismatchedReadBackDoesNotActivateIdentity) {
  FakeIdentityForProvisioning candidate{7}, verified{99};
  bool read_failed = identitySaveAndVerify(candidate, verified,
    [](const FakeIdentityForProvisioning&) { return true; },
    [](FakeIdentityForProvisioning&) { return false; });
  EXPECT_FALSE(read_failed);
  EXPECT_EQ(99u, verified.value);

  bool mismatch = identitySaveAndVerify(candidate, verified,
    [](const FakeIdentityForProvisioning&) { return true; },
    [](FakeIdentityForProvisioning& value) { value.value = 8; return true; });
  EXPECT_FALSE(mismatch);
  EXPECT_EQ(99u, verified.value);
}


class FakeLegacyMigrationStorage {
public:
  bool legacy_exists = true;
  bool atomic_slot_exists = false;
  bool fail_remove = false;
  bool exists(const char* path) {
    return strcmp(path, "/legacy") == 0 ? legacy_exists : atomic_slot_exists;
  }
  bool remove(const char* path) {
    if (fail_remove) return false;
    if (strcmp(path, "/legacy") == 0) legacy_exists = false;
    else atomic_slot_exists = false;
    return true;
  }
};


TEST(AtomicSlotRecovery, LegacyACLRecordCountRejectsTruncationAndCapacityOverflow) {
  uint16_t count = 99;
  EXPECT_TRUE(atomicSlotLegacyRecordCount(0, 136, 32, &count));
  EXPECT_EQ(0, count);
  EXPECT_TRUE(atomicSlotLegacyRecordCount(136, 136, 32, &count));
  EXPECT_EQ(1, count);
  EXPECT_TRUE(atomicSlotLegacyRecordCount(32U * 136U, 136, 32, &count));
  EXPECT_EQ(32, count);
  EXPECT_FALSE(atomicSlotLegacyRecordCount(135, 136, 32, &count));
  EXPECT_FALSE(atomicSlotLegacyRecordCount(33U * 136U, 136, 32, &count));
  EXPECT_FALSE(atomicSlotLegacyRecordCount(136, 0, 32, &count));
  EXPECT_FALSE(atomicSlotLegacyRecordCount(136, 136, 32, nullptr));
}


TEST(AtomicSlotRecovery, TruncatedLegacyACLIsNotMigratedOrDeleted) {
  FakeLegacyMigrationStorage storage;
  uint16_t expected_records = 0;
  bool save_called = false;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    [&]() { return atomicSlotLegacyRecordCount(135, 136, 32, &expected_records); },
    []() { return true; },
    [&]() { save_called = true; return true; },
    []() {});
  EXPECT_FALSE(migrated);
  EXPECT_FALSE(save_called);
  EXPECT_TRUE(storage.legacy_exists);
  EXPECT_FALSE(storage.atomic_slot_exists);
}

TEST(AtomicSlotRecovery, OversizedLegacyACLIsNotMigratedOrDeleted) {
  FakeLegacyMigrationStorage storage;
  uint16_t expected_records = 0;
  bool save_called = false;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    [&]() { return atomicSlotLegacyRecordCount(33U * 136U, 136, 32, &expected_records); },
    []() { return true; },
    [&]() { save_called = true; return true; },
    []() {});
  EXPECT_FALSE(migrated);
  EXPECT_FALSE(save_called);
  EXPECT_TRUE(storage.legacy_exists);
  EXPECT_FALSE(storage.atomic_slot_exists);
}

TEST(AtomicSlotRecovery, FailedInitialMigrationRemovesPartialSlotButPreservesLegacy) {
  FakeLegacyMigrationStorage storage;
  bool loaded = false;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    [&]() { loaded = true; return true; },
    []() { return true; },
    [&]() { storage.atomic_slot_exists = true; return false; },
    [&]() { storage.remove("/slot0"); });
  EXPECT_FALSE(migrated);
  EXPECT_TRUE(loaded);
  EXPECT_TRUE(storage.legacy_exists);
  EXPECT_FALSE(storage.atomic_slot_exists);
}

TEST(AtomicSlotRecovery, FailedPartialSlotCleanupKeepsLegacyAndFailsClosed) {
  FakeLegacyMigrationStorage storage;
  storage.fail_remove = true;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    []() { return true; },
    []() { return true; },
    [&]() { storage.atomic_slot_exists = true; return false; },
    [&]() { storage.remove("/slot0"); });
  EXPECT_FALSE(migrated);
  EXPECT_TRUE(storage.legacy_exists);
  EXPECT_TRUE(storage.atomic_slot_exists); // fail-closed on next boot
}

TEST(AtomicSlotRecovery, LegacyMigrationRemovesSourceOnlyAfterSuccessfulCommit) {
  FakeLegacyMigrationStorage storage;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    []() { return true; },
    []() { return true; },
    [&]() { storage.atomic_slot_exists = true; return true; },
    []() {});
  EXPECT_TRUE(migrated);
  EXPECT_TRUE(storage.atomic_slot_exists);
  EXPECT_FALSE(storage.legacy_exists);
}

TEST(AtomicSlotRecovery, LegacyCleanupFailureLeavesCommittedSlotAuthoritative) {
  FakeLegacyMigrationStorage storage;
  storage.fail_remove = true;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    []() { return true; },
    []() { return true; },
    [&]() { storage.atomic_slot_exists = true; return true; },
    []() {});
  EXPECT_TRUE(migrated);
  EXPECT_TRUE(storage.atomic_slot_exists);
  EXPECT_TRUE(storage.legacy_exists); // next boot must prefer atomic slot
}

TEST(AtomicSlotRecovery, EmptyLegacyStoreDoesNotCreateAnAtomicSlot) {
  FakeLegacyMigrationStorage storage;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    []() { return true; },
    []() { return false; },
    [&]() { storage.atomic_slot_exists = true; return true; },
    []() {});
  EXPECT_TRUE(migrated);
  EXPECT_FALSE(storage.atomic_slot_exists);
  EXPECT_TRUE(storage.legacy_exists);
}

TEST(AtomicSlotRecovery, FailedLegacyLoadDoesNotWriteOrRemoveAnything) {
  FakeLegacyMigrationStorage storage;
  bool save_called = false;
  bool migrated = atomicSlotMigrateLegacy(storage, "/legacy",
    []() { return false; },
    []() { return true; },
    [&]() { save_called = true; return true; },
    []() {});
  EXPECT_FALSE(migrated);
  EXPECT_FALSE(save_called);
  EXPECT_TRUE(storage.legacy_exists);
  EXPECT_FALSE(storage.atomic_slot_exists);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
