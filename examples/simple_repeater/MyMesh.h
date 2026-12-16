#pragma once

#include <Arduino.h>
#include <Mesh.h>
#include <RTClib.h>
#include <target.h>

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  #include <InternalFileSystem.h>
#elif defined(RP2040_PLATFORM)
  #include <LittleFS.h>
#elif defined(ESP32)
  #include <SPIFFS.h>
  using File = fs::File;
#endif

#ifdef WITH_RS232_BRIDGE
#include "helpers/bridges/RS232Bridge.h"
#define WITH_BRIDGE
#endif

#ifdef WITH_ESPNOW_BRIDGE
#include "helpers/bridges/ESPNowBridge.h"
#define WITH_BRIDGE
#endif

#include <helpers/AdvertDataHelpers.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/ClientACL.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/CommonCLI.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/StatsFormatHelper.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/RegionMap.h>
#include <helpers/RoutingPolicy.h>
#include <helpers/RoomPostQueueCore.h>
#include <helpers/DiagnosticCore.h>
#include "RateLimiter.h"

#ifdef WITH_BRIDGE
extern AbstractBridge* bridge;
#endif

struct RepeaterStats {
  uint16_t batt_milli_volts;
  uint16_t curr_tx_queue_len;
  int16_t  noise_floor;
  int16_t  last_rssi;
  uint32_t n_packets_recv;
  uint32_t n_packets_sent;
  uint32_t total_air_time_secs;
  uint32_t total_up_time_secs;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  uint16_t err_events;                // was 'n_full_events'
  int16_t  last_snr;   // x 4
  uint16_t n_direct_dups, n_flood_dups;
  uint32_t total_rx_air_time_secs;
  uint32_t n_recv_errors;
};

struct NeighbourInfo {
  mesh::Identity id;
  uint32_t advert_timestamp;
  uint32_t heard_timestamp;
  int8_t snr; // multiplied by 4, user should divide to get float value
};

#ifndef FIRMWARE_BUILD_DATE
  #define FIRMWARE_BUILD_DATE   "3 Dec 2026"
#endif

#ifndef FIRMWARE_VERSION
  #define FIRMWARE_VERSION   "v1.19.0"
#endif

#define PACKET_LOG_FILE  "/packet_log"

#ifndef ROOM_MAX_UNSYNCED_POSTS
  #define ROOM_MAX_UNSYNCED_POSTS 32
#endif
#define ROOM_MAX_POST_TEXT_LEN (160-9)
#define ROOM_SERVER_RESPONSE_DELAY 300
#define ROOM_TXT_ACK_DELAY 200
#include <helpers/RoomTxPriority.h>
#define ROOM_MAX_PENDING_TX 4
#define ROOM_RESERVED_FREE_PACKETS 4
#define ROOM_PENDING_POST_QUEUE_CAPACITY 2

#if defined(ROOM_EXTRA_FS)
// Room authentication settings are persisted on the dedicated Room filesystem.
// They intentionally do not share the Repeater's credentials or read-only flag.
class RoomServerPrefs : public ConfigSerializer {
public:
  char room_name[32];
  char admin_password[16];
  char guest_password[16];
  uint8_t allow_read_only;
  uint8_t advert_interval;
  uint8_t flood_advert_interval;

protected:
  void structure() override {
    def("name", room_name, sizeof(room_name));
    def("admin", admin_password, sizeof(admin_password));
    def("guest", guest_password, sizeof(guest_password));
    def("read_only", allow_read_only);
    def("adv_int", advert_interval);
    def("flood_adv_int", flood_advert_interval);
  }

public:
  RoomServerPrefs()
      : ConfigSerializer(),
        allow_read_only(0),
        advert_interval(0),
        flood_advert_interval(47) {
    memset(room_name, 0, sizeof(room_name));
    memset(admin_password, 0, sizeof(admin_password));
    memset(guest_password, 0, sizeof(guest_password));
  }
  bool valid() const {
    return memchr(room_name, 0, sizeof(room_name)) != NULL &&
           admin_password[0] != 0 &&
           memchr(admin_password, 0, sizeof(admin_password)) != NULL &&
           memchr(guest_password, 0, sizeof(guest_password)) != NULL &&
           allow_read_only <= 1 &&
           advert_interval <= 120 &&
           flood_advert_interval <= 168;
  }
  void markChanged() { markDirty(); }
  void copyValuesFrom(const RoomServerPrefs& src) {
    memcpy(room_name, src.room_name, sizeof(room_name));
    memcpy(admin_password, src.admin_password, sizeof(admin_password));
    memcpy(guest_password, src.guest_password, sizeof(guest_password));
    allow_read_only = src.allow_read_only;
    advert_interval = src.advert_interval;
    flood_advert_interval = src.flood_advert_interval;
    clearDirty();
  }
};

