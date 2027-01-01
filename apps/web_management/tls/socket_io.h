#ifndef YUANXIANGOS_TLS_SOCKET_IO_H
#define YUANXIANGOS_TLS_SOCKET_IO_H

#include "io_adapter.h"

namespace YuanxiangOS::Web::TLS {

// Borrowed socket handle. Ownership remains with the connection driver.
class SocketIo {
public:
    explicit SocketIo(uint32_t handle)
        : handle_(handle), adapter_({read, write}, this) {}
    SocketIo(const SocketIo&) = delete;
    SocketIo& operator=(const SocketIo&) = delete;

    bool bind(WOLFSSL* ssl) {
        return handle_ != 0 && adapter_.bind(ssl);
    }

private:
    uint32_t handle_;
    IoAdapter adapter_;

    static int32_t read(void* context, char* buffer, uint32_t bytes) {
        const auto& self = *static_cast<SocketIo*>(context);
        return UserABI::Network::read(self.handle_, buffer, bytes);
    }

    static int32_t write(void* context, const char* buffer, uint32_t bytes) {
        const auto& self = *static_cast<SocketIo*>(context);
        return UserABI::Network::write(self.handle_, buffer, bytes);
    }
};

}
#endif
