#include "../../kernel/security/sha256.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using YuanxiangOS::Security::Sha256;

static void verify(const void* data, size_t length, const char* expected) {
    uint8_t digest[Sha256::DigestBytes] = {};
    char hex[65] = {};
    constexpr char digits[] = "0123456789abcdef";
    assert(Sha256::digest(data, length, digest));
    for (unsigned i = 0; i < Sha256::DigestBytes; ++i) {
        hex[i * 2u] = digits[digest[i] >> 4u];
        hex[i * 2u + 1u] = digits[digest[i] & 15u];
    }
    assert(std::strcmp(hex, expected) == 0);
    assert(Sha256::equal(digest, digest));
    uint8_t changed[Sha256::DigestBytes];
    std::memcpy(changed, digest, sizeof(changed));
    changed[31] ^= 1u;
    assert(!Sha256::equal(digest, changed));
}

int main() {
    verify(nullptr, 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    verify("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char multi[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    verify(multi, sizeof(multi) - 1, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    static char million[1000000];
    std::memset(million, 'a', sizeof(million));
    verify(million, sizeof(million), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    uint8_t output[32];
    assert(!Sha256::digest(nullptr, 1, output));
    assert(!Sha256::digest("abc", 3, nullptr));
    assert(!Sha256::equal(output, nullptr));
    std::puts("PASS: SHA-256 known-answer vectors, multi-block input, padding and invalid argument rejection");
    return 0;
}
