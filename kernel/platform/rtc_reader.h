#ifndef YUANXIANGOS_PLATFORM_RTC_READER_H
#define YUANXIANGOS_PLATFORM_RTC_READER_H

#include "rtc_access_policy.h"
#include "rtc_snapshot.h"

namespace YuanxiangOS::Platform::RtcReader {

using PortWrite = bool (*)(void*, uint16_t, uint8_t);
using PortRead = bool (*)(void*, uint16_t, uint8_t&);

struct Transaction {
    RtcAccess::Authorization authorization;
    PortWrite write;
    PortRead read;
    void* context;
    bool attempted = false;
};

inline bool read_register(void* context, uint8_t index, uint8_t& output) {
    auto& tx = *static_cast<Transaction*>(context);
    output = 0;
    uint8_t selector = 0;
    if (!RtcAccess::select(tx.authorization, index, selector)) return false;
    tx.attempted = true;
    if (!tx.write(tx.context, 0x70, selector)) return false;
    return tx.read(tx.context, 0x71, output);
}

// Caller must hold exclusive CMOS ownership for the entire transaction.
// A known saved selector is required; never infer it from port readback.
// Failure to restore the selector invalidates the entire result.
inline bool sample(Transaction& tx, uint64_t& output) {
    output = 0;
    tx.attempted = false;
    if (!tx.write || !tx.read || !RtcAccess::permitted(tx.authorization)) return false;
    uint64_t candidate = 0;
    const bool captured = RtcSnapshot::read_epoch(read_register, &tx,
        tx.authorization.century_register, candidate);
    const bool restored = !tx.attempted ||
        tx.write(tx.context, 0x70, tx.authorization.saved_selector);
    if (!captured || !restored) return false;
    output = candidate;
    return true;
}

}
#endif
