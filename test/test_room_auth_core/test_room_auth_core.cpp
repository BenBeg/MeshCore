#include <gtest/gtest.h>
#include "helpers/ReplyEchoGuard.h"
#include "helpers/RoomAuthCore.h"

TEST(RoomAuth, AcceptsPrintableNonSpacePasswordWithinStorageLimit) {
  EXPECT_TRUE(roomPasswordIsValid("a"));
  EXPECT_TRUE(roomPasswordIsValid("A1!bc_09"));
  EXPECT_TRUE(roomPasswordIsValid("123456789012345"));
}

TEST(RoomAuth, RejectsEmptyOverlengthAndWhitespacePasswords) {
  EXPECT_FALSE(roomPasswordIsValid(""));
  EXPECT_FALSE(roomPasswordIsValid("1234567890123456"));
  EXPECT_FALSE(roomPasswordIsValid("has space"));
  EXPECT_FALSE(roomPasswordIsValid("tab\tvalue"));
  EXPECT_FALSE(roomPasswordIsValid("line\nfeed"));
  EXPECT_FALSE(roomPasswordIsValid("caf\xC3\xA9"));
  EXPECT_FALSE(roomPasswordIsValid(NULL));
}

TEST(RoomAuth, EmptyGuestPasswordNeverAuthenticates) {
  EXPECT_TRUE(roomPasswordMatches("admin", "admin"));
  EXPECT_FALSE(roomPasswordMatches("", ""));
  EXPECT_FALSE(roomPasswordMatches("", "guest"));
  EXPECT_FALSE(roomPasswordMatches("guest", ""));
  EXPECT_FALSE(roomPasswordMatches(NULL, "guest"));
  EXPECT_FALSE(roomPasswordMatches("guest", NULL));
}

TEST(RoomAuth, GuestPasswordCanBeExplicitlyCleared) {
  EXPECT_TRUE(roomGuestPasswordShouldClear("none"));
  EXPECT_FALSE(roomGuestPasswordShouldClear("None"));
  EXPECT_FALSE(roomGuestPasswordShouldClear("guest"));
  EXPECT_FALSE(roomGuestPasswordShouldClear(NULL));
}

TEST(RoomSecurity, ReplyEchoGuardTracksRecentRepliesAndRejectsEcho) {
  ReplyEchoGuard guard;
  const uint8_t reply1[] = { 0x10, 0x20, 0x30, 0x40, 0x04, 'O', 'K' };
  const uint8_t modified[] = { 0x10, 0x20, 0x30, 0x40, 0x04, 'o', 'K' };

  EXPECT_FALSE(guard.matches(reply1, sizeof(reply1)));
  guard.note(reply1, sizeof(reply1));
  EXPECT_TRUE(guard.matches(reply1, sizeof(reply1)));
  EXPECT_FALSE(guard.matches(modified, sizeof(modified)));
  EXPECT_FALSE(guard.matches(reply1, sizeof(reply1) - 1));
}

TEST(RoomSecurity, ReplyEchoGuardRingBufferEvictsAfterSixteenNotes) {
  ReplyEchoGuard guard;
  const uint8_t first[] = { 0x01, 0x00, 0x00, 0x00, 0x04, 'f', 'i', 'r', 's', 't' };
  guard.note(first, sizeof(first));
  EXPECT_TRUE(guard.matches(first, sizeof(first)));

  uint8_t entry[7] = { 0x02, 0x00, 0x00, 0x00, 0x04, 'a', '0' };
  for (uint8_t i = 0; i < 16; i++) {
    entry[5] = (uint8_t)('A' + i);
    entry[6] = (uint8_t)('0' + (i % 10));
    guard.note(entry, sizeof(entry));
  }

  EXPECT_FALSE(guard.matches(first, sizeof(first)));
  entry[5] = (uint8_t)('A' + 15);
  entry[6] = (uint8_t)('0' + (15 % 10));
  EXPECT_TRUE(guard.matches(entry, sizeof(entry)));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
