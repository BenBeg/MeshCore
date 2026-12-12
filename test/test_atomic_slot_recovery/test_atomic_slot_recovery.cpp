#include <gtest/gtest.h>
#include <cstring>
#include <vector>
#include <chrono>
#include <iostream>
#include <cstdlib>
#include <fstream>
#include "../../src/helpers/AtomicSlotCore.h"
#include "../../src/helpers/RoomFsMountCore.h"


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


TEST(AtomicSlotBenchmark, ACLPayloadValidationAcrossContactLoads) {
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
    uint32_t hash = 2166136261UL;
    for (uint16_t i = 0; i < contacts; i++) {
      hash = atomicSlotHashUpdate(hash, payload.data() + (size_t)i * kRecordSize, kRecordSize);
    }
    auto run_pass = [&]() {
      size_t offset = 0;
      bool ok = atomicSlotReadPayload(contacts, kRecordSize, hash, scratch,
        [&](uint8_t* out, size_t length) {
          memcpy(out, payload.data() + offset, length);
          offset += length;
          return true;
        },
        [](const uint8_t* data, size_t) { return data[39] == 0xFF; },
        [](const uint8_t*, size_t) { return true; });
      if (ok) completed++;
      return ok;
    };

    const auto start_time = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < kIterations; i++) {
      ASSERT_TRUE(run_pass());
      ASSERT_TRUE(run_pass()); // production does a validation pass and a load pass
    }
    const auto elapsed = std::chrono::steady_clock::now() - start_time;
    const double total_ms = std::chrono::duration<double, std::milli>(elapsed).count();
    const double two_pass_us = total_ms * 1000.0 / kIterations;
    if (const char* output_path = std::getenv("MESHCORE_BENCH_OUTPUT")) {
      std::ofstream output(output_path, std::ios::app);
      if (output) output << "[ACL_HOST_BENCH] contacts=" << contacts
                         << " iterations=" << kIterations
                         << " bytes_per_pass=" << (size_t)contacts * kRecordSize
                         << " validation_pass_us=" << two_pass_us / 2.0
                         << " two_pass_us=" << two_pass_us << "\\n";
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
