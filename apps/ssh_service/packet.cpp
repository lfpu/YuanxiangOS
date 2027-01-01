#include "packet.h"

namespace YuanxiangOS::SSH {

PacketResult decode_plain_packet(View input, View& payload, uint32_t& consumed) {
    payload = {};
    consumed = 0;
    if (input.size && !input.data) return PacketResult::Invalid;
    if (input.size < 4) return PacketResult::NeedMore;
    Reader reader(input);
    uint32_t packet_length = 0;
    if (!reader.uint32(packet_length)) return PacketResult::Invalid;
    if (packet_length < 12 || packet_length > MaxPacketLength ||
        (packet_length + 4u) % PacketAlignment != 0) return PacketResult::Invalid;
    if (input.size < 5) return PacketResult::NeedMore;
    uint8_t padding = 0;
    if (!reader.byte(padding) || padding < MinPadding ||
        uint32_t(padding) + 1u >= packet_length) return PacketResult::Invalid;
    const uint32_t total = packet_length + 4u;
    if (input.size < total) return PacketResult::NeedMore;
    payload = {input.data + 5, packet_length - padding - 1u};
    consumed = total;
    return PacketResult::Complete;
}

bool encode_plain_packet(View payload, uint8_t* output, uint32_t capacity,
                         RandomFill random, uint32_t& written) {
    written = 0;
    if (!payload.data || !payload.size || payload.size > MaxPacketLength - 5u || !output || !random) return false;
    uint32_t padding = PacketAlignment - ((payload.size + 5u) % PacketAlignment);
    if (padding < MinPadding) padding += PacketAlignment;
    const uint32_t packet_length = 1u + payload.size + padding;
    const uint32_t total = packet_length + 4u;
    if (packet_length > MaxPacketLength || total > capacity) return false;
    Writer writer(output, capacity);
    if (!writer.uint32(packet_length) || !writer.byte(static_cast<uint8_t>(padding)) || !writer.bytes(payload)) return false;
    if (!random(output + 5u + payload.size, padding)) {
        volatile uint8_t* clear = output;
        for (uint32_t i = 0; i != total; ++i) clear[i] = 0;
        return false;
    }
    written = total;
    return true;
}

}
