#include "includes.h"
#include "curve25519.h"

extern void yuanxiangos_secure_zero(void* buffer, size_t bytes);
extern void genrandom(unsigned char* buffer, unsigned int length);

static int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int decode(const char* hex, unsigned char* out, unsigned bytes) {
    for (unsigned i = 0; i != bytes; ++i) {
        int a = nibble(hex[2u * i]);
        int b = nibble(hex[2u * i + 1u]);
        if (a < 0 || b < 0) return 0;
        out[i] = (unsigned char)((a << 4) | b);
    }
    return hex[2u * bytes] == 0;
}

static int matches(const unsigned char* data, unsigned bytes, const char* hex) {
    unsigned char expected[128];
    if (bytes > sizeof(expected) || !decode(hex, expected, bytes)) return 0;
    unsigned difference = 0;
    for (unsigned i = 0; i != bytes; ++i) difference |= data[i] ^ expected[i];
    return difference == 0;
}

/* Return zero on success, otherwise the failing test number. */
int yuanxiangos_crypto_self_test(void) {
    hash_state hash;
    unsigned char digest[64];
    const unsigned char abc[] = "abc";
    if (sha256_init(&hash) != CRYPT_OK || sha256_process(&hash, abc, 3) != CRYPT_OK ||
        sha256_done(&hash, digest) != CRYPT_OK) return 1;
    if (!matches(digest, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")) return 2;
    if (sha512_init(&hash) != CRYPT_OK || sha512_process(&hash, abc, 3) != CRYPT_OK ||
        sha512_done(&hash, digest) != CRYPT_OK) return 3;
    if (!matches(digest, 64, "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f")) return 4;

    /* RFC 7748 X25519 Alice private/public key vector. */
    unsigned char scalar[32], point[32] = {9}, shared[32];
    if (!decode("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", scalar, 32)) return 5;
    dropbear_curve25519_scalarmult(shared, scalar, point);
    if (!matches(shared, 32, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a")) return 6;

    /* RFC 8032 Ed25519 test 1, empty message. Public test key only. */
    unsigned char secret[32], public_key[32], signature[64];
    unsigned long signature_length = sizeof(signature);
    if (!decode("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", secret, 32)) return 7;
    if (!decode("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", public_key, 32)) return 8;
    dropbear_ed25519_sign(abc, 0, signature, &signature_length, secret, public_key);
    if (signature_length != 64 || !matches(signature, 64, "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b")) return 9;

    if (dropbear_ed25519_verify(abc, 0, signature, 64, public_key) != 0) return 15;
    signature[0] ^= 1u;
    if (dropbear_ed25519_verify(abc, 0, signature, 64, public_key) == 0) return 16;
    signature[0] ^= 1u;
    if (dropbear_ed25519_verify(abc, 1, signature, 64, public_key) == 0) return 17;
    if (dropbear_ed25519_verify(abc, 0, signature, 63, public_key) == 0) return 18;

    /* RFC 8439 Poly1305 authentication vector. */
    unsigned char mac_key[32], mac[16];
    unsigned long mac_length = sizeof(mac);
    poly1305_state poly;
    const unsigned char message[] = "Cryptographic Forum Research Group";
    if (!decode("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b", mac_key, 32)) return 10;
    if (poly1305_init(&poly, mac_key, 32) != CRYPT_OK ||
        poly1305_process(&poly, message, sizeof(message) - 1) != CRYPT_OK ||
        poly1305_done(&poly, mac, &mac_length) != CRYPT_OK) return 11;
    if (mac_length != 16 || !matches(mac, 16, "a8061dc1305136c6c22b8baf0c0127a9")) return 12;

    /* Original ChaCha20, 64-bit nonce, zero key/nonce/counter. */
    chacha_state chacha;
    unsigned char key[32] = {0}, nonce[8] = {0}, zero[64] = {0}, cipher[64];
    if (chacha_setup(&chacha, key, sizeof(key), 20) != CRYPT_OK ||
        chacha_ivctr64(&chacha, nonce, sizeof(nonce), 0) != CRYPT_OK ||
        chacha_crypt(&chacha, zero, sizeof(zero), cipher) != CRYPT_OK) return 13;
    if (!matches(cipher, 64, "76b8e0ada0f13d90405d6ae55386bd28bdd219b8a08ded1aa836efcc8b770dc7da41597c5157488d7724e03fb8d84a376a43b8f41518a11cc387b669b2ee6586")) return 14;
    yuanxiangos_secure_zero(secret, sizeof(secret));
    yuanxiangos_secure_zero(scalar, sizeof(scalar));
    yuanxiangos_secure_zero(shared, sizeof(shared));
    return 0;
}
