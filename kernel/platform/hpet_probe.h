#ifndef YUANXIANGOS_PLATFORM_HPET_PROBE_H
#define YUANXIANGOS_PLATFORM_HPET_PROBE_H
#include <stdint.h>

namespace YuanxiangOS::Platform::HpetProbe {

enum class Status : uint8_t {
    Uninitialized,
    AcpiUnavailable,
    TableUnavailable,
    InvalidTable,
    UnsafeMapping,
    InvalidCapabilities,
    Ready
};

struct Info {
    uint64_t physical_address;
    uint32_t period_femtoseconds;
    uint32_t block_id;
    uint8_t revision;
    uint8_t timer_count;
    bool counter_64bit;
    bool legacy_capable;
    bool counter_enabled;
    bool legacy_enabled;
};

// Read-only discovery. Does not enable the counter, change legacy routing,
// configure comparators or replace the PIT clock.
bool initialize();
Status status();
const Info* info();

}
#endif
