#ifndef YUANXIANGOS_TERMINAL_FOREGROUND_CLIENT_H
#define YUANXIANGOS_TERMINAL_FOREGROUND_CLIENT_H

#include <yuanxiangos/process.h>
#include <yuanxiangos/tty.h>

namespace YuanxiangOS::Terminal {
namespace P = UserABI::Process;
namespace T = UserABI::Tty;

// Nonblocking frontend. The kernel owns process lifecycle and endpoint cleanup.
class ForegroundClient {
public:
    using Output = void (*)(void*, const char*);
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
            input_closed_ = false;
            output_done_ = error_done_ = false;
            cancel_pending_ = eof_pending_ = false;
            releasing_ = false;
            input_count_ = 0;
        }
        return result;
    }
    bool key(uint32_t key) {
        if (!active() || releasing_) return false;
        if (key == 3) {
            cancel_pending_ = true;
            input_count_ = 0;
            return true;
        }
        if (input_closed_ || eof_pending_ || cancel_pending_) return false;
        if (key == 4) { eof_pending_ = true; return true; }
        if (key == 13) key = 10;
        if (key != 10 && key != 8 && key != 9 && key != 127 && (key < 32 || key > 126)) return false;
        if (input_count_ == sizeof(input_)) return false;
        input_[input_count_++] = static_cast<char>(key);
        return true;
    }
    bool poll(Output output, void* context) {
        if (!active()) return false;
        P::LaunchInfo next{};
        const int32_t result = P::inspect(handle_, next);
        if (releasing_) {
            if (result == P::NotFound) { handle_ = 0; releasing_ = false; return true; }
            if (result == 0) P::release(handle_);
            return false;
        }
        if (result != 0) {
            output(context, "Foreground relationship unavailable.\n");
            P::release(handle_);
            handle_ = 0;
            return true;
        }
        info_ = next;
        bool changed = false;
        if (cancel_pending_) P::cancel(handle_);
        if (info_.state == P::Running && !cancel_pending_ && !input_closed_ && info_.input) {
            if (input_count_) {
                const int32_t n = T::write(info_.input, input_, input_count_);
                if (n > 0 && static_cast<uint32_t>(n) <= input_count_) {
                    input_count_ -= static_cast<uint32_t>(n);
                    for (uint32_t i = 0; i < input_count_; ++i) input_[i] = input_[i + n];
                } else if (n < 0 && n != UserABI::WouldBlock) {
                    input_count_ = 0;
                    eof_pending_ = true;
                }
            }
            if (eof_pending_ && !input_count_) {
                T::close(info_.input);
                input_closed_ = true;
            }
        }
        changed |= drain(info_.output, output_done_, output, context);
        changed |= drain(info_.error, error_done_, output, context);
        if (info_.state == P::Pending || info_.state == P::Running) return changed;
        if ((info_.output && !output_done_) || (info_.error && !error_done_)) return changed;
        if (info_.state == P::GuiStarted) {
            output(context, "Application started.\n");
            const char marker[] = "[FOREGROUND] GUI STARTED\r\n";
            UserABI::write_log(marker, sizeof(marker) - 1);
        } else if (info_.state == P::Cancelled) output(context, "\n^C\n");
        else if (info_.state == P::Faulted) output(context, "\nProcess faulted.\n");
        else if (info_.state == P::LaunchFailed) {
            switch (static_cast<int32_t>(info_.exit_status)) {
                case P::NotFound: output(context, "Command or executable not found.\n"); break;
                case UserABI::PermissionDenied: output(context, "Application launch permission denied.\n"); break;
                case UserABI::InvalidArgument: output(context, "Invalid application arguments.\n"); break;
                case P::Unsupported: output(context, "Unsupported application execution mode.\n"); break;
                case P::Busy: output(context, "Application is busy.\n"); break;
                case P::CapacityExceeded: output(context, "Application capacity exceeded.\n"); break;
                default: output(context, "Unable to launch application.\n"); break;
            }
        }
        if (info_.state != P::GuiStarted) {
            output(context, info_.state == P::LaunchFailed ? "[launch error: " : "\n[exit status: ");
            char digits[12]{};
            if (info_.state == P::LaunchFailed && static_cast<int32_t>(info_.exit_status) < 0) {
                digits[0] = '-';
                decimal(0u - info_.exit_status, digits + 1);
            } else decimal(info_.exit_status, digits);
            output(context, digits);
            output(context, "]\n");
            const char* marker = info_.state == P::Completed ? "[FOREGROUND] COMPLETED\r\n" :
                info_.state == P::Cancelled ? "[FOREGROUND] CANCELLED\r\n" :
                info_.state == P::Faulted ? "[FOREGROUND] FAULTED\r\n" : "[FOREGROUND] LAUNCH REJECTED\r\n";
            unsigned length = 0;
            while (marker[length]) ++length;
            UserABI::write_log(marker, length);
            const char prefix[] = "[FOREGROUND] EXIT STATUS ";
            char evidence[64]{};
            unsigned pos = 0;
            for (unsigned i = 0; prefix[i]; ++i) evidence[pos++] = prefix[i];
            for (unsigned i = 0; digits[i]; ++i) evidence[pos++] = digits[i];
            evidence[pos++] = '\r';
            evidence[pos++] = '\n';
            UserABI::write_log(evidence, pos);
        }
        P::release(handle_);
        releasing_ = true;
        return true;
    }
private:
    uint32_t handle_ = 0;
    P::LaunchInfo info_{};
    bool input_closed_ = false, output_done_ = false, error_done_ = false;
    bool cancel_pending_ = false, eof_pending_ = false, releasing_ = false;
    char input_[256]{};
    uint32_t input_count_ = 0;
    template<unsigned N> static bool copy(char (&dst)[N], const char* src) {
        if (!src) return false;
        unsigned i = 0;
        while (i + 1 < N && src[i]) { dst[i] = src[i]; ++i; }
        dst[i] = 0;
        return !src[i];
    }
    static void decimal(uint32_t value, char* dst) {
        char reverse[10];
        unsigned n = 0;
        do { reverse[n++] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
        unsigned i = 0;
        while (n) dst[i++] = reverse[--n];
        dst[i] = 0;
    }
    static bool drain(uint32_t endpoint, bool& done, Output output, void* context) {
        if (!endpoint || done) return false;
        bool changed = false;
        for (unsigned attempt = 0; attempt < 4; ++attempt) {
            char text[T::TransferCapacity + 1];
            const int32_t n = T::read(endpoint, text, T::TransferCapacity);
            if (n == UserABI::WouldBlock) break;
            if (n <= 0 || n > static_cast<int32_t>(T::TransferCapacity)) { done = true; break; }
            for (int32_t i = 0; i < n; ++i) {
                const auto c = static_cast<uint8_t>(text[i]);
                if (c != 10 && c != 13 && c != 9 && (c < 32 || c > 126)) text[i] = '?';
            }
            text[n] = 0;
            output(context, text);
            changed = true;
        }
        return changed;
    }
};
}
#endif
