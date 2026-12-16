#include "MyMesh.h"
#include "helpers/ClockFloorCore.h"
#include "helpers/RoomSequence.h"
#include "helpers/RoomAuthCore.h"
#include "helpers/RemoteAdminCore.h"
#include "helpers/RoomJournalCore.h"
#include <stddef.h>
#include <new>
#include <algorithm>
#include <helpers/sensors/LPPDataHelpers.h>
#include <helpers/UTF8Helpers.h>

#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
  #include <task.h>
  #include <malloc.h>
  #include <string.h>
#endif

#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
// Bench-only cooperative-loop timing. These counters are absent from production builds.
static uint32_t resource_last_dispatch_us = 0;
static uint32_t resource_max_dispatch_gap_us = 0;
static uint32_t resource_max_room_loop_us = 0;
static uint32_t resource_max_room_storage_us = 0;
static constexpr UBaseType_t RESOURCE_MAX_TASKS = 16;
static TaskStatus_t resource_task_status[RESOURCE_MAX_TASKS];

static void resourceUpdateMax(uint32_t& maximum, uint32_t elapsed) {
  if (elapsed > maximum) maximum = elapsed;
}
#endif

/* ------------------------------ Config -------------------------------- */

#ifndef LORA_FREQ
  #define LORA_FREQ 915.0
#endif
#ifndef LORA_BW
  #define LORA_BW 250
#endif
#ifndef LORA_SF
  #define LORA_SF 10
#endif
#ifndef LORA_CR
  #define LORA_CR 5
#endif
#ifndef LORA_TX_POWER
  #define LORA_TX_POWER 20
#endif

#ifndef ADVERT_NAME
  #define ADVERT_NAME "repeater"
#endif
#ifndef ADVERT_LAT
  #define ADVERT_LAT 0.0
#endif
#ifndef ADVERT_LON
  #define ADVERT_LON 0.0
#endif

#ifndef ADMIN_PASSWORD
  #define ADMIN_PASSWORD "password"
#endif

#ifndef SERVER_RESPONSE_DELAY
  #define SERVER_RESPONSE_DELAY 300
#endif

#ifndef TXT_ACK_DELAY
  #define TXT_ACK_DELAY 200
#endif

#ifndef SENSOR_READ_INTERVAL_SECS
  #define SENSOR_READ_INTERVAL_SECS  60
#endif

#ifndef TELEM_SUBSCRIBE_MAX_SECS
  #define TELEM_SUBSCRIBE_MAX_SECS  3600
#endif

#define FIRMWARE_VER_LEVEL       2

#define REQ_TYPE_GET_STATUS         0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE         0x02
#define REQ_TYPE_GET_TELEMETRY_DATA 0x03
#define REQ_TYPE_GET_ACCESS_LIST    0x05
#define REQ_TYPE_GET_NEIGHBOURS     0x06
#define REQ_TYPE_GET_OWNER_INFO     0x07     // FIRMWARE_VER_LEVEL >= 2

#define REQ_TYPE_SUBSCRIBE           0x08
#define REQ_TYPE_UNSUBSCRIBE         0x09

#define RESP_SERVER_LOGIN_OK        0 // response to ANON_REQ

#define ANON_REQ_TYPE_REGIONS      0x01
#define ANON_REQ_TYPE_OWNER        0x02
#define ANON_REQ_TYPE_BASIC        0x03   // just remote clock

#define CLI_REPLY_DELAY_MILLIS      600

#define LAZY_CONTACTS_WRITE_DELAY    5000

void MyMesh::putNeighbour(const mesh::Identity &id, uint32_t timestamp, float snr) {
#if MAX_NEIGHBOURS // check if neighbours enabled
  // find existing neighbour, else use least recently updated
  uint32_t oldest_timestamp = 0xFFFFFFFF;
  NeighbourInfo *neighbour = &neighbours[0];
  for (int i = 0; i < MAX_NEIGHBOURS; i++) {
    // if neighbour already known, we should update it
    if (id.matches(neighbours[i].id)) {
      neighbour = &neighbours[i];
      break;
    }

    // otherwise we should update the least recently updated neighbour
    if (neighbours[i].heard_timestamp < oldest_timestamp) {
      neighbour = &neighbours[i];
      oldest_timestamp = neighbour->heard_timestamp;
    }
  }

  // update neighbour info
  neighbour->id = id;
  neighbour->advert_timestamp = timestamp;
  neighbour->heard_timestamp = getRTCClock()->getCurrentTime();
  neighbour->snr = (int8_t)(snr * 4);
#endif
}

uint8_t MyMesh::handleLoginReq(const mesh::Identity& sender, const uint8_t* secret, uint32_t sender_timestamp, const uint8_t* data, bool is_flood) {
  ClientInfo* client = NULL;
  if (data[0] == 0) {   // blank password, just check if sender is in ACL
    client = acl.getClient(sender.pub_key, PUB_KEY_SIZE);
    if (client == NULL) {
    #if MESH_DEBUG
      MESH_DEBUG_PRINTLN("Login, sender not in ACL");
    #endif
    }
  }
  if (client == NULL) {
    uint8_t perms;
    if (strcmp((char *)data, _prefs.password) == 0) { // check for valid admin password
      perms = PERM_ACL_ADMIN;
    } else if (_prefs.ro_password[0] && strcmp((char *)data, _prefs.ro_password) == 0) { // check read-only password
      perms = PERM_ACL_READ_ONLY;
    } else if (strcmp((char *)data, _prefs.guest_password) == 0) { // check guest password
      perms = PERM_ACL_GUEST;
    } else {
#if MESH_DEBUG
      MESH_DEBUG_PRINTLN("Invalid password: %s", data);
#endif
      return 0;
    }

    bool shared_pw = perms != PERM_ACL_ADMIN;
    client = acl.putClient(sender, 0, shared_pw);  // add to contacts (if not already known)
    if (!client) {
      MESH_DEBUG_PRINTLN("Login rejected: contact table is full of administrators");
      return 0;
    }
    if (sender_timestamp <= client->last_timestamp) {
      MESH_DEBUG_PRINTLN("Possible login replay attack!");
      return 0;
    }

    MESH_DEBUG_PRINTLN("Login success!");
    client->last_timestamp = sender_timestamp;
    if (!shared_pw || client->permissions == 0 || client->shared_login) {  // shared passwords don't change saved entries
      client->permissions &= ~PERM_ACL_ROLE_MASK;
      client->permissions |= perms;
      client->shared_login = shared_pw;
    }
    memcpy(client->shared_secret, secret, PUB_KEY_SIZE);

    if (!shared_pw) {   // keep number of FS writes to a minimum
      dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
    }
  }
  client->last_activity = getRTCClock()->getCurrentTime();

  if (is_flood) {
    client->out_path_len = OUT_PATH_UNKNOWN;  // need to rediscover out_path
  }

  uint32_t now = getRTCClock()->getCurrentTimeUnique();
  memcpy(reply_data, &now, 4);   // response packets always prefixed with timestamp
  reply_data[4] = RESP_SERVER_LOGIN_OK;
  reply_data[5] = 0;  // Legacy: was recommended keep-alive interval (secs / 16)
  reply_data[6] = client->isAdmin() ? 1 : 0;
  reply_data[7] = client->permissions;
  getRNG()->random(&reply_data[8], 4);   // random blob to help packet-hash uniqueness
  reply_data[12] = FIRMWARE_VER_LEVEL;  // New field

  return 13;  // reply length
}

uint8_t MyMesh::handleAnonRegionsReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data) {
  if (anon_limiter.allow(rtc_clock.getCurrentTime())) {
    // request data has: {reply-path-len}{reply-path}
    reply_path_len = *data++;
    if (!mesh::Packet::isValidPathLen(reply_path_len)) return 0;  // reject - bad encoding

    mesh::Packet::writePath(reply_path, data, reply_path_len);
    // data += (uint8_t)reply_path_len * reply_path_hash_size;

    memcpy(reply_data, &sender_timestamp, 4);   // prefix with sender_timestamp, like a tag
    uint32_t now = getRTCClock()->getCurrentTime();
    memcpy(&reply_data[4], &now, 4);     // include our clock (for easy clock sync, and packet hash uniqueness)

    return 8 + region_map.exportNamesTo((char *) &reply_data[8], sizeof(reply_data) - 12, REGION_DENY_FLOOD);   // reply length
  }
  return 0;
}

uint8_t MyMesh::handleAnonOwnerReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data) {
  if (anon_limiter.allow(rtc_clock.getCurrentTime())) {
    // request data has: {reply-path-len}{reply-path}
    reply_path_len = *data++;
    if (!mesh::Packet::isValidPathLen(reply_path_len)) return 0;  // reject - bad encoding

    mesh::Packet::writePath(reply_path, data, reply_path_len);
    // data += (uint8_t)reply_path_len * reply_path_hash_size;

    memcpy(reply_data, &sender_timestamp, 4);   // prefix with sender_timestamp, like a tag
    uint32_t now = getRTCClock()->getCurrentTime();
    memcpy(&reply_data[4], &now, 4);     // include our clock (for easy clock sync, and packet hash uniqueness)
    sprintf((char *) &reply_data[8], "%s\n%s", _prefs.node_name, _prefs.owner_info);

    return 8 + strlen((char *) &reply_data[8]);   // reply length
  }
  return 0;
}

uint8_t MyMesh::handleAnonClockReq(const mesh::Identity& sender, uint32_t sender_timestamp, const uint8_t* data) {
  if (anon_limiter.allow(rtc_clock.getCurrentTime())) {
    // request data has: {reply-path-len}{reply-path}
    reply_path_len = *data++;
    if (!mesh::Packet::isValidPathLen(reply_path_len)) return 0;  // reject - bad encoding

    mesh::Packet::writePath(reply_path, data, reply_path_len);
    // data += (uint8_t)reply_path_len * reply_path_hash_size;

    memcpy(reply_data, &sender_timestamp, 4);   // prefix with sender_timestamp, like a tag
    uint32_t now = getRTCClock()->getCurrentTime();
    memcpy(&reply_data[4], &now, 4);     // include our clock (for easy clock sync, and packet hash uniqueness)
    reply_data[8] = 0;  // features
#ifdef WITH_RS232_BRIDGE
    reply_data[8] |= 0x01;  // is bridge, type UART
#elif WITH_ESPNOW_BRIDGE
    reply_data[8] |= 0x03;  // is bridge, type ESP-NOW
#endif
    if (_prefs.disable_fwd) {   // is this repeater currently disabled
      reply_data[8] |= 0x80;  // is disabled
    }
    // TODO:  add some kind of moving-window utilisation metric, so can query 'how busy' is this repeater
    return 9;   // reply length
  }
  return 0;
}

/* --------------------- Cayenne LPP helpers ----------------------------*/

static float findTelemValue(const uint8_t* buf, uint8_t size, uint8_t channel, uint8_t type, float def_value) {
  uint8_t i = 0;

  while (i + 2 < size) {
    // Get channel #
    uint8_t ch = buf[i++];
    // Get data type
    uint8_t t = buf[i++];
    uint8_t sz = LPPData::getDataSize(t);

    if (ch == channel && t == type) {
      return LPPData::getFloat(&buf[i], sz, LPPData::getMultiplier(t), LPPData::isSigned(t));
    }
    i += sz;  // skip
  }
  return def_value;   // not found
}

/* ------------------ end Cayenne LPP helpers ----------------------*/

bool MyMesh::telemHasChanged(ClientInfo* c) {
  auto buf = telemetry.getBuffer();
  uint8_t size = telemetry.getSize();
  uint8_t i = 0;
  bool changed = false;

  while (i + 2 < c->extra.sensor.min_deltas_len) {
    uint8_t ch = c->extra.sensor.min_deltas[i];    // Get channel #
    uint8_t t = c->extra.sensor.min_deltas[i + 1];     // Get data type
    uint8_t sz = LPPData::getDataSize(t);

    float min_delta = LPPData::getFloat(&c->extra.sensor.min_deltas[i + 2], sz, LPPData::getMultiplier(t), LPPData::isSigned(t));
    float pv = LPPData::getFloat(&c->extra.sensor.prev_telem[i + 2], sz, LPPData::getMultiplier(t), LPPData::isSigned(t));

    float v = findTelemValue(buf, size, ch, t, 0.0f);
    if (abs(v - pv) > min_delta) changed = true;   // Yes, has changed

    i += 2 + sz;  // skip
  }
  if (changed) {
    // take snapshot of all _monitored_ telem values, for next cycle
    i = 0;
    while (i + 2 < c->extra.sensor.min_deltas_len) {
      uint8_t ch = c->extra.sensor.min_deltas[i];    // Get channel #
      uint8_t t = c->extra.sensor.min_deltas[i + 1];     // Get data type
      uint8_t sz = LPPData::getDataSize(t);

      c->extra.sensor.prev_telem[i] = ch;
      c->extra.sensor.prev_telem[i + 1] = t;

      float v = findTelemValue(buf, size, ch, t, 0.0f);
      LPPData::putFloat(&c->extra.sensor.prev_telem[i + 2], v, sz, LPPData::getMultiplier(t), LPPData::isSigned(t));

      i += 2 + sz;  // skip
    }
  }
  return changed;
}

int MyMesh::handleRequest(ClientInfo *sender, uint32_t sender_timestamp, uint8_t *payload, size_t payload_len) {
  // uint32_t now = getRTCClock()->getCurrentTimeUnique();
  // memcpy(reply_data, &now, 4);   // response packets always prefixed with timestamp
  memcpy(reply_data, &sender_timestamp, 4); // reflect sender_timestamp back in response packet (kind of like a 'tag')

  if (payload[0] == REQ_TYPE_GET_STATUS) {  // guests can also access this now
    RepeaterStats stats;
    stats.batt_milli_volts = board.getBattMilliVolts();
    stats.curr_tx_queue_len = _mgr->getOutboundTotal();
    stats.noise_floor = (int16_t)_radio->getNoiseFloor();
    stats.last_rssi = (int16_t)radio_driver.getLastRSSI();
    stats.n_packets_recv = radio_driver.getPacketsRecv();
    stats.n_packets_sent = radio_driver.getPacketsSent();
    stats.total_air_time_secs = getTotalAirTime() / 1000;
    stats.total_up_time_secs = uptime_millis / 1000;
    stats.n_sent_flood = getNumSentFlood();
    stats.n_sent_direct = getNumSentDirect();
    stats.n_recv_flood = getNumRecvFlood();
    stats.n_recv_direct = getNumRecvDirect();
    stats.err_events = _err_flags;
    stats.last_snr = (int16_t)(radio_driver.getLastSNR() * 4);
    stats.n_direct_dups = std::min<uint32_t>(((SimpleMeshTables *)getTables())->getNumDirectDups(), 0xFFFF);
    stats.n_flood_dups = std::min<uint32_t>(((SimpleMeshTables *)getTables())->getNumFloodDups(), 0xFFFF);
    stats.total_rx_air_time_secs = getReceiveAirTime() / 1000;
    stats.n_recv_errors = radio_driver.getPacketsRecvErrors();
    memcpy(&reply_data[4], &stats, sizeof(stats));

    return 4 + sizeof(stats); //  reply_len
  }
  if (payload[0] == REQ_TYPE_GET_TELEMETRY_DATA) {
    uint8_t perm_mask = ~(payload[1]); // NEW: first reserved byte (of 4), is now inverse mask to apply to permissions

    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);

    // query other sensors -- target specific
    if ((sender->permissions & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST) {
      perm_mask = 0x00;  // just base telemetry allowed
    }
    sensors.querySensors(perm_mask, telemetry);

	// This default temperature will be overridden by external sensors (if any)
    float temperature = board.getMCUTemperature();
    if(!isnan(temperature)) { // Supported boards with built-in temperature sensor. ESP32-C3 may return NAN
      telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
    }

    uint8_t tlen = telemetry.getSize();
    memcpy(&reply_data[4], telemetry.getBuffer(), tlen);
    return 4 + tlen; // reply_len
  }
  if (payload[0] == REQ_TYPE_GET_ACCESS_LIST && sender->isAdmin()) {
    uint8_t res1 = payload[1];   // reserved for future  (extra query params)
    uint8_t res2 = payload[2];
    if (res1 == 0 && res2 == 0) {
      uint8_t ofs = 4;
      for (int i = 0; i < acl.getNumClients() && ofs + 7 <= sizeof(reply_data) - 4; i++) {
        auto c = acl.getClientByIdx(i);
        if (c->permissions == 0) continue;  // skip deleted entries
        memcpy(&reply_data[ofs], c->id.pub_key, 6); ofs += 6;  // just 6-byte pub_key prefix
        reply_data[ofs++] = c->permissions;
      }
      return ofs;
    }
  }
  if (payload[0] == REQ_TYPE_GET_NEIGHBOURS) {
    uint8_t request_version = payload[1];
    if (request_version == 0) {

      // reply data offset (after response sender_timestamp/tag)
      int reply_offset = 4;

      // get request params
      uint8_t count = payload[2]; // how many neighbours to fetch (0-255)
      uint16_t offset;
      memcpy(&offset, &payload[3], 2); // offset from start of neighbours list (0-65535)
      uint8_t order_by = payload[5]; // how to order neighbours. 0=newest_to_oldest, 1=oldest_to_newest, 2=strongest_to_weakest, 3=weakest_to_strongest
      uint8_t pubkey_prefix_length = payload[6]; // how many bytes of neighbour pub key we want
      // we also send a 4 byte random blob in payload[7...10] to help packet uniqueness

      MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS count=%d, offset=%d, order_by=%d, pubkey_prefix_length=%d", count, offset, order_by, pubkey_prefix_length);

      // clamp pub key prefix length to max pub key length
      if(pubkey_prefix_length > PUB_KEY_SIZE){
        pubkey_prefix_length = PUB_KEY_SIZE;
        MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS invalid pubkey_prefix_length=%d clamping to %d", pubkey_prefix_length, PUB_KEY_SIZE);
      }

      // create copy of neighbours list, skipping empty entries so we can sort it separately from main list
      int16_t neighbours_count = 0;
#if MAX_NEIGHBOURS
      NeighbourInfo* sorted_neighbours[MAX_NEIGHBOURS];
      for (int i = 0; i < MAX_NEIGHBOURS; i++) {
        auto neighbour = &neighbours[i];
        if (neighbour->heard_timestamp > 0) {
          sorted_neighbours[neighbours_count] = neighbour;
          neighbours_count++;
        }
      }

      // sort neighbours based on order
      if (order_by == 0) {
        // sort by newest to oldest
        MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS sorting newest to oldest");
        std::sort(sorted_neighbours, sorted_neighbours + neighbours_count, [](const NeighbourInfo* a, const NeighbourInfo* b) {
          return a->heard_timestamp > b->heard_timestamp; // desc
        });
      } else if (order_by == 1) {
        // sort by oldest to newest
        MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS sorting oldest to newest");
        std::sort(sorted_neighbours, sorted_neighbours + neighbours_count, [](const NeighbourInfo* a, const NeighbourInfo* b) {
          return a->heard_timestamp < b->heard_timestamp; // asc
        });
      } else if (order_by == 2) {
        // sort by strongest to weakest
        MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS sorting strongest to weakest");
        std::sort(sorted_neighbours, sorted_neighbours + neighbours_count, [](const NeighbourInfo* a, const NeighbourInfo* b) {
          return a->snr > b->snr; // desc
        });
      } else if (order_by == 3) {
        // sort by weakest to strongest
        MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS sorting weakest to strongest");
        std::sort(sorted_neighbours, sorted_neighbours + neighbours_count, [](const NeighbourInfo* a, const NeighbourInfo* b) {
          return a->snr < b->snr; // asc
        });
      }
#endif

      // build results buffer
      int results_count = 0;
      int results_offset = 0;
      uint8_t results_buffer[130];
      for(int index = 0; index < count && index + offset < neighbours_count; index++){

        // stop if we can't fit another entry in results
        int entry_size = pubkey_prefix_length + 4 + 1;
        if(results_offset + entry_size > sizeof(results_buffer)){
          MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS no more entries can fit in results buffer");
          break;
        }

#if MAX_NEIGHBOURS
        // add next neighbour to results
        auto neighbour = sorted_neighbours[index + offset];
        uint32_t heard_seconds_ago = getRTCClock()->getCurrentTime() - neighbour->heard_timestamp;
        memcpy(&results_buffer[results_offset], neighbour->id.pub_key, pubkey_prefix_length); results_offset += pubkey_prefix_length;
        memcpy(&results_buffer[results_offset], &heard_seconds_ago, 4); results_offset += 4;
        memcpy(&results_buffer[results_offset], &neighbour->snr, 1); results_offset += 1;
        results_count++;
#endif

      }

      // build reply
      MESH_DEBUG_PRINTLN("REQ_TYPE_GET_NEIGHBOURS neighbours_count=%d results_count=%d", neighbours_count, results_count);
      memcpy(&reply_data[reply_offset], &neighbours_count, 2); reply_offset += 2;
      memcpy(&reply_data[reply_offset], &results_count, 2); reply_offset += 2;
      memcpy(&reply_data[reply_offset], &results_buffer, results_offset); reply_offset += results_offset;

      return reply_offset;
    }
  } else if (payload[0] == REQ_TYPE_GET_OWNER_INFO) {
    sprintf((char *) &reply_data[4], "%s\n%s\n%s", FIRMWARE_VERSION, _prefs.node_name, _prefs.owner_info);
    return 4 + strlen((char *) &reply_data[4]);
  }

  return payload_len > 0 ? handleRequest(sender, sender_timestamp, payload[0], &payload[1], payload_len - 1) : 0;
}

