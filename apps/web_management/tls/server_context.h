#ifndef YUANXIANGOS_TLS_SERVER_CONTEXT_H
#define YUANXIANGOS_TLS_SERVER_CONTEXT_H

#include <yuanxiangos/web_configuration.h>
#include "io_adapter.h"
#include "certificate_validity.h"

namespace YuanxiangOS::Web::TLS {

// Owns exactly one TLS server context. Global wolfSSL initialization and
// connection lifetime remain the caller's responsibility. All connections
// must be destroyed before clearing this context.
class ServerContext {
public:
    ServerContext() = default;
    ServerContext(const ServerContext&) = delete;
    ServerContext& operator=(const ServerContext&) = delete;
    ~ServerContext() { clear(); }

    bool configure(const WebConfiguration::Configuration& config,
                   bool trusted_utc, uint64_t epoch);
    void clear();
    // The caller supplies a fresh trusted UTC observation before each connection.
    WOLFSSL* create_connection(bool trusted_utc, uint64_t epoch) const;
    bool permits(bool trusted_utc, uint64_t epoch) const {
        return context_ && validity_.permits(trusted_utc, epoch);
    }
    bool ready() const { return context_ != nullptr; }

private:
    WOLFSSL_CTX* context_ = nullptr;
    CertificateValidity validity_{};
};

}
#endif
