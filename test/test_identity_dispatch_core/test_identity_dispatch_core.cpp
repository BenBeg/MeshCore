#include <gtest/gtest.h>
#include <stdint.h>
#include <stdio.h>
#include <SHA256.h>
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
  for (int i = 0; i < PUB_KEY_SIZE; i++) correct_secret[i] = (uint8_t)(0xA0 + i);

  const uint8_t plaintext[16] = {
    0x4D, 0x65, 0x73, 0x68, 0x43, 0x6F, 0x72, 0x65,
    0x20, 0x52, 0x6F, 0x6F, 0x6D, 0x20, 0x76, 0x31
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(correct_secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  // Verify that the native SHA-256 backend is actually producing a digest.
  {
    SHA256 sha;
    uint8_t digest[32] = {};
    sha.update("abc", 3);
    sha.finalize(digest, sizeof(digest));
    printf("identity-sha256-debug abc=%02X%02X%02X%02X\\n",
           digest[0], digest[1], digest[2], digest[3]);
  }

  // Diagnostic: compare a few independently calculated tags against the wire tag.
  for (int candidate = 0; candidate < 4; candidate++) {
    memset(wrong_secret, candidate, sizeof(wrong_secret));
    SHA256 sha;
    uint8_t tag[CIPHER_MAC_SIZE] = {};
    sha.resetHMAC(wrong_secret, PUB_KEY_SIZE);
    sha.update(encrypted + CIPHER_MAC_SIZE, encrypted_len - CIPHER_MAC_SIZE);
    sha.finalizeHMAC(wrong_secret, PUB_KEY_SIZE, tag, CIPHER_MAC_SIZE);
    uint8_t probe[MAX_PACKET_PAYLOAD + 1] = {};
    int result = mesh::Utils::MACThenDecrypt(wrong_secret, probe, encrypted, encrypted_len);
    printf("identity-mac-debug candidate=%d tag=%02X%02X wire=%02X%02X result=%d\\n",
           candidate, tag[0], tag[1], encrypted[0], encrypted[1], result);
  }

  // The stock wire MAC is truncated to two bytes. Pick a deterministic
  // candidate secret that does not collide with this packet's short MAC.
  bool found_wrong_secret = false;
  for (int candidate = 0; candidate < 256; candidate++) {
    memset(wrong_secret, candidate, sizeof(wrong_secret));
    uint8_t probe[MAX_PACKET_PAYLOAD + 1] = {};
    if (mesh::Utils::MACThenDecrypt(wrong_secret, probe, encrypted, encrypted_len) == 0) {
      found_wrong_secret = true;
      break;
    }
  }
  ASSERT_TRUE(found_wrong_secret);
  uint8_t verified[MAX_PACKET_PAYLOAD + 1] = {};
  ASSERT_EQ((int)sizeof(plaintext),
            mesh::Utils::MACThenDecrypt(correct_secret, verified, encrypted, encrypted_len));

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
      EXPECT_EQ((int)sizeof(plaintext), len);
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