int MyMesh::handleRequest(ClientInfo *from, uint32_t sender_timestamp, uint8_t req_type, uint8_t *payload, size_t payload_len) {
  uint8_t perms = from->isAdmin() ? 0xFF : from->permissions;

  if (req_type == REQ_TYPE_SUBSCRIBE && payload_len >= 8 && (perms & PERM_ACL_ROLE_MASK) >= PERM_ACL_READ_ONLY) {
    memcpy(&from->extra.sensor.push_tag, &payload[0], 4);
    uint16_t timeout_secs;
    memcpy(&timeout_secs, &payload[4], 2);
    uint8_t  reserved = payload[6];
    uint8_t  min_deltas_len = payload[7];
    RegionEntry* r;
    if (recv_pkt_region && !recv_pkt_region->isWildcard()) {   // use request scope
      r = recv_pkt_region;
    } else {   // use default scope
      r = region_map.getDefaultRegion();
    }
    uint8_t reply_len;
    if (r && min_deltas_len >= 3 && min_deltas_len <= sizeof(from->extra.sensor.min_deltas)) {
      if (timeout_secs > TELEM_SUBSCRIBE_MAX_SECS) timeout_secs = TELEM_SUBSCRIBE_MAX_SECS;  // impose max
      from->extra.sensor.scope_region_id = r->id;
      from->extra.sensor.expiry_timestamp = getRTCClock()->getCurrentTime() + timeout_secs;
      from->extra.sensor.min_deltas_len = min_deltas_len;
      memcpy(from->extra.sensor.min_deltas, &payload[8], min_deltas_len);
      // reply with actual expiry seconds (we could modify/impose restriction)
      memcpy(&reply_data[4], &timeout_secs, 2);
      memset(&reply_data[6], 0, 2);  // reserved
      strcpy((char *)&reply_data[8], r ? r->name : "");  // reply with name of scope that will be used
      reply_len = 8 + strlen((char *)&reply_data[8]);
    } else {
      memset(&reply_data[4], 0, 4);  // expiry secs (0 for error)
      reply_len = 8;
    }
    return reply_len;
  }
  if (req_type == REQ_TYPE_UNSUBSCRIBE && (perms & PERM_ACL_ROLE_MASK) >= PERM_ACL_READ_ONLY) {
    from->extra.sensor.scope_region_id = 0;
    from->extra.sensor.push_tag = 0;
    from->extra.sensor.expiry_timestamp = 0;
    from->extra.sensor.min_deltas_len = 0;
    // REVISIT: maybe return some stats, eg total number of telemetry pushes since SUBSCRIBE?
    memset(&reply_data[4], 0, 8);  // success
    getRNG()->random(&reply_data[12], 2);   // just some entropy for better packet-hash uniqueness
    return 12 + 2;
  }
  return 0; // unknown command
}

mesh::Packet *MyMesh::createSelfAdvert() {
  uint8_t app_data[MAX_ADVERT_DATA_SIZE];
  uint8_t app_data_len = _cli.buildAdvertData(ADV_TYPE_REPEATER, app_data);

  return createAdvert(self_id, app_data, app_data_len);
}

#if defined(ROOM_EXTRA_FS)
mesh::Packet *MyMesh::createRoomAdvert() {
  uint8_t app_data[MAX_ADVERT_DATA_SIZE];
  char saved_name[sizeof(_prefs.node_name)];
  memcpy(saved_name, _prefs.node_name, sizeof(saved_name));
  if (room_prefs.room_name[0] != '\0') {
    StrHelper::strncpy(_prefs.node_name, room_prefs.room_name, sizeof(_prefs.node_name));
  } else {
    snprintf(_prefs.node_name, sizeof(_prefs.node_name), "%s Room", saved_name);
  }
  uint8_t app_data_len = _cli.buildAdvertData(ADV_TYPE_ROOM, app_data);
  memcpy(_prefs.node_name, saved_name, sizeof(saved_name));
  return createAdvert(room_id, app_data, app_data_len);
}

void MyMesh::sendRoomSelfAdvertisement(int delay_millis, bool flood) {
  if (!room_service_enabled) return;
  mesh::Packet* pkt = createRoomAdvert();
  if (!pkt) return;
  if (flood) sendRoomFloodScoped(default_scope, pkt, delay_millis, _prefs.path_hash_mode + 1);
  else sendRoomZeroHopPriority(pkt, delay_millis, ROOM_TX_PRIORITY);
}
#endif


File MyMesh::openAppend(const char *fname) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return _fs->open(fname, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  return _fs->open(fname, "a");
#else
  return _fs->open(fname, "a", true);
#endif
}

static uint8_t max_loop_minimal[] =  { 0, /* 1-byte */  4, /* 2-byte */  2, /* 3-byte */  1 };
static uint8_t max_loop_moderate[] = { 0, /* 1-byte */  2, /* 2-byte */  1, /* 3-byte */  1 };
static uint8_t max_loop_strict[] =   { 0, /* 1-byte */  1, /* 2-byte */  1, /* 3-byte */  1 };

bool MyMesh::isLooped(const mesh::Packet* packet, const uint8_t max_counters[]) {
  uint8_t hash_size = packet->getPathHashSize();
  uint8_t hash_count = packet->getPathHashCount();
  uint8_t n = 0;
  const uint8_t* path = packet->path;
  while (hash_count > 0) {      // count how many times this node is already in the path
    if (self_id.isHashMatch(path, hash_size)) n++;
    hash_count--;
    path += hash_size;
  }
  return n >= max_counters[hash_size];
}

void MyMesh::sendFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size) {
  TransportKey req_scope;
  bool is_wildcard = recv_pkt_region != NULL && recv_pkt_region->isWildcard();
  bool req_scope_known = recv_pkt_region != NULL && !is_wildcard
                      && region_map.getTransportKeysFor(*recv_pkt_region, &req_scope, 1) > 0;

  switch (mesh::chooseReplyScope(req_scope_known, is_wildcard, !default_scope.isNull())) {
    case mesh::REPLY_SCOPE_REQUEST:
      sendFloodScoped(req_scope, packet, delay_millis, path_hash_size);   // reply with same scope as request
      break;
    case mesh::REPLY_SCOPE_DEFAULT:
      // requester's scope is unknown: DIRECT request (no transport codes), or code matched no Region.
      // un-scoped would be dropped at hop 0 by repeaters running flood.max.unscoped=0
      sendFloodScoped(default_scope, packet, delay_millis, path_hash_size);
      break;
    case mesh::REPLY_SCOPE_NONE:
      sendFlood(packet, delay_millis, path_hash_size);  // send un-scoped
      break;
  }
}

#if defined(ROOM_EXTRA_FS)
bool MyMesh::sendRoomFloodReply(mesh::Packet* packet, unsigned long delay_millis, uint8_t path_hash_size, uint8_t priority) {
  TransportKey req_scope;
  bool is_wildcard = recv_pkt_region != NULL && recv_pkt_region->isWildcard();
  bool req_scope_known = recv_pkt_region != NULL && !is_wildcard
                      && region_map.getTransportKeysFor(*recv_pkt_region, &req_scope, 1) > 0;
  switch (mesh::chooseReplyScope(req_scope_known, is_wildcard, !default_scope.isNull())) {
    case mesh::REPLY_SCOPE_REQUEST:
      return sendRoomFloodScoped(req_scope, packet, delay_millis, path_hash_size, priority);
    case mesh::REPLY_SCOPE_DEFAULT:
      return sendRoomFloodScoped(default_scope, packet, delay_millis, path_hash_size, priority);
    case mesh::REPLY_SCOPE_NONE: {
      TransportKey no_scope;
      return sendRoomFloodScoped(no_scope, packet, delay_millis, path_hash_size, priority);
    }
  }
  return false;
}
#endif

bool MyMesh::allowPacketForward(const mesh::Packet *packet) {
  if (_prefs.disable_fwd) return false;
  if (packet->isRouteFlood()
      && mesh::isFloodHopLimitExceeded(packet, _prefs.flood_max, _prefs.flood_max_unscoped, _prefs.flood_max_advert)) {
    return false;
  }
  if (packet->isRouteFlood() && recv_pkt_region == NULL) {
    MESH_DEBUG_PRINTLN("allowPacketForward: unknown transport code, or wildcard not allowed for FLOOD packet");
    return false;
  }
  if (packet->isRouteFlood() && _prefs.loop_detect != LOOP_DETECT_OFF) {
    const uint8_t* maximums;
    if (_prefs.loop_detect == LOOP_DETECT_MINIMAL) {
      maximums = max_loop_minimal;
    } else if (_prefs.loop_detect == LOOP_DETECT_MODERATE) {
      maximums = max_loop_moderate;
    } else {
      maximums = max_loop_strict;
    }
    if (isLooped(packet, maximums)) {
      MESH_DEBUG_PRINTLN("allowPacketForward: FLOOD packet loop detected!");
      return false;
    }
  }
  return true;
}

const char *MyMesh::getLogDateTime() {
  static char tmp[32];
  uint32_t now = getRTCClock()->getCurrentTime();
  DateTime dt = DateTime(now);
  sprintf(tmp, "%02d:%02d:%02d - %d/%d/%d U", dt.hour(), dt.minute(), dt.second(), dt.day(), dt.month(),
          dt.year());
  return tmp;
}

void MyMesh::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
#if MESH_PACKET_LOGGING
  Serial.print(getLogDateTime());
  Serial.print(" RAW: ");
  mesh::Utils::printHex(Serial, raw, len);
  Serial.println();
#endif
}

void MyMesh::recordDiagnostic(uint8_t level, uint8_t subsystem, uint16_t code,
                               uint32_t arg0, uint32_t arg1) {
  if (!diagnostic_filter.allows(level, subsystem)) return;
  DiagnosticEvent event = {};
  event.timestamp_ms = millis();
  event.level = level;
  event.subsystem = subsystem;
  event.code = code;
  event.arg0 = arg0;
  event.arg1 = arg1;
  diagnostic_history.push(event);
  if (diagnostic_live && !diagnostic_events.push(event)) {
    DiagnosticCounters::increment(diagnostic_counters.queue_drops);
  }
}

bool MyMesh::setDiagnosticSubsystem(const char* name) {
  if (!name || strcmp(name, "all") == 0) {
    diagnostic_filter.enableAll();
    return true;
  }
  static const char* names[DIAG_SUBSYSTEM_COUNT] = {
    "system", "radio", "repeater", "room", "storage", "access", "queue", "power"
  };
  for (uint8_t i = 0; i < DIAG_SUBSYSTEM_COUNT; ++i) {
    if (strcmp(name, names[i]) == 0) {
      diagnostic_filter.enableOnly(i);
      return true;
    }
  }
  return false;
}

void MyMesh::logRx(mesh::Packet *pkt, int len, float score) {
  DiagnosticCounters::increment(diagnostic_counters.rx_packets);
  recordDiagnostic(DIAG_LEVEL_DEBUG, DIAG_SUBSYSTEM_RADIO, 1, pkt->getPayloadType(), (uint32_t)len);
#ifdef WITH_BRIDGE
  if (_prefs.bridge_pkt_src == 1) {
    bridge.sendPacket(pkt);
  }
#endif

  if (_logging) {
    File f = openAppend(PACKET_LOG_FILE);
    if (f) {
      f.print(getLogDateTime());
      f.printf(": RX, len=%d (type=%d, route=%s, payload_len=%d) SNR=%d RSSI=%d score=%d", len,
               pkt->getPayloadType(), pkt->isRouteDirect() ? "D" : "F", pkt->payload_len,
               (int)_radio->getLastSNR(), (int)_radio->getLastRSSI(), (int)(score * 1000));

      if (pkt->getPayloadType() == PAYLOAD_TYPE_PATH || pkt->getPayloadType() == PAYLOAD_TYPE_REQ ||
          pkt->getPayloadType() == PAYLOAD_TYPE_RESPONSE || pkt->getPayloadType() == PAYLOAD_TYPE_TXT_MSG) {
        f.printf(" [%02X -> %02X]\n", (uint32_t)pkt->payload[1], (uint32_t)pkt->payload[0]);
      } else {
        f.printf("\n");
      }
      f.close();
    }
  }
}

void MyMesh::logTx(mesh::Packet *pkt, int len) {
  DiagnosticCounters::increment(diagnostic_counters.tx_packets);
  recordDiagnostic(DIAG_LEVEL_DEBUG, DIAG_SUBSYSTEM_RADIO, 2, pkt->getPayloadType(), (uint32_t)len);
#ifdef WITH_BRIDGE
  if (_prefs.bridge_pkt_src == 0) {
    bridge.sendPacket(pkt);
  }
#endif

  if (_logging) {
    File f = openAppend(PACKET_LOG_FILE);
    if (f) {
      f.print(getLogDateTime());
      f.printf(": TX, len=%d (type=%d, route=%s, payload_len=%d)", len, pkt->getPayloadType(),
               pkt->isRouteDirect() ? "D" : "F", pkt->payload_len);

      if (pkt->getPayloadType() == PAYLOAD_TYPE_PATH || pkt->getPayloadType() == PAYLOAD_TYPE_REQ ||
          pkt->getPayloadType() == PAYLOAD_TYPE_RESPONSE || pkt->getPayloadType() == PAYLOAD_TYPE_TXT_MSG) {
        f.printf(" [%02X -> %02X]\n", (uint32_t)pkt->payload[1], (uint32_t)pkt->payload[0]);
      } else {
        f.printf("\n");
      }
      f.close();
    }
  }
}

void MyMesh::logTxFail(mesh::Packet *pkt, int len) {
  DiagnosticCounters::increment(diagnostic_counters.rejected_packets);
  recordDiagnostic(DIAG_LEVEL_ERROR, DIAG_SUBSYSTEM_RADIO, 3, pkt->getPayloadType(), (uint32_t)len);
  if (_logging) {
    File f = openAppend(PACKET_LOG_FILE);
    if (f) {
      f.print(getLogDateTime());
      f.printf(": TX FAIL!, len=%d (type=%d, route=%s, payload_len=%d)\n", len, pkt->getPayloadType(),
               pkt->isRouteDirect() ? "D" : "F", pkt->payload_len);
      f.close();
    }
  }
}

int MyMesh::calcRxDelay(float score, uint32_t air_time) const {
  if (_prefs.rx_delay_base <= 0.0f) return 0;
  return (int)((pow(_prefs.rx_delay_base, 0.85f - score) - 1.0) * air_time);
}

uint32_t MyMesh::getRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}
uint32_t MyMesh::getDirectRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.direct_tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}

mesh::DispatcherAction MyMesh::onRecvPacket(mesh::Packet* pkt) {
  recordDiagnostic(DIAG_LEVEL_TRACE, DIAG_SUBSYSTEM_REPEATER, 1, pkt->getPayloadType(), pkt->payload_len);
  if (pkt->getRouteType() == ROUTE_TYPE_TRANSPORT_FLOOD) {
    recv_pkt_region = region_map.findMatch(pkt, REGION_DENY_FLOOD);
  } else if (pkt->getRouteType() == ROUTE_TYPE_FLOOD) {
    if (region_map.getWildcard().flags & REGION_DENY_FLOOD) {
      recv_pkt_region = NULL;
    } else {
      recv_pkt_region =  &region_map.getWildcard();
    }
  } else {
    recv_pkt_region = NULL;
  }
  return Mesh::onRecvPacket(pkt);
}

