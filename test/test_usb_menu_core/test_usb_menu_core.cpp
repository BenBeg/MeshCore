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

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
