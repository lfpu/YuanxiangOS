#include "identity_service.h"
#include "../security/trusted_application.h"
#include "trusted_app_digest.h"

namespace YuanxiangOS::Services::Identity {
namespace {
bool initialized = false;
bool healthy = false;
Statistics counters{};

void increment(uint64_t& value) {
    if (value != UINT64_MAX) ++value;
}
}

bool initialize() {
    if (initialized) return healthy;
    initialized = true;
    constexpr uint8_t expected[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
        0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
        0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
    };
    constexpr char sample[] = "abc";
    uint8_t actual[Security::Sha256::DigestBytes] = {};
    uint8_t digest_bits = 0, viewer_bits = 0;
    for (uint32_t i = 0; i < Security::Sha256::DigestBytes; ++i) {
        digest_bits |= Security::TrustedApp::TerminalDigest[i];
        viewer_bits |= Security::TrustedApp::LogViewerDigest[i];
    }
    healthy = Security::TrustedApp::TerminalBytes != 0 && digest_bits != 0 &&
        Security::TrustedApp::LogViewerBytes != 0 && viewer_bits != 0 &&
              Security::Sha256::digest(sample, sizeof(sample) - 1, actual) &&
              Security::Sha256::equal(actual, expected);
    return healthy;
}

Process::CapabilityMask authorize_terminal(const void* image, uint32_t bytes) {
    const auto capabilities = initialized && healthy
        ? Security::executable_capabilities(image, bytes,
            Security::TrustedApp::TerminalBytes, Security::TrustedApp::TerminalDigest)
        : Process::Capability::None;
    auto granted = capabilities;
    if (granted != Process::Capability::None) {
        granted |= Process::Capability::LogInspect | Process::Capability::ApplicationLaunch;
    } else if (initialized && healthy) {
        granted = Security::executable_capabilities(image, bytes,
            Security::TrustedApp::LogViewerBytes, Security::TrustedApp::LogViewerDigest,
            Process::Capability::LogInspect);
    }
    if (granted == Process::Capability::None) increment(counters.rejected);
    else increment(counters.verified);
    return granted;
}

Statistics statistics() { return counters; }

void poll() {
    // Identity verification is demand-driven at executable creation.
    // Ordinary authorization rejection is not a service health failure.
}

ServiceStatus status() {
    if (!initialized) return {ServiceState::Starting, true, true, 0, 0};
    return {healthy ? ServiceState::Running : ServiceState::Failed,
            true, true, 0, healthy ? 0u : 1u};
}

bool request_enabled(bool) { return false; }

}
