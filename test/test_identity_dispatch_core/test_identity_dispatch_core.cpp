#include <gtest/gtest.h>
#include <stdint.h>
#include "helpers/IdentityDispatchCore.h"

namespace {
struct IdentityCandidate {
  uint8_t destination_hash;
  uint8_t authentication_key;
};
}

TEST(IdentityDispatch, ResolvesTruncatedHashCollisionByAuthentication) {
  IdentityCandidate identities[] = {{0x5A, 0x11}, {0x5A, 0x22}};
  int authentication_attempts = 0;
  int dispatches = 0;

  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) -> IdentityCandidate* { return &identities[index]; },
    [](const IdentityCandidate* identity) { return identity->destination_hash == 0x5A; },
    [&](IdentityCandidate* identity) {
      authentication_attempts++;
      if (identity->authentication_key != 0x22) return false;
      dispatches++;
      return true;
    });

  EXPECT_EQ(1, selected);
  EXPECT_EQ(2, authentication_attempts);
  EXPECT_EQ(1, dispatches);
}

TEST(IdentityDispatch, SkipsNullAndDestinationHashMisses) {
  IdentityCandidate valid = {0x5A, 0x22};
  IdentityCandidate* identities[] = {nullptr, &valid};
  int authentication_attempts = 0;

  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) { return identities[index]; },
    [](const IdentityCandidate* identity) { return identity->destination_hash == 0x5A; },
    [&](IdentityCandidate*) { authentication_attempts++; return true; });

  EXPECT_EQ(1, selected);
  EXPECT_EQ(1, authentication_attempts);
}

TEST(IdentityDispatch, StopsAfterFirstAuthenticatedIdentity) {
  IdentityCandidate identities[] = {{0x5A, 0x11}, {0x5A, 0x22}};
  int authentication_attempts = 0;

  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) -> IdentityCandidate* { return &identities[index]; },
    [](const IdentityCandidate* identity) { return identity->destination_hash == 0x5A; },
    [&](IdentityCandidate*) { authentication_attempts++; return true; });

  EXPECT_EQ(0, selected);
  EXPECT_EQ(1, authentication_attempts);
}

TEST(IdentityDispatch, RejectsWhenNoMatchingCandidateAuthenticates) {
  IdentityCandidate identities[] = {{0x5A, 0x11}, {0x5A, 0x22}};
  int authentication_attempts = 0;

  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) -> IdentityCandidate* { return &identities[index]; },
    [](const IdentityCandidate* identity) { return identity->destination_hash == 0x5A; },
    [&](IdentityCandidate*) { authentication_attempts++; return false; });

  EXPECT_EQ(-1, selected);
  EXPECT_EQ(2, authentication_attempts);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
