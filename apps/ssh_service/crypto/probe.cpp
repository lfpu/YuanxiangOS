#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(203, "Crypto Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/syscall.h>
#include <yuanxiangos/random.h>

extern "C" int yuanxiangos_crypto_self_test(void);

namespace U = YuanxiangOS::UserABI;

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    extern int run_wire_tests();
    const int wire_result = run_wire_tests();
    if (wire_result != 0) U::exit(static_cast<uint32_t>(wire_result));
    const char wire_marker[] = "[SSH-WIRE] KEXINIT BOUNDS NEGOTIATION PASS\r\n";
    U::write_log(wire_marker, sizeof(wire_marker) - 1);
    const int result = yuanxiangos_crypto_self_test();
    if (result != 0) U::exit(static_cast<uint32_t>(result));
    const char marker[] = "[CRYPTO-PROBE] SHA256 SHA512 X25519 ED25519 CHACHA20 POLY1305 PASS\r\n";
    U::write_log(marker, sizeof(marker) - 1);
    U::exit(0);
}

extern "C" int yuanxiangos_ssh_wire_self_test();
extern "C" int yuanxiangos_ssh_packet_self_test();
extern "C" int yuanxiangos_ssh_key_exchange_self_test();
extern "C" int yuanxiangos_ssh_encrypted_packet_self_test();
extern "C" int yuanxiangos_ssh_transport_self_test();
extern "C" int yuanxiangos_ssh_server_exchange_self_test();
extern "C" int yuanxiangos_ssh_authentication_self_test();
int run_wire_tests() {
    const int result = yuanxiangos_ssh_wire_self_test();
    if (result != 0) return result;
    const int packet = yuanxiangos_ssh_packet_self_test();
    if (packet != 0) return packet;
    const int keys = yuanxiangos_ssh_key_exchange_self_test();
    if (keys != 0) return keys;
    const int encrypted = yuanxiangos_ssh_encrypted_packet_self_test();
    if (encrypted != 0) return encrypted;
    const int transport = yuanxiangos_ssh_transport_self_test();
    if (transport != 0) return transport;
    const int exchange = yuanxiangos_ssh_server_exchange_self_test();
    if (exchange != 0) return exchange;
    const int auth = yuanxiangos_ssh_authentication_self_test();
    if (auth != 0) return auth;
    const char auth_marker[] = "[SSH-AUTH] PUBLICKEY SIGNATURE REPLAY REJECTION PASS\r\n";
    U::write_log(auth_marker, sizeof(auth_marker) - 1);
    const char exchange_marker[] = "[SSH-EXCHANGE] REPLY SIGNATURE SESSION-KEYS PASS\r\n";
    U::write_log(exchange_marker, sizeof(exchange_marker) - 1);
    const char transport_marker[] = "[SSH-TRANSPORT] NEWKEYS SEQUENCE FAIL-CLOSED PASS\r\n";
    U::write_log(transport_marker, sizeof(transport_marker) - 1);
    const char encrypted_marker[] = "[SSH-AEAD] REFERENCE TAMPER REPLAY PASS\r\n";
    U::write_log(encrypted_marker, sizeof(encrypted_marker) - 1);
    const char marker[] = "[SSH-KEX] TRANSCRIPT KDF SESSION-ID PASS\r\n";
    U::write_log(marker, sizeof(marker) - 1);
    return 0;
}