void MyMesh::onAnonDataRecv(mesh::Packet *packet, const uint8_t *secret, const mesh::Identity &sender,
                            uint8_t *data, size_t len) {
  if (packet->getPayloadType() == PAYLOAD_TYPE_ANON_REQ) { // received an initial request by a possible admin
                                                           // client (unknown at this stage)
    uint32_t timestamp;
    memcpy(&timestamp, data, 4);

    data[len] = 0;  // ensure null terminator
    uint8_t reply_len;

    reply_path_len = 0xFF;
    if (data[4] == 0 || data[4] >= ' ') {   // is password, ie. a login request
      reply_len = handleLoginReq(sender, secret, timestamp, &data[4], packet->isRouteFlood());
    } else if (data[4] == ANON_REQ_TYPE_REGIONS && packet->isRouteDirect()) {
      reply_len = handleAnonRegionsReq(sender, timestamp, &data[5]);
    } else if (data[4] == ANON_REQ_TYPE_OWNER && packet->isRouteDirect()) {
      reply_len = handleAnonOwnerReq(sender, timestamp, &data[5]);
    } else if (data[4] == ANON_REQ_TYPE_BASIC && packet->isRouteDirect()) {
      reply_len = handleAnonClockReq(sender, timestamp, &data[5]);
    } else {
      reply_len = 0;  // unknown/invalid request type
    }

    if (reply_len == 0) return;   // invalid request

    // a DIRECT login can reply via the stored out_path, as onPeerDataRecv() does for REQ
    ClientInfo* client = acl.getClient(sender.pub_key, PUB_KEY_SIZE);
    bool have_out_path = client != NULL && client->out_path_len != OUT_PATH_UNKNOWN;

    auto route = mesh::chooseReplyRoute(packet->isRouteFlood(), reply_path_len != 0xFF, have_out_path);

    if (route == mesh::REPLY_ROUTE_PATH_RETURN) {
      // let this sender know path TO here, so they can use sendDirect(), and ALSO encode the response
      mesh::Packet* path = createPathReturn(sender, secret, packet->path, packet->path_len,
                                            PAYLOAD_TYPE_RESPONSE, reply_data, reply_len);
      if (path) sendFloodReply(path, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
      return;
    }

    mesh::Packet* reply = createDatagram(PAYLOAD_TYPE_RESPONSE, sender, secret, reply_data, reply_len);
    if (reply == NULL) return;

    if (route == mesh::REPLY_ROUTE_DIRECT_SUPPLIED) {
      sendDirect(reply, reply_path, reply_path_len, SERVER_RESPONSE_DELAY);
    } else if (route == mesh::REPLY_ROUTE_DIRECT_OUT_PATH) {
      sendDirect(reply, client->out_path, client->out_path_len, SERVER_RESPONSE_DELAY);
    } else {
      sendFloodReply(reply, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
    }
  }
}

int MyMesh::searchPeersByHash(const uint8_t *hash) {
  int n = 0;
  for (int i = 0; i < acl.getNumClients(); i++) {
    if (acl.getClientByIdx(i)->id.isHashMatch(hash)) {
      matching_peer_indexes[n++] = i; // store the INDEXES of matching contacts (for subsequent 'peer' methods)
    }
  }
  return n;
}

void MyMesh::getPeerSharedSecret(uint8_t *dest_secret, int peer_idx) {
  int i = matching_peer_indexes[peer_idx];
  if (i >= 0 && i < acl.getNumClients()) {
    // lookup pre-calculated shared_secret
    memcpy(dest_secret, acl.getClientByIdx(i)->shared_secret, PUB_KEY_SIZE);
  } else {
    MESH_DEBUG_PRINTLN("getPeerSharedSecret: Invalid peer idx: %d", i);
  }
}

#if defined(ROOM_EXTRA_FS)
int MyMesh::searchPeersByHashForIdentity(const mesh::LocalIdentity& local_id, const uint8_t* hash) {
  if (&local_id != &room_id) return searchPeersByHash(hash);
  int n = 0;
  for (int i = 0; i < room_acl.getNumClients(); i++) {
    if (room_acl.getClientByIdx(i)->id.isHashMatch(hash)) {
      room_matching_peer_indexes[n++] = i;
    }
  }
  return n;
}

void MyMesh::getPeerSharedSecretForIdentity(const mesh::LocalIdentity& local_id, uint8_t* dest_secret, int peer_idx) {
  if (&local_id != &room_id) {
    getPeerSharedSecret(dest_secret, peer_idx);
    return;
  }
  int i = room_matching_peer_indexes[peer_idx];
  if (i >= 0 && i < room_acl.getNumClients()) {
    memcpy(dest_secret, room_acl.getClientByIdx(i)->shared_secret, PUB_KEY_SIZE);
  }
}

void MyMesh::onAnonDataRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id,
                                       const uint8_t* secret, const mesh::Identity& sender,
                                       uint8_t* data, size_t len) {
  if (&local_id == &room_id) {
    onRoomAnonDataRecv(packet, secret, sender, data, len);
    return;
  }
  onAnonDataRecv(packet, secret, sender, data, len);
}

void MyMesh::onPeerDataRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id,
                                       uint8_t type, int sender_idx, const uint8_t* secret,
                                       uint8_t* data, size_t len) {
  if (&local_id == &room_id) {
    onRoomPeerDataRecv(packet, type, sender_idx, secret, data, len);
    return;
  }
  onPeerDataRecv(packet, type, sender_idx, secret, data, len);
}

bool MyMesh::onPeerPathRecvForIdentity(mesh::Packet* packet, const mesh::LocalIdentity& local_id,
                                       int sender_idx, const uint8_t* secret, uint8_t* path,
                                       uint8_t path_len, uint8_t extra_type, uint8_t* extra,
                                       uint8_t extra_len) {
  if (&local_id == &room_id)
    return onRoomPeerPathRecv(packet, sender_idx, secret, path, path_len, extra_type, extra, extra_len);
  return onPeerPathRecv(packet, sender_idx, secret, path, path_len, extra_type, extra, extra_len);
}



#define ROOM_JOURNAL_MAX_BYTES 48000
#define ROOM_JOURNAL_MAGIC 0x31505352UL  // "RSP1"
#define ROOM_JOURNAL_VERSION 2
#define ROOM_JOURNAL_LEGACY_VERSION 1

using RoomJournalHeader = RoomJournalHeaderCore;
using RoomJournalRecord = RoomJournalRecordCore<PUB_KEY_SIZE, ROOM_MAX_POST_TEXT_LEN>;
using RoomJournalRecordV1 = RoomJournalRecordV1Core<PUB_KEY_SIZE, ROOM_MAX_POST_TEXT_LEN>;
static_assert(sizeof(RoomJournalRecordV1) == sizeof(RoomJournalRecord) - sizeof(uint32_t),
              "Legacy Room journal record layout changed");

static const char* roomJournalPath(uint8_t slot) {
  return slot == 0 ? "/room_posts.a" : "/room_posts.b";
}

static File openRoomJournalRead(FILESYSTEM* fs, const char* path) {
#if defined(RP2040_PLATFORM)
  return fs->open(path, "r");
#else
  return fs->open(path);
#endif
}

