#include <gtest/gtest.h>
#include <stdint.h>
#define MESHCORE_USE_REAL_CRYPTO
#include <SHA256.h>
#undef MESHCORE_USE_REAL_CRYPTO
#include "helpers/IdentityDispatchCore.h"
#include "Utils.h"
#include "Packet.h"
#include "Identity.h"
#include "Mesh.h"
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


static const char kLocalAPrivateHex[] = "3894eea49c580aef816935762be049559d6d1440dede12e6a125f1841fff8e6fa9d71862a3e5746b571be3d187b0041046f52ebd850c7cbd5fde8ee38473b649";
static const char kLocalAPublicHex[] = "03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8";
static const char kLocalBPrivateHex[] = "501db1a13b163f34a327efc5cd42cd52cc9ee8f333fe12d6f013c1ee13b6217874b4a305b98f53f3b91e1119f386fb3005520b9c4c8005f78a9c0cab896128c8";
static const char kLocalBPublicHex[] = "03edfd2384bb7e22dc8c5e00618e1d49b131660b628027daeb1b462dd40b51a1";
static const char kSenderPrivateHex[] = "d01a5aecf254e28f0c09c171cbf4e017b800d3c5a378282a8fd931c201b66040bbecdc5d6c4ff98fef0b5cf30445e4293b61505514dd62899c28b1d9facfbe7b";
static const char kSenderPublicHex[] = "4ecd77a25fb2f476dd1ec37b9aa59cbb44b8eb23ad97bdb494f9753f26f20801";

class IdentityDispatchTestRadio : public mesh::Radio {
public:
  int recvRaw(uint8_t*, int) override { return 0; }
  uint32_t getEstAirtimeFor(int) override { return 1; }
  float packetScore(float, int) override { return 0.0f; }
  bool startSendRaw(const uint8_t*, int) override { return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return true; }
};

class IdentityDispatchTestClock : public mesh::MillisecondClock {
public:
  unsigned long getMillis() override { return 1000; }
};

class IdentityDispatchTestRng : public mesh::RNG {
public:
  void random(uint8_t* dest, size_t sz) override {
    for (size_t i = 0; i < sz; ++i) dest[i] = (uint8_t)(0x31 + i);
  }
};

class IdentityDispatchTestRTC : public mesh::RTCClock {
public:
  uint32_t getCurrentTime() override { return 1700000000U; }
  void setCurrentTime(uint32_t) override {}
};

class IdentityDispatchTestPacketManager : public mesh::PacketManager {
public:
  mesh::Packet* allocNew() override { return nullptr; }
  void free(mesh::Packet*) override {}
  void queueOutbound(mesh::Packet*, uint8_t, uint32_t) override {}
  mesh::Packet* getNextOutbound(uint32_t) override { return nullptr; }
  int getOutboundCount(uint32_t) const override { return 0; }
  int getOutboundTotal() const override { return 0; }
  int getFreeCount() const override { return 0; }
  mesh::Packet* getOutboundByIdx(int) override { return nullptr; }
  mesh::Packet* removeOutboundByIdx(int) override { return nullptr; }
  void queueInbound(mesh::Packet*, uint32_t) override {}
  mesh::Packet* getNextInbound(uint32_t) override { return nullptr; }
};

class IdentityDispatchTestTables : public mesh::MeshTables {
public:
  bool wasSeen(const mesh::Packet*) override { return false; }
  void markSeen(const mesh::Packet*) override { ++marked_count; }
  void clear(const mesh::Packet*) override {}
  int marked_count = 0;
};

class IdentityDispatchTestMesh : public mesh::Mesh {
public:
  IdentityDispatchTestMesh(
      mesh::Radio& radio, mesh::MillisecondClock& clock, mesh::RNG& rng,
      mesh::RTCClock& rtc, mesh::PacketManager& manager, mesh::MeshTables& tables,
      mesh::LocalIdentity* const* identities, int identity_count,
      const uint8_t* const* peer_secrets, int peer_count)
    : Mesh(radio, clock, rng, rtc, manager, tables),
      identities_(identities), identity_count_(identity_count),
      peer_secrets_(peer_secrets), peer_count_(peer_count) {}

  mesh::DispatcherAction receive(mesh::Packet* packet) { return onRecvPacket(packet); }

  int getLocalIdentityCount() const override { return identity_count_; }
  mesh::LocalIdentity* getLocalIdentity(int idx) override {
    ++identity_lookups;
    return (idx >= 0 && idx < identity_count_) ? identities_[idx] : nullptr;
  }

