#ifndef YUANXIANGOS_LOG_BUFFER_H
#define YUANXIANGOS_LOG_BUFFER_H

#include "../../sdk/include/yuanxiangos/log_query.h"

namespace YuanxiangOS::Services::Logging {
namespace L = YuanxiangOS::UserABI::Log;

// Serialized BSP contexts only. No allocation, I/O or user pointers.
class LogBuffer {
public:
    bool append(uint64_t now, L::Level level, L::Source source,
                L::Event event, uint32_t subject = 0,
                int32_t result = 0, uint32_t detail = 0) {
        const auto lv = static_cast<uint32_t>(level);
        const auto src = static_cast<uint32_t>(source);
        const auto ev = static_cast<uint32_t>(event);
        if (!L::valid_level(lv) || !L::valid_source(src) || !ev ||
            ev > static_cast<uint32_t>(L::Event::ServiceRegistryReady) ||
            sequence_ == UINT64_MAX) return false;
        records_[next_] = {++sequence_, now, lv, src, ev, subject, result, detail};
        next_ = (next_ + 1u) % L::Capacity;
        if (count_ < L::Capacity) ++count_;
        else ++overwritten_;
        return true;
    }

    bool query(const L::Request& request, L::Page& page) const {
        page = {};
        if (!L::valid_request(request) || request.after_sequence > sequence_) return false;
        page.version = L::InterfaceVersion;
        page.oldest_sequence = count_ ? sequence_ - count_ + 1u : 0;
        page.newest_sequence = sequence_;
        page.overwritten = overwritten_;
        page.next_sequence = request.after_sequence;
        if (count_ && request.after_sequence < page.oldest_sequence - 1u) {
            page.gap = 1;
            page.next_sequence = page.oldest_sequence - 1u;
        }
        const uint32_t oldest = (next_ + L::Capacity - count_) % L::Capacity;
        for (uint32_t i = 0; i < count_; ++i) {
            const auto& record = records_[(oldest + i) % L::Capacity];
            if (record.sequence <= page.next_sequence) continue;
            const bool matches = (!request.source || request.source == record.source) &&
                                 (!request.level || request.level == record.level);
            if (matches && page.count == request.limit) {
                page.more = 1;
                break;
            }
            if (matches) page.records[page.count++] = record;
            page.next_sequence = record.sequence;
        }
        return true;
    }

    uint64_t sequence() const { return sequence_; }
    uint32_t count() const { return count_; }
    uint64_t overwritten() const { return overwritten_; }

private:
    L::Record records_[L::Capacity]{};
    uint64_t sequence_ = 0;
    uint64_t overwritten_ = 0;
    uint32_t next_ = 0;
    uint32_t count_ = 0;
};

} // namespace YuanxiangOS::Services::Logging
#endif
