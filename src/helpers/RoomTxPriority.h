#pragma once

#include <stdint.h>

// PacketQueue selects the smallest numeric priority first. Repeater direct
// traffic uses 0 and flood forwarding can rise with path depth (up to 63).
// Room work must never outrank any Repeater packet, so reserve 0xFE for it.
static const uint8_t ROOM_TX_PRIORITY = 0xFE;
static_assert(ROOM_TX_PRIORITY > 63, "Room TX must remain below all Repeater forwarding priorities");
