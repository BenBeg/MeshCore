#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace meshcore {
namespace remote_admin {

enum class RoomCliCommand : uint8_t {
  Unknown = 0,
  RoomPost,
  SetAdminPassword,
  SetGuestPassword,
  SetAllowReadOnly,
  GetGuestPassword,
  GetAllowReadOnly,
  GetStatus,
  SetPerm,
  GetPublicKey,
  GetRole,
  GetName,
  SetName,
  Advert,
  AdvertZeroHop,
  GetAdvertInterval,
  SetAdvertInterval,
  GetFloodAdvertInterval,
  SetFloodAdvertInterval,
  SafeCommonReadOrOp,
  RepeaterOnly,
  LocalOnly
};

inline const char* skipLeadingSpaces(const char* value) {
  if (!value) return NULL;
  while (*value == ' ') ++value;
  return value;
}

inline bool parseOnOff(const char* value, uint8_t& result) {
  if (!value) return false;
  if (strcmp(value, "on") == 0) {
    result = 1;
    return true;
  }
  if (strcmp(value, "off") == 0) {
    result = 0;
    return true;
  }
  return false;
}

inline bool parseUint32Strict(const char* value, uint32_t& result) {
  if (!value || value[0] == '\0') return false;
  uint32_t acc = 0;
  for (size_t i = 0; value[i] != '\0'; ++i) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    if (ch < '0' || ch > '9') return false;
    const uint32_t digit = static_cast<uint32_t>(ch - '0');
    if (acc > (0xFFFFFFFFUL - digit) / 10UL) return false;
    acc = acc * 10UL + digit;
  }
  result = acc;
  return true;
}

inline bool parseLocalAdvertIntervalMinutes(const char* value, uint8_t& encoded_half_mins) {
  uint32_t mins = 0;
  if (!parseUint32Strict(value, mins)) return false;
  if ((mins > 0 && mins < 60U) || mins > 240U) return false;
  encoded_half_mins = static_cast<uint8_t>(mins / 2U);
  return true;
}

inline bool parseFloodAdvertIntervalHours(const char* value, uint8_t& hours_out) {
  uint32_t hours = 0;
  if (!parseUint32Strict(value, hours)) return false;
  if ((hours > 0 && hours < 3U) || hours > 168U) return false;
  hours_out = static_cast<uint8_t>(hours);
  return true;
}

inline bool isValidPassword(const char* value, size_t capacity) {
  if (!value || capacity < 2) return false;
  size_t length = strlen(value);
  if (length == 0 || length >= capacity) return false;
  for (size_t i = 0; i < length; ++i) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    if (ch < 33 || ch > 126) return false;
  }
  return true;
}

inline bool isValidNodeName(const char* value, size_t capacity) {
  if (!value || capacity < 2) return false;
  size_t length = 0;
  while (value[length] != '\0') {
    const char c = value[length];
    if (c == '[' || c == ']' || c == '\\' || c == ':' || c == ',' || c == '?' || c == '*') {
      return false;
    }
    ++length;
    if (length >= capacity) return false;
  }
  return length > 0;
}

inline bool isRemoteCommandTimestampValid(uint32_t timestamp) {
  return timestamp != 0;
}

inline bool isLocalConsoleOnlyCommand(const char* command) {
  command = skipLeadingSpaces(command);
  if (!command) return false;
  static const char* const prefixes[] = {
    "tempradio ", "set radio ", "set freq ", "set prv.key "
  };
  for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
    if (strncmp(command, prefixes[i], strlen(prefixes[i])) == 0) return true;
  }
  if (strncmp(command, "room.post", 9) == 0 && (command[9] == '\0' || command[9] == ' ')) {
    return true;
  }
  return strncmp(command, "room.format", 11) == 0 && (command[11] == '\0' || command[11] == ' ');
}

inline bool stripCompanionPrefix(char*& command, char*& reply) {
  if (!command || !reply) return false;
  if (strlen(command) > 4 && command[2] == '|') {
    memcpy(reply, command, 3);
    reply += 3;
    command += 3;
    return true;
  }
  return false;
}

