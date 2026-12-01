#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Small fixed-capacity queue for Room posts copied out of the synchronous RX
// callback. Duplicate retries for the same author/timestamp coalesce and keep
// the newest attempt-specific ACK hash.
template <size_t PubKeySize, size_t TextCapacity>
struct RoomPostQueueEntry {
  uint8_t author[PubKeySize];
  uint32_t timestamp;
  uint32_t ack_hash;
  uint8_t path_hash_size;
  uint8_t local;
  char text[TextCapacity];
};

enum RoomPostQueueResult {
  ROOM_POST_QUEUE_REJECTED = 0,
  ROOM_POST_QUEUE_ADDED = 1,
  ROOM_POST_QUEUE_UPDATED = 2
};

inline bool roomStorageWindowOpen(bool receiving, int outbound_count, int inbound_count) {
  return receiving && outbound_count == 0 && inbound_count == 0;
}

inline bool roomContactsSaveAllowed(bool storage_window, bool did_storage_work, bool posts_pending) {
  return storage_window && !did_storage_work && !posts_pending;
}

template <size_t Capacity, size_t PubKeySize, size_t TextCapacity>
class RoomPostQueue {
public:
  typedef RoomPostQueueEntry<PubKeySize, TextCapacity> Entry;

  RoomPostQueue() : _count(0) {}

  RoomPostQueueResult push(const Entry& entry) {
    for (size_t i = 0; i < _count; i++) {
      if (_items[i].timestamp == entry.timestamp &&
          _items[i].local == entry.local &&
          memcmp(_items[i].author, entry.author, PubKeySize) == 0) {
        if (strcmp(_items[i].text, entry.text) != 0) return ROOM_POST_QUEUE_REJECTED;
        _items[i].ack_hash = entry.ack_hash;
        _items[i].path_hash_size = entry.path_hash_size;
        return ROOM_POST_QUEUE_UPDATED;
      }
    }
    if (_count >= Capacity) return ROOM_POST_QUEUE_REJECTED;
    _items[_count++] = entry;
    return ROOM_POST_QUEUE_ADDED;
  }

  bool pop(Entry& entry) {
    if (_count == 0) return false;
    entry = _items[0];
    for (size_t i = 1; i < _count; i++) _items[i - 1] = _items[i];
    --_count;
    return true;
  }

  size_t size() const { return _count; }
  bool empty() const { return _count == 0; }

private:
  Entry _items[Capacity];
  size_t _count;
};
