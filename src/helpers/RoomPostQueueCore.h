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
    const char* end = static_cast<const char*>(memchr(entry.text, 0, TextCapacity));
    if (!end) return ROOM_POST_QUEUE_REJECTED;
    return push(entry.author, entry.timestamp, entry.ack_hash, entry.path_hash_size,
                entry.local, entry.text, (size_t)(end - entry.text));
  }

  // Copy directly into the queue slot so receive callbacks need not stage a
  // full-size Entry on their stack before enqueueing a transient RX buffer.
  RoomPostQueueResult push(const uint8_t* author, uint32_t timestamp,
      uint32_t ack_hash, uint8_t path_hash_size, uint8_t local,
      const char* text, size_t text_len) {
    if (!author || !text || text_len >= TextCapacity) return ROOM_POST_QUEUE_REJECTED;
    for (size_t i = 0; i < _count; i++) {
      if (_items[i].timestamp == timestamp &&
          _items[i].local == local &&
          memcmp(_items[i].author, author, PubKeySize) == 0) {
        if (_items[i].text[text_len] != 0 ||
            memcmp(_items[i].text, text, text_len) != 0) return ROOM_POST_QUEUE_REJECTED;
        _items[i].ack_hash = ack_hash;
        _items[i].path_hash_size = path_hash_size;
        return ROOM_POST_QUEUE_UPDATED;
      }
    }
    if (_count >= Capacity) return ROOM_POST_QUEUE_REJECTED;
    Entry& pending = _items[_count++];
    memcpy(pending.author, author, PubKeySize);
    pending.timestamp = timestamp;
    pending.ack_hash = ack_hash;
    pending.path_hash_size = path_hash_size;
    pending.local = local;
    memcpy(pending.text, text, text_len);
    pending.text[text_len] = 0;
    return ROOM_POST_QUEUE_ADDED;
  }

  // Inspect the head without copying a full post onto the caller's stack.
  const Entry* front() const { return _count ? &_items[0] : NULL; }

  bool discardFront() {
    if (_count == 0) return false;
    for (size_t i = 1; i < _count; i++) _items[i - 1] = _items[i];
    --_count;
    return true;
  }

  // Preserve the old pop-then-requeue ordering after a transient storage
  // failure, using one byte of temporary storage rather than an Entry copy.
  bool rotateFrontToBack() {
    if (_count == 0) return false;
    if (_count == 1) return true;
    uint8_t* first = reinterpret_cast<uint8_t*>(&_items[0]);
    for (size_t byte = 0; byte < sizeof(Entry); byte++) {
      uint8_t value = first[byte];
      for (size_t i = 1; i < _count; i++) {
        reinterpret_cast<uint8_t*>(&_items[i - 1])[byte] =
            reinterpret_cast<uint8_t*>(&_items[i])[byte];
      }
      reinterpret_cast<uint8_t*>(&_items[_count - 1])[byte] = value;
    }
    return true;
  }

  bool pop(Entry& entry) {
    const Entry* first = front();
    if (!first) return false;
    entry = *first;
    return discardFront();
  }

  size_t size() const { return _count; }
  bool empty() const { return _count == 0; }

private:
  Entry _items[Capacity];
  size_t _count;
};
