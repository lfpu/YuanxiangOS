#include "credential.h"
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/pwdbased.h>
#include <wolfssl/wolfcrypt/hash.h>

#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include <yuanxiangos/syscall.h>
namespace {
void credential_trace(const char* text) {
    size_t length = 0;
    while (text[length]) ++length;
    YuanxiangOS::UserABI::invoke(YuanxiangOS::UserABI::Call::WriteLog,
        reinterpret_cast<uintptr_t>(text), length);
}
}
#endif

namespace YuanxiangOS::Web {

bool verify_password(const Credential& credential,
                     const uint8_t* password, size_t bytes) {
    if (!valid_credential(credential) || !password || bytes == 0 ||
        bytes > Credential::MaxPasswordBytes) return false;

    uint8_t derived[Credential::DigestBytes]{};
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
    credential_trace("[WEB-KDF] BEGIN\n");
#endif
    const int result = wc_PBKDF2(
        derived, password, static_cast<int>(bytes),
        credential.salt, static_cast<int>(Credential::SaltBytes),
        static_cast<int>(credential.iterations),
        static_cast<int>(Credential::DigestBytes), WC_SHA256);
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
    credential_trace("[WEB-KDF] END\n");
#endif

    volatile uint8_t difference = 0;
    for (size_t i = 0; i < Credential::DigestBytes; ++i)
        difference = static_cast<uint8_t>(difference |
            (derived[i] ^ credential.verifier[i]));
    const bool authenticated = result == 0 && difference == 0;
    secure_clear(derived, sizeof(derived));
    return authenticated;
}

}
