#include "../../kernel/services/persistent_state.h"
#define main persistent_files_test_main
#include "persistent_files_test.cpp"
#undef main

namespace PS = YuanxiangOS::Services::PersistentState;
static PS::State state{};
static uint8_t batch[PS::LogCapacity + 1];

static void test_configuration_encoding() {
    uint8_t encoded[PS::ConfigBytes]{};
    PS::Configuration decoded{};
    assert(PS::encode_configuration({true, 1024}, encoded, sizeof(encoded)));
    assert(PS::decode_configuration(encoded, sizeof(encoded), decoded));
    assert(decoded.persist_logs && decoded.log_limit == 1024);
    assert(!PS::encode_configuration({true, 511}, encoded, sizeof(encoded)));
    assert(!PS::encode_configuration({true, 2049}, encoded, sizeof(encoded)));
    assert(!PS::encode_configuration({true, 1024}, encoded, sizeof(encoded) - 1));
    assert(!PS::decode_configuration(encoded, sizeof(encoded) - 1, decoded));
    assert(!decoded.persist_logs && decoded.log_limit == PS::LogCapacity);
    for (uint32_t offset : {0u, 8u, 12u, 19u}) {
        encoded[offset] ^= 0x80;
        assert(!PS::decode_configuration(encoded, sizeof(encoded), decoded));
        assert(!decoded.persist_logs);
        encoded[offset] ^= 0x80;
    }
    assert(PS::decode_configuration(encoded, sizeof(encoded), decoded));
    std::puts("[PASS] Persistent service configuration encoding and fail-closed defaults");
}

static void test_binding_and_batching() {
    assert(PS::poll(state, 0) == FS::Ok);
    assert(PS::enqueue(state, "ignored", 7, 0) == 0);
    assert(F::initialize_blank(volume, device, First) == FS::Ok);
    reset_counters();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(PS::bind(state, volume, 0) == FS::Busy);
    assert(!PS::configuration(state).persist_logs);
    assert(PS::enqueue(state, "ignored", 7, 0) == 0);
    assert(disk.operations == 0);
    assert(PS::update_configuration(state, {true, 1024}) == FS::Ok);
    assert(disk.operations == 20);
    reset_counters();
    const char text[] = {'a', '\n', '\x1b', 'b'};
    assert(PS::enqueue(state, text, sizeof(text), 1000) == sizeof(text));
    assert(disk.operations == 0);
    assert(PS::poll(state, 30999) == FS::Ok && disk.operations == 0);
    assert(PS::poll(state, 31000) == FS::Ok && disk.operations == 20);
    expect_file("service.log", "a??b", 4);
    assert(PS::statistics(state).committed_batches == 1);
    assert(PS::statistics(state).buffered_bytes == 0);

    std::memset(batch, 'X', sizeof(batch));
    assert(PS::enqueue(state, reinterpret_cast<const char*>(batch), PS::LogBatchBytes, 31001) == PS::LogBatchBytes);
    reset_counters();
    assert(PS::poll(state, 35999) == FS::Ok && disk.operations == 0);
    assert(PS::poll(state, 36000) == FS::Ok && disk.operations == 20);
    assert(state.history_length == PS::LogBatchBytes + 4);
    assert(PS::statistics(state).committed_batches == 2);
    assert(PS::enqueue(state, reinterpret_cast<const char*>(batch), sizeof(batch), 36001) == PS::LogCapacity);
    assert(PS::statistics(state).dropped_bytes == 1);
    assert(PS::poll(state, 41000) == FS::Ok);
    assert(state.history_length == 1024);
    for (uint32_t i = 0; i < state.history_length; ++i) assert(state.history[i] == 'X');
    expect_file("service.log", batch, 1024);
    PS::unbind(state);
    restart_volume();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(PS::configuration(state).persist_logs && PS::configuration(state).log_limit == 1024);
    assert(state.history_length == 1024 && disk.operations == 0);
    std::puts("[PASS] Persistent service binding, sanitization, batching, commit spacing, bounded history and restart");
}

static void test_configuration_updates() {
    assert(PS::update_configuration(state, {true, 512}) == FS::Ok);
    assert(state.dirty);
    reset_counters();
    assert(PS::poll(state, 4999) == FS::Ok && disk.operations == 0);
    assert(PS::poll(state, 5000) == FS::Ok && disk.operations == 20);
    assert(state.history_length == 512 && !state.dirty);
    expect_file("service.log", batch, 512);
    assert(PS::enqueue(state, "pending", 7, 5001) == 7);
    assert(PS::update_configuration(state, {false, 512}) == FS::Ok);
    assert(state.pending_length == 0 && !state.dirty);
    assert(!PS::configuration(state).persist_logs);
    reset_counters();
    assert(PS::enqueue(state, "ignored", 7, 6000) == 0);
    assert(PS::poll(state, 100000) == FS::Ok && disk.operations == 0);
    assert(PS::update_configuration(state, {true, 511}) == FS::InvalidArgument);
    assert(disk.operations == 0);
    PS::unbind(state);
    restart_volume();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(!PS::configuration(state).persist_logs && PS::configuration(state).log_limit == 512);
    assert(state.history_length == 512);
    std::puts("[PASS] Persistent service configuration updates, retention shrink and disabled logging");
}