  int searchPeersByHashForIdentity(const mesh::LocalIdentity&, const uint8_t* hash) override {
    ++peer_searches;
    last_source_hash = *hash;
    return peer_count_;
  }

  void getPeerSharedSecretForIdentity(const mesh::LocalIdentity&, uint8_t* dest_secret, int peer_idx) override {
    ++peer_secret_attempts;
    memcpy(dest_secret, peer_secrets_[peer_idx], PUB_KEY_SIZE);
  }

  void onPeerDataRecvForIdentity(mesh::Packet*, const mesh::LocalIdentity& local_id,
                                 uint8_t type, int sender_idx, const uint8_t*,
                                 uint8_t* data, size_t len) override {
    ++dispatch_count;
    selected_identity = &local_id;
    selected_peer = sender_idx;
    last_payload_type = type;
    last_data_len = len;
    memcpy(last_data, data, len);
  }

  bool onPeerPathRecvForIdentity(mesh::Packet*, const mesh::LocalIdentity&,
                                 int, const uint8_t*, uint8_t*, uint8_t,
                                 uint8_t, uint8_t*, uint8_t) override {
    ++path_callback_count;
    return false;
  }

  void onAnonDataRecvForIdentity(mesh::Packet*, const mesh::LocalIdentity& local_id,
                                 const uint8_t*, const mesh::Identity& sender,
                                 uint8_t* data, size_t len) override {
    ++dispatch_count;
    selected_identity = &local_id;
    last_data_len = len;
    memcpy(last_data, data, len);
    memcpy(last_sender_pub_key, sender.pub_key, PUB_KEY_SIZE);
  }

  void onAdvertRecv(mesh::Packet*, const mesh::Identity& identity, uint32_t timestamp,
                    const uint8_t* app_data, size_t app_data_len) override {
    ++advert_dispatch_count;
    last_advert_timestamp = timestamp;
    last_advert_data_len = app_data_len;
    memcpy(last_advert_pub_key, identity.pub_key, PUB_KEY_SIZE);
    memcpy(last_advert_data, app_data, app_data_len);
  }

  bool allowPacketForward(const mesh::Packet*) override {
    ++forward_checks;
    return forward_allowed;
  }

