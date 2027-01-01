#include "wire.h"
#include "kex.h"

namespace S = YuanxiangOS::SSH;

extern "C" int yuanxiangos_ssh_wire_self_test() {
    uint8_t buffer[1024] = {};
    uint8_t cookie[16] = {};
    S::Writer writer(buffer, sizeof(buffer));
    if (!S::build_kexinit(writer, {cookie, sizeof(cookie)})) return 30;
    const S::View payload = writer.result();
    S::KexProposal proposal = {};
    if (!S::parse_kexinit(payload, proposal)) return 31;
    bool discard = true;
    if (!S::negotiate(proposal, discard) || discard) return 32;
    for (uint32_t i = 0; i < payload.size; ++i) {
        if (S::parse_kexinit({payload.data, i}, proposal)) return 33;
    }
    if (S::parse_kexinit({payload.data, payload.size + 1}, proposal)) return 34;
    if (!S::parse_kexinit(payload, proposal)) return 35;
    const uint8_t unsupported[] = "unsupported-kex";
    proposal.algorithms[0] = {unsupported, sizeof(unsupported) - 1};
    if (S::negotiate(proposal, discard)) return 36;
    if (!S::parse_kexinit(payload, proposal)) return 37;
    const uint8_t guessed[] = "other-kex,curve25519-sha256";
    proposal.algorithms[0] = {guessed, sizeof(guessed) - 1};
    proposal.first_packet_follows = true;
    if (!S::negotiate(proposal, discard) || !discard) return 38;

    const uint8_t overflow[] = {255, 255, 255, 255, 0};
    S::Reader reader({overflow, sizeof(overflow)});
    S::View value = {};
    if (reader.string(value) || reader.valid()) return 39;
    S::Writer tiny(buffer, 3);
    if (tiny.uint32(1) || tiny.valid()) return 40;
    const uint8_t number[] = {0, 0x80, 1};
    const uint8_t encoded[] = {0, 0, 0, 3, 0, 0x80, 1};
    S::Writer mpint(buffer, sizeof(buffer));
    if (!mpint.positive_mpint({number, sizeof(number)}) || !S::equal(mpint.result(), {encoded, sizeof(encoded)})) return 41;
    const uint8_t bad_list[] = "a,,b";
    if (S::valid_name_list({bad_list, sizeof(bad_list) - 1})) return 42;
    const uint8_t good_list[] = "abc,def";
    const uint8_t partial[] = "ab";
    if (S::contains_name({good_list, sizeof(good_list) - 1}, {partial, sizeof(partial) - 1})) return 43;
    const uint8_t identification[] = "SSH-2.0-OpenSSH_test";
    if (!S::valid_identification({identification, sizeof(identification) - 1})) return 44;
    const uint8_t invalid_identification[] = "SSH-2.0-\r\n";
    if (S::valid_identification({invalid_identification, sizeof(invalid_identification) - 1})) return 45;
    return 0;
}
