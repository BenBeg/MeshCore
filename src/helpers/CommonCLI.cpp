#include <Arduino.h>
#include "CommonCLI.h"
#include "helpers/RemoteAdminCore.h"
#include "TxtDataHelpers.h"
#include "AdvertDataHelpers.h"
#include "TxtDataHelpers.h"
#include <RTClib.h>

#ifndef BRIDGE_MAX_BAUD
#define BRIDGE_MAX_BAUD 115200
#endif

// Believe it or not, this std C function is busted on some platforms!
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

static bool isValidName(const char *n) {
  while (*n) {
    if (*n == '[' || *n == ']' || *n == '\\' || *n == ':' || *n == ',' || *n == '?' || *n == '*') return false;
    n++;
  }
  return true;
}

static File openPrefsRead(FILESYSTEM* fs, const char* path) {
#if defined(RP2040_PLATFORM)
  return fs->open(path, "r");
#else
  return fs->open(path);
#endif
}

void CommonCLI::loadPrefs(FILESYSTEM* fs) {
  if (!fs) return;

  if (fs->exists("/prefs.json")) {
#if defined(RP2040_PLATFORM)
    File file = fs->open("/prefs.json", "r");
#else
    File file = fs->open("/prefs.json");
#endif
    if (file) {
      _prefs->loadSerial(file);
      file.close();
    }
  } else if (fs->exists("/com_prefs")) {
    NodePrefs legacy;
    if (loadPrefsInt(fs, "/com_prefs", legacy)) {
      _prefs->copyValuesFrom(legacy);
      (void)savePrefs(fs);  // migrate the legacy binary file to the normal JSON file
    }
  }
}

bool CommonCLI::loadPrefsInt(FILESYSTEM* fs, const char* filename, NodePrefs& target) {
  File file = openPrefsRead(fs, filename);
  if (!file) return false;
  if (file.size() < 295) {
    file.close();
    return false;
  }

  uint8_t pad[8];
  bool ok = true;
  auto readExact = [&](void* dest, size_t len) {
    if (!ok) return false;
    size_t total = 0;
    while (total < len) {
      int count = file.read((uint8_t*)dest + total, len - total);
      if (count <= 0) {
        ok = false;
        return false;
      }
      total += (size_t)count;
    }
    return true;
  };

  // Legacy binary layout (295 bytes). Read into a staged NodePrefs object and
  // reject any short read before publishing or migrating the old file.
  readExact(&target.airtime_factor, sizeof(target.airtime_factor));       // 0
  readExact(target.node_name, sizeof(target.node_name));                  // 4
  readExact(pad, 4);                                                       // 36
  readExact(&target.node_lat, sizeof(target.node_lat));                   // 40
  readExact(&target.node_lon, sizeof(target.node_lon));                   // 48
  readExact(target.password, sizeof(target.password));                    // 56
  readExact(&target.freq, sizeof(target.freq));                           // 72
  readExact(&target.tx_power_dbm, sizeof(target.tx_power_dbm));            // 76
  readExact(&target.disable_fwd, sizeof(target.disable_fwd));             // 77
  readExact(&target.advert_interval, sizeof(target.advert_interval));     // 78
  readExact(pad, 1);                                                       // 79
  readExact(&target.rx_delay_base, sizeof(target.rx_delay_base));         // 80
  readExact(&target.tx_delay_factor, sizeof(target.tx_delay_factor));     // 84
  readExact(target.guest_password, sizeof(target.guest_password));        // 88
  readExact(&target.direct_tx_delay_factor, sizeof(target.direct_tx_delay_factor)); // 104
  readExact(pad, 4);                                                       // 108
  readExact(&target.sf, sizeof(target.sf));                               // 112
  readExact(&target.cr, sizeof(target.cr));                               // 113
  readExact(&target.allow_read_only, sizeof(target.allow_read_only));     // 114
  readExact(&target.multi_acks, sizeof(target.multi_acks));               // 115
  readExact(&target.bw, sizeof(target.bw));                               // 116
  readExact(&target.agc_reset_interval, sizeof(target.agc_reset_interval)); // 120
  readExact(&target.path_hash_mode, sizeof(target.path_hash_mode));       // 121
  readExact(&target.loop_detect, sizeof(target.loop_detect));             // 122
  readExact(pad, 1);                                                       // 123
  readExact(&target.flood_max, sizeof(target.flood_max));                 // 124
  readExact(&target.flood_advert_interval, sizeof(target.flood_advert_interval)); // 125
  readExact(&target.interference_threshold, sizeof(target.interference_threshold)); // 126
  readExact(&target.bridge_enabled, sizeof(target.bridge_enabled));       // 127
  readExact(&target.bridge_delay, sizeof(target.bridge_delay));           // 128
  readExact(&target.bridge_pkt_src, sizeof(target.bridge_pkt_src));       // 130
  readExact(&target.bridge_baud, sizeof(target.bridge_baud));             // 131
  readExact(&target.bridge_channel, sizeof(target.bridge_channel));       // 135
  readExact(target.bridge_secret, sizeof(target.bridge_secret));          // 136
  readExact(&target.powersaving_enabled, sizeof(target.powersaving_enabled)); // 152
  readExact(pad, 3);                                                       // 153
  readExact(&target.gps_enabled, sizeof(target.gps_enabled));             // 156
  readExact(&target.gps_interval, sizeof(target.gps_interval));           // 157
  readExact(&target.advert_loc_policy, sizeof(target.advert_loc_policy)); // 161
  readExact(&target.discovery_mod_timestamp, sizeof(target.discovery_mod_timestamp)); // 162
  readExact(&target.adc_multiplier, sizeof(target.adc_multiplier));       // 166
  readExact(target.owner_info, sizeof(target.owner_info));                // 170
  readExact(&target.rx_boosted_gain, sizeof(target.rx_boosted_gain));     // 290
  readExact(&target.flood_max_unscoped, sizeof(target.flood_max_unscoped)); // 291
  readExact(&target.flood_max_advert, sizeof(target.flood_max_advert));   // 292
  readExact(&target.radio_fem_rxgain, sizeof(target.radio_fem_rxgain));   // 293
  readExact(&target.cad_enabled, sizeof(target.cad_enabled));             // 294
  file.close();
  if (!ok) return false;

  // Enforce termination for fixed-width legacy string fields before exposing
  // them to CLI formatting or C-string comparisons.
  target.node_name[sizeof(target.node_name) - 1] = 0;
  target.password[sizeof(target.password) - 1] = 0;
  target.guest_password[sizeof(target.guest_password) - 1] = 0;
  target.bridge_secret[sizeof(target.bridge_secret) - 1] = 0;
  target.owner_info[sizeof(target.owner_info) - 1] = 0;

  // Sanitize legacy values only after the complete record has been read.
  target.rx_delay_base = constrain(target.rx_delay_base, 0, 20.0f);
  target.tx_delay_factor = constrain(target.tx_delay_factor, 0, 2.0f);
  target.direct_tx_delay_factor = constrain(target.direct_tx_delay_factor, 0, 2.0f);
  target.airtime_factor = constrain(target.airtime_factor, 0, 9.0f);
  target.freq = constrain(target.freq, 150.0f, 2500.0f);
  target.bw = constrain(target.bw, 7.8f, 500.0f);
  target.sf = constrain(target.sf, 5, 12);
  target.cr = constrain(target.cr, 5, 8);
  target.tx_power_dbm = constrain(target.tx_power_dbm, -9, 30);
  target.multi_acks = constrain(target.multi_acks, 0, 1);
  target.adc_multiplier = constrain(target.adc_multiplier, 0.0f, 10.0f);
  target.path_hash_mode = constrain(target.path_hash_mode, 0, 2);
  target.bridge_enabled = constrain(target.bridge_enabled, 0, 1);
  target.bridge_delay = constrain(target.bridge_delay, 0, 10000);
  target.bridge_pkt_src = constrain(target.bridge_pkt_src, 0, 1);
  target.bridge_baud = constrain(target.bridge_baud, 9600, BRIDGE_MAX_BAUD);
  target.bridge_channel = constrain(target.bridge_channel, 0, 14);
  target.powersaving_enabled = constrain(target.powersaving_enabled, 0, 1);
  target.gps_enabled = constrain(target.gps_enabled, 0, 1);
  target.advert_loc_policy = constrain(target.advert_loc_policy, 0, 2);
  target.rx_boosted_gain = constrain(target.rx_boosted_gain, 0, 1);
  target.radio_fem_rxgain = constrain(target.radio_fem_rxgain, 0, 1);
  target.radio_fem_txgain = constrain(target.radio_fem_txgain, 0, 1);
  target.cad_enabled = constrain(target.cad_enabled, 0, 1);
  return true;
}

