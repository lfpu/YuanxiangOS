#include <cassert>
#include <cstdio>
#include <cstring>
#include "../../kernel/services/web_configuration_slot.h"

namespace C = YuanxiangOS::WebConfiguration;
using Slot = YuanxiangOS::Services::WebConfigurationSlot;

static bool empty(const C::Configuration& value) {
    return !C::nonzero(reinterpret_cast<const uint8_t*>(&value), sizeof(value));
}

int main() {
    Slot slot;
    C::Configuration config{}, output{};
    assert(!slot.provision(config));
    assert(!slot.bind_owner(1));
    assert(!slot.peek(1, output) && empty(output));
    config.version = C::Version;
    config.port = C::Port;
    config.principal = 7;
    config.iterations = C::PasswordIterations;
    config.salt[0] = 1;
    config.verifier[0] = 2;
    config.certificate_bytes = 1;
    config.private_key_bytes = 1;
    // Synthetic structural test bytes, not actual cryptographic material.
    config.certificate[0] = 3;
    config.private_key[0] = 4;
    assert(C::valid(config));
    puts("[PASS] Default denied and explicit structural configuration");

    auto invalid = config;
    invalid.port = 8080;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.version++;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.principal = 0;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.iterations--;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.reserved[0] = 1;
    assert(!slot.provision(invalid));
    puts("[PASS] Version, port, principal, iterations and reserved field validation");

    invalid = config;
    invalid.certificate_bytes = C::CertificateCapacity + 1;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.private_key_bytes = 0;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.private_key[1] = 0xff;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.salt[0] = 0;
    assert(!slot.provision(invalid));
    invalid = config;
    invalid.verifier[0] = 0;
    assert(!slot.provision(invalid));
    puts("[PASS] Bounds, canonical tails and nonzero credential checks");

    assert(slot.provision(config));
    assert(!slot.provision(config));
    assert(!slot.peek(100, output));
    assert(!slot.bind_owner(0));
    assert(slot.bind_owner(100));
    assert(!slot.bind_owner(100));
    assert(!slot.bind_owner(200));
    output = config;
    assert(!slot.peek(200, output) && empty(output));
    assert(!slot.consume(200));
    slot.release_owner(200);
    puts("[PASS] Exclusive PID ownership and cross-owner rejection");

    assert(slot.peek(100, output));
    assert(std::memcmp(&output, &config, sizeof(config)) == 0);
    C::clear(output);
    assert(slot.peek(100, output));
    assert(std::memcmp(&output, &config, sizeof(config)) == 0);
    assert(slot.consume(100));
    assert(!slot.consume(100));
    assert(!slot.peek(100, output) && empty(output));
    assert(!slot.provision(config));
    puts("[PASS] Non-consuming peek, copy retry and one-shot delivery");

    for (uint32_t pid = 100; pid < 200; ++pid) {
        slot.release_owner(pid);
        assert(slot.provision(config));
        assert(slot.bind_owner(pid + 1));
        assert(!slot.peek(pid, output) && empty(output));
        assert(slot.peek(pid + 1, output));
        if (pid % 2) assert(slot.consume(pid + 1));
        slot.release_owner(pid);
        assert(!slot.provision(config));
    }
    slot.release_owner(200);
    assert(!slot.peek(200, output) && empty(output));
    C::clear(config);
    C::clear(invalid);
    assert(empty(config) && empty(invalid) && empty(output));
    puts("[PASS] 100 owner lifecycle rounds and explicit secret clearing");
    puts("Web configuration slot: PASS 6/6");
}