static File openRoomJournalAppend(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return fs->open(path, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  return fs->open(path, "a");
#else
  return fs->open(path, "a", true);
#endif
}

// Single-handle adapter for the shared production journal transactions.
class RoomJournalFileStorage {
  union FileHolder {
    File file;
    FileHolder() {}
    ~FileHolder() {}
  } _holder;
  FILESYSTEM* _fs;
  bool _opened;

  File* file() { return &_holder.file; }
public:
  explicit RoomJournalFileStorage(FILESYSTEM* fs) : _fs(fs), _opened(false) {}
  ~RoomJournalFileStorage() { close(); }
  bool openRead(const char* path) {
    close();
    new (&_holder.file) File(openRoomJournalRead(_fs, path));
    _opened = true;
    if (!*file()) { close(); return false; }
    return true;
  }
  bool openAppend(const char* path) {
    close();
    new (&_holder.file) File(openRoomJournalAppend(_fs, path));
    _opened = true;
    if (!*file()) { close(); return false; }
    return true;
  }
  size_t read(uint8_t* data, size_t len) { return file()->read(data, len); }
  size_t write(const uint8_t* data, size_t len) { return file()->write(data, len); }
  bool seek(uint32_t offset) { return file()->seek(offset); }
  uint32_t size() { return (uint32_t)file()->size(); }
  bool flush() { file()->flush(); return true; } // File API exposes no status.
  bool close() {
    if (!_opened) return true;
    file()->close();
    file()->~File();
    _opened = false;
    return true; // Verify writes by reopening; File API exposes no close status.
  }
  bool exists(const char* path) { return _fs->exists(path); }
  bool remove(const char* path) { return _fs->remove(path); }
};

static bool roomJournalRecordValid(const RoomJournalRecord& record) {
  return record.text_len <= ROOM_MAX_POST_TEXT_LEN && record.text_len > 0 &&
         record.checksum == roomJournalHash((const uint8_t*)&record, offsetof(RoomJournalRecord, checksum));
}

static void roomJournalMakeRecord(RoomJournalRecord& record, uint32_t sequence, uint32_t timestamp,
                                  uint32_t origin_timestamp, const mesh::Identity& author,
                                  const char* text, size_t text_len) {
  memset(&record, 0, sizeof(record));
  record.sequence = sequence;
  record.timestamp = timestamp;
  record.origin_timestamp = origin_timestamp;
  memcpy(record.author, author.pub_key, PUB_KEY_SIZE);
  if (text_len > ROOM_MAX_POST_TEXT_LEN) text_len = ROOM_MAX_POST_TEXT_LEN;
  record.text_len = (uint16_t)text_len;
  memcpy(record.text, text, text_len);
  record.checksum = roomJournalHash((const uint8_t*)&record, offsetof(RoomJournalRecord, checksum));
}

struct RoomServerStats {
  uint16_t batt_milli_volts;
  uint16_t curr_tx_queue_len;
  int16_t noise_floor;
  int16_t last_rssi;
  uint32_t n_packets_recv, n_packets_sent, total_air_time_secs, total_up_time_secs;
  uint32_t n_sent_flood, n_sent_direct, n_recv_flood, n_recv_direct;
  uint16_t err_events;
  int16_t last_snr;
  uint16_t n_direct_dups, n_flood_dups;
  uint16_t n_posted, n_post_push;
};

bool MyMesh::roomAddPost(ClientInfo* client, const char* text, uint32_t origin_timestamp) {
  return roomStorePost(client->id, text, origin_timestamp);
}

bool MyMesh::roomStorePost(const mesh::Identity& author, const char* text, uint32_t origin_timestamp) {
  if (!text || !text[0]) return false;
  if ((!room_journal_ready || room_journal_needs_compact ||
       room_journal_size + sizeof(RoomJournalRecord) > ROOM_JOURNAL_MAX_BYTES) &&
      !compactRoomPosts()) return false;

  const uint32_t post_timestamp = getRTCClock()->getCurrentTimeUnique();
  const uint32_t sequence = ++room_next_sequence;

  // Build and verify the on-disk record before touching the in-memory ring.
  // Avoid a second full RoomPostInfo stack copy on this frequently used path.
  RoomJournalRecord record;
  roomJournalMakeRecord(record, sequence, post_timestamp, origin_timestamp,
                        author, text, strlen(text));
  RoomJournalFileStorage storage(_room_fs);
  if (!roomJournalAppendVerified<RoomJournalFileStorage, RoomJournalRecord>(
        storage, roomJournalPath(room_journal_slot), record)) {
    room_next_sequence--;
    room_journal_needs_compact = true;
    return false;
  }

  RoomPostInfo& post = room_posts[room_next_post_idx];
  post.author = author;
  post.sequence = sequence;
  post.post_timestamp = post_timestamp;
  post.origin_timestamp = origin_timestamp;
  memset(post.text, 0, sizeof(post.text));
  StrHelper::strncpy(post.text, text, ROOM_MAX_POST_TEXT_LEN);
  room_next_post_idx = (room_next_post_idx + 1) % ROOM_MAX_UNSYNCED_POSTS;
  if (room_post_count < ROOM_MAX_UNSYNCED_POSTS) room_post_count++;
  room_journal_size += sizeof(RoomJournalRecord);
  room_next_push = futureMillis(2000);
  room_num_posted++;
  return true;
}
bool MyMesh::verifyRoomPostFile(uint8_t slot, uint32_t* generation, bool load_posts) {
  if (load_posts) {
    memset(room_posts, 0, sizeof(room_posts));
    room_next_post_idx = 0;
    room_post_count = 0;
    room_next_sequence = 0;
    room_num_posted = 0;
    room_journal_needs_compact = false;
  }

  RoomJournalFileStorage storage(_room_fs);
  if (!storage.openRead(roomJournalPath(slot))) return false;
  RoomJournalHeader detected = {};
  bool header_read = storage.read(reinterpret_cast<uint8_t*>(&detected), sizeof(detected)) == sizeof(detected);
  storage.close();
  if (!header_read) return false;

  RoomJournalHeader header = {};
  uint32_t file_size = 0;
  RoomJournalScanResult scan = {false, false, false, 0, 0};
  if (detected.version == ROOM_JOURNAL_LEGACY_VERSION) {
    scan = roomJournalVerifySlot<RoomJournalFileStorage, RoomJournalHeader, RoomJournalRecordV1>(
      storage, roomJournalPath(slot), ROOM_JOURNAL_MAGIC, ROOM_JOURNAL_LEGACY_VERSION, ROOM_MAX_UNSYNCED_POSTS,
      [this, load_posts](const RoomJournalRecordV1& record) {
        if (!load_posts) return;
        RoomPostInfo& post = room_posts[room_next_post_idx];
        post.author = mesh::Identity(record.author);
        post.sequence = record.sequence;
        post.post_timestamp = record.timestamp;
        post.origin_timestamp = 0;
        memcpy(post.text, record.text, record.text_len);
        post.text[record.text_len] = 0;
        room_next_post_idx = (room_next_post_idx + 1) % ROOM_MAX_UNSYNCED_POSTS;
        if (room_post_count < ROOM_MAX_UNSYNCED_POSTS) room_post_count++;
      }, &header, &file_size);
    if (scan.valid && load_posts) room_journal_needs_compact = true;
  } else {
    scan = roomJournalVerifySlot<RoomJournalFileStorage, RoomJournalHeader, RoomJournalRecord>(
      storage, roomJournalPath(slot), ROOM_JOURNAL_MAGIC, ROOM_JOURNAL_VERSION, ROOM_MAX_UNSYNCED_POSTS,
      [this, load_posts](const RoomJournalRecord& record) {
        if (!load_posts) return;
        RoomPostInfo& post = room_posts[room_next_post_idx];
        post.author = mesh::Identity(record.author);
        post.sequence = record.sequence;
        post.post_timestamp = record.timestamp;
        post.origin_timestamp = record.origin_timestamp;
        memcpy(post.text, record.text, record.text_len);
        post.text[record.text_len] = 0;
        room_next_post_idx = (room_next_post_idx + 1) % ROOM_MAX_UNSYNCED_POSTS;
        if (room_post_count < ROOM_MAX_UNSYNCED_POSTS) room_post_count++;
      }, &header, &file_size);
  }

  if (!scan.valid) return false;
  if (load_posts) {
    room_journal_needs_compact = room_journal_needs_compact || scan.needs_compact;
    if (scan.has_sequence) room_next_sequence = scan.last_sequence;
    room_num_posted = (uint16_t)room_next_sequence;
    room_journal_size = file_size;
  }
  if (generation) *generation = header.generation;
  return true;
}

bool MyMesh::compactRoomPosts() {
  uint8_t target = room_journal_ready ? (uint8_t)(1 - room_journal_slot) : 0;
  const char* path = roomJournalPath(target);
  uint8_t old_slot = room_journal_slot;
  bool had_old = room_journal_ready;
  int oldest = room_post_count == ROOM_MAX_UNSYNCED_POSTS ? room_next_post_idx : 0;
  uint32_t verified_size = 0;
  RoomJournalFileStorage storage(_room_fs);
  bool success = roomJournalCompactVerified<RoomJournalFileStorage, RoomJournalHeader, RoomJournalRecord>(
    storage, path, ROOM_JOURNAL_MAGIC, ROOM_JOURNAL_VERSION, room_journal_generation + 1,
    room_post_count, ROOM_MAX_UNSYNCED_POSTS,
    [this, oldest](uint16_t index, RoomJournalRecord& record) {
      const RoomPostInfo& post = room_posts[(oldest + index) % ROOM_MAX_UNSYNCED_POSTS];
      roomJournalMakeRecord(record, post.sequence, post.post_timestamp, post.origin_timestamp, post.author,
                            post.text, strlen(post.text));
      return true;
    }, &verified_size);
  if (!success) return false;

  uint32_t verified_generation = room_journal_generation + 1;
  room_journal_slot = target;
  room_journal_generation = verified_generation;
  room_journal_ready = true;
  room_journal_needs_compact = false;
  room_journal_size = verified_size;
  if (had_old && old_slot != target) {
    const char* old_path = roomJournalPath(old_slot);
    if (_room_fs->exists(old_path)) _room_fs->remove(old_path);
  }
  return true;
}

bool MyMesh::loadRoomSettings() {
  if (!_room_fs) return false;
  const char* path = "/room_prefs.json";
  const char* backup_path = "/room_prefs.bak";
  const char* temp_path = "/room_prefs.tmp";
  if (_room_fs->exists(temp_path)) _room_fs->remove(temp_path);

  auto readSettings = [this](const char* source, RoomServerPrefs& loaded) {
    if (!_room_fs->exists(source)) return false;
#if defined(RP2040_PLATFORM)
    File file = _room_fs->open(source, "r");
#else
    File file = _room_fs->open(source);
#endif
    if (!file) return false;
    bool ok = loaded.loadSerial(file);
    file.close();
    return ok && loaded.valid();
  };

  RoomServerPrefs loaded;
  if (readSettings(path, loaded)) {
    room_prefs.copyValuesFrom(loaded);
    return true;
  }

  // Recover the last verified settings if power was lost during replacement.
  if (readSettings(backup_path, loaded)) {
    room_prefs.copyValuesFrom(loaded);
    if (_room_fs->exists(path)) _room_fs->remove(path);
    _room_fs->rename(backup_path, path);
    return true;
  }

  // Never silently replace an existing but corrupt settings file with defaults.
  if (_room_fs->exists(path) || _room_fs->exists(backup_path)) return false;

  // One-time migration: preserve the existing Room access values, then
  // persist them independently before allowing Room traffic.
  StrHelper::strncpy(room_prefs.admin_password, _prefs.password, sizeof(room_prefs.admin_password));
  StrHelper::strncpy(room_prefs.guest_password, _prefs.guest_password, sizeof(room_prefs.guest_password));
  room_prefs.allow_read_only = _prefs.allow_read_only ? 1 : 0;
  room_prefs.advert_interval = _prefs.advert_interval;
  room_prefs.flood_advert_interval = _prefs.flood_advert_interval;
  return saveRoomSettings();
}

bool MyMesh::saveRoomSettings() {
  if (!_room_fs || !room_prefs.valid()) return false;
  const char* path = "/room_prefs.json";
  const char* temp_path = "/room_prefs.tmp";
  const char* backup_path = "/room_prefs.bak";
  if (_room_fs->exists(temp_path)) _room_fs->remove(temp_path);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  File file = _room_fs->open(temp_path, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  File file = _room_fs->open(temp_path, "w");
#else
  File file = _room_fs->open(temp_path, "w", true);
#endif
  if (!file) return false;
  bool written = room_prefs.saveSerial(file);
  file.flush();
  file.close();
  if (!written) {
    _room_fs->remove(temp_path);
    return false;
  }

  // Verify the temporary file before replacing the last known-good settings.
#if defined(RP2040_PLATFORM)
  File verify_file = _room_fs->open(temp_path, "r");
#else
  File verify_file = _room_fs->open(temp_path);
#endif
  if (!verify_file) {
    _room_fs->remove(temp_path);
    return false;
  }
  RoomServerPrefs verified;
  bool read_ok = verified.loadSerial(verify_file);
  verify_file.close();
  if (!read_ok || !verified.valid() ||
      memcmp(verified.room_name, room_prefs.room_name, sizeof(room_prefs.room_name)) != 0 ||
      memcmp(verified.admin_password, room_prefs.admin_password, sizeof(room_prefs.admin_password)) != 0 ||
      memcmp(verified.guest_password, room_prefs.guest_password, sizeof(room_prefs.guest_password)) != 0 ||
      verified.allow_read_only != room_prefs.allow_read_only ||
      verified.advert_interval != room_prefs.advert_interval ||
      verified.flood_advert_interval != room_prefs.flood_advert_interval) {
    _room_fs->remove(temp_path);
    return false;
  }

  if (_room_fs->exists(backup_path)) _room_fs->remove(backup_path);
  bool had_previous = _room_fs->exists(path);
  if (had_previous && !_room_fs->rename(path, backup_path)) {
    _room_fs->remove(temp_path);
    return false;
  }
  if (!_room_fs->rename(temp_path, path)) {
    if (had_previous) _room_fs->rename(backup_path, path);
    _room_fs->remove(temp_path);
    return false;
  }

#if defined(RP2040_PLATFORM)
  File final_file = _room_fs->open(path, "r");
#else
  File final_file = _room_fs->open(path);
#endif
  if (!final_file) {
    _room_fs->remove(path);
    if (had_previous) _room_fs->rename(backup_path, path);
    return false;
  }
  RoomServerPrefs final_check;
  bool final_ok = final_check.loadSerial(final_file);
  final_file.close();
  final_ok = final_ok && final_check.valid() &&
      memcmp(final_check.room_name, room_prefs.room_name, sizeof(room_prefs.room_name)) == 0 &&
      memcmp(final_check.admin_password, room_prefs.admin_password, sizeof(room_prefs.admin_password)) == 0 &&
      memcmp(final_check.guest_password, room_prefs.guest_password, sizeof(room_prefs.guest_password)) == 0 &&
      final_check.allow_read_only == room_prefs.allow_read_only &&
      final_check.advert_interval == room_prefs.advert_interval &&
      final_check.flood_advert_interval == room_prefs.flood_advert_interval;
  if (!final_ok) {
    _room_fs->remove(path);
    if (had_previous) _room_fs->rename(backup_path, path);
    return false;
  }
  if (had_previous) _room_fs->remove(backup_path);
  room_prefs.clearDirty();
  return true;
}

void MyMesh::loadRoomPosts() {
  room_journal_ready = false;
  room_journal_needs_compact = false;
  room_journal_generation = 0;
  room_journal_size = 0;
  room_next_sequence = 0;
  room_post_count = 0;
  room_next_post_idx = 0;
  uint32_t gen_a = 0, gen_b = 0;
  bool valid_a = verifyRoomPostFile(0, &gen_a, false);
  bool valid_b = verifyRoomPostFile(1, &gen_b, false);
  uint8_t loaded_slot = roomJournalLoadWithFallback(valid_a, gen_a, valid_b, gen_b,
    [this, &gen_a, &gen_b](uint8_t slot) {
      return verifyRoomPostFile(slot, slot == 0 ? &gen_a : &gen_b, true);
    });
  if (loaded_slot != 0xFF) {
    room_journal_slot = loaded_slot;
    room_journal_generation = loaded_slot == 0 ? gen_a : gen_b;
    room_journal_ready = true;
    return;
  }

  // Do not treat an existing but unreadable/corrupt journal as a blank install.
  // Preserve both files and fail closed; only a genuinely empty first-use store
  // may be initialized automatically.
  room_journal_ready = false;
  room_post_count = 0;
  room_next_post_idx = 0;
  room_next_sequence = 0;
  memset(room_posts, 0, sizeof(room_posts));
  bool exists_a = _room_fs->exists(roomJournalPath(0));
  bool exists_b = _room_fs->exists(roomJournalPath(1));
  if (!roomJournalCanInitializeEmpty(exists_a, exists_b)) {
    room_service_enabled = false;
    Serial.println("WARNING: Room journal unreadable; preserving files and disabling Room service");
    return;
  }
  if (!compactRoomPosts()) {
    room_service_enabled = false;
    Serial.println("WARNING: Room journal initialization failed; disabling Room service");
  }
}



bool MyMesh::roomPushPost(ClientInfo* client, RoomPostInfo& post) {
  int len = 0;
  memcpy(&reply_data[len], &post.post_timestamp, 4); len += 4;
  uint8_t attempt;
  getRNG()->random(&attempt, 1);
  reply_data[len++] = (TXT_TYPE_SIGNED_PLAIN << 2) | (attempt & 3);
  memcpy(&reply_data[len], post.author.pub_key, 4); len += 4;
  int text_len = strlen(post.text);
  memcpy(&reply_data[len], post.text, text_len); len += text_len;
  mesh::Utils::sha256((uint8_t *)&client->extra.room.pending_ack, 4, reply_data, len,
                      client->id.pub_key, PUB_KEY_SIZE);
  client->extra.room.push_post_timestamp = post.post_timestamp;
  auto reply = createDatagram(room_id, PAYLOAD_TYPE_TXT_MSG, client->id,
                              client->shared_secret, reply_data, len);
  if (!reply) {
    client->extra.room.pending_ack = 0;
    return false;
  }
  bool queued;
  if (client->out_path_len == OUT_PATH_UNKNOWN) {
    queued = sendRoomFloodScoped(default_scope, reply, 0, _prefs.path_hash_mode + 1);
    if (queued) client->extra.room.ack_timeout = futureMillis(12000);
  } else {
    queued = sendRoomDirectPriority(reply, client->out_path, client->out_path_len, 0, ROOM_TX_PRIORITY);
    if (queued) {
      uint8_t count = client->out_path_len & 63;
      client->extra.room.ack_timeout = futureMillis(4000 + 2000 * (count + 1));
    }
  }
  if (!queued) {
    client->extra.room.pending_ack = 0;
    return false;
  }
  room_num_post_pushes++;
  return true;
}

uint8_t MyMesh::roomGetUnsyncedCount(ClientInfo* client) {
  uint8_t count = 0;
  for (int i = 0; i < ROOM_MAX_UNSYNCED_POSTS; i++) {
    if (room_posts[i].post_timestamp > client->extra.room.sync_since &&
        !room_posts[i].author.matches(client->id)) count++;
  }
  return count;
}

bool MyMesh::processRoomAck(const uint8_t* data) {
  for (int i = 0; i < room_acl.getNumClients(); i++) {
    ClientInfo* client = room_acl.getClientByIdx(i);
    if (client->extra.room.pending_ack &&
        memcmp(data, &client->extra.room.pending_ack, 4) == 0) {
      client->extra.room.pending_ack = 0;
      client->extra.room.push_failures = 0;
      client->extra.room.sync_since = client->extra.room.push_post_timestamp;
      room_dirty_contacts_expiry = futureMillis(5000);
      room_next_push = futureMillis(100);
      return true;
    }
  }
  return false;
}

void MyMesh::onRoomAnonDataRecv(mesh::Packet* packet, const uint8_t* secret,
                                const mesh::Identity& sender, uint8_t* data, size_t len) {
  if (packet->getPayloadType() != PAYLOAD_TYPE_ANON_REQ || len < 9) return;
  uint32_t timestamp, sync_since;
  memcpy(&timestamp, data, 4);
  memcpy(&sync_since, data + 4, 4);
  data[len] = 0;

  ClientInfo* client = NULL;
  if (data[8] == 0) client = room_acl.getClient(sender.pub_key, PUB_KEY_SIZE);
  if (client == NULL) {
    uint8_t perm;
    if (roomPasswordMatches(room_prefs.admin_password, (char *)&data[8])) perm = PERM_ACL_ADMIN;
    else if (roomPasswordMatches(room_prefs.guest_password, (char *)&data[8])) perm = PERM_ACL_READ_WRITE;
    else if (room_prefs.allow_read_only) perm = PERM_ACL_GUEST;
    else return;

    bool is_guest = (perm == PERM_ACL_GUEST);
    client = room_acl.putClient(sender, 0, is_guest);
    if (!client || timestamp <= client->last_timestamp) return;
    client->last_timestamp = timestamp;
    client->extra.room.sync_since = sync_since;
    client->extra.room.pending_ack = 0;
    client->extra.room.push_failures = 0;
    if (!is_guest || client->permissions == 0 || client->shared_login) {
      client->permissions = (client->permissions & ~0x03) | perm;
      client->shared_login = is_guest;
    }
    memcpy(client->shared_secret, secret, PUB_KEY_SIZE);
    if (!is_guest) room_dirty_contacts_expiry = futureMillis(100);
  }
  client->last_activity = getRTCClock()->getCurrentTime();
  if (packet->isRouteFlood() && client->out_path_len != OUT_PATH_UNKNOWN) {
    client->out_path_len = OUT_PATH_UNKNOWN;
    if (!client->shared_login) room_dirty_contacts_expiry = futureMillis(5000);
  }

  uint32_t now = getRTCClock()->getCurrentTimeUnique();
  memcpy(reply_data, &now, 4);
  reply_data[4] = 0;
  reply_data[5] = 0;
  reply_data[6] = (client->isAdmin() ? 1 : (client->permissions == 0 ? 2 : 0));
  reply_data[7] = client->permissions;
  getRNG()->random(&reply_data[8], 4);
  reply_data[12] = 1;
  room_next_push = futureMillis(2000);

  if (packet->isRouteFlood()) {
    mesh::Packet* path = createPathReturn(room_id, sender, client->shared_secret,
        packet->path, packet->path_len, PAYLOAD_TYPE_RESPONSE, reply_data, 13);
    if (path) sendRoomFloodReply(path, ROOM_SERVER_RESPONSE_DELAY, packet->getPathHashSize());
  } else {
    mesh::Packet* reply = createDatagram(room_id, PAYLOAD_TYPE_RESPONSE, sender,
        client->shared_secret, reply_data, 13);
    if (reply) {
      if (client->out_path_len != OUT_PATH_UNKNOWN)
        sendRoomDirectPriority(reply, client->out_path, client->out_path_len, ROOM_SERVER_RESPONSE_DELAY, ROOM_TX_PRIORITY);
      else sendRoomFloodReply(reply, ROOM_SERVER_RESPONSE_DELAY, packet->getPathHashSize());
    }
  }
}

int MyMesh::handleRoomRequest(ClientInfo* sender, uint32_t timestamp,
                              uint8_t* payload, size_t payload_len) {
  memcpy(reply_data, &timestamp, 4);
  if (payload_len < 1) return 0;
  if (payload[0] == 0x01) {
    RoomServerStats stats = {};
    stats.batt_milli_volts = board.getBattMilliVolts();
    stats.curr_tx_queue_len = _mgr->getOutboundTotal();
    stats.noise_floor = (int16_t)_radio->getNoiseFloor();
    stats.last_rssi = (int16_t)radio_driver.getLastRSSI();
    stats.n_packets_recv = radio_driver.getPacketsRecv();
    stats.n_packets_sent = radio_driver.getPacketsSent();
    stats.total_air_time_secs = getTotalAirTime() / 1000;
    stats.total_up_time_secs = uptime_millis / 1000;
    stats.n_sent_flood = getNumSentFlood(); stats.n_sent_direct = getNumSentDirect();
    stats.n_recv_flood = getNumRecvFlood(); stats.n_recv_direct = getNumRecvDirect();
    stats.err_events = _err_flags;
    stats.last_snr = (int16_t)(radio_driver.getLastSNR() * 4);
    stats.n_direct_dups = ((SimpleMeshTables*)getTables())->getNumDirectDups();
    stats.n_flood_dups = ((SimpleMeshTables*)getTables())->getNumFloodDups();
    stats.n_posted = room_num_posted; stats.n_post_push = room_num_post_pushes;
    memcpy(&reply_data[4], &stats, sizeof(stats));
    return 4 + sizeof(stats);
  }
  if (payload[0] == 0x03) {
    uint8_t mask = payload_len > 1 ? (uint8_t)~payload[1] : 0xFF;
    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
    if ((sender->permissions & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST) mask = 0;
    sensors.querySensors(mask, telemetry);
    float temperature = board.getMCUTemperature();
    if (!isnan(temperature)) telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature);
    uint8_t n = telemetry.getSize();
    memcpy(&reply_data[4], telemetry.getBuffer(), n);
    return 4 + n;
  }
  if (payload[0] == 0x05 && sender->isAdmin() && payload_len >= 3 &&
      payload[1] == 0 && payload[2] == 0) {
    uint8_t ofs = 4;
    for (int i = 0; i < room_acl.getNumClients() && ofs + 7 <= sizeof(reply_data) - 4; i++) {
      ClientInfo* c = room_acl.getClientByIdx(i);
      if (!c->isAdmin()) continue;
      memcpy(&reply_data[ofs], c->id.pub_key, 6); ofs += 6;
      reply_data[ofs++] = c->permissions;
    }
    return ofs;
  }
  return 0;
}

void MyMesh::handleRoomCommand(uint32_t timestamp, char* command, char* reply) {
  while (*command == ' ') command++;
  meshcore::remote_admin::stripCompanionPrefix(command, reply);
  while (*command == ' ') command++;

  using meshcore::remote_admin::RoomCliCommand;
  const RoomCliCommand kind = meshcore::remote_admin::classifyRoomCliCommand(command);
  switch (kind) {
    case RoomCliCommand::RoomPost: {
      char* msg = command + 9;
      while (*msg == ' ') msg++;
      if (!*msg) {
        strcpy(reply, "ERR empty message");
      } else {
        size_t text_len = strlen(msg);
        if (text_len > ROOM_MAX_POST_TEXT_LEN) text_len = ROOM_MAX_POST_TEXT_LEN;
        if (room_pending_posts.push(room_id.pub_key, getRTCClock()->getCurrentTimeUnique(),
              0, 1, 1, msg, text_len) == ROOM_POST_QUEUE_REJECTED) {
          strcpy(reply, "ERR Room post queue full");
        } else {
          strcpy(reply, "Queued");
        }
      }
      return;
    }
    case RoomCliCommand::SetAdminPassword:
    case RoomCliCommand::SetGuestPassword:
    case RoomCliCommand::SetAllowReadOnly: {
      RoomServerPrefs previous;
      previous.copyValuesFrom(room_prefs);
      if (kind == RoomCliCommand::SetAdminPassword || kind == RoomCliCommand::SetGuestPassword) {
        const bool is_admin_password = (kind == RoomCliCommand::SetAdminPassword);
        const char* value = command + (is_admin_password ? 9 : 19);
        size_t value_len = strlen(value);
        bool clear_guest = !is_admin_password && roomGuestPasswordShouldClear(value);
        if (!clear_guest && !roomPasswordIsValid(value)) {
          strcpy(reply, "ERR password must be 1-15 printable non-space ASCII characters");
          return;
        }
        char* target = is_admin_password ? room_prefs.admin_password : room_prefs.guest_password;
        memset(target, 0, 16);
        if (!clear_guest) memcpy(target, value, value_len);
      } else {
        uint8_t parsed = 0;
        if (!meshcore::remote_admin::parseOnOff(command + 20, parsed)) {
          strcpy(reply, "ERR use on or off");
          return;
        }
        room_prefs.allow_read_only = parsed;
      }
      if (saveRoomSettings()) {
        strcpy(reply, "OK");
      } else {
        room_prefs.copyValuesFrom(previous);
        strcpy(reply, "ERR Room settings save failed; previous values retained");
      }
      return;
    }
    case RoomCliCommand::GetGuestPassword:
      sprintf(reply, "> %s", meshcore::remote_admin::credentialState(room_prefs.guest_password));
      return;
    case RoomCliCommand::GetAllowReadOnly:
      strcpy(reply, room_prefs.allow_read_only ? "> on" : "> off");
      return;
    case RoomCliCommand::GetStatus:
      snprintf(reply, 157, "Room: %s; settings: %s; admin password: %s; guest password: %s; read-only guest: %s",
        room_service_enabled ? "ready" : "disabled",
        room_prefs_ready ? "ready" : "unavailable",
        meshcore::remote_admin::credentialState(room_prefs.admin_password),
        meshcore::remote_admin::credentialState(room_prefs.guest_password),
        room_prefs.allow_read_only ? "on" : "off");
      return;
    case RoomCliCommand::SetPerm: {
      char* hex = command + 8;
      char* sp = strchr(hex, ' ');
      if (!sp) { strcpy(reply, "Err - bad params"); return; }
      *sp++ = 0;
      uint8_t pubkey[PUB_KEY_SIZE];
      int n = min((int)strlen(hex), PUB_KEY_SIZE * 2);
      if (!mesh::Utils::fromHex(pubkey, n / 2, hex)) { strcpy(reply, "Err - bad pubkey"); return; }
      uint32_t perms = 0;
      if (!meshcore::remote_admin::parseUint32Strict(sp, perms) || perms > 255) {
        strcpy(reply, "Err - invalid params");
        return;
      }
      if (room_acl.applyPermissions(room_id, pubkey, n / 2, static_cast<uint8_t>(perms))) {
        room_dirty_contacts_expiry = futureMillis(5000);
        strcpy(reply, "OK");
      } else strcpy(reply, "Err - invalid params");
      return;
    }
    case RoomCliCommand::GetPublicKey:
      strcpy(reply, "> ");
      mesh::Utils::toHex(&reply[2], room_id.pub_key, PUB_KEY_SIZE);
      return;
    case RoomCliCommand::GetRole:
      strcpy(reply, "> room_server");
      return;
    case RoomCliCommand::GetName:
      if (room_prefs.room_name[0] != '\0') {
        snprintf(reply, 157, "> %s", room_prefs.room_name);
      } else {
        snprintf(reply, 157, "> %s Room", _prefs.node_name);
      }
      return;
    case RoomCliCommand::SetName: {
      const char* value = command + 9;
      if (!meshcore::remote_admin::isValidNodeName(value, sizeof(room_prefs.room_name))) {
        strcpy(reply, "Error, bad chars");
        return;
      }
      RoomServerPrefs previous;
      previous.copyValuesFrom(room_prefs);
      memset(room_prefs.room_name, 0, sizeof(room_prefs.room_name));
      StrHelper::strncpy(room_prefs.room_name, value, sizeof(room_prefs.room_name));
      if (saveRoomSettings()) {
        strcpy(reply, "OK");
      } else {
        room_prefs.copyValuesFrom(previous);
        strcpy(reply, "ERR Room settings save failed; previous values retained");
      }
      return;
    }
    case RoomCliCommand::Advert:
      sendRoomSelfAdvertisement(1500, true);
      strcpy(reply, "OK - Advert sent");
      return;
    case RoomCliCommand::AdvertZeroHop:
      sendRoomSelfAdvertisement(1500, false);
      strcpy(reply, "OK - zerohop advert sent");
      return;
    case RoomCliCommand::GetAdvertInterval:
      sprintf(reply, "> %d", ((uint32_t)room_prefs.advert_interval) * 2);
      return;
    case RoomCliCommand::SetAdvertInterval: {
      uint8_t encoded_half_mins = 0;
      if (!meshcore::remote_admin::parseLocalAdvertIntervalMinutes(command + 20, encoded_half_mins)) {
        strcpy(reply, "Error: interval range is 60-240 minutes");
        return;
      }
      RoomServerPrefs previous;
      previous.copyValuesFrom(room_prefs);
      room_prefs.advert_interval = encoded_half_mins;
      if (saveRoomSettings()) {
        updateRoomAdvertTimer();
        strcpy(reply, "OK");
      } else {
        room_prefs.copyValuesFrom(previous);
        strcpy(reply, "ERR Room settings save failed; previous values retained");
      }
      return;
    }
    case RoomCliCommand::GetFloodAdvertInterval:
      sprintf(reply, "> %d", (uint32_t)room_prefs.flood_advert_interval);
      return;
    case RoomCliCommand::SetFloodAdvertInterval: {
      uint8_t hours = 0;
      if (!meshcore::remote_admin::parseFloodAdvertIntervalHours(command + 26, hours)) {
        strcpy(reply, "Error: interval range is 3-168 hours");
        return;
      }
      RoomServerPrefs previous;
      previous.copyValuesFrom(room_prefs);
      room_prefs.flood_advert_interval = hours;
      if (saveRoomSettings()) {
        updateRoomFloodAdvertTimer();
        strcpy(reply, "OK");
      } else {
        room_prefs.copyValuesFrom(previous);
        strcpy(reply, "ERR Room settings save failed; previous values retained");
      }
      return;
    }
    case RoomCliCommand::SafeCommonReadOrOp:
      if (memcmp(command, "reboot", 6) == 0) {
        persistClockFloor(getRTCClock()->getCurrentTime(), true);
      }
      _cli.handleCommand(timestamp, command, reply);
      {
        const uint32_t now = getRTCClock()->getCurrentTime();
        if (now > rtc_floor_saved) persistClockFloor(now);
      }
      return;
    case RoomCliCommand::RepeaterOnly:
      strcpy(reply, "Error: please set on Repeater");
      return;
    case RoomCliCommand::LocalOnly:
      strcpy(reply, "Error: command is available only through local USB serial");
      return;
    case RoomCliCommand::Unknown:
    default:
      // Room identity commands must never fall through to the Repeater CommonCLI:
      // that CLI is bound to the Repeater preferences, identity and ACL.
      // Keep the Room command surface explicit and fail closed for unknown commands.
      (void)timestamp;
      strcpy(reply, "Unknown Room command");
      return;
  }
}

bool MyMesh::processRoomPostQueue() {
  typedef RoomPostQueueEntry<PUB_KEY_SIZE, ROOM_MAX_POST_TEXT_LEN + 1> PendingEntry;
  const PendingEntry* pending = room_pending_posts.front();
  if (!pending) {
    room_storage_retry_at = 0;
    return false;
  }

  // Process the queue head in place. On a transient storage failure, rotate
  // it to the tail just as the former pop/requeue path did, but without a
  // full-size stack copy of the pending post.
  if (pending->local) {
    if (!roomStorePost(room_id, pending->text)) {
      DiagnosticCounters::increment(diagnostic_counters.room_posts_failed);
      DiagnosticCounters::increment(diagnostic_counters.storage_failures);
      recordDiagnostic(DIAG_LEVEL_ERROR, DIAG_SUBSYSTEM_STORAGE, 1, pending->timestamp, 0);
      room_pending_posts.rotateFrontToBack();
      room_storage_retry_at = futureMillis(5000);
      return true;
    }
    DiagnosticCounters::increment(diagnostic_counters.room_posts_committed);
    recordDiagnostic(DIAG_LEVEL_INFO, DIAG_SUBSYSTEM_ROOM, 1, pending->timestamp, room_post_count);
    room_pending_posts.discardFront();
    room_storage_retry_at = 0;
    return true;
  }

  ClientInfo* client = NULL;
  for (int i = 0; i < room_acl.getNumClients(); i++) {
    ClientInfo* candidate = room_acl.getClientByIdx(i);
    if (memcmp(candidate->id.pub_key, pending->author, PUB_KEY_SIZE) == 0) {
      client = candidate;
      break;
    }
  }
  if (!client ||
      (client->permissions & PERM_ACL_ROLE_MASK) == PERM_ACL_GUEST ||
      pending->timestamp < client->last_timestamp) {
    room_pending_posts.discardFront();
    room_storage_retry_at = 0;
    return true;
  }

  // The ACL replay guard may lag a durable journal append after a reboot.
  // Check retained records on both new posts and equal-timestamp retries so a
  // timestamp reused with different content is never acknowledged.
  int committed_match = 0;
  for (uint8_t n = 0, idx = (room_next_post_idx + ROOM_MAX_UNSYNCED_POSTS - room_post_count) % ROOM_MAX_UNSYNCED_POSTS;
       n < room_post_count; n++, idx = (idx + 1) % ROOM_MAX_UNSYNCED_POSTS) {
    const RoomPostInfo& post = room_posts[idx];
    committed_match = roomJournalCompareOrigin(post.origin_timestamp, post.author.pub_key,
        post.text, strlen(post.text), pending->author, pending->timestamp, pending->text, PUB_KEY_SIZE);
    if (committed_match) break;
  }
  if (committed_match < 0) {
    room_pending_posts.discardFront();
    room_storage_retry_at = 0;
    return true; // Conflicting content with a reused timestamp is not ACKed.
  }

  if (pending->timestamp > client->last_timestamp) {
    if (committed_match == 0 && !roomAddPost(client, pending->text, pending->timestamp)) {
      DiagnosticCounters::increment(diagnostic_counters.room_posts_failed);
      DiagnosticCounters::increment(diagnostic_counters.storage_failures);
      recordDiagnostic(DIAG_LEVEL_ERROR, DIAG_SUBSYSTEM_STORAGE, 1, pending->timestamp, 0);
      MESH_DEBUG_PRINTLN("WARNING: Room post commit failed; sender must retry");
      room_pending_posts.rotateFrontToBack();
      room_storage_retry_at = futureMillis(5000);
      return true;
    }
    if (committed_match == 0) {
      DiagnosticCounters::increment(diagnostic_counters.room_posts_committed);
      recordDiagnostic(DIAG_LEVEL_INFO, DIAG_SUBSYSTEM_ROOM, 1, pending->timestamp, room_post_count);
    }
    client->last_timestamp = pending->timestamp;
    // Persist the replay guard with the Room ACL. The save is deferred to a
    // later idle storage pass, never performed in this receive/commit pass.
    room_dirty_contacts_expiry = futureMillis(100);
  } else if (committed_match <= 0) {
    // Do not acknowledge an equal-timestamp post unless it matches a committed post.
    room_pending_posts.discardFront();
    room_storage_retry_at = 0;
    return true;
  }

  room_storage_retry_at = 0;
  client->last_activity = getRTCClock()->getCurrentTimeUnique();
  client->extra.room.push_failures = 0;

  if (client->out_path_len == OUT_PATH_UNKNOWN) {
    mesh::Packet* ack = createAck(pending->ack_hash);
    if (ack) sendRoomFloodReply(ack, ROOM_TXT_ACK_DELAY, pending->path_hash_size);
  } else {
    uint32_t delay = ROOM_TXT_ACK_DELAY;
    if (getExtraAckTransmitCount() > 0) {
      mesh::Packet* multi_ack = createMultiAck(pending->ack_hash, 1);
      if (multi_ack) sendRoomDirectPriority(multi_ack, client->out_path,
                                            client->out_path_len, delay, ROOM_TX_PRIORITY);
      delay += 300;
    }
    mesh::Packet* ack = createAck(pending->ack_hash);
    if (ack) sendRoomDirectPriority(ack, client->out_path, client->out_path_len,
                                    delay, ROOM_TX_PRIORITY);
  }
  room_pending_posts.discardFront();
  return true;
}

void MyMesh::onRoomPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx,
                                const uint8_t* secret, uint8_t* data, size_t len) {
  int i = room_matching_peer_indexes[sender_idx];
  if (i < 0 || i >= room_acl.getNumClients()) return;
  ClientInfo* client = room_acl.getClientByIdx(i);
  if (type == PAYLOAD_TYPE_TXT_MSG && len > 5) {
    uint32_t timestamp; memcpy(&timestamp, data, 4);
    uint8_t flags = data[4] >> 2;
    if (flags != TXT_TYPE_PLAIN && flags != TXT_TYPE_CLI_DATA && flags != TXT_TYPE_CLI_COMMAND) return;
    if (!mesh::isValidUtf8TextAndPadding(&data[5], len - 5)) {
      MESH_DEBUG_PRINTLN("onRoomPeerDataRecv: invalid text payload! (id prefix: %02X:%02X)",
                         client->id.pub_key[0], client->id.pub_key[1]);
      _err_flags |= ERR_EVENT_DIAG1;
      return;
    }
    if (_room_reply_echo.matches(data, 5 + strnlen((const char *)&data[5], len - 5))) {
      MESH_DEBUG_PRINTLN("onRoomPeerDataRecv: text is our own CLI reply");
      return;
    }
    if (!meshcore::remote_admin::isRemoteCommandTimestampValid(timestamp) ||
        timestamp < client->last_timestamp) return;
    bool retry = timestamp == client->last_timestamp;
    data[len] = 0;

    // Queue non-guest Room posts by value. The decrypted receive buffer and
    // Packet are temporary and must not escape this callback. The queue is
    // drained from roomLoop(), after Dispatcher has scheduled forwarding/TX.
    if (flags == TXT_TYPE_PLAIN &&
        (client->permissions & PERM_ACL_ROLE_MASK) != PERM_ACL_GUEST) {
      uint32_t ack_hash;
      mesh::Utils::sha256((uint8_t*)&ack_hash, 4, data,
                          5 + strlen((char*)&data[5]), client->id.pub_key, PUB_KEY_SIZE);
      size_t text_len = strlen((const char*)&data[5]);
      if (text_len > ROOM_MAX_POST_TEXT_LEN) text_len = ROOM_MAX_POST_TEXT_LEN;
      if (room_pending_posts.push(client->id.pub_key, timestamp, ack_hash,
            packet->getPathHashSize(), 0, (const char*)&data[5], text_len) == ROOM_POST_QUEUE_REJECTED) {
        DiagnosticCounters::increment(diagnostic_counters.queue_drops);
        recordDiagnostic(DIAG_LEVEL_WARN, DIAG_SUBSYSTEM_QUEUE, 1, room_pending_posts.size(), ROOM_PENDING_POST_QUEUE_CAPACITY);
        MESH_DEBUG_PRINTLN("Room post queue full or conflicting retry; withholding ACK");
      }
      return;
    }

    client->last_timestamp = timestamp;
    if (!client->shared_login) room_dirty_contacts_expiry = futureMillis(100);
    uint32_t now = getRTCClock()->getCurrentTimeUnique();
    client->last_activity = now;
    client->extra.room.push_failures = 0;
    uint32_t ack_hash;
    mesh::Utils::sha256((uint8_t*)&ack_hash, 4, data, 5 + strlen((char*)&data[5]),
                        client->id.pub_key, PUB_KEY_SIZE);
    uint8_t temp[166] = {};
    bool send_ack = false;
    if (flags == TXT_TYPE_CLI_DATA || flags == TXT_TYPE_CLI_COMMAND) {
      if (client->isAdmin()) {
        if (!retry) {
          handleRoomCommand(timestamp, (char*)&data[5], (char*)&temp[5]);
          temp[4] = (TXT_TYPE_CLI_DATA << 2);
        }
      }
    } else if ((client->permissions & PERM_ACL_ROLE_MASK) != PERM_ACL_GUEST) {
      send_ack = true;
    }
    uint32_t delay = 0;
    if (send_ack) {
      if (client->out_path_len == OUT_PATH_UNKNOWN) {
        mesh::Packet* ack = createAck(ack_hash);
        if (ack) sendRoomFloodReply(ack, ROOM_TXT_ACK_DELAY, packet->getPathHashSize(), ROOM_TX_PRIORITY);
        delay = ROOM_TXT_ACK_DELAY + 1500;
      } else {
        uint32_t d = ROOM_TXT_ACK_DELAY;
        if (getExtraAckTransmitCount() > 0) {
          mesh::Packet* a1 = createMultiAck(ack_hash, 1);
          if (a1) sendRoomDirectPriority(a1, client->out_path, client->out_path_len, d, ROOM_TX_PRIORITY);
          d += 300;
        }
        mesh::Packet* a2 = createAck(ack_hash);
        if (a2) sendRoomDirectPriority(a2, client->out_path, client->out_path_len, d, ROOM_TX_PRIORITY);
        delay = d + 1500;
      }
    }
    int text_len = strlen((char*)&temp[5]);
    if (text_len > 0) {
      if (now == timestamp) now++;
      memcpy(temp, &now, 4);
      _room_reply_echo.note(temp, 5 + text_len);
      auto reply = createDatagram(room_id, PAYLOAD_TYPE_TXT_MSG, client->id, secret, temp, 5 + text_len);
      if (reply) {
        if (client->out_path_len == OUT_PATH_UNKNOWN)
          sendRoomFloodReply(reply, delay + ROOM_SERVER_RESPONSE_DELAY, packet->getPathHashSize());
        else sendRoomDirectPriority(reply, client->out_path, client->out_path_len, delay + ROOM_SERVER_RESPONSE_DELAY, ROOM_TX_PRIORITY);
      }
    }
  } else if (type == PAYLOAD_TYPE_REQ && len >= 5) {
    uint32_t timestamp; memcpy(&timestamp, data, 4);
    if (timestamp < client->last_req_timestamp) return;
    client->last_req_timestamp = timestamp;
    if (!client->shared_login) room_dirty_contacts_expiry = futureMillis(100);
    client->last_activity = getRTCClock()->getCurrentTime();
    client->extra.room.push_failures = 0;
    room_next_push = futureMillis(100);
    if (data[4] == 0x02 && packet->isRouteDirect()) {
      uint32_t since = 0;
      if (len >= 9) memcpy(&since, &data[5], 4);
      else memcpy(&data[5], &since, 4);
      if (since && since != client->extra.room.sync_since) {
        client->extra.room.sync_since = since;
        if (!client->shared_login) room_dirty_contacts_expiry = futureMillis(100);
      }
      client->extra.room.pending_ack = 0;
      if (client->out_path_len != OUT_PATH_UNKNOWN) {
        uint32_t ack_hash;
        mesh::Utils::sha256((uint8_t*)&ack_hash, 4, data, 9, client->id.pub_key, PUB_KEY_SIZE);
        auto ack = createAck(ack_hash);
        if (ack) {
          ack->payload[ack->payload_len++] = roomGetUnsyncedCount(client);
          sendRoomDirectPriority(ack, client->out_path, client->out_path_len, ROOM_SERVER_RESPONSE_DELAY, ROOM_TX_PRIORITY);
        }
      }
    } else {
      int n = handleRoomRequest(client, timestamp, &data[4], len - 4);
      if (n > 0) {
        if (packet->isRouteFlood()) {
          auto path = createPathReturn(room_id, client->id, secret, packet->path, packet->path_len,
                                       PAYLOAD_TYPE_RESPONSE, reply_data, n);
          if (path) sendRoomFloodReply(path, ROOM_SERVER_RESPONSE_DELAY, packet->getPathHashSize());
        } else {
          auto reply = createDatagram(room_id, PAYLOAD_TYPE_RESPONSE, client->id, secret, reply_data, n);
          if (reply) {
            if (client->out_path_len != OUT_PATH_UNKNOWN)
              sendRoomDirectPriority(reply, client->out_path, client->out_path_len, ROOM_SERVER_RESPONSE_DELAY, ROOM_TX_PRIORITY);
            else sendRoomFloodReply(reply, ROOM_SERVER_RESPONSE_DELAY, packet->getPathHashSize());
          }
        }
      }
    }
  }
}

bool MyMesh::onRoomPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t*,
                                uint8_t* path, uint8_t path_len, uint8_t extra_type,
                                uint8_t* extra, uint8_t extra_len) {
  int i = room_matching_peer_indexes[sender_idx];
  if (i < 0 || i >= room_acl.getNumClients()) return false;
  ClientInfo* client = room_acl.getClientByIdx(i);
  uint8_t new_path[sizeof(client->out_path)] = {};
  uint8_t new_path_len = mesh::Packet::copyPath(new_path, path, path_len);
  if (client->out_path_len != new_path_len ||
      memcmp(client->out_path, new_path, sizeof(client->out_path)) != 0) {
    client->out_path_len = new_path_len;
    memcpy(client->out_path, new_path, sizeof(client->out_path));
    room_dirty_contacts_expiry = futureMillis(5000);
  }
  client->last_activity = getRTCClock()->getCurrentTime();
  room_next_push = futureMillis(100);
  if (extra_type == PAYLOAD_TYPE_ACK && extra_len >= 4) processRoomAck(extra);
  return false;
}
#endif

