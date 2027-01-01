#ifndef YUANXIANGOS_SERVER_SNAPSHOT_H
#define YUANXIANGOS_SERVER_SNAPSHOT_H
#include "service.h"
#include "system_query.h"
#include "network.h"

#if defined(__x86_64__)
namespace YuanxiangOS::Management {
namespace SnapshotService = UserABI::Service;
namespace SnapshotQuery = UserABI::SystemQuery;
namespace SnapshotNetwork = UserABI::Network;

struct ServerSnapshot {
    struct ServiceRow {
        SnapshotService::Entry entry{};
        SnapshotService::Status status{};
    };
    SnapshotQuery::MemoryInfo memory{};
    SnapshotQuery::ProcessList processes{};
    SnapshotNetwork::Status network{};
    int32_t network_result=UserABI::NotImplemented;
    uint32_t service_count=0;
    ServiceRow services[SnapshotService::Capacity]{};
};

// Sequential observations, not an atomic cross-service transaction.
// The transport retains all authorization responsibilities.
struct SnapshotOperations {
    int32_t (*enumerate)(uint32_t, SnapshotService::Entry&);
    int32_t (*inspect)(uint32_t, SnapshotService::Status&);
    int32_t (*memory)(SnapshotQuery::MemoryInfo&);
    int32_t (*processes)(SnapshotQuery::ProcessList&);
    int32_t (*network)(SnapshotNetwork::Status&);
};

inline SnapshotOperations user_snapshot_transport() {
    return {SnapshotService::enumerate, SnapshotService::inspect,
            SnapshotQuery::memory, SnapshotQuery::processes, SnapshotNetwork::status};
}

inline bool valid_snapshot_entry(const SnapshotService::Entry& entry) {
    if (entry.version!=SnapshotService::InterfaceVersion || !entry.id || !entry.name[0]) return false;
    for (const char c:entry.name) {
        if (!c) return true;
        if (!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='-')) return false;
    }
    return false;
}

inline bool valid_snapshot_status(const SnapshotService::Status& status,uint32_t id) {
    return status.version==SnapshotService::InterfaceVersion && status.id==id &&
        status.state<=static_cast<uint32_t>(SnapshotService::State::Failed) &&
        status.configured<=1 && status.enabled<=1 && !status.reserved;
}

inline int32_t collect_snapshot(const SnapshotOperations& ops, ServerSnapshot& output) {
    output={};
    if (!ops.enumerate || !ops.inspect || !ops.memory || !ops.processes || !ops.network)
        return UserABI::NotImplemented;
    ServerSnapshot candidate{};
    for (uint32_t i=0;i<=SnapshotService::Capacity;++i) {
        SnapshotService::Entry entry{};
        const int32_t result=ops.enumerate(i,entry);
        if (result<0) return result;
        if (!result) break;
        if (result!=1 || i==SnapshotService::Capacity || !valid_snapshot_entry(entry))
            return UserABI::InvalidArgument;
        for (uint32_t j=0;j<i;++j) {
            const auto& previous=candidate.services[j].entry;
            if (previous.id==entry.id) return UserABI::InvalidArgument;
            unsigned n=0;
            while (entry.name[n] && entry.name[n]==previous.name[n]) ++n;
            if (entry.name[n]==previous.name[n]) return UserABI::InvalidArgument;
        }
        auto& row=candidate.services[i];
        row.entry=entry;
        const int32_t inspected=ops.inspect(entry.id,row.status);
        if (inspected!=0) return inspected<0 ? inspected : UserABI::InvalidArgument;
        if (!valid_snapshot_status(row.status,entry.id)) return UserABI::InvalidArgument;
        ++candidate.service_count;
    }
    const int32_t memory_result=ops.memory(candidate.memory);
    if (memory_result!=0) return memory_result<0 ? memory_result : UserABI::InvalidArgument;
    const auto& m=candidate.memory;
    if (!m.page_bytes || (m.page_bytes&(m.page_bytes-1u)) || !m.total_pages ||
        uint64_t(m.free_pages)+m.reserved_pages+m.allocated_pages>m.total_pages)
        return UserABI::InvalidArgument;
    const int32_t process_result=ops.processes(candidate.processes);
    if (process_result!=0) return process_result<0 ? process_result : UserABI::InvalidArgument;
    if (candidate.processes.count>SnapshotQuery::ProcessCapacity) return UserABI::InvalidArgument;
    for (uint32_t i=0;i<candidate.processes.count;++i) {
        const auto pid=candidate.processes.entries[i].pid;
        if (!pid || candidate.processes.entries[i].state == 0 || candidate.processes.entries[i].state > 5u)
            return UserABI::InvalidArgument;
        for (uint32_t j=0;j<i;++j)
            if (candidate.processes.entries[j].pid==pid) return UserABI::InvalidArgument;
    }
    candidate.network_result=ops.network(candidate.network);
    if (candidate.network_result>0) return UserABI::InvalidArgument;
    if (candidate.network_result==0 && candidate.network.link_up>1) return UserABI::InvalidArgument;
    if (candidate.network_result!=0) candidate.network={};
    output=candidate;
    return 0;
}
}
#endif
#endif