bool CommonCLI::savePrefs(FILESYSTEM* fs) {
  if (!fs) return false;
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  fs->remove("/prefs.json");
  File file = fs->open("/prefs.json", FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  File file = fs->open("/prefs.json", "w");
#else
  File file = fs->open("/prefs.json", "w", true);
#endif
  if (!file) return false;

  bool success = _prefs->saveSerial(file);
  file.close();
  return success;
}

#define MIN_LOCAL_ADVERT_INTERVAL   60

bool CommonCLI::savePrefsNow() {
  if (!_callbacks->savePrefs()) return false;
  _prefs->clearDirty();
  return true;
}

void CommonCLI::savePrefs() {
  (void)savePrefsNow();
}

uint8_t CommonCLI::buildAdvertData(uint8_t node_type, uint8_t* app_data) {
  if (_prefs->advert_loc_policy == ADVERT_LOC_NONE) {
    AdvertDataBuilder builder(node_type, _prefs->node_name);
    return builder.encodeTo(app_data);
  } else if (_prefs->advert_loc_policy == ADVERT_LOC_SHARE) {
    AdvertDataBuilder builder(node_type, _prefs->node_name, _sensors->node_lat, _sensors->node_lon);
    return builder.encodeTo(app_data);
  } else {
    AdvertDataBuilder builder(node_type, _prefs->node_name, _prefs->node_lat, _prefs->node_lon);
    return builder.encodeTo(app_data);
  }
}

void CommonCLI::handleCommand(uint32_t sender_timestamp, char* command, char* reply) {
    if (sender_timestamp != 0 && meshcore::remote_admin::isLocalConsoleOnlyCommand(command)) {
      strcpy(reply, "Error: command is available only through local USB serial");
      return;
    }
    if (_prefs->getRadioPrefs()->handleCommand(command, sender_timestamp, reply)) {   // is a radio CLI command?
      if (_prefs->getRadioPrefs()->isDirty()) { savePrefs(); }
      return;
    }
    // hook for variant-specific CLI processing
    if (_board->handleCommand(command, sender_timestamp, reply)) {
      if (_prefs->isDirty()) { savePrefs(); }
      return;
    }

    if (memcmp(command, "poweroff", 8) == 0 || memcmp(command, "shutdown", 8) == 0) {
      _board->powerOff();  // doesn't return
    } else if (memcmp(command, "reboot", 6) == 0) {
      _board->reboot();  // doesn't return
    } else if (memcmp(command, "clkreboot", 9) == 0) {
      // Reset clock
      getRTCClock()->setCurrentTime(1715770351);  // 15 May 2024, 8:50pm
      _board->reboot();  // doesn't return
     } else if (memcmp(command, "advert.zerohop", 14) == 0 && (command[14] == 0 || command[14] == ' ')) {
      // send zerohop advert
      _callbacks->sendSelfAdvertisement(1500, false);  // longer delay, give CLI response time to be sent first
      strcpy(reply, "OK - zerohop advert sent");
    } else if (memcmp(command, "advert", 6) == 0) {
      // send flood advert
      _callbacks->sendSelfAdvertisement(1500, true);  // longer delay, give CLI response time to be sent first
      strcpy(reply, "OK - Advert sent");
    } else if (memcmp(command, "clock sync", 10) == 0) {
      uint32_t curr = getRTCClock()->getCurrentTime();
      if (sender_timestamp > curr) {
        getRTCClock()->setCurrentTime(sender_timestamp + 1);
        CommonGpsPrefs::onClockSetManually(*_sensors);
        uint32_t now = getRTCClock()->getCurrentTime();
        DateTime dt = DateTime(now);
        sprintf(reply, "OK - clock set: %02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
      } else {
        strcpy(reply, "ERR: clock cannot go backwards");
      }
    } else if (memcmp(command, "start ota", 9) == 0) {
      if (!_board->startOTAUpdate(_prefs->node_name, reply)) {
        strcpy(reply, "Error");
      }
    } else if (memcmp(command, "clock", 5) == 0) {
      uint32_t now = getRTCClock()->getCurrentTime();
      DateTime dt = DateTime(now);
      sprintf(reply, "%02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
    } else if (memcmp(command, "time ", 5) == 0) {  // set time (to epoch seconds)
      uint32_t secs = _atoi(&command[5]);
      uint32_t curr = getRTCClock()->getCurrentTime();
      if (secs > curr) {
        getRTCClock()->setCurrentTime(secs);
        CommonGpsPrefs::onClockSetManually(*_sensors);
        uint32_t now = getRTCClock()->getCurrentTime();
        DateTime dt = DateTime(now);
        sprintf(reply, "OK - clock set: %02d:%02d - %d/%d/%d UTC", dt.hour(), dt.minute(), dt.day(), dt.month(), dt.year());
      } else {
        strcpy(reply, "(ERR: clock cannot go backwards)");
      }
    } else if (memcmp(command, "neighbors", 9) == 0) {
      _callbacks->formatNeighborsReply(reply);
    } else if (memcmp(command, "neighbor.remove ", 16) == 0) {
      const char* hex = &command[16];
      uint8_t pubkey[PUB_KEY_SIZE];
      int hex_len = min((int)strlen(hex), PUB_KEY_SIZE*2);
      int pubkey_len = hex_len / 2;
      if (mesh::Utils::fromHex(pubkey, pubkey_len, hex)) {
        _callbacks->removeNeighbor(pubkey, pubkey_len);
        strcpy(reply, "OK");
      } else {
        strcpy(reply, "ERR: bad pubkey");
      }
    } else if (memcmp(command, "tempradio ", 10) == 0) {
      strcpy(tmp, &command[10]);
      const char *parts[5];
      int num = mesh::Utils::parseTextParts(tmp, parts, 5);
      float freq  = num > 0 ? strtof(parts[0], nullptr) : 0.0f;
      float bw    = num > 1 ? strtof(parts[1], nullptr) : 0.0f;
      uint8_t sf  = num > 2 ? atoi(parts[2]) : 0;
      uint8_t cr  = num > 3 ? atoi(parts[3]) : 0;
      int temp_timeout_mins  = num > 4 ? atoi(parts[4]) : 0;
      if (freq >= 150.0f && freq <= 2500.0f && sf >= 5 && sf <= 12 && cr >= 5 && cr <= 8 && bw >= 7.0f && bw <= 500.0f && temp_timeout_mins > 0) {
        _callbacks->applyTempRadioParams(freq, bw, sf, cr, temp_timeout_mins);
        sprintf(reply, "OK - temp params for %d mins", temp_timeout_mins);
      } else {
        strcpy(reply, "Error, invalid params");
      }
    } else if (memcmp(command, "password ", 9) == 0) {
      // Change the administrator password without ever returning credential material.
      const char* value = &command[9];
      bool valid = meshcore::remote_admin::isValidPassword(value, sizeof(_prefs->password));
      if (!valid) {
        strcpy(reply, "Error: password must be 1-15 printable non-space ASCII characters");
      } else if (strcmp(value, _prefs->guest_password) == 0 ||
                 (_prefs->ro_password[0] && strcmp(value, _prefs->ro_password) == 0)) {
        strcpy(reply, "Error, must differ from guest and ro passwords");
      } else {
        char previous[sizeof(_prefs->password)];
        memcpy(previous, _prefs->password, sizeof(previous));
        memset(_prefs->password, 0, sizeof(_prefs->password));
        memcpy(_prefs->password, value, strlen(value));
        if (savePrefsNow()) {
          strcpy(reply, "Administrator password saved");
        } else {
          memcpy(_prefs->password, previous, sizeof(previous));
          strcpy(reply, "Error: could not save preferences; previous password retained");
        }
      }
    } else if (memcmp(command, "clear stats", 11) == 0) {
      _callbacks->clearStats();
      strcpy(reply, "(OK - stats reset)");
    } else if (memcmp(command, "get ", 4) == 0) {
      handleGetCmd(sender_timestamp, command, reply);
    } else if (memcmp(command, "set ", 4) == 0) {
      handleSetCmd(sender_timestamp, command, reply);
    } else if (sender_timestamp == 0 && strcmp(command, "erase") == 0) {
      bool s = _callbacks->formatFileSystem();
      sprintf(reply, "File system erase: %s", s ? "OK" : "Err");
    } else if (memcmp(command, "ver", 3) == 0) {
      sprintf(reply, "%s (Build: %s)", _callbacks->getFirmwareVer(), _callbacks->getBuildDate());
    } else if (memcmp(command, "board", 5) == 0) {
      sprintf(reply, "%s", _board->getManufacturerName());
    } else if (strcmp(command, "power") == 0) {
      const char* usb_state = _board->hasUsbPowerDetect()
                                  ? (_board->isUsbPowered() ? "yes" : "no")
                                  : "n/a";
      const char* solar_state = _board->hasSolarChargerDetect()
                                    ? (_board->isSolarChargerActive() ? "yes" : "no")
                                    : "n/a";
      snprintf(reply, 160, "batt:%u mV usb:%s solar_chg:%s ext:%s charger:%s",
              (unsigned)_board->getBattMilliVolts(),
              usb_state,
              solar_state,
              _board->isExternalPowered() ? "yes" : "no",
              _board->isChargerActive() ? "yes" : "no");
    } else if (memcmp(command, "sensor get ", 11) == 0) {
      const char* key = command + 11;
      const char* val = _sensors->getSettingByKey(key);
      if (val != NULL) {
        sprintf(reply, "> %s", val);
      } else {
        strcpy(reply, "null");
      }
    } else if (memcmp(command, "sensor set ", 11) == 0) {
      strcpy(tmp, &command[11]);
      const char *parts[2];
      int num = mesh::Utils::parseTextParts(tmp, parts, 2, ' ');
      const char *key = (num > 0) ? parts[0] : "";
      const char *value = (num > 1) ? parts[1] : "null";
      if (_sensors->setSettingValue(key, value)) {
        strcpy(reply, "ok");
      } else {
        strcpy(reply, "can't find custom var");
      }
    } else if (memcmp(command, "sensor list", 11) == 0) {
      char* dp = reply;
      int start = 0;
      int end = _sensors->getNumSettings();
      if (strlen(command) > 11) {
        start = _atoi(command+12);
      }
      if (start >= end) {
        strcpy(reply, "no custom var");
      } else {
        const int reply_max = 160;    // callers pass a 160-byte reply buffer
        const int next_reserve = 16;  // room for "... next:NNN"
        sprintf(dp, "%d vars\n", end);
        dp = strchr(dp, 0);
        int i;
        for (i = start; i < end; i++) {
          const char* name = _sensors->getSettingName(i);
          const char* value = _sensors->getSettingValue(i);
          if (name == NULL) name = "?";
          if (value == NULL) value = "";
          int room = reply_max - next_reserve - (int)(dp - reply);
          int need = snprintf(NULL, 0, "%s=%s\n", name, value);
          if (need >= room && i > start) break;   // continue on the next page
          snprintf(dp, room, "%s=%s\n", name, value);   // a single oversized entry is truncated
          dp = strchr(dp, 0);
          if (need >= room) { i++; break; }
        }
        if (i < end) {
          snprintf(dp, reply_max - (int)(dp - reply), "... next:%d", i);
        } else if (dp > reply && *(dp-1) == '\n') {
          *(dp-1) = 0; // remove last CR
        }
      }
    } else if (_prefs->getGpsPrefs()->handleCommand(command, *_sensors, reply)) {
      if (_prefs->getGpsPrefs()->isDirty()) savePrefs();
    } else if (memcmp(command, "region", 6) == 0) {
      handleRegionCmd(command, reply);
#if ENV_INCLUDE_GPS == 1
    } else if (memcmp(command, "gps setloc", 10) == 0) {
      _prefs->node_lat = _sensors->node_lat;
      _prefs->node_lon = _sensors->node_lon;
      _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
      savePrefs();
      strcpy(reply, "OK");
    } else if (memcmp(command, "gps advert", 10) == 0) {
      if (strlen(command) == 10) {
        switch (_prefs->advert_loc_policy) {
          case ADVERT_LOC_NONE:
            strcpy(reply, "> none");
            break;
          case ADVERT_LOC_PREFS:
            strcpy(reply, "> prefs");
            break;
          case ADVERT_LOC_SHARE:
            strcpy(reply, "> share");
            break;
          default:
            strcpy(reply, "Error, invalid policy");
        }
      } else if (memcmp(command+11, "none", 4) == 0) {
        _prefs->advert_loc_policy = ADVERT_LOC_NONE;
        savePrefs();
        strcpy(reply, "OK");
      } else if (memcmp(command+11, "share", 5) == 0) {
        _prefs->advert_loc_policy = ADVERT_LOC_SHARE;
        savePrefs();
        strcpy(reply, "OK");
      } else if (memcmp(command+11, "prefs", 5) == 0) {
        _prefs->advert_loc_policy = ADVERT_LOC_PREFS;
        savePrefs();
        strcpy(reply, "OK");
      } else {
        strcpy(reply, "Error, invalid policy");
      }
#endif
    } else if (strcmp(command, "powersaving") == 0) {
      strcpy(reply, _prefs->powersaving_enabled ? "on" : "off");
    } else if (strncmp(command, "powersaving ", 12) == 0) {
      uint8_t parsed = 0;
      if (!meshcore::remote_admin::parseOnOff(&command[12], parsed)) {
        strcpy(reply, "Error: use on or off");
      } else if (parsed) {
#if defined(NRF52_PLATFORM) || (defined(ESP32) && !defined(WITH_BRIDGE))
        uint8_t previous = _prefs->powersaving_enabled;
        _prefs->powersaving_enabled = 1;
        if (savePrefsNow()) {
#if defined(NRF52_PLATFORM)
          strcpy(reply, "on - Immediate effect");
#else
          strcpy(reply, "on - After 2 minutes");
#endif
        } else {
          _prefs->powersaving_enabled = previous;
          strcpy(reply, "Error: could not save preferences; previous value retained");
        }
#elif defined(WITH_BRIDGE)
        strcpy(reply, "Bridge not supported");
#else
        strcpy(reply, "Board not supported");
#endif
      } else {
        uint8_t previous = _prefs->powersaving_enabled;
        _prefs->powersaving_enabled = 0;
        if (savePrefsNow()) {
          strcpy(reply, "off");
        } else {
          _prefs->powersaving_enabled = previous;
          strcpy(reply, "Error: could not save preferences; previous value retained");
        }
      }
    } else if (memcmp(command, "log start", 9) == 0) {
      _callbacks->setLoggingOn(true);
      strcpy(reply, "   logging on");
    } else if (memcmp(command, "log stop", 8) == 0) {
      _callbacks->setLoggingOn(false);
      strcpy(reply, "   logging off");
    } else if (memcmp(command, "log erase", 9) == 0) {
      _callbacks->eraseLogFile();
      strcpy(reply, "   log erased");
    } else if (sender_timestamp == 0 && memcmp(command, "log", 3) == 0) {
      _callbacks->dumpLogFile();
      strcpy(reply, "   EOF");
    } else if (sender_timestamp == 0 && memcmp(command, "stats-packets", 13) == 0 && (command[13] == 0 || command[13] == ' ')) {
      _callbacks->formatPacketStatsReply(reply);
    } else if (sender_timestamp == 0 && memcmp(command, "stats-radio", 11) == 0 && (command[11] == 0 || command[11] == ' ')) {
      _callbacks->formatRadioStatsReply(reply);
    } else if (sender_timestamp == 0 && memcmp(command, "stats-core", 10) == 0 && (command[10] == 0 || command[10] == ' ')) {
      _callbacks->formatStatsReply(reply);
    } else {
      strcpy(reply, "Unknown command");
    }
}

void CommonCLI::handleSetCmd(uint32_t sender_timestamp, char* command, char* reply) {
  const char* config = &command[4];

  if (memcmp(config, "allow.read.only ", 16) == 0) {
    uint8_t parsed = 0;
    if (!meshcore::remote_admin::parseOnOff(&config[16], parsed)) {
      strcpy(reply, "Error: use on or off");
    } else {
      uint8_t previous = _prefs->allow_read_only;
      _prefs->allow_read_only = parsed;
      if (savePrefsNow()) strcpy(reply, "OK");
      else {
        _prefs->allow_read_only = previous;
        strcpy(reply, "Error: could not save preferences; previous value retained");
      }
    }
  } else if (memcmp(config, "flood.advert.interval ", 22) == 0) {
    uint32_t hours = 0;
    if (!meshcore::remote_admin::parseUint32Strict(&config[22], hours) ||
        (hours > 0 && hours < 3) || (hours > 168)) {
      strcpy(reply, "Error: interval range is 3-168 hours");
    } else {
      uint8_t previous = _prefs->flood_advert_interval;
      _prefs->flood_advert_interval = (uint8_t)(hours);
      if (savePrefsNow()) {
        _callbacks->updateFloodAdvertTimer();
        strcpy(reply, "OK");
      } else {
        _prefs->flood_advert_interval = previous;
        strcpy(reply, "Error: could not save preferences; previous value retained");
      }
    }
  } else if (memcmp(config, "powersaving ", 12) == 0) {
    uint8_t parsed = 0;
    if (!meshcore::remote_admin::parseOnOff(&config[12], parsed)) {
      strcpy(reply, "Error: use on or off");
    } else {
      uint8_t previous = _prefs->powersaving_enabled;
      _prefs->powersaving_enabled = parsed;
      if (savePrefsNow()) {
        strcpy(reply, "OK");
      } else {
        _prefs->powersaving_enabled = previous;
        strcpy(reply, "Error: could not save preferences; previous value retained");
      }
    }
  } else if (memcmp(config, "advert.interval ", 16) == 0) {
    uint32_t mins = 0;
    if (!meshcore::remote_admin::parseUint32Strict(&config[16], mins) ||
        (mins > 0 && mins < MIN_LOCAL_ADVERT_INTERVAL) || (mins > 240)) {
      sprintf(reply, "Error: interval range is %d-240 minutes", MIN_LOCAL_ADVERT_INTERVAL);
    } else {
      uint8_t previous = _prefs->advert_interval;
      _prefs->advert_interval = (uint8_t)(mins / 2);
      if (savePrefsNow()) {
        _callbacks->updateAdvertTimer();
        strcpy(reply, "OK");
      } else {
        _prefs->advert_interval = previous;
        strcpy(reply, "Error: could not save preferences; previous value retained");
      }
    }
  } else if (memcmp(config, "advert.loc ", 11) == 0) {
    if (memcmp(config+11, "none", 4) == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_NONE;
      savePrefs();
      strcpy(reply, "OK");
    } else if (memcmp(config+11, "share", 5) == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_SHARE;
      savePrefs();
      strcpy(reply, "OK");
    } else if (memcmp(config+11, "prefs", 5) == 0) {
      _prefs->advert_loc_policy = ADVERT_LOC_PREFS;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, invalid policy");
    }    
  } else if (memcmp(config, "guest.password ", 15) == 0) {
    const char* value = &config[15];
    bool valid = meshcore::remote_admin::isValidPassword(value, sizeof(_prefs->guest_password));
    if (!valid) {
      strcpy(reply, "Error: password must be 1-15 printable non-space ASCII characters");
    } else if (strcmp(value, _prefs->password) == 0 ||
               (_prefs->ro_password[0] && strcmp(value, _prefs->ro_password) == 0)) {
      strcpy(reply, "Error, must differ from admin and ro passwords");
    } else {
      char previous[sizeof(_prefs->guest_password)];
      memcpy(previous, _prefs->guest_password, sizeof(previous));
      memset(_prefs->guest_password, 0, sizeof(_prefs->guest_password));
      memcpy(_prefs->guest_password, value, strlen(value));
      if (savePrefsNow()) strcpy(reply, "OK");
      else {
        memcpy(_prefs->guest_password, previous, sizeof(previous));
        strcpy(reply, "Error: could not save preferences; previous password retained");
      }
    }
  } else if (memcmp(config, "ro.password", 11) == 0 && (config[11] == 0 || config[11] == ' ')) {
    const char* value = config[11] ? &config[12] : "";
    bool clear_ro = (value[0] == '\0');
    if (!clear_ro && !meshcore::remote_admin::isValidPassword(value, sizeof(_prefs->ro_password))) {
      strcpy(reply, "Error: password must be 1-15 printable non-space ASCII characters");
    } else if (!clear_ro && (strcmp(value, _prefs->password) == 0 || strcmp(value, _prefs->guest_password) == 0)) {
      strcpy(reply, "Error, must differ from admin and guest passwords");
    } else {
      char previous[sizeof(_prefs->ro_password)];
      memcpy(previous, _prefs->ro_password, sizeof(previous));
      memset(_prefs->ro_password, 0, sizeof(_prefs->ro_password));
      if (!clear_ro) memcpy(_prefs->ro_password, value, strlen(value));
      if (savePrefsNow()) strcpy(reply, "OK");
      else {
        memcpy(_prefs->ro_password, previous, sizeof(previous));
        strcpy(reply, "Error: could not save preferences; previous password retained");
      }
    }
  } else if (memcmp(config, "prv.key ", 8) == 0) {
    uint8_t prv_key[PRV_KEY_SIZE];
    bool success = mesh::Utils::fromHex(prv_key, PRV_KEY_SIZE, &config[8]);
    // only allow rekey if key is valid
    if (success && mesh::LocalIdentity::validatePrivateKey(prv_key)) {
      mesh::LocalIdentity new_id;
      new_id.readFrom(prv_key, PRV_KEY_SIZE);
      _callbacks->saveIdentity(new_id);
      strcpy(reply, "OK, reboot to apply! New pubkey: ");
      mesh::Utils::toHex(&reply[33], new_id.pub_key, PUB_KEY_SIZE);
    } else {
      strcpy(reply, "Error, bad key");
    }
  } else if (memcmp(config, "name ", 5) == 0) {
    if (isValidName(&config[5])) {
      StrHelper::strncpy(_prefs->node_name, &config[5], sizeof(_prefs->node_name));
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, bad chars");
    }
  } else if (memcmp(config, "repeat ", 7) == 0) {
    uint8_t parsed = 0;
    if (!meshcore::remote_admin::parseOnOff(&config[7], parsed)) {
      strcpy(reply, "Error: use on or off");
    } else {
      uint8_t previous = _prefs->disable_fwd;
      _prefs->disable_fwd = parsed ? 0 : 1;
      if (savePrefsNow()) {
        strcpy(reply, _prefs->disable_fwd ? "OK - repeat is now OFF" : "OK - repeat is now ON");
      } else {
        _prefs->disable_fwd = previous;
        strcpy(reply, "Error: could not save preferences; previous value retained");
      }
    }
  } else if (memcmp(config, "lat ", 4) == 0) {
    _prefs->node_lat = atof(&config[4]);
    _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
    savePrefs();
    strcpy(reply, "OK");
  } else if (memcmp(config, "lon ", 4) == 0) {
    _prefs->node_lon = atof(&config[4]);
    _prefs->getGpsPrefs()->applyGuardReference(*_sensors);
    savePrefs();
    strcpy(reply, "OK");
  } else if (memcmp(config, "flood.max.unscoped ", 19) == 0) {
    uint8_t m = atoi(&config[19]);
    if (m <= 64) {
      _prefs->flood_max_unscoped = m;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    } 
  } else if (memcmp(config, "flood.max.advert ", 17) == 0) {
    uint8_t m = atoi(&config[17]);
    if (m <= 64) {
      _prefs->flood_max_advert = m;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    }
  } else if (memcmp(config, "flood.max ", 10) == 0) {
    uint8_t m = atoi(&config[10]);
    if (m <= 64) {
      _prefs->flood_max = m;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, max 64");
    }
  } else if (memcmp(config, "owner.info ", 11) == 0) {
    config += 11;
    char *dp = _prefs->owner_info;
    while (*config && dp - _prefs->owner_info < sizeof(_prefs->owner_info)-1) {
      *dp++ = (*config == '|') ? '\n' : *config;    // translate '|' to newline chars
      config++;
    }
    *dp = 0;
    savePrefs();
    strcpy(reply, "OK");
  } else if (memcmp(config, "loop.detect ", 12) == 0) {
    config += 12;
    uint8_t mode;
    if (memcmp(config, "off", 3) == 0) {
      mode = LOOP_DETECT_OFF;
    } else if (memcmp(config, "minimal", 7) == 0) {
      mode = LOOP_DETECT_MINIMAL;
    } else if (memcmp(config, "moderate", 8) == 0) {
      mode = LOOP_DETECT_MODERATE;
    } else if (memcmp(config, "strict", 6) == 0) {
      mode = LOOP_DETECT_STRICT;
    } else {
      mode = 0xFF;
      strcpy(reply, "Error, must be: off, minimal, moderate, or strict");
    }
    if (mode != 0xFF) {
      _prefs->loop_detect = mode;
      savePrefs();
      strcpy(reply, "OK");
    }
  } else if (sender_timestamp == 0 && memcmp(config, "freq ", 5) == 0) {
    _prefs->freq = atof(&config[5]);
    savePrefs();
    strcpy(reply, "OK - reboot to apply");
#ifdef WITH_BRIDGE
  } else if (memcmp(config, "bridge.enabled ", 15) == 0) {
    _prefs->bridge_enabled = memcmp(&config[15], "on", 2) == 0;
    _callbacks->setBridgeState(_prefs->bridge_enabled);
    savePrefs();
    strcpy(reply, "OK");
  } else if (memcmp(config, "bridge.delay ", 13) == 0) {
    int delay = _atoi(&config[13]);
    if (delay >= 0 && delay <= 10000) {
      _prefs->bridge_delay = (uint16_t)delay;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: delay must be between 0-10000 ms");
    }
  } else if (memcmp(config, "bridge.source ", 14) == 0) {
    _prefs->bridge_pkt_src = memcmp(&config[14], "rx", 2) == 0;
    savePrefs();
    strcpy(reply, "OK");
#endif
#ifdef WITH_RS232_BRIDGE
  } else if (memcmp(config, "bridge.baud ", 12) == 0) {
    uint32_t baud = atoi(&config[12]);
    if (baud >= 9600 && baud <= BRIDGE_MAX_BAUD) {
      _prefs->bridge_baud = (uint32_t)baud;
      _callbacks->restartBridge();
      savePrefs();
      strcpy(reply, "OK");
    } else {
      sprintf(reply, "Error: baud rate must be between 9600-%d",BRIDGE_MAX_BAUD);
    }
#endif
#ifdef WITH_ESPNOW_BRIDGE
  } else if (memcmp(config, "bridge.channel ", 15) == 0) {
    int ch = atoi(&config[15]);
    if (ch > 0 && ch < 15) {
      _prefs->bridge_channel = (uint8_t)ch;
      _callbacks->restartBridge();
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: channel must be between 1-14");
    }
  } else if (memcmp(config, "bridge.secret ", 14) == 0) {
    StrHelper::strncpy(_prefs->bridge_secret, &config[14], sizeof(_prefs->bridge_secret));
    _callbacks->restartBridge();
    savePrefs();
    strcpy(reply, "OK");
#endif
  } else if (memcmp(config, "adc.multiplier ", 15) == 0) {
    _prefs->adc_multiplier = atof(&config[15]);
    if (_board->setAdcMultiplier(_prefs->adc_multiplier)) {
      savePrefs();
      if (_prefs->adc_multiplier == 0.0f) {
        strcpy(reply, "OK - using default board multiplier");
      } else {
        sprintf(reply, "OK - multiplier set to %.3f", _prefs->adc_multiplier);
      }
    } else {
      _prefs->adc_multiplier = 0.0f;
      strcpy(reply, "Error: unsupported");
    };
  #if defined(USE_LR2021)
  } else if (memcmp(config, "extra.sf ", 9) == 0) {
    strcpy(tmp, &config[9]);
    const char *parts[4];
    uint8_t sideDetSFs[4];
    int num = mesh::Utils::parseTextParts(tmp, parts, 4);
    if (num > 3) {
      sprintf(reply, "Invalid extra SF config");
    } else {
      for (int i = 0; i < num; i++) {
        sideDetSFs[i] = atoi(parts[i]);
      }
      sideDetSFs[num] = 0;
      if (_callbacks->configSideDetectors(sideDetSFs, num, _prefs->bw)) {
        for (int i = 0; i <= num; i++) _prefs->extra_sf[i] = sideDetSFs[i];
        savePrefs();
        sprintf(reply, "OK - extra SFs set");
      } else {
        sprintf(reply, "Invalid extra SF config");
      }
    }
  #endif
  } else {
    strcpy(reply, "unknown config: ");
    StrHelper::strncpy(&reply[16], config, 160-17);
  }
}

void CommonCLI::handleGetCmd(uint32_t sender_timestamp, char* command, char* reply) {
  const char* config = &command[4];
  if (memcmp(config, "allow.read.only", 15) == 0) {
    sprintf(reply, "> %s", _prefs->allow_read_only ? "on" : "off");
  } else if (memcmp(config, "flood.advert.interval", 21) == 0) {
    sprintf(reply, "> %d", ((uint32_t) _prefs->flood_advert_interval));
  } else if (memcmp(config, "powersaving", 11) == 0 && config[11] == 0) {
    sprintf(reply, "> %s", _prefs->powersaving_enabled ? "on" : "off");
  } else if (memcmp(config, "advert.interval", 15) == 0) {
    sprintf(reply, "> %d", ((uint32_t) _prefs->advert_interval) * 2);
  } else if (memcmp(config, "advert.loc", 10) == 0) {
    switch (_prefs->advert_loc_policy) {
      case ADVERT_LOC_NONE:
        strcpy(reply, "> none");
        break;
      case ADVERT_LOC_PREFS:
        strcpy(reply, "> prefs");
        break;
      case ADVERT_LOC_SHARE:
        strcpy(reply, "> share");
        break;
      default:
        strcpy(reply, "Error, invalid policy");
    }    
  } else if (memcmp(config, "guest.password", 14) == 0) {
    // Never disclose credential material through remote administration.
    sprintf(reply, "> %s", meshcore::remote_admin::credentialState(_prefs->guest_password));
  } else if (memcmp(config, "ro.password", 11) == 0) {
    sprintf(reply, "> %s", meshcore::remote_admin::credentialState(_prefs->ro_password));
  } else if (sender_timestamp == 0 && memcmp(config, "prv.key", 7) == 0) {  // from serial command line only
    uint8_t prv_key[PRV_KEY_SIZE];
    int len = _callbacks->getSelfId().writeTo(prv_key, PRV_KEY_SIZE);
    mesh::Utils::toHex(tmp, prv_key, len);
    sprintf(reply, "> %s", tmp);
  } else if (memcmp(config, "name", 4) == 0) {
    sprintf(reply, "> %s", _prefs->node_name);
  } else if (memcmp(config, "repeat", 6) == 0) {
    sprintf(reply, "> %s", _prefs->disable_fwd ? "off" : "on");
  } else if (memcmp(config, "lat", 3) == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(_prefs->node_lat));
  } else if (memcmp(config, "lon", 3) == 0) {
    sprintf(reply, "> %s", StrHelper::ftoa(_prefs->node_lon));
  } else if (memcmp(config, "flood.max.advert", 16) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max_advert);
  } else if (memcmp(config, "flood.max.unscoped", 18) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max_unscoped);
  } else if (memcmp(config, "flood.max", 9) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->flood_max);
  } else if (memcmp(config, "owner.info", 10) == 0) {
    auto start = reply;
    *reply++ = '>';
    *reply++ = ' ';
    const char* sp = _prefs->owner_info;
    while (*sp && reply - start < 159) {
      *reply++ = (*sp == '\n') ? '|' : *sp;    // translate newline back to orig '|'
      sp++;
    }
    *reply = 0;  // set null terminator
  } else if (memcmp(config, "loop.detect", 11) == 0) {
    if (_prefs->loop_detect == LOOP_DETECT_OFF) {
      strcpy(reply, "> off");
    } else if (_prefs->loop_detect == LOOP_DETECT_MINIMAL) {
      strcpy(reply, "> minimal");
    } else if (_prefs->loop_detect == LOOP_DETECT_MODERATE) {
      strcpy(reply, "> moderate");
    } else {
      strcpy(reply, "> strict");
    }
  } else if (memcmp(config, "public.key", 10) == 0) {
    strcpy(reply, "> ");
    mesh::Utils::toHex(&reply[2], _callbacks->getSelfId().pub_key, PUB_KEY_SIZE);
  } else if (memcmp(config, "role", 4) == 0) {
    sprintf(reply, "> %s", _callbacks->getRole());
  } else if (memcmp(config, "bridge.type", 11) == 0) {
    sprintf(reply, "> %s",
#ifdef WITH_RS232_BRIDGE
            "rs232"
#elif WITH_ESPNOW_BRIDGE
            "espnow"
#else
            "none"
#endif
    );
#ifdef WITH_BRIDGE
  } else if (memcmp(config, "bridge.enabled", 14) == 0) {
    sprintf(reply, "> %s", _prefs->bridge_enabled ? "on" : "off");
  } else if (memcmp(config, "bridge.delay", 12) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->bridge_delay);
  } else if (memcmp(config, "bridge.source", 13) == 0) {
    sprintf(reply, "> %s", _prefs->bridge_pkt_src ? "logRx" : "logTx");
#endif
#ifdef WITH_RS232_BRIDGE
  } else if (memcmp(config, "bridge.baud", 11) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->bridge_baud);