void MyMesh::onAckRecv(mesh::Packet* packet, uint32_t ack_crc) {
#if defined(ROOM_EXTRA_FS)
  if (processRoomAck((uint8_t*)&ack_crc)) packet->markDoNotRetransmit();
#else
  (void)packet;
  (void)ack_crc;
#endif
}

#if defined(ROOM_EXTRA_FS)
void MyMesh::roomLoop() {
  if (!room_service_enabled) return;

  // All Room filesystem writes are deferred until the radio is idle in RX mode
  // (not transmitting and not actively receiving) and both packet queues are
  // empty. Perform at most one durable operation per pass so Repeater
  // forwarding/control always gets first claim.
  bool storage_window = roomStorageWindowOpen(_radio->isInRecvMode() && !_radio->isReceiving(),
                                               _mgr->getOutboundTotal(),
                                               _mgr->getInboundTotal());
  bool did_storage_work = false;
  if (storage_window &&
      (!room_storage_retry_at || millisHasNowPassed(room_storage_retry_at))) {
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
    const uint32_t storage_start_us = micros();
#endif
    did_storage_work = processRoomPostQueue();
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
    resourceUpdateMax(resource_max_room_storage_us, micros() - storage_start_us);
#endif
  }
  if (roomContactsSaveAllowed(storage_window, did_storage_work, !room_pending_posts.empty()) &&
      room_dirty_contacts_expiry && millisHasNowPassed(room_dirty_contacts_expiry)) {
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
    const uint32_t storage_start_us = micros();
#endif
    if (room_acl.saveAtomic(_room_fs)) {
      room_dirty_contacts_expiry = 0;
    } else {
      MESH_DEBUG_PRINTLN("WARNING: Room contacts save failed; retrying");
      room_dirty_contacts_expiry = futureMillis(5000);
    }
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
    resourceUpdateMax(resource_max_room_storage_us, micros() - storage_start_us);
#endif
  }
  if (!room_next_push || !millisHasNowPassed(room_next_push)) return;
  int count = room_acl.getNumClients();
  if (count == 0) {
    room_next_push = 0;
    return;
  }

  for (int i = 0; i < count; i++) {
    ClientInfo* c = room_acl.getClientByIdx(i);
    if (c->extra.room.pending_ack && millisHasNowPassed(c->extra.room.ack_timeout)) {
      c->extra.room.push_failures++;
      c->extra.room.pending_ack = 0;
    }
  }

  if (room_next_client_idx >= count) room_next_client_idx = 0;
  ClientInfo* client = room_acl.getClientByIdx(room_next_client_idx);
  bool did_push = false;
  if (client->extra.room.pending_ack == 0 && client->last_activity != 0 &&
      client->extra.room.push_failures < 3) {
    uint32_t now = getRTCClock()->getCurrentTime();
    for (int k = 0, idx = room_next_post_idx; k < ROOM_MAX_UNSYNCED_POSTS; k++) {
      RoomPostInfo* post = &room_posts[idx];
      if (post->post_timestamp && now >= post->post_timestamp + 6 &&
          post->post_timestamp > client->extra.room.sync_since && !post->author.matches(client->id)) {
        did_push = roomPushPost(client, *post);
        break;
      }
      idx = (idx + 1) % ROOM_MAX_UNSYNCED_POSTS;
    }
  }
  room_next_client_idx = (room_next_client_idx + 1) % count;

  // Keep the Repeater's solar power-saving mode available. Continue only while
  // there are unsent posts or an ACK timeout that must be serviced.
  bool ready_work = false;
  bool waiting_ack = false;
  unsigned long earliest_ack_timeout = 0;
  for (int i = 0; i < count; i++) {
    ClientInfo* c = room_acl.getClientByIdx(i);
    if (c->extra.room.pending_ack) {
      waiting_ack = true;
      if (!earliest_ack_timeout ||
          (int32_t)(c->extra.room.ack_timeout - earliest_ack_timeout) < 0) {
        earliest_ack_timeout = c->extra.room.ack_timeout;
      }
    } else if (c->last_activity != 0 && c->extra.room.push_failures < 3 &&
               roomGetUnsyncedCount(c) > 0) {
      ready_work = true;
    }
  }
  if (ready_work) room_next_push = futureMillis(did_push ? 1200 : 150);
  else if (waiting_ack) room_next_push = earliest_ack_timeout;
  else room_next_push = 0;
}
#endif

