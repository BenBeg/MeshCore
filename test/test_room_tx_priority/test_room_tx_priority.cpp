#include <gtest/gtest.h>
#include "helpers/RoomTxPriority.h"
#include "helpers/StaticPoolPacketManager.h"

TEST(RoomTxPriority, YieldsToDirectAndMaximumDepthRepeaterForwarding) {
  PacketQueue queue(3);
  mesh::Packet room_packet, long_path_repeater_packet, direct_repeater_packet;

  ASSERT_TRUE(queue.add(&room_packet, ROOM_TX_PRIORITY, 0));
  ASSERT_TRUE(queue.add(&long_path_repeater_packet, 63, 0));
  ASSERT_TRUE(queue.add(&direct_repeater_packet, 0, 0));

  EXPECT_EQ(&direct_repeater_packet, queue.get(0));
  EXPECT_EQ(&long_path_repeater_packet, queue.get(0));
  EXPECT_EQ(&room_packet, queue.get(0));
}

TEST(RoomTxPriority, ScheduledRoomPacketWaitsUntilEligible) {
  PacketQueue queue(2);
  mesh::Packet room_packet, repeater_packet;

  ASSERT_TRUE(queue.add(&room_packet, ROOM_TX_PRIORITY, 100));
  ASSERT_TRUE(queue.add(&repeater_packet, 63, 0));

  EXPECT_EQ(&repeater_packet, queue.get(0));
  EXPECT_EQ(nullptr, queue.get(99));
  EXPECT_EQ(&room_packet, queue.get(100));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