#endif
#ifdef WITH_ESPNOW_BRIDGE
  } else if (memcmp(config, "bridge.channel", 14) == 0) {
    sprintf(reply, "> %d", (uint32_t)_prefs->bridge_channel);
  } else if (memcmp(config, "bridge.secret", 13) == 0) {
    sprintf(reply, "> %s", _prefs->bridge_secret);
#endif
  } else if (memcmp(config, "bootloader.ver", 14) == 0) {
  #ifdef NRF52_PLATFORM
      char ver[32];
      if (_board->getBootloaderVersion(ver, sizeof(ver))) {
          sprintf(reply, "> %s", ver);
      } else {
          strcpy(reply, "> unknown");
      }
  #else
      strcpy(reply, "Error: unsupported");
  #endif
  } else if (memcmp(config, "adc.multiplier", 14) == 0) {
    float adc_mult = _board->getAdcMultiplier();
    if (adc_mult == 0.0f) {
      strcpy(reply, "Error: unsupported");
    } else {
      sprintf(reply, "> %.3f", adc_mult);
    }
  // Power management commands
  } else if (memcmp(config, "pwrmgt.support", 14) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    strcpy(reply, "> supported");
#else
    strcpy(reply, "> unsupported");
#endif
  } else if (memcmp(config, "pwrmgt.source", 13) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    strcpy(reply, _board->isExternalPowered() ? "> external" : "> battery");
#else
    strcpy(reply, "ERROR: Power management not supported");
#endif
  } else if (memcmp(config, "pwrmgt.bootreason", 17) == 0) {
    sprintf(reply, "> Reset: %s; Shutdown: %s",
      _board->getResetReasonString(_board->getResetReason()),
      _board->getShutdownReasonString(_board->getShutdownReason()));
  } else if (memcmp(config, "pwrmgt.bootmv", 13) == 0) {
#ifdef NRF52_POWER_MANAGEMENT
    sprintf(reply, "> %u mV", _board->getBootVoltage());
#else
    strcpy(reply, "ERROR: Power management not supported");
#endif
  } else if (memcmp(config, "extra.sf", 8) == 0) {
    char* tmp = reply;
    for (int i = 0; i < 3 && _prefs->extra_sf[i] != 0; i++) {
      tmp += sprintf(tmp, "%s%d", (i == 0) ? "" : ",", _prefs->extra_sf[i]);
    } 
    if (tmp == reply) {
      sprintf(reply, "No extra SF configured");
    }
  } else {
    sprintf(reply, "??: %s", config);
  }
}

