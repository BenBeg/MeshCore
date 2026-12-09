#include <gtest/gtest.h>
#include <stdint.h>
#define MESHCORE_USE_REAL_CRYPTO
#include <SHA256.h>
#undef MESHCORE_USE_REAL_CRYPTO
#include "helpers/IdentityDispatchCore.h"
#include "Utils.h"
#include "Packet.h"
#include "Identity.h"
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




TEST(IdentityDispatch, VerifiesLocalEd25519SignatureWithProductionIdentity) {
  mesh::LocalIdentity signer(
    "d01a5aecf254e28f0c09c171cbf4e017b800d3c5a378282a8fd931c201b66040bbecdc5d6c4ff98fef0b5cf30445e4293b61505514dd62899c28b1d9facfbe7b",
    "4ecd77a25fb2f476dd1ec37b9aa59cbb44b8eb23ad97bdb494f9753f26f20801");
  ASSERT_TRUE(signer.isValid());

  const uint8_t message[] = {
    0x4D, 0x65, 0x73, 0x68, 0x43, 0x6F, 0x72, 0x65,
    0x20, 0x69, 0x64, 0x65, 0x6E, 0x74, 0x69, 0x74,
    0x79, 0x20, 0x73, 0x69, 0x67, 0x6E, 0x61, 0x74,
    0x75, 0x72, 0x65
  };
  uint8_t signature[SIGNATURE_SIZE] = {};
  signer.sign(signature, message, sizeof(message));

  mesh::Identity verifier(signer.pub_key);
  EXPECT_TRUE(verifier.verify(signature, message, sizeof(message)));

  uint8_t modified_message[sizeof(message)] = {};
  memcpy(modified_message, message, sizeof(message));
  modified_message[0] ^= 0x01;
  EXPECT_FALSE(verifier.verify(signature, modified_message, sizeof(modified_message)));

  signature[0] ^= 0x01;
  EXPECT_FALSE(verifier.verify(signature, message, sizeof(message)));
}

TEST(IdentityDispatch, AuthenticatesAnonymousRequestWithRealEcdhAcrossHashCollision) {
  // These deterministic Ed25519 keypairs have the same one-byte destination
  // hash, but distinct public keys and ECDH secrets.
  mesh::LocalIdentity local_a(
    "3894eea49c580aef816935762be049559d6d1440dede12e6a125f1841fff8e6fa9d71862a3e5746b571be3d187b0041046f52ebd850c7cbd5fde8ee38473b649",
    "03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8");
  mesh::LocalIdentity local_b(
    "501db1a13b163f34a327efc5cd42cd52cc9ee8f333fe12d6f013c1ee13b6217874b4a305b98f53f3b91e1119f386fb3005520b9c4c8005f78a9c0cab896128c8",
    "03edfd2384bb7e22dc8c5e00618e1d49b131660b628027daeb1b462dd40b51a1");
  mesh::LocalIdentity sender(
    "d01a5aecf254e28f0c09c171cbf4e017b800d3c5a378282a8fd931c201b66040bbecdc5d6c4ff98fef0b5cf30445e4293b61505514dd62899c28b1d9facfbe7b",
    "4ecd77a25fb2f476dd1ec37b9aa59cbb44b8eb23ad97bdb494f9753f26f20801");

  ASSERT_TRUE(local_a.isValid());
  ASSERT_TRUE(local_b.isValid());
  ASSERT_TRUE(sender.isValid());
  ASSERT_EQ(local_a.pub_key[0], local_b.pub_key[0]);
  EXPECT_NE(0, memcmp(local_a.pub_key, local_b.pub_key, PUB_KEY_SIZE));

  uint8_t local_a_secret[PUB_KEY_SIZE] = {};
  uint8_t local_b_secret[PUB_KEY_SIZE] = {};
  uint8_t sender_secret[PUB_KEY_SIZE] = {};
  local_a.calcSharedSecret(local_a_secret, sender.pub_key);
  local_b.calcSharedSecret(local_b_secret, sender.pub_key);
  sender.calcSharedSecret(sender_secret, local_b.pub_key);
  EXPECT_NE(0, memcmp(local_a_secret, local_b_secret, sizeof(local_a_secret)));
  ASSERT_EQ(0, memcmp(local_b_secret, sender_secret, sizeof(local_b_secret)));

  const uint8_t plaintext[16] = {
    0x61, 0x6E, 0x6F, 0x6E, 0x79, 0x6D, 0x6F, 0x75,
    0x73, 0x20, 0x6C, 0x6F, 0x67, 0x69, 0x6E, 0x21
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(sender_secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  mesh::LocalIdentity* identities[] = {&local_a, &local_b};
  const uint8_t destination_hash = local_a.pub_key[0];
  int authentication_attempts = 0;
  int dispatches = 0;
  const int selected = mesh::findAuthenticatedIdentity(
    2,
    [&](int index) { return identities[index]; },
    [&](const mesh::LocalIdentity* identity) { return identity->isHashMatch(&destination_hash); },
    [&](mesh::LocalIdentity* identity) {
      authentication_attempts++;
      uint8_t shared_secret[PUB_KEY_SIZE] = {};
      identity->calcSharedSecret(shared_secret, sender.pub_key);
      uint8_t decrypted[MAX_PACKET_PAYLOAD + 1] = {};
      const int len = mesh::Utils::MACThenDecrypt(shared_secret, decrypted, encrypted, encrypted_len);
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
