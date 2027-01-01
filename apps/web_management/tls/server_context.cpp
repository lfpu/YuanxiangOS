#include "server_context.h"

namespace YuanxiangOS::Web::TLS {

bool ServerContext::configure(const WebConfiguration::Configuration& config,
                              bool trusted_utc, uint64_t epoch) {
    clear();
    if (!trusted_utc || !WebConfiguration::valid(config)) return false;
    CertificateValidity validity{};
    if (!read_certificate_validity(config.certificate, config.certificate_bytes, validity) ||
        !validity.permits(trusted_utc, epoch)) return false;
    WOLFSSL_METHOD* method = wolfTLSv1_3_server_method();
    if (!method) return false;
    WOLFSSL_CTX* candidate = wolfSSL_CTX_new(method);
    if (!candidate) return false;

    // Restrict negotiation to the same suite enforced by Connection.
    // Use the native cipher-list API available in the minimal wolfSSL build.
    // TLS13-AES128-GCM-SHA256 is the internal name for IANA suite 0x1301.
    const bool valid =
        wolfSSL_CTX_set_cipher_list(candidate, "TLS13-AES128-GCM-SHA256") == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_use_certificate_buffer(candidate, config.certificate,
            config.certificate_bytes, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_use_PrivateKey_buffer(candidate, config.private_key,
            config.private_key_bytes, WOLFSSL_FILETYPE_ASN1) == WOLFSSL_SUCCESS &&
        wolfSSL_CTX_check_private_key(candidate) == WOLFSSL_SUCCESS &&
        IoAdapter::configure(candidate);
    if (!valid) {
        wolfSSL_CTX_free(candidate);
        return false;
    }
    // Date checks and key matching do not establish external trust.
    // Deployment and the remote client retain certificate trust responsibilities.
    validity_ = validity;
    context_ = candidate;
    return true;
}

void ServerContext::clear() {
    validity_ = {};
    if (!context_) return;
    wolfSSL_CTX_free(context_);
    context_ = nullptr;
}

WOLFSSL* ServerContext::create_connection(bool trusted_utc, uint64_t epoch) const {
    return permits(trusted_utc, epoch) ? wolfSSL_new(context_) : nullptr;
}

}
