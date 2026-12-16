#include <gtest/gtest.h>
#include "helpers/DiagnosticCore.h"

static DiagnosticEvent event(uint32_t t, uint8_t level = DIAG_LEVEL_INFO,
                             uint8_t subsystem = DIAG_SUBSYSTEM_SYSTEM) {
  DiagnosticEvent e = {};
  e.timestamp_ms = t;
  e.level = level;
  e.subsystem = subsystem;
  return e;
}

TEST(DiagnosticEventQueue, PreservesFifoOrderAndCopiesEvents) {
  DiagnosticEventQueue<3> queue;
  DiagnosticEvent first = event(10);
  first.arg0 = 123;
  EXPECT_TRUE(queue.push(first));
  EXPECT_TRUE(queue.push(event(20)));
  first.arg0 = 999;

  DiagnosticEvent out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(10U, out.timestamp_ms);
  EXPECT_EQ(123U, out.arg0);
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(20U, out.timestamp_ms);
  EXPECT_TRUE(queue.empty());
  EXPECT_FALSE(queue.pop(out));
}

TEST(DiagnosticEventQueue, RejectsOverflowWithoutOverwritingEarlierEvents) {
  DiagnosticEventQueue<2> queue;
  EXPECT_TRUE(queue.push(event(1)));
  EXPECT_TRUE(queue.push(event(2)));
  EXPECT_FALSE(queue.push(event(3)));
  EXPECT_EQ(1U, queue.droppedCount());

  DiagnosticEvent out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(1U, out.timestamp_ms);
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(2U, out.timestamp_ms);
  queue.clear();
  EXPECT_EQ(0U, queue.droppedCount());
  EXPECT_TRUE(queue.empty());
}

TEST(DiagnosticEventQueue, WrapsRingIndicesAfterDrain) {
  DiagnosticEventQueue<2> queue;
  DiagnosticEvent out = {};
  EXPECT_TRUE(queue.push(event(1)));
  EXPECT_TRUE(queue.pop(out));
  EXPECT_TRUE(queue.push(event(2)));
  EXPECT_TRUE(queue.push(event(3)));
  EXPECT_TRUE(queue.pop(out));
  EXPECT_EQ(2U, out.timestamp_ms);
  EXPECT_TRUE(queue.pop(out));
  EXPECT_EQ(3U, out.timestamp_ms);
}

TEST(DiagnosticFilter, AppliesVerbosityAndSubsystemMask) {
  DiagnosticFilter filter;
  EXPECT_TRUE(filter.allows(DIAG_LEVEL_ERROR, DIAG_SUBSYSTEM_RADIO));
  EXPECT_TRUE(filter.allows(DIAG_LEVEL_WARN, DIAG_SUBSYSTEM_ROOM));
  EXPECT_FALSE(filter.allows(DIAG_LEVEL_INFO, DIAG_SUBSYSTEM_ROOM));
  filter.minimum_level = DIAG_LEVEL_TRACE;
  filter.enableOnly(DIAG_SUBSYSTEM_STORAGE);
  EXPECT_TRUE(filter.allows(DIAG_LEVEL_TRACE, DIAG_SUBSYSTEM_STORAGE));
  EXPECT_FALSE(filter.allows(DIAG_LEVEL_ERROR, DIAG_SUBSYSTEM_ROOM));
}

TEST(DiagnosticCounters, SaturatesInsteadOfWrapping) {
  DiagnosticCounters counters;
  counters.rx_packets = UINT32_MAX;
  DiagnosticCounters::increment(counters.rx_packets);
  EXPECT_EQ(UINT32_MAX, counters.rx_packets);
  DiagnosticCounters::increment(counters.room_posts_committed);
  EXPECT_EQ(1U, counters.room_posts_committed);
  counters.reset();
  EXPECT_EQ(0U, counters.rx_packets);
  EXPECT_EQ(0U, counters.room_posts_committed);
}

TEST(DiagnosticEventHistory, RetainsNewestEventsInChronologicalOrder) {
  DiagnosticEventHistory<3> history;
  history.push(event(1));
  history.push(event(2));
  history.push(event(3));
  history.push(event(4));
  EXPECT_EQ(3U, history.size());
  EXPECT_EQ(1U, history.overwrittenCount());
  DiagnosticEvent out = {};
  ASSERT_TRUE(history.get(0, out));
  EXPECT_EQ(2U, out.timestamp_ms);
  ASSERT_TRUE(history.get(2, out));
  EXPECT_EQ(4U, out.timestamp_ms);
  EXPECT_FALSE(history.get(3, out));
  history.clear();
  EXPECT_EQ(0U, history.size());
  EXPECT_EQ(0U, history.overwrittenCount());
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
