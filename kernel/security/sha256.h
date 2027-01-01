#ifndef YUANXIANGOS_SECURITY_SHA256_H
#define YUANXIANGOS_SECURITY_SHA256_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::Security {

// Allocation-free SHA-256 for immutable executable identity verification.
// This implementation does not provide signature verification or Secure Boot.
class Sha256 {
public:
    static constexpr unsigned DigestBytes = 32;

    static bool digest(const void* input, size_t bytes, uint8_t* output) {
        if ((!input && bytes) || !output || bytes > UINT64_MAX / 8u) return false;
        Sha256 context;
        const auto* source = static_cast<const uint8_t*>(input);
        size_t remaining = bytes;
        while (remaining >= 64u) {
            context.transform(source);
            source += 64u;
            remaining -= 64u;
        }
        uint8_t tail[128] = {};
        for (size_t i = 0; i < remaining; ++i) tail[i] = source[i];
        tail[remaining] = 0x80u;
        const size_t padded = remaining < 56u ? 64u : 128u;
        const uint64_t bits = static_cast<uint64_t>(bytes) * 8u;
        for (unsigned i = 0; i < 8u; ++i)
            tail[padded - 1u - i] = static_cast<uint8_t>(bits >> (i * 8u));
        context.transform(tail);
        if (padded == 128u) context.transform(tail + 64u);
        for (unsigned i = 0; i < 8u; ++i)
            for (unsigned j = 0; j < 4u; ++j)
                output[i * 4u + j] = static_cast<uint8_t>(context.state_[i] >> (24u - j * 8u));
        return true;
    }

    static bool equal(const uint8_t* a, const uint8_t* b) {
        if (!a || !b) return false;
        uint8_t difference = 0;
        for (unsigned i = 0; i < DigestBytes; ++i) difference |= a[i] ^ b[i];
        return difference == 0;
    }

private:
    static constexpr uint32_t rotate(uint32_t value, unsigned count) {
        return (value >> count) | (value << (32u - count));
    }

    void transform(const uint8_t* block) {
        static constexpr uint32_t constants[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
            0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
            0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
            0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };
        uint32_t words[64];
        for (unsigned i = 0; i < 16u; ++i) {
            const unsigned j = i * 4u;
            words[i] = (static_cast<uint32_t>(block[j]) << 24u) |
                       (static_cast<uint32_t>(block[j + 1u]) << 16u) |
                       (static_cast<uint32_t>(block[j + 2u]) << 8u) |
                       static_cast<uint32_t>(block[j + 3u]);
        }
        for (unsigned i = 16u; i < 64u; ++i) {
            const uint32_t x = words[i - 15u];
            const uint32_t y = words[i - 2u];
            const uint32_t s0 = rotate(x, 7u) ^ rotate(x, 18u) ^ (x >> 3u);
            const uint32_t s1 = rotate(y, 17u) ^ rotate(y, 19u) ^ (y >> 10u);
            words[i] = words[i - 16u] + s0 + words[i - 7u] + s1;
        }
        uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (unsigned i = 0; i < 64u; ++i) {
            const uint32_t s1 = rotate(e, 6u) ^ rotate(e, 11u) ^ rotate(e, 25u);
            const uint32_t choose = (e & f) ^ (~e & g);
            const uint32_t t1 = h + s1 + choose + constants[i] + words[i];
            const uint32_t s0 = rotate(a, 2u) ^ rotate(a, 13u) ^ rotate(a, 22u);
            const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + majority;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    uint32_t state_[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
};

}
#endif