struct RoomPostInfo {
  mesh::Identity author;
  uint32_t sequence;
  uint32_t post_timestamp;
  uint32_t origin_timestamp;
  char text[ROOM_MAX_POST_TEXT_LEN + 1];
};
#endif

class MyMesh : public mesh::Mesh, public CommonCLICallbacks {
  FILESYSTEM* _fs;
#if defined(ROOM_EXTRA_FS)
  FILESYSTEM* _room_fs;
#endif
  bool room_service_enabled;
#if defined(ROOM_EXTRA_FS)
  bool (*room_format_callback)() = nullptr;
#endif
  uint32_t last_millis;
  uint64_t uptime_millis;
  unsigned long next_local_advert, next_flood_advert;
#if defined(ROOM_EXTRA_FS)
  unsigned long room_next_local_advert, room_next_flood_advert;
#endif
  bool _logging;
  NodePrefs _prefs;
#if defined(ROOM_EXTRA_FS)
  RoomServerPrefs room_prefs;
  bool room_prefs_ready;
#endif
  ClientACL  acl;
#if defined(ROOM_EXTRA_FS)
  ClientACL room_acl;
  ReplyEchoGuard _room_reply_echo;
  mesh::LocalIdentity room_id;
#endif
  ReplyEchoGuard _reply_echo;
  CommonCLI _cli;
  uint8_t reply_data[MAX_PACKET_PAYLOAD];
  uint8_t reply_path[MAX_PATH_SIZE];
  uint8_t reply_path_len;
  TransportKeyStore key_store;
  RegionMap region_map, temp_map;
  RegionEntry* load_stack[8];
  RegionEntry* recv_pkt_region;
  TransportKey default_scope;
  uint32_t last_read_time;
  RateLimiter discover_limiter, anon_limiter;
  uint32_t pending_discover_tag;
  unsigned long pending_discover_until;
  bool region_load_active;
  unsigned long dirty_contacts_expiry;
#if MAX_NEIGHBOURS
  NeighbourInfo neighbours[MAX_NEIGHBOURS];
#endif
  CayenneLPP telemetry;
  unsigned long set_radio_at, revert_radio_at;
  float pending_freq;
  float pending_bw;
  uint8_t pending_sf;
  uint8_t pending_cr;
  // Peer indexes are bounded by MAX_CLIENTS (32 by default); uint8_t is
  // sufficient and saves 192 bytes across both Repeater and Room lookup tables.
  static_assert(MAX_CLIENTS <= 255, "Peer index storage requires MAX_CLIENTS <= 255");
  uint8_t matching_peer_indexes[MAX_CLIENTS];
#if defined(ROOM_EXTRA_FS)
  uint8_t room_matching_peer_indexes[MAX_CLIENTS];
  unsigned long room_dirty_contacts_expiry, room_next_push, room_storage_retry_at;
  uint16_t room_num_posted, room_num_post_pushes;
  int room_next_client_idx, room_next_post_idx;
  uint8_t room_post_count, room_journal_slot;
  uint32_t room_journal_generation, room_next_sequence, room_journal_size;
  bool room_journal_ready, room_journal_needs_compact;
  RoomPostInfo room_posts[ROOM_MAX_UNSYNCED_POSTS];
  RoomPostQueue<ROOM_PENDING_POST_QUEUE_CAPACITY, PUB_KEY_SIZE, ROOM_MAX_POST_TEXT_LEN + 1> room_pending_posts;
#endif
  DiagnosticEventQueue<16> diagnostic_events;
  DiagnosticEventHistory<16> diagnostic_history;
  DiagnosticFilter diagnostic_filter;
  DiagnosticCounters diagnostic_counters;
  bool diagnostic_live;
  uint32_t rtc_floor_saved;
#if defined(WITH_RS232_BRIDGE)
  RS232Bridge bridge;
#elif defined(WITH_ESPNOW_BRIDGE)
  ESPNowBridge bridge;
#endif

  void putNeighbour(const mesh::Identity& id, uint32_t timestamp, float snr);
  uint8_t handleLoginReq(const mesh::Identity& sender, const uint8_t* secret, uint32_t sender_timestamp, const uint8_t* data, bool is_flood);
  uint8_t handleAnonRegionsReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data);
  uint8_t handleAnonOwnerReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data);
  uint8_t handleAnonClockReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data);
  int handleRequest(ClientInfo* sender, uint32_t sender_timestamp, uint8_t* payload, size_t payload_len);
  int handleRequest(ClientInfo *sender, uint32_t sender_timestamp, uint8_t req_type, uint8_t *payload, size_t payload_len);
  mesh::Packet* createSelfAdvert();
