#include "../../kernel/security/trusted_application.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Security;
using namespace YuanxiangOS::Process;

int main() {
    uint8_t image[128] = {};
    for (unsigned i = 0; i < sizeof(image); ++i) image[i] = static_cast<uint8_t>(i);
    uint8_t digest[Sha256::DigestBytes];
    assert(Sha256::digest(image, sizeof(image), digest));
    const auto expected = Capability::ServiceInspect | Capability::ServiceControl;
    const auto granted = executable_capabilities(image, sizeof(image), sizeof(image), digest);
    assert(granted == expected);
    assert(Capability::permits(granted, Capability::ServiceInspect));
    assert(Capability::permits(granted, Capability::ServiceControl));
    assert(Capability::permits(granted, expected));
    assert(!Capability::permits(Capability::None, Capability::ServiceInspect));
    assert(!Capability::permits(Capability::ServiceInspect, Capability::ServiceControl));
    assert(!Capability::permits(Capability::ServiceControl, expected));
    assert(!Capability::permits(granted, Capability::None));
    assert(!Capability::permits(0x80000000u, 0x80000000u));
    assert(!Capability::permits(granted | 0x80000000u, Capability::ServiceInspect));
    assert(!Capability::valid(0xffffffffu));
    assert(Capability::valid(Capability::None));
    assert(executable_capabilities(nullptr, sizeof(image), sizeof(image), digest) == Capability::None);
    assert(executable_capabilities(image, sizeof(image), sizeof(image), nullptr) == Capability::None);
    assert(executable_capabilities(image, 0, 0, digest) == Capability::None);
    assert(executable_capabilities(image, sizeof(image) - 1, sizeof(image), digest) == Capability::None);
    uint8_t modified[sizeof(image)];
    for (unsigned i = 0; i < sizeof(image); ++i) {
        std::memcpy(modified, image, sizeof(image));
        modified[i] ^= 1u;
        assert(executable_capabilities(modified, sizeof(modified), sizeof(image), digest) == Capability::None);
    }
    assert(executable_capabilities(image, sizeof(image), sizeof(image), digest) == expected);
    const auto viewer = executable_capabilities(image, sizeof(image), sizeof(image), digest, Capability::LogInspect);
    assert(viewer == Capability::LogInspect);
    assert(Capability::permits(viewer, Capability::LogInspect));
    assert(!Capability::permits(viewer, Capability::ServiceInspect));
    assert(!Capability::permits(viewer, Capability::ServiceControl));
    assert(!Capability::permits(granted, Capability::LogInspect));
    assert(executable_capabilities(modified, sizeof(modified), sizeof(image), digest, Capability::LogInspect) == Capability::None);
    assert(executable_capabilities(image, sizeof(image), sizeof(image), digest, 0x80000000u) == Capability::None);
    std::puts("PASS: trusted executable identity, mutation rejection and read-only Log Viewer capability isolation");
    return 0;
}