inline RoomCliCommand classifyRoomCliCommand(const char* command) {
  command = skipLeadingSpaces(command);
  if (!command || command[0] == '\0') return RoomCliCommand::Unknown;
  if (strncmp(command, "room.post", 9) == 0 && (command[9] == '\0' || command[9] == ' ')) {
    return RoomCliCommand::RoomPost;
  }
  if (strncmp(command, "password ", 9) == 0) return RoomCliCommand::SetAdminPassword;
  if (strncmp(command, "set guest.password ", 19) == 0) return RoomCliCommand::SetGuestPassword;
  if (strncmp(command, "set allow.read.only ", 20) == 0) return RoomCliCommand::SetAllowReadOnly;
  if (strcmp(command, "get guest.password") == 0) return RoomCliCommand::GetGuestPassword;
  if (strcmp(command, "get allow.read.only") == 0) return RoomCliCommand::GetAllowReadOnly;
  if (strcmp(command, "get status") == 0 || strcmp(command, "status") == 0) return RoomCliCommand::GetStatus;
  if (strncmp(command, "setperm ", 8) == 0) return RoomCliCommand::SetPerm;
  if (strcmp(command, "get public.key") == 0) return RoomCliCommand::GetPublicKey;
  if (strcmp(command, "get role") == 0) return RoomCliCommand::GetRole;
  if (strcmp(command, "get name") == 0) return RoomCliCommand::GetName;
  if (strncmp(command, "set name ", 9) == 0) return RoomCliCommand::SetName;
  if (strcmp(command, "advert") == 0) return RoomCliCommand::Advert;
  if (strcmp(command, "advert.zerohop") == 0) return RoomCliCommand::AdvertZeroHop;
  if (strcmp(command, "get advert.interval") == 0) return RoomCliCommand::GetAdvertInterval;
  if (strncmp(command, "set advert.interval ", 20) == 0) return RoomCliCommand::SetAdvertInterval;
  if (strcmp(command, "get flood.advert.interval") == 0) return RoomCliCommand::GetFloodAdvertInterval;
  if (strncmp(command, "set flood.advert.interval ", 26) == 0) return RoomCliCommand::SetFloodAdvertInterval;

  static const char* const safe_exact[] = {
    "ver", "board", "power", "clock", "clock sync", "reboot",
    "get radio", "get freq", "get tx", "get af", "get dutycycle",
    "get int.thresh", "get cad", "get radio.rxgain", "get rxdelay",
    "get agc.reset.interval", "get path.hash.mode", "get multi.acks",
    "get txdelay", "get direct.txdelay",
    "get lat", "get lon", "get owner.info",
    "get repeat", "get loop.detect",
    "get powersaving", "get bootloader.ver",
    "get flood.max", "get flood.max.unscoped", "get flood.max.advert",
    "get adc.multiplier", "get pwrmgt.support", "get pwrmgt.source",
    "get pwrmgt.bootreason", "get pwrmgt.bootmv"
  };
  for (size_t i = 0; i < sizeof(safe_exact) / sizeof(safe_exact[0]); ++i) {
    if (strcmp(command, safe_exact[i]) == 0) return RoomCliCommand::SafeCommonReadOrOp;
  }
  static const char* const safe_prefixes[] = {
    "clock sync ", "time ", "set lat ", "set lon "
  };
  for (size_t i = 0; i < sizeof(safe_prefixes) / sizeof(safe_prefixes[0]); ++i) {
    if (strncmp(command, safe_prefixes[i], strlen(safe_prefixes[i])) == 0) {
      return RoomCliCommand::SafeCommonReadOrOp;
    }
  }

  if (isLocalConsoleOnlyCommand(command) ||
      strcmp(command, "get prv.key") == 0 ||
      strcmp(command, "get acl") == 0 ||
      strcmp(command, "erase") == 0 ||
      strcmp(command, "log") == 0 ||
      strcmp(command, "stats-packets") == 0 ||
      strcmp(command, "stats-radio") == 0 ||
      strcmp(command, "stats-core") == 0 ||
      strncmp(command, "diag ", 5) == 0) {
    return RoomCliCommand::LocalOnly;
  }

  static const char* const repeater_only_prefixes[] = {
    "set owner.info ", "set repeat ", "set flood.max ",
    "set flood.max.unscoped ", "set flood.max.advert ", "set loop.detect ",
    "set powersaving ", "powersaving ", "set adc.multiplier ",
    "set tx ", "set af ", "set dutycycle ", "set cad ",
    "set radio.rxgain ", "set int.thresh ", "set rxdelay ",
    "set agc.reset.interval ", "set path.hash.mode ", "set multi.acks ",
    "set txdelay ", "set direct.txdelay ", "set extra.sf ",
    "neighbor.remove ", "region", "gps", "sensor", "log "
  };
  for (size_t i = 0; i < sizeof(repeater_only_prefixes) / sizeof(repeater_only_prefixes[0]); ++i) {
    if (strncmp(command, repeater_only_prefixes[i], strlen(repeater_only_prefixes[i])) == 0) {
      return RoomCliCommand::RepeaterOnly;
    }
  }
  static const char* const repeater_only_exact[] = {
    "neighbors", "discover.neighbors", "clear stats",
    "poweroff", "shutdown", "clkreboot", "start ota"
  };
  for (size_t i = 0; i < sizeof(repeater_only_exact) / sizeof(repeater_only_exact[0]); ++i) {
    if (strcmp(command, repeater_only_exact[i]) == 0) {
      return RoomCliCommand::RepeaterOnly;
    }
  }
  return RoomCliCommand::Unknown;
}

inline const char* credentialState(const char* value) {
  return value && value[0] ? "configured" : "not set";
}

}  // namespace remote_admin
}  // namespace meshcore
