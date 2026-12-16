#include <gtest/gtest.h>
#include "helpers/RemoteAdminCore.h"

TEST(RemoteAdminCore, ParsesOnlyExactOnOffTokens) {
  uint8_t value = 9;
  EXPECT_TRUE(meshcore::remote_admin::parseOnOff("on", value));
  EXPECT_EQ(value, 1);
  EXPECT_TRUE(meshcore::remote_admin::parseOnOff("off", value));
  EXPECT_EQ(value, 0);
  EXPECT_FALSE(meshcore::remote_admin::parseOnOff("ON", value));
  EXPECT_FALSE(meshcore::remote_admin::parseOnOff("onward", value));
  EXPECT_FALSE(meshcore::remote_admin::parseOnOff("", value));
  EXPECT_FALSE(meshcore::remote_admin::parseOnOff(NULL, value));
}

TEST(RemoteAdminCore, ValidatesPasswordStorageAndPrintableAscii) {
  EXPECT_TRUE(meshcore::remote_admin::isValidPassword("!", 16));
  EXPECT_TRUE(meshcore::remote_admin::isValidPassword("~", 16));
  EXPECT_TRUE(meshcore::remote_admin::isValidPassword("123456789012345", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("a", 0));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("a", 1));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("1234567890123456", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword(" ", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("\x1F", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("\x7F", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("\x80", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("has space", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("tab\tvalue", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("line\nfeed", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword(NULL, 16));
}

TEST(RemoteAdminCore, RejectsZeroRemoteCommandTimestamp) {
  EXPECT_FALSE(meshcore::remote_admin::isRemoteCommandTimestampValid(0));
  EXPECT_TRUE(meshcore::remote_admin::isRemoteCommandTimestampValid(1));
}

TEST(RemoteAdminCore, KeepsRadioProfileAndIdentityKeyCommandsLocal) {
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("set radio 910.525,62.5,7,5"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("  set radio 910.525,62.5,7,5"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("tempradio 910.525 62.5 7 5 10"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("set freq 910.525"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("set prv.key 0123456789abcdef"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.post local diagnostic"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.post"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.postage"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.format"));
  EXPECT_TRUE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.format confirm"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand("room.formatter"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand("get radio"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand("set tx 20"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand("set radiox 910.525"));
  EXPECT_FALSE(meshcore::remote_admin::isLocalConsoleOnlyCommand(NULL));
}

TEST(RemoteAdminCore, ParsesStrictUnsignedIntegers) {
  uint32_t value = 999;
  EXPECT_TRUE(meshcore::remote_admin::parseUint32Strict("0", value));
  EXPECT_EQ(value, 0U);
  EXPECT_TRUE(meshcore::remote_admin::parseUint32Strict("120", value));
  EXPECT_EQ(value, 120U);
  EXPECT_TRUE(meshcore::remote_admin::parseUint32Strict("4294967295", value));
  EXPECT_EQ(value, 4294967295U);
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("-5", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("+42", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict(" 42", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("42 ", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("60abc", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("abc", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict("4294967296", value));
  EXPECT_FALSE(meshcore::remote_admin::parseUint32Strict(NULL, value));
}

TEST(RemoteAdminCore, ValidatesAdvertIntervalBoundaries) {
  uint8_t half_mins = 99;
  EXPECT_TRUE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("0", half_mins));
  EXPECT_EQ(half_mins, 0U);
  EXPECT_TRUE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("60", half_mins));
  EXPECT_EQ(half_mins, 30U);
  EXPECT_TRUE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("61", half_mins));
  EXPECT_EQ(half_mins, 30U);
  EXPECT_TRUE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("240", half_mins));
  EXPECT_EQ(half_mins, 120U);

  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("1", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("59", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("241", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("4294967295", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("4294967296", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("-1", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("60m", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes("", half_mins));
  EXPECT_FALSE(meshcore::remote_admin::parseLocalAdvertIntervalMinutes(NULL, half_mins));

  uint8_t hours = 99;
  EXPECT_TRUE(meshcore::remote_admin::parseFloodAdvertIntervalHours("0", hours));
  EXPECT_EQ(hours, 0U);
  EXPECT_TRUE(meshcore::remote_admin::parseFloodAdvertIntervalHours("3", hours));
  EXPECT_EQ(hours, 3U);
  EXPECT_TRUE(meshcore::remote_admin::parseFloodAdvertIntervalHours("168", hours));
  EXPECT_EQ(hours, 168U);

  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("1", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("2", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("169", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("256", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("4294967295", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("-1", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("24h", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours("", hours));
  EXPECT_FALSE(meshcore::remote_admin::parseFloodAdvertIntervalHours(NULL, hours));
}

TEST(RemoteAdminCore, StripsAndReflectsCompanionPrefix) {
  char cmd_buf[] = "01|get status";
  char reply_buf[32] = {};
  char* cmd = cmd_buf;
  char* reply = reply_buf;
  EXPECT_TRUE(meshcore::remote_admin::stripCompanionPrefix(cmd, reply));
  EXPECT_STREQ(cmd, "get status");
  EXPECT_EQ(reply - reply_buf, 3);
  EXPECT_EQ(memcmp(reply_buf, "01|", 3), 0);

  char short_buf[] = "01|a";
  cmd = short_buf;
  reply = reply_buf;
  EXPECT_FALSE(meshcore::remote_admin::stripCompanionPrefix(cmd, reply));
  EXPECT_EQ(cmd, short_buf);
}

TEST(RemoteAdminCore, RoomCommandSurfaceIsolatesRepeaterCommands) {
  using meshcore::remote_admin::RoomCliCommand;
  using meshcore::remote_admin::classifyRoomCliCommand;

  EXPECT_EQ(classifyRoomCliCommand("room.post hello"), RoomCliCommand::RoomPost);
  EXPECT_EQ(classifyRoomCliCommand("  password secret"), RoomCliCommand::SetAdminPassword);
  EXPECT_EQ(classifyRoomCliCommand("set guest.password none"), RoomCliCommand::SetGuestPassword);
  EXPECT_EQ(classifyRoomCliCommand("set allow.read.only on"), RoomCliCommand::SetAllowReadOnly);
  EXPECT_EQ(classifyRoomCliCommand("get guest.password"), RoomCliCommand::GetGuestPassword);
  EXPECT_EQ(classifyRoomCliCommand("get allow.read.only"), RoomCliCommand::GetAllowReadOnly);
  EXPECT_EQ(classifyRoomCliCommand("get status"), RoomCliCommand::GetStatus);
  EXPECT_EQ(classifyRoomCliCommand("status"), RoomCliCommand::GetStatus);
  EXPECT_EQ(classifyRoomCliCommand("setperm aabbccdd 3"), RoomCliCommand::SetPerm);
  EXPECT_EQ(classifyRoomCliCommand("get public.key"), RoomCliCommand::GetPublicKey);
  EXPECT_EQ(classifyRoomCliCommand("get role"), RoomCliCommand::GetRole);
  EXPECT_EQ(classifyRoomCliCommand("get name"), RoomCliCommand::GetName);
  EXPECT_EQ(classifyRoomCliCommand("set name RoomTest"), RoomCliCommand::SetName);
  EXPECT_EQ(classifyRoomCliCommand("advert"), RoomCliCommand::Advert);
  EXPECT_EQ(classifyRoomCliCommand("advert.zerohop"), RoomCliCommand::AdvertZeroHop);
  EXPECT_EQ(classifyRoomCliCommand("get radio"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("ver"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("clock sync"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("time 1765840000"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("set lat 45.5"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("set lon -73.5"), RoomCliCommand::SafeCommonReadOrOp);
  EXPECT_EQ(classifyRoomCliCommand("get advert.interval"), RoomCliCommand::GetAdvertInterval);
  EXPECT_EQ(classifyRoomCliCommand("set advert.interval 60"), RoomCliCommand::SetAdvertInterval);
  EXPECT_EQ(classifyRoomCliCommand("get flood.advert.interval"), RoomCliCommand::GetFloodAdvertInterval);
  EXPECT_EQ(classifyRoomCliCommand("set flood.advert.interval 24"), RoomCliCommand::SetFloodAdvertInterval);
  EXPECT_EQ(classifyRoomCliCommand("reboot"), RoomCliCommand::SafeCommonReadOrOp);

  // Repeater-only mutators/commands must return RepeaterOnly ("Error: please set on Repeater").
  EXPECT_EQ(classifyRoomCliCommand("set owner.info Owner"), RoomCliCommand::RepeaterOnly);
  EXPECT_EQ(classifyRoomCliCommand("set repeat off"), RoomCliCommand::RepeaterOnly);
  EXPECT_EQ(classifyRoomCliCommand("set powersaving on"), RoomCliCommand::RepeaterOnly);
  EXPECT_EQ(classifyRoomCliCommand("set tx 20"), RoomCliCommand::RepeaterOnly);
  EXPECT_EQ(classifyRoomCliCommand("neighbors"), RoomCliCommand::RepeaterOnly);
  EXPECT_EQ(classifyRoomCliCommand("discover.neighbors"), RoomCliCommand::RepeaterOnly);

  // Local-only or secret commands must return LocalOnly.
  EXPECT_EQ(classifyRoomCliCommand("get prv.key"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("get acl"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("set radio 910.525,62.5,7,5"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("set freq 910.525"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("set prv.key 0123"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("erase"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("room.format confirm"), RoomCliCommand::LocalOnly);
  EXPECT_EQ(classifyRoomCliCommand("diag status"), RoomCliCommand::LocalOnly);

  // Unknown/malformed commands fail closed as Unknown.
  EXPECT_EQ(classifyRoomCliCommand("room.postage"), RoomCliCommand::Unknown);
  EXPECT_EQ(classifyRoomCliCommand(""), RoomCliCommand::Unknown);
  EXPECT_EQ(classifyRoomCliCommand(NULL), RoomCliCommand::Unknown);
}

TEST(RemoteAdminCore, ValidatesNodeNameBoundsAndForbiddenChars) {
  EXPECT_TRUE(meshcore::remote_admin::isValidNodeName("A", 32));
  EXPECT_TRUE(meshcore::remote_admin::isValidNodeName("BP1 Room", 32));
  EXPECT_TRUE(meshcore::remote_admin::isValidNodeName("1234567890123456789012345678901", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("A", 0));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("A", 1));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad[Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad]Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad\\Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad:Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad,Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad?Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("Bad*Name", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName("12345678901234567890123456789012", 32));
  EXPECT_FALSE(meshcore::remote_admin::isValidNodeName(NULL, 32));
}

TEST(RemoteAdminCore, CredentialStateNeverReturnsCredentialMaterial) {
  EXPECT_STREQ(meshcore::remote_admin::credentialState("secret"), "configured");
  EXPECT_STREQ(meshcore::remote_admin::credentialState(""), "not set");
  EXPECT_STREQ(meshcore::remote_admin::credentialState(NULL), "not set");
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
