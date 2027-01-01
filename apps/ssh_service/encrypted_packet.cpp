#include "encrypted_packet.h"

extern "C" {
#include "tomcrypt.h"
void yuanxiangos_secure_zero(void*, size_t);
}

// LibTomCrypt's function-like byte macro conflicts with SSH Writer::byte.
#ifdef byte
#undef byte
#endif

namespace YuanxiangOS::SSH {
namespace {
constexpr uint32_t PacketLimit = 1u << 20;

void nonce_for(uint32_t sequence, uint8_t (&nonce)[8]) {
    for (unsigned i = 0; i != 4; ++i) nonce[i] = 0;
    for (unsigned i = 0; i != 4; ++i) nonce[4 + i] = static_cast<uint8_t>(sequence >> (24u - 8u * i));
}

bool crypt(const uint8_t* key, uint32_t sequence, uint64_t counter, const uint8_t* input, uint8_t* output, uint32_t length) {
    chacha_state state = {};
    uint8_t nonce[8];
    nonce_for(sequence, nonce);
    const bool ok = chacha_setup(&state, key, 32, 20) == CRYPT_OK &&
        chacha_ivctr64(&state, nonce, sizeof(nonce), counter) == CRYPT_OK &&
        chacha_crypt(&state, input, length, output) == CRYPT_OK;
    yuanxiangos_secure_zero(&state, sizeof(state));
    return ok;
}

bool authenticate(const uint8_t* key, uint32_t sequence, View ciphertext, uint8_t (&tag)[16]) {
    uint8_t zero[32] = {}, poly_key[32] = {};
    poly1305_state state = {};
    unsigned long length = sizeof(tag);
    const bool ok = crypt(key, sequence, 0, zero, poly_key, sizeof(poly_key)) &&
        poly1305_init(&state, poly_key, sizeof(poly_key)) == CRYPT_OK &&
        poly1305_process(&state, ciphertext.data, ciphertext.size) == CRYPT_OK &&
        poly1305_done(&state, tag, &length) == CRYPT_OK && length == sizeof(tag);
    yuanxiangos_secure_zero(poly_key, sizeof(poly_key));
    yuanxiangos_secure_zero(&state, sizeof(state));
    return ok;
}

bool tag_matches(const uint8_t* a, const uint8_t* b) {
    uint8_t difference = 0;
    for (unsigned i = 0; i != 16; ++i) difference |= a[i] ^ b[i];
    return difference == 0;
}
}

PacketCipher::~PacketCipher() { clear(); }

void PacketCipher::clear() {
    yuanxiangos_secure_zero(key_, sizeof(key_));
    active_ = false;
    sequence_ = packets_ = 0;
}

bool PacketCipher::initialize(View key, uint32_t sequence) {
    if (active_) return false;
    clear();
    if (!key.data || key.size != sizeof(key_) || sequence == UINT32_MAX) return false;
    for (unsigned i = 0; i != sizeof(key_); ++i) key_[i] = key.data[i];
    sequence_ = sequence;
    active_ = true;
    return true;
}

bool PacketCipher::seal(View payload, uint8_t* output, uint32_t capacity, RandomFill random, uint32_t& written) {
    written = 0;
    if (!active_ || packets_ >= PacketLimit || sequence_ == UINT32_MAX || !output || !random ||
        !payload.data || !payload.size || payload.size > MaxPacketLength - 5u) return false;
    // OpenSSH AEAD aligns the encrypted body, excluding the four-byte length.
    uint32_t padding = 8u - ((payload.size + 1u) % 8u);
    if (padding < 4u) padding += 8u;
    const uint32_t body = 1u + payload.size + padding;
    const uint32_t total = body + 4u;
    if (body > MaxPacketLength || capacity < total + AuthenticationTagBytes) return false;
    Writer writer(output, capacity);
    if (!writer.uint32(body) || !writer.byte(static_cast<uint8_t>(padding)) || !writer.bytes(payload)) return false;
    uint8_t tag[16] = {};
    const bool ok = random(output + 5u + payload.size, padding) &&
        crypt(key_ + 32, sequence_, 0, output, output, 4) &&
        crypt(key_, sequence_, 1, output + 4, output + 4, body) &&
        authenticate(key_, sequence_, {output, total}, tag);
    if (!ok) {
        yuanxiangos_secure_zero(output, total + AuthenticationTagBytes);
        clear();
        return false;
    }
    for (unsigned i = 0; i != sizeof(tag); ++i) output[total + i] = tag[i];
    ++sequence_;
    ++packets_;
    written = total + AuthenticationTagBytes;
    return true;
}

PacketResult PacketCipher::open(View input, uint8_t* plaintext, uint32_t capacity, View& payload, uint32_t& consumed) {
    payload = {};
    consumed = 0;
    if (!active_ || packets_ >= PacketLimit || sequence_ == UINT32_MAX || (input.size && !input.data)) {
        clear();
        return PacketResult::Invalid;
    }
    if (input.size < 4) return PacketResult::NeedMore;
    uint8_t length_bytes[4] = {};
    uint32_t body = 0;
    if (!crypt(key_ + 32, sequence_, 0, input.data, length_bytes, 4)) {
        clear(); return PacketResult::Invalid;
    }
    Reader reader({length_bytes, sizeof(length_bytes)});
    if (!reader.uint32(body) || body < 8 || body > MaxPacketLength || body % 8u) {
        clear(); return PacketResult::Invalid;
    }
    const uint32_t total = body + 4u;
    if (input.size < total + AuthenticationTagBytes) return PacketResult::NeedMore;
    if (!plaintext || capacity < body) { clear(); return PacketResult::Invalid; }
    uint8_t expected[16] = {};
    // Authenticate the encrypted length and body before releasing plaintext.
    if (!authenticate(key_, sequence_, {input.data, total}, expected) ||
        !tag_matches(expected, input.data + total)) {
        clear(); return PacketResult::Invalid;
    }
    if (!crypt(key_, sequence_, 1, input.data + 4, plaintext, body)) {
        yuanxiangos_secure_zero(plaintext, body);
        clear(); return PacketResult::Invalid;
    }
    const uint32_t padding = plaintext[0];
    if (padding < 4 || padding + 1u >= body) {
        yuanxiangos_secure_zero(plaintext, body);
        clear(); return PacketResult::Invalid;
    }
    payload = {plaintext + 1, body - padding - 1u};
    consumed = total + AuthenticationTagBytes;
    ++sequence_;
    ++packets_;
    return PacketResult::Complete;
}

}
