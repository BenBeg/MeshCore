#include <gtest/gtest.h>
#include "../../src/helpers/UsbMenuCore.h"

TEST(UsbMenuCore, LeavesNormalCliCommandsUntouchedUntilEntered) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  EXPECT_FALSE(usbMenuHandleLine(state, "stats", action, page));
  EXPECT_EQ(USB_MENU_NOT_HANDLED, action);
  EXPECT_FALSE(state.active);
}

TEST(UsbMenuCore, EntersHomeAndNavigatesAllNinePages) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  EXPECT_EQ(USB_MENU_SHOW_HOME, action);
  EXPECT_TRUE(state.active);
  for (uint8_t n = 1; n <= 9; ++n) {
    char line[2] = { (char)('0' + n), 0 };
    ASSERT_TRUE(usbMenuHandleLine(state, line, action, page));
    EXPECT_EQ(USB_MENU_SHOW_PAGE, action);
    EXPECT_EQ(n, page);
    EXPECT_EQ(n, state.page);
  }
}

TEST(UsbMenuCore, SaveIsAvailableOnlyOnSavePage) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "save", action, page));
  EXPECT_EQ(USB_MENU_INVALID, action);
  ASSERT_TRUE(usbMenuHandleLine(state, "9", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "save", action, page));
  EXPECT_EQ(USB_MENU_SAVE, action);
}

TEST(UsbMenuCore, DiagnosticsPassThroughWithoutLeavingMenu) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "7", action, page));
  EXPECT_FALSE(usbMenuHandleLine(state, "diag status", action, page));
  EXPECT_TRUE(state.active);
  EXPECT_EQ(7, state.page);
}

TEST(UsbMenuCore, BackHelpAndZeroReturnHome) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "3", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "back", action, page));
  EXPECT_EQ(USB_MENU_SHOW_HOME, action);
  EXPECT_EQ(0, state.page);
  ASSERT_TRUE(usbMenuHandleLine(state, "help", action, page));
  EXPECT_EQ(USB_MENU_SHOW_HOME, action);
}

TEST(UsbMenuCore, ExitReturnsControlToExistingCli) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "exit", action, page));
  EXPECT_EQ(USB_MENU_EXIT, action);
  EXPECT_FALSE(state.active);
  EXPECT_FALSE(usbMenuHandleLine(state, "stats", action, page));
}

TEST(UsbMenuCore, RejectsMalformedNavigationWithoutChangingPage) {
  UsbMenuState state;
  UsbMenuAction action;
  uint8_t page = 0;
  ASSERT_TRUE(usbMenuHandleLine(state, "menu", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "4", action, page));
  ASSERT_TRUE(usbMenuHandleLine(state, "10", action, page));
  EXPECT_EQ(USB_MENU_INVALID, action);
  EXPECT_EQ(4, state.page);
  ASSERT_TRUE(usbMenuHandleLine(state, " 4", action, page));
  EXPECT_EQ(USB_MENU_INVALID, action);
  EXPECT_EQ(4, state.page);
}


TEST(UsbMenuCore, MenuStateStartsWithoutPendingSetting) {
  UsbMenuState state;
  EXPECT_FALSE(state.active);
  EXPECT_EQ(0, state.page);
  EXPECT_EQ(0, state.edit_field);
}

