#include <gtest/gtest.h>
#include <stdint.h>
#define MESHCORE_USE_REAL_CRYPTO
#include <SHA256.h>
#undef MESHCORE_USE_REAL_CRYPTO
#include "helpers/IdentityDispatchCore.h"
#include "Utils.h"
#include "Packet.h"
#include <string.h>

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


TEST(IdentityDispatch, NativeSha256MatchesKnownVector) {
  static const uint8_t expected[32] = {
    0xBA, 0x78, 0x16, 0xBF, 0x8F, 0x01, 0xCF, 0xEA,
    0x41, 0x41, 0x40, 0xDE, 0x5D, 0xAE, 0x22, 0x23,
    0xB0, 0x03, 0x61, 0xA3, 0x96, 0x17, 0x7A, 0x9C,
    0xB4, 0x10, 0xFF, 0x61, 0xF2, 0x00, 0x15, 0xAD
  };
  SHA256 sha;
  uint8_t digest[32] = {};
  sha.update("abc", 3);
  sha.finalize(digest, sizeof(digest));
  EXPECT_EQ(0, memcmp(expected, digest, sizeof(expected)));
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
  uint8_t probe[MAX_PACKET_PAYLOAD + 1] = {};
  ASSERT_EQ(0, mesh::Utils::MACThenDecrypt(wrong_secret, probe, encrypted, encrypted_len));
  ASSERT_EQ((int)sizeof(plaintext),
            mesh::Utils::MACThenDecrypt(correct_secret, probe, encrypted, encrypted_len));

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
      EXPECT_EQ(0, memcmp(plaintext, decrypted, sizeof(plaintext)));
      dispatches++;
      return true;
    });

  EXPECT_EQ(1, selected);
  EXPECT_EQ(2, authentication_attempts);
  EXPECT_EQ(1, dispatches);
}


TEST(IdentityDispatch, FindsAuthenticatedPeerAcrossSourceHashCollision) {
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

  const uint8_t* candidate_secrets[] = {wrong_secret, correct_secret};
  int authentication_attempts = 0;
  int dispatches = 0;
  const int selected = mesh::findAuthenticatedPeer(2, [&](int peer_idx) {
    authentication_attempts++;
    uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
    const int len = mesh::Utils::MACThenDecrypt(candidate_secrets[peer_idx], decrypted, encrypted, encrypted_len);
    if (len <= 0) return false;
    EXPECT_EQ((int)sizeof(plaintext), len);
    EXPECT_EQ(0, memcmp(plaintext, decrypted, sizeof(plaintext)));
    dispatches++;
    return true;
  });

  EXPECT_EQ(1, selected);
  EXPECT_EQ(2, authentication_attempts);
  EXPECT_EQ(1, dispatches);
}

TEST(IdentityDispatch, AuthenticatedMalformedPeerStopsCandidateFallback) {
  uint8_t correct_secret[PUB_KEY_SIZE] = {};
  uint8_t wrong_secret[PUB_KEY_SIZE] = {};
  for (int i = 0; i < PUB_KEY_SIZE; i++) {
    correct_secret[i] = (uint8_t)(0xA0 + i);
    wrong_secret[i] = (uint8_t)(i + 1);
  }

  // A PATH payload whose first byte is an invalid encoded path length.
  const uint8_t malformed_plaintext[16] = {
    0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(correct_secret, encrypted, malformed_plaintext, sizeof(malformed_plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  const uint8_t* candidate_secrets[] = {correct_secret, wrong_secret};
  int authentication_attempts = 0;
  int dispatches = 0;
  const int selected = mesh::findAuthenticatedPeer(2, [&](int peer_idx) {
    authentication_attempts++;
    uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
    const int len = mesh::Utils::MACThenDecrypt(candidate_secrets[peer_idx], decrypted, encrypted, encrypted_len);
    if (len <= 0) return false;
    if (!mesh::Packet::isValidPathLen(decrypted[0])) return true;
    dispatches++;
    return true;
  });

  EXPECT_EQ(0, selected);
  EXPECT_EQ(1, authentication_attempts);
  EXPECT_EQ(0, dispatches);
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

  int authentication_attempts = 0;
  const int selected = mesh::findAuthenticatedPeer(1, [&](int) {
    authentication_attempts++;
    uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
    return mesh::Utils::MACThenDecrypt(secret, decrypted, encrypted, encrypted_len) > 0;
  });

  EXPECT_EQ(-1, selected);
  EXPECT_EQ(1, authentication_attempts);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