static void test_state_failure() {
    assert(PS::update_configuration(state, {true, 1024}) == FS::Ok);
    assert(PS::enqueue(state, "pending", 7, 1) == 7);
    assert(B::detach(device, ops, &disk));
    assert(B::reattach(device, geometry, ops, &disk));
    reset_counters();
    assert(PS::poll(state, 30001) == FS::DeviceFailed);
    assert(PS::statistics(state).failed);
    assert(!PS::configuration(state).persist_logs);
    assert(PS::enqueue(state, "ignored", 7, 30002) == 0);
    assert(PS::poll(state, 60000) == FS::RecoveryRequired);
    assert(disk.operations == 0);
    PS::unbind(state);
    restart_volume();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(state.pending_length == 0 && state.history_length == 512);
    assert(PS::enqueue(state, "pending", 7, 1) == 7);
    disk.fail_at = 20;
    disk.fault_mode = 2;
    assert(PS::poll(state, 30001) == FS::IoError);
    assert(PS::statistics(state).failed && PS::statistics(state).failed_commits == 1);
    assert(state.history_length == 512 && state.pending_length == 7);
    assert(PS::poll(state, 60000) == FS::RecoveryRequired);
    assert(disk.operations == 20);
    PS::unbind(state);
    restart_volume();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(state.history_length == 519 && state.pending_length == 0);
    assert(std::memcmp(state.history + 512, "pending", 7) == 0);
    assert(disk.operations == 0);
    std::puts("[PASS] Persistent service stale media and uncertain commit recovery without automatic retry");
}

static void test_state_policy() {
    PS::unbind(state);
    F::close(volume);
    const auto baseline = disk.durable;
    FakeDisk readonly_disk;
    readonly_disk.durable = readonly_disk.cached = baseline;
    const S::Geometry readonly_geometry{W::FixtureSectors, W::SectorBytes, 8, true, false};
    const auto id = B::register_device("state-ro", readonly_geometry, ops, &readonly_disk);
    assert(id != S::InvalidDevice);
    assert(F::open(volume, id, First) == FS::Ok);
    assert(PS::bind(state, volume, 0) == FS::Ok);
    assert(state.history_length == 519);
    assert(PS::update_configuration(state, {false, 512}) == FS::ReadOnly);
    assert(PS::enqueue(state, "ignored", 7, 1) == 0);
    assert(PS::poll(state, 60000) == FS::Ok);
    assert(readonly_disk.operations == 0 && readonly_disk.durable == baseline);
    PS::unbind(state);
    F::close(volume);
    assert(B::detach(id, ops, &readonly_disk));
    restart_volume();

    uint8_t malformed[PS::ConfigBytes]{};
    assert(F::replace(volume, "service.cfg", malformed, sizeof(malformed)) == FS::Ok);
    reset_counters();
    assert(PS::bind(state, volume, 0) == FS::Corrupt);
    assert(!PS::statistics(state).bound && !PS::configuration(state).persist_logs);
    assert(PS::poll(state, 60000) == FS::Ok && disk.operations == 0);
    assert(PS::encode_configuration({true, 1024}, malformed, sizeof(malformed)));
    assert(F::replace(volume, "service.cfg", malformed, sizeof(malformed)) == FS::Ok);
    const uint8_t invalid_log[] = {0x1b};
    assert(F::replace(volume, "service.log", invalid_log, sizeof(invalid_log)) == FS::Ok);
    reset_counters();
    assert(PS::bind(state, volume, 0) == FS::Corrupt);
    assert(!PS::statistics(state).bound && !PS::configuration(state).persist_logs);
    assert(disk.operations == 0);

    F::close(volume);
    disk.durable = baseline;
    restart_volume();
    assert(PS::bind(state, volume, 0) == FS::Ok);
    // An unexpected modification by another trusted owner invalidates the snapshot.
    assert(F::replace(volume, "external", nullptr, 0) == FS::Ok);
    reset_counters();
    assert(PS::poll(state, 60000) == FS::RecoveryRequired);
    assert(PS::statistics(state).failed && disk.operations == 0);
    PS::unbind(state);
    F::close(volume);
    std::puts("[PASS] Persistent service read-only policy, malformed configuration and log rejection, snapshot ownership");
}

int main() {
    for (uint32_t i = 0; i < W::SectorBytes; ++i)
        disk.durable[W::SignatureSector * W::SectorBytes + i] = W::signature_byte(i);
    disk.cached = disk.durable;
    device = B::register_device("persistent-state-test", geometry, ops, &disk);
    assert(device != S::InvalidDevice);
    test_configuration_encoding();
    test_binding_and_batching();
    test_configuration_updates();
    test_state_failure();
    test_state_policy();
    std::puts("[PASS] Persistent service state acceptance");
    return 0;
}
