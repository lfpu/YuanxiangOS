#include "../../sdk/include/yuanxiangos/service_client.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using YuanxiangOS::Management::ServiceClient;
namespace S = YuanxiangOS::UserABI::Service;
namespace U = YuanxiangOS::UserABI;

namespace {
bool enabled = true;
bool denied = false;
bool malformed = false;
unsigned requests = 0;

int32_t enumerate(uint32_t index, S::Entry& out) {
    if (denied) return U::PermissionDenied;
    if (index) return 0;
    out = {};
    out.version = S::InterfaceVersion;
    out.id = S::SSH;
    if (malformed) std::memset(out.name, 'a', sizeof(out.name));
    else std::strcpy(out.name, "ssh");
    return 1;
}

int32_t inspect(uint32_t id, S::Status& out) {
    if (denied) return U::PermissionDenied;
    if (id != S::SSH) return S::NotFound;
    out = {S::InterfaceVersion, id, enabled ? 2u : 0u, 1u, enabled ? 1u : 0u, enabled ? 42u : 0u, 0u, 0u};
    return 0;
}

int32_t control(uint32_t id, bool value) {
    if (denied) return U::PermissionDenied;
    assert(id == S::SSH);
    ++requests;
    enabled = value;
    return 0;
}

void output(void* context, const char* text) {
    static_cast<std::string*>(context)->append(text);
}

std::string text;
ServiceClient client({enumerate, inspect, control});

void check(const char* command, bool success, const char* expected) {
    text.clear();
    assert((client.execute(command, output, &text) == 0) == success);
    assert(text.find(expected) != std::string::npos);
}
}

int main() {
    assert(ServiceClient::recognizes("service list"));
    assert(ServiceClient::recognizes("  service status ssh"));
    assert(!ServiceClient::recognizes("services"));
    assert(!ServiceClient::recognizes(nullptr));
    check("service list", true, "1 ssh");
    check("service status ssh", true, "State: Running");
    check("service stop ssh", true, "Service stop requested.");
    check("service status ssh", true, "State: Stopped");
    check("service start ssh", true, "Service start requested.");
    assert(requests == 2);
    check("service status nonexistent", false, "Service not found.");
    check("service", false, "Usage:");
    check("service list ssh", false, "Usage:");
    check("service stop", false, "Usage:");
    check("service stop ssh extra", false, "Usage:");
    check("service stop abcdefghijklmnopqrstuvwxyz", false, "Usage:");
    check("service abcdefghijklmnopqrstuvwxyz ssh", false, "Usage:");
    denied = true;
    check("service list", false, "permission denied");
    check("service status ssh", false, "permission denied");
    check("service start ssh", false, "permission denied");
    check("service stop ssh", false, "permission denied");
    assert(requests == 2);
    denied = false;
    malformed = true;
    check("service list", false, "Invalid service management response");
    assert(requests == 2);
    std::puts("PASS: shared service client parsing, listing, inspection, queued control, permission rejection and response validation");
    return 0;
}
