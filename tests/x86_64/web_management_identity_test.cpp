#include <cassert>
#include <cstdio>
#include <cstring>
#include "../../kernel/security/web_management_identity.h"
#include "../../kernel/security/trusted_application.h"

using namespace YuanxiangOS::Security;
using namespace YuanxiangOS::Process;

int main() {
    uint8_t image[128]{};
    for (unsigned i = 0; i < sizeof(image); ++i) image[i] = static_cast<uint8_t>(i);
    uint8_t digest[Sha256::DigestBytes]{};
    assert(Sha256::digest(image, sizeof(image), digest));
    const auto granted = web_management_capabilities(image, sizeof(image), sizeof(image), digest);
    assert(granted == Capability::ServiceInspect);
    assert(Capability::permits(granted, Capability::ServiceInspect));
    assert(!Capability::permits(granted, Capability::ServiceControl));
    assert(!Capability::permits(granted, Capability::ServiceInspect | Capability::ServiceControl));
    puts("[PASS] Web identity grants inspection only");

    assert(web_management_capabilities(nullptr, sizeof(image), sizeof(image), digest) == Capability::None);
    assert(web_management_capabilities(image, sizeof(image), sizeof(image), nullptr) == Capability::None);
    assert(web_management_capabilities(image, 0, 0, digest) == Capability::None);
    assert(web_management_capabilities(image, sizeof(image) - 1, sizeof(image), digest) == Capability::None);
    assert(web_management_capabilities(image, sizeof(image), sizeof(image) + 1, digest) == Capability::None);
    puts("[PASS] Invalid executable identity rejected");

    uint8_t modified[sizeof(image)]{};
    for (unsigned i = 0; i < sizeof(image); ++i) {
        std::memcpy(modified, image, sizeof(image));
        modified[i] ^= 1u;
        assert(web_management_capabilities(modified, sizeof(modified), sizeof(image), digest) == Capability::None);
    }
    puts("[PASS] All 128 single-byte executable mutations rejected");

    assert(executable_capabilities(image, sizeof(image), sizeof(image), digest) ==
           (Capability::ServiceInspect | Capability::ServiceControl));
    assert(web_management_capabilities(image, sizeof(image), sizeof(image), digest) == Capability::ServiceInspect);
    puts("[PASS] Existing Terminal authorization remains independent");
    puts("Web management identity: PASS 4/4");
    return 0;
}
