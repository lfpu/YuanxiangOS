#ifndef YUANXIANGOS_SSH_KEY_EXCHANGE_H
#define YUANXIANGOS_SSH_KEY_EXCHANGE_H

#include "wire.h"

namespace YuanxiangOS::SSH {

struct ExchangeTranscript {
    View client_identification;
    View server_identification;
    View client_kexinit;
    View server_kexinit;
    View host_key_blob;
    View client_public;
    View server_public;
};

struct SessionKeys {
    uint8_t client_to_server[64];
    uint8_t server_to_client[64];
};

// X25519 output is encoded as an SSH positive mpint according to RFC 8731.
// Reject an all-zero shared secret before transcript hashing or derivation.
bool exchange_hash(const ExchangeTranscript& transcript, View shared_secret,
                   uint8_t (&hash)[32]);

// RFC 4253 section 7.2. Session ID remains the first exchange hash.
bool derive_session_keys(View shared_secret, View hash, View session_id,
                         SessionKeys& keys);

}
#endif