static bool isShare(const mesh::Packet *packet) {
  if (packet->hasTransportCodes()) {
    return packet->transport_codes[0] == 0 && packet->transport_codes[1] == 0;  // codes { 0, 0 } means 'send to nowhere'
  }
  return false;
}

void MyMesh::onAdvertRecv(mesh::Packet *packet, const mesh::Identity &id, uint32_t timestamp,
                          const uint8_t *app_data, size_t app_data_len) {
  mesh::Mesh::onAdvertRecv(packet, id, timestamp, app_data, app_data_len); // chain to super impl

  // if this a zero hop advert (and not via 'Share'), add it to neighbours
  if (packet->getPathHashCount() == 0 && !isShare(packet)) {
    AdvertDataParser parser(app_data, app_data_len);
    if (parser.isValid() && parser.getType() == ADV_TYPE_REPEATER) { // just keep neigbouring Repeaters
      putNeighbour(id, timestamp, packet->getSNR());
    }
  }
}

void MyMesh::onPeerDataRecv(mesh::Packet *packet, uint8_t type, int sender_idx, const uint8_t *secret,
                            uint8_t *data, size_t len) {
  int i = matching_peer_indexes[sender_idx];
  if (i < 0 || i >= acl.getNumClients()) { // get from our known_clients table (sender SHOULD already be known in this context)
    MESH_DEBUG_PRINTLN("onPeerDataRecv: invalid peer idx: %d", i);
    return;
  }
  ClientInfo* client = acl.getClientByIdx(i);

  if (type == PAYLOAD_TYPE_REQ) { // request (from a Known admin client!)
    uint32_t timestamp;
    memcpy(&timestamp, data, 4);

    if (timestamp > client->last_req_timestamp) { // prevent replay attacks
      int reply_len = handleRequest(client, timestamp, &data[4], len - 4);
      if (reply_len == 0) return; // invalid command

      client->last_req_timestamp = timestamp;
      client->last_activity = getRTCClock()->getCurrentTime();

      if (packet->isRouteFlood()) {
        // let this sender know path TO here, so they can use sendDirect(), and ALSO encode the response
        mesh::Packet *path = createPathReturn(client->id, secret, packet->path, packet->path_len,
                                              PAYLOAD_TYPE_RESPONSE, reply_data, reply_len);
        if (path) sendFloodReply(path, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
      } else {
        mesh::Packet *reply =
            createDatagram(PAYLOAD_TYPE_RESPONSE, client->id, secret, reply_data, reply_len);
        if (reply) {
          if (client->out_path_len != OUT_PATH_UNKNOWN) { // we have an out_path, so send DIRECT
            sendDirect(reply, client->out_path, client->out_path_len, SERVER_RESPONSE_DELAY);
          } else {
            sendFloodReply(reply, SERVER_RESPONSE_DELAY, packet->getPathHashSize());
          }
        }
      }
    } else {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: possible replay attack detected");
    }
  } else if (type == PAYLOAD_TYPE_TXT_MSG && len > 5 && client->isAdmin()) { // a CLI command
    uint32_t sender_timestamp;
    memcpy(&sender_timestamp, data, 4); // timestamp (by sender's RTC clock - which could be wrong)
    uint8_t flags = (data[4] >> 2);        // message attempt number, and other flags

    if (!(flags == TXT_TYPE_PLAIN || flags == TXT_TYPE_CLI_DATA || flags == TXT_TYPE_CLI_COMMAND)) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: unsupported text type received: flags=%02x", (uint32_t)flags);
    } else if (!mesh::isValidUtf8TextAndPadding(&data[5], len - 5)) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: invalid text payload! (id prefix: %02X:%02X)", client->id.pub_key[0], client->id.pub_key[1]);
      _err_flags |= ERR_EVENT_DIAG1;   // report in next Get Stats
    } else if (_reply_echo.matches(data, 5 + strnlen((const char *)&data[5], len - 5))) {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: text is our own CLI reply");
    } else if (meshcore::remote_admin::isRemoteCommandTimestampValid(sender_timestamp) &&
               sender_timestamp >= client->last_timestamp) { // prevent replay attacks and reserve zero for local CLI
      bool is_retry = (sender_timestamp == client->last_timestamp);
      client->last_timestamp = sender_timestamp;
      client->last_activity = getRTCClock()->getCurrentTime();

      // len can be > original length, but 'text' will be padded with zeroes
      data[len] = 0; // need to make a C string again, with null terminator

      if (flags == TXT_TYPE_PLAIN) { // for legacy CLI, send Acks
        uint32_t ack_hash; // calc truncated hash of the message timestamp + text + sender pub_key, to prove
                           // to sender that we got it
        mesh::Utils::sha256((uint8_t *)&ack_hash, 4, data, 5 + strlen((char *)&data[5]), client->id.pub_key,
                            PUB_KEY_SIZE);

        mesh::Packet *ack = createAck(ack_hash);
        if (ack) {
          if (client->out_path_len == OUT_PATH_UNKNOWN) {
            sendFloodReply(ack, TXT_ACK_DELAY, packet->getPathHashSize());
          } else {
            sendDirect(ack, client->out_path, client->out_path_len, TXT_ACK_DELAY);
          }
        }
      }

      // 5-byte datagram header + 3-byte reflected CLI prefix + 160-byte reply text + NUL
      uint8_t temp[169];
      char *command = (char *)&data[5];
      char *reply = (char *)&temp[5];
      if (is_retry) {
        *reply = 0;
      } else {
        handleCommand(sender_timestamp, command, reply);
      }
      int text_len = strlen(reply);
      if (text_len > 0) {
        uint32_t timestamp = getRTCClock()->getCurrentTimeUnique();
        if (timestamp == sender_timestamp) {
          // WORKAROUND: the two timestamps need to be different, in the CLI view
          timestamp++;
        }
        memcpy(temp, &timestamp, 4);        // mostly an extra blob to help make packet_hash unique
        temp[4] = (TXT_TYPE_CLI_DATA << 2); // NOTE: legacy was: TXT_TYPE_PLAIN
        _reply_echo.note(temp, 5 + text_len);

        auto reply = createDatagram(PAYLOAD_TYPE_TXT_MSG, client->id, secret, temp, 5 + text_len);
        if (reply) {
          if (client->out_path_len == OUT_PATH_UNKNOWN) {
            sendFloodReply(reply, CLI_REPLY_DELAY_MILLIS, packet->getPathHashSize());
          } else {
            sendDirect(reply, client->out_path, client->out_path_len, CLI_REPLY_DELAY_MILLIS);
          }
        }
      }
    } else {
      MESH_DEBUG_PRINTLN("onPeerDataRecv: possible replay attack detected");
    }
  }
}

bool MyMesh::onPeerPathRecv(mesh::Packet *packet, int sender_idx, const uint8_t *secret, uint8_t *path,
                            uint8_t path_len, uint8_t extra_type, uint8_t *extra, uint8_t extra_len) {
  // TODO: prevent replay attacks
  int i = matching_peer_indexes[sender_idx];

  if (i >= 0 && i < acl.getNumClients()) { // get from our known_clients table (sender SHOULD already be known in this context)
    MESH_DEBUG_PRINTLN("PATH to client, path_len=%d", (uint32_t)path_len);
    auto client = acl.getClientByIdx(i);

    // store a copy of path, for sendDirect()
    client->out_path_len = mesh::Packet::copyPath(client->out_path, path, path_len);
    client->last_activity = getRTCClock()->getCurrentTime();
  } else {
    MESH_DEBUG_PRINTLN("onPeerPathRecv: invalid peer idx: %d", i);
  }

  // NOTE: no reciprocal path send!!
  return false;
}

#define CTL_TYPE_NODE_DISCOVER_REQ   0x80
#define CTL_TYPE_NODE_DISCOVER_RESP  0x90

void MyMesh::onControlDataRecv(mesh::Packet* packet) {
  uint8_t type = packet->payload[0] & 0xF0;    // just test upper 4 bits
  if (type == CTL_TYPE_NODE_DISCOVER_REQ && packet->payload_len >= 6
      && !_prefs.disable_fwd && discover_limiter.allow(rtc_clock.getCurrentTime())
      && !isHiddenNode()   // this node wishes to NOT be discoverable
  ) {
    int i = 1;
    uint8_t  filter = packet->payload[i++];
    uint32_t tag;
    memcpy(&tag, &packet->payload[i], 4); i += 4;
    uint32_t since;
    if (packet->payload_len >= i+4) {   // optional since field
      memcpy(&since, &packet->payload[i], 4); i += 4;
    } else {
      since = 0;
    }

    if ((filter & (1 << ADV_TYPE_REPEATER)) != 0 && _prefs.discovery_mod_timestamp >= since) {
      bool prefix_only = packet->payload[0] & 1;
      uint8_t data[6 + PUB_KEY_SIZE];
      data[0] = CTL_TYPE_NODE_DISCOVER_RESP | ADV_TYPE_REPEATER;   // low 4-bits for node type
      data[1] = packet->_snr;   // let sender know the inbound SNR ( x 4)
      memcpy(&data[2], &tag, 4);     // include tag from request, for client to match to
      memcpy(&data[6], self_id.pub_key, PUB_KEY_SIZE);
      auto resp = createControlData(data, prefix_only ? 6 + 8 : 6 + PUB_KEY_SIZE);
      if (resp) {
        sendZeroHop(resp, getRetransmitDelay(resp)*4);  // apply random delay (widened x4), as multiple nodes can respond to this
      }
    }
#if defined(ROOM_EXTRA_FS)
    if (room_service_enabled && (filter & (1 << ADV_TYPE_ROOM)) != 0 && _prefs.discovery_mod_timestamp >= since) {
      bool prefix_only = packet->payload[0] & 1;
      uint8_t data[6 + PUB_KEY_SIZE];
      data[0] = CTL_TYPE_NODE_DISCOVER_RESP | ADV_TYPE_ROOM;
      data[1] = packet->_snr;
      memcpy(&data[2], &tag, 4);
      memcpy(&data[6], room_id.pub_key, PUB_KEY_SIZE);
      auto resp = createControlData(data, prefix_only ? 6 + 8 : 6 + PUB_KEY_SIZE);
      if (resp) sendRoomZeroHopPriority(resp, getRetransmitDelay(resp) * 4, ROOM_TX_PRIORITY);
    }
#endif
  } else if (type == CTL_TYPE_NODE_DISCOVER_RESP && packet->payload_len >= 6) {
    uint8_t node_type = packet->payload[0] & 0x0F;
    if (node_type != ADV_TYPE_REPEATER) {
      return;
    }
    if (packet->payload_len < 6 + PUB_KEY_SIZE) {
      MESH_DEBUG_PRINTLN("onControlDataRecv: DISCOVER_RESP pubkey too short: %d", (uint32_t)packet->payload_len);
      return;
    }

    if (pending_discover_tag == 0 || millisHasNowPassed(pending_discover_until)) {
      pending_discover_tag = 0;
      return;
    }
    uint32_t tag;
    memcpy(&tag, &packet->payload[2], 4);
    if (tag != pending_discover_tag) {
      return;
    }

    mesh::Identity id(&packet->payload[6]);
    if (id.matches(self_id)) {
      return;
    }
    putNeighbour(id, rtc_clock.getCurrentTime(), packet->getSNR());
  }
}

void MyMesh::sendNodeDiscoverReq() {
  uint8_t data[10];
  data[0] = CTL_TYPE_NODE_DISCOVER_REQ; // prefix_only=0
  data[1] = (1 << ADV_TYPE_REPEATER);
  getRNG()->random(&data[2], 4); // tag
  memcpy(&pending_discover_tag, &data[2], 4);
  pending_discover_until = futureMillis(60000);
  uint32_t since = 0;
  memcpy(&data[6], &since, 4);

  auto pkt = createControlData(data, sizeof(data));
  if (pkt) {
    sendZeroHop(pkt);
  }
}

MyMesh::MyMesh(mesh::MainBoard &board, mesh::Radio &radio, mesh::MillisecondClock &ms, mesh::RNG &rng,
               mesh::RTCClock &rtc, mesh::MeshTables &tables)
    : mesh::Mesh(radio, ms, rng, rtc,
#if defined(ROOM_EXTRA_FS)
                  *new StaticPoolPacketManager(36),
#else
                  *new StaticPoolPacketManager(32),
#endif
                  tables),
      region_map(key_store), temp_map(key_store),
      _cli(board, rtc, sensors, region_map, acl, &_prefs, this),
      telemetry(MAX_PACKET_PAYLOAD - 4),
      discover_limiter(4, 120),  // max 4 every 2 minutes
      anon_limiter(4, 180)   // max 4 every 3 minutes
#if defined(WITH_RS232_BRIDGE)
      , bridge(&_prefs, WITH_RS232_BRIDGE, _mgr, &rtc)
#endif
#if defined(WITH_ESPNOW_BRIDGE)
      , bridge(&_prefs, _mgr, &rtc)
