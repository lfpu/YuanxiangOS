#ifndef YUANXIANGOS_SSH_SERVER_EXCHANGE_H
#define YUANXIANGOS_SSH_SERVER_EXCHANGE_H
#include "key_exchange.h"
#include "packet.h"

namespace YuanxiangOS::SSH {

struct HostIdentity {
    uint8_t secret[32];
    uint8_t public_key[32];
};

bool validate_host_identity(const HostIdentity& identity);

// Perform the server side of the initial curve25519-sha256 exchange.
// The caller supplies a provisioned host identity and actual transcript.
// Reply is SSH_MSG_KEX_ECDH_REPLY, not a complete transport packet.
bool server_exchange(const ExchangeTranscript& transcript,
                     const HostIdentity& identity,
                     RandomFill random,
                     uint8_t* output, uint32_t capacity, uint32_t& written,
                     uint8_t (&session_id)[32], SessionKeys& keys);

}
#endif
