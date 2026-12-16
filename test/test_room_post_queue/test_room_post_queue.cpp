#include <gtest/gtest.h>
#include <string.h>
#include "helpers/RoomPostQueueCore.h"

using Entry = RoomPostQueueEntry<4, 16>;
using Queue = RoomPostQueue<2, 4, 16>;

static Entry makeEntry(uint8_t author, uint32_t timestamp, uint32_t ack_hash, const char* text) {
  Entry entry = {};
  memset(entry.author, author, sizeof(entry.author));
  entry.timestamp = timestamp;
  entry.ack_hash = ack_hash;
  entry.path_hash_size = 1;
  strncpy(entry.text, text, sizeof(entry.text) - 1);
  return entry;
}

TEST(RoomPostQueue, CopiesEntriesAndPreservesFifoOrder) {
  Queue queue;
  Entry first = makeEntry(1, 10, 100, "first");
  Entry second = makeEntry(2, 20, 200, "second");

  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(first));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(second));
  EXPECT_EQ(2u, queue.size());

  // Mutating the caller's buffer after enqueue must not alter queued data.
  strcpy(first.text, "changed");
  Entry out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_STREQ("first", out.text);
  EXPECT_EQ(100u, out.ack_hash);
  ASSERT_TRUE(queue.pop(out));
  EXPECT_STREQ("second", out.text);
  EXPECT_TRUE(queue.empty());
  EXPECT_FALSE(queue.pop(out));
}

TEST(RoomPostQueue, PeekDiscardAndRotatePreserveFifoWithoutChangingEntries) {
  using Queue3 = RoomPostQueue<3, 4, 16>;
  Queue3 queue;
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(1, 10, 100, "first")));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(2, 20, 200, "second")));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(3, 30, 300, "third")));

  const Entry* front = queue.front();
  ASSERT_NE(nullptr, front);
  EXPECT_STREQ("first", front->text);
  EXPECT_EQ(100u, front->ack_hash);

  ASSERT_TRUE(queue.rotateFrontToBack());
  ASSERT_NE(nullptr, queue.front());
  EXPECT_STREQ("second", queue.front()->text);
  EXPECT_EQ(200u, queue.front()->ack_hash);

  ASSERT_TRUE(queue.discardFront());
  ASSERT_NE(nullptr, queue.front());
  EXPECT_STREQ("third", queue.front()->text);

  Entry out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_STREQ("third", out.text);
  ASSERT_TRUE(queue.pop(out));
  EXPECT_STREQ("first", out.text);
  EXPECT_TRUE(queue.empty());
  EXPECT_EQ(nullptr, queue.front());
  EXPECT_FALSE(queue.discardFront());
  EXPECT_FALSE(queue.rotateFrontToBack());
}

TEST(RoomPostQueue, DirectFieldEnqueueCopiesTextAndCoalescesRetry) {
  Queue queue;
  uint8_t author[4] = {1, 2, 3, 4};
  char source[] = "same post";
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED,
            queue.push(author, 10, 100, 2, 0, source, strlen(source)));
  strcpy(source, "mutated");
  EXPECT_STREQ("same post", queue.front()->text);
  EXPECT_EQ(ROOM_POST_QUEUE_UPDATED,
            queue.push(author, 10, 101, 3, 0, "same post", 9));
  EXPECT_EQ(1u, queue.size());
  EXPECT_EQ(101u, queue.front()->ack_hash);
  EXPECT_EQ(3u, queue.front()->path_hash_size);
  EXPECT_EQ(ROOM_POST_QUEUE_REJECTED,
            queue.push(author, 10, 102, 3, 0, "different", 9));
}

TEST(RoomPostQueue, CoalescesRetryAndUsesLatestAttemptAckHash) {
  Queue queue;
  Entry first = makeEntry(1, 10, 100, "same post");
  Entry retry = makeEntry(1, 10, 101, "same post");
  retry.path_hash_size = 2;

  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(first));
  EXPECT_EQ(ROOM_POST_QUEUE_UPDATED, queue.push(retry));
  EXPECT_EQ(1u, queue.size());

  Entry out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(101u, out.ack_hash);
  EXPECT_EQ(2u, out.path_hash_size);
  EXPECT_STREQ("same post", out.text);
}