#endif
{
  room_service_enabled = false;
  last_millis = 0;
  uptime_millis = 0;
  next_local_advert = next_flood_advert = 0;
#if defined(ROOM_EXTRA_FS)
  room_next_local_advert = room_next_flood_advert = 0;
  room_dirty_contacts_expiry = room_next_push = room_storage_retry_at = 0;
  room_journal_ready = room_journal_needs_compact = false;
  room_journal_generation = room_journal_size = room_next_sequence = 0;
  room_journal_slot = room_post_count = 0;
  room_num_posted = room_num_post_pushes = 0;
  room_next_client_idx = room_next_post_idx = 0;
  memset(room_posts, 0, sizeof(room_posts));
  room_prefs_ready = false;
#endif
  dirty_contacts_expiry = 0;
  last_read_time = 0;
  set_radio_at = revert_radio_at = 0;
  _logging = false;
  diagnostic_live = false;
  rtc_floor_saved = 0;
  region_load_active = false;
  recv_pkt_region = NULL;

#if MAX_NEIGHBOURS
  memset(neighbours, 0, sizeof(neighbours));
#endif

  // defaults
  _prefs.airtime_factor = 1.0;
  _prefs.rx_delay_base = 0.0f;   // turn off by default, was 10.0;
  _prefs.tx_delay_factor = 0.5f; // was 0.25f
  _prefs.direct_tx_delay_factor = 0.3f; // was 0.2
  StrHelper::strncpy(_prefs.node_name, ADVERT_NAME, sizeof(_prefs.node_name));
  _prefs.node_lat = ADVERT_LAT;
  _prefs.node_lon = ADVERT_LON;
  StrHelper::strncpy(_prefs.password, ADMIN_PASSWORD, sizeof(_prefs.password));
  _prefs.freq = LORA_FREQ;
  _prefs.sf = LORA_SF;
  _prefs.bw = LORA_BW;
  _prefs.cr = LORA_CR;
  _prefs.tx_power_dbm = LORA_TX_POWER;
  _prefs.advert_interval = 1;        // default to 2 minutes for NEW installs
  _prefs.flood_advert_interval = 47; // 47 hours
  _prefs.flood_max = 64;
  _prefs.flood_max_unscoped = 64;
  _prefs.flood_max_advert = 8;
  _prefs.interference_threshold = 0; // disabled
  _prefs.cad_enabled = 0;            // hardware CAD before TX (off by default; 'set cad on')
  _prefs.loop_detect = LOOP_DETECT_MINIMAL;

  // bridge defaults
  _prefs.bridge_enabled = 1;    // enabled
  _prefs.bridge_delay   = 500;  // milliseconds
  _prefs.bridge_pkt_src = 0;    // logTx
  _prefs.bridge_baud = 115200;  // baud rate
  _prefs.bridge_channel = 1;    // channel 1

  StrHelper::strncpy(_prefs.bridge_secret, "LVSITANOS", sizeof(_prefs.bridge_secret));

  // GPS defaults
  _prefs.gps_enabled = 0;
  _prefs.gps_interval = 0;
  _prefs.advert_loc_policy = ADVERT_LOC_PREFS;

  _prefs.adc_multiplier = 0.0f; // 0.0f means use default board multiplier

#if defined(USE_SX1262) || defined(USE_SX1268)
#ifdef SX126X_RX_BOOSTED_GAIN
  _prefs.rx_boosted_gain = SX126X_RX_BOOSTED_GAIN;
#else
  _prefs.rx_boosted_gain = 1; // enabled by default;
#endif
#endif
  _prefs.radio_fem_rxgain = 1;
  _prefs.radio_fem_txgain = 0;

  pending_discover_tag = 0;
  pending_discover_until = 0;

#if defined(ROOM_EXTRA_FS)
  room_prefs_ready = false;
#endif
  memset(default_scope.key, 0, sizeof(default_scope.key));
}

void MyMesh::restoreClockFloor() {
  uint32_t persisted_epoch = 0;
  if (_fs && _fs->exists("/clock_floor")) {
#if defined(RP2040_PLATFORM)
    File f = _fs->open("/clock_floor", "r");
#else
    File f = _fs->open("/clock_floor");
#endif
    if (f) {
      meshcore::clock_floor::PersistedClockFloor record = {};
      if (f.read(reinterpret_cast<uint8_t*>(&record), sizeof(record)) == sizeof(record) &&
          meshcore::clock_floor::isValidRecord(record)) {
        persisted_epoch = record.epoch;
      }
      f.close();
    }
  }
  uint32_t max_post_epoch = 0;
#if defined(ROOM_EXTRA_FS)
  if (room_service_enabled) {
    for (uint8_t i = 0; i < ROOM_MAX_UNSYNCED_POSTS; ++i) {
      if (room_posts[i].post_timestamp > max_post_epoch) {
        max_post_epoch = room_posts[i].post_timestamp;
      }
      if (room_posts[i].origin_timestamp > max_post_epoch) {
        max_post_epoch = room_posts[i].origin_timestamp;
      }
    }
  }
#endif
  uint32_t floor_epoch = persisted_epoch;
  if (max_post_epoch > floor_epoch) floor_epoch = max_post_epoch;
  if (_prefs.discovery_mod_timestamp > floor_epoch) floor_epoch = _prefs.discovery_mod_timestamp;
  if (floor_epoch > meshcore::clock_floor::kVolatileRtcDefaultEpoch) {
    rtc_floor_saved = floor_epoch;
  }
  const uint32_t current_rtc = getRTCClock()->getCurrentTime();
  const uint32_t restored = meshcore::clock_floor::computeRestoredEpoch(
    current_rtc, persisted_epoch, max_post_epoch, _prefs.discovery_mod_timestamp);
  if (restored > current_rtc) {
    getRTCClock()->setCurrentTime(restored);
  }
}

void MyMesh::persistClockFloor(uint32_t epoch, bool force) {
  if (!_fs || !meshcore::clock_floor::shouldPersistFloor(epoch, rtc_floor_saved, force)) return;

  const char* path = "/clock_floor";
  const char* temp_path = "/clock_floor.tmp";
  if (_fs->exists(temp_path)) _fs->remove(temp_path);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  File f = _fs->open(temp_path, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  File f = _fs->open(temp_path, "w");
#else
  File f = _fs->open(temp_path, "w", true);
#endif
  if (!f) return;

  meshcore::clock_floor::PersistedClockFloor record = {
    meshcore::clock_floor::kClockFloorMagic, epoch, ~epoch
  };
  const size_t written = f.write(reinterpret_cast<const uint8_t*>(&record), sizeof(record));
  f.flush();
  f.close();
  if (written != sizeof(record)) {
    _fs->remove(temp_path);
    return;
  }
  if (_fs->exists(path)) _fs->remove(path);
  if (!_fs->rename(temp_path, path)) {
    _fs->remove(temp_path);
    return;
  }
  rtc_floor_saved = epoch;
}

void MyMesh::clearClockFloor() {
  rtc_floor_saved = 0;
  if (!_fs) return;
  if (_fs->exists("/clock_floor")) _fs->remove("/clock_floor");
  if (_fs->exists("/clock_floor.tmp")) _fs->remove("/clock_floor.tmp");
}

void MyMesh::begin(FILESYSTEM *fs, FILESYSTEM *room_fs) {
  mesh::Mesh::begin();
  _fs = fs;
#if defined(ROOM_EXTRA_FS)
  #if defined(NRF52_PLATFORM)
    room_service_enabled = room_fs != NULL && room_fs != fs;
  #else
    room_service_enabled = room_fs != NULL;
  #endif
  _room_fs = room_service_enabled ? room_fs : fs;
#else
  (void)room_fs;
  room_service_enabled = false;
#endif
  // load persisted prefs
  _cli.loadPrefs(_fs);
  acl.load(_fs, self_id);
#if defined(ROOM_EXTRA_FS)
  if (room_service_enabled) {
    room_prefs_ready = loadRoomSettings();
    if (!room_prefs_ready) {
      room_service_enabled = false;
      Serial.println("WARNING: Room settings unavailable or invalid; disabling Room service");
    } else {
      room_acl.setStoragePath("/room_contacts");
      room_acl.loadAtomic(_room_fs, room_id);
      loadRoomPosts();
    }
  }
#endif
  restoreClockFloor();
  // TODO: key_store.begin();
  region_map.load(_fs);

  // establish default-scope
  {
    RegionEntry* r = region_map.getDefaultRegion();
    if (r) {
      region_map.getTransportKeysFor(*r, &default_scope, 1);
    } else {
#ifdef DEFAULT_FLOOD_SCOPE_NAME
      r = region_map.findByName(DEFAULT_FLOOD_SCOPE_NAME);
      if (r == NULL) {
        r = region_map.putRegion(DEFAULT_FLOOD_SCOPE_NAME, 0);  // auto-create the default scope region
        if (r) { r->flags = 0; }   // Allow-flood
      }
      if (r) {
        region_map.setDefaultRegion(r);
        region_map.getTransportKeysFor(*r, &default_scope, 1);
      }
#endif
    }
  }

#if defined(WITH_BRIDGE)
  if (_prefs.bridge_enabled) {
    bridge.begin();
  }
#endif

  radio_driver.setParams(_prefs.freq, _prefs.bw, _prefs.sf, _prefs.cr);
  radio_driver.setTxPower(_prefs.tx_power_dbm);

  radio_driver.setRxBoostedGainMode(_prefs.rx_boosted_gain);
  MESH_DEBUG_PRINTLN("RX Boosted Gain Mode: %s",
                     radio_driver.getRxBoostedGainMode() ? "Enabled" : "Disabled");

  board.attachDynamicPrefs(_prefs.getCustom());

  updateAdvertTimer();
  updateFloodAdvertTimer();
#if defined(ROOM_EXTRA_FS)
  updateRoomAdvertTimer();
  updateRoomFloodAdvertTimer();
#endif

  board.setAdcMultiplier(_prefs.adc_multiplier);

#if ENV_INCLUDE_GPS == 1
  applyGpsPrefs();
#endif
}

void MyMesh::sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size) {
  if (scope.isNull()) {
    sendFlood(pkt, delay_millis, path_hash_size);
  } else {
    uint16_t codes[2];
    codes[0] = scope.calcTransportCode(pkt);
    codes[1] = 0;  // REVISIT: set to 'home' Region, for sender/return region?
    sendFlood(pkt, codes, delay_millis, path_hash_size);
  }
}

#if defined(ROOM_EXTRA_FS)
bool MyMesh::canQueueRoomPacket(mesh::Packet* packet) {
  if (_mgr == NULL || _mgr->getOutboundTotal() >= ROOM_MAX_PENDING_TX ||
      _mgr->getFreeCount() < ROOM_RESERVED_FREE_PACKETS) {
    if (_mgr) _mgr->free(packet);
    return false;
  }
  return true;
}

bool MyMesh::sendRoomFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis, uint8_t path_hash_size, uint8_t priority) {
  if (!canQueueRoomPacket(pkt)) return false;
  if (scope.isNull()) {
    sendFloodPriority(pkt, delay_millis, path_hash_size, priority);
  } else {
    uint16_t codes[2];
    codes[0] = scope.calcTransportCode(pkt);
    codes[1] = 0;
    sendFloodPriority(pkt, codes, delay_millis, path_hash_size, priority);
  }
  return true;
}

bool MyMesh::sendRoomDirectPriority(mesh::Packet* packet, const uint8_t* path, uint8_t path_len, uint32_t delay_millis, uint8_t priority) {
  if (!canQueueRoomPacket(packet)) return false;
  sendDirectPriority(packet, path, path_len, delay_millis, priority);
  return true;
}

bool MyMesh::sendRoomZeroHopPriority(mesh::Packet* packet, uint32_t delay_millis, uint8_t priority) {
  if (!canQueueRoomPacket(packet)) return false;
  sendZeroHopPriority(packet, delay_millis, priority);
  return true;
}
#endif

void MyMesh::applyTempRadioParams(float freq, float bw, uint8_t sf, uint8_t cr, int timeout_mins) {
  set_radio_at = futureMillis(2000); // give CLI reply some time to be sent back, before applying temp radio params
  pending_freq = freq;
  pending_bw = bw;
  pending_sf = sf;
  pending_cr = cr;

  revert_radio_at = futureMillis(2000 + timeout_mins * 60 * 1000); // schedule when to revert radio params
}

bool MyMesh::formatFileSystem() {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  bool ok = InternalFS.format();
#if defined(ROOM_EXTRA_FS)
  if (room_service_enabled && _room_fs && _room_fs != _fs) ok = _room_fs->format() && ok;
#endif
  return ok;
#elif defined(RP2040_PLATFORM)
  return LittleFS.format();
#elif defined(ESP32)
  return SPIFFS.format();
#else
#error "need to implement file system erase"
  return false;
#endif
}

void MyMesh::sendSelfAdvertisement(int delay_millis, bool flood) {
  mesh::Packet *pkt = createSelfAdvert();
  if (pkt) {
    if (flood) {
      sendFloodScoped(default_scope, pkt, delay_millis, _prefs.path_hash_mode + 1);
    } else {
      sendZeroHop(pkt, delay_millis);
    }
  } else {
    MESH_DEBUG_PRINTLN("ERROR: unable to create advertisement packet!");
  }
}

void MyMesh::updateAdvertTimer() {
  const uint8_t advert_interval_minutes = (uint8_t)(_prefs.advert_interval * 2);
  if (advert_interval_minutes > 0) {
    next_local_advert = futureMillis(((uint32_t)advert_interval_minutes) * 60 * 1000);
  } else {
    next_local_advert = 0;
  }
}

void MyMesh::updateFloodAdvertTimer() {
  if (_prefs.flood_advert_interval > 0) {
    next_flood_advert = futureMillis(((uint32_t)_prefs.flood_advert_interval) * 60 * 60 * 1000);
  } else {
    next_flood_advert = 0;
  }
}

#if defined(ROOM_EXTRA_FS)
void MyMesh::updateRoomAdvertTimer() {
  const uint8_t advert_interval_minutes = (uint8_t)(room_prefs.advert_interval * 2);
  if (room_service_enabled && advert_interval_minutes > 0) {
    room_next_local_advert = futureMillis(((uint32_t)advert_interval_minutes) * 60 * 1000 + 30000);
    return;
  }
  room_next_local_advert = 0;
}

void MyMesh::updateRoomFloodAdvertTimer() {
  if (room_service_enabled && room_prefs.flood_advert_interval > 0) {
    room_next_flood_advert = futureMillis(((uint32_t)room_prefs.flood_advert_interval) * 60 * 60 * 1000 + 60000);
    return;
  }
  room_next_flood_advert = 0;
}
#endif

void MyMesh::dumpLogFile() {
#if defined(RP2040_PLATFORM)
  File f = _fs->open(PACKET_LOG_FILE, "r");
#else
  File f = _fs->open(PACKET_LOG_FILE);
#endif
  if (f) {
    while (f.available()) {
      int c = f.read();
      if (c < 0) break;
      Serial.print((char)c);
    }
    f.close();
  }
}

void MyMesh::setTxPower(int8_t power_dbm) {
  radio_driver.setTxPower(power_dbm);
}

bool MyMesh::setRxBoostedGain(bool enable) {
  return radio_driver.setRxBoostedGainMode(enable);
}

#if defined(USE_LR2021)
bool MyMesh::configSideDetectors(const uint8_t sideDetSFs[], uint8_t num, float bw) {
  return radio_driver.configSideDetectors(sideDetSFs, num, bw);
}
#endif

void MyMesh::formatNeighborsReply(char *reply) {
  char *dp = reply;

#if MAX_NEIGHBOURS
  // create copy of neighbours list, skipping empty entries so we can sort it separately from main list
  int16_t neighbours_count = 0;
  NeighbourInfo* sorted_neighbours[MAX_NEIGHBOURS];
  for (int i = 0; i < MAX_NEIGHBOURS; i++) {
    auto neighbour = &neighbours[i];
    if (neighbour->heard_timestamp > 0) {
      sorted_neighbours[neighbours_count] = neighbour;
      neighbours_count++;
    }
  }

  // sort neighbours newest to oldest
  std::sort(sorted_neighbours, sorted_neighbours + neighbours_count, [](const NeighbourInfo* a, const NeighbourInfo* b) {
    return a->heard_timestamp > b->heard_timestamp; // desc
  });

  for (int i = 0; i < neighbours_count && dp - reply < 134; i++) {
    NeighbourInfo *neighbour = sorted_neighbours[i];

    // add new line if not first item
    if (i > 0) *dp++ = '\n';

    char hex[10];
    // get 4 bytes of neighbour id as hex
    mesh::Utils::toHex(hex, neighbour->id.pub_key, 4);

    // add next neighbour
    uint32_t secs_ago = getRTCClock()->getCurrentTime() - neighbour->heard_timestamp;
    sprintf(dp, "%s:%d:%d", hex, secs_ago, neighbour->snr);
    while (*dp)
      dp++; // find end of string
  }
#endif
  if (dp == reply) { // no neighbours, need empty response
    strcpy(dp, "-none-");
    dp += 6;
  }
  *dp = 0; // null terminator
}

void MyMesh::removeNeighbor(const uint8_t *pubkey, int key_len) {
#if MAX_NEIGHBOURS
  for (int i = 0; i < MAX_NEIGHBOURS; i++) {
    NeighbourInfo *neighbour = &neighbours[i];
    if (memcmp(neighbour->id.pub_key, pubkey, key_len) == 0) {
      neighbours[i] = NeighbourInfo(); // clear neighbour entry
    }
  }
#endif
}

void MyMesh::startRegionsLoad() {
  temp_map.resetFrom(region_map);   // rebuild regions in a temp instance
  memset(load_stack, 0, sizeof(load_stack));
  load_stack[0] = &temp_map.getWildcard();
  region_load_active = true;
}

bool MyMesh::saveRegions() {
  return region_map.save(_fs);
}

void MyMesh::onDefaultRegionChanged(const RegionEntry* r) {
  if (r) {
    region_map.getTransportKeysFor(*r, &default_scope, 1);
  } else {
    memset(default_scope.key, 0, sizeof(default_scope.key));
  }
}

void MyMesh::formatStatsReply(char *reply) {
  StatsFormatHelper::formatCoreStats(reply, board, *_ms, _err_flags, _mgr);
}

void MyMesh::formatRadioStatsReply(char *reply) {
  StatsFormatHelper::formatRadioStats(reply, _radio, radio_driver, getTotalAirTime(), getReceiveAirTime());
}

void MyMesh::formatPacketStatsReply(char *reply) {
  StatsFormatHelper::formatPacketStats(reply, radio_driver, getNumSentFlood(), getNumSentDirect(),
                                       getNumRecvFlood(), getNumRecvDirect());
}

void MyMesh::saveIdentity(const mesh::LocalIdentity &new_id) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  IdentityStore store(*_fs, "");
#elif defined(ESP32)
  IdentityStore store(*_fs, "/identity");
#elif defined(RP2040_PLATFORM)
  IdentityStore store(*_fs, "/identity");
