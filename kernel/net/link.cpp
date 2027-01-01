#include "link.h"

namespace YuanxiangOS::Net::Link {
namespace {
Driver active = {};
bool registered = false;
}

bool register_driver(const Driver& driver) {
    if (registered || !driver.link_up || !driver.mac_address ||
        !driver.transmit || !driver.poll) return false;
    active = driver;
    registered = true;
    return true;
}
bool ready() { return registered; }
uint64_t wake_delay_ns(uint64_t now_ns) {
    if (!registered) return UINT64_MAX;
    if (now_ns==UINT64_MAX) return 0;
    return active.wake_delay_ns ? active.wake_delay_ns(now_ns) : 10000000ULL;
}
bool link_up() { return registered && active.link_up(); }
bool mac_address(uint8_t (&out)[6]) {
    return registered && active.mac_address(out);
}
bool transmit(const uint8_t* frame, uint16_t length) {
    return registered && frame && length >= 14 &&
           length <= MaxFrameBytes && active.transmit(frame, length);
}
void poll(Receive receive, uint32_t budget) {
    if (registered && receive && budget) active.poll(receive, budget);
}
}
