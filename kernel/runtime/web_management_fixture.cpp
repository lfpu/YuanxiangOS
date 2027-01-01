#include "web_management_fixture.h"
#if !defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#error WebManagement fixture must not enter normal kernels
#endif

#include "../loader/supervised_manifest.h"
#include "../services/web_configuration.h"
#include "../services/web_time_fixture.h"
#include "../security/web_management_identity.h"
#include "../net/lwip_port/socket_service.h"
#include "../net/lwip_port/adapter.h"
#include "../process/process.h"
#include "../process/execution_manager.h"
#include "../fs.h"
#include "../port.h"
#include "web_management_digest.h"
#include "web_fixture_configuration.h"
#include "web_ownership_probe.h"
#include "web_peer_ownership_probe.h"
#include "../../sdk/include/yuanxiangos/service.h"
#include "../../sdk/include/yuanxiangos/web_management.h"

namespace YuanxiangOS::Runtime::WebManagementFixture {
namespace {
using Process::Manager;
namespace D = Services::WebDeployment;
namespace F = WebFixtureData;
namespace C = WebConfiguration;
uint32_t pid = 0;
uint32_t probe_pid = 0;
uint32_t peer_probe_pid = 0;
uint32_t peer_probe_handle = 0;
uint32_t peer_probe_started = 0;
bool peer_probe_passed = false;
uint32_t started = 0;
static_assert(sizeof(C::Configuration) == 2656);
static_assert(sizeof(UserABI::WebManagement::TimeObservation) == 24);
static_assert(sizeof(UserABI::Service::Status) == 32);
bool attempted = false;
bool finished = false;

void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt < 10000u; ++attempt) {
            if (inb(0x3fd) & 0x20u) {
                outb(0x3f8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}

void fail() {
    if (peer_probe_pid) {
        Manager::terminate(peer_probe_pid, 0xffffffffu);
        Manager::reap(peer_probe_pid);
        peer_probe_pid = 0;
    }
    if (probe_pid) {
        Manager::terminate(probe_pid, 0xffffffffu);
        Manager::reap(probe_pid);
        probe_pid = 0;
    }
    if (pid) {
        Net::Sockets::release_owner(pid);
        D::fixture_clock.release_owner(pid);
        Process::ExecutionManager::cancel(pid, 0xffffffffu);
    }
    D::configuration_slot.clear();
    log("[WEB-MANAGEMENT-FIXTURE] FAIL\r\n");
    finished = true;
}

bool provision() {
    static C::Configuration configuration{};
    configuration.version = C::Version;
    configuration.port = C::Port;
    configuration.principal = 7;
    configuration.iterations = C::PasswordIterations;
    static_assert(sizeof(F::Certificate) <= C::CertificateCapacity);
    static_assert(sizeof(F::PrivateKey) <= C::PrivateKeyCapacity);
    static_assert(sizeof(F::Salt) == 32 && sizeof(F::Verifier) == 32);
    configuration.certificate_bytes = sizeof(F::Certificate);
    configuration.private_key_bytes = sizeof(F::PrivateKey);
    for (unsigned i = 0; i < sizeof(F::Certificate); ++i) configuration.certificate[i] = F::Certificate[i];
    for (unsigned i = 0; i < sizeof(F::PrivateKey); ++i) configuration.private_key[i] = F::PrivateKey[i];
    for (unsigned i = 0; i < 32; ++i) {
        configuration.salt[i] = F::Salt[i];
        configuration.verifier[i] = F::Verifier[i];
    }
    const bool result = D::configuration_slot.provision(configuration);
    C::clear(configuration);
    return result;
}
}

void poll() {
    if (finished) return;
    if (!attempted) {
        if (!Net::Lwip::ready() || !Net::Lwip::connected() || !Net::Lwip::address()) return;
        attempted = true;
        log("[WEB-MANAGEMENT-FIXTURE] START\r\n");
        FS::Handle file{};
        if (!FS::open("/Applications/WebManagement.xap", &file) || !file.entry || !file.entry->data) {
            fail(); return;
        }
        const auto capability = Security::web_management_capabilities(file.entry->data,
            file.entry->size, Security::TrustedApp::WebManagementBytes,
            Security::TrustedApp::WebManagementDigest);
        if (capability != Process::Capability::ServiceInspect) {
            log("[WEB-STARTUP] IDENTITY REJECTED\r\n"); fail(); return;
        }
        if (!Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
                102u, UserABI::ApplicationType::Service)) {
            log("[WEB-STARTUP] MANIFEST REJECTED\r\n"); fail(); return;
        }
        if (!provision()) {
            log("[WEB-STARTUP] CONFIGURATION REJECTED\r\n"); fail(); return;
        }
        log("[WEB-STARTUP] IDENTITY MANIFEST CONFIGURATION PASS\r\n");
        // The ordinary probe is runnable; the authorized service remains
        // scheduler-gated until ownership denials and reclamation succeed.
        // FIFO ordering alone is not an execution synchronization boundary.
        probe_pid = Manager::create_test_process(WebOwnershipProbe::Program,
            sizeof(WebOwnershipProbe::Program));
        if (!probe_pid || Manager::has_capabilities(probe_pid, Process::Capability::ServiceInspect) ||
            Manager::has_capabilities(probe_pid, Process::Capability::ServiceControl)) {
            fail(); return;
        }
        if (Process::ExecutionManager::prepare_supervised(*file.entry, 102u,
                UserABI::ApplicationType::Service, pid) != Result::Ok) {
            log("[WEB-STARTUP] PROCESS CREATION FAILED\r\n"); fail(); return;
        }
        if (!Manager::grant_capabilities(pid, capability)) {
            log("[WEB-STARTUP] CAPABILITY BIND FAILED\r\n"); fail(); return;
        }
        if (!D::configuration_slot.bind_owner(pid)) {
            log("[WEB-STARTUP] CONFIGURATION OWNER BIND FAILED\r\n"); fail(); return;
        }
        if (!D::fixture_clock.bind(pid, F::Epoch)) {
            log("[WEB-STARTUP] CLOCK BIND FAILED\r\n"); fail(); return;
        }
        if (!Net::Sockets::authorize_listener(pid, C::Port)) {
            log("[WEB-STARTUP] LISTENER AUTHORIZATION FAILED\r\n"); fail(); return;
        }
        log("[WEB-STARTUP] SUPERVISOR AUTHORIZATION PASS\r\n");
        started = Manager::ticks();
        return;
    }
    if (probe_pid) {
        Process::ProcessInfo probe{};
        if (!Manager::inspect(probe_pid, probe)) { fail(); return; }
        if (probe.state != Process::State::Exited) {
            if (probe.state == Process::State::Faulted) {
                log("[WEB-OWNERSHIP] PROBE FAULTED\r\n"); fail(); return;
            }
            if (Manager::ticks() - started >= 1000u) {
                log("[WEB-OWNERSHIP] PROBE TIMEOUT\r\n"); fail(); return;
            }
            return;
        }
        // Require successful denials before the legitimate service dispatches.
        Process::ProcessInfo service{};
        if (probe.exit_code != 0) {
            log("[WEB-OWNERSHIP] PROBE EXIT FAILED\r\n"); fail(); return;
        }
        if (!probe.dispatches) {
            log("[WEB-OWNERSHIP] PROBE NOT DISPATCHED\r\n"); fail(); return;
        }
        if (!Manager::inspect(pid, service)) {
            log("[WEB-OWNERSHIP] SERVICE INSPECTION FAILED\r\n"); fail(); return;
        }
        if (service.dispatches != 0) {
            log("[WEB-OWNERSHIP] SERVICE DISPATCHED BEFORE PROBE COMPLETION\r\n"); fail(); return;
        }
        if (Net::Sockets::active_count(probe_pid) != 0) {
            log("[WEB-OWNERSHIP] UNAUTHORIZED SOCKET RETAINED\r\n"); fail(); return;
        }
        static C::Configuration staged{};
        const bool still_available = D::configuration_slot.peek(pid, staged) && C::valid(staged);
        C::clear(staged);
        UserABI::WebManagement::TimeObservation observation{};
        if (!still_available) {
            log("[WEB-OWNERSHIP] CONFIGURATION PRESERVATION FAILED\r\n"); fail(); return;
        }
        if (!D::fixture_clock.observe(pid, observation) ||
            observation.fixture != 1 || observation.reserved != 0) {
            log("[WEB-OWNERSHIP] CLOCK OBSERVATION FAILED\r\n"); fail(); return;
        }
        if (!Manager::reap(probe_pid) || Manager::inspect(probe_pid, probe)) {
            log("[WEB-OWNERSHIP] PROBE RECLAMATION FAILED\r\n"); fail(); return;
        }
        probe_pid = 0;
        log("[WEB-OWNERSHIP] RING3 CONFIG TIME INSPECT CONTROL LISTEN DENIED PASS\r\n");
        log("[WEB-OWNERSHIP] LEGITIMATE CONFIG PRESERVED AND PROBE REAPED PASS\r\n");
        if (!Process::ExecutionManager::commit(pid)) {
            log("[WEB-STARTUP] EXECUTION GATE RELEASE FAILED\r\n"); fail(); return;
        }
        started = Manager::ticks();
        log("[WEB-STARTUP] EXECUTION GATE RELEASED PASS\r\n");
    }
    // Test a real connected endpoint, not an invented or stale handle.
    // The supervisor observes it in main context while the legitimate
    // service is awaiting the first TLS ClientHello.
    if (!peer_probe_passed) {
        if (!peer_probe_pid) {
            const uint32_t handle = Net::Sockets::fixture_connected_handle(pid);
            if (handle) {
                uint32_t address = 0, port = 0;
                if (Net::Sockets::peer(pid, handle, address, port) != 0 || !address || !port) {
                    fail(); return;
                }
                uint8_t program[sizeof(WebPeerOwnershipProbe::Program)]{};
                if (!WebPeerOwnershipProbe::prepare(handle, program)) { fail(); return; }
                peer_probe_pid = Manager::create_test_process(program, sizeof(program));
                if (!peer_probe_pid || peer_probe_pid == pid ||
                    Manager::has_capabilities(peer_probe_pid, Process::Capability::ServiceInspect)) {
                    fail(); return;
                }
                peer_probe_handle = handle;
                peer_probe_started = Manager::ticks();
            }
        } else {
            Process::ProcessInfo probe{};
            if (!Manager::inspect(peer_probe_pid, probe)) { fail(); return; }
            if (probe.state == Process::State::Faulted ||
                Manager::ticks() - peer_probe_started >= 300u) { fail(); return; }
            if (probe.state == Process::State::Exited) {
                uint32_t address = 0, port = 0;
                if (probe.exit_code != 0 || !probe.dispatches ||
                    Net::Sockets::peer(pid, peer_probe_handle, address, port) != 0 ||
                    !address || !port || Net::Sockets::active_count(peer_probe_pid) != 0 ||
                    !Manager::reap(peer_probe_pid) || Manager::inspect(peer_probe_pid, probe)) {
                    fail(); return;
                }
                peer_probe_pid = 0;
                peer_probe_handle = 0;
                peer_probe_passed = true;
                log("[WEB-OWNERSHIP] LIVE FOREIGN SOCKET PEER DENIED PASS\r\n");
            }
        }
    }
    Process::ProcessInfo info{};
    if (!Manager::inspect(pid, info)) { fail(); return; }
    const bool exited = info.state == Process::State::Exited;
    if (!exited && info.state != Process::State::Faulted && Manager::ticks() - started < 15000u) return;
    if (!exited || info.exit_code != 0 || !peer_probe_passed) { fail(); return; }
    if (!Process::ExecutionManager::reap(pid)) { fail(); return; }
    Process::ProcessInfo remaining{};
    if (Manager::inspect(pid, remaining) || Net::Sockets::active_count(pid)) { fail(); return; }
    log("[WEB-MANAGEMENT-FIXTURE] PASS\r\n");
    finished = true;
}
}
