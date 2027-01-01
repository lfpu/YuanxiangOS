#include "status_json.h"

namespace YuanxiangOS::Web {

bool encode_status(const Management::ServerSnapshot& snapshot, BodyBuffer& output) {
    namespace M = Management;
    output.clear();
    const auto& memory = snapshot.memory;
    if (!memory.total_pages || !memory.page_bytes ||
        (memory.page_bytes & (memory.page_bytes - 1u)) ||
        uint64_t(memory.free_pages) + memory.reserved_pages + memory.allocated_pages > memory.total_pages ||
        snapshot.service_count > M::SnapshotService::Capacity ||
        snapshot.processes.count > M::SnapshotQuery::ProcessCapacity) return false;

    for (uint32_t i = 0; i < snapshot.service_count; ++i) {
        const auto& row = snapshot.services[i];
        if (!M::valid_snapshot_entry(row.entry) ||
            !M::valid_snapshot_status(row.status, row.entry.id)) return false;
        for (uint32_t j = 0; j < i; ++j) {
            const auto& previous = snapshot.services[j].entry;
            if (previous.id == row.entry.id) return false;
            size_t n = 0;
            while (row.entry.name[n] && row.entry.name[n] == previous.name[n]) ++n;
            if (row.entry.name[n] == previous.name[n]) return false;
        }
    }
    if (snapshot.network_result > 0 ||
        (snapshot.network_result == 0 && snapshot.network.link_up > 1)) return false;

    bool ok = output.append("{\"memory\":{\"total_pages\":") &&
        output.decimal(memory.total_pages) &&
        output.append(",\"free_pages\":") && output.decimal(memory.free_pages) &&
        output.append(",\"reserved_pages\":") && output.decimal(memory.reserved_pages) &&
        output.append(",\"allocated_pages\":") && output.decimal(memory.allocated_pages) &&
        output.append(",\"page_bytes\":") && output.decimal(memory.page_bytes) &&
        output.append("},\"process_count\":") && output.decimal(snapshot.processes.count) &&
        output.append(",\"network\":");
    if (ok) {
        if (snapshot.network_result != 0) ok = output.append("null");
        else ok = output.append(snapshot.network.link_up ? "{\"link_up\":true}" : "{\"link_up\":false}");
    }
    ok = ok && output.append(",\"services\":[");
    constexpr const char* states[] = {"stopped", "starting", "running", "stopping", "failed"};
    for (uint32_t i = 0; ok && i < snapshot.service_count; ++i) {
        const auto& row = snapshot.services[i];
        ok = (i == 0 || output.append(",")) &&
            output.append("{\"id\":") && output.decimal(row.entry.id) &&
            output.append(",\"name\":\"") && output.append(row.entry.name) &&
            output.append("\",\"state\":\"") && output.append(states[row.status.state]) &&
            output.append("\",\"configured\":") && output.append(row.status.configured ? "true" : "false") &&
            output.append(",\"enabled\":") && output.append(row.status.enabled ? "true" : "false") &&
            output.append("}");
    }
    ok = ok && output.append("]}\n");
    if (!ok) output.clear();
    return ok;
}

}
