#include "ipv4.h"
#include "link.h"
#include "tcp.h"

namespace YuanxiangOS::Net::IPv4 {
namespace {
constexpr unsigned EthernetBytes = 14;
constexpr unsigned ArpBytes = 28;
constexpr unsigned IPv4Bytes = 20;
constexpr unsigned IcmpBytes = 8;
constexpr unsigned RxBudget = 8;
uint32_t local_address = 0, local_mask = 0, local_gateway = 0;
uint8_t local_mac[6] = {};
uint8_t reply[Link::MaxFrameBytes];

uint16_t get16(const uint8_t* p) { return uint16_t((uint16_t(p[0]) << 8) | p[1]); }
uint32_t get32(const uint8_t* p) { return (uint32_t(get16(p)) << 16) | get16(p + 2); }
void put16(uint8_t* p, uint16_t x) { p[0] = uint8_t(x >> 8); p[1] = uint8_t(x); }
void put32(uint8_t* p, uint32_t x) { put16(p, uint16_t(x >> 16)); put16(p + 2, uint16_t(x)); }
void copy(uint8_t* out, const uint8_t* in, unsigned length) {
    for (unsigned i = 0; i < length; ++i) out[i] = in[i];
}
bool equal(const uint8_t* a, const uint8_t* b, unsigned length) {
    for (unsigned i = 0; i < length; ++i) if (a[i] != b[i]) return false;
    return true;
}
bool valid_source_mac(const uint8_t* mac) {
    uint8_t nonzero = 0;
    for (unsigned i = 0; i < 6; ++i) nonzero |= mac[i];
    return nonzero && !(mac[0] & 1u) && !equal(mac, local_mac, 6);
}
bool valid_unicast(uint32_t ip) {
    const uint32_t first = ip >> 24;
    return first != 0 && first != 127 && first < 224;
}
uint16_t checksum(const uint8_t* p, unsigned length) {
    uint32_t sum = 0;
    for (; length >= 2; length -= 2, p += 2) sum += get16(p);
    if (length) sum += uint32_t(*p) << 8;
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return uint16_t(~sum);
}
void set_ethernet(const uint8_t* destination, uint16_t type) {
    copy(reply, destination, 6);
    copy(reply + 6, local_mac, 6);
    put16(reply + 12, type);
}
void receive_arp(const uint8_t* frame, unsigned length) {
    constexpr uint8_t broadcast[6] = {255, 255, 255, 255, 255, 255};
    if (length < EthernetBytes + ArpBytes ||
        (!equal(frame, local_mac, 6) && !equal(frame, broadcast, 6))) return;
    const auto* arp = frame + EthernetBytes;
    if (get16(arp) != 1 || get16(arp + 2) != 0x0800 || arp[4] != 6 || arp[5] != 4 ||
        get16(arp + 6) != 1 || !equal(arp + 8, frame + 6, 6) || get32(arp + 24) != local_address) return;
    const uint32_t sender = get32(arp + 14);
    if (sender && !valid_unicast(sender)) return;
    set_ethernet(frame + 6, 0x0806);
    auto* out = reply + EthernetBytes;
    put16(out, 1); put16(out + 2, 0x0800);
    out[4] = 6; out[5] = 4; put16(out + 6, 2);
    copy(out + 8, local_mac, 6); put32(out + 14, local_address);
    copy(out + 18, arp + 8, 6); put32(out + 24, sender);
    Link::transmit(reply, EthernetBytes + ArpBytes);
}
void receive_icmp(const uint8_t* frame, unsigned length) {
    if (length < EthernetBytes + IPv4Bytes + IcmpBytes || !equal(frame, local_mac, 6)) return;
    const auto* ip = frame + EthernetBytes;
    const unsigned total = get16(ip + 2);
    // No IP options or fragmented datagrams in this first implementation.
    if (ip[0] != 0x45 || total < IPv4Bytes + IcmpBytes || total > length - EthernetBytes ||
        (get16(ip + 6) & 0xbfffu) || !ip[8] || ip[9] != 1 || checksum(ip, IPv4Bytes) ||
        get32(ip + 16) != local_address) return;
    const uint32_t source = get32(ip + 12);
    if (!valid_unicast(source) || source == local_address) return;
    if (local_mask && (source & local_mask) == (local_address & local_mask) &&
        (source | local_mask) == UINT32_MAX) return;
    const auto* icmp = ip + IPv4Bytes;
    const unsigned payload = total - IPv4Bytes;
    if (icmp[0] != 8 || icmp[1] != 0 || checksum(icmp, payload)) return;
    // Reply to the ingress Ethernet peer; no route lookup or forwarding here.
    set_ethernet(frame + 6, 0x0800);
    auto* out = reply + EthernetBytes;
    out[0] = 0x45; out[1] = 0; put16(out + 2, uint16_t(total));
    put16(out + 4, 0); put16(out + 6, 0x4000);
    out[8] = 64; out[9] = 1; put16(out + 10, 0);
    put32(out + 12, local_address); put32(out + 16, source);
    put16(out + 10, checksum(out, IPv4Bytes));
    auto* echo = out + IPv4Bytes;
    copy(echo, icmp, payload);
    echo[0] = 0; put16(echo + 2, 0); put16(echo + 2, checksum(echo, payload));
    Link::transmit(reply, uint16_t(EthernetBytes + total));
}
bool transmit_tcp(uint32_t destination, const uint8_t mac[6],
                  const uint8_t* segment, uint16_t length) {
    if (!local_address || !segment || length < 20 || length > 1480) return false;
    set_ethernet(mac, 0x0800);
    auto* ip = reply + EthernetBytes;
    const uint16_t total = IPv4Bytes + length;
    ip[0] = 0x45; ip[1] = 0;
    put16(ip + 2, total);
    put16(ip + 4, 0);
    put16(ip + 6, 0x4000);
    ip[8] = 64; ip[9] = 6;
    put16(ip + 10, 0);
    put32(ip + 12, local_address);
    put32(ip + 16, destination);
    put16(ip + 10, checksum(ip, IPv4Bytes));
    copy(ip + IPv4Bytes, segment, length);
    return Link::transmit(reply, EthernetBytes + total);
}

void receive_tcp(const uint8_t* frame, unsigned length) {
    if (length < EthernetBytes + IPv4Bytes + 20 || !equal(frame, local_mac, 6)) return;
    const auto* ip = frame + EthernetBytes;
    const unsigned total = get16(ip + 2);
    if (ip[0] != 0x45 || total < IPv4Bytes + 20 || total > length - EthernetBytes ||
        (get16(ip + 6) & 0xbfffu) || !ip[8] || ip[9] != 6 ||
        checksum(ip, IPv4Bytes) || get32(ip + 16) != local_address) return;
    const uint32_t source = get32(ip + 12);
    if (!valid_unicast(source) || source == local_address) return;
    if (local_mask && (source & local_mask) == (local_address & local_mask) &&
        (source | local_mask) == UINT32_MAX) return;
    TCP::receive(source, local_address, frame + 6, ip + IPv4Bytes,
                 static_cast<uint16_t>(total - IPv4Bytes), transmit_tcp);
}
void receive(const uint8_t* frame, uint16_t length) {
    if (!local_address || length < EthernetBytes || length > Link::MaxFrameBytes ||
        !valid_source_mac(frame + 6)) return;
    switch (get16(frame + 12)) {
        case 0x0806: receive_arp(frame, length); break;
        case 0x0800:
            if (length >= EthernetBytes + IPv4Bytes) {
                if (frame[EthernetBytes + 9] == 6) receive_tcp(frame, length);
                else if (frame[EthernetBytes + 9] == 1) receive_icmp(frame, length);
            }
            break;
        default: break;
    }
}
}

void configure(uint32_t ip, uint32_t mask, uint32_t router) {
    if (!valid_unicast(ip)) { local_address = local_mask = local_gateway = 0; return; }
    local_address = ip;
    local_mask = mask;
    local_gateway = router;
}
static bool read_decimal(const char*& p, const char* end, unsigned max_digits,
                         unsigned limit, unsigned& value) {
    unsigned digits = 0;
    value = 0;
    while (p != end) {
        const unsigned digit = static_cast<unsigned>(*p - '0');
        if (digit > 9u) break;
        if (++digits > max_digits) return false;
        value = 10u * value + digit;
        ++p;
    }
    return digits != 0 && value <= limit;
}

bool configure_from_boot(const char* command_line) {
    configure(0, 0, 0);
    if (!command_line) return false;

    const auto space = [](char c) { return c == ' ' || c == '\t'; };
    bool seen = false;
    uint32_t ip = 0, mask = 0;
    const char* cursor = command_line;
    while (*cursor) {
        if (space(*cursor)) { ++cursor; continue; }
        const char* p = cursor;
        while (*cursor && !space(*cursor)) ++cursor;
        const char* end = cursor;
        const char* key = "net.ipv4=";
        while (p != end && *key && *p == *key) {
            ++p;
            ++key;
        }
        if (*key) continue;
        if (seen) return false;
        seen = true;

        // Parse four octets, followed by the CIDR prefix.
        for (unsigned field = 0; field < 4; ++field) {
            unsigned octet = 0;
            if (!read_decimal(p, end, 3, 255, octet) || p == end || *p++ != (field == 3 ? '/' : '.')) return false;
            ip = (ip << 8) | octet;
        }
        unsigned prefix = 0;
        if (!read_decimal(p, end, 2, 32, prefix) || p != end || prefix == 0 || !valid_unicast(ip)) return false;
        mask = UINT32_MAX << (32u - prefix);
        const uint32_t host = ip & ~mask;
        if (prefix <= 30 && (host == 0 || host == ~mask)) return false;
    }
    if (!seen) return false;
    // Reject conflicting static IPv4 and DHCP options.
    const char* option = command_line;
    while (*option) {
        while (*option == ' ' || *option == '\t') ++option;
        if (!*option) break;
        const char* start = option;
        while (*option && *option != ' ' && *option != '\t') ++option;
        const char* key = "net.dhcp=";
        while (start != option && *key && *start == *key) { ++start; ++key; }
        if (!*key) return false;
    }
    configure(ip, mask, 0); // No default route in the static ARP/ICMP milestone.
    return true;
}

bool dhcp_requested(const char* command_line) {
    if (!command_line) return false;
    bool seen = false;
    const char* cursor = command_line;
    while (*cursor) {
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (!*cursor) break;
        const char* start = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\t') ++cursor;
        const char* end = cursor;
        const char* p = start;
        const char* key = "net.ipv4=";
        while (p != end && *key && *p == *key) { ++p; ++key; }
        if (!*key) return false;
        p = start;
        key = "net.dhcp=";
        while (p != end && *key && *p == *key) { ++p; ++key; }
        if (*key) continue;
        if (seen || p == end || *p++ != '1' || p != end) return false;
        seen = true;
    }
    return seen;
}


// Default DHCP policy is used only when no explicit IPv4 or DHCP option exists.
// Malformed or conflicting explicit configuration must not silently enable DHCP.
bool default_dhcp_requested(const char* command_line) {
    if (!command_line) return true;
    const char* cursor = command_line;
    while (*cursor) {
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (!*cursor) break;
        const char* start = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\t') ++cursor;
        const char* keys[] = {"net.ipv4=", "net.dhcp="};
        for (const char* key : keys) {
            const char* p = start;
            while (p != cursor && *key && *p == *key) { ++p; ++key; }
            if (!*key) return false;
        }
    }
    return true;
}
uint32_t address() { return local_address; }
uint32_t netmask() { return local_mask; }
uint32_t gateway() { return local_gateway; }
void poll() {
    if (Link::mac_address(local_mac)) Link::poll(receive, RxBudget);
}

}
