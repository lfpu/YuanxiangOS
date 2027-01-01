#include "system_brand.h"
#ifndef YUANXIANGOS_SHELL_H
#define YUANXIANGOS_SHELL_H
#include "network.h"

namespace YuanxiangOS::Shell {
struct Result {
    const char* text;
    uint32_t size;
    uint32_t status;
};

inline uint32_t length(const char* text) {
    uint32_t n = 0;
    while (text[n]) ++n;
    return n;
}
inline Result message(const char* text, uint32_t status = 0) {
    return {text, length(text), status};
}
inline bool equals(const char* input, uint32_t size, const char* expected) {
    if (size != length(expected)) return false;
    for (uint32_t i = 0; i < size; ++i) if (input[i] != expected[i]) return false;
    return true;
}
inline void append(char* output, uint32_t& offset, const char* text) {
    while (*text) output[offset++] = *text++;
}
inline void decimal(char* output, uint32_t& offset, uint32_t value) {
    char digits[10];
    unsigned count = 0;
    do { digits[count++] = static_cast<char>('0' + value % 10u); value /= 10u; } while (value);
    while (count) output[offset++] = digits[--count];
}
inline void ipv4(char* output, uint32_t& offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        decimal(output, offset, (value >> (24u - i * 8u)) & 255u);
        if (i != 3) output[offset++] = '.';
    }
}

// Shared command core. No transport, GUI, allocation or privileged operations.
// The caller owns the output buffer and selects the compatibility profile.
inline Result execute(const char* input, uint32_t size, char (&output)[128], bool extended = false) {
    if (equals(input, size, "version")) {
#if defined(__x86_64__)
        return message(YUANXIANGOS_PRODUCT_RELEASE " (AMD64)\n");
#else
        return message(YUANXIANGOS_PRODUCT_RELEASE " (i386)\n");
#endif
    }
    if (equals(input, size, "help")) {
        return message(extended ? "Available commands: help, version, netstat, uptime, clear, exit\n" : "Available commands: help, version, netstat\n");
    }
    if (equals(input, size, "netstat")) {
#if defined(__x86_64__)
        UserABI::Network::Status current = {};
        const int32_t result = UserABI::Network::status(current);
        if (result == UserABI::NotImplemented) return message("Network stack not enabled\n", 1);
        if (result == UserABI::Network::NoNetworkAdapter) return message("No supported network adapter\n", 1);
        if (result == UserABI::Network::NetworkUnavailable) return message("Network stack not initialized\nCheck boot configuration and hardware randomness.\n", 1);
        if (result != 0) return message("Network status query failed\n", 1);
        uint32_t n = 0;
        append(output, n, "IPv4: ");
        ipv4(output, n, current.address);
        append(output, n, "\nGateway: ");
        ipv4(output, n, current.gateway);
        append(output, n, current.link_up ? "\nLink: up\n" : "\nLink: down\n");
        if (extended) {
            append(output, n, !current.link_up ? "Status: disconnected\n" : !current.address ? "Status: waiting for DHCP\n" : "Status: ready\n");
        }
        output[n] = 0;
        return {output, n, 0};
#else
        return message("Network unavailable\n", 1);
#endif
    }
    if (extended && equals(input, size, "uptime")) {
        uint32_t n = 0;
        append(output, n, "Uptime: ");
        decimal(output, n, UserABI::ticks() / 100u);
        append(output, n, " seconds\n");
        output[n] = 0;
        return {output, n, 0};
    }
    return message("Unsupported command. Use help.\n", 127);
}
}
#endif
