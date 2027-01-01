#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(210, "TLS Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/syscall.h>
#include <yuanxiangos/random.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>

extern "C" size_t yuanxiangos_tls_heap_used() noexcept;
extern "C" size_t yuanxiangos_tls_heap_peak() noexcept;
extern "C" int yuanxiangos_tls_time_ready(void);

static unsigned char output[777];

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    namespace U = YuanxiangOS::UserABI;
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u || U::abi_version() != U::Version) U::exit(10);
    if (yuanxiangos_tls_time_ready()) U::exit(11);
    if (yuanxiangos_tls_heap_used() != 0) U::exit(12);
    if (U::get_random(output, 0) != U::InvalidArgument) U::exit(13);
    if (U::get_random(output, 257) != U::InvalidArgument) U::exit(14);
    const int32_t result = U::get_random(output, 256);
    if (result != 256 && result != U::RandomUnavailable) U::exit(15);
    const bool entropy_available = result == 256;
    if (entropy_available && U::get_random(nullptr, 16) != U::BadAddress) U::exit(16);

    if (wolfSSL_Init() != WOLFSSL_SUCCESS) U::exit(17);
    const size_t baseline = yuanxiangos_tls_heap_used();
    for (unsigned int round = 0; round < 32; ++round) {
        WC_RNG rng = {};
        if (wc_InitRng(&rng) != 0) U::exit(18);
        for (auto& value : output) value = 0xa5;
        const int ret = wc_RNG_GenerateBlock(&rng, output, sizeof(output));
        if (entropy_available) {
            if (ret != 0) U::exit(19);
            bool different = false;
            for (size_t i = 1; i < sizeof(output); ++i)
                if (output[i] != output[0]) different = true;
            if (!different) U::exit(20);
        } else {
            if (ret == 0) U::exit(21);
            for (auto value : output) if (value != 0) U::exit(22);
        }
        volatile unsigned char* clear = output;
        for (size_t i = 0; i < sizeof(output); ++i) clear[i] = 0;
        if (wc_FreeRng(&rng) != 0) U::exit(23);
        if (yuanxiangos_tls_heap_used() != baseline) U::exit(24);
        U::yield();
    }
    for (unsigned int round = 0; round < 32; ++round) {
        WOLFSSL_METHOD* method = wolfTLSv1_3_server_method();
        if (!method) U::exit(25);
        WOLFSSL_CTX* ctx = wolfSSL_CTX_new(method);
        if (!ctx) U::exit(26);
        WOLFSSL* session = wolfSSL_new(ctx);
        if (session) { wolfSSL_free(session); U::exit(27); }
        wolfSSL_CTX_free(ctx);
        if (yuanxiangos_tls_heap_used() != baseline) U::exit(28);
    }
    if (wolfSSL_Cleanup() != WOLFSSL_SUCCESS) U::exit(29);
    if (yuanxiangos_tls_heap_used() != 0 || yuanxiangos_tls_heap_peak() == 0) U::exit(30);
    if (yuanxiangos_tls_time_ready()) U::exit(31);
    if (entropy_available) {
        static constexpr char message[] = "[TLS-PROBE] RING3 RNG SUCCESS AND LIFECYCLE PASS\n";
        U::invoke(U::Call::WriteLog, reinterpret_cast<uintptr_t>(message), sizeof(message)-1);
    } else {
        static constexpr char message[] = "[TLS-PROBE] RING3 RNG UNAVAILABLE FAIL-CLOSED PASS\n";
        U::invoke(U::Call::WriteLog, reinterpret_cast<uintptr_t>(message), sizeof(message)-1);
    }
    U::exit(0);
}
