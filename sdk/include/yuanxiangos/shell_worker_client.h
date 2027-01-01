#ifndef YUANXIANGOS_SHELL_WORKER_CLIENT_H
#define YUANXIANGOS_SHELL_WORKER_CLIENT_H

#include "shell_worker.h"
#include "tty_stream.h"
#include "shell_worker_frame.h"

#if defined(__x86_64__)
namespace YuanxiangOS::ShellWorker {
namespace T = YuanxiangOS::UserABI::Tty;

// One command at a time on a private master endpoint. Protocol errors,
// timeouts or rejected output close the relationship rather than leave a
// partially consumed frame available to a subsequent command.
class Client {
public:
    using Output = bool (*)(void*, const char*);
    Client() = default;
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    ~Client() { close(); }

    bool connect() {
        if (endpoint_) return true;
        const int32_t result = ShellWorker::open();
        if (result <= 0) return false;
        endpoint_ = static_cast<T::Endpoint>(result);
        return true;
    }

    bool connected() const { return endpoint_ != T::InvalidEndpoint; }
    T::Endpoint endpoint() const { return endpoint_; }

    void close() {
        if (!endpoint_) return;
        T::close(endpoint_);
        endpoint_ = T::InvalidEndpoint;
    }

    bool resize(uint32_t columns, uint32_t rows) {
        return endpoint_ && T::resize(endpoint_, columns, rows) == 0;
    }

    bool execute(const char* command, Output output, void* context, uint32_t& status) {
        status = 255;
        if (!endpoint_ || !command || !output) return false;
        uint32_t bytes = 0;
        while (bytes <= MaxCommandBytes && command[bytes]) {
            const auto value = static_cast<uint8_t>(command[bytes]);
            if (value < 32 || value > 126) return false;
            ++bytes;
        }
        if (bytes > MaxCommandBytes) return false;
        const uint32_t deadline = UserABI::ticks() + IoTimeoutTicks;
        uint8_t header[HeaderBytes]{};
        if (!encode(header, Type::Command, bytes) ||
            !T::write_all(endpoint_, header, sizeof(header), deadline) ||
            !T::write_all(endpoint_, command, bytes, deadline)) return fail();
        uint32_t total = 0;
        constexpr uint32_t MaxResponseBytes = 16384;
        for (uint32_t attempt = 0; attempt < 1024; ++attempt) {
            Header frame{};
            if (T::remaining_ticks(deadline) <= 0 ||
                !T::read_exact(endpoint_, header, sizeof(header), deadline) ||
                !decode(header, frame)) return fail();
            if (frame.type == Type::Complete) {
                uint8_t completion[4]{};
                if (!T::read_exact(endpoint_, completion, sizeof(completion), deadline)) return fail();
                status = decode_status(completion);
                return true;
            }
            if ((frame.type != Type::Output && frame.type != Type::ErrorOutput) || frame.bytes > MaxResponseBytes - total) return fail();
            char text[MaxOutputBytes + 1]{};
            if (!T::read_exact(endpoint_, text, frame.bytes, deadline)) return fail();
            for (uint32_t i = 0; i < frame.bytes; ++i)
                if (!text[i]) return fail();
            total += frame.bytes;
            if (!output(context, text)) return fail();
        }
        return fail();
    }
private:
    bool fail() { close(); return false; }
    T::Endpoint endpoint_ = T::InvalidEndpoint;
};

} // namespace YuanxiangOS::ShellWorker
#endif
#endif