TEST(UsbMenuCore, StagesOnlySupportedRepeaterSettings) {
  UsbRepeaterConfig cfg = {};
  strcpy(cfg.name, "Repeater");
  cfg.repeat_enabled = 1;
  cfg.advert_interval_minutes = 120;
  cfg.flood_advert_interval_hours = 24;
  cfg.powersaving_enabled = 1;

  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit name Hill_Node"));
  EXPECT_STREQ("Hill_Node", cfg.name);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit repeat off"));
  EXPECT_EQ(0, cfg.repeat_enabled);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit powersaving off"));
  EXPECT_EQ(0, cfg.powersaving_enabled);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit advert.interval 0"));
  EXPECT_EQ(0, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit advert.interval 2"));
  EXPECT_EQ(2, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit advert.interval 60"));
  EXPECT_EQ(60, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit flood.advert.interval 3"));
  EXPECT_EQ(3, cfg.flood_advert_interval_hours);
}

TEST(UsbMenuCore, RejectsInvalidOrOutOfRangeStagedValuesWithoutMutation) {
  UsbRepeaterConfig cfg = {};
  strcpy(cfg.name, "Original");
  cfg.advert_interval_minutes = 120;
  cfg.flood_advert_interval_hours = 24;

  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit name bad[name"));
  EXPECT_STREQ("Original", cfg.name);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit name "));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit repeat yes"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit powersaving 1"));
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit advert.interval 1"));
  EXPECT_EQ(1, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageEdit(cfg, "edit advert.interval 3"));
  EXPECT_EQ(3, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit advert.interval 61"));
  EXPECT_EQ(3, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit advert.interval 241"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit advert.interval 60x"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit advert.interval 999999999999999999999999999"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit flood.advert.interval 2"));
  EXPECT_EQ(24, cfg.flood_advert_interval_hours);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit flood.advert.interval 169"));
}

TEST(UsbMenuCore, MenuValuesStageAdvertisementIntervalWithoutEditCommand) {
  UsbRepeaterConfig cfg = {};
  cfg.advert_interval_minutes = 60;
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "2"));
  EXPECT_EQ(2, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "0"));
  EXPECT_EQ(0, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "1"));
  EXPECT_EQ(1, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "3"));
  EXPECT_EQ(3, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageMenuValue(cfg, 3, "61"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageMenuValue(cfg, 3, "241"));
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 2, "off"));
  EXPECT_EQ(0, cfg.repeat_enabled);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 5, "on"));
  EXPECT_EQ(1, cfg.powersaving_enabled);
}

TEST(UsbMenuCore, AcceptsEveryShortAdvertisementIntervalForUsbLabUse) {
  UsbRepeaterConfig cfg = {};
  for (uint8_t minutes = 1; minutes < 60; ++minutes) {
    char value[4];
    snprintf(value, sizeof(value), "%u", (unsigned)minutes);
    EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, value))
      << "interval " << (unsigned)minutes << " minutes";
    EXPECT_EQ(minutes, cfg.advert_interval_minutes);
  }
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "0"));
  EXPECT_EQ(0, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "60"));
  EXPECT_EQ(60, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageMenuValue(cfg, 3, "61"));
  EXPECT_EQ(USB_CONFIG_EDIT_OK, usbConfigStageMenuValue(cfg, 3, "240"));
  EXPECT_EQ(240, cfg.advert_interval_minutes);
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageMenuValue(cfg, 3, "241"));
}

TEST(UsbMenuCore, StagesRoomCredentialsWithoutExposingOrAcceptingInvalidValues) {
  UsbRoomConfig cfg = {};
  strcpy(cfg.admin_password, "admin-old");
  strcpy(cfg.guest_password, "guest-old");
  cfg.allow_read_only = 0;

  EXPECT_TRUE(usbRoomConfigStageMenuValue(cfg, 1, "new-admin"));
  EXPECT_STREQ("new-admin", cfg.admin_password);
  EXPECT_TRUE(usbRoomConfigStageMenuValue(cfg, 2, "new-guest"));
  EXPECT_STREQ("new-guest", cfg.guest_password);
  EXPECT_TRUE(usbRoomConfigStageMenuValue(cfg, 2, "none"));
  EXPECT_STREQ("", cfg.guest_password);
  EXPECT_TRUE(usbRoomConfigStageMenuValue(cfg, 3, "on"));
  EXPECT_EQ(1, cfg.allow_read_only);
  EXPECT_TRUE(usbRoomConfigStageMenuValue(cfg, 3, "off"));
  EXPECT_EQ(0, cfg.allow_read_only);

  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 1, ""));
  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 1, "1234567890123456"));
  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 1, "contains space"));
  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 2, "bad\nvalue"));
  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 3, "yes"));
  EXPECT_FALSE(usbRoomConfigStageMenuValue(cfg, 4, "ignored"));
  EXPECT_STREQ("new-admin", cfg.admin_password);
  EXPECT_STREQ("", cfg.guest_password);
}

TEST(UsbMenuCore, UnknownEditKeyIsDistinguishedFromInvalidValue) {
  UsbRepeaterConfig cfg = {};
  EXPECT_EQ(USB_CONFIG_EDIT_UNKNOWN, usbConfigStageEdit(cfg, "edit secret hidden"));
  EXPECT_EQ(USB_CONFIG_EDIT_INVALID, usbConfigStageEdit(cfg, "edit repeat maybe"));
}
 
int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
