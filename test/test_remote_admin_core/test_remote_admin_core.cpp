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
  EXPECT_TRUE(meshcore::remote_admin::isValidPassword("a", 16));
  EXPECT_TRUE(meshcore::remote_admin::isValidPassword("123456789012345", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("1234567890123456", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("has space", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("tab\tvalue", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword("line\nfeed", 16));
  EXPECT_FALSE(meshcore::remote_admin::isValidPassword(NULL, 16));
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
