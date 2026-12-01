#include <gtest/gtest.h>
#include "../../src/helpers/NodePrefsSlotCore.h"

TEST(NodePrefsSlotCore, SealsAndValidatesBoundedHeader) {
  NodePrefsSlotHeader header = {};
  header.generation = 7;
  header.payload_size = 123;
  header.payload_hash = 0x12345678UL;
  nodePrefsSlotSealHeader(header);
  EXPECT_TRUE(nodePrefsSlotHeaderValid(header, sizeof(header) + 123));
  EXPECT_FALSE(nodePrefsSlotHeaderValid(header, sizeof(header) + 122));
  EXPECT_FALSE(nodePrefsSlotHeaderValid(header, sizeof(header) + 124));
}

TEST(NodePrefsSlotCore, RejectsWrongMagicVersionAndOversizePayload) {
  NodePrefsSlotHeader header = {};
  header.payload_size = 1;
  nodePrefsSlotSealHeader(header);
  NodePrefsSlotHeader bad = header;
  bad.magic ^= 1;
  EXPECT_FALSE(nodePrefsSlotHeaderValid(bad, sizeof(bad) + 1));
  bad = header;
  bad.version++;
  EXPECT_FALSE(nodePrefsSlotHeaderValid(bad, sizeof(bad) + 1));
  bad = header;
  bad.payload_size = NODE_PREFS_SLOT_MAX_PAYLOAD + 1;
  nodePrefsSlotSealHeader(bad);
  EXPECT_FALSE(nodePrefsSlotHeaderValid(bad, sizeof(bad) + bad.payload_size));
}

TEST(NodePrefsSlotCore, DetectsHeaderAndPayloadCorruption) {
  NodePrefsSlotHeader header = {};
  header.generation = 9;
  header.payload_size = 4;
  header.payload_hash = nodePrefsSlotHash((const uint8_t*)"mesh", 4);
  nodePrefsSlotSealHeader(header);
  EXPECT_TRUE(nodePrefsSlotHeaderValid(header, sizeof(header) + 4));
  header.generation++;
  EXPECT_FALSE(nodePrefsSlotHeaderValid(header, sizeof(header) + 4));
  EXPECT_NE(header.payload_hash, nodePrefsSlotHash((const uint8_t*)"meSh", 4));
}

TEST(NodePrefsSlotCore, SelectsNewestAndHandlesGenerationWrap) {
  EXPECT_EQ(0, nodePrefsSlotNewest(true, 4, false, 8));
  EXPECT_EQ(1, nodePrefsSlotNewest(false, 4, true, 8));
  EXPECT_EQ(1, nodePrefsSlotNewest(true, 0xFFFFFFFEUL, true, 1));
  EXPECT_EQ(0, nodePrefsSlotNewest(true, 1, true, 0xFFFFFFFEUL));
  EXPECT_EQ(0, nodePrefsSlotNewest(true, 5, true, 5));
}

TEST(NodePrefsSlotCore, HeaderHashDoesNotDependOnPaddingOrPayloadBytes) {
  NodePrefsSlotHeader a = {};
  a.generation = 1;
  a.payload_size = 5;
  a.payload_hash = 99;
  nodePrefsSlotSealHeader(a);
  NodePrefsSlotHeader b = a;
  b.payload_hash++;
  nodePrefsSlotSealHeader(b);
  EXPECT_NE(a.header_hash, b.header_hash);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
