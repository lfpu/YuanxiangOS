#define YUANXIANGOS_SMP_FIXTURE 1
#include "../../kernel/platform/smp_sync_worker.h"

// Compile-only validation. Contains privileged instructions and must not
// be executed as a hosted userspace program.
extern "C" bool smp_prepare_probe(const YuanxiangOS::Platform::CpuRuntime::Table& table,
                                  uintptr_t directory) {
    return YuanxiangOS::Platform::SmpFixture::prepare(table, directory);
}

extern "C" void smp_ap_worker_probe(
    uint32_t id,
    YuanxiangOS::X86::SchedulerReturn64::StackRange scheduler_stack,
    YuanxiangOS::Platform::CpuRuntime::PrivateResources& resource) {
    YuanxiangOS::Platform::SmpFixture::wait_and_execute(id, scheduler_stack, resource);
}

extern "C" bool smp_bsp_worker_probe(uint32_t count) {
    return YuanxiangOS::Platform::SmpFixture::execute_all(count);
}

#include "../../kernel/platform/smp_local_apic.h"

extern "C" bool smp_prepare_apic_probe(uintptr_t base, uint32_t id) {
    return YuanxiangOS::Platform::SmpFixture::LocalApic(base).prepare_receiver(id);
}

extern "C" bool smp_send_ipi_probe(uintptr_t base, uint32_t sender,
                                    uint32_t receiver, uint32_t index, uint32_t mask) {
    return YuanxiangOS::Platform::SmpFixture::LocalApic(base).send(
        sender, receiver, index, YuanxiangOS::Platform::RuntimeIpi::ProbeVector, mask);
}

extern "C" bool smp_ipi_eoi_probe(uintptr_t base, uint32_t vector) {
    return YuanxiangOS::Platform::SmpFixture::LocalApic(base).acknowledge(vector);
}
