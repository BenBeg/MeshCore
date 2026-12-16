#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include "helpers/RoomFsMountCore.h"

namespace {
struct MockIdentity {
  uint8_t key[32];
  MockIdentity() { memset(key, 0, sizeof(key)); }
  bool matches(const MockIdentity& other) const {
    return memcmp(key, other.key, sizeof(key)) == 0;
  }
};
}  // namespace

TEST(RoomFsMountCore, ValidatesErasedFlashRegionAndHandlesErrors) {
  std::vector<uint8_t> flash(300, 0xFF);
  uint8_t buf[64];

  EXPECT_TRUE(roomFlashRegionIsErased((uint32_t)flash.size(), buf, sizeof(buf),
    [&](uint8_t* dst, uint32_t off, uint32_t len) -> int {
      memcpy(dst, flash.data() + off, len);
      return (int)len;
    }));

  // Non-0xFF at byte 0, chunk boundary (64), and unaligned tail byte (299) must fail closed.
  for (uint32_t pos : { 0U, 64U, 299U }) {
    std::fill(flash.begin(), flash.end(), 0xFF);
    flash[pos] = 0xFE;
    EXPECT_FALSE(roomFlashRegionIsErased((uint32_t)flash.size(), buf, sizeof(buf),
      [&](uint8_t* dst, uint32_t off, uint32_t len) -> int {
        memcpy(dst, flash.data() + off, len);
        return (int)len;
      }));
  }

  // Read error must fail closed even on an erased buffer.
  std::fill(flash.begin(), flash.end(), 0xFF);
  EXPECT_FALSE(roomFlashRegionIsErased((uint32_t)flash.size(), buf, sizeof(buf),
    [&](uint8_t* dst, uint32_t off, uint32_t len) -> int {
      if (off >= 128) return 0;
      memcpy(dst, flash.data() + off, len);
      return (int)len;
    }));

  // Null/empty scratch buffer must fail closed; 0-size region returns true when buffer is valid.
  EXPECT_FALSE(roomFlashRegionIsErased(64, NULL, sizeof(buf),
    [](uint8_t*, uint32_t, uint32_t) -> int { return 0; }));
  EXPECT_FALSE(roomFlashRegionIsErased(64, buf, 0,
    [](uint8_t*, uint32_t, uint32_t) -> int { return 0; }));
  EXPECT_TRUE(roomFlashRegionIsErased(0, buf, sizeof(buf),
    [](uint8_t*, uint32_t, uint32_t) -> int { return 0; }));
}

TEST(RoomFsMountCore, EnforcesIdentityProvisioningTruthTableAndReadback) {
  EXPECT_TRUE(identityMayBeProvisioned(false, false));
  EXPECT_FALSE(identityMayBeProvisioned(false, true));
  EXPECT_FALSE(identityMayBeProvisioned(true, false));
  EXPECT_FALSE(identityMayBeProvisioned(true, true));

  MockIdentity candidate;
  for (size_t i = 0; i < sizeof(candidate.key); ++i) candidate.key[i] = (uint8_t)(i + 1);
  MockIdentity verified;

  EXPECT_FALSE(identitySaveAndVerify(candidate, verified,
    [](const MockIdentity&) { return false; },
    [](MockIdentity&) { return true; }));

  EXPECT_FALSE(identitySaveAndVerify(candidate, verified,
    [](const MockIdentity&) { return true; },
    [](MockIdentity&) { return false; }));

  EXPECT_FALSE(identitySaveAndVerify(candidate, verified,
    [](const MockIdentity&) { return true; },
    [&](MockIdentity& out) {
      out = candidate;
      out.key[31] ^= 0x01;
      return true;
    }));

  EXPECT_TRUE(identitySaveAndVerify(candidate, verified,
    [](const MockIdentity&) { return true; },
    [&](MockIdentity& out) {
      out = candidate;
      return true;
    }));
  EXPECT_TRUE(verified.matches(candidate));
}

TEST(RoomFsMountCore, ClearsOnlySharedRoomFilesAndFailsClosedOnError) {
  std::set<std::string> files = {
    "/prefs.json", "/s_contacts", "/s_contacts.0", "/s_contacts.1",
    "/regions.json", "/clock_floor", "/_main", "/_room",
    "/identity/_main", "/identity/_room",
    "/room_prefs.json", "/room_prefs.bak", "/room_prefs.tmp",
    "/room_contacts", "/room_contacts.0", "/room_contacts.1",
    "/room_posts.a", "/room_posts.b"
  };

  EXPECT_TRUE(clearSharedRoomFiles(
    [&](const char* path) { return files.count(path) > 0; },
    [&](const char* path) { return files.erase(path) > 0; }));

  // Repeater and identity files must be untouched.
  for (const char* kept : {
         "/prefs.json", "/s_contacts", "/s_contacts.0", "/s_contacts.1",
         "/regions.json", "/clock_floor", "/_main", "/_room",
         "/identity/_main", "/identity/_room" }) {
    EXPECT_EQ(files.count(kept), 1U) << kept;
  }
  EXPECT_EQ(files.size(), 10U);

  // Empty FS (no Room files present) succeeds without calling remove.
  EXPECT_TRUE(clearSharedRoomFiles(
    [&](const char* path) { return files.count(path) > 0; },
    [](const char*) { return false; }));

  // Removal failure fails closed.
  files.insert("/room_posts.a");
  EXPECT_FALSE(clearSharedRoomFiles(
    [&](const char* path) { return files.count(path) > 0; },
    [](const char*) { return false; }));
  EXPECT_EQ(files.count("/room_posts.a"), 1U);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
