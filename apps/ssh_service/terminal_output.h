#ifndef YUANXIANGOS_SSH_TERMINAL_OUTPUT_H
#define YUANXIANGOS_SSH_TERMINAL_OUTPUT_H
#include "socket_stream.h"
#include "terminal_queue.h"
#include <yuanxiangos/shell.h>

namespace YuanxiangOS::SSH {
class TerminalPendingOutput {
public:
    bool empty() const { return data_.empty() && error_.empty(); }
    unsigned size() const { return data_.size() + error_.size(); }
    unsigned available() const { return data_.available() < error_.available() ? data_.available() : error_.available(); }
    bool append(const uint8_t* data, unsigned bytes, bool error = false) {
        return (error ? error_ : data_).append(data, bytes);
    }
    bool error_next() const { return data_.empty() && !error_.empty(); }
    unsigned peek(uint8_t* data, unsigned maximum) const {
        return (error_next() ? error_ : data_).peek(data, maximum);
    }
    bool consume(unsigned bytes) { return (error_next() ? error_ : data_).consume(bytes); }
private:
    TerminalQueue<4096> data_;
    TerminalQueue<4096> error_;
};

class TerminalOutput {
public:
    TerminalOutput(SocketStream& stream, Transport& transport, uint32_t remote, uint32_t& window, uint32_t maximum, uint32_t deadline, TerminalPendingOutput& pending)
        : stream_(stream), transport_(transport), remote_(remote), window_(window), maximum_(maximum), deadline_(deadline), pending_(pending) {}

    bool good() const { return good_; }
    bool flush() {
        if (!good_) return false;
        while (!pending_.empty() && window_) {
            uint32_t maximum = 256;
            if (maximum > maximum_) maximum = maximum_;
            if (maximum > window_) maximum = window_;
            if (!maximum) return fail();
            uint8_t data[256];
            const unsigned bytes = pending_.peek(data, maximum);
            uint8_t packet[272];
            Writer writer(packet, sizeof(packet));
            const bool extended = pending_.error_next();
            if (!writer.byte(extended ? 95 : 94) || !writer.uint32(remote_) ||
                (extended && !writer.uint32(1)) || !writer.string({data, bytes}) ||
                !stream_.send_packet(transport_, writer.result(), deadline_)) return fail();
            window_ -= bytes;
            if (!pending_.consume(bytes)) return fail();
        }
        // Zero remote credit is backpressure, not a transport failure.
        return true;
    }
    bool write_bytes(const uint8_t* data, uint32_t bytes, bool error = false) {
        if (!good_ || !flush()) return false;
        if (!pending_.append(data, bytes, error)) return fail();
        return flush();
    }
    bool write(const char* text) {
        if (!good_ || !flush()) return false;
        const uint32_t bytes = Shell::length(text);
        if (!pending_.append(reinterpret_cast<const uint8_t*>(text), bytes)) return fail();
        return flush();
    }
    bool line(const char* text) {
        char chunk[257];
        unsigned used = 0;
        while (*text && good_) {
            if (used >= 254) {
                chunk[used] = 0;
                if (!write(chunk)) return false;
                used = 0;
            }
            if (*text == '\n') chunk[used++] = '\r';
            chunk[used++] = *text++;
        }
        if (used) {
            chunk[used] = 0;
            return write(chunk);
        }
        return good_;
    }
    static bool worker_raw_callback(void* context, const char* text) {
        return static_cast<TerminalOutput*>(context)->write(text);
    }
    static bool worker_line_callback(void* context, const char* text) {
        return static_cast<TerminalOutput*>(context)->line(text);
    }
    static void raw_callback(void* context, const char* text) {
        static_cast<TerminalOutput*>(context)->write(text);
    }
    static void callback(void* context, const char* text) {
        static_cast<TerminalOutput*>(context)->line(text);
    }
private:
    bool fail() { good_ = false; return false; }
    SocketStream& stream_;
    Transport& transport_;
    uint32_t remote_;
    uint32_t& window_;
    uint32_t maximum_;
    uint32_t deadline_;
    TerminalPendingOutput& pending_;
    bool good_ = true;
};
}
#endif
