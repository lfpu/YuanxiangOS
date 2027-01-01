#include "../../loader/supervised_manifest.h"
#include "ssh_manager_fixture.h"
#include "ssh_service_manager.h"
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
#include "service_fixture.h"
extern "C" __attribute__((used, section(".rodata"))) const char yuanxiangos_fixture_marker[] = "GRAPHOS_TEST_ONLY_SSH_PRIVATE_KEY_V1";
#endif
#include "../ssh_config.h"
#include "probe_runner.h"
#include "adapter.h"
#include "socket_service.h"
#include "../../process/socket_wait_probe.h"
#include "../../fs.h"
#include "../../process/process.h"
#include "../../process/execution_manager.h"
#include "../../port.h"

namespace YuanxiangOS::Net::Lwip {
namespace {
using Process::Manager;
using Process::ProcessInfo;
using Process::State;
uint32_t pid = 0;
uint32_t started_at = 0;
bool attempted = false;
bool finished = false;
#if defined(YUANXIANGOS_SSH_CONFIG_PROBE)
uint32_t config_phase = 0;
#endif

void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt != 10000; ++attempt) {
            if (inb(0x3fd) & 0x20u) {
                outb(0x3f8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}
void hex(uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[9] = {};
    for (unsigned i = 0; i != 8; ++i) text[i] = digits[(value >> (28u - 4u * i)) & 15u];
    log(text);
}
}

void poll_network_probe() {
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
    SSHService::poll_fixture();
    return;
#endif
    if (finished || !ready() || !address()) return;
    if (!attempted) {
        attempted = true;
#if defined(YUANXIANGOS_SERVICE_MANAGER) && !defined(YUANXIANGOS_SSH_LOGIN_PROBE) && !defined(YUANXIANGOS_SSH_HANDSHAKE_PROBE) && !defined(YUANXIANGOS_SSH_MULTI_PROBE) && !defined(YUANXIANGOS_SSH_CONFIG_PROBE) && !defined(YUANXIANGOS_SSH_UNPROVISIONED_PROBE) && !defined(YUANXIANGOS_SSH_SERVICE_FIXTURE) && !defined(YUANXIANGOS_CRYPTO_PROBE)
        if (!Process::SocketWaitProbe::run()) {
            log("[SOCKET-WAIT] INTEGRATION TEST FAILED\r\n");
            finished=true;
            return;
        }
        log("[SOCKET-WAIT] RING3 CLOSE CANCELLATION AND RECLAIM PASS\r\n");
#endif
        FS::Handle file = {};
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
        constexpr const char* ProbePath = "/Applications/SSHService.xap";
#elif defined(YUANXIANGOS_SSH_UNPROVISIONED_PROBE)
        constexpr const char* ProbePath = "/Applications/SSHServiceConfigTest.xap";
#elif defined(YUANXIANGOS_SSH_CONFIG_PROBE)
        constexpr const char* ProbePath = "/Applications/SSHConfigProbe.xap";
#elif defined(YUANXIANGOS_SSH_MULTI_PROBE)
        constexpr const char* ProbePath = "/Applications/SSHMultiSessionProbe.xap";
#elif defined(YUANXIANGOS_SSH_LOGIN_PROBE)
        constexpr const char* ProbePath = "/Applications/SSHLoginProbe.xap";
#elif defined(YUANXIANGOS_SSH_HANDSHAKE_PROBE)
        constexpr const char* ProbePath = "/Applications/SSHHandshakeProbe.xap";
#elif defined(YUANXIANGOS_CRYPTO_PROBE)
        constexpr const char* ProbePath = "/Applications/CryptoProbe.xap";
#elif defined(YUANXIANGOS_LWIP_SERVER_PROBE)
        constexpr const char* ProbePath = "/Applications/NetworkServerProbe.xap";
#else
        constexpr const char* ProbePath = "/Applications/NetworkProbe.xap";
#endif
        if (!FS::open(ProbePath, &file) || !file.entry || !file.entry->data) {
            log("[NET-PROBE-RUNNER] SKIPPED: application absent\r\n");
            finished = true;
            return;
        }
        // Match the explicitly selected supervisor fixture, not metadata alone.
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
        constexpr uint32_t ExpectedId = 101;
        constexpr auto ExpectedType = UserABI::ApplicationType::Service;
#else
        constexpr auto ExpectedType = UserABI::ApplicationType::Diagnostic;
#if defined(YUANXIANGOS_SSH_UNPROVISIONED_PROBE)
        constexpr uint32_t ExpectedId = 208;
#elif defined(YUANXIANGOS_SSH_CONFIG_PROBE)
        constexpr uint32_t ExpectedId = 207;
#elif defined(YUANXIANGOS_SSH_MULTI_PROBE)
        constexpr uint32_t ExpectedId = 206;
#elif defined(YUANXIANGOS_SSH_LOGIN_PROBE)
        constexpr uint32_t ExpectedId = 205;
#elif defined(YUANXIANGOS_SSH_HANDSHAKE_PROBE)
        constexpr uint32_t ExpectedId = 204;
#elif defined(YUANXIANGOS_CRYPTO_PROBE)
        constexpr uint32_t ExpectedId = 203;
#elif defined(YUANXIANGOS_LWIP_SERVER_PROBE)
        constexpr uint32_t ExpectedId = 202;
#else
        constexpr uint32_t ExpectedId = 201;
#endif
#endif
        if (!Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
                ExpectedId, ExpectedType)) {
            log("[NET-PROBE-RUNNER] FAIL: manifest rejected\r\n");
            finished = true;
            return;
        }
        if (Process::ExecutionManager::prepare_supervised(*file.entry, ExpectedId,
                ExpectedType, pid) != Result::Ok) {
            log("[NET-PROBE-RUNNER] FAIL: cannot create process\r\n");
            finished = true;
            return;
        }
#if defined(YUANXIANGOS_LWIP_SERVER_PROBE) || defined(YUANXIANGOS_SSH_HANDSHAKE_PROBE) || defined(YUANXIANGOS_SSH_LOGIN_PROBE) || defined(YUANXIANGOS_SSH_MULTI_PROBE)
        // Only this explicitly selected development fixture is authorized.
#if defined(YUANXIANGOS_LWIP_SERVER_PROBE)
        constexpr uint16_t AuthorizedPort = 18082;
#else
        constexpr uint16_t AuthorizedPort = 2222;
#endif
        if (!Sockets::authorize_listener(pid, AuthorizedPort)) {
            Process::ExecutionManager::cancel(pid, 0xffffffffu);
            log("[NET-PROBE-RUNNER] FAIL: listener authorization\r\n");
            finished = true;
            return;
        }
#endif
#if defined(YUANXIANGOS_SSH_CONFIG_PROBE)
        if (config_phase == 1) {
            SSHConfig::Configuration fixture = {};
            fixture.version = SSHConfig::Version;
            fixture.port = 2222;
            fixture.authorized_key[0] = 1;
            fixture.host_seed[0] = 2;
            fixture.host_public[0] = 3;
            if (!SSHConfig::provision(fixture) || !SSHConfig::bind_owner(pid)) {
                SSHConfig::clear();
                Process::ExecutionManager::cancel(pid, 0xffffffffu);
                log("[NET-PROBE-RUNNER] FAIL: configuration authorization\r\n");
                finished = true;
                return;
            }
        }
#endif
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
        SSHConfig::Configuration configuration = {};
        configuration.version = SSHConfig::Version;
        configuration.port = 2222;
        for (unsigned i = 0; i != 32; ++i) {
            configuration.authorized_key[i] = fixture_authorized_key[i];
            configuration.host_seed[i] = fixture_host_seed[i];
            configuration.host_public[i] = fixture_host_public[i];
        }
        const bool configured = SSHConfig::provision(configuration) && SSHConfig::bind_owner(pid) && Sockets::authorize_listener(pid, 2222);
        volatile uint8_t* clear = reinterpret_cast<volatile uint8_t*>(&configuration);
        for (uint32_t i = 0; i != sizeof(configuration); ++i) clear[i] = 0;
        if (!configured) {
            SSHConfig::clear();
            Process::ExecutionManager::cancel(pid, 240);
            log("[NET-PROBE-RUNNER] FAIL: service provisioning\r\n");
            finished = true;
            return;
        }
#endif
        // Every selected fixture must complete its independent provisioning
        // before becoming eligible for Ring3 execution.
        if (!Process::ExecutionManager::commit(pid)) {
            Process::ExecutionManager::cancel(pid, 0xffffffffu);
            log("[NET-PROBE-RUNNER] FAIL: execution gate release\r\n");
            finished = true;
            return;
        }
        started_at = Manager::ticks();
        log("[NET-PROBE-RUNNER] START\r\n");
        return;
    }
    ProcessInfo info = {};
    if (!Manager::inspect(pid, info)) {
        log("[NET-PROBE-RUNNER] FAIL: process missing\r\n");
        finished = true;
        return;
    }
    const bool exited = info.state == State::Exited || info.state == State::Faulted;
#if defined(YUANXIANGOS_SSH_MULTI_PROBE) || defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
    constexpr uint32_t ProbeTimeout = 18000u;
#else
    constexpr uint32_t ProbeTimeout = 3000u;
#endif
    if (!exited && Manager::ticks() - started_at < ProbeTimeout) return;
    const bool success = info.state == State::Exited && info.exit_code == 0;
    const bool reaped = Process::ExecutionManager::cancel(pid, 0xffffffffu);
    log("[NET-PROBE-RUNNER] exit="); hex(info.exit_code);
    log(" fault="); hex(info.fault_vector);
    log(" dispatches="); hex(info.dispatches);
    log("\r\n");
#if defined(YUANXIANGOS_SSH_CONFIG_PROBE)
    if (success && reaped && config_phase == 0) {
        config_phase = 1;
        attempted = false;
        pid = 0;
        log("[SSH-CONFIG-RUNNER] UNAUTHORIZED PHASE COMPLETE\r\n");
        return;
    }
    SSHConfig::clear();
#endif
    log(success && reaped ? "[NET-PROBE-RUNNER] PASS\r\n" : "[NET-PROBE-RUNNER] FAIL\r\n");
    finished = true;
}
}