#if defined(ROOM_EXTRA_FS)
  mesh::Packet* createRoomAdvert();
  bool roomAddPost(ClientInfo* client, const char* text, uint32_t origin_timestamp);
  bool processRoomPostQueue();
  bool roomStorePost(const mesh::Identity& author, const char* text, uint32_t origin_timestamp = 0);
  void loadRoomPosts();
  bool loadRoomSettings();
  bool saveRoomSettings();
  bool compactRoomPosts();
  bool verifyRoomPostFile(uint8_t slot, uint32_t* generation, bool load_posts);
  bool roomPushPost(ClientInfo* client, RoomPostInfo& post);
  uint8_t roomGetUnsyncedCount(ClientInfo* client);
  bool processRoomAck(const uint8_t* data);
  int handleRoomRequest(ClientInfo* sender, uint32_t sender_timestamp, uint8_t* payload, size_t payload_len);
  void handleRoomCommand(uint32_t sender_timestamp, char* command, char* reply);
  void onRoomAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len);
  void onRoomPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len);
  bool onRoomPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len);
  void roomLoop();
  void updateRoomAdvertTimer();
  void updateRoomFloodAdvertTimer();
#endif
  void restoreClockFloor();
  void persistClockFloor(uint32_t epoch, bool force = false);
  void clearClockFloor();
  void recordDiagnostic(uint8_t level, uint8_t subsystem, uint16_t code, uint32_t arg0 = 0, uint32_t arg1 = 0);

  File openAppend(const char* fname);
  bool isLooped(const mesh::Packet* packet, const uint8_t max_counters[]);
  bool telemHasChanged(ClientInfo* c);

protected:
  float getAirtimeBudgetFactor() const override {
    return _prefs.airtime_factor;
  }

  bool allowPacketForward(const mesh::Packet* packet) override;
  const char* getLogDateTime() override;
  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;

  void logRx(mesh::Packet* pkt, int len, float score) override;
  void logTx(mesh::Packet* pkt, int len) override;
  void logTxFail(mesh::Packet* pkt, int len) override;
  int calcRxDelay(float score, uint32_t air_time) const override;

  uint32_t getRetransmitDelay(const mesh::Packet* packet) override;
  uint32_t getDirectRetransmitDelay(const mesh::Packet* packet) override;

  int getInterferenceThreshold() const override {
    return _prefs.interference_threshold;
  }
  bool getCADEnabled() const override {
    return _prefs.cad_enabled;
  }
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  uint8_t getExtraAckTransmitCount() const override {
    return _prefs.multi_acks;
  }

#if ENV_INCLUDE_GPS == 1
  void applyGpsPrefs() {
    if (sensors.getSettingByKey("gps_interval") != nullptr) {
      // gps_interval was introduced only for EnvironmentSensorManager
      // and has little interest ... kept only as a legacy
      char interval[11];
      snprintf(interval, sizeof(interval), "%lu", (unsigned long)_prefs.gps_interval);
      sensors.setSettingValue("gps_interval", interval);
    }
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif

  mesh::DispatcherAction onRecvPacket(mesh::Packet* pkt) override;

  void onAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len) override;
  int searchPeersByHash(const uint8_t* hash) override;
  void getPeerSharedSecret(uint8_t* dest_secret, int peer_idx) override;
#if defined(ROOM_EXTRA_FS)
  void onAnonDataRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data, size_t len) override;
  void onPeerDataRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  bool onPeerPathRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  int searchPeersByHashForIdentity(const mesh::LocalIdentity& local_id, const uint8_t* hash) override;
  void getPeerSharedSecretForIdentity(const mesh::LocalIdentity& local_id, uint8_t* dest_secret, int peer_idx) override;
#endif
  int getLocalIdentityCount() const override {
#if defined(ROOM_EXTRA_FS)
    return room_service_enabled ? 2 : 1;
#else
    return 1;
#endif
  }
  mesh::LocalIdentity* getLocalIdentity(int idx) override {
#if defined(ROOM_EXTRA_FS)
    return idx == 0 ? &self_id : (idx == 1 && room_service_enabled ? &room_id : NULL);
#else
    return idx == 0 ? &self_id : NULL;
#endif
  }
public:
#if defined(ROOM_EXTRA_FS)
  void setRoomIdentity(const mesh::LocalIdentity& id) { room_id = id; }
  mesh::LocalIdentity& getRoomIdentity() { return room_id; }
#endif
  bool isRoomServiceEnabled() const { return room_service_enabled; }
#if defined(ROOM_EXTRA_FS)
  void setRoomFormatCallback(bool (*fn)()) { room_format_callback = fn; }
