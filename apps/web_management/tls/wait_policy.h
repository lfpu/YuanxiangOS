#ifndef YUANXIANGOS_TLS_WAIT_POLICY_H
#define YUANXIANGOS_TLS_WAIT_POLICY_H

#include <yuanxiangos/network.h>
#include "deadline.h"

namespace YuanxiangOS::Web::TLS {

// Wait outside wolfSSL callbacks. No deadline extension or busy polling.
class WaitPolicy {
public:
    enum class Result : uint8_t { Ready, Timeout, Disconnected, Failed };
    struct Operations {
        uint32_t (*ticks)(void*);
        int32_t (*wait)(void*, uint32_t, uint32_t);
    };

    WaitPolicy(Operations operations, void* context)
        : operations_(operations), context_(context) {}

    Result wait(uint32_t mask, const Deadline& deadline) const {
        namespace N = UserABI::Network;
        if (!operations_.ticks || !operations_.wait ||
            (mask != N::Readable && mask != N::Writable)) return Result::Failed;
        const uint32_t timeout = deadline.remaining(operations_.ticks(context_));
        if (!timeout) return Result::Timeout;
        const int32_t events = operations_.wait(context_, mask, timeout);
        if (events < 0) return Result::Failed;
        if (deadline.expired(operations_.ticks(context_))) return Result::Timeout;
        // Readable data can remain queued after a peer FIN.
        if (mask == N::Readable && (events & N::Readable)) return Result::Ready;
        if (events & N::Disconnected) return Result::Disconnected;
        if (events & mask) return Result::Ready;
        return events == 0 ? Result::Timeout : Result::Failed;
    }

private:
    Operations operations_;
    void* context_;
};

}
#endif
