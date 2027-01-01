#include "ssh_manager_fixture.h"
#include "ssh_service_manager.h"
#include "socket_service.h"
#include "adapter.h"
#include "../../process/process.h"
#include "../../port.h"

#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
#include "service_fixture.h"
#endif

namespace YuanxiangOS::Net::SSHService {
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
namespace {
unsigned phase = 0;
uint32_t first_pid = 0;
uint32_t stopped_at = 0;
void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt != 10000; ++attempt) {
            if (inb(0x3fd) & 0x20u) { outb(0x3f8, static_cast<uint8_t>(*text)); break; }
        }
        ++text;
    }
}
bool start_fixture() {
    SSHConfig::Configuration configuration = {};
    configuration.version = SSHConfig::Version;
    configuration.port = 2222;
    for (unsigned i = 0; i != 32; ++i) {
        configuration.authorized_key[i] = fixture_authorized_key[i];
        configuration.host_seed[i] = fixture_host_seed[i];
        configuration.host_public[i] = fixture_host_public[i];
    }
    const bool started = start(configuration);
    const bool duplicate_rejected = started && !start(configuration);
    volatile uint8_t* clear = reinterpret_cast<volatile uint8_t*>(&configuration);
    for (unsigned i = 0; i != sizeof(configuration); ++i) clear[i] = 0;
    return started && duplicate_rejected;
}
void fail() {
    stop();
    phase = 255;
    log("[SSH-MANAGER] LIFECYCLE FAIL\r\n");
}
}
#endif

void poll_fixture() {
#if defined(YUANXIANGOS_SSH_SERVICE_FIXTURE)
    poll();
    if (phase == 255 || phase == 4) return;
    if (!Lwip::ready() || !Lwip::connected() || !Lwip::address()) return;
    if (phase == 0) {
        if (!start_fixture()) { fail(); return; }
        first_pid = status().pid;
        phase = 1;
        return;
    }
    if (status().state == State::Failed) { fail(); return; }
    if (phase == 1 && status().state == State::Running) {
        if (!Sockets::listener_active(first_pid, 2222)) { fail(); return; }
        log("[SSH-MANAGER] START AND DUPLICATE REJECTION PASS\r\n");
        if (!stop()) { fail(); return; }
        Process::ProcessInfo info = {};
        if (status().state != State::Stopped || status().pid || Sockets::listener_active(first_pid, 2222) || Sockets::active_count(first_pid) != 0 || Process::Manager::inspect(first_pid, info)) { fail(); return; }
        stopped_at = Process::Manager::ticks();
        phase = 2;
        log("[SSH-MANAGER] STOP AND REAP PASS\r\n");
        return;
    }
    if (phase == 2 && uint32_t(Process::Manager::ticks() - stopped_at) >= 100u) {
        if (!start_fixture() || status().pid == first_pid) { fail(); return; }
        phase = 3;
        return;
    }
    if (phase == 3 && status().state == State::Running) {
        if (!Sockets::listener_active(status().pid, 2222)) { fail(); return; }
        phase = 4;
        log("[SSH-MANAGER] RESTART PASS\r\n");
    }
#endif
}
}
