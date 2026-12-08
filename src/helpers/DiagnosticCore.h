#pragma once

#include <stdint.h>
#include <string.h>

// Fixed-size, allocation-free diagnostic primitives shared by the Repeater
// and Room service. Producers only copy a compact event into RAM; formatting
// and serial output are deliberately left to the main loop.
enum DiagnosticLevel : uint8_t {
  DIAG_LEVEL_ERROR = 0,
  DIAG_LEVEL_WARN = 1,
  DIAG_LEVEL_INFO = 2,
  DIAG_LEVEL_DEBUG = 3,
  DIAG_LEVEL_TRACE = 4
};

enum DiagnosticSubsystem : uint8_t {
  DIAG_SUBSYSTEM_SYSTEM = 0,
  DIAG_SUBSYSTEM_RADIO = 1,
  DIAG_SUBSYSTEM_REPEATER = 2,
  DIAG_SUBSYSTEM_ROOM = 3,
  DIAG_SUBSYSTEM_STORAGE = 4,
  DIAG_SUBSYSTEM_ACCESS = 5,
  DIAG_SUBSYSTEM_QUEUE = 6,
  DIAG_SUBSYSTEM_POWER = 7,
  DIAG_SUBSYSTEM_COUNT = 8
};

struct DiagnosticEvent {
  uint32_t timestamp_ms;
  uint32_t arg0;
  uint32_t arg1;
  uint16_t code;
  uint8_t level;
  uint8_t subsystem;
};

struct DiagnosticFilter {
  uint8_t minimum_level;
  uint16_t subsystem_mask;

  DiagnosticFilter() : minimum_level(DIAG_LEVEL_WARN), subsystem_mask(0xFFFF) {}

  bool allows(uint8_t level, uint8_t subsystem) const {
    if (level > minimum_level || subsystem >= DIAG_SUBSYSTEM_COUNT) return false;
    return (subsystem_mask & (uint16_t(1) << subsystem)) != 0;
  }

  void enableOnly(uint8_t subsystem) {
    subsystem_mask = subsystem < DIAG_SUBSYSTEM_COUNT
      ? uint16_t(1) << subsystem : 0;
  }

  void enableAll() { subsystem_mask = 0xFFFF; }
};

// Single-producer/single-consumer is the intended usage: firmware event
// producers and the serial drain both run on the main loop. This class does
// not claim ISR/thread safety. On overflow it drops the incoming event,
// preserving the older chronology and incrementing a saturating drop count.
template <size_t Capacity>
class DiagnosticEventQueue {
  static_assert(Capacity > 0, "diagnostic queue capacity must be nonzero");
  DiagnosticEvent events[Capacity];
  size_t head;
  size_t tail;
  size_t count;
  uint32_t dropped;

public:
  DiagnosticEventQueue() : head(0), tail(0), count(0), dropped(0) {
    memset(events, 0, sizeof(events));
  }

  bool push(const DiagnosticEvent& event) {
    if (count == Capacity) {
      if (dropped != UINT32_MAX) ++dropped;
      return false;
    }
    events[tail] = event;
    tail = (tail + 1) % Capacity;
    ++count;
    return true;
  }

  bool pop(DiagnosticEvent& event) {
    if (count == 0) return false;
    event = events[head];
    head = (head + 1) % Capacity;
    --count;
    return true;
  }

  size_t size() const { return count; }
  bool empty() const { return count == 0; }
  uint32_t droppedCount() const { return dropped; }
  void clear() { head = tail = count = 0; dropped = 0; }
};

// Retains the most recent events independently of the live serial stream.
// New events overwrite the oldest entry when full; readers use chronological
// zero-based indexes from the oldest retained event.
template <size_t Capacity>
class DiagnosticEventHistory {
  static_assert(Capacity > 0, "diagnostic history capacity must be nonzero");
  DiagnosticEvent events[Capacity];
  size_t next;
  size_t count;
  uint32_t overwritten;

public:
  DiagnosticEventHistory() : next(0), count(0), overwritten(0) {
    memset(events, 0, sizeof(events));
  }

  void push(const DiagnosticEvent& event) {
    if (count == Capacity && overwritten != UINT32_MAX) ++overwritten;
    else if (count < Capacity) ++count;
    events[next] = event;
    next = (next + 1) % Capacity;
  }

  bool get(size_t chronological_index, DiagnosticEvent& event) const {
    if (chronological_index >= count) return false;
    const size_t oldest = (next + Capacity - count) % Capacity;
    event = events[(oldest + chronological_index) % Capacity];
    return true;
  }

  size_t size() const { return count; }
  uint32_t overwrittenCount() const { return overwritten; }
  void clear() { next = count = 0; overwritten = 0; }
};

struct DiagnosticCounters {
  uint32_t rx_packets;
  uint32_t tx_packets;
  uint32_t forwarded_packets;
  uint32_t rejected_packets;
  uint32_t room_posts_committed;
  uint32_t room_posts_failed;
  uint32_t storage_failures;
  uint32_t queue_drops;

  DiagnosticCounters() { reset(); }

  static void increment(uint32_t& value) {
    if (value != UINT32_MAX) ++value;
  }

  void reset() {
    rx_packets = tx_packets = forwarded_packets = rejected_packets = 0;
    room_posts_committed = room_posts_failed = storage_failures = queue_drops = 0;
  }
};
