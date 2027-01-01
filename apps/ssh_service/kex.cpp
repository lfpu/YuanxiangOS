#include "kex.h"

namespace YuanxiangOS::SSH {
namespace {
const char* const supported[10] = {
    "curve25519-sha256",
    "ssh-ed25519",
    "chacha20-poly1305@openssh.com",
    "chacha20-poly1305@openssh.com",
    "hmac-sha2-256",
    "hmac-sha2-256",
    "none",
    "none",
    "",
    ""
};

View text_view(const char* text) {
    uint32_t length = 0;
    while (text[length]) ++length;
    return {reinterpret_cast<const uint8_t*>(text), length};
}

View first_name(View list) {
    uint32_t length = 0;
    while (length < list.size && list.data[length] != ',') ++length;
    return {list.data, length};
}
}

bool parse_kexinit(View payload, KexProposal& proposal) {
    proposal = {};
    if (payload.size > MaxPacketBytes) return false;
    Reader reader(payload);
    KexProposal parsed = {};
    uint8_t type = 0;
    View cookie = {};
    if (!reader.byte(type) || type != 20 || !reader.bytes(16, cookie)) return false;
    for (unsigned i = 0; i != 10; ++i) {
        if (!reader.string(parsed.algorithms[i], MaxNameListBytes)) return false;
        if (!valid_name_list(parsed.algorithms[i], i >= 8)) return false;
    }
    uint32_t reserved = 0;
    if (!reader.boolean(parsed.first_packet_follows) || !reader.uint32(reserved) || reserved != 0 || !reader.done()) return false;
    proposal = parsed;
    return true;
}

bool build_kexinit(Writer& writer, View cookie) {
    if (cookie.size != 16 || !cookie.data) return false;
    if (!writer.byte(20) || !writer.bytes(cookie)) return false;
    for (const char* algorithm : supported) {
        if (!writer.text(algorithm)) return false;
    }
    return writer.boolean(false) && writer.uint32(0);
}

bool negotiate(const KexProposal& client, bool& discard_guessed_packet) {
    discard_guessed_packet = false;
    for (unsigned i = 0; i != 8; ++i) {
        // ChaCha20-Poly1305 provides integrated authentication. SSH MAC
        // name lists do not select a separate MAC for this AEAD cipher.
        if (i == 4 || i == 5) continue;
        if (!contains_name(client.algorithms[i], text_view(supported[i]))) return false;
    }
    if (client.first_packet_follows) {
        discard_guessed_packet = !equal_text(first_name(client.algorithms[0]), supported[0]) ||
                                 !equal_text(first_name(client.algorithms[1]), supported[1]);
    }
    return true;
}

}
