#include <gtest/gtest.h>
#include "helpers/ClockFloorCore.h"

using meshcore::clock_floor::PersistedClockFloor;
using meshcore::clock_floor::computeRestoredEpoch;
using meshcore::clock_floor::isValidRecord;
using meshcore::clock_floor::kClockFloorMagic;
using meshcore::clock_floor::kVolatileRtcDefaultEpoch;
using meshcore::clock_floor::shouldPersistFloor;

TEST(ClockFloorCore, RejectsCorruptAndPreBaselineRecords) {
  PersistedClockFloor valid = { kClockFloorMagic, kVolatileRtcDefaultEpoch + 1U, ~(kVolatileRtcDefaultEpoch + 1U) };
  EXPECT_TRUE(isValidRecord(valid));

  PersistedClockFloor bad_magic = valid;
  bad_magic.magic ^= 0x01U;
  EXPECT_FALSE(isValidRecord(bad_magic));

  PersistedClockFloor bad_inv = valid;
  bad_inv.inv_epoch ^= 0x80000000U;
  EXPECT_FALSE(isValidRecord(bad_inv));

  PersistedClockFloor zero_epoch = { kClockFloorMagic, 0U, ~0U };
  EXPECT_FALSE(isValidRecord(zero_epoch));

  PersistedClockFloor at_default = { kClockFloorMagic, kVolatileRtcDefaultEpoch, ~kVolatileRtcDefaultEpoch };
  EXPECT_FALSE(isValidRecord(at_default));
}

TEST(ClockFloorCore, RestoresHighestFloorWithoutRegressionOrWraparound) {
  EXPECT_EQ(computeRestoredEpoch(kVolatileRtcDefaultEpoch, 0U, 0U, 0U), kVolatileRtcDefaultEpoch);
  EXPECT_EQ(computeRestoredEpoch(kVolatileRtcDefaultEpoch, kVolatileRtcDefaultEpoch, 0U, 0U),
            kVolatileRtcDefaultEpoch);

  EXPECT_EQ(computeRestoredEpoch(kVolatileRtcDefaultEpoch,
                                 kVolatileRtcDefaultEpoch + 100U,
                                 kVolatileRtcDefaultEpoch + 500U,
                                 kVolatileRtcDefaultEpoch + 250U),
            kVolatileRtcDefaultEpoch + 501U);

  // Never regress when hardware/current RTC is already ahead of persisted floors.
  const uint32_t ahead_rtc = 1800000000U;
  EXPECT_EQ(computeRestoredEpoch(ahead_rtc, ahead_rtc - 1U, ahead_rtc - 10U, ahead_rtc - 100U),
            ahead_rtc);

  // Equal to current RTC bumps by +1 to avoid duplicate second on reboot.
  EXPECT_EQ(computeRestoredEpoch(ahead_rtc, ahead_rtc, 0U, 0U), ahead_rtc + 1U);

  // UINT32_MAX saturates instead of wrapping around to 0.
  EXPECT_EQ(computeRestoredEpoch(ahead_rtc, 0xFFFFFFFFU, 0U, 0U), 0xFFFFFFFFU);
}

TEST(ClockFloorCore, PersistsOnlyWhenValidAndAdvancingOrForced) {
  EXPECT_FALSE(shouldPersistFloor(0U, 0U, true));
  EXPECT_FALSE(shouldPersistFloor(kVolatileRtcDefaultEpoch, 0U, true));

  const uint32_t saved = 1797400000U;
  EXPECT_TRUE(shouldPersistFloor(saved, 0U, false));
  EXPECT_FALSE(shouldPersistFloor(saved, saved, false));
  EXPECT_FALSE(shouldPersistFloor(saved - 5U, saved, false));
  EXPECT_TRUE(shouldPersistFloor(saved + 1U, saved, false));

  // Forced reboot snapshot still writes even when equal to saved floor,
  // provided epoch exceeds the volatile baseline.
  EXPECT_TRUE(shouldPersistFloor(saved, saved, true));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