TEST(RoomPostQueue, RejectsSameTimestampWithDifferentContent) {
  Queue queue;
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(1, 10, 100, "original")));
  EXPECT_EQ(ROOM_POST_QUEUE_REJECTED, queue.push(makeEntry(1, 10, 101, "different")));
  EXPECT_EQ(1u, queue.size());
}

TEST(RoomPostQueue, RejectsNewWorkWhenCapacityIsReached) {
  Queue queue;
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(1, 10, 100, "one")));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(2, 20, 200, "two")));
  EXPECT_EQ(ROOM_POST_QUEUE_REJECTED, queue.push(makeEntry(3, 30, 300, "three")));
  EXPECT_EQ(2u, queue.size());
}

TEST(RoomPostQueueLoad, SustainedBurstsNeverExceedCapacityOrLoseRetryCoalescing) {
  Queue queue;
  unsigned accepted = 0;
  unsigned rejected = 0;
  for (uint32_t n = 1; n <= 10000; n++) {
    Entry entry = makeEntry((uint8_t)(n % 3), n, n, "load");
    RoomPostQueueResult result = queue.push(entry);
    if (result == ROOM_POST_QUEUE_ADDED || result == ROOM_POST_QUEUE_UPDATED) accepted++;
    else rejected++;
    EXPECT_LE(queue.size(), 2u);

    // Model the main loop draining one item every 7th arrival. Saturated
    // arrivals are intentionally not ACKed and must be retried by the sender.
    if ((n % 7) == 0) {
      Entry out = {};
      EXPECT_TRUE(queue.pop(out));
    }
  }
  EXPECT_GT(accepted, 0u);
  EXPECT_GT(rejected, 0u);
  EXPECT_LE(queue.size(), 2u);
}

TEST(RoomPostQueueLoad, RepeatedRetriesForQueuedPostRemainOneDurableWorkItem) {
  Queue queue;
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(7, 900, 1, "post")));
  for (uint32_t attempt = 2; attempt < 1000; attempt++) {
    EXPECT_EQ(ROOM_POST_QUEUE_UPDATED,
              queue.push(makeEntry(7, 900, attempt, "post")));
    EXPECT_EQ(1u, queue.size());
  }
  Entry out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(999u, out.ack_hash);
  EXPECT_STREQ("post", out.text);
}
TEST(RoomStorageSchedule, RequiresIdleReceiveWindow) {
  EXPECT_TRUE(roomStorageWindowOpen(true, 0, 0));
  EXPECT_FALSE(roomStorageWindowOpen(false, 0, 0));
  EXPECT_FALSE(roomStorageWindowOpen(true, 1, 0));
  EXPECT_FALSE(roomStorageWindowOpen(true, 0, 1));
}

TEST(RoomStorageSchedule, ContactsSaveUsesOnlyAnOtherwiseIdlePass) {
  EXPECT_TRUE(roomContactsSaveAllowed(true, false, false));
  EXPECT_FALSE(roomContactsSaveAllowed(false, false, false));
  EXPECT_FALSE(roomContactsSaveAllowed(true, true, false));
  EXPECT_FALSE(roomContactsSaveAllowed(true, false, true));
}

TEST(RoomPostQueue, LocalPostsDoNotCoalesceWithClientPosts) {
  Queue queue;
  Entry client = makeEntry(9, 50, 100, "same text");
  Entry local = makeEntry(9, 50, 0, "same text");
  local.local = 1;

  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(client));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(local));
  EXPECT_EQ(2u, queue.size());

  Entry out = {};
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(0u, out.local);
  ASSERT_TRUE(queue.pop(out));
  EXPECT_EQ(1u, out.local);
}

TEST(RoomPostQueue, SaturatedSenderCanRetryAfterCapacityIsFreed) {
  Queue queue;
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(1, 10, 100, "one")));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(2, 20, 200, "two")));
  EXPECT_EQ(ROOM_POST_QUEUE_REJECTED, queue.push(makeEntry(3, 30, 300, "three")));

  Entry drained = {};
  ASSERT_TRUE(queue.pop(drained));
  EXPECT_EQ(ROOM_POST_QUEUE_ADDED, queue.push(makeEntry(3, 30, 301, "three")));
  EXPECT_EQ(2u, queue.size());
}
int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
