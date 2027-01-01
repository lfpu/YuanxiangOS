#ifndef YUANXIANGOS_SERVICE_AUDIT_H
#define YUANXIANGOS_SERVICE_AUDIT_H

#include <stdint.h>

namespace YuanxiangOS::Services::Audit {

constexpr uint32_t Capacity = 64;

enum class Origin : uint32_t {
    CompatibilitySyscall = 1,
    ServiceSyscall = 2,
    LocalSerial = 3
};

enum class Operation : uint32_t {
    Enumerate = 1,
    Inspect = 2,
    Enable = 3,
    Disable = 4,
    InvalidControl = 5
};

struct Record {
    uint64_t sequence;
    uint64_t monotonic_ms;
    Origin origin;
    Operation operation;
    uint32_t pid;
    uint64_t target;
    int32_t result;
};

// Serialized BSP kernel contexts only. No allocations or blocking I/O.
// A full buffer overwrites its oldest entry and tracks the loss explicitly.
class Buffer {
public:
    void append(uint64_t now, Origin origin, Operation operation,
                uint32_t pid, uint64_t target, int32_t result) {
        records_[next_] = {++sequence_, now, origin, operation, pid, target, result};
        next_ = (next_ + 1u) % Capacity;
        if (count_ < Capacity) ++count_;
        else ++overwritten_;
    }

    uint32_t count() const { return count_; }
    uint64_t overwritten() const { return overwritten_; }
    uint64_t sequence() const { return sequence_; }

    bool read(uint32_t index, Record& output) const {
        output = {};
        if (index >= count_) return false;
        const uint32_t oldest = (next_ + Capacity - count_) % Capacity;
        output = records_[(oldest + index) % Capacity];
        return true;
    }

private:
    Record records_[Capacity]{};
    uint32_t count_ = 0;
    uint32_t next_ = 0;
    uint64_t sequence_ = 0;
    uint64_t overwritten_ = 0;
};

// Records request results, not eventual completion of asynchronous services.
// The target is a numeric service ID, or an enumeration index.
// No credentials, raw command strings or user-memory addresses are retained.
void record(Origin origin, Operation operation, uint32_t pid,
            uint64_t target, int32_t result);
uint32_t count();
uint64_t overwritten();
uint64_t sequence();
bool read(uint32_t index, Record& output);

}
#endif
