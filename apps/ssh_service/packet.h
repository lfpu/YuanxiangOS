#ifndef YUANXIANGOS_SSH_PACKET_H
#define YUANXIANGOS_SSH_PACKET_H

#include "wire.h"

namespace YuanxiangOS::SSH {

// SSH binary packet framing before NEWKEYS. Encrypted packets must use
// a separate authenticated decoder; never use this parser after NEWKEYS.
constexpr uint32_t PacketAlignment = 8;
constexpr uint32_t MinPadding = 4;
constexpr uint32_t MaxPacketLength = MaxPacketBytes - 4;

enum class PacketResult { Complete, NeedMore, Invalid };

using RandomFill = bool (*)(uint8_t* output, uint32_t bytes);

PacketResult decode_plain_packet(View input, View& payload, uint32_t& consumed);
bool encode_plain_packet(View payload, uint8_t* output, uint32_t capacity,
                         RandomFill random, uint32_t& written);

}
#endif