static char* skipSpaces(char* s) {
  while (*s == ' ') s++;
  return s;
}

static void rtrimSpaces(char* s) {
  char* e = s + strlen(s);
  while (e > s && e[-1] == ' ') *--e = '\0';
}

static char* takeToken(char** cursor) {
  char* p = skipSpaces(*cursor);
  if (*p == '\0') { *cursor = p; return nullptr; }
  char* tok = p;
  while (*p && *p != ' ') p++;
  if (*p) *p++ = '\0';
  *cursor = p;
  return tok;
}

static char* splitNameJump(char* tok) {
  for (char* q = tok; *q; q++) {
    if (*q == '|' || *q == ',') {
      *q = '\0';
      char* jump = skipSpaces(q + 1);
      rtrimSpaces(jump);
      return jump;
    }
  }
  return nullptr;
}

static bool processRegionDefSegment(RegionMap* map, char* tok, RegionEntry** cursor, char* reply) {
  char* jump = splitNameJump(tok);
  char* name = skipSpaces(tok);
  if (*name == '\0') { snprintf(reply, 160, "Err - empty name"); return false; }
  if (jump && *jump == '\0') { snprintf(reply, 160, "Err - empty jump"); return false; }

  RegionEntry* r = map->putRegion(name, (*cursor)->id);
  if (r == NULL) { snprintf(reply, 160, "Err - put failed: %s", name); return false; }
  r->flags = 0;

  if (jump) {
    RegionEntry* j = map->findByNamePrefix(jump);
    if (j == NULL) { snprintf(reply, 160, "Err - unknown jump: %s", jump); return false; }
    *cursor = j;
  } else {
    *cursor = r;
  }
  return true;
}

