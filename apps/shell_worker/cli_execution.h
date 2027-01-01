#ifndef YUANXIANGOS_SHELL_WORKER_CLI_EXECUTION_H
#define YUANXIANGOS_SHELL_WORKER_CLI_EXECUTION_H
#include <yuanxiangos/process.h>
#include <yuanxiangos/tty_stream.h>
#include <yuanxiangos/shell_worker_frame.h>

namespace YuanxiangOS::ShellWorker {
namespace P = UserABI::Process;
namespace T = UserABI::Tty;

class CliExecution {
public:
    bool active() const { return handle_ != 0; }
    int32_t launch(const char* command, const char* cwd) {
        if (active()) return P::Busy;
        P::LaunchRequest request{};
        request.version = P::LaunchVersion;
        request.struct_size = sizeof(request);
        if (!copy(request.command, command) || !copy(request.cwd, cwd)) return UserABI::InvalidArgument;
        const int32_t result = P::submit(request);
        if (result > 0) {
            handle_ = static_cast<uint32_t>(result);
            info_ = {};
            input_size_ = 0;
            eof_ = closed_ = cancelled_ = output_done_ = error_done_ = false;
        }
        return result;
    }
    bool input(const uint8_t* data, uint32_t bytes) {
        if (!active() || eof_ || cancelled_ || closed_ || !data || bytes > sizeof(input_) - input_size_) return false;
        for (uint32_t i = 0; i < bytes; ++i) input_[input_size_++] = data[i];
        return true;
    }
    void eof() { eof_ = true; }
    void cancel() {
        cancelled_ = true;
        input_size_ = 0;
        if (active()) P::cancel(handle_);
    }
    uint32_t input_available() const { return sizeof(input_) - input_size_; }
    void release() {
        if (handle_) P::release(handle_);
        handle_ = 0;
    }
    template<class Sender>
    bool poll(Sender send, bool& complete, uint32_t& status) {
        complete = false;
        if (!active() || P::inspect(handle_, info_) != 0) return false;
        if (cancelled_ && P::cancel(handle_) != 0) return false;
        if (info_.state == P::Running && !info_.input) {
            // Redirected stdin belongs exclusively to the kernel.
            // Discard interactive input without blocking subsequent control frames.
            input_size_ = 0;
        }
        if (info_.state == P::Running && info_.input && !closed_ && !cancelled_) {
            if (input_size_) {
                const uint32_t chunk = input_size_ < T::TransferCapacity ? input_size_ : T::TransferCapacity;
                const int32_t n = T::write(info_.input, input_, chunk);
                if (n > 0 && static_cast<uint32_t>(n) <= chunk) {
                    input_size_ -= static_cast<uint32_t>(n);
                    for (uint32_t i = 0; i < input_size_; ++i) input_[i] = input_[i + n];
                } else if (n == T::PeerClosed) {
                    input_size_ = 0;
                    closed_ = true;
                } else if (n != UserABI::WouldBlock) return false;
            }
            if (eof_ && !input_size_ && !closed_) {
                if (T::close(info_.input) != 0) return false;
                closed_ = true;
            }
        }
        if (!drain(info_.output, output_done_, Type::Output, send) ||
            !drain(info_.error, error_done_, Type::ErrorOutput, send)) return false;
        if (info_.state == P::Running || info_.state == P::Pending) return true;
        if ((info_.output && !output_done_) || (info_.error && !error_done_)) return true;
        switch (info_.state) {
            case P::Completed: status = info_.exit_status; break;
            case P::Cancelled: status = 130; break;
            case P::Faulted: status = 128u + info_.fault_vector; break;
            case P::LaunchFailed: status = static_cast<int32_t>(info_.exit_status) == P::NotFound ? 127u : 126u; break;
            default: return false;
        }
        const uint32_t old = handle_;
        if (P::release(old) != 0) return false;
        const uint32_t deadline = UserABI::ticks() + 100u;
        while (T::remaining_ticks(deadline) > 0) {
            P::LaunchInfo check{};
            const int32_t result = P::inspect(old, check);
            if (result == P::NotFound) {
                handle_ = 0;
                complete = true;
                return true;
            }
            if (result != 0 || UserABI::sleep_ticks(1) != 0) return false;
        }
        return false;
    }
private:
    uint32_t handle_ = 0;
    P::LaunchInfo info_{};
    uint8_t input_[512]{};
    uint32_t input_size_ = 0;
    bool eof_ = false, closed_ = false, cancelled_ = false;
    bool output_done_ = false, error_done_ = false;
    template<unsigned N> static bool copy(char (&dst)[N], const char* src) {
        if (!src) return false;
        unsigned i = 0;
        while (i + 1 < N && src[i]) { dst[i] = src[i]; ++i; }
        dst[i] = 0;
        return !src[i];
    }
    template<class Sender>
    static bool drain(uint32_t endpoint, bool& done, Type type, Sender send) {
        if (!endpoint || done) return true;
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            uint8_t data[MaxOutputBytes]{};
            const int32_t n = T::read(endpoint, data, sizeof(data));
            if (n == UserABI::WouldBlock) return true;
            if (!n) { done = true; return true; }
            if (n < 0 || static_cast<uint32_t>(n) > sizeof(data)) return false;
            if (!send(type, data, static_cast<uint32_t>(n))) return false;
        }
        return true;
    }
};
}
#endif
