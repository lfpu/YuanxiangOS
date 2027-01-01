#include "tcp.h"

namespace YuanxiangOS::Net::TCP {
namespace {
uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
}
uint32_t get32(const uint8_t* p) {
    return (uint32_t(get16(p)) << 16) | get16(p + 2);
}
void put16(uint8_t* p, uint16_t value) {
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
}
void put32(uint8_t* p, uint32_t value) {
    put16(p, static_cast<uint16_t>(value >> 16));
    put16(p + 2, static_cast<uint16_t>(value));
}
uint32_t add_words(uint32_t sum, const uint8_t* p, uint32_t length) {
    while (length >= 2) {
        sum += get16(p);
        p += 2;
        length -= 2;
    }
    if (length) sum += uint32_t(*p) << 8;
    return sum;
}
uint16_t fold(uint32_t sum) {
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return static_cast<uint16_t>(~sum);
}
uint32_t pseudo_sum(uint32_t source, uint32_t destination, uint16_t length) {
    return (source >> 16) + (source & 0xffffu) +
           (destination >> 16) + (destination & 0xffffu) +
           6u + length;
}
}

void receive(uint32_t source_ip, uint32_t destination_ip,
             const uint8_t source_mac[6], const uint8_t* segment,
             uint16_t length, Transmit transmit) {
    if (!segment || !source_mac || !transmit || length < 20) return;
    const uint16_t header_length = uint16_t(segment[12] >> 4) * 4u;
    if (header_length < 20 || header_length > length) return;
    if (fold(add_words(pseudo_sum(source_ip, destination_ip, length), segment, length)) != 0)
        return;

    constexpr uint8_t Fin = 0x01, Syn = 0x02, Rst = 0x04, Ack = 0x10;
    const uint8_t flags = segment[13];
    if (flags & Rst) return;
    // No listener exists yet. RFC 793 closed-port reset behavior is used
    // instead of advertising an unimplemented TCP or SSH service.
    uint8_t response[20] = {};
    put16(response, get16(segment + 2));
    put16(response + 2, get16(segment));
    response[12] = 0x50;
    if (flags & Ack) {
        put32(response + 4, get32(segment + 8));
        response[13] = Rst;
    } else {
        const uint32_t payload = uint32_t(length - header_length);
        const uint32_t advance = payload + ((flags & Syn) ? 1u : 0u) +
                                 ((flags & Fin) ? 1u : 0u);
        put32(response + 8, get32(segment + 4) + advance);
        response[13] = Rst | Ack;
    }
    put16(response + 16, fold(add_words(
        pseudo_sum(destination_ip, source_ip, sizeof(response)),
        response, sizeof(response))));
    transmit(source_ip, source_mac, response, sizeof(response));
}

}
