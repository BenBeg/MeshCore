#include <gtest/gtest.h>
#include "../../src/helpers/AtomicSlotCore.h"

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

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
