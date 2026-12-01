#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include "../../src/helpers/NodePrefsSlotCore.h"

namespace {
std::vector<uint8_t> makePrefsTestSlot(uint32_t generation, const std::string& payload) {
  NodePrefsSlotHeader header = {};
  header.generation = generation;
  header.payload_size = (uint32_t)payload.size();
  header.payload_hash = nodePrefsSlotHash((const uint8_t*)payload.data(), payload.size());
  nodePrefsSlotSealHeader(header);
  std::vector<uint8_t> bytes(sizeof(header) + payload.size());
  memcpy(bytes.data(), &header, sizeof(header));
  memcpy(bytes.data() + sizeof(header), payload.data(), payload.size());
  return bytes;
}

bool prefsTestSlotValid(const std::vector<uint8_t>& bytes) {
  if (bytes.size() < sizeof(NodePrefsSlotHeader)) return false;
  NodePrefsSlotHeader header = {};
  memcpy(&header, bytes.data(), sizeof(header));
  return nodePrefsSlotHeaderValid(header, (uint32_t)bytes.size()) &&
         nodePrefsSlotHash(bytes.data() + sizeof(header), header.payload_size) == header.payload_hash;
}
}

TEST(NodePrefsSlotCore, RequiresJsonObjectRootAndRewindsForParser) {
  auto check = [](const std::string& input, uint32_t offset, bool expected) {
    size_t position = 0;
    auto seek = [&](uint32_t target) {
      if (target > input.size()) return false;
      position = target;
      return true;
    };
    auto read = [&]() -> int {
      if (position >= input.size()) return -1;
      return (unsigned char)input[position++];
    };
    bool result = nodePrefsSeekJsonObject(seek, read, offset);
    EXPECT_EQ(expected, result) << input;
    if (expected) EXPECT_EQ(offset, position) << input;
  };

  check("  \t\r\n{\"name\":\"node\"}", 0, true);
  check("HDR{\"name\":\"node\"}", 3, true);
  check("", 0, false);
  check(" \t\r\n", 0, false);
  check("[]", 0, false);
  check("null", 0, false);
}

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

TEST(NodePrefsSlotCore, HeaderChecksumCoversPayloadChecksum) {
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
    int active_generation = 42;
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
        return true;
      });
    if (ok) active_generation = 43;
    EXPECT_FALSE(ok);
    EXPECT_EQ(42, active_generation);
    EXPECT_FALSE(state.verified);
  }
}

TEST(NodePrefsSlotCore, LoaderFallsBackWhenNewestSlotFailsItsSecondRead) {
  std::vector<uint8_t> attempts;
  uint8_t loaded_slot = 255;
  bool loaded = nodePrefsSlotLoadNewest(
    true, 10, true, 11,
    [&](uint8_t slot) { attempts.push_back(slot); return slot == 0; },
    &loaded_slot);
  ASSERT_TRUE(loaded);
  ASSERT_EQ(2u, attempts.size());
  EXPECT_EQ(1u, (unsigned)attempts[0]);
  EXPECT_EQ(0u, (unsigned)attempts[1]);
  EXPECT_EQ(0u, (unsigned)loaded_slot);
  attempts.clear();
  loaded_slot = 255;
  EXPECT_FALSE(nodePrefsSlotLoadNewest(false, 0, false, 0,
    [&](uint8_t slot) { attempts.push_back(slot); return true; }, &loaded_slot));
  EXPECT_TRUE(attempts.empty());
}

TEST(NodePrefsSlotCore, ExactReadHandlesShortChunksAndRejectsEveryTruncation) {
  std::vector<uint8_t> source(19);
  for (size_t i = 0; i < source.size(); ++i) source[i] = (uint8_t)(i + 1);
  std::vector<uint8_t> destination(source.size(), 0);
  size_t offset = 0;
  bool ok = nodePrefsReadExact(
    [&](uint8_t* dest, size_t len) -> int {
      size_t count = std::min(len, (size_t)3);
      count = std::min(count, source.size() - offset);
      if (!count) return 0;
      memcpy(dest, source.data() + offset, count);
      offset += count;
      return (int)count;
    }, destination.data(), destination.size());
  ASSERT_TRUE(ok);
  EXPECT_EQ(source, destination);
  for (size_t limit = 0; limit < source.size(); ++limit) {
    offset = 0;
    std::fill(destination.begin(), destination.end(), 0);
    ok = nodePrefsReadExact(
      [&](uint8_t* dest, size_t len) -> int {
        if (offset >= limit) return 0;
        size_t count = std::min(len, (size_t)3);
        count = std::min(count, limit - offset);
        memcpy(dest, source.data() + offset, count);
        offset += count;
        return (int)count;
      }, destination.data(), destination.size());
    EXPECT_FALSE(ok) << "truncation at byte " << limit;
  }
}

TEST(NodePrefsSlotCore, FaultInjectionAtEveryPayloadAndHeaderByteKeepsActiveSlotValid) {
  const std::string payload = "{\"name\":\"new snapshot\",\"sf\":7}";
  const NodePrefsSlotHeader placeholder = {};
  for (int failed_stage = 1; failed_stage <= 4; ++failed_stage) {
    const size_t cuts = failed_stage == 2 ? payload.size() :
                        failed_stage == 3 ? sizeof(NodePrefsSlotHeader) : 1;
    for (size_t cut = 0; cut < cuts; ++cut) {
      std::vector<uint8_t> slots[2];
      slots[0] = makePrefsTestSlot(42, "{\"name\":\"known good\"}");
      slots[1] = makePrefsTestSlot(41, "{\"name\":\"old inactive\"}");
      const std::vector<uint8_t> active_before = slots[0];
      uint8_t active_slot = 0;
      uint32_t active_generation = 42;
      bool committed = nodePrefsSlotCommitInactive(
        [&]() { if (failed_stage == 1) return false; slots[1].clear(); return true; },
        [&]() {
          const uint8_t* raw = (const uint8_t*)&placeholder;
          slots[1].insert(slots[1].end(), raw, raw + sizeof(placeholder));
          const size_t count = failed_stage == 2 ? cut : payload.size();
          slots[1].insert(slots[1].end(), payload.begin(), payload.begin() + count);
          return count == payload.size();
        },
        [&]() {
          NodePrefsSlotHeader header = {};
          header.generation = 43;
          header.payload_size = (uint32_t)payload.size();
          header.payload_hash = nodePrefsSlotHash((const uint8_t*)payload.data(), payload.size());
          nodePrefsSlotSealHeader(header);
          const size_t count = failed_stage == 3 ? cut : sizeof(header);
          memcpy(slots[1].data(), &header, count);
          return count == sizeof(header);
        },
        [&]() { return failed_stage != 4 && prefsTestSlotValid(slots[1]); });
      if (committed) { active_slot = 1; active_generation = 43; }
      EXPECT_FALSE(committed);
      EXPECT_EQ(0u, (unsigned)active_slot);
      EXPECT_EQ(42u, active_generation);
      EXPECT_EQ(active_before, slots[0]);
      EXPECT_TRUE(prefsTestSlotValid(slots[0]));
      if (failed_stage == 2 || failed_stage == 3) EXPECT_FALSE(prefsTestSlotValid(slots[1]));
      if (failed_stage == 4) EXPECT_TRUE(prefsTestSlotValid(slots[1]));
    }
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
