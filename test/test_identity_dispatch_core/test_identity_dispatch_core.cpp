#include <gtest/gtest.h>
#include <stdint.h>
#include "helpers/IdentityDispatchCore.h"
#include "Utils.h"

namespace {
struct IdentityCandidate {
  uint8_t destination_hash;
  uint8_t authentication_key;
};

struct CryptoIdentityCandidate {
  uint8_t destination_hash;
  const uint8_t* shared_secret;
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


TEST(IdentityDispatch, AuthenticatesRealMeshCoreCiphertextAcrossHashCollision) {
  uint8_t wrong_secret[PUB_KEY_SIZE] = {};
  uint8_t correct_secret[PUB_KEY_SIZE] = {};
  for (int i = 0; i < PUB_KEY_SIZE; i++) {
    wrong_secret[i] = (uint8_t)(i + 1);
    correct_secret[i] = (uint8_t)(0xA0 + i);
  }

  const uint8_t plaintext[16] = {
    0x4D, 0x65, 0x73, 0x68, 0x43, 0x6F, 0x72, 0x65,
    0x20, 0x52, 0x6F, 0x6F, 0x6D, 0x20, 0x76, 0x31
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(correct_secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  CryptoIdentityCandidate identities[] = {
    {0x5A, wrong_secret},
    {0x5A, correct_secret}
  };
  int authentication_attempts = 0;
  int dispatches = 0;

  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) -> CryptoIdentityCandidate* { return &identities[index]; },
    [](const CryptoIdentityCandidate* identity) { return identity->destination_hash == 0x5A; },
    [&](CryptoIdentityCandidate* identity) {
      authentication_attempts++;
      uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
      const int len = mesh::Utils::MACThenDecrypt(identity->shared_secret, decrypted, encrypted, encrypted_len);
      if (len <= 0) return false;
      EXPECT_GE(len, (int)sizeof(plaintext));
      EXPECT_EQ(0, memcmp(plaintext, decrypted, sizeof(plaintext)));
      dispatches++;
      return true;
    });

  EXPECT_EQ(1, selected);
  EXPECT_EQ(2, authentication_attempts);
  EXPECT_EQ(1, dispatches);
}

TEST(IdentityDispatch, RejectsTamperedMeshCoreCiphertextMac) {
  uint8_t secret[PUB_KEY_SIZE] = {};
  for (int i = 0; i < PUB_KEY_SIZE; i++) secret[i] = (uint8_t)(0x30 + i);

  const uint8_t plaintext[16] = {
    0x4D, 0x65, 0x73, 0x68, 0x43, 0x6F, 0x72, 0x65,
    0x20, 0x52, 0x6F, 0x6F, 0x6D, 0x20, 0x76, 0x31
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);
  encrypted[0] ^= 0x01;  // corrupt the transmitted MAC

  CryptoIdentityCandidate identity = {0x5A, secret};
  int authentication_attempts = 0;
  const int selected = mesh::findAuthenticatedIdentity(
    1,
    [&](int) -> CryptoIdentityCandidate* { return &identity; },
    [](const CryptoIdentityCandidate* candidate) { return candidate->destination_hash == 0x5A; },
    [&](CryptoIdentityCandidate* candidate) {
      authentication_attempts++;
      uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
      return mesh::Utils::MACThenDecrypt(candidate->shared_secret, decrypted, encrypted, encrypted_len) > 0;
    });

  EXPECT_EQ(-1, selected);
  EXPECT_EQ(1, authentication_attempts);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