#else
#error "need to define saveIdentity()"
#endif
  store.save("_main", new_id);
}

void MyMesh::clearStats() {
  radio_driver.resetStats();
  resetStats();
  ((SimpleMeshTables *)getTables())->resetStats();
}


bool MyMesh::handleDiagnosticCommand(char* command, char* reply) {
  if (!command || !reply || strncmp(command, "diag ", 5) != 0) return false;
  char* arg = command + 5;
  if (strcmp(arg, "on") == 0) { diagnostic_live = true; strcpy(reply, "Live diagnostics ON"); }
  else if (strcmp(arg, "off") == 0) { diagnostic_live = false; strcpy(reply, "Live diagnostics OFF"); }
  else if (strncmp(arg, "level ", 6) == 0) {
    int level = atoi(arg + 6);
    if (level < DIAG_LEVEL_ERROR || level > DIAG_LEVEL_TRACE) strcpy(reply, "ERR level must be 0-4");
    else { diagnostic_filter.minimum_level = (uint8_t)level; strcpy(reply, "OK"); }
  } else if (strncmp(arg, "filter ", 7) == 0) {
    strcpy(reply, setDiagnosticSubsystem(arg + 7) ? "OK" : "ERR unknown subsystem");
  } else if (strcmp(arg, "status") == 0 || strcmp(arg, "stats") == 0) {
    snprintf(reply, 160, "live:%s history:%u stream:%u dropped:%lu rx:%lu tx:%lu room_ok:%lu room_fail:%lu storage_fail:%lu",
      diagnostic_live ? "on" : "off", (unsigned)diagnostic_history.size(), (unsigned)diagnostic_events.size(),
      (unsigned long)diagnostic_events.droppedCount(), (unsigned long)diagnostic_counters.rx_packets,
      (unsigned long)diagnostic_counters.tx_packets, (unsigned long)diagnostic_counters.room_posts_committed,
      (unsigned long)diagnostic_counters.room_posts_failed, (unsigned long)diagnostic_counters.storage_failures);
  } else if (strcmp(arg, "history") == 0) {
    DiagnosticEvent event = {};
    for (size_t i = 0; i < diagnostic_history.size(); ++i) {
      if (diagnostic_history.get(i, event)) Serial.printf("[%lu] L%u S%u C%u a=%lu b=%lu\n",
        (unsigned long)event.timestamp_ms, event.level, event.subsystem, event.code,
        (unsigned long)event.arg0, (unsigned long)event.arg1);
    }
    strcpy(reply, "History complete");
  } else if (strcmp(arg, "clear") == 0) {
    diagnostic_events.clear(); diagnostic_history.clear(); diagnostic_counters.reset();
    strcpy(reply, "Diagnostics cleared");
  } else strcpy(reply, "diag: on|off|level 0-4|filter name|status|history|clear");
  return true;
}

void MyMesh::handleCommand(uint32_t sender_timestamp, char *command, char *reply) {
  if (region_load_active) {
    if (StrHelper::isBlank(command)) {  // empty/blank line, signal to terminate 'load' operation
      region_map = temp_map;  // copy over the temp instance as new current map
      region_load_active = false;

      sprintf(reply, "OK - loaded %d regions", region_map.getCount());
    } else {
      char *np = command;
      while (*np == ' ') np++;   // skip indent
      int indent = np - command;

      char *ep = np;
      while (RegionMap::is_name_char(*ep)) ep++;
      if (*ep) { *ep++ = 0; }  // set null terminator for end of name

      while (*ep && *ep != 'F') ep++;  // look for (optional) flags

      if (indent > 0 && indent < 8 && strlen(np) > 0) {
        auto parent = load_stack[indent - 1];
        if (parent) {
          auto old = region_map.findByName(np);
          auto nw = temp_map.putRegion(np, parent->id, old ? old->id : 0);  // carry-over the current ID (if name already exists)
          if (nw) {
            nw->flags = old ? old->flags : (*ep == 'F' ? 0 : REGION_DENY_FLOOD);   // carry-over flags from curr

            load_stack[indent] = nw;  // keep pointers to parent regions, to resolve parent_id's
          }
        }
      }
      reply[0] = 0;
    }
    return;
  }

  while (*command == ' ') command++; // skip leading spaces

  meshcore::remote_admin::stripCompanionPrefix(command, reply);

  // handle ACL related commands
  if (memcmp(command, "setperm ", 8) == 0) {   // format:  setperm {pubkey-hex} {permissions-int8}
    char* hex = &command[8];
    char* sp = strchr(hex, ' ');   // look for separator char
    if (sp == NULL) {
      strcpy(reply, "Err - bad params");
    } else {
      *sp++ = 0;   // replace space with null terminator

      uint8_t pubkey[PUB_KEY_SIZE];
      int hex_len = min(sp - hex, PUB_KEY_SIZE*2);
      if (mesh::Utils::fromHex(pubkey, hex_len / 2, hex)) {
        uint8_t perms = atoi(sp);
        if (acl.applyPermissions(self_id, pubkey, hex_len / 2, perms)) {
          dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);   // trigger acl.save()
          strcpy(reply, "OK");
        } else {
          strcpy(reply, "Err - invalid params");
        }
      } else {
        strcpy(reply, "Err - bad pubkey");
      }
    }
  } else if (sender_timestamp == 0 && strcmp(command, "get acl") == 0) {
    Serial.println("ACL:");
    for (int i = 0; i < acl.getNumClients(); i++) {
      auto c = acl.getClientByIdx(i);
      if (c->permissions == 0) continue;  // skip deleted (or guest) entries

      Serial.printf("%02X ", c->permissions);
      mesh::Utils::printHex(Serial, c->id.pub_key, PUB_KEY_SIZE);
      Serial.printf("\n");
    }
    reply[0] = 0;
#if defined(ROOM_EXTRA_FS)
  } else if (strncmp(command, "room.format", 11) == 0 && (command[11] == 0 || command[11] == ' ')) {
    if (meshcore::remote_admin::isRemoteCommandTimestampValid(sender_timestamp)) {
      strcpy(reply, "Error: command is available only through local USB serial");
    } else if (strcmp(command, "room.format confirm") != 0) {
      strcpy(reply, "Usage: room.format confirm (formats Room ExtraFS only; reboot required)");
    } else if (!room_format_callback) {
      strcpy(reply, "ERR Room ExtraFS formatter unavailable");
    } else if (room_format_callback()) {
      room_service_enabled = false;
      room_prefs_ready = false;
      strcpy(reply, "OK - Room ExtraFS formatted; reboot to enable Room service");
    } else {
      strcpy(reply, "ERR Room ExtraFS format failed");
    }
  } else if (strncmp(command, "room.post", 9) == 0 && (command[9] == 0 || command[9] == ' ')) {
    if (meshcore::remote_admin::isRemoteCommandTimestampValid(sender_timestamp)) {
      strcpy(reply, "Error : Please set on the Room Server");
    } else if (!room_service_enabled) {
      strcpy(reply, "ERR Room service disabled");
    } else {
      char* msg = command + 9;
      while (*msg == ' ') msg++;
      if (!*msg) {
        strcpy(reply, "ERR empty message");
      } else {
        RoomPostQueueEntry<PUB_KEY_SIZE, ROOM_MAX_POST_TEXT_LEN + 1> pending = {};
        memcpy(pending.author, room_id.pub_key, PUB_KEY_SIZE);
        pending.timestamp = getRTCClock()->getCurrentTimeUnique();
        pending.path_hash_size = 1;
        pending.local = 1;
        StrHelper::strncpy(pending.text, msg, ROOM_MAX_POST_TEXT_LEN);
        if (room_pending_posts.push(pending) == ROOM_POST_QUEUE_REJECTED) {
          strcpy(reply, "ERR Room post queue full");
        } else {
          strcpy(reply, "Queued");
        }
      }
    }
  } else if (strncmp(command, "set allow.read.only ", 20) == 0 || strcmp(command, "get allow.read.only") == 0) {
    strcpy(reply, "Error : Please set on the Room Server");
#endif
  } else if (memcmp(command, "discover.neighbors", 18) == 0) {
    const char* sub = command + 18;
    while (*sub == ' ') sub++;
    if (*sub != 0) {
      strcpy(reply, "Err - discover.neighbors has no options");
    } else {
      sendNodeDiscoverReq();
      strcpy(reply, "OK - Discover sent");
    }
  } else{
    if (memcmp(command, "clkreboot", 9) == 0) {
      clearClockFloor();
    } else if (memcmp(command, "reboot", 6) == 0) {
      persistClockFloor(getRTCClock()->getCurrentTime(), true);
    }
    _cli.handleCommand(sender_timestamp, command, reply);  // common CLI commands
    const uint32_t now = getRTCClock()->getCurrentTime();
    if (now > rtc_floor_saved) persistClockFloor(now);
  }
}

#if defined(RESOURCE_AUDIT)
void MyMesh::printResourceRuntimeStats() {
  StaticPoolPacketManager* manager = static_cast<StaticPoolPacketManager*>(_mgr);
  Serial.print("RESOURCE_RUNTIME uptime_ms=");
  Serial.print(millis());
  Serial.print(" free_packets=");
  Serial.print(manager->getFreeCount());
  Serial.print(" peak_packets_in_use=");
  Serial.print(manager->getAuditPeakInUse());
  Serial.print(" tx_queue_current=");
  Serial.print(manager->getOutboundTotal());
  Serial.print(" tx_queue_peak=");
  Serial.print(manager->getAuditPeakOutbound());
  Serial.print(" rx_queue_peak=");
  Serial.print(manager->getAuditPeakInbound());
#if defined(NRF52_PLATFORM)
  Serial.print(" dispatcher_gap_max_us=");
  Serial.print(resource_max_dispatch_gap_us);
  Serial.print(" room_loop_max_us=");
  Serial.print(resource_max_room_loop_us);
  Serial.print(" room_storage_max_us=");
  Serial.print(resource_max_room_storage_us);
  // Collect all task high-water marks. The loop, BLE event and deferred
  // callback handlers run on separate FreeRTOS stacks; measuring only NULL
  // here would miss BLE/callback stack pressure.
  const UBaseType_t task_count = uxTaskGetNumberOfTasks();
  const UBaseType_t task_status_count = task_count <= RESOURCE_MAX_TASKS
    ? uxTaskGetSystemState(resource_task_status, RESOURCE_MAX_TASKS, NULL)
    : 0;
  uint32_t ble_stack_min_free_bytes = 0;
  uint32_t callback_stack_min_free_bytes = 0;
  uint32_t soc_stack_min_free_bytes = 0;
  bool ble_stack_found = false;
  bool callback_stack_found = false;
  bool soc_stack_found = false;
  for (UBaseType_t i = 0; i < task_status_count; ++i) {
    const uint32_t free_bytes =
      static_cast<uint32_t>(resource_task_status[i].usStackHighWaterMark) * sizeof(StackType_t);
    const char* task_name = resource_task_status[i].pcTaskName;
    if (strcmp(task_name, "BLE") == 0) {
      ble_stack_min_free_bytes = free_bytes;
      ble_stack_found = true;
    } else if (strcmp(task_name, "Callback") == 0) {
      callback_stack_min_free_bytes = free_bytes;
      callback_stack_found = true;
    } else if (strcmp(task_name, "SOC") == 0) {
      soc_stack_min_free_bytes = free_bytes;
      soc_stack_found = true;
    }
  }
  Serial.print(" task_count=");
  Serial.print(task_count);
  Serial.print(" task_status_count=");
  Serial.print(task_status_count);
  Serial.print(" loop_stack_min_free_bytes=");
  Serial.print(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t));
  Serial.print(" ble_stack_min_free_bytes=");
  if (ble_stack_found) Serial.print(ble_stack_min_free_bytes); else Serial.print("na");
  Serial.print(" callback_stack_min_free_bytes=");
  if (callback_stack_found) Serial.print(callback_stack_min_free_bytes); else Serial.print("na");
  Serial.print(" soc_stack_min_free_bytes=");
  if (soc_stack_found) Serial.print(soc_stack_min_free_bytes); else Serial.print("na");
  // heap_3 wraps newlib allocation with scheduler suspension. Take the
  // mallinfo snapshot under the same protection so another task cannot mutate
  // allocator metadata while the aggregate counters are being read.
  vTaskSuspendAll();
  struct mallinfo heap_info = mallinfo();
  xTaskResumeAll();
  Serial.print(" heap_arena_bytes=");
  Serial.print(heap_info.arena);
  Serial.print(" heap_used_bytes=");
  Serial.print(heap_info.uordblks);
  Serial.print(" heap_free_total_bytes=");
  Serial.println(heap_info.fordblks);
#else
  Serial.println();
#endif
}
#endif

void MyMesh::loop() {
#ifdef WITH_BRIDGE
  bridge.loop();
#endif

#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
  const uint32_t dispatch_start_us = micros();
  if (resource_last_dispatch_us != 0) {
    resourceUpdateMax(resource_max_dispatch_gap_us, dispatch_start_us - resource_last_dispatch_us);
  }
  resource_last_dispatch_us = dispatch_start_us;
#endif
  mesh::Mesh::loop();
#if defined(ROOM_EXTRA_FS)
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
  const uint32_t room_loop_start_us = micros();
#endif
  roomLoop();
#if defined(RESOURCE_AUDIT) && defined(NRF52_PLATFORM)
  resourceUpdateMax(resource_max_room_loop_us, micros() - room_loop_start_us);
#endif
#endif

  if (next_flood_advert && millisHasNowPassed(next_flood_advert)) {
    mesh::Packet *pkt = createSelfAdvert();
    uint32_t delay_millis = 0;
    if (pkt) sendFloodScoped(default_scope, pkt, delay_millis, _prefs.path_hash_mode + 1);

    updateFloodAdvertTimer(); // schedule next flood advert
    updateAdvertTimer();      // also schedule local advert (so they don't overlap)
  } else if (next_local_advert && millisHasNowPassed(next_local_advert)) {
    mesh::Packet *pkt = createSelfAdvert();
    if (pkt) sendZeroHop(pkt);

    updateAdvertTimer(); // schedule next local advert
  }

#if defined(ROOM_EXTRA_FS)
  if (room_service_enabled && room_next_flood_advert && millisHasNowPassed(room_next_flood_advert)) {
    mesh::Packet* pkt = createRoomAdvert();
    if (pkt) sendRoomFloodScoped(default_scope, pkt, 0, _prefs.path_hash_mode + 1);
    updateRoomFloodAdvertTimer();
    updateRoomAdvertTimer();
  } else if (room_next_local_advert && millisHasNowPassed(room_next_local_advert)) {
    mesh::Packet* pkt = createRoomAdvert();
    if (pkt) sendRoomZeroHopPriority(pkt, 0, ROOM_TX_PRIORITY);
    updateRoomAdvertTimer();
  }
#endif

  if (set_radio_at && millisHasNowPassed(set_radio_at)) { // apply pending (temporary) radio params
    set_radio_at = 0;                                     // clear timer
    radio_driver.setParams(pending_freq, pending_bw, pending_sf, pending_cr);
    MESH_DEBUG_PRINTLN("Temp radio params");
  }

  if (revert_radio_at && millisHasNowPassed(revert_radio_at)) { // revert radio params to orig
    revert_radio_at = 0;                                        // clear timer
    radio_driver.setParams(_prefs.freq, _prefs.bw, _prefs.sf, _prefs.cr);
    MESH_DEBUG_PRINTLN("Radio params restored");
  }

  uint32_t curr = getRTCClock()->getCurrentTime();
  if (curr >= last_read_time + SENSOR_READ_INTERVAL_SECS) {
    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
    // query other sensors -- target specific
    sensors.querySensors(0xFF, telemetry);  // allow all telemetry permissions
  	// This MCU temperature will be overridden by external sensors (if any)
    float temperature = board.getMCUTemperature();
    if (!isnan(temperature)) {   // Supported boards with built-in temperature sensor. ESP32-C3 may return NAN
      telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature);    // Built-in MCU Temperature
    }

    // compare with previous telemetry, check if any deltas are greater than subscriber minimums
    for (int i = 0; i < acl.getNumClients(); i++) {
      auto c = acl.getClientByIdx(i);
      if (c->permissions == 0 || c->extra.sensor.scope_region_id == 0 || c->extra.sensor.min_deltas_len == 0) continue;  // skip deleted entries, or Not subscribed to deltas
      RegionEntry* r = region_map.findById(c->extra.sensor.scope_region_id);
      if (r == NULL) continue;   // unknown region scope
      if (curr > c->extra.sensor.expiry_timestamp) continue;  // subscription now expired
      if (telemHasChanged(c)) {
        TransportKey scope;
        if (region_map.getTransportKeysFor(*r, &scope, 1) > 0) {
          uint8_t tlen = telemetry.getSize();
          memcpy(reply_data, &c->extra.sensor.push_tag, 4);
          uint32_t timestamp = getRTCClock()->getCurrentTimeUnique();
          memcpy(&reply_data[4], &timestamp, 4);
          memcpy(&reply_data[8], telemetry.getBuffer(), tlen);

          mesh::Packet* reply = createDatagram(PAYLOAD_TYPE_RESPONSE, c->id, c->shared_secret, reply_data, 8 + tlen);
          if (reply) {
            if (c->out_path_len != OUT_PATH_UNKNOWN) {  // we have an out_path, so send DIRECT
              sendDirect(reply, c->out_path, c->out_path_len, 0);
            } else {
              sendFloodScoped(scope, reply, 0, _prefs.path_hash_mode + 1);
            }
          }
        }
      }
    }

    last_read_time = curr;
  }

  // is pending dirty contacts write needed?
  if (dirty_contacts_expiry && millisHasNowPassed(dirty_contacts_expiry)) {
    acl.save(_fs);
    dirty_contacts_expiry = 0;
  }

  // update uptime
  uint32_t now = millis();
  uptime_millis += now - last_millis;
  last_millis = now;
}

// To check if there is pending work
bool MyMesh::hasPendingWork() const {
#if defined(WITH_BRIDGE)
  if (bridge.isRunning()) return true;  // bridge needs WiFi radio, can't sleep
#endif
  return _mgr->getOutboundTotal() > 0
#if defined(ROOM_EXTRA_FS)
         || (room_service_enabled &&
             (!room_pending_posts.empty() ||
              (room_next_push && millisHasNowPassed(room_next_push)) ||
              (room_dirty_contacts_expiry && millisHasNowPassed(room_dirty_contacts_expiry))))
#endif
      ;
}
