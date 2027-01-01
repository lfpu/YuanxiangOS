#include "../../kernel/platform/ap_startup_context.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    const StartupContext good{StartupContextMagic, StartupContextVersion,
        0x200000, 1, 2, 1, 0x210000, 0x101000, 0x300000,
        static_cast<uint32_t>(StartupStage::Armed), UINT32_MAX, 0};
    assert(valid_context(good, 0));
    assert(!valid_context(good, 2));
    auto rejected = good;
    rejected.magic = 0; assert(!valid_context(rejected, 0));
    rejected = good; rejected.version = 2; assert(!valid_context(rejected, 0));
    rejected = good; rejected.cr3 = 0; assert(!valid_context(rejected, 0));
    rejected = good; rejected.cr3 = 0x200001; assert(!valid_context(rejected, 0));
    rejected = good; rejected.logical_id = 0; assert(!valid_context(rejected, 0));
    rejected = good; rejected.logical_id = 8; assert(!valid_context(rejected, 0));
    rejected = good; rejected.apic_id = 255; assert(!valid_context(rejected, 0));
    rejected = good; rejected.enable_nx = 2; assert(!valid_context(rejected, 0));
    rejected = good; rejected.stack_top = 0x210008; assert(!valid_context(rejected, 0));
    rejected = good; rejected.stack_top = 0x70000; assert(!valid_context(rejected, 0));
    rejected = good; rejected.entry = 0x100000000ULL; assert(!valid_context(rejected, 0));
    rejected = good; rejected.resource = 0; assert(!valid_context(rejected, 0));
    rejected = good; rejected.resource = 0x300001; assert(!valid_context(rejected, 0));
    rejected = good; rejected.stage = 0; assert(!valid_context(rejected, 0));
    rejected = good; rejected.observed_apic_id = 2; assert(!valid_context(rejected, 0));
    rejected = good; rejected.reserved = 1; assert(!valid_context(rejected, 0));
    auto state = good;
    assert(load_stage(state) == 1);
    publish_stage(state, StartupStage::EnteredLongMode);
    assert(load_stage(state) == 2);
    publish_stage(state, StartupStage::PrivateDescriptorsActive);
    assert(load_stage(state) == 3);
    publish_stage(state, StartupStage::Parked);
    assert(load_stage(state) == 4);
    publish_stage(state, StartupStage::Failed);
    assert(load_stage(state) == UINT32_MAX);
    std::puts("[PASS] Startup context ABI, 18 validation cases and 5 handshake checks");
}
