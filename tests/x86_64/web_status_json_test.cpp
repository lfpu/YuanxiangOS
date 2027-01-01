#include <assert.h>
#include <stdio.h>
#include <string>
#include "../../apps/web_management/status_json.h"

using namespace YuanxiangOS::Web;
namespace M = YuanxiangOS::Management;

static M::ServerSnapshot fixture() {
    M::ServerSnapshot snapshot{};
    snapshot.memory.total_pages = 1000;
    snapshot.memory.free_pages = 700;
    snapshot.memory.reserved_pages = 100;
    snapshot.memory.allocated_pages = 200;
    snapshot.memory.page_bytes = 4096;
    snapshot.processes.count = 1;
    snapshot.processes.entries[0].pid = 12345;
    snapshot.processes.entries[0].state = 1;
    snapshot.network_result = 0;
    snapshot.network.link_up = 1;
    snapshot.service_count = 1;
    auto& row = snapshot.services[0];
    row.entry.version = M::SnapshotService::InterfaceVersion;
    row.entry.id = 1;
    const char name[] = "identity";
    for (size_t i = 0; i < sizeof(name); ++i) row.entry.name[i] = name[i];
    row.status.version = M::SnapshotService::InterfaceVersion;
    row.status.id = 1;
    row.status.state = 2;
    row.status.configured = 1;
    row.status.enabled = 1;
    row.status.pid = 54321;
    return snapshot;
}

int main() {
    BodyBuffer output;
    auto snapshot = fixture();
    assert(encode_status(snapshot, output));
    const std::string json(output.data(), output.size());
    assert(json == "{\"memory\":{\"total_pages\":1000,\"free_pages\":700,\"reserved_pages\":100,\"allocated_pages\":200,\"page_bytes\":4096},\"process_count\":1,\"network\":{\"link_up\":true},\"services\":[{\"id\":1,\"name\":\"identity\",\"state\":\"running\",\"configured\":true,\"enabled\":true}]}\n");
    assert(json.find("12345") == std::string::npos);
    assert(json.find("54321") == std::string::npos);
    puts("[PASS] Exact JSON schema and sensitive field exclusion");

    snapshot.network_result = YuanxiangOS::UserABI::PermissionDenied;
    assert(encode_status(snapshot, output));
    assert(std::string(output.data(), output.size()).find("\"network\":null") != std::string::npos);
    snapshot.network_result = 1;
    assert(!encode_status(snapshot, output) && output.size() == 0);
    snapshot = fixture();
    snapshot.network.link_up = 2;
    assert(!encode_status(snapshot, output));
    puts("[PASS] Network denial and invalid network state");

    snapshot = fixture();
    snapshot.memory.free_pages = 1001;
    assert(!encode_status(snapshot, output) && output.size() == 0);
    snapshot = fixture();
    snapshot.memory.page_bytes = 4095;
    assert(!encode_status(snapshot, output));
    snapshot = fixture();
    snapshot.processes.count = M::SnapshotQuery::ProcessCapacity + 1;
    assert(!encode_status(snapshot, output));
    snapshot = fixture();
    snapshot.service_count = M::SnapshotService::Capacity + 1;
    assert(!encode_status(snapshot, output));
    puts("[PASS] Invalid memory statistics and capacity boundaries");

    snapshot = fixture();
    snapshot.services[0].entry.name[0] = '"';
    assert(!encode_status(snapshot, output));
    snapshot = fixture();
    for (auto& c : snapshot.services[0].entry.name) c = 'a';
    assert(!encode_status(snapshot, output));
    snapshot = fixture();
    snapshot.services[0].status.state = 255;
    assert(!encode_status(snapshot, output));
    snapshot = fixture();
    snapshot.services[0].status.id = 2;
    assert(!encode_status(snapshot, output));
    puts("[PASS] JSON injection, unterminated names and invalid service metadata");

    snapshot = fixture();
    snapshot.service_count = 2;
    snapshot.services[1] = snapshot.services[0];
    assert(!encode_status(snapshot, output));
    snapshot.services[1].entry.id = 2;
    snapshot.services[1].status.id = 2;
    assert(!encode_status(snapshot, output));
    puts("[PASS] Duplicate service identifiers and names rejected");

    snapshot = fixture();
    snapshot.service_count = M::SnapshotService::Capacity;
    for (uint32_t i = 0; i < snapshot.service_count; ++i) {
        auto& row = snapshot.services[i];
        row = snapshot.services[0];
        row.entry.id = i + 1;
        row.status.id = i + 1;
        for (size_t n = 0; n + 1 < sizeof(row.entry.name); ++n) row.entry.name[n] = 'a';
        row.entry.name[0] = static_cast<char>('a' + i);
        row.entry.name[sizeof(row.entry.name) - 1] = 0;
    }
    assert(encode_status(snapshot, output));
    RequestDispatcher::Response response;
    response.result = RequestDispatcher::Result::StatusSuccess;
    WireBuffer wire;
    assert(encode_response(response, &output, wire));
    assert(output.size() < ResponseBodyCapacity && wire.size() < WireResponseCapacity);
    printf("[PASS] Maximum service snapshot: body=%zu wire=%zu bytes\n", output.size(), wire.size());
    puts("Web status JSON: PASS 6/6");
    return 0;
}
