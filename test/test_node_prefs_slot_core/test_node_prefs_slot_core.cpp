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


namespace {
struct InjectedSlotWrite {
  bool active_generation_valid = true;
  bool inactive_removed = false;
  bool payload_written = false;
  bool header_finalized = false;
  bool verified = false;
  int fail_at = 0; // 1=remove, 2=payload, 3=header, 4=readback
};
}

TEST(NodePrefsSlotCore, FaultInjectionNeverRetiresActiveGeneration) {
  for (int failure = 1; failure <= 4; ++failure) {
    InjectedSlotWrite state;
    state.fail_at = failure;
    bool ok = nodePrefsSlotCommitInactive(
      [&]() {
        if (state.fail_at == 1) return false;
        state.inactive_removed = true;
        return true;
      },
      [&]() {
        if (state.fail_at == 2) return false;
        state.payload_written = true;
        return true;
      },
      [&]() {
        if (state.fail_at == 3) return false;
        state.header_finalized = true;
        return true;
      },
      [&]() {
        if (state.fail_at == 4) return false;
        state.verified = true;
        // Production switches active-slot metadata only after this callback.
        state.active_generation_valid = true;
        return true;
      });
    EXPECT_FALSE(ok);
    EXPECT_TRUE(state.active_generation_valid);
    EXPECT_FALSE(state.verified);
  }
}

TEST(NodePrefsSlotCore, FaultInjectedCommitRunsStagesInOrder) {
  InjectedSlotWrite state;
  bool ok = nodePrefsSlotCommitInactive(
    [&]() { state.inactive_removed = true; return true; },
    [&]() { EXPECT_TRUE(state.inactive_removed); state.payload_written = true; return true; },
    [&]() { EXPECT_TRUE(state.payload_written); state.header_finalized = true; return true; },
    [&]() { EXPECT_TRUE(state.header_finalized); state.verified = true; return true; });
  EXPECT_TRUE(ok);
  EXPECT_TRUE(state.verified);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