void CommonCLI::handleRegionCmd(char* command, char* reply) {
  reply[0] = 0;

  // `region def`: must run before parseTextParts mutates the buffer
  char* cmd = skipSpaces(command);
  if (strncmp(cmd, "region def", 10) == 0 && (cmd[10] == ' ' || cmd[10] == '\0')) {
    char* payload = skipSpaces(cmd + 10);
    rtrimSpaces(payload);
    if (*payload == '\0') { snprintf(reply, 160, "Err - empty def"); return; }

    RegionEntry* cursor = &_region_map->getWildcard();
    for (char* tok; (tok = takeToken(&payload)) != nullptr; ) {
      if (!processRegionDefSegment(_region_map, tok, &cursor, reply)) return;
    }
    _region_map->exportTo(reply, 160);
    return;
  }

  const char* parts[4];
  int n = mesh::Utils::parseTextParts(command, parts, 4, ' ');
  if (n == 1) {
    _region_map->exportTo(reply, 160);
  } else if (n >= 2 && strcmp(parts[1], "load") == 0) {
    _callbacks->startRegionsLoad();
  } else if (n >= 2 && strcmp(parts[1], "save") == 0) {
    _prefs->discovery_mod_timestamp = getRTCClock()->getCurrentTime();   // this node is now 'modified' (for discovery info)
    savePrefs();
    bool success = _callbacks->saveRegions();
    strcpy(reply, success ? "OK" : "Err - save failed");
  } else if (n >= 3 && strcmp(parts[1], "allowf") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      region->flags &= ~REGION_DENY_FLOOD;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "denyf") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      region->flags |= REGION_DENY_FLOOD;
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "get") == 0) {
    auto region = _region_map->findByNamePrefix(parts[2]);
    if (region) {
      auto parent = _region_map->findById(region->parent);
      if (parent && parent->id != 0) {
        sprintf(reply, " %s (%s) %s", region->name, parent->name, (region->flags & REGION_DENY_FLOOD) ? "" : "F");
      } else {
        sprintf(reply, " %s %s", region->name, (region->flags & REGION_DENY_FLOOD) ? "" : "F");
      }
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n >= 3 && strcmp(parts[1], "home") == 0) {
    auto home = _region_map->findByNamePrefix(parts[2]);
    if (home) {
      _region_map->setHomeRegion(home);
      sprintf(reply, " home is now %s", home->name);
    } else {
      strcpy(reply, "Err - unknown region");
    }
  } else if (n == 2 && strcmp(parts[1], "home") == 0) {
    auto home = _region_map->getHomeRegion();
    sprintf(reply, " home is %s", home ? home->name : "*");
  } else if (n >= 3 && strcmp(parts[1], "default") == 0) {
    if (strcmp(parts[2], "<null>") == 0) {
      _region_map->setDefaultRegion(NULL);
      _callbacks->onDefaultRegionChanged(NULL);
      _callbacks->saveRegions();  // persist in one atomic step
      sprintf(reply, " default scope is now <null>");
    } else {
      auto def = _region_map->findByNamePrefix(parts[2]);
      if (def == NULL) {
        def = _region_map->putRegion(parts[2], 0);  // auto-create the default region
      }
      if (def) {
        def->flags = 0;   // make sure allow flood enabled
        _region_map->setDefaultRegion(def);
        _callbacks->onDefaultRegionChanged(def);
        _callbacks->saveRegions();  // persist in one atomic step
        sprintf(reply, " default scope is now %s", def->name);
      } else {
        strcpy(reply, "Err - region table full");
      }
    }
  } else if (n == 2 && strcmp(parts[1], "default") == 0) {
    auto def = _region_map->getDefaultRegion();
    sprintf(reply, " default scope is %s", def ? def->name : "<null>");
  } else if (n >= 3 && strcmp(parts[1], "put") == 0) {
    auto parent = n >= 4 ? _region_map->findByNamePrefix(parts[3]) : &(_region_map->getWildcard());
    if (parent == NULL) {
      strcpy(reply, "Err - unknown parent");
    } else {
      auto region = _region_map->putRegion(parts[2], parent->id);
      if (region == NULL) {
        strcpy(reply, "Err - unable to put");
      } else {
        region->flags = 0;   // New default: enable flood
        strcpy(reply, "OK - (flood allowed)");
      }
    }
  } else if (n >= 3 && strcmp(parts[1], "remove") == 0) {
    auto region = _region_map->findByName(parts[2]);
    if (region) {
      if (_region_map->removeRegion(*region)) {
        strcpy(reply, "OK");
      } else {
        strcpy(reply, "Err - not empty");
      }
    } else {
      strcpy(reply, "Err - not found");
    }
  } else if (n >= 3 && strcmp(parts[1], "list") == 0) {
    uint8_t mask = 0;
    bool invert = false;
    
    if (strcmp(parts[2], "allowed") == 0) {
      mask = REGION_DENY_FLOOD;
      invert = false;  // list regions that DON'T have DENY flag
    } else if (strcmp(parts[2], "denied") == 0) {
      mask = REGION_DENY_FLOOD;
      invert = true;   // list regions that DO have DENY flag
    } else {
      strcpy(reply, "Err - use 'allowed' or 'denied'");
      return;
    }
    
    int len = _region_map->exportNamesTo(reply, 160, mask, invert);
    if (len == 0) {
      strcpy(reply, "-none-");
    }
  } else {
    strcpy(reply, "Err - ??");
  }
}
