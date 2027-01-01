#include "handshake.h"
#include "kex.h"
#include <yuanxiangos/system_brand.h>

extern "C" void yuanxiangos_secure_zero(void*, size_t);

namespace YuanxiangOS::SSH {
namespace {
constexpr char Identification[] = "SSH-2.0-" YUANXIANGOS_PRODUCT_SSH_SOFTWARE;
constexpr char IdentificationLine[] = "SSH-2.0-" YUANXIANGOS_PRODUCT_SSH_SOFTWARE "\r\n";

struct KeyGuard {
    SessionKeys keys = {};
    ~KeyGuard() { yuanxiangos_secure_zero(&keys, sizeof(keys)); }
};

bool exchange(SocketStream& stream, Transport& transport,
              const HostIdentity& identity, HandshakeWorkspace& work,
              uint8_t (&session_id)[32], uint32_t deadline) {
    if (!stream.send_all({reinterpret_cast<const uint8_t*>(IdentificationLine), sizeof(IdentificationLine) - 1}, deadline)) return false;
    uint32_t identification_length = 0;
    if (!stream.identification(work.client_identification, sizeof(work.client_identification), identification_length, deadline)) return false;

    uint8_t cookie[16] = {};
    if (!hardware_random_fill(cookie, sizeof(cookie))) return false;
    Writer proposal_writer(work.server_kexinit, sizeof(work.server_kexinit));
    if (!build_kexinit(proposal_writer, {cookie, sizeof(cookie)})) return false;
    const View server_proposal = proposal_writer.result();
    if (!stream.send_packet(transport, server_proposal, deadline)) return false;

    View message = {};
    if (!stream.receive_packet(transport, message, deadline) || message.size > sizeof(work.client_kexinit)) return false;
    for (uint32_t i = 0; i != message.size; ++i) work.client_kexinit[i] = message.data[i];
    const View client_proposal = {work.client_kexinit, message.size};
    KexProposal parsed = {};
    bool discard_guess = false;
    if (!parse_kexinit(client_proposal, parsed) || !negotiate(parsed, discard_guess)) return false;
    if (discard_guess && !stream.receive_packet(transport, message, deadline)) return false;

    if (!stream.receive_packet(transport, message, deadline)) return false;
    Reader request(message);
    uint8_t type = 0;
    View public_key = {};
    if (!request.byte(type) || type != 30 || !request.string(public_key, 32) || public_key.size != 32 || !request.done()) return false;

    ExchangeTranscript transcript = {};
    transcript.client_identification = {work.client_identification, identification_length};
    transcript.server_identification = {reinterpret_cast<const uint8_t*>(Identification), sizeof(Identification) - 1};
    transcript.client_kexinit = client_proposal;
    transcript.server_kexinit = server_proposal;
    transcript.client_public = public_key;

    KeyGuard pending;
    uint32_t reply_length = 0;
    if (!server_exchange(transcript, identity, hardware_random_fill, work.reply, sizeof(work.reply), reply_length, session_id, pending.keys)) return false;
    if (!transport.prepare_keys(pending.keys)) return false;
    if (!stream.send_packet(transport, {work.reply, reply_length}, deadline)) return false;
    const uint8_t newkeys[] = {21};
    if (!stream.send_packet(transport, {newkeys, sizeof(newkeys)}, deadline)) return false;
    if (!stream.receive_packet(transport, message, deadline)) return false;
    return message.size == 1 && message.data[0] == 21 && transport.established();
}
}

bool handshake(SocketStream& stream, Transport& transport,
               const HostIdentity& identity, HandshakeWorkspace& workspace,
               uint8_t (&session_id)[32], uint32_t deadline) {
    yuanxiangos_secure_zero(session_id, sizeof(session_id));
    const bool ok = exchange(stream, transport, identity, workspace, session_id, deadline);
    yuanxiangos_secure_zero(&workspace, sizeof(workspace));
    if (!ok) {
        transport.fail();
        stream.clear();
        yuanxiangos_secure_zero(session_id, sizeof(session_id));
    }
    return ok;
}

}
