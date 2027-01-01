#ifndef YUANXIANGOS_TLS_IO_ADAPTER_H
#define YUANXIANGOS_TLS_IO_ADAPTER_H

#include <stdint.h>
#include <yuanxiangos/network.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/ssl.h>
#include <wolfssl/error-ssl.h>
#include <wolfssl/wolfio.h>

namespace YuanxiangOS::Web::TLS {

// Nonblocking transport adapter. The caller owns the connection and
// supplies absolute deadlines. Callbacks never sleep or retry internally.
class IoAdapter {
public:
    struct Operations {
        int32_t (*read)(void*, char*, uint32_t);
        int32_t (*write)(void*, const char*, uint32_t);
    };

    IoAdapter(Operations operations, void* context)
        : operations_(operations), context_(context) {}
    IoAdapter(const IoAdapter&) = delete;
    IoAdapter& operator=(const IoAdapter&) = delete;

    static bool configure(WOLFSSL_CTX* ctx) {
        if (!ctx) return false;
        wolfSSL_CTX_SetIORecv(ctx, receive);
        wolfSSL_CTX_SetIOSend(ctx, send);
        return true;
    }

    bool bind(WOLFSSL* ssl) {
        if (!ssl || !operations_.read || !operations_.write) return false;
        wolfSSL_SetIOReadCtx(ssl, this);
        wolfSSL_SetIOWriteCtx(ssl, this);
        return true;
    }

    bool transport_eof() const { return transport_eof_; }
    void reset_transport_eof() { transport_eof_ = false; }

    int read(char* buffer, int bytes) {
        if (!buffer || bytes <= 0 || !operations_.read)
            return WOLFSSL_CBIO_ERR_GENERAL;
        const uint32_t count = bounded_count(bytes);
        const int32_t result = operations_.read(context_, buffer, count);
        transport_eof_ = result == 0;
        return translate(result, count, false);
    }

    int write(const char* buffer, int bytes) {
        if (!buffer || bytes <= 0 || !operations_.write)
            return WOLFSSL_CBIO_ERR_GENERAL;
        const uint32_t count = bounded_count(bytes);
        return translate(operations_.write(context_, buffer, count), count, true);
    }

private:
    Operations operations_;
    void* context_;
    bool transport_eof_ = false;

    static uint32_t bounded_count(int bytes) {
        const auto count = static_cast<uint32_t>(bytes);
        return count > UserABI::Network::MaxTransfer ? UserABI::Network::MaxTransfer : count;
    }

    static int translate(int32_t result, uint32_t requested, bool writing) {
        if (result > 0)
            return static_cast<uint32_t>(result) <= requested ? result : WOLFSSL_CBIO_ERR_GENERAL;
        if (result == UserABI::WouldBlock)
            return writing ? WOLFSSL_CBIO_ERR_WANT_WRITE : WOLFSSL_CBIO_ERR_WANT_READ;
        if (result == 0)
            return writing ? WOLFSSL_CBIO_ERR_GENERAL : WOLFSSL_CBIO_ERR_CONN_CLOSE;
        if (result == UserABI::Network::ConnectionFailed) return WOLFSSL_CBIO_ERR_CONN_RST;
        if (result == UserABI::Network::TimedOut) return WOLFSSL_CBIO_ERR_TIMEOUT;
        return WOLFSSL_CBIO_ERR_GENERAL;
    }

    static int receive(WOLFSSL*, char* buffer, int bytes, void* context) {
        if (!context) return WOLFSSL_CBIO_ERR_GENERAL;
        return static_cast<IoAdapter*>(context)->read(buffer, bytes);
    }

    static int send(WOLFSSL*, char* buffer, int bytes, void* context) {
        if (!context) return WOLFSSL_CBIO_ERR_GENERAL;
        return static_cast<IoAdapter*>(context)->write(buffer, bytes);
    }
};

}
#endif