  int identity_lookups = 0;
  int peer_searches = 0;
  int peer_secret_attempts = 0;
  int dispatch_count = 0;
  int path_callback_count = 0;
  int forward_checks = 0;
  int advert_dispatch_count = 0;
  uint32_t last_advert_timestamp = 0;
  size_t last_advert_data_len = 0;
  bool forward_allowed = true;
  uint8_t last_advert_data[MAX_PACKET_PAYLOAD] = {};
  uint8_t last_advert_pub_key[PUB_KEY_SIZE] = {};
  int selected_peer = -1;
  uint8_t last_source_hash = 0;
  uint8_t last_payload_type = 0xFF;
  size_t last_data_len = 0;
  const mesh::LocalIdentity* selected_identity = nullptr;
  uint8_t last_data[MAX_PACKET_PAYLOAD + 1] = {};
  uint8_t last_sender_pub_key[PUB_KEY_SIZE] = {};

private:
  mesh::LocalIdentity* const* identities_;
  int identity_count_;
  const uint8_t* const* peer_secrets_;
  int peer_count_;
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
  mesh::LocalIdentity signer(kSenderPrivateHex, kSenderPublicHex);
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
  mesh::LocalIdentity local_a(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity local_b(kLocalBPrivateHex, kLocalBPublicHex);
  mesh::LocalIdentity sender(kSenderPrivateHex, kSenderPublicHex);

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


TEST(IdentityDispatch, ProductionMeshReceiveAuthenticatesPeerCollisionBeforeDispatch) {
  mesh::LocalIdentity peer_a(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity peer_b(kLocalBPrivateHex, kLocalBPublicHex);
  mesh::LocalIdentity receiver_id(kSenderPrivateHex, kSenderPublicHex);
  ASSERT_TRUE(peer_a.isValid());
  ASSERT_TRUE(peer_b.isValid());
  ASSERT_TRUE(receiver_id.isValid());
  ASSERT_EQ(peer_a.pub_key[0], peer_b.pub_key[0]);

  uint8_t wrong_secret[PUB_KEY_SIZE] = {};
  uint8_t correct_secret[PUB_KEY_SIZE] = {};
  receiver_id.calcSharedSecret(wrong_secret, peer_a.pub_key);
  receiver_id.calcSharedSecret(correct_secret, peer_b.pub_key);
  EXPECT_NE(0, memcmp(wrong_secret, correct_secret, sizeof(wrong_secret)));

  const uint8_t plaintext[16] = {
    0x4D, 0x65, 0x73, 0x68, 0x43, 0x6F, 0x72, 0x65,
    0x20, 0x52, 0x6F, 0x6F, 0x6D, 0x20, 0x76, 0x31
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(correct_secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  const uint8_t* peer_secrets[] = {wrong_secret, correct_secret};
  mesh::LocalIdentity* identities[] = {&receiver_id};
  IdentityDispatchTestRadio radio;
  IdentityDispatchTestClock clock;
  IdentityDispatchTestRng rng;
  IdentityDispatchTestRTC rtc;
  IdentityDispatchTestPacketManager manager;
  IdentityDispatchTestTables tables;
  IdentityDispatchTestMesh receiver(radio, clock, rng, rtc, manager, tables, identities, 1, peer_secrets, 2);

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.path_len = 0;
  packet.payload[0] = receiver_id.pub_key[0];
  packet.payload[1] = peer_a.pub_key[0];
  memcpy(&packet.payload[2], encrypted, encrypted_len);
  packet.payload_len = 2 + encrypted_len;

  EXPECT_EQ(ACTION_RELEASE, receiver.receive(&packet));
  EXPECT_EQ(1, tables.marked_count);
  EXPECT_EQ(1, receiver.peer_searches);
  EXPECT_EQ(peer_a.pub_key[0], receiver.last_source_hash);
  EXPECT_EQ(2, receiver.peer_secret_attempts);
  EXPECT_EQ(1, receiver.dispatch_count);
  EXPECT_EQ(&receiver_id, receiver.selected_identity);
  EXPECT_EQ(1, receiver.selected_peer);
  EXPECT_EQ(PAYLOAD_TYPE_TXT_MSG, receiver.last_payload_type);
  EXPECT_EQ(sizeof(plaintext), receiver.last_data_len);
  EXPECT_EQ(0, memcmp(plaintext, receiver.last_data, sizeof(plaintext)));
  EXPECT_TRUE(packet.isMarkedDoNotRetransmit());
  EXPECT_EQ(0, receiver.forward_checks);
}

TEST(IdentityDispatch, ProductionMeshReceiveAuthenticatesAnonymousEcdhCollision) {
  mesh::LocalIdentity local_a(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity local_b(kLocalBPrivateHex, kLocalBPublicHex);
  mesh::LocalIdentity sender(kSenderPrivateHex, kSenderPublicHex);
  ASSERT_TRUE(local_a.isValid());
  ASSERT_TRUE(local_b.isValid());
  ASSERT_TRUE(sender.isValid());
  ASSERT_EQ(local_a.pub_key[0], local_b.pub_key[0]);

  uint8_t local_secret[PUB_KEY_SIZE] = {};
  uint8_t sender_secret[PUB_KEY_SIZE] = {};
  local_b.calcSharedSecret(local_secret, sender.pub_key);
  sender.calcSharedSecret(sender_secret, local_b.pub_key);
  ASSERT_EQ(0, memcmp(local_secret, sender_secret, sizeof(local_secret)));

  const uint8_t plaintext[16] = {
    0x61, 0x6E, 0x6F, 0x6E, 0x79, 0x6D, 0x6F, 0x75,
    0x73, 0x20, 0x6C, 0x6F, 0x67, 0x69, 0x6E, 0x21
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(sender_secret, encrypted, plaintext, sizeof(plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  mesh::LocalIdentity* identities[] = {&local_a, &local_b};
  IdentityDispatchTestRadio radio;
  IdentityDispatchTestClock clock;
  IdentityDispatchTestRng rng;
  IdentityDispatchTestRTC rtc;
  IdentityDispatchTestPacketManager manager;
  IdentityDispatchTestTables tables;
  IdentityDispatchTestMesh receiver(radio, clock, rng, rtc, manager, tables, identities, 2, nullptr, 0);

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_ANON_REQ << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.path_len = 0;
  packet.payload[0] = local_a.pub_key[0];
  memcpy(&packet.payload[1], sender.pub_key, PUB_KEY_SIZE);
  memcpy(&packet.payload[1 + PUB_KEY_SIZE], encrypted, encrypted_len);
  packet.payload_len = 1 + PUB_KEY_SIZE + encrypted_len;

  EXPECT_EQ(ACTION_RELEASE, receiver.receive(&packet));
  EXPECT_EQ(1, tables.marked_count);
  EXPECT_EQ(2, receiver.identity_lookups);
  EXPECT_EQ(0, receiver.peer_searches);
  EXPECT_EQ(0, receiver.peer_secret_attempts);
  EXPECT_EQ(1, receiver.dispatch_count);
  EXPECT_EQ(&local_b, receiver.selected_identity);
  EXPECT_EQ(sizeof(plaintext), receiver.last_data_len);
  EXPECT_EQ(0, memcmp(plaintext, receiver.last_data, sizeof(plaintext)));
  EXPECT_EQ(0, memcmp(sender.pub_key, receiver.last_sender_pub_key, PUB_KEY_SIZE));
  EXPECT_TRUE(packet.isMarkedDoNotRetransmit());
  EXPECT_EQ(0, receiver.forward_checks);
}

TEST(IdentityDispatch, ProductionMeshReceiveStopsOnAuthenticatedMalformedPath) {
  mesh::LocalIdentity peer_a(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity peer_b(kLocalBPrivateHex, kLocalBPublicHex);
  mesh::LocalIdentity receiver_id(kSenderPrivateHex, kSenderPublicHex);
  ASSERT_TRUE(peer_a.isValid());
  ASSERT_TRUE(peer_b.isValid());
  ASSERT_TRUE(receiver_id.isValid());
  ASSERT_EQ(peer_a.pub_key[0], peer_b.pub_key[0]);

  uint8_t correct_secret[PUB_KEY_SIZE] = {};
  uint8_t wrong_secret[PUB_KEY_SIZE] = {};
  receiver_id.calcSharedSecret(correct_secret, peer_a.pub_key);
  receiver_id.calcSharedSecret(wrong_secret, peer_b.pub_key);

  const uint8_t malformed_plaintext[16] = {
    0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
  };
  uint8_t encrypted[MAX_PACKET_PAYLOAD] = {};
  const int encrypted_len = mesh::Utils::encryptThenMAC(correct_secret, encrypted, malformed_plaintext, sizeof(malformed_plaintext));
  ASSERT_GT(encrypted_len, CIPHER_MAC_SIZE);

  const uint8_t* peer_secrets[] = {correct_secret, wrong_secret};
  mesh::LocalIdentity* identities[] = {&receiver_id};
  IdentityDispatchTestRadio radio;
  IdentityDispatchTestClock clock;
  IdentityDispatchTestRng rng;
  IdentityDispatchTestRTC rtc;
  IdentityDispatchTestPacketManager manager;
  IdentityDispatchTestTables tables;
  IdentityDispatchTestMesh receiver(radio, clock, rng, rtc, manager, tables, identities, 1, peer_secrets, 2);

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_PATH << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.path_len = 0;
  packet.payload[0] = receiver_id.pub_key[0];
  packet.payload[1] = peer_a.pub_key[0];
  memcpy(&packet.payload[2], encrypted, encrypted_len);
  packet.payload_len = 2 + encrypted_len;

  EXPECT_EQ(ACTION_RELEASE, receiver.receive(&packet));
  EXPECT_EQ(1, tables.marked_count);
  EXPECT_EQ(1, receiver.peer_secret_attempts);
  EXPECT_EQ(0, receiver.dispatch_count);
  EXPECT_EQ(0, receiver.path_callback_count);
  EXPECT_TRUE(packet.isMarkedDoNotRetransmit());
  EXPECT_EQ(0, receiver.forward_checks);
}


TEST(IdentityDispatch, ProductionMeshReceiveAcceptsValidAdvertSignature) {
  mesh::LocalIdentity receiver_id(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity signer(kSenderPrivateHex, kSenderPublicHex);
  ASSERT_TRUE(receiver_id.isValid());
  ASSERT_TRUE(signer.isValid());
  ASSERT_FALSE(receiver_id.matches(signer.pub_key));

  const uint32_t timestamp = 1700000123U;
  const uint8_t app_data[] = {0x10, 0x20, 0x30, 0x40};
  uint8_t signed_message[PUB_KEY_SIZE + sizeof(timestamp) + sizeof(app_data)] = {};
  size_t signed_len = 0;
  memcpy(&signed_message[signed_len], signer.pub_key, PUB_KEY_SIZE);
  signed_len += PUB_KEY_SIZE;
  memcpy(&signed_message[signed_len], &timestamp, sizeof(timestamp));
  signed_len += sizeof(timestamp);
  memcpy(&signed_message[signed_len], app_data, sizeof(app_data));
  signed_len += sizeof(app_data);

  uint8_t signature[SIGNATURE_SIZE] = {};
  signer.sign(signature, signed_message, signed_len);

  mesh::LocalIdentity* identities[] = {&receiver_id};
  IdentityDispatchTestRadio radio;
  IdentityDispatchTestClock clock;
  IdentityDispatchTestRng rng;
  IdentityDispatchTestRTC rtc;
  IdentityDispatchTestPacketManager manager;
  IdentityDispatchTestTables tables;
  IdentityDispatchTestMesh receiver(radio, clock, rng, rtc, manager, tables, identities, 1, nullptr, 0);
  receiver.forward_allowed = false;

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.path_len = 0;
  size_t payload_len = 0;
  memcpy(&packet.payload[payload_len], signer.pub_key, PUB_KEY_SIZE);
  payload_len += PUB_KEY_SIZE;
  memcpy(&packet.payload[payload_len], &timestamp, sizeof(timestamp));
  payload_len += sizeof(timestamp);
  memcpy(&packet.payload[payload_len], signature, SIGNATURE_SIZE);
  payload_len += SIGNATURE_SIZE;
  memcpy(&packet.payload[payload_len], app_data, sizeof(app_data));
  payload_len += sizeof(app_data);
  packet.payload_len = (uint8_t)payload_len;

  EXPECT_EQ(ACTION_RELEASE, receiver.receive(&packet));
  EXPECT_EQ(1, tables.marked_count);
  EXPECT_EQ(1, receiver.advert_dispatch_count);
  EXPECT_EQ(timestamp, receiver.last_advert_timestamp);
  EXPECT_EQ(sizeof(app_data), receiver.last_advert_data_len);
  EXPECT_EQ(0, memcmp(signer.pub_key, receiver.last_advert_pub_key, PUB_KEY_SIZE));
  EXPECT_EQ(0, memcmp(app_data, receiver.last_advert_data, sizeof(app_data)));
  EXPECT_EQ(1, receiver.forward_checks);
}

TEST(IdentityDispatch, ProductionMeshReceiveRejectsTamperedAdvertSignature) {
  mesh::LocalIdentity receiver_id(kLocalAPrivateHex, kLocalAPublicHex);
  mesh::LocalIdentity signer(kSenderPrivateHex, kSenderPublicHex);
  ASSERT_TRUE(receiver_id.isValid());
  ASSERT_TRUE(signer.isValid());

  const uint32_t timestamp = 1700000123U;
  const uint8_t app_data[] = {0x10, 0x20, 0x30, 0x40};
  uint8_t signed_message[PUB_KEY_SIZE + sizeof(timestamp) + sizeof(app_data)] = {};
  size_t signed_len = 0;
  memcpy(&signed_message[signed_len], signer.pub_key, PUB_KEY_SIZE);
  signed_len += PUB_KEY_SIZE;
  memcpy(&signed_message[signed_len], &timestamp, sizeof(timestamp));
  signed_len += sizeof(timestamp);
  memcpy(&signed_message[signed_len], app_data, sizeof(app_data));
  signed_len += sizeof(app_data);

  uint8_t signature[SIGNATURE_SIZE] = {};
  signer.sign(signature, signed_message, signed_len);
  signature[0] ^= 0x01;

  mesh::LocalIdentity* identities[] = {&receiver_id};
  IdentityDispatchTestRadio radio;
  IdentityDispatchTestClock clock;
  IdentityDispatchTestRng rng;
  IdentityDispatchTestRTC rtc;
  IdentityDispatchTestPacketManager manager;
  IdentityDispatchTestTables tables;
  IdentityDispatchTestMesh receiver(radio, clock, rng, rtc, manager, tables, identities, 1, nullptr, 0);
  receiver.forward_allowed = false;

  mesh::Packet packet;
  packet.header = (PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  packet.path_len = 0;
  size_t payload_len = 0;
  memcpy(&packet.payload[payload_len], signer.pub_key, PUB_KEY_SIZE);
  payload_len += PUB_KEY_SIZE;
  memcpy(&packet.payload[payload_len], &timestamp, sizeof(timestamp));
  payload_len += sizeof(timestamp);
  memcpy(&packet.payload[payload_len], signature, SIGNATURE_SIZE);
  payload_len += SIGNATURE_SIZE;
  memcpy(&packet.payload[payload_len], app_data, sizeof(app_data));
  payload_len += sizeof(app_data);
  packet.payload_len = (uint8_t)payload_len;

  EXPECT_EQ(ACTION_RELEASE, receiver.receive(&packet));
  EXPECT_EQ(1, tables.marked_count);
  EXPECT_EQ(0, receiver.advert_dispatch_count);
  EXPECT_EQ(0, receiver.forward_checks);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