#endif
  void setDiagnosticLive(bool enabled) { diagnostic_live = enabled; }
  bool isDiagnosticLive() const { return diagnostic_live; }
  void setDiagnosticLevel(uint8_t level) { if (level <= DIAG_LEVEL_TRACE) diagnostic_filter.minimum_level = level; }
  bool setDiagnosticSubsystem(const char* name);
  bool popDiagnosticEvent(DiagnosticEvent& event) { return diagnostic_events.pop(event); }
  size_t getDiagnosticHistoryCount() const { return diagnostic_history.size(); }
  bool getDiagnosticHistory(size_t index, DiagnosticEvent& event) const { return diagnostic_history.get(index, event); }
  const DiagnosticCounters& getDiagnosticCounters() const { return diagnostic_counters; }
  uint32_t getDiagnosticDroppedEvents() const { return diagnostic_events.droppedCount(); }
  uint32_t getDiagnosticHistoryOverwrites() const { return diagnostic_history.overwrittenCount(); }
  void onAdvertRecv(mesh::Packet* packet, const mesh::Identity& id, uint32_t timestamp, const uint8_t* app_data, size_t app_data_len);
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data, size_t len) override;
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onControlDataRecv(mesh::Packet* packet) override;
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;

  void sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size);

public:
  MyMesh(mesh::MainBoard& board, mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::MeshTables& tables);

  void begin(FILESYSTEM* fs, FILESYSTEM* room_fs = NULL);
  void sendNodeDiscoverReq();
  const char* getFirmwareVer() override { return FIRMWARE_VERSION; }
  const char* getBuildDate() override { return FIRMWARE_BUILD_DATE; }
  const char* getRole() override { return "repeater"; }
  const char* getNodeName() { return _prefs.node_name; }
  NodePrefs* getNodePrefs() {
    return &_prefs;
  }
  bool isHiddenNode() const {
    return _prefs.advert_interval == 0 && _prefs.flood_advert_interval == 0;
  }

  bool savePrefs() override {
    return _cli.savePrefs(_fs);
  }

  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size);
#if defined(ROOM_EXTRA_FS)
  bool canQueueRoomPacket(mesh::Packet* packet);
  bool sendRoomFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size, uint8_t priority = ROOM_TX_PRIORITY);
  bool sendRoomFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size, uint8_t priority = ROOM_TX_PRIORITY);
  bool sendRoomDirectPriority(mesh::Packet* packet, const uint8_t* path, uint8_t path_len, uint32_t delay_millis, uint8_t priority = ROOM_TX_PRIORITY);
  bool sendRoomZeroHopPriority(mesh::Packet* packet, uint32_t delay_millis, uint8_t priority = ROOM_TX_PRIORITY);
#endif

  // CommonCLICallbacks
  void applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) override;
  bool formatFileSystem() override;
  void sendSelfAdvertisement(int delay_millis, bool flood) override;
#if defined(ROOM_EXTRA_FS)
  void sendRoomSelfAdvertisement(int delay_millis, bool flood);
#endif
  void updateAdvertTimer() override;
  void updateFloodAdvertTimer() override;

  void setLoggingOn(bool enable) override { _logging = enable; }

  void eraseLogFile() override {
    _fs->remove(PACKET_LOG_FILE);
  }

  void dumpLogFile() override;
  void setTxPower(int8_t power_dbm) override;
  void formatNeighborsReply(char *reply) override;
  void removeNeighbor(const uint8_t* pubkey, int key_len) override;
  void formatStatsReply(char *reply) override;
  void formatRadioStatsReply(char *reply) override;
  void formatPacketStatsReply(char *reply) override;
  void startRegionsLoad() override;
  bool saveRegions() override;
  void onDefaultRegionChanged(const RegionEntry* r) override;

  mesh::LocalIdentity& getSelfId() override { return self_id; }

  void saveIdentity(const mesh::LocalIdentity& new_id) override;
  void clearStats() override;

  bool handleDiagnosticCommand(char* command, char* reply); // USB serial only; never dispatched by network/Ethernet CLI
  void handleCommand(uint32_t sender_timestamp, char* command, char* reply);
  void loop();
#if defined(RESOURCE_AUDIT)
  void printResourceRuntimeStats();
#endif

#if defined(WITH_BRIDGE)
  void setBridgeState(bool enable) override {
    if (enable == bridge.isRunning()) return;
    if (enable)
    {
      bridge.begin();
    }
    else 
    {
      bridge.end();
    }
  }

  void restartBridge() override {
    if (!bridge.isRunning()) return;
    bridge.end();
    bridge.begin();
  }
#endif

  // To check if there is pending work
  bool hasPendingWork() const;

  bool setRxBoostedGain(bool enable) override;

  #if defined(USE_LR2021)
  virtual bool configSideDetectors(const uint8_t sideDetSFs[], uint8_t num, float bw) override;
  #endif

};
