#ifndef GRAPHOS_SSH_TERMINAL_OUTPUT_H
#define GRAPHOS_SSH_TERMINAL_OUTPUT_H
#include "socket_stream.h"
#include "terminal_queue.h"
#include <graphos/shell.h>

namespace GraphOS::SSH {
using TerminalPendingOutput = TerminalQueue<8192>;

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
            if (!writer.byte(94) || !writer.uint32(remote_) || !writer.string({data, bytes}) || !stream_.send_packet(transport_, writer.result(), deadline_)) return fail();
            window_ -= bytes;
            if (!pending_.consume(bytes)) return fail();
        }
        // Zero remote credit is backpressure, not a transport failure.
        return true;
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
