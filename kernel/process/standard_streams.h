#ifndef YUANXIANGOS_PROCESS_STANDARD_STREAMS_H
#define YUANXIANGOS_PROCESS_STANDARD_STREAMS_H

#include "tty.h"
#include "../../sdk/include/yuanxiangos/stdio.h"

namespace YuanxiangOS::Process {

// Zero-initializable process-local descriptor bindings. TTY remains the
// authoritative owner of endpoint resources and readiness notifications.
struct StandardStreams {
    Tty::Endpoint endpoints[UserABI::Stdio::Count]{};
    bool configured = false;

    bool bind(uint32_t owner, Tty::Endpoint input, Tty::Endpoint output,
              Tty::Endpoint error, bool allow_pipe_master = false) {
        if (!owner || configured || !input || !output || !error) return false;
        const Tty::Endpoint proposed[] = {input, output, error};
        for (auto endpoint : proposed) {
            Tty::EndpointInfo info{};
            if (Tty::inspect(owner, endpoint, info) != Tty::Result::Ok || info.owner != owner)
                return false;
            if (info.side != Tty::Side::Slave &&
                !(allow_pipe_master && info.side == Tty::Side::Master &&
                  endpoint == output && endpoint != input && endpoint != error)) return false;
        }
        for (uint32_t i = 0; i < UserABI::Stdio::Count; ++i)
            endpoints[i] = proposed[i];
        configured = true;
        return true;
    }

    Tty::Endpoint resolve(uint32_t descriptor, uint32_t events) const {
        using namespace UserABI::Stdio;
        if (!configured || descriptor >= Count || !events ||
            (events & ~(Readable | Writable | Hangup))) return 0;
        const uint32_t allowed = (descriptor == Stdin ? Readable : Writable) | Hangup;
        return (events & ~allowed) ? 0 : endpoints[descriptor];
    }

    Tty::Result close(uint32_t owner, uint32_t descriptor) {
        using namespace UserABI::Stdio;
        if (!configured || descriptor >= Count || !endpoints[descriptor])
            return Tty::Result::InvalidEndpoint;
        const auto endpoint = endpoints[descriptor];
        // Multiple local descriptors may refer to one owned transport.
        // Closing an alias must not close the remaining aliases.
        for (uint32_t i = 0; i < Count; ++i) {
            if (i != descriptor && endpoints[i] == endpoint) {
                endpoints[descriptor] = 0;
                return Tty::Result::Ok;
            }
        }
        const auto result = Tty::close(owner, endpoint);
        if (result == Tty::Result::Ok) endpoints[descriptor] = 0;
        return result;
    }
};

}
#endif
