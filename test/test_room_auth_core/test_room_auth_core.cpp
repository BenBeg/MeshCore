#include <gtest/gtest.h>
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

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
