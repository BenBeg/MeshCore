#pragma once
#include <stddef.h>
#include <stdint.h>

namespace meshcore {
namespace clock_floor {

constexpr uint32_t kClockFloorMagic = 0x4D434C4BU;
constexpr uint32_t kVolatileRtcDefaultEpoch = 1715770351U;

struct PersistedClockFloor {
  uint32_t magic;
  uint32_t epoch;
  uint32_t inv_epoch;
};

// Verify record magic, inverted redundancy check, and minimum valid epoch.
inline bool isValidRecord(const PersistedClockFloor& rec) {
  return rec.magic == kClockFloorMagic &&
         rec.inv_epoch == ~rec.epoch &&
         rec.epoch > kVolatileRtcDefaultEpoch;
}

// Compute the highest valid RTC floor without regressing or wrapping UINT32_MAX.
inline uint32_t computeRestoredEpoch(uint32_t current_rtc, uint32_t persisted_epoch,
                                     uint32_t max_post_epoch, uint32_t discovery_mod_epoch) {
  uint32_t floor = persisted_epoch;
  if (max_post_epoch > floor) floor = max_post_epoch;
  if (discovery_mod_epoch > floor) floor = discovery_mod_epoch;
  if (floor <= kVolatileRtcDefaultEpoch || floor < current_rtc) {
    return current_rtc;
  }
  return floor == 0xFFFFFFFFU ? 0xFFFFFFFFU : (floor + 1U);
}

// Persist only valid post-default epochs when forced or strictly advancing.
inline bool shouldPersistFloor(uint32_t epoch, uint32_t saved_floor, bool force) {
  if (epoch <= kVolatileRtcDefaultEpoch) return false;
  return force || epoch > saved_floor;
}

}  // namespace clock_floor
}  // namespace meshcore
