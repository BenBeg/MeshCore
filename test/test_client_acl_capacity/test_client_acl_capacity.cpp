#include <gtest/gtest.h>
#include "helpers/ClientACLCapacityCore.h"

struct FakeClient {
  uint8_t permissions;
  uint32_t last_activity;
};

static const uint8_t ROLE_MASK = 3;
static const uint8_t ADMIN_ROLE = 3;

TEST(ClientACLCapacity, SelectsLeastRecentlyActiveNonAdmin) {
  FakeClient clients[] = {{3, 1}, {2, 30}, {1, 10}, {3, 2}};
  EXPECT_EQ(2, clientACLFindEvictionCandidate(clients, 4, ROLE_MASK, ADMIN_ROLE));
}

TEST(ClientACLCapacity, NeverSelectsAnAdministratorWhenNonAdminsExist) {
  FakeClient clients[] = {{3, 1}, {3, 2}, {2, 3}};
  EXPECT_EQ(2, clientACLFindEvictionCandidate(clients, 3, ROLE_MASK, ADMIN_ROLE));
}

TEST(ClientACLCapacity, RefusesEvictionWhenAllContactsAreAdministrators) {
  FakeClient clients[] = {{3, 1}, {3, 2}, {3, 3}};
  EXPECT_EQ(-1, clientACLFindEvictionCandidate(clients, 3, ROLE_MASK, ADMIN_ROLE));
}

TEST(ClientACLCapacity, EmptyTableHasNoEvictionCandidate) {
  FakeClient clients[] = {{3, 1}};
  EXPECT_EQ(-1, clientACLFindEvictionCandidate(clients, 0, ROLE_MASK, ADMIN_ROLE));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
