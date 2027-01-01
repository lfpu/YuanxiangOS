#ifndef YUANXIANGOS_SHELL_WORKER_ASYNC_H
#define YUANXIANGOS_SHELL_WORKER_ASYNC_H
#include "shell_worker_frame.h"
#include "tty_stream.h"

namespace YuanxiangOS::ShellWorker {
class AsyncCommand {
public:
    enum class Result { Pending, Output, ErrorOutput, Complete, Failed };
    bool active() const { return active_; }
    bool start(UserABI::Tty::Endpoint endpoint, const char* command) {
        if (active_ || !endpoint || !command) return false;
        uint32_t length = 0;
        while (length <= MaxCommandBytes && command[length]) {
            if (command[length] < 32 || command[length] > 126) return false;
            ++length;
        }
        if (length > MaxCommandBytes) return false;
        endpoint_ = endpoint;
        reader_.reset();
        status_ = 255;
        eof_ = false;
        cancelled_ = false;
        active_ = send(Type::Command, command, length);
        return active_;
    }
    bool input(const void* data, uint32_t length) {
        return active_ && !eof_ && !cancelled_ && data && length && send(Type::Input, data, length);
    }
    bool eof() {
        if (!active_ || cancelled_) return false;
        if (eof_) return true;
        eof_ = send(Type::InputEof, nullptr, 0);
        return eof_;
    }
    bool cancel() {
        if (!active_) return false;
        if (cancelled_) return true;
        cancelled_ = send(Type::Cancel, nullptr, 0);
        return cancelled_;
    }
    const uint8_t* data() const { return reader_.data(); }
    uint32_t bytes() const { return reader_.header().bytes; }
    uint32_t status() const { return status_; }
    Result poll() {
        namespace T = UserABI::Tty;
        if (!active_) return Result::Failed;
        if (reader_.ready()) reader_.reset();
        if (reader_.partial() && T::remaining_ticks(frame_deadline_) <= 0) return fail();
        for (uint32_t attempt = 0; attempt < MaxFrameBytes; ++attempt) {
            uint8_t byte = 0;
            const int32_t n = T::read(endpoint_, &byte, 1);
            if (n == UserABI::WouldBlock) return Result::Pending;
            if (n != 1) return fail();
            if (!reader_.partial()) frame_deadline_ = UserABI::ticks() + IoTimeoutTicks;
            const auto result = reader_.feed(byte);
            if (result == FrameReader::Result::Invalid) return fail();
            if (result != FrameReader::Result::Complete) continue;
            switch (reader_.header().type) {
                case Type::Output: return Result::Output;
                case Type::ErrorOutput: return Result::ErrorOutput;
                case Type::Complete:
                    status_ = 0;
                    for (uint32_t i = 0; i < 4; ++i)
                        status_ |= static_cast<uint32_t>(reader_.data()[i]) << (8 * i);
                    active_ = false;
                    return Result::Complete;
                default: return fail();
            }
        }
        return Result::Pending;
    }
private:
    UserABI::Tty::Endpoint endpoint_ = 0;
    FrameReader reader_;
    uint32_t frame_deadline_ = 0;
    uint32_t status_ = 255;
    bool active_ = false, eof_ = false, cancelled_ = false;
    Result fail() { active_ = false; return Result::Failed; }
    bool send(Type type, const void* data, uint32_t bytes) {
        namespace T = UserABI::Tty;
        uint8_t header[HeaderBytes]{};
        const uint32_t deadline = UserABI::ticks() + IoTimeoutTicks;
        return encode(header, type, bytes) &&
            T::write_all(endpoint_, header, sizeof(header), deadline) &&
            T::write_all(endpoint_, data, bytes, deadline);
    }
};
}
#endif
